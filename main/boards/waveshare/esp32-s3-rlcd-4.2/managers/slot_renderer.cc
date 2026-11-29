/*
 * 程序说明：Waveshare ESP32-S3-RLCD-4.2 老虎机 400x300 1-bit 单色直绘渲染器实现
 * 包含内置 6x8 ASCII 字库、二分查找 12x12 中文字库、高对比 1-bit Vegas 符号矢量绘制、
 * 顶部按键提示栏、HUD 状态栏、Classic 777（带拉杆）/ Vegas 5 线（带 5 线标与动画）、
 * 以及设置菜单、赔率说明与资金归零弹窗。
 */

#include "slot_renderer.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "slot_font_cn.h"

namespace {

// 颜色定义（与 RLCD_DisplayMono1Bit 约定一致：1=白，0=黑）
constexpr bool kWhite = true;
constexpr bool kBlack = false;

// 精简 5x7 字体（ASCII 0x20..0x7E，列主序每列低 7 bit 对应行 0..6）
static const uint8_t kAsciiFont5x7[95][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // ' '
    {0x00,0x00,0x5F,0x00,0x00}, // '!'
    {0x00,0x07,0x00,0x07,0x00}, // '"'
    {0x14,0x7F,0x14,0x7F,0x14}, // '#'
    {0x24,0x2A,0x7F,0x2A,0x12}, // '$'
    {0x23,0x13,0x08,0x64,0x62}, // '%'
    {0x36,0x49,0x55,0x22,0x50}, // '&'
    {0x00,0x05,0x03,0x00,0x00}, // '\''
    {0x00,0x1C,0x22,0x41,0x00}, // '('
    {0x00,0x41,0x22,0x1C,0x00}, // ')'
    {0x14,0x08,0x3E,0x08,0x14}, // '*'
    {0x08,0x08,0x3E,0x08,0x08}, // '+'
    {0x00,0x50,0x30,0x00,0x00}, // ','
    {0x08,0x08,0x08,0x08,0x08}, // '-'
    {0x00,0x60,0x60,0x00,0x00}, // '.'
    {0x20,0x10,0x08,0x04,0x02}, // '/'
    {0x3E,0x51,0x49,0x45,0x3E}, // '0'
    {0x00,0x42,0x7F,0x40,0x00}, // '1'
    {0x42,0x61,0x51,0x49,0x46}, // '2'
    {0x21,0x41,0x45,0x4B,0x31}, // '3'
    {0x18,0x14,0x12,0x7F,0x10}, // '4'
    {0x27,0x45,0x45,0x45,0x39}, // '5'
    {0x3C,0x4A,0x49,0x49,0x30}, // '6'
    {0x01,0x71,0x09,0x05,0x03}, // '7'
    {0x36,0x49,0x49,0x49,0x36}, // '8'
    {0x06,0x49,0x49,0x29,0x1E}, // '9'
    {0x00,0x36,0x36,0x00,0x00}, // ':'
    {0x00,0x56,0x36,0x00,0x00}, // ';'
    {0x08,0x14,0x22,0x41,0x00}, // '<'
    {0x14,0x14,0x14,0x14,0x14}, // '='
    {0x00,0x41,0x22,0x14,0x08}, // '>'
    {0x02,0x01,0x51,0x09,0x06}, // '?'
    {0x32,0x49,0x79,0x41,0x3E}, // '@'
    {0x7E,0x11,0x11,0x11,0x7E}, // 'A'
    {0x7F,0x49,0x49,0x49,0x36}, // 'B'
    {0x3E,0x41,0x41,0x41,0x22}, // 'C'
    {0x7F,0x41,0x41,0x22,0x1C}, // 'D'
    {0x7F,0x49,0x49,0x49,0x41}, // 'E'
    {0x7F,0x09,0x09,0x09,0x01}, // 'F'
    {0x3E,0x41,0x49,0x49,0x7A}, // 'G'
    {0x7F,0x08,0x08,0x08,0x7F}, // 'H'
    {0x00,0x41,0x7F,0x41,0x00}, // 'I'
    {0x20,0x40,0x41,0x3F,0x01}, // 'J'
    {0x7F,0x08,0x14,0x22,0x41}, // 'K'
    {0x7F,0x40,0x40,0x40,0x40}, // 'L'
    {0x7F,0x02,0x0C,0x02,0x7F}, // 'M'
    {0x7F,0x04,0x08,0x10,0x7F}, // 'N'
    {0x3E,0x41,0x41,0x41,0x3E}, // 'O'
    {0x7F,0x09,0x09,0x09,0x06}, // 'P'
    {0x3E,0x41,0x51,0x21,0x5E}, // 'Q'
    {0x7F,0x09,0x19,0x29,0x46}, // 'R'
    {0x46,0x49,0x49,0x49,0x31}, // 'S'
    {0x01,0x01,0x7F,0x01,0x01}, // 'T'
    {0x3F,0x40,0x40,0x40,0x3F}, // 'U'
    {0x1F,0x20,0x40,0x20,0x1F}, // 'V'
    {0x3F,0x40,0x38,0x40,0x3F}, // 'W'
    {0x63,0x14,0x08,0x14,0x63}, // 'X'
    {0x07,0x08,0x70,0x08,0x07}, // 'Y'
    {0x61,0x51,0x49,0x45,0x43}, // 'Z'
    {0x00,0x7F,0x41,0x41,0x00}, // '['
    {0x02,0x04,0x08,0x10,0x20}, // '\'
    {0x00,0x41,0x41,0x7F,0x00}, // ']'
    {0x04,0x02,0x01,0x02,0x04}, // '^'
    {0x40,0x40,0x40,0x40,0x40}, // '_'
    {0x00,0x01,0x02,0x04,0x00}, // '`'
    {0x20,0x54,0x54,0x54,0x78}, // 'a'
    {0x7F,0x48,0x44,0x44,0x38}, // 'b'
    {0x38,0x44,0x44,0x44,0x20}, // 'c'
    {0x38,0x44,0x44,0x48,0x7F}, // 'd'
    {0x38,0x54,0x54,0x54,0x18}, // 'e'
    {0x08,0x7E,0x09,0x01,0x02}, // 'f'
    {0x0C,0x52,0x52,0x52,0x3E}, // 'g'
    {0x7F,0x08,0x04,0x04,0x78}, // 'h'
    {0x00,0x44,0x7D,0x40,0x00}, // 'i'
    {0x20,0x40,0x44,0x3D,0x00}, // 'j'
    {0x7F,0x10,0x28,0x44,0x00}, // 'k'
    {0x00,0x41,0x7F,0x40,0x00}, // 'l'
    {0x7C,0x04,0x18,0x04,0x78}, // 'm'
    {0x7C,0x08,0x04,0x04,0x78}, // 'n'
    {0x38,0x44,0x44,0x44,0x38}, // 'o'
    {0x7C,0x14,0x14,0x14,0x08}, // 'p'
    {0x08,0x14,0x14,0x18,0x7C}, // 'q'
    {0x7C,0x08,0x04,0x04,0x08}, // 'r'
    {0x48,0x54,0x54,0x54,0x20}, // 's'
    {0x04,0x3F,0x44,0x40,0x20}, // 't'
    {0x3C,0x40,0x40,0x20,0x7C}, // 'u'
    {0x1C,0x20,0x40,0x20,0x1C}, // 'v'
    {0x3C,0x40,0x30,0x40,0x3C}, // 'w'
    {0x44,0x28,0x10,0x28,0x44}, // 'x'
    {0x0C,0x50,0x50,0x50,0x3C}, // 'y'
    {0x44,0x64,0x54,0x4C,0x44}, // 'z'
    {0x00,0x08,0x36,0x41,0x00}, // '{'
    {0x00,0x00,0x7F,0x00,0x00}, // '|'
    {0x00,0x41,0x36,0x08,0x00}, // '}'
    {0x10,0x08,0x08,0x10,0x08}, // '~'
};

struct ClipRect {
    int x0 = 0;
    int y0 = 0;
    int x1 = SlotRenderer::kWidth;
    int y1 = SlotRenderer::kHeight;
};

// 轻量 1-bit 画家上下文
class Canvas {
public:
    explicit Canvas(uint8_t* buf) : buf_(buf) {}

    void Clear(bool white) {
        std::memset(buf_, white ? 0xFF : 0x00, SlotRenderer::kFrameBytes);
    }

    void SetClip(int x, int y, int w, int h) {
        clip_.x0 = std::max(0, x);
        clip_.y0 = std::max(0, y);
        clip_.x1 = std::min(SlotRenderer::kWidth, x + w);
        clip_.y1 = std::min(SlotRenderer::kHeight, y + h);
    }

    void ResetClip() {
        clip_ = {0, 0, SlotRenderer::kWidth, SlotRenderer::kHeight};
    }

    inline void SetPixel(int x, int y, bool white) {
        if (x < clip_.x0 || x >= clip_.x1 || y < clip_.y0 || y >= clip_.y1) {
            return;
        }
        uint8_t& byte = buf_[y * SlotRenderer::kStrideBytes + (x >> 3)];
        const uint8_t mask = static_cast<uint8_t>(0x80u >> (x & 7));
        if (white) {
            byte |= mask;
        } else {
            byte &= static_cast<uint8_t>(~mask);
        }
    }

    void InvertRect(int x, int y, int w, int h) {
        const int x0 = std::max(clip_.x0, x);
        const int y0 = std::max(clip_.y0, y);
        const int x1 = std::min(clip_.x1, x + w);
        const int y1 = std::min(clip_.y1, y + h);
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) {
                uint8_t& byte = buf_[py * SlotRenderer::kStrideBytes + (px >> 3)];
                const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7));
                byte ^= mask;
            }
        }
    }

    void FillRect(int x, int y, int w, int h, bool white) {
        const int x0 = std::max(clip_.x0, x);
        const int y0 = std::max(clip_.y0, y);
        const int x1 = std::min(clip_.x1, x + w);
        const int y1 = std::min(clip_.y1, y + h);
        for (int py = y0; py < y1; ++py) {
            for (int px = x0; px < x1; ++px) {
                uint8_t& byte = buf_[py * SlotRenderer::kStrideBytes + (px >> 3)];
                const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7));
                if (white) byte |= mask;
                else byte &= static_cast<uint8_t>(~mask);
            }
        }
    }

    void DrawRect(int x, int y, int w, int h, int thickness, bool white) {
        if (w <= 0 || h <= 0 || thickness <= 0) return;
        FillRect(x, y, w, thickness, white);
        FillRect(x, y + h - thickness, w, thickness, white);
        FillRect(x, y, thickness, h, white);
        FillRect(x + w - thickness, y, thickness, h, white);
    }

    void FillHLine(int x0, int x1, int y, bool white) {
        if (y < clip_.y0 || y >= clip_.y1) return;
        if (x0 > x1) std::swap(x0, x1);
        const int left = std::max(clip_.x0, x0);
        const int right = std::min(clip_.x1 - 1, x1);
        if (left > right) return;
        uint8_t* row = buf_ + y * SlotRenderer::kStrideBytes;
        for (int px = left; px <= right; ++px) {
            const uint8_t mask = static_cast<uint8_t>(0x80u >> (px & 7));
            if (white) row[px >> 3] |= mask;
            else row[px >> 3] &= static_cast<uint8_t>(~mask);
        }
    }

    void DrawCircle(int cx, int cy, int r, bool fill, bool white) {
        if (fill) {
            const int r2 = r * r + 1;
            for (int dy = -r; dy <= r; ++dy) {
                const int rem = r2 - dy * dy;
                int dx = 0;
                while ((dx + 1) * (dx + 1) <= rem) {
                    ++dx;
                }
                FillHLine(cx - dx, cx + dx, cy + dy, white);
            }
            return;
        }
        const int r2_out = r * r + 1;
        const int r2_in = (r > 0) ? (r - 1) * (r - 1) : 0;
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= r2_out && d2 >= r2_in) {
                    SetPixel(cx + dx, cy + dy, white);
                }
            }
        }
    }

    void DrawLine(int x0, int y0, int x1, int y1, int thickness, bool white) {
        int dx = std::abs(x1 - x0);
        int sx = x0 < x1 ? 1 : -1;
        int dy = -std::abs(y1 - y0);
        int sy = y0 < y1 ? 1 : -1;
        int err = dx + dy;
        const int half = thickness / 2;
        while (true) {
            if (thickness <= 1) {
                SetPixel(x0, y0, white);
            } else {
                FillRect(x0 - half, y0 - half, thickness, thickness, white);
            }
            if (x0 == x1 && y0 == y1) break;
            int e2 = 2 * err;
            if (e2 >= dy) {
                err += dy;
                x0 += sx;
            }
            if (e2 <= dx) {
                err += dx;
                y0 += sy;
            }
        }
    }

    // 水平扫描线三角形填充（替代逐像素三叉积遍历）
    void DrawTriangleFilled(int x0, int y0, int x1, int y1, int x2, int y2, bool white) {
        if (y0 > y1) { std::swap(x0, x1); std::swap(y0, y1); }
        if (y1 > y2) { std::swap(x1, x2); std::swap(y1, y2); }
        if (y0 > y1) { std::swap(x0, x1); std::swap(y0, y1); }
        if (y0 == y2) {
            FillHLine(std::min({x0, x1, x2}), std::max({x0, x1, x2}), y0, white);
            return;
        }
        const int total_h = y2 - y0;
        for (int i = 0; i <= total_h; ++i) {
            const int y = y0 + i;
            const bool second_half = (i > (y1 - y0)) || (y1 == y0);
            const int seg_h = second_half ? (y2 - y1) : (y1 - y0);
            const int ax = x0 + ((x2 - x0) * i) / total_h;
            int bx = x0;
            if (second_half) {
                bx = seg_h ? (x1 + ((x2 - x1) * (i - (y1 - y0))) / seg_h) : x1;
            } else {
                bx = seg_h ? (x0 + ((x1 - x0) * i) / seg_h) : x0;
            }
            FillHLine(ax, bx, y, white);
        }
    }

    // 解码下一 UTF-8 码点
    static uint32_t NextUtf8(const char*& p) {
        const unsigned char c0 = static_cast<unsigned char>(*p);
        if (c0 == 0) return 0;
        if (c0 < 0x80) {
            ++p;
            return c0;
        }
        if ((c0 & 0xE0) == 0xC0 && p[1]) {
            uint32_t cp = ((c0 & 0x1F) << 6) | (static_cast<unsigned char>(p[1]) & 0x3F);
            p += 2;
            return cp;
        }
        if ((c0 & 0xF0) == 0xE0 && p[1] && p[2]) {
            uint32_t cp = ((c0 & 0x0F) << 12) |
                          ((static_cast<unsigned char>(p[1]) & 0x3F) << 6) |
                          (static_cast<unsigned char>(p[2]) & 0x3F);
            p += 3;
            return cp;
        }
        if ((c0 & 0xF8) == 0xF0 && p[1] && p[2] && p[3]) {
            uint32_t cp = ((c0 & 0x07) << 18) |
                          ((static_cast<unsigned char>(p[1]) & 0x3F) << 12) |
                          ((static_cast<unsigned char>(p[2]) & 0x3F) << 6) |
                          (static_cast<unsigned char>(p[3]) & 0x3F);
            p += 4;
            return cp;
        }
        ++p;
        return '?';
    }

    static const SlotCnGlyph* FindCnGlyph(uint32_t cp) {
        size_t lo = 0;
        size_t hi = kSlotCnFont12Count;
        while (lo < hi) {
            size_t mid = lo + (hi - lo) / 2;
            if (kSlotCnFont12[mid].codepoint < cp) {
                lo = mid + 1;
            } else {
                hi = mid;
            }
        }
        if (lo < kSlotCnFont12Count && kSlotCnFont12[lo].codepoint == cp) {
            return &kSlotCnFont12[lo];
        }
        return nullptr;
    }

    int MeasureText(const char* text, int ascii_scale = 1) const {
        if (!text) return 0;
        int w = 0;
        const char* p = text;
        while (*p) {
            uint32_t cp = NextUtf8(p);
            if (cp < 0x80) {
                w += 6 * ascii_scale;
            } else {
                w += 13 * ascii_scale;
            }
        }
        return w;
    }

    // 混合绘制 ASCII (5x7 * scale) + UTF-8 中文 (12x12)
    void DrawText(int x, int y, const char* text, bool white, int ascii_scale = 1) {
        if (!text) return;
        int cx = x;
        const char* p = text;
        while (*p) {
            uint32_t cp = NextUtf8(p);
            if (cp < 0x80) {
                int idx = (cp >= 0x20 && cp <= 0x7E) ? static_cast<int>(cp - 0x20) : ('?' - 0x20);
                // 与 12px 中文行垂直居中对齐
                int ay = y + (ascii_scale == 1 ? 2 : 0);
                for (int col = 0; col < 5; ++col) {
                    const uint8_t bits = kAsciiFont5x7[idx][col];
                    for (int row = 0; row < 7; ++row) {
                        if (bits & (1 << row)) {
                            if (ascii_scale == 1) {
                                SetPixel(cx + col, ay + row, white);
                            } else {
                                FillRect(cx + col * ascii_scale, ay + row * ascii_scale,
                                         ascii_scale, ascii_scale, white);
                            }
                        }
                    }
                }
                cx += 6 * ascii_scale;
            } else {
                const SlotCnGlyph* g = FindCnGlyph(cp);
                if (g) {
                    for (int row = 0; row < 12; ++row) {
                        const uint16_t row_bits = g->rows[row];
                        for (int col = 0; col < 12; ++col) {
                            if (row_bits & (1u << (11 - col))) {
                                if (ascii_scale == 1) {
                                    SetPixel(cx + col, y + row, white);
                                } else {
                                    FillRect(cx + col * ascii_scale, y + row * ascii_scale,
                                             ascii_scale, ascii_scale, white);
                                }
                            }
                        }
                    }
                } else {
                    DrawRect(cx + 1, y + 1, 10, 10, 1, white);
                }
                cx += 13 * ascii_scale;
            }
        }
    }

    void DrawTextCentered(int cx, int y, const char* text, bool white, int ascii_scale = 1) {
        const int w = MeasureText(text, ascii_scale);
        DrawText(cx - w / 2, y, text, white, ascii_scale);
    }

    // 绘制极简高对比 1-bit Las Vegas 符号图标（居中于 cx, cy，box 为基准尺度 ~44 或 ~38）
    void DrawSymbol(int cx, int cy, int box, SlotSymbol sym, bool fg_black) {
        const bool fg = !fg_black;  // true=white, false=black
        const bool bg = !fg;
        const int r = box / 2 - 4;

        switch (sym) {
            case SlotSymbol::kSeven: {
                // 粗体街机 "7"（顶横 + 斜杠 + 内阴影高光线）
                const int w = box * 3 / 5;
                const int h = box * 2 / 3;
                const int x0 = cx - w / 2;
                const int y0 = cy - h / 2;
                FillRect(x0, y0, w, 6, fg);
                FillRect(x0, y0, 4, 9, fg);
                DrawLine(x0 + w - 4, y0 + 5, cx - 3, y0 + h - 2, 6, fg);
                // 内部白/反色细高光，更有立体街机感
                DrawLine(x0 + 2, y0 + 2, x0 + w - 3, y0 + 2, 1, bg);
                break;
            }
            case SlotSymbol::kDiamond: {
                // 多边形钻石 + 内部刻面线
                const int top_y = cy - r + 2;
                const int mid_y = cy - r / 3;
                const int bot_y = cy + r - 1;
                const int tw = r * 3 / 5;
                const int mw = r;
                DrawTriangleFilled(cx - tw, top_y, cx + tw, top_y, cx - mw, mid_y, fg);
                DrawTriangleFilled(cx + tw, top_y, cx + mw, mid_y, cx - tw, top_y, fg);
                DrawTriangleFilled(cx - mw, mid_y, cx + mw, mid_y, cx, bot_y, fg);
                // 刻面反色细线
                DrawLine(cx - mw + 2, mid_y, cx + mw - 2, mid_y, 1, bg);
                DrawLine(cx - tw / 2, top_y + 1, cx, bot_y - 3, 1, bg);
                DrawLine(cx + tw / 2, top_y + 1, cx, bot_y - 3, 1, bg);
                break;
            }
            case SlotSymbol::kBell: {
                // 金钟罩轮廓 + 底部钟舌
                DrawCircle(cx, cy - 2, r * 5 / 9, true, fg);
                FillRect(cx - r * 5 / 9, cy - 2, r * 10 / 9 + 1, r * 2 / 3, fg);
                FillRect(cx - r * 3 / 4, cy + r / 2 - 2, r * 3 / 2 + 1, 4, fg);
                DrawCircle(cx, cy - r * 3 / 4, 3, true, fg);
                DrawCircle(cx, cy + r * 3 / 4, 4, true, fg);
                // 钟面弧形反色高光
                DrawLine(cx - r / 3, cy - 4, cx - r / 3, cy + 3, 2, bg);
                break;
            }
            case SlotSymbol::kBar: {
                // 双层经典黑框 + 居中白字 BAR
                const int bw = box - 8;
                const int bh = box / 2 + 2;
                FillRect(cx - bw / 2, cy - bh / 2, bw, bh, fg);
                DrawRect(cx - bw / 2 + 2, cy - bh / 2 + 2, bw - 4, bh - 4, 1, bg);
                DrawTextCentered(cx, cy - 6, "BAR", bg, (box >= 48) ? 2 : 1);
                break;
            }
            case SlotSymbol::kStar: {
                // 双叠六角/五角星感像素图标（正倒双三角组成清晰星形）
                const int sr = r;
                DrawTriangleFilled(cx, cy - sr, cx - sr * 4 / 5, cy + sr / 2, cx + sr * 4 / 5, cy + sr / 2, fg);
                DrawTriangleFilled(cx, cy + sr, cx - sr * 4 / 5, cy - sr / 2, cx + sr * 4 / 5, cy - sr / 2, fg);
                DrawCircle(cx, cy, sr / 5, true, bg);
                break;
            }
            case SlotSymbol::kCherry: {
                // 双果实 + 人字形果梗 + 叶子
                const int cr = std::max(5, r / 2 - 1);
                DrawCircle(cx - cr - 1, cy + cr / 2 + 1, cr, true, fg);
                DrawCircle(cx + cr + 1, cy + cr / 2 + 3, cr, true, fg);
                // 反光点
                FillRect(cx - cr - 3, cy + cr / 2 - 1, 2, 2, bg);
                FillRect(cx + cr - 1, cy + cr / 2 + 1, 2, 2, bg);
                // 双果梗连向顶部叶柄
                DrawLine(cx - cr, cy, cx + 1, cy - r + 2, 2, fg);
                DrawLine(cx + cr + 1, cy + 2, cx + 1, cy - r + 2, 2, fg);
                FillRect(cx + 1, cy - r + 1, 7, 3, fg);
                break;
            }
            case SlotSymbol::kWild: {
                // 带圆角缺角徽章框 + 粗体 WILD
                const int bw = box - 8;
                const int bh = box / 2 + 6;
                DrawRect(cx - bw / 2, cy - bh / 2, bw, bh, 2, fg);
                FillRect(cx - bw / 2 + 3, cy - bh / 2 + 3, bw - 6, bh - 6, fg);
                DrawTextCentered(cx, cy - 4, "WILD", bg, 1);
                DrawTextCentered(cx, cy + 5, "*W*", bg, 1);
                break;
            }
            case SlotSymbol::kFree: {
                // 免费旋转徽章：黑框白底 + 顶部横幅 FREE + 底部 x2
                const int bw = box - 8;
                const int bh = box / 2 + 8;
                DrawRect(cx - bw / 2, cy - bh / 2, bw, bh, 2, fg);
                FillRect(cx - bw / 2 + 2, cy - bh / 2 + 2, bw - 4, 12, fg);
                DrawTextCentered(cx, cy - bh / 2 + 3, "FREE", bg, 1);
                DrawTextCentered(cx, cy + 2, "SPIN", fg, 1);
                break;
            }
            default:
                DrawTextCentered(cx, cy - 4, "?", fg, 1);
                break;
        }
    }

private:
    uint8_t* buf_;
    ClipRect clip_;
};

void DrawTopHintBar(Canvas& c, const SlotEngine& engine) {
    c.FillRect(0, 0, SlotRenderer::kWidth, 22, kBlack);
    // 顶部实体按键从左到右为 KEY - PWR - BOOT，左区提示 KEY，右区提示 BOOT
    const char* left_hint = "KEY:加注 双:换机 长:菜单";
    const char* center_hint = nullptr;
    const char* right_hint = "BOOT:转/停 双:自动";
    switch (engine.overlay()) {
        case SlotOverlay::kMenu:
            left_hint = "KEY:下一项 双/长:返回";
            right_hint = "BOOT:确认";
            break;
        case SlotOverlay::kPaytable:
            left_hint = "KEY:返回";
            center_hint = "赔率说明";
            right_hint = "BOOT:返回";
            break;
        case SlotOverlay::kBankrupt:
            left_hint = "KEY长按:菜单";
            center_hint = "资金归零!";
            right_hint = "BOOT:新开一局(1000)";
            break;
        case SlotOverlay::kNone:
        default:
            break;
    }
    if (left_hint != nullptr) {
        c.DrawText(8, 5, left_hint, kWhite, 1);
    }
    if (center_hint != nullptr) {
        c.DrawTextCentered(SlotRenderer::kWidth / 2, 5, center_hint, kWhite, 1);
    }
    if (right_hint != nullptr) {
        const int right_w = c.MeasureText(right_hint, 1);
        c.DrawText(SlotRenderer::kWidth - 8 - right_w, 5, right_hint, kWhite, 1);
    }
}

void DrawHudBar(Canvas& c, const SlotEngine& engine) {
    c.FillRect(0, 22, SlotRenderer::kWidth, 27, kWhite);
    c.FillRect(0, 49, SlotRenderer::kWidth, 1, kBlack);

    char buf[48];
    // 1. 余额 BAL（5 位数以上自动缩小字号或缩写，防止与 BET 重叠）
    c.DrawText(6, 26, "BAL", kBlack, 1);
    const int32_t disp_bal = engine.display_balance();
    if (disp_bal >= 10000000) {
        std::snprintf(buf, sizeof(buf), "%.1fM", static_cast<double>(disp_bal) / 1000000.0);
        c.DrawText(28, 30, buf, kBlack, 1);
    } else if (disp_bal >= 100000) {
        std::snprintf(buf, sizeof(buf), "%ld", static_cast<long>(disp_bal));
        c.DrawText(28, 30, buf, kBlack, 1);
    } else {
        std::snprintf(buf, sizeof(buf), "%ld", static_cast<long>(disp_bal));
        c.DrawText(28, 28, buf, kBlack, 2);
    }

    // 2. 押注 BET（或 FREE 免费旋转剩余）
    if (engine.machine_type() == SlotMachineType::kVegas5Line && engine.free_spins() > 0) {
        c.FillRect(126, 26, 84, 19, kBlack);
        std::snprintf(buf, sizeof(buf), "FREE:%u", static_cast<unsigned>(engine.free_spins()));
        c.DrawTextCentered(168, 30, buf, kWhite, 1);
    } else {
        c.DrawText(128, 26, "BET", kBlack, 1);
        std::snprintf(buf, sizeof(buf), "%d", engine.effective_bet());
        c.DrawText(150, 28, buf, kBlack, 2);
    }

    // 3. 本局中奖或最高记录（大额派彩自动缩小字号，避免撞上 AUTO 徽章）
    if (engine.last_win() > 0 && engine.state() == SlotState::kWinShow) {
        c.DrawText(214, 26, "WIN", kBlack, 1);
        const int32_t lw = engine.last_win();
        if (lw >= 10000000) {
            std::snprintf(buf, sizeof(buf), "+%.1fM", static_cast<double>(lw) / 1000000.0);
            c.DrawText(236, 30, buf, kBlack, 1);
        } else if (lw >= 10000) {
            std::snprintf(buf, sizeof(buf), "+%ld", static_cast<long>(lw));
            c.DrawText(236, 30, buf, kBlack, 1);
        } else {
            std::snprintf(buf, sizeof(buf), "+%ld", static_cast<long>(lw));
            c.DrawText(236, 28, buf, kBlack, 2);
        }
    } else {
        c.DrawText(214, 30, "TOP", kBlack, 1);
        const int32_t peak = engine.peak_balance();
        if (peak >= 10000000) {
            std::snprintf(buf, sizeof(buf), "%.1fM", static_cast<double>(peak) / 1000000.0);
        } else {
            std::snprintf(buf, sizeof(buf), "%ld", static_cast<long>(peak));
        }
        c.DrawText(236, 30, buf, kBlack, 1);
    }

    // 4. AUTO 徽章（激活时显示本轮剩余自动次数，50 局自动保护一目了然）
    if (engine.auto_spin()) {
        c.FillRect(318, 26, 38, 18, kBlack);
        std::snprintf(buf, sizeof(buf), "A:%d", engine.auto_spins_left());
        c.DrawTextCentered(337, 30, buf, kWhite, 1);
    } else {
        c.DrawRect(318, 26, 38, 18, 1, kBlack);
        c.DrawTextCentered(337, 30, "AUTO", kBlack, 1);
    }

    // 5. 音效图标 [SFX] / [MUTE]
    c.DrawRect(360, 26, 34, 18, 1, kBlack);
    // 简笔喇叭
    c.FillRect(365, 32, 3, 6, kBlack);
    c.DrawTriangleFilled(368, 32, 368, 37, 373, 29, kBlack);
    c.DrawTriangleFilled(368, 37, 373, 29, 373, 40, kBlack);
    if (engine.sfx_enabled()) {
        c.DrawLine(376, 32, 378, 35, 1, kBlack);
        c.DrawLine(378, 35, 376, 38, 1, kBlack);
        c.DrawLine(381, 30, 384, 35, 1, kBlack);
        c.DrawLine(384, 35, 381, 40, 1, kBlack);
    } else {
        c.DrawLine(376, 30, 386, 40, 2, kBlack);
        c.DrawLine(386, 30, 376, 40, 2, kBlack);
    }
}

void DrawClassic777Stage(Canvas& c, const SlotEngine& engine) {
    // 机台外壳（左侧留出 316 px，右侧留给机械拉杆）
    const int cab_x = 12;
    const int cab_y = 56;
    const int cab_w = 314;
    const int cab_h = 204;
    c.DrawRect(cab_x, cab_y, cab_w, cab_h, 2, kBlack);
    c.FillRect(cab_x + 2, cab_y + 2, cab_w - 4, 18, kBlack);
    c.DrawTextCentered(cab_x + cab_w / 2, cab_y + 5, "LAS VEGAS · CLASSIC 777", kWhite, 1);

    // 左右两侧跑马灯灯泡闪烁（避开中间标题文字，旋转或中奖时交替亮起）
    const uint32_t bulb_phase = (engine.anim_clock_ms() / 220u) & 1u;
    const bool marquee_active = (engine.state() == SlotState::kSpinning ||
                                 (engine.state() == SlotState::kWinShow && engine.last_win() > 0));
    static constexpr int kBulbOffsets[6] = {12, 26, 40, -40, -26, -12};
    for (int i = 0; i < 6; ++i) {
        const int bx = (kBulbOffsets[i] > 0) ? (cab_x + kBulbOffsets[i]) : (cab_x + cab_w + kBulbOffsets[i]);
        const bool lit = marquee_active ? ((i & 1) == static_cast<int>(bulb_phase)) : ((i & 1) == 0);
        c.DrawCircle(bx, cab_y + 11, 2, lit, kWhite);
    }

    // 3 个机械滚轮窗口
    const int reel_w = 90;
    const int reel_gap = 8;
    const int reel_y = 80;
    const int cell_h = 58;
    const int reel_h = cell_h * 3;  // 174
    const int start_x = cab_x + 14;
    const bool blink_on = ((engine.anim_clock_ms() / 240u) & 1u) == 0;
    const bool has_win = (engine.state() == SlotState::kWinShow && engine.last_win() > 0 && !engine.line_wins().empty());

    for (int r = 0; r < 3; ++r) {
        const int rx = start_x + r * (reel_w + reel_gap);
        const auto& rv = engine.reels()[r];

        c.DrawRect(rx, reel_y, reel_w, reel_h, 2, kBlack);
        c.SetClip(rx + 2, reel_y + 2, reel_w - 4, reel_h - 4);

        const int offset_y = rv.spinning
                                 ? static_cast<int>(rv.scroll_px)
                                 : static_cast<int>(rv.overshoot_px);

        // vis[3]=进入中的上方预备符号, vis[0]=上格, vis[1]=中格, vis[2]=下格
        for (int idx = 0; idx < 4; ++idx) {
            const int vis_slot = (idx == 0) ? 3 : (idx - 1);
            const int row_base = idx - 1;  // -1, 0, 1, 2
            const int cy = reel_y + row_base * cell_h + cell_h / 2 + offset_y;
            if (cy < reel_y - 30 || cy > reel_y + reel_h + 30) continue;

            c.DrawSymbol(rx + reel_w / 2, cy, 48, rv.vis[vis_slot], true);
            // 格间细分割线
            c.FillRect(rx + 6, reel_y + row_base * cell_h + offset_y, reel_w - 12, 1, kBlack);
        }

        // 旋转动态速度竖线（上下边缘）
        if (rv.spinning) {
            c.DrawLine(rx + 6, reel_y + 6, rx + 6, reel_y + reel_h - 6, 1, kBlack);
            c.DrawLine(rx + reel_w - 7, reel_y + 6, rx + reel_w - 7, reel_y + reel_h - 6, 1, kBlack);
            if (rv.tension) {
                // 听牌悬念框脉冲标记
                c.DrawRect(rx + 3, reel_y + 3, reel_w - 6, reel_h - 6, 2, kBlack);
            }
        }

        c.ResetClip();

        // 中奖单元格反白闪烁（樱桃只反白樱桃轴，三连反白全中行）
        if (has_win && blink_on) {
            const auto& w0 = engine.line_wins()[0];
            const bool cell_won = (w0.count == 3) || (rv.vis[1] == SlotSymbol::kCherry);
            if (cell_won) {
                c.InvertRect(rx + 3, reel_y + cell_h + 2, reel_w - 6, cell_h - 4);
            }
        }
    }

    // 中线赔付线左右三角指针（y = 80 + 58 + 29 = 167）
    const int center_y = reel_y + cell_h + cell_h / 2;
    c.DrawTriangleFilled(cab_x + 3, center_y - 7, cab_x + 3, center_y + 7, cab_x + 12, center_y, kBlack);
    c.DrawTriangleFilled(cab_x + cab_w - 3, center_y - 7, cab_x + cab_w - 3, center_y + 7,
                         cab_x + cab_w - 12, center_y, kBlack);
    c.DrawRect(start_x - 3, reel_y + cell_h, reel_w * 3 + reel_gap * 2 + 6, cell_h, 2, kBlack);

    // 右侧机械拉杆机构（x = 326..392）
    const int hub_x = cab_x + cab_w;
    const int hub_y = 148;
    c.FillRect(hub_x, hub_y, 18, 40, kBlack);
    c.FillRect(hub_x + 3, hub_y + 5, 10, 30, kWhite);

    const float p = engine.lever_progress();
    const int ball_y = 84 + static_cast<int>(p * 142.0f);
    const int ball_x = 368;
    const int pivot_x = hub_x + 16;
    const int pivot_y = hub_y + 20;
    c.DrawLine(pivot_x, pivot_y, ball_x, ball_y, 5, kBlack);
    c.DrawLine(pivot_x, pivot_y, ball_x, ball_y, 1, kWhite);
    c.DrawCircle(ball_x, ball_y, 14, true, kBlack);
    c.DrawCircle(ball_x - 4, ball_y - 4, 3, true, kWhite);
    c.DrawTextCentered(368, 246, p > 0.1f ? "PULL!" : "PULL", kBlack, 1);
}

void DrawVegas5LineStage(Canvas& c, const SlotEngine& engine) {
    const int cab_x = 24;
    const int cab_y = 56;
    const int cab_w = 352;
    const int cab_h = 204;
    c.DrawRect(cab_x, cab_y, cab_w, cab_h, 2, kBlack);
    c.FillRect(cab_x + 2, cab_y + 2, cab_w - 4, 16, kBlack);
    c.DrawTextCentered(cab_x + cab_w / 2, cab_y + 4,
                       engine.last_spin_was_free() ? "VEGAS 5-LINE · FREE SPIN x2!" : "LAS VEGAS · 5-LINE VIDEO SLOT",
                       kWhite, 1);

    const int reel_w = 64;
    const int reel_gap = 5;
    const int start_x = cab_x + 6;  // 6 + 64*5 + 5*4 + 6 = 352!
    const int reel_y = 76;
    const int cell_h = 58;
    const int reel_h = cell_h * 3;  // 174 (y=76..250)

    const bool has_win = (engine.state() == SlotState::kWinShow && !engine.line_wins().empty());
    const int active_idx = has_win ? engine.active_win_highlight_index() : -1;
    const SlotLineWin* active_win = (active_idx >= 0) ? &engine.line_wins()[active_idx] : nullptr;
    const bool blink_on = ((engine.anim_clock_ms() / 240u) & 1u) == 0;

    // 左右两侧 1..5 赔付线标（分别对应：2上横、4V形、1中横、5倒V、3下横的纵位参考）
    static constexpr int kBadgeLineIds[5] = {2, 4, 1, 5, 3};
    static constexpr int kBadgeY[5] = {86, 120, 154, 188, 222};
    for (int i = 0; i < 5; ++i) {
        const int lid = kBadgeLineIds[i];
        bool line_won = false;
        for (const auto& w : engine.line_wins()) {
            if (!w.is_scatter && w.line_index == lid) line_won = true;
        }
        const bool highlight = (active_win && !active_win->is_scatter && active_win->line_index == lid) ||
                               (line_won && blink_on);
        char num_str[2] = {static_cast<char>('0' + lid), '\0'};
        for (int side = 0; side < 2; ++side) {
            const int bx = (side == 0) ? 4 : 380;
            if (highlight) {
                c.FillRect(bx, kBadgeY[i], 16, 18, kBlack);
                c.DrawTextCentered(bx + 8, kBadgeY[i] + 3, num_str, kWhite, 1);
            } else {
                c.DrawRect(bx, kBadgeY[i], 16, 18, 1, kBlack);
                c.DrawTextCentered(bx + 8, kBadgeY[i] + 3, num_str, kBlack, 1);
            }
        }
    }

    // 5 列滚轮绘制
    for (int r = 0; r < 5; ++r) {
        const int rx = start_x + r * (reel_w + reel_gap);
        const auto& rv = engine.reels()[r];

        c.DrawRect(rx, reel_y, reel_w, reel_h, 1, kBlack);
        c.SetClip(rx + 1, reel_y + 1, reel_w - 2, reel_h - 2);

        const int offset_y = rv.spinning
                                 ? static_cast<int>(rv.scroll_px)
                                 : static_cast<int>(rv.overshoot_px);

        for (int idx = 0; idx < 4; ++idx) {
            const int vis_slot = (idx == 0) ? 3 : (idx - 1);
            const int row_base = idx - 1;
            const int cy = reel_y + row_base * cell_h + cell_h / 2 + offset_y;
            if (cy < reel_y - 30 || cy > reel_y + reel_h + 30) continue;

            c.DrawSymbol(rx + reel_w / 2, cy, 42, rv.vis[vis_slot], true);
            c.FillRect(rx + 4, reel_y + row_base * cell_h + offset_y, reel_w - 8, 1, kBlack);
        }

        if (rv.spinning && rv.tension) {
            c.DrawRect(rx + 2, reel_y + 2, reel_w - 4, reel_h - 4, 2, kBlack);
        }

        c.ResetClip();
    }

    // 轮播绘制当前高亮的获奖赔付线或 Scatter 单元格
    if (active_win) {
        if (active_win->is_scatter) {
            if (blink_on) {
                for (int r = 0; r < 5; ++r) {
                    for (int row = 0; row < 3; ++row) {
                        if (engine.reels()[r].vis[row] == SlotSymbol::kFree) {
                            const int rx = start_x + r * (reel_w + reel_gap);
                            const int ry = reel_y + row * cell_h;
                            c.InvertRect(rx + 2, ry + 2, reel_w - 4, cell_h - 4);
                        }
                    }
                }
            }
        } else {
            const int li = active_win->line_index - 1;
            const auto& line_rows = SlotEngine::kVegasPaylines[li];
            for (int r = 0; r < 4; ++r) {
                const int cx0 = start_x + r * (reel_w + reel_gap) + reel_w / 2;
                const int cy0 = reel_y + line_rows[r] * cell_h + cell_h / 2;
                const int cx1 = start_x + (r + 1) * (reel_w + reel_gap) + reel_w / 2;
                const int cy1 = reel_y + line_rows[r + 1] * cell_h + cell_h / 2;
                c.DrawLine(cx0, cy0, cx1, cy1, 3, kBlack);
                c.DrawLine(cx0, cy0, cx1, cy1, 1, kWhite);
            }
            if (blink_on) {
                for (int r = 0; r < active_win->count; ++r) {
                    const int rx = start_x + r * (reel_w + reel_gap);
                    const int ry = reel_y + line_rows[r] * cell_h;
                    c.DrawRect(rx + 2, ry + 2, reel_w - 4, cell_h - 4, 3, kBlack);
                }
            }
        }
    }
}

void DrawBigWinParticles(Canvas& c, const SlotEngine& engine) {
    if (engine.state() != SlotState::kWinShow || !engine.is_big_win() ||
        engine.overlay() != SlotOverlay::kNone) {
        return;
    }
    // 8 枚确定性下落像素金币
    const uint32_t t = engine.anim_clock_ms();
    static constexpr int kCoinX[8] = {38, 86, 134, 182, 230, 278, 326, 366};
    for (int i = 0; i < 8; ++i) {
        const int cy = 62 + static_cast<int>((t / 6 + i * 37u) % 190u);
        c.DrawCircle(kCoinX[i], cy, 7, true, kWhite);
        c.DrawCircle(kCoinX[i], cy, 7, false, kBlack);
        c.FillRect(kCoinX[i] - 1, cy - 3, 2, 6, kBlack);
    }

    // 顶部集中大奖横幅，保留下方滚轮可视
    c.FillRect(84, 52, 232, 24, kBlack);
    c.DrawRect(86, 54, 228, 20, 1, kWhite);
    char win_buf[48];
    const bool is_jackpot = (engine.last_bet() > 0 && engine.last_win() >= engine.last_bet() * 40);
    std::snprintf(win_buf, sizeof(win_buf), "%s +%ld!",
                  is_jackpot ? "JACKPOT" : "BIG WIN",
                  static_cast<long>(engine.last_win()));
    c.DrawTextCentered(SlotRenderer::kWidth / 2, 57, win_buf, kWhite, 2);
}

void DrawBottomTicker(Canvas& c, const SlotEngine& engine) {
    c.FillRect(0, 266, SlotRenderer::kWidth, 1, kBlack);
    c.FillRect(0, 267, SlotRenderer::kWidth, 33, kWhite);

    const char* mode_tag = (engine.machine_type() == SlotMachineType::kClassic777) ? "经典777" : "5线VEGAS";
    c.FillRect(6, 273, 58, 20, kBlack);
    c.DrawTextCentered(35, 277, mode_tag, kWhite, 1);

    c.SetClip(70, 268, 324, 30);
    // 多线同时中奖时，随高亮线路同步播报当前高亮线明细与总派彩
    if (engine.state() == SlotState::kWinShow && engine.line_wins().size() > 1) {
        const int idx = engine.active_win_highlight_index();
        if (idx >= 0 && idx < static_cast<int>(engine.line_wins().size())) {
            const auto& w = engine.line_wins()[idx];
            char dyn_buf[96];
            if (w.is_scatter) {
                std::snprintf(dyn_buf, sizeof(dyn_buf), "SCATTER %dx +%ld (总+%ld)",
                              w.count, static_cast<long>(w.payout), static_cast<long>(engine.last_win()));
            } else {
                static constexpr const char* kLineShapes[5] = {"中", "上", "下", "V", "倒V"};
                const char* shape = (w.line_index >= 1 && w.line_index <= 5) ? kLineShapes[w.line_index - 1] : "?";
                std::snprintf(dyn_buf, sizeof(dyn_buf), "L%d(%s) %sx%d +%ld (总+%ld)",
                              w.line_index, shape, SlotEngine::SymbolName(w.symbol), w.count,
                              static_cast<long>(w.payout), static_cast<long>(engine.last_win()));
            }
            c.DrawText(72, 277, dyn_buf, kBlack, 1);
            c.ResetClip();
            return;
        }
    }
    c.DrawText(72, 277, engine.status_message().c_str(), kBlack, 1);
    c.ResetClip();
}

void DrawMenuOverlay(Canvas& c, const SlotEngine& engine) {
    const int bx = 46;
    const int by = 52;
    const int bw = 308;
    const int bh = 212;
    c.FillRect(bx, by, bw, bh, kWhite);
    c.DrawRect(bx, by, bw, bh, 3, kBlack);
    c.FillRect(bx + 3, by + 3, bw - 6, 24, kBlack);
    c.DrawTextCentered(bx + bw / 2, by + 9, "LAS VEGAS 老虎机菜单", kWhite, 1);

    const char* machine_str = (engine.machine_type() == SlotMachineType::kClassic777)
                                  ? "当前: 经典777 -> 切5线"
                                  : "当前: 5线VEGAS -> 切777";
    char auto_str[40];
    std::snprintf(auto_str, sizeof(auto_str), "自动拉杆: %s", engine.auto_spin() ? "开启" : "关闭");
    char sfx_str[40];
    std::snprintf(sfx_str, sizeof(sfx_str), "游戏音效: %s", engine.sfx_enabled() ? "开启" : "静音");

    const char* labels[SlotEngine::kMenuCount] = {
        sfx_str,
        machine_str,
        auto_str,
        "新开一局 (重置 1000)",
        "查看赔率与规则说明",
        "退出回小智首页",
        "切到无线投屏页",
        "返回老虎机游戏",
    };

    const int row_y0 = by + 30;
    const int row_h = 22;
    for (int i = 0; i < SlotEngine::kMenuCount; ++i) {
        const int ry = row_y0 + i * row_h;
        const bool sel = (i == engine.menu_cursor());
        if (sel) {
            c.FillRect(bx + 10, ry, bw - 20, row_h - 2, kBlack);
            c.DrawText(bx + 18, ry + 4, ">", kWhite, 1);
            c.DrawText(bx + 30, ry + 4, labels[i], kWhite, 1);
        } else {
            c.DrawText(bx + 30, ry + 4, labels[i], kBlack, 1);
        }
    }
}

void DrawPaytableOverlay(Canvas& c) {
    const int bx = 14;
    const int by = 52;
    const int bw = 372;
    const int bh = 212;
    c.FillRect(bx, by, bw, bh, kWhite);
    c.DrawRect(bx, by, bw, bh, 3, kBlack);
    c.FillRect(bx + 3, by + 3, bw - 6, 22, kBlack);
    c.DrawTextCentered(bx + bw / 2, by + 8, "LAS VEGAS 赔率与规则说明", kWhite, 1);

    // 左侧：经典 777
    c.DrawRect(bx + 8, by + 30, 174, 154, 1, kBlack);
    c.FillRect(bx + 8, by + 30, 174, 18, kBlack);
    c.DrawTextCentered(bx + 95, by + 33, "经典 777 (1线)", kWhite, 1);
    c.DrawText(bx + 16, by + 54,  "7 - 7 - 7      : x100", kBlack, 1);
    c.DrawText(bx + 16, by + 72,  "3连 钻         : x40",  kBlack, 1);
    c.DrawText(bx + 16, by + 90,  "3连 铃         : x20",  kBlack, 1);
    c.DrawText(bx + 16, by + 108, "3连 BAR        : x15",  kBlack, 1);
    c.DrawText(bx + 16, by + 126, "3连 星         : x10",  kBlack, 1);
    c.DrawText(bx + 16, by + 144, "樱桃 3 / 2 / 1 : x8/3/1", kBlack, 1);
    c.DrawText(bx + 16, by + 164, "押注: 10/20/50/100", kBlack, 1);

    // 右侧：5 线 Vegas
    c.DrawRect(bx + 190, by + 30, 174, 154, 1, kBlack);
    c.FillRect(bx + 190, by + 30, 174, 18, kBlack);
    c.DrawTextCentered(bx + 277, by + 33, "5线 VEGAS (3/4/5连)", kWhite, 1);
    c.DrawText(bx + 196, by + 54,  "WILD  : x25/60/150", kBlack, 1);
    c.DrawText(bx + 196, by + 72,  "7     : x15/40/100", kBlack, 1);
    c.DrawText(bx + 196, by + 90,  "钻/铃 : x10~60 / 8~45", kBlack, 1);
    c.DrawText(bx + 196, by + 108, "BAR/星: x6~35 / 4~20", kBlack, 1);
    c.DrawText(bx + 196, by + 126, "樱桃  : x3 / 6 / 15", kBlack, 1);
    c.DrawText(bx + 196, by + 144, "WILD百搭除FREE任意图标", kBlack, 1);
    c.DrawText(bx + 196, by + 164, "赔付线: 中/上/下/V/倒V", kBlack, 1);

    c.DrawTextCentered(bx + bw / 2, by + 191,
                       "FREE任意3/4/5个送5/8/12次免费旋转(线奖x2)", kBlack, 1);
}

void DrawBankruptOverlay(Canvas& c, const SlotEngine& engine) {
    const int bx = 56;
    const int by = 78;
    const int bw = 288;
    const int bh = 144;
    c.FillRect(bx, by, bw, bh, kWhite);
    c.DrawRect(bx, by, bw, bh, 3, kBlack);
    c.FillRect(bx + 3, by + 3, bw - 6, 28, kBlack);
    c.DrawTextCentered(bx + bw / 2, by + 11, "资金已归零!", kWhite, 1);

    char buf[48];
    std::snprintf(buf, sizeof(buf), "历史最高余额: %ld", static_cast<long>(engine.peak_balance()));
    c.DrawTextCentered(bx + bw / 2, by + 46, buf, kBlack, 1);

    std::snprintf(buf, sizeof(buf), "总局数: %lu", static_cast<unsigned long>(engine.total_spins()));
    c.DrawTextCentered(bx + bw / 2, by + 68, buf, kBlack, 1);

    c.FillRect(bx + 34, by + 96, bw - 68, 30, kBlack);
    c.DrawTextCentered(bx + bw / 2, by + 105, "短按 BOOT: 新开一局 (1000)", kWhite, 1);
}

}  // namespace

void SlotRenderer::Render(const SlotEngine& engine, uint8_t* out_buf) {
    if (!out_buf) return;
    Canvas c(out_buf);
    c.Clear(kWhite);

    DrawTopHintBar(c, engine);
    DrawHudBar(c, engine);

    if (engine.machine_type() == SlotMachineType::kClassic777) {
        DrawClassic777Stage(c, engine);
    } else {
        DrawVegas5LineStage(c, engine);
    }

    DrawBigWinParticles(c, engine);
    DrawBottomTicker(c, engine);

    switch (engine.overlay()) {
        case SlotOverlay::kMenu:
            DrawMenuOverlay(c, engine);
            break;
        case SlotOverlay::kPaytable:
            DrawPaytableOverlay(c);
            break;
        case SlotOverlay::kBankrupt:
            DrawBankruptOverlay(c, engine);
            break;
        case SlotOverlay::kNone:
        default:
            break;
    }
}
