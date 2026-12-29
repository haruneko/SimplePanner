// ui/gen_layout.py が ui/mock.html から作る。手で直さない。
#pragma once

#include <cstdint>

namespace spn::gui::layout {

struct Color {
    std::uint8_t r, g, b;
};

inline constexpr double kWidth = 600;
inline constexpr double kHeight = 368;
inline constexpr double kLowerY = 334;
inline constexpr char kFont[] = "Tahoma";

namespace color {
inline constexpr Color body{0xd8, 0xd0, 0xc0};
inline constexpr Color bodyLight{0xeb, 0xe5, 0xd9};
inline constexpr Color bodyShade{0xa3, 0x9b, 0x8c};
inline constexpr Color panel{0xcb, 0xc3, 0xb4};
inline constexpr Color lower{0xbc, 0xb8, 0xb0};
inline constexpr Color groove{0x5a, 0x55, 0x4d};
inline constexpr Color print{0x3a, 0x41, 0x56};
inline constexpr Color printSoft{0x66, 0x6c, 0x7c};
inline constexpr Color knob{0x4a, 0x4d, 0x55};
inline constexpr Color knobEdge{0x2f, 0x32, 0x39};
inline constexpr Color pointer{0xf2, 0xed, 0xe2};
inline constexpr Color slot{0x26, 0x28, 0x2e};
inline constexpr Color slotMark{0x5d, 0x61, 0x6b};
inline constexpr Color slotText{0xe6, 0xdc, 0xc6};
}  // namespace color

struct Title {
    double x;
    double y;
    double size;
    const char* solid;
    const char* striped;
};
inline constexpr Title kTitle[] = {
    {24, 46, 26, "Simple", "Panner"},
};

struct Louver {
    double x;
    double y;
    double w;
    int lines;
    double pitch;
};
inline constexpr Louver kLouver[] = {
    {328, 20, 248, 6, 6},
};

struct Panel {
    double x;
    double y;
    double w;
    double h;
};
inline constexpr Panel kPanel[] = {
    {24, 72, 552, 122},
    {24, 202, 552, 122},
};

struct Side {
    double x;
    double y;
    double size;
    const char* letter;
    const char* sub;
};
inline constexpr Side kSide[] = {
    {58, 136, 40, "L", "INPUT"},
    {58, 266, 40, "R", "INPUT"},
};

struct Knob {
    int param;
    double x;
    double y;
    double w;
    double h;
    const char* label;
};
inline constexpr Knob kKnob[] = {
    {100, 104, 88, 64, 64, "Gain"},
    {102, 468, 88, 64, 64, "Delay"},
    {200, 104, 218, 64, 64, "Gain"},
    {202, 468, 218, 64, 64, "Delay"},
};

struct Pan {
    int param;
    double x;
    double y;
    double w;
    double h;
    double thumb;
    const char* label;
};
inline constexpr Pan kPan[] = {
    {101, 198, 118, 240, 24, 24, "Pan"},
    {201, 198, 248, 240, 24, 24, "Pan"},
};

struct Hint {
    double x;
    double y;
    double size;
    const char* text;
};
inline constexpr Hint kHint[] = {
    {300, 355, 11, "Drag / Wheel: adjust     Shift: fine     Double-click: reset     Right-click: type a value"},
};

// 数値の入力欄が出る場所。値の表示にちょうど重なる。
inline constexpr double kEntryTextSize = 12;
struct EntryRect {
    int param;
    double x;
    double y;
    double w;
    double h;
};
inline constexpr EntryRect kEntryRect[] = {
    {100, 98, 169, 76, 18},
    {101, 280, 169, 76, 18},
    {102, 462, 169, 76, 18},
    {200, 98, 299, 76, 18},
    {201, 280, 299, 76, 18},
    {202, 462, 299, 76, 18},
};

}  // namespace spn::gui::layout
