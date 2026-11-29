/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 老虎机页面管理器实现
 * 包含按需创建 PSRAM/任务、单 blob NVS 节流存盘（兼顾旧 key 迁移）、
 * 空闲 portMAX_DELAY 零唤醒休眠、以及零拷贝单缓冲 PCM 合成音效。
 */

#include "slot_manager.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_random.h>
#include <esp_timer.h>
#include <nvs.h>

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
constexpr int64_t kAutoSaveIntervalUs = 12LL * 1000LL * 1000LL;  // 自动拉杆时每 12 秒合并写盘

enum class WaveShape : uint8_t {
    kSquare = 0,
    kTriangle = 1,
    kSine = 2,
};

// 向已有 PCM 向量尾部直接追加单音符（零中间拷贝）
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

int EstimateSfxDurationMs(SlotSfxEvent ev) {
    switch (ev) {
        case SlotSfxEvent::kWinBig:      return 390;
        case SlotSfxEvent::kFreeTrigger: return 330;
        case SlotSfxEvent::kBankrupt:    return 280;
        case SlotSfxEvent::kWinSmall:    return 165;
        case SlotSfxEvent::kLever:       return 135;
        case SlotSfxEvent::kTension:     return 100;
        case SlotSfxEvent::kStop:        return 45;
        case SlotSfxEvent::kUiClick:
        case SlotSfxEvent::kTick:
        case SlotSfxEvent::kCoinTick:
        default:                         return 25;
    }
}

// 预分配单块目标缓冲并直接写入静音预热 + 合成波形，将峰值 SRAM 减半
std::vector<int16_t> BuildSfxPcm(SlotSfxEvent ev, int sample_rate, bool prepend_warmup_silence) {
    const int total_ms = EstimateSfxDurationMs(ev) + (prepend_warmup_silence ? 60 : 0);
    std::vector<int16_t> pcm;
    pcm.reserve(static_cast<size_t>((sample_rate * total_ms) / 1000 + 32));

    if (prepend_warmup_silence) {
        AppendSilence(pcm, sample_rate, 60);
    }

    switch (ev) {
        case SlotSfxEvent::kUiClick:
            AppendTone(pcm, sample_rate, 1100.0f, 1300.0f, 22, 4200, WaveShape::kTriangle);
            break;
        case SlotSfxEvent::kCoinTick:
            AppendTone(pcm, sample_rate, 1568.0f, 1760.0f, 18, 3400, WaveShape::kSquare);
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

SlotNvsBlob PackBlob(const SlotSaveState& save) {
    SlotNvsBlob b;
    b.magic = 0x534C4F54u;
    b.version = 1;
    b.machine_type = save.machine_type;
    b.bet_index_777 = save.bet_index_777;
    b.bet_index_5line = save.bet_index_5line;
    b.sfx_enabled = save.sfx_enabled ? 1 : 0;
    b.free_spins = save.free_spins;
    b.balance = save.balance;
    b.peak_balance = save.peak_balance;
    b.total_spins = save.total_spins;
    b.free_spin_bet = save.free_spin_bet;
    return b;
}

}  // namespace

SlotManager& SlotManager::getInstance() {
    static SlotManager instance;
    return instance;
}

void SlotManager::init(CustomLcdDisplay* display) {
    display_ = display;
    initialized_.store(true);
    ESP_LOGI(TAG, "Las Vegas 老虎机已就绪（按需加载）");
}

void SlotManager::EnsureRuntimeStartedLocked() {
    if (runtime_started_) {
        return;
    }

    frame_buf_ = static_cast<uint8_t*>(
        heap_caps_malloc(SlotRenderer::kFrameBytes, MALLOC_CAP_SPIRAM));
    if (!frame_buf_) {
        ESP_LOGE(TAG, "PSRAM 帧缓冲分配失败");
        return;
    }

    // 首次进入老虎机界面时再初始化引擎随机数、读取 NVS 存档并创建任务，平时零内存占用
    engine_ = SlotEngine([]() -> uint32_t { return esp_random(); });
    LoadFromNvs();

    if (xTaskCreate(TaskEntry, "slot_task", 4096, this, 2, &task_handle_) != pdPASS) {
        ESP_LOGE(TAG, "slot_task 创建失败");
        heap_caps_free(frame_buf_);
        frame_buf_ = nullptr;
        task_handle_ = nullptr;
        return;
    }

    runtime_started_ = true;
    ESP_LOGI(TAG, "Las Vegas 老虎机按需启动完成 (BAL=%ld, 机台=%s)",
             static_cast<long>(engine_.balance()),
             engine_.machine_type() == SlotMachineType::kClassic777 ? "777" : "5-LINE");
}

void SlotManager::LoadFromNvs() {
    SlotSaveState save;
    bool loaded_blob = false;

    nvs_handle_t handle = 0;
    if (nvs_open("slot", NVS_READONLY, &handle) == ESP_OK) {
        SlotNvsBlob blob;
        size_t len = sizeof(blob);
        if (nvs_get_blob(handle, "state", &blob, &len) == ESP_OK &&
            len == sizeof(blob) && blob.magic == 0x534C4F54u && blob.version == 1) {
            save.balance = blob.balance;
            save.peak_balance = blob.peak_balance;
            save.total_spins = blob.total_spins;
            save.free_spins = blob.free_spins;
            save.free_spin_bet = blob.free_spin_bet;
            save.machine_type = blob.machine_type;
            save.bet_index_777 = blob.bet_index_777;
            save.bet_index_5line = blob.bet_index_5line;
            save.sfx_enabled = (blob.sfx_enabled != 0);
            save.auto_spin = false;
            last_saved_blob_ = blob;
            has_saved_blob_ = true;
            loaded_blob = true;
        }
        nvs_close(handle);
    }

    if (!loaded_blob) {
        // 兼容旧版多 key 存档迁移
        Settings s("slot", false);
        save.balance = s.GetInt("bal", SlotEngine::kInitialBalance);
        save.peak_balance = s.GetInt("peak", SlotEngine::kInitialBalance);
        save.total_spins = static_cast<uint32_t>(s.GetInt("spins", 0));
        save.free_spins = static_cast<uint16_t>(std::max<int32_t>(0, s.GetInt("fspins", 0)));
        save.free_spin_bet = s.GetInt("fbet", 0);
        save.machine_type = static_cast<uint8_t>(s.GetInt("mode", 0));
        save.bet_index_777 = static_cast<uint8_t>(s.GetInt("b777", 1));
        save.bet_index_5line = static_cast<uint8_t>(s.GetInt("b5l", 0));
        save.auto_spin = false;
        save.sfx_enabled = s.GetBool("sfx", true);
        has_saved_blob_ = false;
    }

    engine_.LoadState(save);
}

void SlotManager::SaveToNvs(const SlotSaveState& save) {
    const SlotNvsBlob blob = PackBlob(save);
    if (has_saved_blob_ && std::memcmp(&blob, &last_saved_blob_, sizeof(blob)) == 0) {
        return;
    }

    nvs_handle_t handle = 0;
    esp_err_t err = nvs_open("slot", NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "打开 slot NVS 失败: %s", esp_err_to_name(err));
        return;
    }

    err = nvs_set_blob(handle, "state", &blob, sizeof(blob));
    if (err == ESP_OK) {
        err = nvs_commit(handle);
        if (err == ESP_OK) {
            last_saved_blob_ = blob;
            has_saved_blob_ = true;
        }
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "写入 slot NVS 存档失败: %s", esp_err_to_name(err));
    }
    nvs_close(handle);
}

void SlotManager::setActive(bool active) {
    if (!initialized_.load()) {
        return;
    }

    TaskHandle_t notify_target = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (active) {
            EnsureRuntimeStartedLocked();
            if (!runtime_started_) {
                return;
            }
            active_.store(true);
            force_render_ = true;
            notify_target = task_handle_;
        } else {
            active_.store(false);
            if (runtime_started_) {
                // 离开老虎机页面时静默暂停自动拉杆并丢弃待处理输入与残留点击音效
                input_queue_.clear();
                engine_.OnLeavePage();
                engine_.DrainSfxEvents();
                notify_target = task_handle_;
            }
        }
    }

    if (notify_target) {
        xTaskNotifyGive(notify_target);
    }
}

void SlotManager::EnqueueInput(InputEvent ev) {
    if (!initialized_.load() || !active_.load()) {
        return;
    }
    TaskHandle_t notify_target = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!runtime_started_) {
            return;
        }
        if (input_queue_.size() < 8) {
            input_queue_.push_back(ev);
        }
        notify_target = task_handle_;
    }
    if (notify_target) {
        xTaskNotifyGive(notify_target);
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
            case SlotSfxEvent::kCoinTick:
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
    const bool need_warmup = (codec && !codec->output_enabled());
    std::vector<int16_t> pcm = BuildSfxPcm(chosen, sample_rate, need_warmup);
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
    int64_t last_save_us = last_tick_us;
    bool has_pending_save = false;
    bool has_urgent_save = false;
    SlotSaveState pending_snapshot{};

    while (true) {
        if (!active_.load()) {
            // 离页前将任何节流挂起的存档先刷盘，再彻底阻塞零唤醒休眠
            bool urgent_now = false;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (engine_.ConsumeSaveDirty(&urgent_now)) {
                    has_pending_save = true;
                    pending_snapshot = engine_.ExportState();
                }
            }
            if (has_pending_save) {
                SaveToNvs(pending_snapshot);
                has_pending_save = false;
                has_urgent_save = false;
                last_save_us = esp_timer_get_time();
            }

            ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
            last_tick_us = esp_timer_get_time();
            continue;
        }

        const int64_t now_us = esp_timer_get_time();
        uint32_t dt_ms = static_cast<uint32_t>((now_us - last_tick_us) / 1000);
        if (dt_ms > 200) dt_ms = 200;
        last_tick_us = now_us;

        bool need_blit = false;
        bool animating = false;
        bool auto_mode = false;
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
            bool urgent_now = false;
            if (engine_.ConsumeSaveDirty(&urgent_now)) {
                has_pending_save = true;
                if (urgent_now) {
                    has_urgent_save = true;
                }
                pending_snapshot = engine_.ExportState();
            }

            if ((force_render_ || engine_.ConsumeRenderDirty()) &&
                frame_buf_ && menu_action == SlotMenuAction::kNone) {
                force_render_ = false;
                SlotRenderer::Render(engine_, frame_buf_);
                need_blit = true;
            }
            animating = engine_.IsAnimating();
            auto_mode = engine_.auto_spin();
        }

        // 所有阻塞或加外部锁操作均严格放在 SlotManager 锁外，杜绝死锁
        // 自动游玩期间每 12 秒合并存盘；紧急保存或停止自动时立即刷盘
        if (has_pending_save &&
            (has_urgent_save || !auto_mode || !animating ||
             (now_us - last_save_us >= kAutoSaveIntervalUs))) {
            SaveToNvs(pending_snapshot);
            has_pending_save = false;
            has_urgent_save = false;
            last_save_us = esp_timer_get_time();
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

        // 仅在滚动/中奖动效或自动玩倒计时时以 50ms(20FPS) 节拍运行，静态待机彻底阻塞零唤醒
        const TickType_t wait_ticks = animating ? pdMS_TO_TICKS(50) : portMAX_DELAY;
        ulTaskNotifyTake(pdTRUE, wait_ticks);
    }
}
