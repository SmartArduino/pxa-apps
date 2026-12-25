#pragma once
#include <pxa/game_pacing.hpp>
#include <cstdint>

namespace harbour3d {
// Sample cumulative counters periodically, rather than making an IPC call
// every frame when the display is keeping up. Only defer rendering. Physics,
// saves and input should still run on every tick.
class FramePacing {
    std::uint64_t submitted = 0, dropped = 0;
    unsigned remaining = 0;
    std::uint64_t retryAt = 0;
    bool baseline = true;
public:
    void observe(const pxa::game::Telemetry &t) {
        if (t.submitted_frames < submitted || t.dropped_frames < dropped)
            interact();
        if (baseline) {
            auto count = t.submitted_frames - submitted;
            auto lost = t.dropped_frames - dropped;
            // Ignore an isolated late frame. Probe normal overlap again
            // after 180 submissions, or immediately on interaction.
            if (count >= 12 && lost >= 2 && lost > count / 12)
                remaining = 180;
        }
        baseline = true;
        submitted = t.submitted_frames;
        dropped = t.dropped_frames;
    }
    void interact() {
        remaining = 0;
        retryAt = 0;
        baseline = false;
    }
    bool active() const { return remaining != 0; }
    bool ready(const pxa::game::Telemetry &t, std::uint64_t nowUs) {
        if (!remaining)
            return true;
        // Ticks can arrive back-to-back when the simulation catches up.
        // Bound the wait by elapsed time, then fail open on stale telemetry.
        if (!pxa::game::can_build_frame(t, 1)) {
            if (!retryAt)
                retryAt = nowUs + 120000;
            if (nowUs < retryAt)
                return false;
            interact();
            return true;
        }
        retryAt = 0;
        --remaining;
        return true;
    }
};
} // namespace harbour3d
