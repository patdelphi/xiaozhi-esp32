/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 老虎机 400x300 1-bit 单色直绘渲染器头文件
 * 将 SlotEngine 状态直接绘制为行优先 MSB-first 1-bit 位图（1=白，0=黑，共 15,000 字节），
 * 可直接通过 RlcdDriver::RLCD_DisplayMono1Bit 刷屏。
 */

#ifndef SLOT_RENDERER_H_
#define SLOT_RENDERER_H_

#include <cstddef>
#include <cstdint>

#include "slot_engine.h"

class SlotRenderer {
public:
    static constexpr int kWidth = 400;
    static constexpr int kHeight = 300;
    static constexpr int kStrideBytes = kWidth / 8;       // 50 bytes/row
    static constexpr size_t kFrameBytes = kStrideBytes * kHeight;  // 15,000 bytes

    // 将当前游戏与覆盖层完整渲染到 out_buf（调用方需保证 out_buf 至少 kFrameBytes）
    static void Render(const SlotEngine& engine, uint8_t* out_buf);
};

#endif  // SLOT_RENDERER_H_
