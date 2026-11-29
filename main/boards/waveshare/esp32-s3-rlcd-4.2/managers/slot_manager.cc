/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 老虎机页面管理器实现
 * 协调硬件随机数、NVS 余额/配置持久化、FreeRTOS 20FPS 动画任务及非阻塞复古 PCM 音效合成。
 */

#include "slot_manager.h"

#include <algorithm>
#include <cmath>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>

#include "application.h"
#include "audio_codec.h"
#include "board.h"
#include "custom_lcd_display.h"
#include "settings.h"
#include "slot_renderer.h"

namespace {

constexpr const char* TAG = "SlotManager";
constexpr int kDefaultSampleRate = 24000;
constexpr float kTwoPi = 6.28318530718f;

enum class WaveShape : uint8_t {
    kSquare = 0,
    kTriangle = 1,
    kSine = 2,
};

// 向 PCM 缓冲追加单个包络音符，带淡入淡出防止爆音
void AppendTone(std::vector<int16_t>& pcm,
                int sample_rate,
                float freq_start,
                float freq_end,
                int duration_ms,
                int16_t peak_amp,
                WaveShape shape) {
    const int count = std::max(1, (sample_rate * duration_ms) / 1000);
    const int attack = std::max(1, count / 10);
    const int release = std::max(1, count / 4);
    float phase = 0.0f;

    pcm.reserve(pcm.size() + static_cast<size_t>(count));
    for (int i = 0; i < count; ++i) {
        const float progress = static_cast<float>(i) / static_cast<float>(count);
        const float freq = freq_start + (freq_end - freq_start) * progress;
        phase += freq / static_cast<float>(sample_rate);
        if (phase >= 1.0f) phase -= 1.0f;

        float wave = 0.0f;
        switch (shape) {
            case WaveShape::kSquare:
                wave = (phase < 0.5f) ? 1.0f : -1.0f;
                break;
            case WaveShape::kTriangle:
                wave = 1.0f - 4.0f * std::fabs(phase - 0.5f);
                break;
            case WaveShape::kSine:
            default:
                wave = std::sin(kTwoPi * phase);
                break;
        }

        float env = 1.0f;
        if (i < attack) {
            env = static_cast<float>(i) / static_cast<float>(attack);
        } else if (i > count - release) {
            env = static_cast<float>(count - i) / static_cast<float>(release);
        }
        const float sample = wave * env * static_cast<float>(peak_amp);
        pcm.push_back(static_cast<int16_t>(std::clamp(sample, -32767.0f, 32767.0f)));
    }
}

void AppendSilence(std::vector<int16_t>& pcm, int sample_rate, int duration_ms) {
    const int count = std::max(0, (sample_rate * duration_ms) / 1000);
    pcm.insert(pcm.end(), static_cast<size_t>(count), 0);
}

std::vector<int16_t> BuildSfxPcm(SlotSfxEvent ev, int sample_rate) {
    std::vector<int16_t> pcm;
    switch (ev) {
        case SlotSfxEvent::kUiClick:
            AppendTone(pcm, sample_rate, 1100.0f, 1300.0f, 22, 4200, WaveShape::kTriangle);
            break;
        case SlotSfxEvent::kLever:
            AppendTone(pcm, sample_rate, 360.0f, 140.0f, 45, 5800, WaveShape::kSquare);
            AppendSilence(pcm, sample_rate, 18);
            AppendTone(pcm, sample_rate, 220.0f, 520.0f, 65, 5200, WaveShape::kTriangle);
            break;
        case SlotSfxEvent::kTick:
            AppendTone(pcm, sample_rate, 880.0f, 620.0f, 18, 2800, WaveShape::kTriangle);
            break;
        case SlotSfxEvent::kStop:
            AppendTone(pcm, sample_rate, 260.0f, 130.0f, 42, 6000, WaveShape::kSquare);
            break;
        case SlotSfxEvent::kTension:
            AppendTone(pcm, sample_rate, 523.0f, 784.0f, 95, 5600, WaveShape::kTriangle);
            break;
        case SlotSfxEvent::kWinSmall:
            AppendTone(pcm, sample_rate, 784.0f, 784.0f, 55, 5800, WaveShape::kSquare);
            AppendSilence(pcm, sample_rate, 15);
            AppendTone(pcm, sample_rate, 1046.5f, 1046.5f, 90, 6200, WaveShape::kSquare);
            break;
        case SlotSfxEvent::kWinBig: {
            static constexpr float kNotes[5] = {523.25f, 659.25f, 783.99f, 1046.50f, 1318.51f};
            for (int i = 0; i < 5; ++i) {
                AppendTone(pcm, sample_rate, kNotes[i], kNotes[i], i == 4 ? 130 : 52, 6400, WaveShape::kSquare);
                if (i < 4) AppendSilence(pcm, sample_rate, 10);
            }
            break;
        }
        case SlotSfxEvent::kFreeTrigger: {
            static constexpr float kNotes[4] = {587.33f, 783.99f, 987.77f, 1174.66f};
            for (int i = 0; i < 4; ++i) {
                AppendTone(pcm, sample_rate, kNotes[i], kNotes[i] * 1.03f, i == 3 ? 120 : 55, 6200, WaveShape::kTriangle);
                if (i < 3) AppendSilence(pcm, sample_rate, 12);
            }
            break;
        }
        case SlotSfxEvent::kBankrupt:
            AppendTone(pcm, sample_rate, 440.0f, 330.0f, 95, 5500, WaveShape::kTriangle);
            AppendSilence(pcm, sample_rate, 20);
            AppendTone(pcm, sample_rate, 293.66f, 196.0f, 160, 5800, WaveShape::kTriangle);
            break;
        default:
            break;
    }
    return pcm;
}

}  // namespace

SlotManager& SlotManager::getInstance() {
    static SlotManager instance;
    return instance;
}

void SlotManager::init(CustomLcdDisplay* display) {
    if (initialized_.exchange(true)) {
        return;
    }

    display_ = display;
    frame_buf_ = static_cast<uint8_t*>(
        heap_caps_malloc(SlotRenderer::kFrameBytes, MALLOC_CAP_SPIRAM));
    if (!frame_buf_) {
        ESP_LOGE(TAG, "PSRAM 帧缓冲分配失败");
        initialized_.store(false);
        return;
    }

    // 替换为 ESP32-S3 硬件真随机数源，并载入 NVS 持久化进度
    engine_ = SlotEngine([]() -> uint32_t { return esp_random(); });
    LoadFromNvs();

    xTaskCreate(TaskEntry, "slot_task", 4096, this, 2, &task_handle_);
    ESP_LOGI(TAG, "Las Vegas 老虎机管理器初始化完成 (BAL=%ld, 机台=%s)",
             static_cast<long>(engine_.balance()),
             engine_.machine_type() == SlotMachineType::kClassic777 ? "777" : "5-LINE");
}

void SlotManager::LoadFromNvs() {
    Settings s("slot", false);
    SlotSaveState save;
    save.balance = s.GetInt("bal", SlotEngine::kInitialBalance);
    save.peak_balance = s.GetInt("peak", SlotEngine::kInitialBalance);
    save.total_spins = static_cast<uint32_t>(s.GetInt("spins", 0));
    save.free_spins = static_cast<uint16_t>(std::max<int32_t>(0, s.GetInt("fspins", 0)));
    save.free_spin_bet = s.GetInt("fbet", 0);
    save.machine_type = static_cast<uint8_t>(s.GetInt("mode", 0));
    save.bet_index_777 = static_cast<uint8_t>(s.GetInt("b777", 1));
    save.bet_index_5line = static_cast<uint8_t>(s.GetInt("b5l", 0));
    save.auto_spin = false;  // 开机不自动延续自动拉杆，避免开机误扣分
    save.sfx_enabled = s.GetBool("sfx", true);

    std::lock_guard<std::mutex> lock(mutex_);
    engine_.LoadState(save);
}

void SlotManager::SaveToNvs(const SlotSaveState& save) {
    Settings s("slot", true);
    s.SetInt("bal", save.balance);
    s.SetInt("peak", save.peak_balance);
    s.SetInt("spins", static_cast<int32_t>(save.total_spins));
    s.SetInt("fspins", static_cast<int32_t>(save.free_spins));
    s.SetInt("fbet", save.free_spin_bet);
    s.SetInt("mode", static_cast<int32_t>(save.machine_type));
    s.SetInt("b777", static_cast<int32_t>(save.bet_index_777));
    s.SetInt("b5l", static_cast<int32_t>(save.bet_index_5line));
    s.SetBool("sfx", save.sfx_enabled);
}

void SlotManager::setActive(bool active) {
    active_.store(active);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (active) {
            force_render_ = true;
        } else {
            // 离开老虎机页面时静默暂停自动拉杆并丢弃待处理输入与残留点击音效
            input_queue_.clear();
            engine_.OnLeavePage();
            engine_.DrainSfxEvents();
        }
    }
    if (task_handle_) {
        xTaskNotifyGive(task_handle_);
    }
}

void SlotManager::EnqueueInput(InputEvent ev) {
    if (!initialized_.load() || !active_.load()) {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (input_queue_.size() < 8) {
            input_queue_.push_back(ev);
        }
    }
    if (task_handle_) {
        xTaskNotifyGive(task_handle_);
    }
}

void SlotManager::onBootClick()       { EnqueueInput(InputEvent::kBootClick); }
void SlotManager::onBootDoubleClick() { EnqueueInput(InputEvent::kBootDoubleClick); }
void SlotManager::onKeyClick()        { EnqueueInput(InputEvent::kKeyClick); }
void SlotManager::onKeyDoubleClick()  { EnqueueInput(InputEvent::kKeyDoubleClick); }
void SlotManager::onKeyLongPress()    { EnqueueInput(InputEvent::kKeyLongPress); }

void SlotManager::PlaySynthesizedSfx(const std::vector<SlotSfxEvent>& events) {
    if (events.empty()) return;

    auto& app = Application::GetInstance();
    // 仅在语音空闲态播放短促合成音效，避免抢占 AI 语音对话或唤醒模型通道
    if (app.GetDeviceState() != kDeviceStateIdle) {
        return;
    }

    auto* codec = Board::GetInstance().GetAudioCodec();
    const int sample_rate = (codec && codec->output_sample_rate() > 0)
                                ? codec->output_sample_rate()
                                : kDefaultSampleRate;

    // 同一帧若存在多个音效，按权重择优播放高优先级音效，防止 kStop/kTick 覆盖中奖音
    auto priority_of = [](SlotSfxEvent ev) -> int {
        switch (ev) {
            case SlotSfxEvent::kWinBig:
            case SlotSfxEvent::kFreeTrigger:
            case SlotSfxEvent::kBankrupt:
                return 4;
            case SlotSfxEvent::kWinSmall:
                return 3;
            case SlotSfxEvent::kTension:
                return 2;
            case SlotSfxEvent::kLever:
            case SlotSfxEvent::kStop:
            case SlotSfxEvent::kUiClick:
                return 1;
            case SlotSfxEvent::kTick:
            default:
                return 0;
        }
    };

    SlotSfxEvent chosen = events.back();
    int best_prio = priority_of(chosen);
    for (SlotSfxEvent ev : events) {
        const int prio = priority_of(ev);
        if (prio > best_prio) {
            best_prio = prio;
            chosen = ev;
        }
    }

    const bool high_priority = (best_prio >= 2);
    std::vector<int16_t> pcm;
    // 功放休眠重新上电有约 50~60ms 爬坡时间，先补一段静音预热避免吞掉短音效首音
    if (codec && !codec->output_enabled()) {
        AppendSilence(pcm, sample_rate, 60);
    }
    std::vector<int16_t> tone = BuildSfxPcm(chosen, sample_rate);
    pcm.insert(pcm.end(), tone.begin(), tone.end());

    if (!pcm.empty()) {
        app.GetAudioService().TryPushPcmToPlaybackQueue(std::move(pcm), high_priority);
    }
}

void SlotManager::TaskEntry(void* arg) {
    static_cast<SlotManager*>(arg)->TaskLoop();
    vTaskDelete(nullptr);
}

void SlotManager::TaskLoop() {
    int64_t last_tick_us = esp_timer_get_time();

    while (true) {
        if (!active_.load()) {
            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(500));
            last_tick_us = esp_timer_get_time();
            continue;
        }

        const int64_t now_us = esp_timer_get_time();
        uint32_t dt_ms = static_cast<uint32_t>((now_us - last_tick_us) / 1000);
        if (dt_ms > 200) dt_ms = 200;
        last_tick_us = now_us;

        bool need_blit = false;
        bool need_save = false;
        bool animating = false;
        SlotSaveState save_snapshot;
        SlotMenuAction menu_action = SlotMenuAction::kNone;
        std::vector<SlotSfxEvent> sfx_events;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            std::vector<InputEvent> pending;
            pending.swap(input_queue_);

            for (InputEvent ev : pending) {
                switch (ev) {
                    case InputEvent::kBootClick: {
                        SlotMenuAction act = engine_.OnBootClick();
                        if (act != SlotMenuAction::kNone) {
                            menu_action = act;
                        }
                        break;
                    }
                    case InputEvent::kBootDoubleClick:
                        engine_.OnBootDoubleClick();
                        break;
                    case InputEvent::kKeyClick:
                        engine_.OnKeyClick();
                        break;
                    case InputEvent::kKeyDoubleClick:
                        engine_.OnKeyDoubleClick();
                        break;
                    case InputEvent::kKeyLongPress:
                        engine_.OnKeyLongPress();
                        break;
                }
            }

            engine_.Tick(dt_ms);

            sfx_events = engine_.DrainSfxEvents();
            need_save = engine_.ConsumeSaveDirty();
            if (need_save) {
                save_snapshot = engine_.ExportState();
            }

            if ((force_render_ || engine_.ConsumeRenderDirty()) &&
                frame_buf_ && menu_action == SlotMenuAction::kNone) {
                force_render_ = false;
                SlotRenderer::Render(engine_, frame_buf_);
                need_blit = true;
            }
            animating = engine_.IsAnimating();
        }

        // 所有阻塞或加外部锁操作均严格放在 SlotManager 锁外，杜绝死锁
        if (need_save) {
            SaveToNvs(save_snapshot);
        }
        if (!sfx_events.empty()) {
            PlaySynthesizedSfx(sfx_events);
        }
        if (menu_action == SlotMenuAction::kExitHome && display_) {
            CustomLcdDisplay* disp = display_;
            Application::GetInstance().Schedule([disp]() { disp->SwitchToWeatherPage(); });
        } else if (menu_action == SlotMenuAction::kExitCast && display_) {
            CustomLcdDisplay* disp = display_;
            Application::GetInstance().Schedule([disp]() { disp->SwitchToCastPage(); });
        } else if (need_blit && display_ && active_.load()) {
            display_->BlitSlotFrame(frame_buf_, SlotRenderer::kFrameBytes);
        }

        const uint32_t wait_ms = animating ? 50u : 200u;
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(wait_ms));
    }
}
