#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace harbour3d {
// Planar shadow proxy. Coordinates are relative to a world-space anchor,
// independent of the eye. Quantize once, before the cache comparison.
struct ShadowStamp {
    static constexpr int width = 48, height = 64, capacity = 88;
    struct Point { float x, z; };
    struct Stroke {
        int16_t x, z, u, v;
        uint8_t radius, ink;
    };
    static_assert(sizeof(Stroke) == 10);
    Stroke strokes[capacity];
    unsigned count = 0;
    bool overflow = false;
    void line(Point a, Point b, float radius, uint8_t ink = 9) {
        if (count == capacity) { overflow = true; return; }
        auto metric = [](float x) {
            return int16_t(std::round(std::clamp(x, -32.f, 32.f) * 128.f));
        };
        strokes[count++] = {metric(a.x), metric(a.z), metric(b.x), metric(b.z),
                            uint8_t(std::clamp(int(radius*256.f+.5f),1,255)),ink};
    }
    bool same(const ShadowStamp &other) const {
        return count == other.count && !overflow && !other.overflow &&
               !std::memcmp(strokes,other.strokes,count*sizeof(Stroke));
    }
    // Fit a constant world-space texel pitch when possible. An integral
    // origin keeps the grid planted as the arms swing past the torso.
    struct Bounds {
        float x, z, dx, dz;
    };
    Bounds bake(uint8_t *pixels) const {
        std::memset(pixels, 0, width*height);
        int xmin = 0, xmax = 0, zmin = 0, zmax = 0;
        for (unsigned i=0; i<count; ++i) {
            const auto &s = strokes[i];
            const int r = (s.radius+1)/2;
            xmin = std::min(xmin, std::min(s.x,s.u)-r);
            xmax = std::max(xmax, std::max(s.x,s.u)+r);
            zmin = std::min(zmin, std::min(s.z,s.v)-r);
            zmax = std::max(zmax, std::max(s.z,s.v)+r);
        }
        const int px = std::max(3,(xmax-xmin+width-6)/(width-5));
        const int pz = std::max(3,(zmax-zmin+height-6)/(height-5));
        const int ox = (xmin+xmax)/(2*px)-width/2;
        const int oz = (zmin+zmax)/(2*pz)-height/2;
        const float sx = 1.f/px, sz = 1.f/pz;
        for (unsigned i=0; i<count; ++i) {
            const auto &s = strokes[i];
            const float r = s.radius*.5f;
            const float fringe = .62f*std::max(px,pz);
            const float outer = r+fringe, inner = std::max(0.f,r-fringe);
            const float gain = s.ink/(outer*outer-inner*inner);
            const float dx = s.u-s.x, dz = s.v-s.z;
            const float inv = 1.f/std::max(1.f,dx*dx+dz*dz);
            const int left = std::max(1,int((std::min(s.x,s.u)-outer)*sx-ox));
            const int right = std::min(width-2,int((std::max(s.x,s.u)+outer)*sx-ox));
            const int top = std::max(1,int((std::min(s.z,s.v)-outer)*sz-oz));
            const int bottom = std::min(height-2,int((std::max(s.z,s.v)+outer)*sz-oz));
            for (int y=top;y<=bottom;++y) {
                float b = (oz+y+.5f)*pz-s.z;
                auto row = pixels+y*width;
                for (int x=left;x<=right;++x) {
                    float a = (ox+x+.5f)*px-s.x;
                    const float t = std::clamp((a*dx+b*dz)*inv,0.f,1.f);
                    a -= t*dx;
                    float e = b-t*dz;
                    float value = (outer*outer-a*a-e*e)*gain;
                    if (value >= 1.f)
                        row[x] = std::max(row[x],uint8_t(std::min(float(s.ink),value+.5f)));
                }
            }
        }
        return {ox*px/128.f,oz*pz/128.f,width*px/128.f,height*pz/128.f};
    }
};
} // namespace harbour3d
