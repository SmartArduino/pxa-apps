#include "scene.hpp"
#include "rain_cover.hpp"
namespace tide {
namespace {
float ease(float x) {
    x = std::clamp(x, 0.f, 1.f);
    return x * x * (3 - 2 * x);
}
Vec mix(Vec a, Vec b, float s) {
    return {a.x + (b.x - a.x) * s, a.z + (b.z - a.z) * s};
}
} // namespace
void View::advance(World &w, Input in, float dt) {
    if (!(dt > 0)) return;
    cafeReturn = std::max(0.f, cafeReturn - dt);
    const Move prev = w.move;
    const float gait = w.player.gait;
    elapsed += dt;
    float before = w.player.yaw, oldLag = lag;
    const float oldSpeed = w.speed;
    const Vec oldPos = w.player.pos;
    const bool wasRolling = w.driving || (w.bike.riding && !w.bike.hop.active());
    const float bearing = before + orbit + lag;
    if (transit > 0) {
        // Freeze steering until the feet have cleared the sill.
        w.step({.light = in.light}, dt);
        transit = std::max(0.f, transit - dt);
    } else {
        bool drove = w.driving, rode = w.bike.riding;
        Actor start = w.player;
        w.step(in, dt);
        if (w.bike.riding != rode) {
            saddleEdge = w.bike.riding ? start : w.player;
            if (w.bike.riding)
                orbit = 0;
        }
        if (w.driving != drove) {
            exiting = drove;
            curb = exiting ? w.player : start;
            // Blend the actual on-foot camera bearing into the chase view.
            // Keep the actor's yaw for the step, and new swipes for free look.
            entryLook = 0;
            if (touch && !exiting) {
                entryLook = detail::wrapAngle(bearing - start.yaw);
                orbit = 0;
            }
            side = ((curb.pos.x - w.car.pos.x) * std::cos(w.car.yaw) -
                    (curb.pos.z - w.car.pos.z) * std::sin(w.car.yaw)) > 0
                       ? 1
                       : -1;
            transit = w.car.wreck > 0 ? 0.f : 1.18f;
            lag = 0;
        }
    }
    if (w.discharge>=3.f) {
        transit=saddle=orbit=lag=tilt=0;
        return;
    }
    const bool cycling = w.bike.riding && !w.bike.hop.active();
    const bool wetRoad = graphics.particles && wasRolling && (cycling || w.driving) && w.story.weather() &&
                     transit <= 0 && !w.story.showing && !film.playing();
    const bool reverse = w.driving && w.speed < 0;
    const float axle = cycling ? -.51f : (reverse ? chassis.wheelbase : 0.f) - chassis.rearAxleOffset;
    const float track = cycling ? .028f : (reverse ? chassis.halfTrack : chassis.rearHalfTrack);
    spray.step(dt, oldPos, w.player.pos, w.player.yaw, axle, track,
               wetRoad ? (cycling ? .53f : .74f) * (.8f + .27f*w.story.weather()) : 0.f, [](Vec p) {
        return !weather::fixedCover(p, terrain(p.x,p.z) + .08f);
    });
    saddle = detail::approach(saddle, w.bike.riding ? 1.f : 0.f, dt * 2.85f);
    float yawDelta = detail::wrapAngle(w.player.yaw - before);
    for (auto &step : steps)
        step.age = std::min(1.f,step.age+dt);
    const bool walking = w.move == Move::Walk && !w.driving && !w.sailing && !w.bike.riding &&
        !w.story.showing && !film.playing() && transit <= 0 && saddle == 0;
    const bool landed = walking && (prev == Move::Jump || prev == Move::Vault);
    float pace = walking ? w.player.stride : 0;
    float sway = std::sin(w.player.gait)*pace;
    sling.step(std::clamp(.69f*sway-.18f*yawDelta/dt,-1.1f,1.1f),dt,17);
    if (landed) surge.velocity = -27;
    surge.step(.49f*std::abs(sway)-.21f*pace,dt,13);
    if (graphics.particles && walking && w.roofSupport()<0 && !w.onDeck() && (landed || (pace>.38f && (gait<0)!=(w.player.gait<0)))) {
        const auto &a = w.player;
        int side = std::cos(a.gait)<0;
        auto p = detail::offset(a.pos,a.yaw,landed ? .05f : .26f);
        p = detail::offset(p,a.yaw+detail::pi*.5f,side ? .105f : -.105f);
        bool wet = w.story.weather() > 0;
        if ((wet || w.onDirt()) && !weather::fixedCover(p,bodyHeight(p)+.06f))
            steps[side] = {p,0,landed ? 1.32f : pace*.72f,wet};
    }
    // Auto-alignment at a ladder or bench may turn through half a circle.
    // Bound the camera's own angular speed while the actor finds their grip.
    float remaining = lag - yawDelta;
    float follow = remaining * (1 - std::exp(-dt * (w.driving ? 5.1f : 10.f)));
    lag = transit > 0 ? 0 : remaining - std::clamp(follow, -4.65f * dt, 4.65f * dt);
    // A banquette is against a wall. Keep the lens in the aisle as the
    // player turns to sit. On rising, normal follow eases out of this pose.
    if (!touch && w.move == Move::Sit && detail::shopAt(w.player.pos) >= 0) {
        float aim = detail::wrapAngle(.22f - before - oldLag);
        lag = detail::wrapAngle(before + oldLag + std::clamp(aim, -dt*3.f, dt*3.f) - w.player.yaw);
    }
    // The actor may turn through 180 degrees while the camera stays fixed.
    if (touch && !w.driving && !w.bike.riding && transit <= 0) {
        orbit = detail::wrapAngle(bearing - w.player.yaw);
        lag = 0;
    }
    float damp = 1 - std::exp(-dt * 8);
    pitch += (std::clamp((w.speed - oldSpeed) / dt, -11.f, 6.f) * .0031f - pitch) * damp;
    roll += (std::clamp(yawDelta / dt * w.speed, -7.f, 7.f) * .0054f - roll) * damp;
    float t = transit > 0 ? (exiting ? transit / 1.18f : 1 - transit / 1.18f) : float(w.driving);
    carBlend = ease(t);
    door = side * 1.03f * ease((t - .23f) / .27f) * (1 - ease((t - .82f) / .18f));
    crouch = ease((t - .48f) / .33f);
}
Actor View::actor(const World &w) const {
    if (saddle > 0 && saddle < 1 && !w.driving && transit <= 0) {
        Actor a = saddleEdge;
        float u = ease(saddle);
        a.pos = mix(a.pos, w.bike.frame.pos, u);
        a.yaw += detail::wrapAngle(w.bike.frame.yaw - a.yaw) * u;
        return a;
    }
    if (transit <= 0)
        return w.player;
    float t = exiting ? transit / 1.18f : 1 - transit / 1.18f;
    Actor a = curb;
    Vec step = detail::offset(w.car.pos, w.car.yaw + side * detail::pi * .5f, 1.53f);
    step = detail::offset(step, w.car.yaw, -.48f);
    Vec seat = detail::offset(w.car.pos, w.car.yaw + side * detail::pi * .5f, .37f);
    float u = ease(t / .54f), sit = ease((t - .52f) / .36f);
    a.pos = mix(mix(curb.pos, step, u), seat, sit);
    float towards = std::atan2(step.x - curb.pos.x, step.z - curb.pos.z);
    a.yaw += detail::wrapAngle(towards - a.yaw) * ease(t / .18f);
    a.yaw += detail::wrapAngle(w.car.yaw - side * 1.38f - a.yaw) * ease((t - .28f) / .25f);
    a.yaw += detail::wrapAngle(w.car.yaw - a.yaw) * sit;
    a.stride = std::max(curb.stride * (1 - u), std::sin(detail::pi * u));
    a.gait = std::remainder(curb.gait + u * std::sqrt(detail::distanceSq(curb.pos, step)) * 4.62f,
                            2 * detail::pi);
    return a;
}
} // namespace tide
