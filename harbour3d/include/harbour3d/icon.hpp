#pragma once
#include <algorithm>
#include <cstdint>

namespace harbour3d {
// Square A4 stencil, two pixels per byte, low nibble first. Integrate each
// destination footprint in integer coordinates at upload time. No atlas
// neighbour, floating point or work in the frame loop.
template<int N> struct IconMask {
    static_assert(N > 0 && N <= 256 && N % 2 == 0);
    uint8_t packed[N*N/2];

    bool bake(uint8_t *dst, int stride, int side) const {
        if (!dst || side < 1 || side > 256 || stride < side) return false;
        // One source pixel spans 'side' ticks, a destination pixel N ticks.
        for (int y = 0; y < side; ++y) {
            const int top = y*N, bottom = top+N;
            for (int x = 0; x < side; ++x) {
                const int left = x*N, right = left+N;
                int sum = 0;
                for (int j = top/side; j*side < bottom; ++j) {
                    int row = 0;
                    for (int i = left/side; i*side < right; ++i) {
                        const int n = j*N+i;
                        const int a = (packed[n/2] >> (4*(n&1))) & 15;
                        row += a * (std::min(right,(i+1)*side) - std::max(left,i*side));
                    }
                    sum += row * (std::min(bottom,(j+1)*side) - std::max(top,j*side));
                }
                dst[y*stride+x] = uint8_t((17*sum + N*N/2)/(N*N));
            }
        }
        return true;
    }
};
} // namespace harbour3d
