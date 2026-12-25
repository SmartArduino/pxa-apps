#pragma once
#include <pxa/game3d.hpp>
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace harbour3d {
// Resolve only a bounded central window, independent of display upscaling.
// Older SDKs and renderers do not support this record.
template<class Frame>
bool smoothForeground(Frame &frame, int width, int height, bool closeUp) {
    if constexpr (requires { frame.try_depth_edge_aa(0,0,width,height); }) {
        if (width < 8 || height < 8) return false;
        const int w = std::min(closeUp ? 232 : 176, width * (closeUp ? 4 : 3) / 5);
        const int h = std::min(closeUp ? 196 : 128, height * (closeUp ? 5 : 3) / 6);
        return frame.try_depth_edge_aa((width-w)/2, (height-h)*(closeUp ? 1 : 2)/(closeUp ? 2 : 3), w,h);
    }
    return false;
}

// PXA vertices use Q4 screen/texture coordinates and Q8 depth. Share
// Screen values across adjacent triangles. Each face keeps its own UV seam.
struct Projection {
    using V = pxa::game3d::Vec3;
    static constexpr float nearPlane = .16f;
    const int width, height;
    const float focal, halfV, halfU;
    pxa::game3d::Projector project;
    // Dimensions and vertical field of view must be valid for the PXA target.
    Projection(int w, int h, float fov)
        : width(w), height(h), focal(h * .5f / std::tan(fov * .5f)), halfV(h * .5f / focal),
          halfU(w * .5f / focal), project(*pxa::game3d::Projector::create(w, h, fov, nearPlane, 155.f)) {
    }
    // The SDK clipper handles the near plane and viewport intersections. Fully
    // visible points are projected once and shared by all adjoining polygons.
    struct Screen {
        V v;
        uint16_t id, depth;
        int16_t x, y;
        uint8_t clip;
        uint8_t extra;
    };
    // Small bevels, spokes and fingers frequently miss every sample. Test
    // their Q4 bounds before evaluating the material or building a command.
    // Clipping may create new points, so leave that case to the clipper.
    // For a triangle d repeats c. Test both opposite vertices for a quad
    // because quantisation can fold even an originally convex corner.
    struct Footprint {
        int left, right, top, bottom;
        static Footprint of(const Screen &a, const Screen &b, const Screen &c, const Screen &d) {
            // Avoid constructing four temporary initializer lists in
            // size-optimised Wasm builds for every visible face.
            return {std::min(std::min(a.x,b.x),std::min(c.x,d.x)),
                    std::max(std::max(a.x,b.x),std::max(c.x,d.x)),
                    std::min(std::min(a.y,b.y),std::min(c.y,d.y)),
                    std::max(std::max(a.y,b.y),std::max(c.y,d.y))};
        }
        // Only needed after clipping. Visible polygons reuse the bounds
        // from sample rejection for mip selection and span classification.
        static Footprint clipped(const pxa::game::Vertex *p, size_t n) {
            Footprint r{p->x_q4,p->x_q4,p->y_q4,p->y_q4};
            for (size_t i=1; i<n; ++i) {
                r.left=std::min(r.left,int(p[i].x_q4));
                r.right=std::max(r.right,int(p[i].x_q4));
                r.top=std::min(r.top,int(p[i].y_q4));
                r.bottom=std::max(r.bottom,int(p[i].y_q4));
            }
            return r;
        }
        bool empty() const {
            return ((left+7)&~15)+8>right || ((top+7)&~15)+8>bottom;
        }
    };
    static bool missesSamples(const Screen &a, const Screen &b, const Screen &c, const Screen &d,
                              Footprint &bounds) {
        if (a.clip | b.clip | c.clip | d.clip) {
            bounds={0,-1,0,-1};
            return false;
        }
        bounds=Footprint::of(a,b,c,d);
        const int x0=(bounds.left+7)&~15, x1=(bounds.right-8)&~15;
        const int y0=(bounds.top+7)&~15, y1=(bounds.bottom-8)&~15;
        if (x1<x0 || y1<y0) return true;
        if (x0 != x1 || y0 != y1) return false;
        auto outside = [=](const Screen &p, const Screen &q, const Screen &r, const Screen &s) {
            const int dx = q.x-p.x, dy = q.y-p.y;
            const int test = dx*(y0+8-p.y)-dy*(x0+8-p.x);
            // Leave one subpixel of tolerance for fixed-point edge steps.
            if (std::abs(test) <= std::abs(dx)+std::abs(dy)) return false;
            const int u = dx*(r.y-p.y)-dy*(r.x-p.x);
            const int v = dx*(s.y-p.y)-dy*(s.x-p.x);
            return test < 0 ? u >= 0 && v >= 0 : u <= 0 && v <= 0;
        };
        return outside(a,b,c,d) || outside(b,c,d,a) || outside(c,d,a,b) || outside(d,a,b,c);
    }
    static bool missesSamples(const Screen &a, const Screen &b, const Screen &c, const Screen &d) {
        Footprint bounds;
        return missesSamples(a,b,c,d,bounds);
    }
    // Only for groups fully inside the inset frustum, including near and
    // far. Keep the same rounding as the individual vertex path.
    Screen screenInside(V v, uint16_t id) const {
        float scale = focal * 16 / v.z;
        return {v, id, uint16_t(v.z * 256 + .5f),
                int16_t(width * 8 + v.x * scale + .5f),
                int16_t(height * 8 + v.y * scale + .5f), 0, 0};
    }
    Screen screen(V v, uint16_t id) const {
        Screen p{v, id, 0, 0, 0, 0, 0};
        const float halfH = halfV * v.z, halfW = halfU * v.z;
        p.clip = (v.z < nearPlane ? 1 : 0) | (v.z > 155 ? 2 : 0) | (v.x < -halfW ? 4 : 0) |
                 (v.x > halfW ? 8 : 0) | (v.y < -halfH ? 16 : 0) | (v.y > halfH ? 32 : 0);
        if (!p.clip) {
            float scale = focal * 16 / v.z;
            p.x = std::clamp(int(width * 8 + v.x * scale + .5f), 0, width * 16);
            p.y = std::clamp(int(height * 8 + v.y * scale + .5f), 0, height * 16);
            p.depth = uint16_t(v.z * 256 + .5f);
        }
        return p;
    }
    struct Corner {
        int16_t u, v;
        uint8_t light;
    };
    using Wire = pxa::game::Vertex;
    size_t encode(Wire (&out)[10], Screen *(&points)[4], const Corner (&attr)[4], int count) const {
        if (count < 3 || count > 4)
            return 0;
        int crossed = 0, outside = 63;
        for (int i = 0; i < count; i++) {
            crossed |= points[i]->clip;
            outside &= points[i]->clip;
        }
        if (outside)
            return 0;
        if (crossed) {
            pxa::game3d::FixedMeshVertex input[4];
            for (int i = 0; i < count; i++)
                input[i] = {points[i]->v, attr[i].u, attr[i].v, attr[i].light};
            return project.project_polygon_fixed({input, size_t(count)}, out).value_or(0);
        }
        return encodeInside(out,points,attr,count);
    }
    // Caller has already checked all clip bits while finding the footprint.
    static size_t encodeInside(Wire (&out)[10], Screen *(&points)[4], const Corner (&attr)[4], int count) {
        if (count<3 || count>4) return 0;
        for (int i = 0; i < count; i++) {
            auto p = points[i];
            out[i] = {.x_q4 = p->x,
                      .y_q4 = p->y,
                      .u_q4 = attr[i].u,
                      .v_q4 = attr[i].v,
                      .light = attr[i].light,
                      .depth_q8 = p->depth};
        }
        return count;
    }
    // The host quantizes reciprocal depth before interpolating UVs. A common
    // factor of two doubles its distant precision without changing u/z : 1/z.
    // Apply it once after clipping, to every path sharing the depth buffer.
    static void packDepth(Wire *out, size_t count) {
        static_assert(nearPlane * 128 > 9); // 524288 / depth must fit in 16 bits.
        for (size_t i = 0; i < count; i++)
            out[i].depth_q8 = (out[i].depth_q8 + 1u) >> 1;
    }
};
} // namespace harbour3d
