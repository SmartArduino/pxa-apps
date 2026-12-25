#pragma once
#include "view.hpp"
#include <harbour3d/opaque_clear.hpp>

namespace bay {
// A rimless glass tank. Draw the far panes first, then the substrate and
// occupants, finally the seams, sand cross-section and near glass highlights.
// Edge colours use a 1D ramp. The water volume uses optical depth and lateral refraction.
struct Glass {
    using Mesh = harbour3d::MeshPass;
    const View &v;
    Mesh ramp;
    float x, z, water;
    Glass(harbour3d::Scene &s, const View &v)
        : v(v), ramp{s, {0}, false}, x(v.glassX()), z(v.glassZ), water(v.waterY) {}
    void patch(P a, P b, P c, P d, float i, float j, float k, float l, bool soft = false) const {
        auto p = ramp.vertex(a, i + .5f, 0, 0), q = ramp.vertex(b, j + .5f, 0, 0),
             r = ramp.vertex(c, k + .5f, 0, 0), s = ramp.vertex(d, l + .5f, 0, 0);
        ramp.face(p, q, r, s, false, soft);
    }
    void gradient(uint8_t row, P a, P b, P c, P d, int i, int j, int k, int l) const {
        Mesh m{ramp.scene, {uint8_t(row == Materials::floorRow ? 4 : 1)}, false, false, row};
        auto p = m.vertex(a, 0, 0, i), q = m.vertex(b, 0, 0, j), r = m.vertex(c, 0, 0, k),
             s = m.vertex(d, 0, 0, l);
        m.face(p, q, r, s, false);
    }
    // Four independent panels meet along the same four vertical seams.
    void shell(bool front) const {
        auto &eye = ramp.scene.camera.eye;
        for (int side = 0; side < 4; ++side) {
            bool end = side % 2;
            float sign = side < 2 ? 1 : -1;
            float half = end ? z : x, span = end ? x : z;
            bool near = sign * (end ? eye.x : eye.z) > span;
            if (near != front)
                continue;
            auto p = [&](float u, float h, float inset = 0.f) {
                return end ? P{sign * (x - inset), h, u} : P{u, h, sign * (z - inset)};
            };
            auto band = [&](float lo, float hi, float a, float b, float grow = 0.f, bool soft = false) {
                patch(p(-half - grow, hi, -grow), p(half + grow, hi, -grow), p(half + grow, lo, -grow),
                      p(-half - grow, lo, -grow), a, a, b, b, soft);
            };
            auto trim = [&](float lo, float hi, int a, int b, float grow = 0.f) {
                gradient(Materials::plinthRow, p(-half - grow, hi, -grow), p(half + grow, hi, -grow),
                         p(half + grow, lo, -grow), p(-half - grow, lo, -grow), a, a, b, b);
            };
            if (!near) {
                // Depth-dependent absorption and refraction at the waterline.
                // Light shafts slide along the *world* pane as waves change.
                // Each half uses all 64 hardware lighting levels. The shared
                // edge follows the broad moving shafts at constant irradiance.
                float sweep = .52f * std::sin(v.now * .44f + side);
                Mesh lower{ramp.scene, {1}, false, false, Materials::waterRow};
                Mesh upper{ramp.scene, {1}, false, false, Materials::waterRow + 1};
                struct Column {
                    Mesh::Node bed, mid, top;
                };
                auto column = [&](int n) {
                    float u = (n - 4) * .25f * half;
                    if (!end && (n == 3 || n == 5))
                        u = (n - 4) * 2 * v.spread();
                    float bottom = end ? v.bed(5.84f, u) : v.bed(u / v.spread(), z);
                    float shaft = .5f + .5f * std::cos(6 * (u / half) + sweep);
                    // A shared height prevents subpixel gaps at the corner
                    // where two panes would otherwise form a T-junction.
                    float mid = n == 0 || n == 8 ? 2.78f : 2.98f + .13f * end - .27f * shaft;
                    return Column{lower.vertex(p(u, bottom - .035f), 0, 0, int(5 + bottom * 18)),
                                  lower.vertex(p(u, mid), 0, 0, 63),
                                  upper.vertex(p(u, water), 0, 0, int(48 + 11 * shaft - 8 * end))};
                };
                auto a = column(0);
                for (int n = 1; n <= 8; ++n) {
                    auto b = column(n);
                    lower.face(a.mid, b.mid, b.bed, a.bed, false);
                    // The two ramp segments share this projected edge.
                    auto left = a.mid, right = b.mid;
                    left.uv.light = right.uv.light = 0;
                    upper.face(a.top, b.top, right, left, false);
                    a = b;
                }
                trim(water, v.rimY, 43, 15);
            } else {
                // Sand and aquasoil are visible through the cut edge.
                auto y = [&](float a) {
                    return end ? v.bed(sign * 5.84f, a) : v.bed(a / v.spread(), sign * z);
                };
                for (int j = 0; j < 4; ++j) {
                    float step = end ? half * .5f : 2.f * v.spread();
                    float s = j == 0 ? -half : step * (j - 2), t = j == 3 ? half : step * (j - 1);
                    auto light = [&](float u) { return int(63 - 6 * (u / half) * (u / half)) - 3 * end; };
                    gradient(Materials::soilRow, p(s, y(s) + .003f), p(t, y(t) + .003f), p(t, v.baseY), p(s, v.baseY),
                             light(s), light(t), 0, 0);
                }
                trim(v.baseY - .26f, v.baseY, 35, 0, .069f);
                band(v.baseY - .26f, v.baseY - .245f, 19, 18, .07f);
                trim(v.baseY - .05f, v.baseY, 61, 32, .069f);
                trim(v.baseY - .32f, v.baseY - .26f, 16, 0, .019f);
                for (int j : {-1, 1}) {
                    float a = j * half, b = a - j * .048f;
                    patch(p(a, v.rimY), p(b, v.rimY), p(b, v.baseY), p(a, v.baseY), 39, 32, 8, 25, true);
                    // Reflected edge on the inner glass face.
                    b = a - j * .112f;
                    patch(p(b, water), p(b + j * .025f, water), p(b + j * .025f, .35f), p(b, .35f), 31, 35,
                          12, 7, true);
                }
            }
            band(water - .038f, water + .014f, near ? 36 : 38, 23, 0, true);
            band(v.rimY - .046f, v.rimY, near ? 41 : 35, near ? 23 : 17);
            // Polished upper edge, including its actual glass thickness.
            patch(p(-half, v.rimY), p(half, v.rimY), p(half - .065f, v.rimY, .065f),
                  p(-half + .065f, v.rimY, .065f), 40, 36, 21, 30);
        }
    }
    void studio() const {
        auto &scene = ramp.scene;
        // Rays through this inset volume hit the opaque bed or a far
        // pane. The highest shoulder is below .36, the open top is not
        // an occluder. Never depend on an earlier swapchain image.
        harbour3d::OpaqueRect core;
        if (v.ordered()) {
            auto &cam = scene.camera;
            float ceiling = water - .06f;
            core = harbour3d::OpaqueRect::inside(scene, cam, {-.98f * x, .42f, -.98f * z},
                                                 {.98f * x, ceiling, .98f * z});
            if (cam.eye.y < ceiling) {
                // Bound rising rays at the farthest possible tank depth,
                // leaving reflected highlights and the rim outside.
                float far = cam.transform({std::copysign(x, cam.s), v.baseY, std::copysign(z, cam.c)}).z;
                float limit = ((cam.eye.y - ceiling) / far - cam.sp) / cam.cp;
                core.top = std::max(core.top, int(scene.height * .5f + scene.focal * limit) + 2);
            }
        }
        // Aligned RGB565 rows allow a hardware full-screen fill. Only
        // replace that fast path if most of the viewport is already solid.
        int pixels = scene.width * scene.height;
        if (core.area() > (scene.width % 32 == 0 ? pixels * 3 / 5 : pixels / 8))
            core.clearOutside(scene, {0x0843});
        else
            scene.frame.clear({0x0843});
        // Only the annulus around the plinth is visible. Avoid shading
        // the entire floor under the tank, especially on high-DPI screens.
        for (int i = 0; i < 4; ++i) {
            auto foot = [&](int j, float distance) {
                return P{(j == 0 || j == 3 ? -1 : 1) * (x + distance), -1.01f,
                         (j < 2 ? -1 : 1) * (z + distance)};
            };
            int j = (i + 1) % 4;
            gradient(Materials::floorRow, foot(i, .01f), foot(j, .01f), foot(j, 1.55f), foot(i, 1.55f), 63, 63, 0, 0);
        }
        shell(false);
    }
};
} // namespace bay
