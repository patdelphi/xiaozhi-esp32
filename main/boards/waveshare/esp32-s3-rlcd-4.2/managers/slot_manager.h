/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 老虎机页面管理器头文件
 * 负责按需启动老虎机任务与 15 KB PSRAM 帧缓冲、单 blob NVS 节流持久化、
 * 硬件按键事件队列、空闲零唤醒阻塞休眠及单向量合成 PCM 音效输出。
 */

#ifndef SLOT_MANAGER_H_
#define SLOT_MANAGER_H_

#include <atomic>
#include <cstdint>
#include <mutex>
#include <vector>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include "slot_engine.h"

class CustomLcdDisplay;

// NVS 单记录二进制存档结构（一次 blob 写入替代 9 个独立 key）
struct SlotNvsBlob {
    uint32_t magic = 0x534C4F54u;  // "SLOT"
    uint16_t version = 1;
    uint8_t machine_type = 0;
    uint8_t bet_index_777 = 1;
    uint8_t bet_index_5line = 0;
    uint8_t sfx_enabled = 1;
    uint16_t free_spins = 0;
    int32_t balance = SlotEngine::kInitialBalance;
    int32_t peak_balance = SlotEngine::kInitialBalance;
    uint32_t total_spins = 0;
    int32_t free_spin_bet = 0;
};

class SlotManager {
public:
    static SlotManager& getInstance();

    // 在 SetupUI 中调用：仅记录 display 指针（按需初始化，未切入页面时不占任务栈和 PSRAM）
    void init(CustomLcdDisplay* display);

    // 切入/切出老虎机界面（首次激活时按需分配 PSRAM 帧缓冲并拉起任务）
    void setActive(bool active);
    bool isActive() const { return active_.load(); }

    // 按键事件转发（均通过线程安全队列交由 slot_task 处理，严禁注册 BOOT 长按）
    void onBootClick();
    void onBootDoubleClick();
    void onKeyClick();
    void onKeyDoubleClick();
    void onKeyLongPress();

private:
    enum class InputEvent : uint8_t {
        kBootClick = 0,
        kBootDoubleClick = 1,
        kKeyClick = 2,
        kKeyDoubleClick = 3,
        kKeyLongPress = 4,
    };

    SlotManager() = default;
    ~SlotManager() = default;
    SlotManager(const SlotManager&) = delete;
    SlotManager& operator=(const SlotManager&) = delete;

    static void TaskEntry(void* arg);
    void EnsureRuntimeStartedLocked();
    void TaskLoop();
    void EnqueueInput(InputEvent ev);
    void LoadFromNvs();
    void SaveToNvs(const SlotSaveState& save);
    void PlaySynthesizedSfx(const std::vector<SlotSfxEvent>& events);

    CustomLcdDisplay* display_ = nullptr;
    SlotEngine engine_;
    uint8_t* frame_buf_ = nullptr;
    TaskHandle_t task_handle_ = nullptr;

    std::mutex mutex_;
    std::vector<InputEvent> input_queue_;
    std::atomic<bool> initialized_{false};
    std::atomic<bool> active_{false};
    bool runtime_started_ = false;
    bool force_render_ = false;
    bool has_saved_blob_ = false;
    SlotNvsBlob last_saved_blob_{};
};

#endif  // SLOT_MANAGER_H_
