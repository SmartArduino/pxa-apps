#pragma once
#include "scene.hpp"

namespace harbour3d {
// Twice the oriented area in Q4. The diagonal cross product covers the
// common four-corner case without a loop or integer divide.
inline bool frontFacing(const pxa::game::Vertex *p, size_t n) {
    if (n == 4)
        return int64_t(p[2].x_q4 - p[0].x_q4) * (p[3].y_q4 - p[1].y_q4) >
               int64_t(p[2].y_q4 - p[0].y_q4) * (p[3].x_q4 - p[1].x_q4);
    int64_t area = 0;
    for (size_t i = 1; i + 1 < n; ++i)
        area += int64_t(p[i].x_q4 - p[0].x_q4) * (p[i + 1].y_q4 - p[0].y_q4) -
                int64_t(p[i].y_q4 - p[0].y_q4) * (p[i + 1].x_q4 - p[0].x_q4);
    return area > 0;
}

// Only valid for fully projected quads. Clip-plane intersections must be
// tested after clipping, when all screen coordinates have been assigned.
inline bool frontFacing(const Scene::Screen &a, const Scene::Screen &b,
                        const Scene::Screen &c, const Scene::Screen &d) {
    return int64_t(c.x - a.x) * (d.y - b.y) > int64_t(c.y - a.y) * (d.x - b.x);
}

// Use the same clipped geometry for a depth-tested object, an ordered
// layer or a 3D preview rendered above the main scene.
struct MeshPass {
    using Screen = Scene::Screen;
    using Corner = Scene::Corner;
    using Wire = Scene::Wire;
    Scene &scene;
    pxa::game::AtlasBinding skin;
    bool depth;
    // Anchor a coverage pattern to physical sample locations. Assignment
    // after clipping avoids shimmer when an edge enters the viewport.
    bool screenUV = false;
    // Gradient565::packRows uses rows 64..255. Keep the coverage phase
    // locked to the pixel grid even when a polygon gets clipped.
    uint8_t gradientRow = 0;
    struct Node {
        Screen p;
        Corner uv;
    };
    // Only faces crossing the frustum need new vertices.
    void face(Node &a, Node &b, Node &d, Node &e, bool cull = true, bool soft = false,
              bool cut = false) const {
        const bool clipped = a.p.clip | b.p.clip | d.p.clip | e.p.clip;
        if (!clipped && ((cull && !frontFacing(a.p, b.p, d.p, e.p)) ||
                         Scene::missesSamples(a.p, b.p, d.p, e.p)))
            return;
        Screen *pts[] = {&a.p, &b.p, &d.p, &e.p};
        Corner attr[] = {a.uv, b.uv, d.uv, e.uv};
        Wire poly[10];
        size_t n = clipped ? scene.encode(poly, pts, attr, 4) : Scene::encodeInside(poly, pts, attr, 4);
        if (clipped && (n < 3 || (cull && !frontFacing(poly, n))))
            return;
        if (gradientRow) {
            for (size_t i = 0; i < n; ++i) {
                auto &v = poly[i];
                v.u_q4 = int16_t(v.x_q4 - v.y_q4 + 8);
                v.v_q4 = int16_t(std::min<int>(v.light, 63) * 16 + 1);
                v.light = gradientRow;
            }
        } else if (screenUV) {
            for (size_t i = 0; i < n; ++i) {
                poly[i].u_q4 = poly[i].x_q4;
                poly[i].v_q4 = poly[i].y_q4;
            }
        }
        if (depth) {
            Scene::packDepth(poly, n);
            scene.frame.textured_depth_polygon(
                skin, {poly, n}, {.affine_uv = true, .transparent_index0 = cut, .blend_75 = soft});
        } else {
            for (size_t j = 0; j < n; ++j)
                poly[j].depth_q8 = 0;
            for (size_t j = 1; j + 1 < n; j += 2)
                scene.frame.textured_quad(
                    skin, {poly[0], poly[j], poly[j + 1], poly[std::min(n - 1, j + 2)]},
                    {.affine_uv = true, .painter = true, .transparent_index0 = cut, .blend_75 = soft});
        }
    }
    Node vertex(P world, float u, float v, int light) const {
        return {scene.screen(scene.camera.transform(world), 0),
                {int16_t(u * 16), int16_t(v * 16), uint8_t(light)}};
    }
    // Share the projection along each edge, retaining only two rows on the
    // stack. Sample is evaluated exactly (Cols+1)*(rows+1) times.
    template <int Cols, class Sample>
    void grid(int rows, Sample sample, bool soft = false, bool cut = false) const {
        static_assert(Cols > 0 && Cols <= 64);
        Node strip[2][Cols + 1];
        for (int y = 0; y <= rows; ++y) {
            auto *cur = strip[y & 1], *prev = strip[(y + 1) & 1];
            for (int x = 0; x <= Cols; ++x)
                cur[x] = sample(x, y);
            if (y)
                for (int x = 0; x < Cols; ++x)
                    face(prev[x], prev[x + 1], cur[x + 1], cur[x], false, soft, cut);
        }
    }
};
} // namespace harbour3d
