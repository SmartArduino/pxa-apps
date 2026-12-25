#pragma once
#include <cmath>

namespace harbour3d {
// The projection uses positive view Z and screen Y pointing down. Keep the
// planes in the model’s quantized units, so each plane needs only one
// support vertex, even for an entire street or a tall, narrow sign.
template <class Bounds, int UnitsPerMetre = 1> class Frustum {
    static_assert(UnitsPerMetre > 0);
    struct Plane {
        float x, y, z, limit;
        float minimum(const Bounds &b) const {
            return x * (x < 0 ? b.x1 : b.x0) + y * (y < 0 ? b.y1 : b.y0) + z * (z < 0 ? b.z1 : b.z0);
        }
        float maximum(const Bounds &b) const {
            return x * (x < 0 ? b.x0 : b.x1) + y * (y < 0 ? b.y0 : b.y1) + z * (z < 0 ? b.z0 : b.z1);
        }
        bool outside(const Bounds &b) const {
            return maximum(b) < limit;
        }
    };
    Plane planes[5];

  public:
    Frustum(float x, float y, float z, float s, float c, float sp, float cp, float halfU, float halfV,
            float near) {
        auto plane = [&](float side, float down, float forward, float offset = 0) {
            float along = forward * cp - down * sp;
            float a = along * s + side * c, b = -down * cp - forward * sp;
            float d = along * c - side * s;
            // Expand by two export units to cover rounding at the clip edge.
            return Plane{a, b, d, float(UnitsPerMetre) * (a * x + b * y + d * z + offset) - 2};
        };
        planes[0] = plane(0, 0, 1, near);
        planes[1] = plane(1, 0, halfU);
        planes[2] = plane(-1, 0, halfU);
        planes[3] = plane(0, 1, halfV);
        planes[4] = plane(0, -1, halfV);
    }
    bool visible(const Bounds &b, float far) const {
        for (const auto &plane : planes)
            if (plane.outside(b))
                return false;
        const auto &p = planes[0];
        // Opposite support vertex gives the nearest depth for the fog cutoff.
        return p.minimum(b) <= p.limit + far * float(UnitsPerMetre) + 4;
    }
    // The opposite of rejection needs an inset, not the expanded cull
    // planes. Supply the depth interval (far - near) in metres.
    bool contains(const Bounds &b, float depthInterval) const {
        for (const auto &p : planes)
            if (p.minimum(b) < p.limit + 4) return false;
        return planes[0].maximum(b) <= planes[0].limit + depthInterval * float(UnitsPerMetre);
    }
};
} // namespace harbour3d
