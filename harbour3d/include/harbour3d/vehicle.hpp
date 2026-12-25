#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "physics.hpp"

namespace harbour3d {
// Four pairs of wheel splashes. Births are spaced in simulation time, not
// render frames. After release a droplet stays in the world while the car
// turns away. Grounded movement and the cover query come from the game.
struct WheelSpray {
    struct Drop {
        Vec origin{}, velocity{};
        float age = 1, energy = 0;
        static constexpr float life = .29f;
        Vec position() const {
            return {origin.x + velocity.x * age, origin.z + velocity.z * age};
        }
        float rise() const {
            return 4.905f * age * (life - age);
        }
    } drops[8];
    unsigned cursor = 0;
    float clock = 0;

    template<class Exposed>
    void step(float dt, Vec start, Vec end, float yaw, float axle, float track,
              float rain, Exposed exposed) {
        if (!(dt > 0)) return;
        for (auto &d : drops) d.age = std::min(1.f, d.age + dt);
        const float dx = end.x - start.x, dz = end.z - start.z;
        const float d2 = dx*dx + dz*dz;
        // Ignore idling, blocked wheels, resuming after a pause and teleports.
        if (dt > .2f || !(rain > 0) || d2 <= 4*dt*dt || d2 > 48*48*dt*dt) {
            clock = 0;
            return;
        }
        const float speed = std::sqrt(d2)/dt;
        const float energy = std::min(1.f, (speed - 2.f) * .14f) * std::min(rain, 1.f);
        const float period = .115f - .04f * energy;
        clock += dt;
        if (clock < period) return;
        const float s = std::sin(yaw), c = std::cos(yaw);
        while (clock >= period) {
            clock -= period;
            const float t = 1.f - std::min(1.f, clock/dt);
            const Vec hub{start.x + t*dx + axle*s, start.z + t*dz + axle*c};
            for (int side : {-1, 1}) {
                const Vec p{hub.x + side*track*c, hub.z - side*track*s};
                if (!exposed(p)) continue;
                const float spread = energy * (.74f + .08f*((cursor*5u)%4u));
                const float across = side * (.66f + spread * 1.5f);
                const float slip = -.063f/dt;
                drops[cursor] = {p, {across*c + dx*slip, -across*s + dz*slip}, clock, spread};
                cursor = (cursor+1) % 8;
            }
        }
    }
};

// Brake lamps respond immediately, with a short incandescent afterglow.
// Opposing throttle is braking only until the vehicle stops.
struct StopLamp {
    float glow=0;
    void step(bool pressed, float dt) {
        glow = pressed ? 1.f : std::max(0.f,glow-std::max(dt,0.f)*6.f);
    }
    float emission(float damage) const {
        return glow * (1.f-easeRange(.30f,.83f,damage));
    }
};

// Visual roll for bicycles. Keep steering geometry independent of the
// artistic lean limit. Positive curvature is a right-hand turn.
struct BicycleLean {
    float limit = .128f;       // radians
    float knee = 5.4f;         // lateral acceleration in m/s^2
    float footSpeed = 1.f;     // upright below this forward speed
    float seatedSpeed = 2.6f;

    float target(float speed, float curvature) const {
        if (speed <= footSpeed || curvature == 0 || knee <= 0) return 0;
        float t = std::min(1.f, (speed-footSpeed)/std::max(.01f,seatedSpeed-footSpeed));
        float a = speed*speed*curvature;
        return limit * (t*t*(3-2*t)) * a/std::sqrt(knee*knee+a*a);
    }
    float step(float roll, float speed, float curvature, float dt) const {
        if (dt <= 0) return roll;
        float goal = target(speed,curvature);
        if (roll == goal) return roll;
        // Settle faster on braking or counter-steering. Do not overshoot.
        float rate = speed <= footSpeed ? 23.f :
                     (goal*roll < 0 || std::abs(goal)<std::abs(roll)) ? 14.f : 9.f;
        float next = goal + (roll-goal)*std::exp(-dt*rate);
        return std::abs(next-goal) < .00025f ? goal : next;
    }
};

// Small bicycle hop with a finite recovery. Keep physics and the two rigs on
// the same time base. Both tyres have zero clearance at take-off and landing.
struct BicycleHop {
    static constexpr float duration=.54f;
    float age=0, settle=0;
    bool active() const { return age>0; }
    bool start() {
        if (active() || settle>0) return false;
        age=.00001f;
        return true;
    }
    float phase() const { return age/duration; }
    float lift() const { float t=phase(); return 1.43f*t*(1-t); }
    float tilt() const { return .97f*lift()*(1-2*phase()); }
    float crouch() const { return .24f*lift()+.09f*std::sin(pi*settle/.18f); }
    void step(float dt) {
        settle=std::max(0.f,settle-dt);
        if (active() && (age+=dt)>=duration) {
            settle=std::max(0.f,.18f-(age-duration));
            age=0;
        }
    }
};

// Dimensions in metres, relative to the model origin. Steering rotates
// around the instantaneous centre of the rear axle, including in reverse.
struct Chassis {
    float wheelbase, rearAxleOffset, halfTrack, rearHalfTrack, frontWheelRadius, rearWheelRadius;
    float steer(float frontSteer, int i) const {
        if (i < 0 || i > 1)
            return 0;
        const float tangent = std::tan(frontSteer);
        const float side = i == 0 ? -1.0f : 1.0f;
        return std::atan2(tangent, 1.0f - side * (halfTrack / wheelbase) * tangent);
    }

    template <class Actor> Actor integrate(const Actor &car, float distance, float curvature) const {
        const float rotation = curvature * distance;
        const float halfTurn = rotation * 0.5f;
        const float chord =
            std::fabs(halfTurn) < 0.0001f ? distance : distance * std::sin(halfTurn) / halfTurn;
        const Vec rear = offset(car.pos, car.yaw, -rearAxleOffset);
        const Vec movedRear = offset(rear, car.yaw + halfTurn, chord);
        Actor next = car;
        next.yaw = wrapAngle(car.yaw + rotation);
        next.pos = offset(movedRear, next.yaw, rearAxleOffset);
        return next;
    }

    void rollWheels(float distance, float rotation, float (&wheelDistance)[4],
                    float (&wheelRoll)[4]) const {
        for (int i = 0; i < 4; ++i) {
            const float side = i % 2 == 0 ? -1.0f : 1.0f;
            float travelled = distance - side * (i < 2 ? halfTrack : rearHalfTrack) * rotation;
            if (i < 2) {
                const float lateral = wheelbase * rotation;
                travelled =
                    std::copysign(std::sqrt(travelled * travelled + lateral * lateral), distance);
            }
            const float radius = i < 2 ? frontWheelRadius : rearWheelRadius;
            wheelDistance[i] += travelled;
            wheelRoll[i] = wrapAngle(wheelRoll[i] + travelled / radius);
        }
    }
};

} // namespace harbour3d
