// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cstdint>

namespace round_display {
// Hosts often report the inscribed square as the safe rectangle for legacy
// apps. A different reservation may describe a cutout and must be respected.
constexpr bool standard_circle(unsigned width, unsigned height, unsigned left,
                               unsigned top, unsigned right, unsigned bottom) {
    if (width != height || width < 128 || width > 65535 ||
        left != top || right != top || bottom != top) return false;
    const unsigned inset = (width - width * 707 / 1000) / 2;
    return top == 0 || top == inset;
}

// Inset for both ends of a horizontal strip. Depth is the distance of its
// outermost edge from the nearer pole, in the same units as the diameter.
constexpr unsigned side_inset(unsigned diameter, unsigned depth) {
    const auto dy = std::int64_t(diameter) - 2 * std::min(depth, diameter / 2);
    const auto chord = std::int64_t(diameter) * diameter - dy * dy;
    unsigned lo = 0, hi = (diameter + 1) / 2;
    while (lo < hi) {
        const unsigned mid = lo + (hi - lo) / 2;
        const auto dx = std::int64_t(diameter) - 2 * mid;
        if (dx * dx <= chord) hi = mid;
        else lo = mid + 1;
    }
    return lo;
}
} // namespace round_display
