#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace harbour3d {
struct Vec {
    float x, z;
};

inline constexpr float pi = 3.14159265358979323846f;
inline Vec offset(Vec position, float yaw, float distance) {
    return {position.x + std::sin(yaw) * distance, position.z + std::cos(yaw) * distance};
}

inline float distanceSq(Vec a, Vec b) {
    const float dx = a.x - b.x;
    const float dz = a.z - b.z;
    return dx * dx + dz * dz;
}

inline Vec unitVector(Vec from, Vec to, Vec fallback) {
    const float dx = to.x - from.x;
    const float dz = to.z - from.z;
    const float length = std::sqrt(dx * dx + dz * dz);
    if (length < .0001f)
        return fallback;
    return {dx / length, dz / length};
}

inline Vec translate(Vec point, Vec direction, float distance) {
    return {point.x + direction.x * distance, point.z + direction.z * distance};
}

inline float approach(float value, float goal, float change) {
    if (value < goal)
        return std::min(value + change, goal);
    return std::max(value - change, goal);
}

inline float wrapAngle(float angle) {
    if (angle > pi)
        return angle - 2.0f * pi;
    if (angle <= -pi)
        return angle + 2.0f * pi;
    return angle;
}

inline float easeRange(float low, float high, float p) {
    const float t = std::clamp((p - low) / (high - low), 0.f, 1.f);
    return t * t * (3 - 2 * t);
}

// Steer around a person on a straight footpath. Keep the passing side in
// path coordinates until clear, so a tiny turn cannot reverse the detour.
// The caller still checks the actual next step against walls and actors.
struct PassingLane {
    int8_t side = 0;
    Vec aim(Vec foot, Vec heading, Vec goal, Vec obstacle, float clearance) {
        const float dx=obstacle.x-foot.x, dz=obstacle.z-foot.z;
        const float ahead=dx*heading.x+dz*heading.z;
        const Vec right{heading.z,-heading.x};
        const float lateral=(goal.x-obstacle.x)*right.x+(goal.z-obstacle.z)*right.z;
        if (ahead < -.35f || ahead > 2.2f || std::abs(lateral)>=clearance || clearance<=0) {
            side=0;
            return goal;
        }
        if (!side) side=lateral<0 ? -1 : 1;
        const float blend=1.f-easeRange(.85f,2.2f,ahead);
        return translate(goal,right,(side*clearance-lateral)*blend);
    }
};

template <class Actor>
inline void animateWalk(Actor &actor, float distance, float stride, float rotation, float dt) {
    if (!(dt > 0))
        return;
    actor.stride = approach(actor.stride, stride, 5.5f * dt);
    const float cycleDistance = 1.36f + 0.72f * std::clamp((actor.stride - 1.0f) / 0.4f, 0.0f, 1.0f);
    actor.gait = wrapAngle(actor.gait + distance * (2.0f * pi / cycleDistance));
    actor.turnLean =
        approach(actor.turnLean, std::clamp(rotation / (2.6f * dt), -1.0f, 1.0f), 7.0f * dt);
    if (std::fabs(distance) < 0.3f * dt) {
        actor.turnGait = wrapAngle(actor.turnGait + rotation * 4.6f);
    }
}

struct Bounds {
    float x0, z0, x1, z1;
};

template <class Rectangle> inline bool hitsRect(Vec point, float radiusSq, const Rectangle &bounds) {
    const float dx = std::max({bounds.x0 - point.x, 0.0f, point.x - bounds.x1});
    const float dz = std::max({bounds.z0 - point.z, 0.0f, point.z - bounds.z1});
    return dx * dx + dz * dz <= radiusSq;
}

// The outward normal of a rounded rectangle corner. Face contacts keep
// their original axis response. A center inside the rectangle has no corner.
inline Vec circleCornerNormal(Vec center, const Bounds &bounds) {
    Vec nearest{std::clamp(center.x, bounds.x0, bounds.x1), std::clamp(center.z, bounds.z0, bounds.z1)};
    if (center.x == nearest.x || center.z == nearest.z)
        return {};
    return unitVector(nearest, center, {});
}

inline Vec slideVector(Vec displacement, Vec normal) {
    float into = std::min(0.f, displacement.x * normal.x + displacement.z * normal.z);
    return translate(displacement, normal, -into);
}

// Fraction of the desired translation that remains collision free. The caller
// supplies the broad phase and may probe along a curved trajectory.
template <class Contact> float safeFraction(Contact collides, int iterations = 8) {
    if (!collides(1.f))
        return 1.f;
    float lo = 0, hi = 1;
    for (int i = 0; i < iterations; ++i) {
        float mid = (lo + hi) * .5f;
        if (collides(mid))
            hi = mid;
        else
            lo = mid;
    }
    return lo;
}

} // namespace harbour3d
