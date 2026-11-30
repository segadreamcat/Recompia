// SPDX-License-Identifier: GPL-3.0-or-later
#include "input/pkp_vr_prompt_icons.h"
#include "ui/pkp_bitmap_font.h"
#include <algorithm>
#include <cmath>
namespace nxrt::games::pkp::vr_prompt_icons {
namespace {
constexpr const char* names[] = {"left", "right", "up", "down", "y",  "a",  "x",  "b",  "both",
                                 "menu", "lg",    "rg", "lt",   "rt", "lc", "rc", "ls", "rs"};
constexpr const char* labels[] = {"LS CLICK+LEFT", "LS CLICK+RIGHT", "LS CLICK+UP", "LS CLICK+DOWN", "L Y",    "R A",       "L X",
                                  "R B",           "BOTH STICKS",    "L MENU",      "L GRIP",        "R GRIP", "L TRIGGER", "R TRIGGER",
                                  "L STICK CLICK", "R STICK CLICK",  "L STICK",     "R STICK"};
} // namespace
std::string icon(int slot, bool reach) {
    return slot < 0 || slot >= 18 ? "" : std::string("@quest:") + (slot == 6 && reach ? "bag" : names[slot]);
}
std::string label(int slot, bool reach) { return slot < 0 || slot >= 18 ? "" : slot == 6 && reach ? "REACH BACK + GRIP" : labels[slot]; }
prompt_icons::Image make(std::string_view name) {
    prompt_icons::Image im;
    im.tried = true;
    im.w = im.h = 128;
    im.rgba.resize(128 * 128 * 4);
    auto pixel = [&](int x, int y, int c) {
        if (x < 0 || y < 0 || x >= 128 || y >= 128)
            return;
        auto* p = &im.rgba[(y * 128 + x) * 4];
        p[0] = p[1] = p[2] = static_cast<uint8_t>(c);
        p[3] = 255;
    };
    const bool button = name == "a" || name == "b" || name == "x" || name == "y";
    for (int y = 6; y < 122; ++y)
        for (int x = 6; x < 122; ++x) {
            const float dx = std::max(std::fabs(x - 63.5f) - (button ? 0.f : 43.f), 0.f),
                        dy = std::max(std::fabs(y - 63.5f) - (button ? 0.f : 43.f), 0.f);
            if (dx * dx + dy * dy < (button ? 57.f * 57.f : 14.f * 14.f))
                pixel(x, y, 245);
        }
    auto text = [&](std::string_view t, int top, int scale) {
        int left = (128 - static_cast<int>(t.size() * 6 - 1) * scale) / 2;
        for (char c : t) {
            auto g = bitmap_font::glyph(c);
            for (int y = 0; y < 7; ++y)
                for (int x = 0; x < 5; ++x)
                    if ((g >> ((6 - y) * 5)) & (16u >> x))
                        for (int j = 0; j < scale; ++j)
                            for (int i = 0; i < scale; ++i)
                                pixel(left + x * scale + i, top + y * scale + j, 30);
            left += 6 * scale;
        }
    };
    if (button) {
        text(name, 42, 7);
        text(name == "a" || name == "b" ? "R" : "L", 15, 2);
    } else if (name == "lt" || name == "rt" || name == "lg" || name == "rg") {
        text(name.substr(0, 1), 22, 4);
        text(name[1] == 't' ? "TRIG" : "GRIP", 65, 4);
    } else if (name == "menu") {
        for (int i = 0; i < 3; ++i)
            for (int y = 37 + i * 22; y < 45 + i * 22; ++y)
                for (int x = 33; x < 95; ++x)
                    pixel(x, y, 30);
        text("L", 15, 2);
    } else if (name == "bag") {
        text("BACK", 27, 4);
        text("GRIP", 70, 4);
    } else if (name == "both") {
        text("L+R", 27, 4);
        text("CLICK", 72, 3);
    } else if (name == "ls" || name == "rs" || name == "lc" || name == "rc") {
        text(name.substr(0, 1), 21, 4);
        text(name[1] == 'c' ? "CLICK" : "STICK", 67, 3);
    } else {
        text("LS", 20, 4);
        const char* t = name == "left" ? "<" : name == "right" ? ">" : name == "up" ? "UP" : "DOWN";
        text(t, 65, name == "down" ? 4 : 5);
    }
    return im;
}
} // namespace nxrt::games::pkp::vr_prompt_icons
