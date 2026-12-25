#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "physics.hpp"
#include "rig.hpp"

namespace harbour3d {
// Twelve rigid parts. Joint coordinates are metres in the bind pose.
// Foot sampling and the passenger step are injected by the game world.
struct Humanoid {
    Bone parts[12];
    template <class Actor, class Rider, class Tread, class Ground>
    void walkOn(const Actor &a, float time, float crouch, float strike, int hand, const Rider *rider,
                bool bus, Tread tread, Ground terrain) {
        using std::abs;
        using std::clamp;
        const float walk = std::min(1.f, a.stride), run = clamp((a.stride - 1) * 2.5f, 0.f, 1.f);
        const float swing = std::cos(a.gait), pivot = std::cos(a.turnGait);
        const float turn = (1 - walk) * a.turnLean;
        // Phase inputs can span several strides. Using an unbounded phase
        // makes the reach exceed the leg length and sqrt() return NaN.
        const float gait = abs(a.gait) <= pi ? a.gait : std::remainder(a.gait, 2.f * pi);
        const float phase = abs(gait) / pi;
        float t = rider ? rider->phase : 0.f;
        float settle = easeRange(.55f, .85f, t);
        float duck = easeRange(.38f, .63f, t) * (1 - easeRange(.68f, .86f, t));
        if (rider)
            crouch = (bus ? .36f : .88f) * duck + .26f * settle;
        // Walking has continuous support. Running shortens contact to 34% of
        // each leg cycle with two short flights on either side of mid-stance.
        const float reach = (1 - 2 * phase) * .34f * walk;
        const float flight = run * .066f * std::max(0.f, 1.f - abs(std::sin(a.gait)) * 2.12f);
        const float hit = a.stumble;
        const float backward =
            hit * (a.stumbleDirection.x * std::sin(a.yaw) + a.stumbleDirection.z * std::cos(a.yaw));
        const float lateral =
            hit * (a.stumbleDirection.x * std::cos(a.yaw) - a.stumbleDirection.z * std::sin(a.yaw));
        const float sway = .024f * std::sin(a.gait) * walk - .044f * pivot * abs(turn);
        const float extension = std::sqrt(.755f * .755f - reach * reach);
        const float bob = -.013f + (extension - .755f) * (1 - run) - .086f * run + flight - .123f * hit -
                          .014f * abs(turn * pivot) + .003f * std::sin(2.5f * time) - .215f * crouch -
                          (bus ? .074f : .277f) * settle;
        float punch =
            strike <= 0 ? 0 : clamp((.47f - strike) / .17f, 0.f, 1.f) * clamp(strike / .30f, 0.f, 1.f);
        float twist = -.115f * swing * walk + .145f * a.turnLean + (hand ? .48f : -.48f) * punch;
        P waist{0, 0, .87f};
        float roll = lateral * .42f + .027f * run * std::sin(gait) - .044f * walk * a.turnLean;
        parts[0].cr = std::cos(roll);
        parts[0].sr = std::sin(roll);
        parts[0].attach(waist, {sway, 0, .87f + bob},
                        -.042f * walk - .155f * run - .44f * crouch - .41f * backward, twist);
        P neck{0, 0, 1.52f};
        parts[9].attach(neck, parts[0].apply(neck), -.14f * crouch,
                        .38f * a.turnLean + .08f * swing * walk);
        for (int i = 0; i < 2; i++) {
            float side = i ? 1.f : -1.f;
            P hip{side * .105f, 0, .87f}, knee{hip.x, .018f, .48f}, ankle{hip.x, 0, .113f};
            P root{hip.x + sway, 0, hip.z + bob};
            // Hold each sole for its support half-cycle. The other foot swings under
            // the knee. The two-link solution also works with a reversed phase.
            float cycle = gait / (2 * pi) + i * .5f;
            if (cycle < 0)
                cycle += 1;
            if (cycle >= 1)
                cycle -= 1;
            float landing = cycle - .08f;
            if (landing < 0)
                landing += 1;
            float recovery = clamp((landing - .34f) / .66f, 0.f, 1.f);
            float runningZ =
                landing < .34f ? (.17f - landing) * 2.08f
                               : -.354f * std::cos(pi * recovery) - .115f * std::sin(2 * pi * recovery);
            float heel = std::sin(pi * recovery);
            float lift = std::max(0.f, side * std::sin(a.gait)) * .106f * walk * (1 - run) +
                         std::max(0.f, side * pivot) * .088f * abs(turn) +
                         run * heel * (.23f + .113f * std::cos(pi * recovery)) + flight;
            float ahead = -side * reach * (1 - run) + runningZ * run + crouch * .19f;
            if (side * pivot > 0)
                ahead += side * turn * .065f * std::sin(a.turnGait);
            // Pitch around the ankle, then translate the whole support
            // plane. A higher tread or vehicle sill must never pitch a shoe.
            float step = cycle - .08f * run;
            if (step < 0) step += 1;
            float strikeHeel = 1-easeRange(0,.102f,std::min(step,1-step));
            float toe = 1-easeRange(0,.12f,abs(step-(.5f-.16f*run)));
            float solePitch = walk*(.132f*strikeHeel-.18f*toe) - std::min(.36f,1.15f*lift);
            lift = std::max(lift, std::max(.11f*solePitch,-.21f*solePitch));
            lift += tread(ahead);
            if (rider) {
                // The inside foot crosses the sill first. Keep the outside
                // sole on the pavement until the hips have begun to turn.
                float lead = side * rider->side < 0 ? .405f : .595f;
                float step = easeRange(lead, lead + .222f, t);
                float arc = 4 * step * (1 - step);
                lift += (bus ? .326f : .245f) * step + .145f * arc;
                ahead += (.338f - .19f * crouch) * step + .081f * arc;
                auto foot = offset(a.pos, a.yaw, ahead);
                foot = offset(foot, a.yaw + pi * .5f, hip.x);
                lift += (1 - step) * (terrain(foot.x, foot.z) - terrain(a.pos.x, a.pos.z));
            }
            float down = root.z - ankle.z - lift;
            float d = clamp(std::sqrt(down * down + ahead * ahead), .13f, .756f);
            float axis = std::atan2(ahead, down);
            float thigh =
                axis + std::acos(clamp((d * d + .39f * .39f - .367f * .367f) / (.78f * d), -1.f, 1.f)) -
                .046f;
            float shin =
                axis - std::acos(clamp((d * d + .367f * .367f - .39f * .39f) / (.734f * d), -1.f, 1.f)) +
                .049f;
            parts[1 + i].attach(hip, root, thigh);
            parts[3 + i].attach(knee, parts[1 + i].apply(knee), shin);
            P foot = parts[3 + i].apply(ankle);
            foot.x = hip.x + .009f * side * walk;
            foot.z = ankle.z + lift;
            foot.y = ahead;
            parts[5 + i].attach(ankle, foot, solePitch,
                                side * .065f + .34f * turn * std::max(0.f, side * pivot));
            P shoulder{side * .257f, 0, 1.414f}, elbow{side * .296f, -.03f, 1.155f};
            float arm = side * (swing * (.41f * walk + .33f * run) + .17f * pivot * turn) - .08f -
                        .385f * run + .73f * hit;
            float bend = .12f * walk + 1.03f * run + .53f * crouch + .32f * hit;
            if (punch > 0) {
                float focus = punch * (2 - punch);
                arm += ((hand == i ? 1.52f : .48f) - arm) * focus;
                bend += ((hand == i ? .17f : 1.44f) - bend) * focus;
            }
            parts[7 + i].attach(shoulder, parts[0].apply(shoulder), arm, twist);
            parts[10 + i].attach(elbow, parts[7 + i].apply(elbow), arm + bend, twist);
        }
        if (rider && t > .17f) {
            float reach = easeRange(.17f, .36f, t) * (1 - easeRange(.71f, .9f, t));
            grip(rider->side < 0 ? 1 : 0, .89f * reach, 1.44f * reach, rider->side * .40f * reach);
            grip(rider->side < 0 ? 0 : 1, .34f * duck, .83f * duck, -rider->side * .35f * duck);
        }
    }
    void converse(float t, float phase, bool speaking, bool reaching) {
        // Keep feet planted while the head, chest, shoulder and elbow take a beat.
        float wave = std::sin(pi * phase);
        float beat = std::sin(t * 7.15f) * wave;
        float emphasis = speaking ? (.88f * wave + .12f * beat) : .1f * wave;
        float twist = .11f * emphasis;
        P waist{0, 0, .87f}, neck{0, 0, 1.52f};
        parts[0].attach(waist, parts[0].apply(waist), -.047f * emphasis, twist);
        float nod = speaking ? .066f*beat : -.076f*wave*std::sin(phase*2*pi);
        parts[9].attach(neck, parts[0].apply(neck), -.04f * wave + nod - (reaching ? .22f : 0),
                        -.1f * wave);
        for (int i = 0; i < 2; i++) {
            float side = i ? 1 : -1;
            P shoulder{side * .257f, 0, 1.414f}, elbow{side * .296f, -.03f, 1.155f};
            float lift = i ? (reaching ? .84f * wave : .49f * emphasis) : .085f * wave;
            float bend = i ? .16f + .92f * emphasis : .16f + .15f * wave;
            parts[7 + i].attach(shoulder, parts[0].apply(shoulder), lift, twist);
            parts[10 + i].attach(elbow, parts[7 + i].apply(elbow), lift + bend, twist - .23f * emphasis);
        }
    }
    // Joint angles are authored for a fixed grip. The cup stays level in world space.
    P grip(int hand, float upper, float lower, float yaw) {
        float side = hand ? 1.f : -1.f;
        P shoulder{side * .257f, 0, 1.414f}, elbow{side * .296f, -.03f, 1.155f};
        parts[7 + hand].attach(shoulder, parts[0].apply(shoulder), upper, yaw);
        parts[10 + hand].attach(elbow, parts[7 + hand].apply(elbow), lower, yaw);
        return parts[10 + hand].apply({side * .299f, .079f, .822f});
    }
    // Interpolate rotations and reconstruct each joint from its parent. Blending
    // transformed vertices directly would shorten a limb during a large swing.
    void blendTo(const Humanoid &target, float amount) {
        if (amount <= 0)
            return;
        if (amount >= 1) {
            *this = target;
            return;
        }
        auto mix = [amount](float a, float b) { return a + (b - a) * amount; };
        auto joint = [&](int index, P pivot, P anchor) {
            auto &a = parts[index];
            auto &b = target.parts[index];
            // These poses are authored on the same unwrapped pitch interval.
            float pitch = mix(std::atan2(a.s, a.c), std::atan2(b.s, b.c));
            float yaw = mix(std::atan2(a.sy, a.cy), std::atan2(b.sy, b.cy));
            if (a.sr != 0 || b.sr != 0) {
                float roll = mix(std::atan2(a.sr, a.cr), std::atan2(b.sr, b.cr));
                a.sr = std::sin(roll);
                a.cr = std::cos(roll);
            }
            a.attach(pivot, anchor, pitch, yaw);
        };
        P waist{0, 0, .87f}, neck{0, 0, 1.52f};
        P a = parts[0].apply(waist), b = target.parts[0].apply(waist);
        joint(0, waist, {mix(a.x, b.x), mix(a.y, b.y), mix(a.z, b.z)});
        joint(9, neck, parts[0].apply(neck));
        for (int side = 0; side < 2; side++) {
            float s = side ? 1.f : -1.f;
            P hip{.105f * s, 0, .87f}, knee{hip.x, .018f, .48f}, ankle{hip.x, 0, .113f};
            joint(1 + side, hip, parts[0].apply(hip));
            joint(3 + side, knee, parts[1 + side].apply(knee));
            joint(5 + side, ankle, parts[3 + side].apply(ankle));
            P shoulder{.257f * s, 0, 1.414f}, elbow{.296f * s, -.03f, 1.155f};
            joint(7 + side, shoulder, parts[0].apply(shoulder));
            joint(10 + side, elbow, parts[7 + side].apply(elbow));
        }
    }

    // Solve the sagittal two-link chain. Legs fold forwards, elbows backwards.
    static void reach(float forward, float down, float a, float b, float bend, float &upper,
                      float &lower) {
        float d = std::clamp(std::sqrt(forward * forward + down * down), std::abs(a - b) + .012f,
                             a + b - .002f);
        float axis = std::atan2(forward, down);
        upper = axis + bend * std::acos(std::clamp((d * d + a * a - b * b) / (2 * a * d), -1.f, 1.f));
        lower = axis - bend * std::acos(std::clamp((d * d + b * b - a * a) / (2 * b * d), -1.f, 1.f));
    }
    // Attach the shoes to opposite crank pins and the palms to the steering bar.
    // Offsets compensate for the rest directions of the authored limb segments.
};

} // namespace harbour3d
