#pragma once
#include <pxa/game3d.hpp>
#include <algorithm>
#include <cmath>

namespace harbour3d {
struct WallProjection {
    using V = pxa::game3d::Vec3;
    using Point = pxa::game::Vertex;
    V normal, axisU, axisV;
    float distance, inverseFocal;
    int cx, cy;
    int maxSpan = 88;
    // Subdivision is budgeted in reference pixels. Sampling and clipping
    // always use the actual render target and its full-precision coordinates.
    int pixelScale = 1;
    int minU, maxU, minV, maxV;
    static V cross(V a, V b) {
        return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
    }
    static V diff(V a, V b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
    static float dot(V a, V b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

    // Invert the original camera-space wall basis, including the Blender UVs.
    // Works for sloping walls and opposite windings, independent of the clip fan.
    WallProjection(V p, V q, V r, auto &attr, int width, int height, float focal)
        : inverseFocal(1 / (16 * focal)), cx(width * 8), cy(height * 8) {
        V a = diff(q, p), b = diff(r, p);
        normal = cross(a, b);
        distance = dot(normal, p);
        V i = cross(b, p), j = cross(p, a);
        auto axis = [&](float u, float v, float w) {
            return V{normal.x * u + i.x * (v - u) + j.x * (w - u),
                     normal.y * u + i.y * (v - u) + j.y * (w - u),
                     normal.z * u + i.z * (v - u) + j.z * (w - u)};
        };
        axisU = axis(attr[0].u, attr[1].u, attr[3].u);
        axisV = axis(attr[0].v, attr[1].v, attr[3].v);
        minU = maxU = attr[0].u;
        minV = maxV = attr[0].v;
        for (int k = 1; k < 4; k++) {
            minU = std::min(minU, int(attr[k].u));
            maxU = std::max(maxU, int(attr[k].u));
            minV = std::min(minV, int(attr[k].v));
            maxV = std::max(maxV, int(attr[k].v));
        }
    }
    bool sample(Point &p) const {
        V ray{(p.x_q4 - cx) * inverseFocal, (p.y_q4 - cy) * inverseFocal, 1};
        float inv = 1 / dot(normal, ray);
        float z = distance * inv;
        if (!(z >= .15f && z < 156.f))
            return false;
        p.depth_q8 = uint16_t(z * 256 + .5f);
        p.u_q4 = std::clamp(int(std::round(dot(axisU, ray) * inv)), minU, maxU);
        p.v_q4 = std::clamp(int(std::round(dot(axisV, ray) * inv)), minV, maxV);
        return true;
    }
    // Only bisect wide spans or patches whose depth changes rapidly. Split
    // on whole pixels and reuse the same rounded intersection in both halves.
    static constexpr int levels = 6;
    struct Patch {
        // A convex clipped input has at most ten corners. Each split can
        // introduce at most one additional corner on either side.
        Point pts[10 + levels];
        int count = 0;
        void add(Point p) {
            if (!count || pts[count - 1].x_q4 != p.x_q4 || pts[count - 1].y_q4 != p.y_q4)
                pts[count++] = p;
        }
    };
    template <class Emit> void draw(Point *pts, int count, int depth, const Emit &emit) const {
        int lo[2] = {pts[0].x_q4, pts[0].y_q4}, hi[2] = {lo[0], lo[1]};
        int nearZ = pts[0].depth_q8, farZ = nearZ;
        for (int i = 1; i < count; i++) {
            lo[0] = std::min(lo[0], int(pts[i].x_q4));
            hi[0] = std::max(hi[0], int(pts[i].x_q4));
            lo[1] = std::min(lo[1], int(pts[i].y_q4));
            hi[1] = std::max(hi[1], int(pts[i].y_q4));
            nearZ = std::min(nearZ, int(pts[i].depth_q8));
            farZ = std::max(farZ, int(pts[i].depth_q8));
        }
        int w = hi[0] - lo[0], h = hi[1] - lo[1];
        int limit = 16 * pixelScale * std::min(maxSpan, std::max(84000 / farZ, 32));
        bool steep = farZ * 4 > nearZ * 5;
        if (!depth || count > 10 + levels - 2 ||
            (std::max(w, h) <= limit && (!steep || std::max(w, h) <= 16 * 18 * pixelScale))) {
            emit(pts, count);
            return;
        }
        int axis = steep ? w * std::abs(normal.x) < h * std::abs(normal.y) : h > w;
        int cut = ((lo[axis] + hi[axis] + 16) / 32) * 16;
        auto coord = [&](Point p) { return (axis ? p.y_q4 : p.x_q4) - cut; };
        if (cut <= lo[axis] || cut >= hi[axis]) {
            emit(pts, count);
            return;
        }
        Patch first, second;
        auto a = pts[count - 1];
        for (int i = 0; i < count; i++) {
            auto b = pts[i];
            int left = coord(a), right = coord(b);
            if (left * right < 0) {
                float t = float(left) / (left - right);
                Point mid{};
                mid.x_q4 = axis ? int(a.x_q4 + t * (b.x_q4 - a.x_q4) + .5f) : cut;
                mid.y_q4 = axis ? cut : int(a.y_q4 + t * (b.y_q4 - a.y_q4) + .5f);
                mid.light = uint8_t(a.light + t * (b.light - a.light) + .5f);
                if (!sample(mid)) {
                    emit(pts, count);
                    return;
                }
                first.add(mid);
                second.add(mid);
            }
            if (right <= 0)
                first.add(b);
            if (right >= 0)
                second.add(b);
            a = b;
        }
        if (first.count < 3 || second.count < 3) {
            emit(pts, count);
            return;
        }
        draw(first.pts, first.count, depth - 1, emit);
        draw(second.pts, second.count, depth - 1, emit);
    }
};
} // namespace harbour3d
