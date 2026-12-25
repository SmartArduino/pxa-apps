#pragma once
#include "scene.hpp"

namespace harbour3d {
// An inner rectangle of a projected solid, in whole pixels. The caller
// guarantees every ray through the box gets an opaque write this frame.
// A mesh's outer bounding box does NOT provide that guarantee.
struct OpaqueRect {
    int left = 0, top = 0, right = 0, bottom = 0;
    int area() const { return std::max(0, right - left) * std::max(0, bottom - top); }

    static OpaqueRect inside(const Projection &p, const Camera &camera, P lo, P hi) {
        if (!(lo.x < hi.x && lo.y < hi.y && lo.z < hi.z))
            return {};
        // The box projects to a convex hull. Pick a support vertex in
        // each diagonal direction. A rectangle with one support vertex
        // beyond each corner is contained in that hull, even if clipped.
        struct Point { float x, y; };
        Point tl{}, tr{}, bl{}, br{};
        for (int i = 0; i < 8; ++i) {
            auto q = camera.transform({i & 1 ? hi.x : lo.x, i & 2 ? hi.y : lo.y, i & 4 ? hi.z : lo.z});
            if (!(q.z > Projection::nearPlane && q.z < 155.f))
                return {};
            float scale = p.focal / q.z;
            Point v{q.x * scale, q.y * scale};
            if (!i || v.x + v.y < tl.x + tl.y) tl = v;
            if (!i || v.x + v.y > br.x + br.y) br = v;
            if (!i || v.x - v.y > tr.x - tr.y) tr = v;
            if (!i || v.x - v.y < bl.x - bl.y) bl = v;
        }
        // Inset before clipping so a zoomed solid can cover the full width.
        auto edge = [](float x, int size, float inset) {
            return int(std::clamp(x + size * .5f + inset, 0.f, float(size)));
        };
        return {edge(std::max(tl.x, bl.x), p.width, 2), edge(std::max(tl.y, tr.y), p.height, 2),
                edge(std::min(tr.x, br.x), p.width, -2), edge(std::min(bl.y, br.y), p.height, -2)};
    }

    // For painter frames only. Never rely on a previous swapchain image.
    void clearOutside(Scene &s, pxa::game::Color565 color) const {
        if (!area() || left < 0 || top < 0 || right > s.width || bottom > s.height) {
            s.frame.clear(color);
            return;
        }
        auto band = [&](int l, int t, int r, int b) {
            if (l >= r || t >= b)
                return;
            int16_t x0 = l * 16, y0 = t * 16, x1 = r * 16, y1 = b * 16;
            s.frame.quad({x0, y0, x1, y0, x1, y1, x0, y1}, color);
        };
        band(0, 0, s.width, top);
        band(0, bottom, s.width, s.height);
        band(0, top, left, bottom);
        band(right, top, s.width, bottom);
    }
};
} // namespace harbour3d
