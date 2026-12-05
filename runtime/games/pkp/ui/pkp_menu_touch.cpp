// SPDX-License-Identifier: GPL-3.0-or-later
#include "ui/pkp_menu_touch.h"
#include "nxrt/input_source.h"
#include "nxrt/log.h"
#include "nxrt/qpc.h"
#include "ui/pkp_key_guide.h"
#include "ui/pkp_menu_internal.h"
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>
namespace nxrt::games::pkp::menu_touch {
namespace {
struct Touch {
    bool pending = false;
    float x = 0, y = 0;
    uint64_t expected = 0, target = 0, deadline = 0, next = 0, until = 0, pulse = 0;
    uint32_t layout = 0, sub = 0;
    int steps = 0, confirmations = 0;
    bool select_only = false;
};
struct State {
    std::mutex mutex;
    std::atomic<bool> enabled{false}, home{false};
    std::atomic<uint64_t> pad_buttons{0}, pad_until{0};
    Touch touch;
    bool phone = false, dialogue = false, bag = false, crafting = false;
    std::vector<Target> targets;
} g;
} // namespace
bool phone_home() { return g.home.load(std::memory_order_relaxed); }
void set_active(bool active) {
    std::lock_guard lock(g.mutex);
    g.phone = active;
    g.enabled.store(g.phone || g.dialogue || g.bag || g.crafting);
    key_guide::enable_taps(g.phone || g.dialogue || g.bag || g.crafting);
    if (!active)
        g.home.store(false);
}
void set_dialogue_active(bool active) {
    std::lock_guard lock(g.mutex);
    g.dialogue = active;
    g.enabled.store(g.phone || g.dialogue || g.bag || g.crafting);
    key_guide::enable_taps(g.phone || g.dialogue || g.bag || g.crafting);
    if (!active && !g.phone && !g.bag && !g.crafting) {
        g.touch = {};
        g.targets.clear();
        g.pad_until.store(0);
        g.pad_buttons.store(0);
    }
}
void set_bag_active(bool active) {
    std::lock_guard lock(g.mutex);
    if (g.bag == active)
        return;
    g.bag = active;
    g.enabled.store(g.phone || g.dialogue || g.bag || g.crafting);
    key_guide::enable_taps(g.phone || g.dialogue || g.bag || g.crafting);
    if (!active && !g.phone && !g.dialogue && !g.crafting) {
        g.targets.clear();
        g.touch = {};
        g.pad_until.store(0);
        g.pad_buttons.store(0);
    }
}
void set_crafting_active(bool active) {
    std::lock_guard lock(g.mutex);
    if (g.crafting == active) return;
    g.crafting = active;
    const bool enabled = g.phone || g.dialogue || g.bag || g.crafting;
    g.enabled.store(enabled);
    key_guide::enable_taps(enabled);
    if (!enabled) { g.touch = {}; g.targets.clear(); g.pad_until.store(0); g.pad_buttons.store(0); }
}
size_t targets(Target* out, size_t capacity) {
    std::lock_guard lock(g.mutex);
    const auto n = std::min(capacity, g.targets.size());
    std::copy_n(g.targets.data(), n, out);
    return n;
}
void cancel() {
    std::lock_guard lock(g.mutex);
    g.touch = {};
    g.pad_until.store(0);
    g.pad_buttons.store(0);
}
bool request(float x, float y, uint64_t expected, bool confirm) {
    if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || x > 1920 || y < 0 || y > 1080)
        return false;
    std::lock_guard lock(g.mutex);
    if (!g.enabled.load())
        return false;
    g.touch = {};
    g.touch.pending = true;
    g.touch.expected = expected;
    g.touch.x = x;
    g.touch.y = y;
    g.touch.select_only = !confirm;
    return true;
}
namespace {
bool select_target(float x, float y, uint64_t expected, bool select_only) {
    const auto& s = menu_detail::st();
    // Test the smallest drawn pane before dispatching. Guide roots may cover the whole canvas.
    const menu_detail::Pane *guide=nullptr;
    for(const auto &p:s.panes) {
        if(!p.contains(x,y)||p.area()<=0||p.area()>1920.f*1080*.2f||p.lay<0||static_cast<size_t>(p.lay)>=s.layouts.size())continue;
        if(key_guide::tappable(s.layouts[p.lay].ptr)&&(!guide||p.area()<guide->area()))guide=&p;
    }
    if (guide && !expected) {
        uint64_t buttons=0;
        if(key_guide::tap(s.layouts[guide->lay].ptr,&buttons)&&(!select_only||(buttons&=~hid::btn(hid::kBtnA)))) {
            g.touch={};g.touch.pulse=buttons;g.touch.until=qpc::now_ns()+120000000ull;
            NXLOG_I("vr","surface touch: native footer '%s' rect %.0f,%.0f..%.0f,%.0f mask 0x%llx",guide->name,guide->x0,guide->y0,guide->x1,guide->y1,static_cast<unsigned long long>(buttons));return true;
        }
    }
    if (s.focused < 0)
        return false;
    const auto& focus = s.panes[s.focused];
    const menu_detail::Pane* target = nullptr;
    // Only entries of the current selection group: hidden pooled menus and
    // underlying screens cannot take a tap.
    for (const auto& p : s.panes) {
        if (!std::strncmp(p.name, "Null_chara_table_", 17))
            continue;
        if (!p.item || !p.contains(x, y) || p.area() <= 0 || p.area() > 1920.f * 1080 * .5f)
            continue;
        if (p.lay != focus.lay)
            continue;
        if (!target || p.area() < target->area() - 1.f ||
            (std::fabs(p.area() - target->area()) <= 1.f &&
             std::hypot(p.cx() - x, p.cy() - y) < std::hypot(target->cx() - x, target->cy() - y)))
            target = &p;
    }
    if (!target || (expected && target->ptr != expected))
        return false;
    g.touch = {};
    g.touch.target = target->ptr;
    g.touch.layout = target->lay_id;
    g.touch.sub = target->lay_sub;
    g.touch.deadline = qpc::now_ns() + 3500000000ull;
    g.touch.select_only = select_only;
    NXLOG_I("vr", "phone touch: requested '%s' at %.0f,%.0f", target->name, x, y);
    return true;
}
uint64_t advance() {
    const uint64_t now = qpc::now_ns();
    if (now < g.touch.until)
        return g.touch.pulse;
    if (!g.touch.target || now < g.touch.next)
        return 0;
    if (now >= g.touch.deadline || g.touch.steps >= 16) {
        NXLOG_I("vr", "phone touch: navigation expired");
        g.touch = {};
        return 0;
    }
    const auto& s = menu_detail::st();
    const menu_detail::Pane* target = nullptr;
    for (const auto& p : s.panes)
        if (p.ptr == g.touch.target && p.lay_id == g.touch.layout && p.lay_sub == g.touch.sub) {
            target = &p;
            break;
        }
    if (!target || s.focused < 0) {
        g.touch = {};
        return 0;
    }
    const auto& focus = s.panes[s.focused];
    if (focus.lay_id != g.touch.layout || focus.lay_sub != g.touch.sub) {
        g.touch = {};
        return 0;
    }
    if (focus.ptr == g.touch.target) {
        // Let a moving/bobbing cursor settle at the requested entry on two separate
        // observations.
        if (++g.touch.confirmations < 2) {
            g.touch.next = now + 65000000ull;
            return 0;
        }
        if (g.touch.select_only) {
            NXLOG_I("vr", "phone touch: selected '%s' (no confirm)", target->name);
            g.touch = {};
            return 0;
        }
        NXLOG_I("vr", "phone touch: confirmed '%s'", target->name);
        g.touch.target = 0;
        g.touch.pulse = hid::btn(hid::kBtnA);
        g.touch.until = now + 90000000ull;
        return g.touch.pulse;
    }
    g.touch.confirmations = 0;
    const float dx = target->cx() - focus.cx(), dy = target->cy() - focus.cy();
    if (std::fabs(dx) < 2 && std::fabs(dy) < 2) {
        g.touch = {};
        return 0;
    }
    const auto direction =
        std::fabs(dx) > std::fabs(dy) ? (dx > 0 ? hid::kBtnRight : hid::kBtnLeft) : (dy > 0 ? hid::kBtnDown : hid::kBtnUp);
    g.touch.pulse = hid::btn(direction);
    g.touch.until = now + 65000000ull;
    g.touch.next = now + 180000000ull;
    ++g.touch.steps;
    return g.touch.pulse;
}
} // namespace
void frame() {
    if (!g.enabled.load())
        return;
    std::lock_guard lock(g.mutex);
    if (!g.enabled.load())
        return;
    auto& s = menu_detail::st();
    s.pages.clear();
    menu_detail::scan();
    menu_detail::pick(-1, -1, false);
    bool is_home = false;
    for (const auto& p : s.panes)
        if (p.item && !std::strcmp(p.name, "CL_0300_parts_btn_mainmenu_0000") && s.focused >= 0 && s.panes[s.focused].lay == p.lay) {
            is_home = true;
            break;
        }
    g.home.store(is_home, std::memory_order_relaxed);
    g.targets.clear();
    if ((g.dialogue || g.bag) && s.focused >= 0 && static_cast<size_t>(s.focused) < s.panes.size()) {
        const auto& focus = s.panes[s.focused];
        std::vector<const menu_detail::Pane*> candidates;
        for (const auto& p : s.panes) {
            if (p.item && p.lay == focus.lay && p.area() >= 64 && p.area() <= 1920.f * 1080 * .25f &&
                std::strncmp(p.name, "Null_chara_table_", 17))
                candidates.push_back(&p);
            if (candidates.size() > (g.bag ? 96u : 32u))
                break;
        }
        if (candidates.size() <= (g.bag ? 96u : 32u))
            for (const auto* p : candidates) {
                bool duplicate = false;
                for (const auto* q : candidates)
                    if (q != p && q->area() < p->area() && p->contains(q->cx(), q->cy())) {
                        duplicate = true;
                        break;
                    }
                if (!duplicate)
                    g.targets.push_back({p->x0, p->y0, p->x1, p->y1, p->ptr});
            }
        std::sort(g.targets.begin(), g.targets.end(), [](const Target& a, const Target& b) { return a.y0 < b.y0; });
        if (g.targets.size() > (g.bag ? 64u : 6u))
            g.targets.clear();
    }
    if (g.touch.pending) {
        const float x = g.touch.x, y = g.touch.y;
        const auto expected = g.touch.expected;
        const bool select_only = g.touch.select_only;
        g.touch = {};
        select_target(x, y, expected, select_only);
    }
    const uint64_t buttons = advance();
    g.pad_buttons.store(buttons, std::memory_order_relaxed);
    g.pad_until.store(buttons ? g.touch.until : 0, std::memory_order_release);
}
uint64_t buttons() {
    if (!g.enabled.load() || qpc::now_ns() >= g.pad_until.load(std::memory_order_acquire))
        return 0;
    return g.pad_buttons.load(std::memory_order_relaxed);
}
} // namespace nxrt::games::pkp::menu_touch
