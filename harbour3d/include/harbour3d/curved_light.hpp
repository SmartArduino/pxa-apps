#pragma once
#include "rig.hpp"
#include <algorithm>

namespace harbour3d {
// Signed light offsets in quarter-palette steps. Zero remains the sentinel
// for a hard corner. The rasterizer already interpolates the final light.
struct CurvedLight {
    P key, highlight;
    float gloss;
    static float dot(const int8_t (&n)[3], P v) {
        return n[0]*v.x + n[1]*v.y + n[2]*v.z;
    }
    CurvedLight local(const Bone &pose) const {
        return {pose.inverseRotate(key), pose.inverseRotate(highlight), gloss};
    }
    uint8_t sample(const int8_t (&normal)[3], float ambient, bool polished) const {
        float l = ambient + dot(normal, key);
        if (polished) {
            float h = std::clamp(dot(normal, highlight), 0.f, 1.f);
            h *= h;
            h *= h;
            l += gloss*h*h;
        }
        return uint8_t(std::clamp(128.5f + l*4, 1.f, 255.f));
    }
    static float delta(uint8_t packed) { return (int(packed) - 128) * .25f; }
};
} // namespace harbour3d
