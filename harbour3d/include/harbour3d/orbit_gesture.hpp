#pragma once
#include <pxa/input.hpp>
#include <algorithm>
#include <cmath>

namespace harbour3d {
// Track in the rendered viewport. Each update yields either a tap, a
// single-finger displacement or a pinch ratio. No synthetic tap on release.
struct OrbitGesture {
    struct Finger {
        pxa::input::PointerCapture owner;
        float x = 0, y = 0;
    };
    struct Delta {
        float dx = 0, dy = 0, ratio = 1;
        bool tap = false;
    };
    Finger fingers[2];
    float distance = 0;
    bool moved = false, canDrag = false;
    void reset() { *this = {}; }
    Delta update(const pxa::input::Pointer &e, float x, float y, float slop, bool allowStart) {
        using Phase = pxa::input::PointerPhase;
        if (e.action() == Phase::down) {
            for (auto &f : fingers)
                if (f.owner.owns(e))
                    return {};
            for (int i = 0; i < 2; ++i) {
                auto &f = fingers[i], &other = fingers[1 - i];
                if (!f.owner.try_capture(e))
                    continue;
                f.x = x;
                f.y = y;
                if (other.owner.active()) {
                    moved = true;
                    canDrag = true;
                    distance = std::hypot(x - other.x, y - other.y);
                } else {
                    moved = false;
                    canDrag = allowStart;
                }
                break;
            }
            return {};
        }
        for (int i = 0; i < 2; ++i) {
            auto &f = fingers[i], &other = fingers[1 - i];
            if (!f.owner.owns(e))
                continue;
            if (e.action() == Phase::cancel) {
                reset();
                return {};
            }
            Delta out;
            if (other.owner.active()) {
                float d = std::hypot(x - other.x, y - other.y);
                // Coincident fingers can briefly cross on a small screen.
                if (distance > slop && d > slop)
                    out.ratio = d / distance;
                distance = d;
            } else {
                if (std::abs(x - f.x) + std::abs(y - f.y) > slop)
                    moved = true;
                if (moved && canDrag) {
                    out.dx = x - f.x;
                    out.dy = y - f.y;
                }
                out.tap = !moved && e.action() == Phase::up;
            }
            if (moved) {
                f.x = x;
                f.y = y;
            }
            if (e.ended())
                (void)f.owner.release(e);
            return out;
        }
        return {};
    }
};
} // namespace harbour3d
