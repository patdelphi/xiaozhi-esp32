/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 老虎机页面管理器头文件
 * 负责管理 SlotEngine、15 KB PSRAM 帧缓冲、NVS 持久化存档、硬件按键事件队列、
 * 独立 FreeRTOS 动画渲染任务以及 24 kHz 复古合成 PCM 音效输出。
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

class SlotManager {
public:
    static SlotManager& getInstance();

    // 在 SetupUI 中调用，初始化 PSRAM 帧缓冲、加载 NVS 存档并启动任务
    void init(CustomLcdDisplay* display);

    // 切入/切出老虎机界面（仅在激活时跑高帧率渲染与自动拉杆）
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
    bool force_render_ = false;
};

#endif  // SLOT_MANAGER_H_
