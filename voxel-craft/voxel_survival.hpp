#pragma once

#include "voxel_mesher.hpp"
#include <cmath>

namespace voxel {
inline constexpr unsigned kVitalsMax = 10;
inline constexpr unsigned kDaySeconds = 180;
inline constexpr unsigned kAirMs=15000, kDrownIntervalMs=2000;
enum class GameMode : std::uint8_t { sandbox, survival };

struct Survival {
    GameMode mode = GameMode::sandbox;
    std::uint8_t health = kVitalsMax, hunger = kVitalsMax;
    float time = 30; // Dawn at 0, dusk at 90 seconds.
    float metabolism = 0, recovery = 0, hurt = 0;
    std::uint16_t submerged_ms=0; // Past kAirMs, counts toward the next damage tick.

    bool enabled() const noexcept { return mode == GameMode::survival; }
    bool night() const noexcept { return time >= kDaySeconds / 2; }
    unsigned darkness() const noexcept {
        // Dusk and dawn use quantized palette rows.
        return unsigned(std::clamp(time<10?(10-time)*.2f:
            std::min(time-80,190-time)*.2f,0.f,6.f));
    }
    void damage(unsigned amount) noexcept {
        if (!enabled() || hurt > 0 || !amount) return;
        health = std::uint8_t(std::max(0, int(health) - int(amount)));
        hurt = .65f;
    }
    unsigned air_segments() const noexcept {
        const unsigned used=std::min<unsigned>(submerged_ms,kAirMs);
        return 10-used/(kAirMs/10);
    }
    void breathe(unsigned dt_ms,bool head_under) noexcept {
        if(!enabled())return;
        if(!head_under){
            const auto used=std::min<unsigned>(submerged_ms,kAirMs);
            submerged_ms=used-std::min(used,dt_ms*5);
            return;
        }
        unsigned elapsed=submerged_ms+dt_ms;
        if(elapsed>=kAirMs+kDrownIntervalMs){
            damage(1);
            elapsed=kAirMs+(elapsed-kAirMs)%kDrownIntervalMs;
        }
        submerged_ms=elapsed;
    }
    void advance(float dt, bool moving) noexcept {
        time += dt;
        if (time >= kDaySeconds) time -= kDaySeconds;
        if (!enabled()) return;
        hurt = std::max(0.f, hurt - dt);
        metabolism += moving ? dt : dt * .4f;
        if (metabolism >= 22) {
            metabolism -= 22;
            if (hunger) --hunger;
        }
        recovery += dt;
        if (recovery >= 5) {
            recovery -= 5;
            if (!hunger) damage(1);
            else if (health && hunger >= 8 && health < kVitalsMax && submerged_ms<kAirMs) { ++health; --hunger; }
        }
    }
    bool eat(unsigned amount) noexcept {
        if (!enabled() || hunger == kVitalsMax) return false;
        hunger = std::uint8_t(std::min(kVitalsMax, hunger + amount));
        return true;
    }
};

enum class CreatureKind : std::uint8_t { grazer, crawler, pig, sheep, hen };
struct Creature {
    CreatureKind kind{};
    float x = 0, y = 0, z = 0, dx = 0, dz = 1;
    float think = 0, recoil = 0, produce_wait = 0;
    float gait=0, stride=0, rest=0, flash=0;
    std::uint8_t health = 0, loot = 0;
    bool active() const noexcept { return health != 0; }
};

struct CreatureBox {
    pxa::game3d::Vec3 lo, hi;
};

// Each leg pair is one short box. The same shape serves drawing and hit testing.
inline std::array<CreatureBox,4> creature_boxes(const Creature& mob) noexcept {
    struct Shape {float width,length,leg,back,head_top,head_width;};
    constexpr Shape shapes[]={{.32f,.42f,.21f,.65f,.87f,.19f},{.34f,.37f,.10f,.39f,.56f,.19f},
        {.28f,.40f,.14f,.48f,.61f,.21f},{.32f,.39f,.19f,.68f,.81f,.17f},{.16f,.20f,.12f,.36f,.54f,.11f}};
    const auto s=shapes[unsigned(mob.kind)];
    const bool along_x=std::abs(mob.dx)>std::abs(mob.dz);
    const float forward=along_x?(mob.dx>=0?1.f:-1.f):(mob.dz>=0?1.f:-1.f);
    auto box=[&](float at,float half_length,float half_width,float bottom,float top){
        const auto x=mob.x+(along_x?at*forward:0),z=mob.z+(along_x?0:at*forward);
        const float rx=along_x?half_length:half_width,rz=along_x?half_width:half_length;
        return CreatureBox{{x-rx,mob.y+bottom,z-rz},{x+rx,mob.y+top,z+rz}};
    };
    // A triangular gait needs no per-part trig. Advance phase by distance so
    // animals speed up naturally when fleeing and settle when they stop.
    const float swing=(1.f-4.f*std::abs(mob.gait-.5f))*mob.stride;
    const float flinch=std::max(0.f,1.f-std::abs(mob.recoil-.40f)*10.f);
    const float bob=std::abs(swing)*.035f+flinch*.10f;
    const float dip=std::min(1.f,std::max(0.f,mob.rest)*3.f);
    const float head=bob+(mob.kind==CreatureKind::hen?.065f*swing:0.f)-dip*s.head_width*.85f;
    return {box(0,s.length,s.width,s.leg+bob,s.back+bob),
            box(s.length+.035f*swing,s.head_width,s.head_width,s.head_top-2*s.head_width+head,s.head_top+head),
            box(s.length*(.58f+.25f*swing),s.length*.22f,s.width*.78f,std::max(0.f,swing)*.05f,s.leg+bob),
            box(-s.length*(.58f+.25f*swing),s.length*.22f,s.width*.78f,std::max(0.f,-swing)*.05f,s.leg+bob)};
}

inline float creature_ray(const CreatureBox& box, pxa::game3d::Vec3 eye,
                          pxa::game3d::Vec3 direction, float limit) noexcept {
    float near = 0, far = limit;
    const float o[] = {eye.x, eye.y, eye.z}, d[] = {direction.x, direction.y, direction.z};
    const float lo[] = {box.lo.x, box.lo.y, box.lo.z}, hi[] = {box.hi.x, box.hi.y, box.hi.z};
    for (int i = 0; i < 3; ++i) {
        if (std::fabs(d[i]) < .00001f) {
            if (o[i] < lo[i] || o[i] > hi[i]) return limit;
            continue;
        }
        const float a = (lo[i] - o[i]) / d[i], b = (hi[i] - o[i]) / d[i];
        near = std::max(near, std::min(a, b));
        far = std::min(far, std::max(a, b));
        if (near > far) return limit;
    }
    return near;
}

void draw_creatures(pxa::game::Frame& frame, const pxa::game3d::Projector& projector,
                    const Camera& eye, std::span<const Creature> creatures,
                    const DrawBudget& budget, std::size_t limit) noexcept;
} // namespace voxel
