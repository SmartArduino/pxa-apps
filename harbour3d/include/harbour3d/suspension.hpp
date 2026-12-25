#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "rig.hpp"
#include "vehicle.hpp"

namespace harbour3d {
struct Suspension {
    Bone body{};
    float base = 0, travel[4]{};
    template <class Actor, class Ground> void fit(const Actor &a, const Chassis &dims, Ground terrain) {
        float s = std::sin(a.yaw), c = std::cos(a.yaw), ground[4];
        P hubs[4];
        for (int i = 0; i < 4; i++) {
            hubs[i] = {(i % 2 ? 1.f : -1.f) * dims.halfTrack,
                       i < 2 ? dims.wheelbase - dims.rearAxleOffset : -dims.rearAxleOffset, 0};
            ground[i] = terrain(a.pos.x + c * hubs[i].x + s * hubs[i].y,
                                a.pos.z + c * hubs[i].y - s * hubs[i].x);
        }
        float bank = (ground[1] + ground[3] - ground[0] - ground[2]) / (4 * dims.halfTrack);
        float grade = (ground[0] + ground[1] - ground[2] - ground[3]) / (2 * dims.wheelbase);
        body.cr = 1 / std::sqrt(1 + bank * bank);
        body.sr = bank * body.cr;
        float pitch = std::atan(grade * body.cr);
        body.attach({}, {}, pitch);
        base = 0;
        for (int i = 0; i < 4; i++) {
            auto foot = body.rotate(hubs[i]);
            travel[i] =
                terrain(a.pos.x + c * foot.x + s * foot.y, a.pos.z + c * foot.y - s * foot.x) - foot.z;
            base += travel[i] * .25f;
        }
        for (auto &v : travel)
            v -= base;
    }
    P inverse(P a) const {
        float z = a.z * body.cr - a.x * body.sr;
        return {a.x * body.cr + a.z * body.sr, a.y * body.c + z * body.s, z * body.c - a.y * body.s};
    }
};
struct WheelState {
    float roll, steer;
};
struct CarRig {
    float hingeX = .842f, hingeY = .72f, hingeZ = .72f, pivotZ = .47f;
    template <class Pose, class Wheels>
    void animate(Pose &pose, const Chassis &dims, float pitch, float roll, float door,
                 Wheels wheels) const {
        auto &parts = pose.parts;
        // Suspension motion leaves the wheels grounded.
        parts[0].cr = std::cos(roll);
        parts[0].sr = std::sin(roll);
        parts[0].attach({0, 0, pivotZ}, {0, 0, pivotZ}, pitch);
        parts[7] = parts[0]; // cockpit follows the suspension
        for (int i = 0; i < 4; i++) {
            P hub{(i % 2 ? 1.f : -1.f) * (i < 2 ? dims.halfTrack : dims.rearHalfTrack),
                  i < 2 ? dims.wheelbase - dims.rearAxleOffset : -dims.rearAxleOffset,
                  i < 2 ? dims.frontWheelRadius : dims.rearWheelRadius};
            auto state = wheels(i);
            parts[i + 1].attach(hub, hub, -state.roll, state.steer);
        }
        for (int i = 0; i < 2; ++i) {
            float side = i ? 1 : -1;
            parts[5 + i] = parts[0];
            if (side * door > 0) {
                P hinge{side * hingeX, hingeY, hingeZ};
                parts[5 + i].attach(hinge, parts[0].apply(hinge), pitch, -door);
            }
        }
    }
};

} // namespace harbour3d
