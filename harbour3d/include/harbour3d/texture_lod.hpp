#pragma once
#include "wall_projection.hpp"
#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace harbour3d {
// Two bits per world face. The exporter keeps face IDs stable across eviction.
// Use the original plane rather than clipped edges: rotating past the viewport
// must not alter the filter for the part of a facade that is still visible.
template <std::size_t Faces> struct TextureLod {
    std::array<uint8_t, (Faces + 3) / 4> levels{};

    // Independently hinted lettering is selected by projected size, rather
    // than by the texel density of an arbitrary source atlas. Use the
    // original edges: clipping at the frame border must not shrink the text.
    int printSize(int id, WallProjection::V a, WallProjection::V b, WallProjection::V c,
                  float focal, float aspect) {
        auto project = [focal](WallProjection::V p) {
            float k = focal / std::max(.16f, p.z);
            return WallProjection::V{p.x*k,p.y*k,0};
        };
        const auto p = project(a);
        auto span2 = [&](WallProjection::V v) {
            auto d = WallProjection::diff(project(v),p);
            return d.x*d.x + d.y*d.y;
        };
        const float size2 = std::min(span2(b), span2(c)*aspect*aspect);
        const bool track = id >= 0 && std::size_t(id) < Faces;
        const unsigned shift = track ? (id & 3)*2 : 0;
        const int prior = track ? (levels[id >> 2] >> shift) & 3 : 0;
        auto above = [&](int level, int threshold, int band) {
            int edge = threshold + (prior >= level ? -band : band);
            return size2 >= edge*edge;
        };
        const int level = above(3,149,10) ? 3 : above(2,80,6) ? 2 : above(1,40,3) ? 1 : 0;
        if (track) {
            auto &bits = levels[id >> 2];
            bits = (bits & ~(3u << shift)) | (level << shift);
        }
        return level;
    }

    int choose(int id, float footprint, float area) {
        if (id < 0 || std::size_t(id) >= Faces)
            return footprint > area * 9.f ? 2 : footprint > area * 2.56f ? 1 : 0;
        auto &bits = levels[id >> 2];
        const int offset = (id & 3) * 2;
        const int prior = (bits >> offset) & 3;
        const int level = footprint > area * (prior == 2 ? 4.41f : 7.29f) ? 2
                        : footprint > area * (prior ? 1.10f : 1.96f) ? 1 : 0;
        bits = (bits & ~(3 << offset)) | (level << offset);
        return level;
    }

    // Q4 UV inputs. Compare squared footprints so no square root or log is
    // needed. For angled surfaces the major gradient catches detail that is
    // compressed on one axis only. Bound its influence to preserve the other.
    template <class Corner>
    int select(int id, WallProjection::V a, WallProjection::V b, WallProjection::V c,
               Corner *uv, int last, float z, float focal, float bias = 1) {
        using W = WallProjection;
        auto n = W::cross(W::diff(b, a), W::diff(c, a));
        const float plane = std::abs(W::dot(n, a));
        const float area = plane * (256 * focal * focal);
        const int du = uv[1].u - uv[0].u, dv = uv[1].v - uv[0].v;
        const int eu = uv[last].u - uv[0].u, ev = uv[last].v - uv[0].v;
        float footprint = std::abs(float(du) * ev - float(dv) * eu) * z * z * z;
        if (id >= 0 && footprint > area * .105f && footprint < area * 7.29f && area > 0) {
            auto x = W::cross(c, a), y = W::cross(a, b);
            auto length2 = [&](int d, int e) {
                float p = x.x * d + y.x * e, q = x.y * d + y.y * e;
                return p*p + q*q;
            };
            const float major = std::max(length2(du, eu), length2(dv, ev));
            const float stretch = major * z * z * .81f / plane;
            footprint = std::max(footprint, std::min(footprint * 8, stretch));
        }
        return choose(id, footprint * bias, area);
    }
};
} // namespace harbour3d
