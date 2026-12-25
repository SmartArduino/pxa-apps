#pragma once
#include "scene.hpp"
#include "navigation.hpp"
#include <pxa/input.hpp>
#include <pxa_surface_geometry.h>

namespace tide {
// Tag a tap with its own row in the press queue. Two touches arriving in
// one frame must not both change the last tapped setting.
inline constexpr unsigned graphicsRowShift = 16;
static_assert(pxa::input::controller_button_mask < (1u << graphicsRowShift));
inline void graphicsInput(View &v, uint32_t press, int preferredScale) {
    using namespace pxa::input;
    auto &menu = v.graphicsMenu;
    const unsigned tapped = press >> graphicsRowShift;
    if (tapped && tapped <= GraphicsMenu::Count)
        menu.row = int(tapped) - 1;
    if (press & (controller_start | controller_b | controller_x))
        menu.row = -1;
    else if (press & controller_y) {
        v.graphics = {};
        v.scale = preferredScale;
    } else if (press & (controller_up | controller_down))
        menu.row = (menu.row + GraphicsMenu::Count + (press & controller_up ? -1 : 1)) % GraphicsMenu::Count;
    else if (press & (controller_left | controller_right | controller_a))
        menu.adjust(v.graphics, v.scale, press & controller_left ? -1 : 1, v.viewport.nativeChoice);
}

// Capture is per contact, not per half of the display after the initial press.
// All coordinates use the same 160x120 design space as the HUD.
struct TouchPad {
    using Pointer = pxa::input::Pointer;
    int stick = -1, look = -1, keyId[4] = {-1, -1, -1, -1};
    float anchorX = 0, anchorY = 0, prevX = 0, prevY = 0;
    void clear(View &v) {
        *this = {};
        v.stickX = v.stickY = 0;
        v.touchHeld = 0;
        v.stickVisible = false;
    }
    // Match the host's integer scale and any single-pixel centring gutters.
    uint32_t surfacePointer(const Pointer &e, int px, int py, int width, int height,
                            const pxa::game::RenderInfo &info, World &w, View &v) {
        // Fixed-size renderers return only render_width/height. Match the
        // presenter's exact 1x, 2x or 4x policy, including 3x-sized panels.
        int scale = pxa_surface_fit_scale(info.render_width, info.render_height, width, height);
        if (!scale)
            return 0;
        int rw = info.render_width * scale, rh = info.render_height * scale;
        int x = px - (width - rw) / 2, y = py - (height - rh) / 2;
        if (e.action() == pxa::input::PointerPhase::down && (x < 0 || x >= rw || y < 0 || y >= rh))
            return 0;
        // Keep captured moves and releases, including a finger lifted on a bar.
        if (!v.viewport.width)
            return pointer(e, 160.f * x / rw, 120.f * y / rh, w, v);
        auto ui = v.viewport.hud;
        const float fx = float(x) / scale, fy = float(y) / scale;
        float mx = (fx - ui.x) / ui.unit, my = (fy - ui.y) / ui.unit;
        bool overlay = v.paused || v.largeMap || w.story.showing || v.film.playing() ||
                       w.talk != Conversation::None;
        if (overlay) {
            if (e.action() == pxa::input::PointerPhase::down &&
                (mx < 0 || mx >= 160 || my < 0 || my >= 120))
                return 0;
            return pointer(e, mx, my, w, v);
        }
        float fromTop = (fy - ui.top()) / ui.unit, fromBottom = (fy - ui.bottom()) / ui.unit;
        float fromLeft = (fx - ui.left()) / ui.unit, fromRight = (fx - ui.right()) / ui.unit;
        if (e.action() == pxa::input::PointerPhase::down) {
            bool bottom = fromBottom >= 71;
            bool right = mx >= 80;
            if (fromBottom >= 101 && mx >= 69 && mx < 111)
                return pointer(e, mx, fromBottom, w, v);
            // Preserve the central free-look strip on very wide panels.
            float localX = right ? std::max(80.f, fromRight) : std::min(79.99f, fromLeft);
            float localY = bottom ? fromBottom : fromTop;
            if (!right && localY >= 22 && (localX >= 36 || localY >= miniMapY(w) + 30))
                localY = std::max(22.f, fromBottom);
            if (right && !bottom && fromTop >= 70)
                localY = 70;
            auto key = pointer(e, localX, localY, w, v);
            // The docked coordinates above are for hit tests only. The first
            // drag delta must use the same continuous frame as later moves.
            if (stick == e.pointer_id) {
                anchorX = fromLeft;
                anchorY = fromBottom;
            } else if (look == e.pointer_id) {
                prevX = fromRight;
                prevY = fromTop;
            }
            return key;
        }
        if (e.pointer_id == stick)
            return pointer(e, fromLeft, fromBottom, w, v);
        return pointer(e, fromRight, fromTop, w, v);
    }
    uint32_t pointer(const Pointer &e, float x, float y, World &w, View &v) {
        using namespace pxa::input;
        const int id = e.pointer_id;
        constexpr uint32_t key[] = {controller_a, controller_b, controller_x, controller_y};
        if (e.ended()) {
            if (id == stick) {
                stick = -1;
                v.stickVisible = false;
                v.stickX = v.stickY = 0;
            }
            if (id == look)
                look = -1;
            for (int k = 0; k < 4; k++)
                if (keyId[k] == id) {
                    keyId[k] = -1;
                    v.touchHeld &= ~key[k];
                }
            return 0;
        }
        if (e.action() == PointerPhase::down) {
            v.touch = true;
            if (v.paused) {
                if (v.graphicsMenu.open()) {
                    if (x < 12 || x >= 148) return 0;
                    if (y >= 96) return x < 80 ? controller_y : controller_b;
                    if (y < GraphicsMenu::top || y >= GraphicsMenu::top + GraphicsMenu::Count * GraphicsMenu::step)
                        return 0;
                    const unsigned row = int(y - GraphicsMenu::top) / GraphicsMenu::step;
                    return ((row + 1) << graphicsRowShift) |
                           (x >= 80 && x < 103 ? controller_left : controller_right);
                }
                if (v.saves.open()) {
                    auto &menu=v.saves;
                    if (menu.state==SaveMenu::Writing) return 0;
                    if (menu.state==SaveMenu::Confirm)
                        return y>=68 && y<94 ? (x<80?controller_a:controller_b) : 0;
                    if (y<31) return (x>=80)!=menu.load?controller_right:0;
                    if (y>=96) return controller_b;
                    if (y<82) {
                        menu.selected=int(y-31)/17;
                        return controller_a;
                    }
                    return 0;
                }
                if (v.clip>=0) {
                    if (y<clipTop || y>=clipTop+rehearsal::rows*clipStep) {
                        if (x<57) return controller_left;
                        if (x>103) return controller_right;
                        return y>=95?controller_b:0;
                    }
                    v.clip=v.clip/rehearsal::rows*rehearsal::rows+int(y-clipTop)/clipStep;
                    return controller_a;
                }
                if (v.confirmReset)
                    return x < 80 ? controller_a : controller_b;
                if (y < 25)
                    return controller_start;
                if (y >= 94)
                    return x < 86 ? controller_a : controller_y;
                if (y >= 80)
                    return x < 80 ? controller_down : controller_up;
                if (y >= 70)
                    return controller_x;
                if (y >= 59)
                    return controller_r;
                if (y >= 47)
                    return controller_right;
                if (y < 38)
                    return controller_select;
                return controller_b;
            }
            if (w.story.showing) {
                if (y < 24 && x < 48)
                    return controller_start;
                if (!w.story.picking)
                    return y < 24 && x > 110 ? controller_b : controller_a;
                int first = 110 - 16 * w.story.choices();
                if (y < first || y >= 110)
                    return 0;
                w.story.cursor = int((y - first) / 16);
                return controller_a;
            }
            if ((v.film.playing() || w.talk!=Conversation::None) && y<24 && x<42)
                return controller_start;
            if (v.film.playing())
                return y < 24 && x > 110 ? controller_b : controller_a;
            if (v.largeMap) {
                if (y < 18 && x >= 74 && x < 125)
                    return controller_x;
                if (y >= 96) {
                    if (x >= 103 || (v.entry >= 0 && !chart::paging(w)))
                        return controller_a;
                    return x < 52 ? controller_left : controller_right;
                }
                if (v.entry < 0 && !chart::locked(w) && x < 104 && y >= 18) {
                    int route = chart::Key(w).pick(x, y);
                    if (route >= 0)
                        chart::select(w, route);
                }
                return 0;
            }
            if (w.talk != Conversation::None) {
                if (w.talk == Conversation::Decision) {
                    if (y >= 39 && y < 90) {
                        w.choice = y >= 65;
                        return 0;
                    }
                    return y >= 90 ? (x < 80 ? controller_a : controller_b) : 0;
                }
                if (w.talk == Conversation::Shop && y >= 40 && y < 84) {
                    w.choice = std::clamp(int((y - 40) / 11), 0, 3);
                    w.receipt = Purchase::None;
                    return 0;
                }
                if (w.talk == Conversation::Frequency && y >= 84)
                    return x < 80 ? controller_down : controller_up;
                if (w.talk == Conversation::Shop && y < 90)
                    return 0;
                return x < 86 ? controller_a : controller_b;
            }
            if (w.sailing && x >= 105 && y >= 96)
                return controller_b;
            if (w.driving && x >= 136 && y >= 26 && y < 48) {
                v.changeCamera();
                return 0;
            }
            if (w.driving && x >= 95 && y >= 50 && y < 70)
                return x < 123 ? controller_l : controller_r;
            if (y < 23 && x > 114)
                return controller_start;
            // The map and guide share the same frozen navigation view.
            if (y < 22 && x < 100)
                return controller_select | controller_x;
            if (x < chart::cx + chart::radius && y >= miniMapY(w) - 2 && y < miniMapY(w) + 30)
                return controller_select;
            if (w.sailing) {
                look = id;
                prevX = x;
                prevY = y;
                return 0;
            }
            for (int k = 0; k < 4; k++) {
                float dx = x - buttonX[k], dy = y - buttonY[k];
                if (dx * dx + dy * dy <= 119 && keyId[k] < 0) {
                    keyId[k] = id;
                    v.touchHeld |= key[k];
                    return key[k];
                }
            }
            if (y >= 101 && x >= 69 && x < 113 && (!w.driving || std::abs(w.speed) < 1.65f))
                return w.canVault() ? controller_x : controller_a;
            if (x < 80 && stick < 0) {
                stick = id;
                anchorX = x;
                anchorY = y;
                v.stickBaseX = std::clamp(x, 17.f, 70.f);
                v.stickBaseY = std::clamp(y, x < 47 ? float(miniMapY(w) + 47) : 30.f, 102.f);
                v.stickVisible = true;
                v.stickX = v.stickY = 0;
            } else if (x >= 80 && look < 0) {
                look = id;
                prevX = x;
                prevY = y;
            }
        } else if (id == stick) {
            float dx = x - anchorX, dy = anchorY - y;
            float len = std::sqrt(dx * dx + dy * dy);
            float gain = len > 2 ? std::min(1.f, (len - 2) / 15) / len : 0;
            v.stickX = dx * gain;
            v.stickY = dy * gain;
        } else if (id == look) {
            v.orbit = detail::wrapAngle(v.orbit + (x - prevX) * .028f);
            v.tilt = std::clamp(v.tilt + (y - prevY) * .0105f, -.31f, .51f);
            prevX = x;
            prevY = y;
        }
        return 0;
    }
    static void move(const View &v, const World &w, Input &in) {
        float x = v.stickX, y = v.stickY;
        float amount = std::sqrt(x * x + y * y);
        if (amount <= .02f)
            return;
        if (w.driving || w.bike.riding) {
            in.left = x < -.12f;
            in.right = x > .12f;
            in.up = y > .18f;
            in.down = y < -.18f;
            in.steering = x;
        } else {
            in.up = true;
            in.down = false;
            in.left = in.right = false;
            in.bearing = detail::wrapAngle(w.player.yaw + v.orbit + v.lag + std::atan2(x, y));
            in.strength = amount;
            if (amount > .96f)
                in.sprint = true;
        }
    }
};
} // namespace tide
