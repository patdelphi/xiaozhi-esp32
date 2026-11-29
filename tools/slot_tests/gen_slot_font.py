#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
程序说明：为 Waveshare ESP32-S3-RLCD-4.2 老虎机画面生成 12x12 单色 1-bit 中文字库头文件。
自动扫描 slot_engine.cc / slot_renderer.cc 中出现的非 ASCII 字符并叠加基础字符集，
通过 Windows 系统字体渲染为 12x12 位图（每字 24 字节，按 Unicode 码点升序排列便于二分查找）。
"""

import re
from pathlib import Path
from PIL import Image, ImageDraw, ImageFont

BASE_CHARS = (
    "转停双击自动加注换机长按菜单选下一项确认返回赔率说明短或游戏"
    "资金归零新开局祝你好运剩余次中奖最高含百搭送免费旋转轴速滚动"
    "听牌悬念关注最后恭喜共合计命中差点再拉试未历史总局数"
    "老虎机设置退出回小智首页切到无线投屏经典开关静音超级大奖"
    "连钻铃星樱桃任意符号位置线倒破产重重置查看规则每"
    "！，。·（）"
)

FONT_CANDIDATES = [
    r"C:\Windows\Fonts\simsun.ttc",
    r"C:\Windows\Fonts\msyh.ttc",
    r"C:\Windows\Fonts\simhei.ttf",
]


def extract_string_literals(text: str) -> list[str]:
    """按 C/C++ 词法扫描源码，准确提取双引号字符串字面量（跳过 // 与 /* */ 注释中的引号）。"""
    out: list[str] = []
    i = 0
    n = len(text)
    while i < n:
        c = text[i]
        if c == "/" and i + 1 < n and text[i + 1] == "/":
            i += 2
            while i < n and text[i] != "\n":
                i += 1
        elif c == "/" and i + 1 < n and text[i + 1] == "*":
            i += 2
            while i + 1 < n and not (text[i] == "*" and text[i + 1] == "/"):
                i += 1
            i += 2
        elif c == '"':
            i += 1
            buf: list[str] = []
            while i < n and text[i] != '"':
                if text[i] == "\\" and i + 1 < n:
                    buf.append(text[i : i + 2])
                    i += 2
                else:
                    buf.append(text[i])
                    i += 1
            i += 1
            out.append("".join(buf))
        else:
            i += 1
    return out


def collect_chars(repo_root: Path) -> list[str]:
    chars = set(BASE_CHARS)
    board_dir = repo_root / "main" / "boards" / "waveshare" / "esp32-s3-rlcd-4.2" / "managers"
    for name in ("slot_engine.cc", "slot_renderer.cc"):
        path = board_dir / name
        if path.exists():
            text = path.read_text(encoding="utf-8", errors="ignore")
            for lit in extract_string_literals(text):
                for ch in lit:
                    if ord(ch) > 0x7F and ch not in ("\r", "\n", "\t", " "):
                        chars.add(ch)
    filtered = sorted(c for c in chars if ord(c) >= 0x80)
    return filtered


def find_font() -> ImageFont.FreeTypeFont:
    for p in FONT_CANDIDATES:
        if Path(p).exists():
            # SimSun/SimHei 在 12px 下点阵清晰度最高
            return ImageFont.truetype(p, 12)
    raise FileNotFoundError("未找到可用的 Windows 中文字体文件")


def render_glyph_12x12(font: ImageFont.FreeTypeFont, ch: str) -> list[int]:
    canvas = Image.new("L", (16, 16), 0)
    draw = ImageDraw.Draw(canvas)
    bbox = draw.textbbox((0, 0), ch, font=font)
    w = max(1, bbox[2] - bbox[0])
    h = max(1, bbox[3] - bbox[1])
    x = (12 - w) // 2 - bbox[0]
    y = (12 - h) // 2 - bbox[1]
    draw.text((x, y), ch, fill=255, font=font)

    rows: list[int] = []
    for row in range(12):
        bits = 0
        for col in range(12):
            val = canvas.getpixel((col, row))
            if val >= 110:
                bits |= 1 << (11 - col)
        rows.append(bits)
    return rows


def main() -> None:
    repo_root = Path(__file__).resolve().parents[2]
    out_path = (
        repo_root
        / "main"
        / "boards"
        / "waveshare"
        / "esp32-s3-rlcd-4.2"
        / "managers"
        / "slot_font_cn.h"
    )
    font = find_font()
    chars = collect_chars(repo_root)

    lines = [
        "/*",
        " * 程序说明：老虎机专用 12x12 单色 1-bit 中文字库（由 gen_slot_font.py 自动生成）",
        " */",
        "",
        "#ifndef SLOT_FONT_CN_H_",
        "#define SLOT_FONT_CN_H_",
        "",
        "#include <cstddef>",
        "#include <cstdint>",
        "",
        "struct SlotCnGlyph {",
        "    uint32_t codepoint;",
        "    uint16_t rows[12];  // bit11..bit0 对应从左到右 12 像素",
        "};",
        "",
        f"static constexpr SlotCnGlyph kSlotCnFont12[] = {{",
    ]

    for ch in chars:
        rows = render_glyph_12x12(font, ch)
        row_hex = ", ".join(f"0x{r:03X}" for r in rows)
        lines.append(f"    {{0x{ord(ch):04X}u, {{{row_hex}}}}},  // {ch}")

    lines.extend([
        "};",
        "",
        "static constexpr size_t kSlotCnFont12Count = sizeof(kSlotCnFont12) / sizeof(kSlotCnFont12[0]);",
        "",
        "#endif  // SLOT_FONT_CN_H_",
        "",
    ])

    content = "\r\n".join(lines)
    out_path.write_bytes(b"\xef\xbb\xbf" + content.encode("utf-8"))
    print(f"Generated {out_path} with {len(chars)} glyphs")


if __name__ == "__main__":
    main()
