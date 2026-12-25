#pragma once

namespace harbour3d {
// Rectangular opening on a constant-X wall. Distances are unnormalised:
// a common outside bit for all vertices proves the entire convex face hidden.
// Keep anything crossing the facade, or viewed from inside the room.
struct DoorPortal {
    float offset, front, eyeY, eyeZ, lo, hi, floor, top;
    int side;
    template<class Eye>
    DoorPortal(Eye eye, int outward, float x, float z0, float z1, float bottom, float head,
               float pad = .035f)
        : offset((eye.x - x) * outward), front(x), eyeY(eye.y), eyeZ(eye.z),
          lo(z0 - pad), hi(z1 + pad), floor(bottom - pad), top(head + pad), side(outward) {}
    unsigned outside(float x, float z) const {
        const float d = (front - x) * side;
        if (d < 0 || offset <= .01f)
            return 0;
        const float q = eyeZ * d + z * offset;
        return unsigned(q < lo * (d + offset)) | (unsigned(q > hi * (d + offset)) << 1);
    }
    unsigned outside(float x, float y, float z) const {
        const float d = (front - x) * side;
        if (d < 0 || offset <= .01f)
            return 0;
        const float h = eyeY * d + y * offset;
        return outside(x, z) | (unsigned(h < floor * (d + offset)) << 2) |
               (unsigned(h > top * (d + offset)) << 3);
    }
    template<class Point> bool sees(Point p, float radius) const {
        return !(outside(p.x-radius, p.z-radius) & outside(p.x+radius, p.z-radius) &
                 outside(p.x-radius, p.z+radius) & outside(p.x+radius, p.z+radius));
    }
};
} // namespace harbour3d
