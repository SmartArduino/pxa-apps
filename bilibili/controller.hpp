// SPDX-License-Identifier: MIT
#pragma once
#include "../common/media/canvas.hpp"
#include <limits>

namespace bili {
inline const media::Hit* visible_hit(const media::Canvas& canvas, unsigned id) {
    for (unsigned i = canvas.count; i--;) {
        const auto& hit = canvas.hits[i];
        if (hit.id == id && hit.w > 0 && hit.h > 0) return &hit;
    }
    return nullptr;
}

inline bool in_scroll_region(const media::Hit& hit, int top, int bottom) {
    return hit.y >= top && hit.y + hit.h <= bottom;
}

inline const media::Hit* directional_hit(const media::Canvas& canvas, const media::Hit& from,
                                         int dx, int dy, int top, int bottom, bool scroll_only) {
    const media::Hit* best = nullptr;
    int64_t best_score = std::numeric_limits<int64_t>::max();
    for (unsigned i = 0; i < canvas.count; ++i) {
        const auto& hit = canvas.hits[i];
        if (hit.id == from.id || hit.w <= 0 || hit.h <= 0 ||
            (scroll_only && !in_scroll_region(hit, top, bottom))) continue;
        // A short viewport can put a toolbar button closer than the next card.
        if (dx && scroll_only && (hit.y >= from.y + from.h || from.y >= hit.y + hit.h)) continue;
        const int x = 2 * (hit.x - from.x) + hit.w - from.w;
        const int y = 2 * (hit.y - from.y) + hit.h - from.h;
        const int along = dx * x + dy * y;
        if (along <= 0) continue;
        const int across = dy ? x : y;
        const int64_t score = int64_t(along) * along + 4 * int64_t(across) * across;
        if (score < best_score) {
            best = &hit;
            best_score = score;
        }
    }
    return best;
}

inline void draw_controller_focus(media::Canvas& canvas, const media::Hit& hit, uint32_t color) {
    const int right = hit.x + hit.w - 1, bottom = hit.y + hit.h - 1;
    canvas.line(hit.x, hit.y, right, hit.y, color, 2);
    canvas.line(hit.x, bottom, right, bottom, color, 2);
    canvas.line(hit.x, hit.y, hit.x, bottom, color, 2);
    canvas.line(right, hit.y, right, bottom, color, 2);
}
}
