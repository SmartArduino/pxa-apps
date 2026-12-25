#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace harbour3d {
// Filter in destination pixels, once when the HUD surface changes. Mirroring
// one octant also keeps the two halves identical after alpha quantization.
struct Dial {
    static uint8_t alpha(float inside, float opacity = 1.f, float feather = 1.65f) {
        const float t = std::clamp(.5f + inside / feather, 0.f, 1.f);
        return uint8_t(255.f * opacity * t + .5f);
    }
    static uint8_t ring(float radius, float center, float halfWidth, float opacity = 1.f) {
        // Difference of filtered discs preserves thin strokes below one pixel.
        return alpha(center + halfWidth - radius, opacity) -
               alpha(center - halfWidth - radius, opacity);
    }
    template<class Pixel> static void bake(int side, Pixel pixel) {
        for (int y = 0; y < (side+1)/2; ++y)
            for (int x = 0; x <= y; ++x) {
                float a = (side-1)*.5f - x, b = (side-1)*.5f - y;
                float r = std::sqrt(a*a + b*b);
                int X = side-1-x, Y = side-1-y;
                for (int i : {x,X}) for (int j : {y,Y}) {
                    pixel(i,j,r,a,b);
                    if (x != y) pixel(j,i,r,a,b);
                }
            }
    }
};
} // namespace harbour3d
