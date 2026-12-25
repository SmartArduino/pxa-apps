#pragma once
#include <pxa/game.hpp>
#include <algorithm>
#include <cstdlib>
namespace harbour3d {
// Bound the host's signed Q4 * reciprocal * 16 intermediates before
// Projection::packDepth halves the depth. Long scanlines are suitable for
// horizontal backing planes, whose reciprocal depth is constant along X.
inline bool fitsPerspectiveSpan(const pxa::game::Vertex *p, size_t count) {
    if (count < 3) return false;
    int nearest = 65535, uv = 0;
    for (size_t i = 0; i < count; ++i) {
        nearest = std::min(nearest, int(p[i].depth_q8));
        uv = std::max(uv, std::max(std::abs(int(p[i].u_q4)), std::abs(int(p[i].v_q4))));
    }
    return uv < nearest*128;
}

// For lit, unblended PXA polygons with Projection::packDepth. Bound
// both the 32-bit u/z product and the truncation of whole-depth span
// endpoints. Keep signed, large and distant faces on the triangle path.
inline bool shortPerspectiveSpan(const pxa::game::Vertex *p, size_t count) {
    if (count < 3 || count > 4) return false;
    int uv = 0, nearZ = 65535, farZ = 0, span = 0;
    for (size_t i = 0; i < count; ++i) {
        if (p[i].u_q4 < 0 || p[i].v_q4 < 0) return false;
        uv = std::max(uv, int(std::max(p[i].u_q4, p[i].v_q4)));
        nearZ = std::min(nearZ, int(p[i].depth_q8));
        farZ = std::max(farZ, int(p[i].depth_q8));
        span = std::max(span, std::abs(p[i].x_q4-p[0].x_q4) + std::abs(p[i].y_q4-p[0].y_q4));
    }
    return span <= 13*16 && farZ < 12*256 && uv < nearZ*128 &&
           unsigned(uv)*farZ <= 8u*1048576;
}

// Screen-linear UV error is bounded by the range of UV times the depth
// spread, divided by four times min depth. Compare in Q4, below 0.19 texel.
inline bool shallowUV(const pxa::game::Vertex *p, size_t count) {
    if (count < 3)
        return false;
    int lo = p[0].depth_q8, hi = lo;
    int u0 = p[0].u_q4, u1 = u0, v0 = p[0].v_q4, v1 = v0;
    for (size_t i = 1; i < count; ++i) {
        lo = std::min(lo, int(p[i].depth_q8));
        hi = std::max(hi, int(p[i].depth_q8));
        u0 = std::min(u0, int(p[i].u_q4));
        u1 = std::max(u1, int(p[i].u_q4));
        v0 = std::min(v0, int(p[i].v_q4));
        v1 = std::max(v1, int(p[i].v_q4));
    }
    return unsigned(std::max(u1 - u0, v1 - v0)) * unsigned(hi - lo) <= 12u * lo;
}

} // namespace harbour3d
