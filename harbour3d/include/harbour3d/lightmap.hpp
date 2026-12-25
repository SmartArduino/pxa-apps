#pragma once
#include <algorithm>
#include <cstdint>
#include <cstddef>

namespace harbour3d {
// Luxels lie on the boundary of a continuous chart. Sample at texel centres,
// including at reduced resolutions. A gain of 128 is neutral. Never shift
// the hue of an indexed texture or turn an opaque texel into transparency.
template <std::size_t Rows, std::size_t Cols>
inline void lightmap(uint8_t *dst, int pitch, int width, int height,
                     const uint8_t (&gain)[Rows][Cols],
                     const uint8_t *tile, int side, int repeat, int inset, int tilePitch) {
    static_assert(Rows > 1 && Cols > 1);
    auto coord = [](int at, int extent, int cells) {
        return (2 * at + 1) * cells * 128 / extent;
    };
    auto source = [&](int at) {
        return inset + ((2 * (at % repeat) + 1) * (side - 2 * inset)) / (2 * repeat);
    };
    for (int y = 0; y < height; ++y) {
        int v = coord(y, height, Rows-1), j = v >> 8, fy = v & 255;
        const auto *row = tile + source(y)*tilePitch;
        for (int x = 0; x < width; ++x) {
            int u = coord(x, width, Cols-1), i = u >> 8, fx = u & 255;
            auto ramp = [&](int k) { return gain[k][i]*(256-fx) + gain[k][i+1]*fx; };
            int g = (ramp(j)*(256-fy) + ramp(j+1)*fy + 32768) >> 16;
            uint8_t albedo = row[source(x)];
            int shade = ((albedo & 15) * g + 64) >> 7;
            dst[y*pitch+x] = albedo ? uint8_t((albedo & 240) | std::clamp(shade, 1, 15)) : 0;
        }
    }
}
} // namespace harbour3d
