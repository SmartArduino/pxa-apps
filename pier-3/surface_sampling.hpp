#pragma once
#include "materials.hpp"
#include "../harbour3d/include/harbour3d/uv.hpp"
#include <algorithm>
#include <cmath>

namespace tide {
// A texture binding and its logical UV transform. Keep hardware wrap for
// repeated surfaces. An atlas island must instead stay on its own side of
// each border, including when a polygon is clipped through the viewport.
struct Sampling {
    Material slot;
    int x = 0, y = 0, shift = 0, cell = 0;
    static constexpr Sampling original(Material t) {
        int i = packedIndex(t);
        if (i >= 0)
            return {BLACK, 64 * (i % 3), 64 * (i / 3), 0, 64};
        return {t};
    }
    static constexpr int continuous = -1;
    static constexpr int closeSign = -2, blade = -3;
    static constexpr Sampling shop(Material t, int u, int level) {
        if (u < ShopIsland::start*16)
            return {t, level ? 160 : 0, level == 2 ? 100 : 0, level, continuous};
        const int i = (u/16 - ShopIsland::start) / ShopIsland::size;
        const int base = ShopIsland::start + i*ShopIsland::size;
        return {t, ShopIsland::x(i,level) - (base >> level), ShopIsland::y(i,level),
                level, ShopIsland::size};
    }
    static constexpr int island(Material m) {
        switch (m) {
        case MOTOR:
        case WHARF:
        case QUARTER:
        case FRONTAGE:
            return 48;
        case DETAIL:
        case FLEET:
            return 32;
        default:
            return tileSize(m);
        }
    }
    static constexpr Sampling select(Material t, int level, bool wrap) {
        if (!level)
            return original(t);
        for (const auto &p : repeats)
            if (t == p.source)
                return {p.slot, 0, 0, p.shift, 0};
        if (wrap)
            return original(t);
        if (level == 2)
            for (auto p : smallPages)
                if (p.source == t && p.shift == 2)
                    return {farPage, p.x, p.y, p.shift, island(t)};
        if (auto p = filterPage(t))
            return {p->atlas, p->x, p->y, 1, t == PANEL ? 0 : island(t)};
        if (t == WHARF || t == FLEET || t == WOOD)
            for (auto p : smallPages)
                if (p.source == t && p.shift == 1)
                    return {farPage, p.x, p.y, 1, island(t)};
        return original(t);
    }
    void apply(pxa::game::Vertex *p, size_t n) const {
        if (!shift && !cell)
            return;
        if (cell==closeSign) {
            const auto a=slot==NOTICE ? Fascia::street(y!=0) : Fascia::close(x);
            for (size_t k=0;k<n;++k) {
                int u=p[k].u_q4-(x%3)*1024, v=p[k].v_q4-(x/3)*384;
                p[k].u_q4=a.x*16+std::clamp((u*a.width+32)/64,12,a.width*16-12);
                p[k].v_q4=a.y*16+std::clamp((v*a.height+12)/24,12,a.height*16-12);
            }
            return;
        }
        if (cell==blade) {
            // Keep the complete clipped face in its original blade cell.
            constexpr int w=32*16,h=64*16;
            int u=0,v=0;
            for (size_t k=0;k<n;++k) { u+=p[k].u_q4; v+=p[k].v_q4; }
            int l=std::clamp(u/int(n)/w,0,3)*w, t=std::clamp(v/int(n)/h,0,1)*h;
            for (size_t k=0;k<n;++k) {
                p[k].u_q4=x*16+std::clamp(p[k].u_q4>>shift,(l>>shift)+10,((l+w)>>shift)-10);
                p[k].v_q4=y*16+std::clamp(p[k].v_q4>>shift,(t>>shift)+10,((t+h)>>shift)-10);
            }
            return;
        }
        // All twenty floor faces share a chart, even at reduced resolution.
        // Insetting each 40px square separately skips samples along every join.
        if (cell == continuous) {
            for (size_t k = 0; k < n; ++k) {
                p[k].u_q4 = x*16 + std::clamp(p[k].u_q4 >> shift, 10, (160*16 >> shift)-10);
                p[k].v_q4 = y*16 + std::clamp(p[k].v_q4 >> shift, 10, (200*16 >> shift)-10);
            }
            return;
        }
        if (!cell && !x && !y) {
            for (size_t k = 0; k < n; ++k) {
                p[k].u_q4 >>= shift;
                p[k].v_q4 >>= shift;
            }
            return;
        }
        // The sign page contains a 3x4 grid of 64x24 panels. All other
        // packed pages are square cells. Use one cell for the entire face.
        const int cw = (cell ? cell : 64) * 16, ch = (cell ? cell : 24) * 16;
        int u = 0, v = 0;
        for (size_t k = 0; k < n; ++k) {
            u += p[k].u_q4;
            v += p[k].v_q4;
        }
        int u0 = (u / int(n) / cw * cw) >> shift;
        int v0 = (v / int(n) / ch * ch) >> shift;
        int u1 = u0 + (cw >> shift), v1 = v0 + (ch >> shift);
        for (size_t k = 0; k < n; ++k) {
            p[k].u_q4 = x * 16 + std::clamp(p[k].u_q4 >> shift, u0 + 10, u1 - 10);
            p[k].v_q4 = y * 16 + std::clamp(p[k].v_q4 >> shift, v0 + 10, v1 - 10);
        }
    }
};

using harbour3d::shallowUV;

// The triangle rasterizer uses signed UVs. Bring the whole clipped polygon
// close to zero by subtracting full page periods. Never shift separate
// corners or the two triangles independently.
inline void centerUV(Material slot, pxa::game::Vertex *p, int count) {
    int w = tileSize(slot), h = w;
    switch (slot) {
    case QUARTER:
    case FRONTAGE:
        w = ShopIsland::width;
        h = ShopIsland::height;
        break;
    case DISTANT:
        w = filterWidth;
        h = filterHeight;
        break;
    case GLASS:
        w = detailWidth;
        h = detailRows;
        break;
    case NOTICE:
        w = dialWidth;
        h = dialHeight;
        break;
    case NUM:
        w = h = coachWidth;
        break;
    case MOTOR:
        h = motorHeight;
        break;
    case TYRE:
        w = actorWidth;
        h = actorHeight;
        break;
    case FLEET:
    case PAINT:
    case DETAIL:
        w = wardrobeWidth;
        h = wardrobeHeight;
        break;
    case SHADOW:
        w = shadowWidth;
        h = shadowHeight;
        break;
    case HEAD:
        w = h = castPageSize;
        break;
    case PANEL:
        h = panelHeight;
        break;
    case BLACK:
        w = packedSize;
        h = packedHeight;
        break;
    case NEON:
        w = neonWidth;
        h = neonHeight;
        break;
    case farPage:
        w = farWidth;
        h = farHeight;
        break;
    default:
        if (packedIndex(slot) >= 0)
            for (auto p : repeats)
                if (p.slot == slot)
                    w = h = tileSize(p.source) >> p.shift;
        break;
    }
    // No division by depth is needed for a bounded affine span. Retain
    // positive UVs for the scanline sampler, including packed pages.
    if (shallowUV(p, count))
        return;
    int u = 0, v = 0;
    for (int k = 0; k < count; ++k) {
        u += p[k].u_q4;
        v += p[k].v_q4;
    }
    auto period = [count](int sum, int dim) {
        int step = dim * 16;
        int round = count * step / 2;
        return ((sum + (sum < 0 ? -round : round)) / (count * step)) * step;
    };
    int du = period(u, w), dv = period(v, h);
    if (du || dv)
        for (int k = 0; k < count; ++k) {
            p[k].u_q4 -= du;
            p[k].v_q4 -= dv;
        }
}
} // namespace tide
