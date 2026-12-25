#pragma once
#include "scene.hpp"
#include <optional>

namespace harbour3d {
// The ray parameter measures forward camera depth (not Euclidean distance).
// Consequently ray.at(radius) lies on the plane through the orbit target.
struct PickRay {
    P eye, direction;
    P at(float t) const {
        return {eye.x + t * direction.x, eye.y + t * direction.y, eye.z + t * direction.z};
    }
    // The caller brackets a single crossing of an arbitrary height field.
    // A missed or horizontal ray must never turn into an infinite placement.
    template <class Height> std::optional<P> ground(float near, float far, Height height) const {
        auto gap = [&](float t) {
            P p = at(t);
            return p.y - height(p.x, p.z);
        };
        if (!(far > near && near >= 0 && gap(near) >= 0 && gap(far) <= 0))
            return {};
        for (int i = 0; i < 18; ++i) {
            float t = (near + far) * .5f;
            if (gap(t) > 0)
                near = t;
            else
                far = t;
        }
        return at((near + far) * .5f);
    }
};
inline Camera orbitCamera(P target, float radius, float yaw, float pitch) {
    Camera c{target, yaw, pitch};
    c.eye.x -= radius * c.cp * c.s;
    c.eye.y += radius * c.sp;
    c.eye.z -= radius * c.cp * c.c;
    return c;
}
inline PickRay pickRay(const Camera &c, float x, float y) {
    // Inputs are signed screen offsets from the principal point divided
    // by the focal length. Positive screen Y points down.
    float d = c.cp - c.sp * y;
    return {c.eye, {c.c * x + c.s * d, -c.cp * y - c.sp, c.c * d - c.s * x}};
}
} // namespace harbour3d
