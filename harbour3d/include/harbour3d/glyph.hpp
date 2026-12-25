#pragma once
#include <algorithm>
#include <cstdint>

namespace harbour3d {
// One atlas cell contains a 2-bit glyph expanded to A8 and a padded A8
// outline. A separable maximum produces a continuous one-texel stroke
// without borrowing ink from the next character. No per-frame filtering.
struct GlyphPair {
    int width, height;
    constexpr int pitch() const { return width*2+2; }
    constexpr int rows() const { return height+2; }
    void bake(uint8_t *dst, int stride, const uint8_t *packed, int inkWidth) const {
        auto *mask = dst + width;
        // dst is a zero-filled cell. Build the horizontal dilation one
        // line below the top border, then expand vertically in place.
        for (int y = 0; y < height; ++y) {
            auto *row = dst+y*stride;
            auto *edge = mask+(y+1)*stride;
            for (int x = 0; x < inkWidth; ++x) {
                const int i = y*width+x;
                uint8_t a = ((packed[i/4] >> (2*(i%4))) & 3)*85;
                row[x] = a;
                if (a) {
                    edge[x] = std::max(edge[x],a);
                    edge[x+1] = std::max(edge[x+1],a);
                    edge[x+2] = a;
                }
            }
        }
        for (int x = 0; x < inkWidth+2; ++x) {
            uint8_t previous = 0;
            for (int y = 0; y < rows(); ++y) {
                auto *p = mask+y*stride+x;
                uint8_t current = *p;
                uint8_t next = y+1 < rows() ? p[stride] : 0;
                *p = std::max({previous,current,next});
                previous = current;
            }
        }
    }
};
} // namespace harbour3d
