#pragma once
#include "story.hpp"

namespace tide::speech {
// IDs are stable across subtitle languages. Silence, choices and staging shots
// never consume the first spoken line. The late shift has no Cantonese dub yet.
inline constexpr int mainCount = int(std::size(script));
inline constexpr int nightStart = 2 * mainCount;
inline constexpr int count = nightStart + int(std::size(shift::cues)) - 1;
inline constexpr int radioStart = count, bell = radioStart + World::stereoOff;
inline int cue(const World &w, int line) {
    auto &n = w.story;
    if (n.showing)
        return w.mandarin && !n.picking && n.line > 0 && n.time >= n.voiceDelay()
                   ? nightStart + n.line - 1
                   : -1;
    return line < 0 ? -1 : line + (w.mandarin ? mainCount : 0);
}
} // namespace tide::speech
