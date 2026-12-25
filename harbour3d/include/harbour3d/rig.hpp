#pragma once
#include <pxa/game3d.hpp>
#include <cmath>
#include <cstdint>
namespace harbour3d {
// Keep asset coordinates in Blender space (X right, Y forward, Z up).
using P = pxa::game3d::Vec3;
struct Influence {
    uint16_t index;
    uint8_t target, weight;
};
struct Point {
    int16_t x, y, z;
    uint8_t part;
    uint8_t normal = 0;
};
static_assert(sizeof(Point) == 8);
template <class Material> struct Poly {
    uint16_t ids[4];
    uint8_t uv[8];
    int8_t n[3];
    Material surface;
    // Optional angle-weighted normals. Four high bits in the first
    // point index select smooth corners, leaving 4096 addressable points.
    constexpr unsigned index(unsigned corner) const { return ids[corner] & 4095u; }
    constexpr unsigned smoothMask() const { return ids[0] >> 12; }
};
struct Bone {
    float c = 1, s = 0, cy = 1, sy = 0, cr = 1, sr = 0;
    P offset{};
    P rotate(P v) const {
        float y = v.y * c - v.z * s;
        float x = v.x * cy + y * sy, z = v.y * s + v.z * c;
        return {x * cr - z * sr, y * cy - v.x * sy, z * cr + x * sr};
    }
    P apply(P v) const {
        P r = rotate(v);
        return {r.x + offset.x, r.y + offset.y, r.z + offset.z};
    }
    // Transpose of rotate(). Transform one light instead of every normal.
    P inverseRotate(P v) const {
        float x = v.x * cr + v.z * sr, z = v.z * cr - v.x * sr;
        float y = x * sy + v.y * cy;
        return {x * cy - v.y * sy, y * c + z * s, z * c - y * s};
    }
    void attach(P pivot, P target, float pitch, float yaw = 0) {
        c = std::cos(pitch);
        s = std::sin(pitch);
        cy = std::cos(yaw);
        sy = std::sin(yaw);
        P p = rotate(pivot);
        offset = {target.x - p.x, target.y - p.y, target.z - p.z};
    }
};
} // namespace harbour3d
