#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <pxa/game.hpp>

namespace harbour3d {
// Two strips of 256 x 64 in a single atlas. Horizontal wrap happens
// between quads so the last texel never stretches across the screen.
inline int drawPanorama(pxa::game::Frame &f, pxa::game::AtlasBinding texture, uint8_t skyLight,
                        int width, int height, float focal, float halfU, float yaw, float sp, float cp) {
    if (std::abs(cp) < .001f)
        cp = std::copysign(.001f, cp);
    constexpr float pi = 3.14159265358979323846f;
    using Wire = pxa::game::Vertex;
    // Keep the sky phase and the seam in Q4. Snapping a whole sky
    // texel moves the horizon by several screen pixels on wide panels.
    constexpr int page = 256 * 16;
    const int span = std::clamp(int(std::atan(halfU) * 8192 / pi + .5f), 1, page - 1);
    int offset = (int((yaw + pi) * 4096 / pi + .5f) + 2 * page - span / 2) % (2 * page);
    const int horizonQ = height * 8 - int(std::round(focal * sp * 16 / cp));
    const int horizon = horizonQ / 16;
    if (horizonQ <= -64)
        return horizon;
    const int top = std::min(0, horizonQ - height * 64 * 16 / 120);
    const int bottom = top + std::max(height * 68 * 16 / 120, horizonQ + height * 16 / 30);
    for (int drawn = 0; drawn < span;) {
        int n = std::min(span - drawn, page - offset % page);
        auto corner = [&](int i, bool low) {
            int x = ((drawn + i) * width * 16 + span / 2) / span;
            int y = low ? bottom : top;
            return Wire{.x_q4 = int16_t(x),
                        .y_q4 = int16_t(y),
                        .u_q4 = int16_t(offset % page + i),
                        .v_q4 = int16_t((offset / page) * 1024 + (low ? 1016 : 8)),
                        .light = skyLight,
                        .depth_q8 = 0};
        };
        auto a = corner(0, false), b = corner(n, false);
        if (a.x_q4 < b.x_q4)
            f.textured_quad(texture, {a, b, corner(n, true), corner(0, true)},
                            {.affine_uv = true, .painter = true});
        drawn += n;
        offset = (offset + n) % (2 * page);
    }
    return horizon;
}

} // namespace harbour3d
