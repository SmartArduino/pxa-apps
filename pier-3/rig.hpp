#pragma once
#include "materials.hpp"
#include <span>
#include "simulation.hpp"
#include "../harbour3d/include/harbour3d/suspension.hpp"
#include "../harbour3d/include/harbour3d/humanoid.hpp"

#include "../harbour3d/include/harbour3d/rig.hpp"
#include "../harbour3d/include/harbour3d/mesh_lod.hpp"

namespace tide::rig {
using harbour3d::P;
using harbour3d::Point;
using harbour3d::Bone;
using Poly = harbour3d::Poly<Material>;
#include "generated/models.inc"
#include "generated/street_actors.inc"
#include "generated/bicycle.inc"
#include "generated/night_models.inc"
#include "generated/set_models.inc"
struct PartLevel {
    const Poly *source;
    uint16_t first;
    uint8_t vertices, faces;
    float range;
};
struct TinyLevel {
    const Poly *source;
    const Point *points;
    const Poly *faces;
    float range;
};
#include "generated/lods.inc"
struct Outfit {
    Material page = TYRE;
    const uint16_t (*uv)[8] = nullptr;
    std::span<const harbour3d::Influence> weights{};
};
inline Outfit outfit(const Poly *faces) {
    if (faces == courierPolys) return {courierPage, courierUV, courierWeights};
    if (faces == vendorPolys) return {vendorPage, vendorUV, vendorWeights};
    if (faces == pedestrianPolys) return {pedestrianPage, pedestrianUV, pedestrianWeights};
    if (faces == dockerPolys) return {dockerPage, dockerUV, dockerWeights};
    if (faces == clerkPolys) return {clerkPage, clerkUV, clerkWeights};
    if (faces == localPolys) return {localPage, localUV, localWeights};
    if (faces == distantPolys) return {distantPage, distantUV, distantWeights};
    if (faces == courierLowPolys) return {courierLowPage, courierLowUV, courierLowWeights};
    if (faces == waiPolys) return {waiPage, waiUV, waiWeights};
    if (faces == fungPolys) return {fungPage, fungUV, fungWeights};
    if (faces == benchGuestPolys) return {benchGuestPage, benchGuestUV, {}};
    if (faces == casualtyPolys) return {casualtyPage, casualtyUV, {}};
    return {};
}
// Fit pitch and bank to the four hub footprints. All panels use the same
// orthonormal transform. A crest can compress a spring, never shear a door.
struct RoadPose : harbour3d::Suspension {
    RoadPose() = default;
    explicit RoadPose(const World &w) {
        const float back = w.terrainAtAxle(-.51f), front = w.terrainAtAxle(.54f);
        base = back + (front - back) * (.51f / 1.05f) + w.bike.hop.lift();
        body.cr = std::cos(w.bike.bank);
        body.sr = -std::sin(w.bike.bank);
        body.attach({}, {}, std::atan((front - back) / 1.05f) + w.bike.hop.tilt());
    }
    explicit RoadPose(const Actor &a) {
        base = terrain(a.pos.x, a.pos.z);
        if ((a.pos.x < 26 || a.pos.x > 38) && (a.pos.z > -54 || a.pos.z < -115))
            return;
        fit(a,chassis,terrain);
    }
};
struct Pose : harbour3d::Humanoid {
    void car(const World &w, const Actor &a, bool hero, float pitch, float roll, float door=0) {
        harbour3d::CarRig{}.animate(*this,chassis,pitch,roll,door,[&](int i) {
            return harbour3d::WheelState{hero ? w.wheelRoll[i]:a.gait,hero?w.wheelSteer(i):0.f};
        });
    }
    void walk(const Actor &a,float time,float crouch,float strike=0,int hand=0,
              const Rider *rider=nullptr,bool bus=false) {
        auto tread=[&](float ahead) {
            using std::clamp;
            float lift=0;
            // Pin each sole to its own tread before solving the two leg links.
            int room = indoors(a.pos);
            if (room >= 0) {
                auto l = lofts[room];
                auto at = detail::offset(a.pos, a.yaw, ahead);
                if (at.z >= l.stairSouth && at.z <= l.stairNorth && at.x <= l.toe && at.x >= l.landing) {
                    float rise = l.rise / stairCount;
                    float tread = std::ceil(floorHeight(at) / rise) * rise;
                    lift += clamp(tread - floorHeight(a.pos), -.16f, .27f);
                }
            }
            if (highStreetSteps(a.pos) || companionway(a.pos)) {
                Vec at = detail::offset(a.pos, a.yaw, ahead);
                lift += std::clamp(floorHeight(at) - bodyHeight(a.pos), -.17f, .17f);
            }
            return lift;
        };
        walkOn(a,time,crouch,strike,hand,rider,bus,tread,terrain);
    }
    void cycle(const World::Roadster &b) {
        const float plant = b.hop.active() ? 0 : 1 - detail::easeRange(0, .9f, std::abs(b.speed));
        const float walk = detail::easeRange(0, 1, b.walkBack);
        const float seated = .965f - .056f * plant - b.hop.crouch();
        // Straddle the top tube ahead of the saddle, feet outside the pedals.
        constexpr float standY = .078f;
        parts[0].attach({0, 0, .87f}, {0, -.113f + (.113f + standY) * walk,
                                       seated + (.801f - seated) * walk}, -.402f + .195f * walk);
        P neck{0, 0, 1.52f};
        parts[9].attach(neck, parts[0].apply(neck), -.07f);
        for (int i = 0; i < 2; i++) {
            const float side = i ? 1.f : -1.f;
            P hip{side * .105f, 0, .87f}, knee{hip.x, .018f, .48f}, ankle{hip.x, 0, .113f};
            auto root = parts[0].apply(hip);
            float upper, lower;
            float shoe = .025f + side * .155f * std::sin(b.crank) - .061f;
            float height = .33f + side * .155f * std::cos(b.crank) + .122f;
            if (!i && plant > 0) {
                height += (.156f - height) * plant;
                shoe += (-.128f - shoe) * plant;
            }
            float down = root.z - height;
            if (walk > 0) {
                // In stance the foot advances in bike space exactly as far
                // as the wheels roll back. Stances overlap at each handoff.
                float t = b.stepPhase + .5f * i;
                if (t >= 1)
                    t -= 1;
                constexpr float contact = .54f;
                float swing = detail::easeRange(contact, 1, t);
                float lift = 4 * swing * (1 - swing);
                float stepY = standY + World::Roadster::stride * (t - contact * .5f - swing);
                shoe += walk * (stepY - shoe);
                // The authored shoe sole is 101 mm below the ankle.
                height += walk * (.104f + .082f * lift - height);
                float lateral = side * .157f * walk;
                float vertical = root.z - height;
                down = std::sqrt(vertical * vertical + lateral * lateral);
                for (int leg : {1 + i, 3 + i}) {
                    parts[leg].cr = vertical / down;
                    parts[leg].sr = lateral / down;
                }
            }
            reach(shoe - root.y, down, .3904f, .3674f, 1, upper, lower);
            parts[1 + i].attach(hip, root, upper - .0461f);
            parts[3 + i].attach(knee, parts[1 + i].apply(knee), lower + .049f);
            parts[5 + i].attach(ankle, parts[3 + i].apply(ankle), 0);
            auto shoulder = parts[0].apply({side * .257f, 0, 1.414f});
            float gripY = .54f - .02f * std::cos(b.steer) - side * .285f * std::sin(b.steer);
            reach(gripY - shoulder.y, shoulder.z - 1.045f, .261f, .350f, -1, upper, lower);
            grip(i, upper + .115f, lower - .317f, -side * .045f);
        }
    }
    void roadster(const World::Roadster &b, float saddle = 0) {
        P back{0, -.51f, .336f}, front{0, .54f, .336f};
        parts[1].attach(back, back, -b.frame.gait);
        parts[2].attach(front, front, -b.frame.gait, b.steer);
        parts[3].attach(front, front, 0, b.steer);
        parts[4].attach({0, .025f, .33f}, {0, .025f, .33f}, -b.crank);
        // Swing back AND inwards, parallel to the left chain stay. Pitch
        // alone leaves the foot sticking out beside the rider's heel.
        constexpr P hinge{-.055f, -.27f, .33f};
        float fold = b.riding ? 1.f : detail::easeRange(.05f, .78f, saddle);
        parts[6].attach(hinge, hinge, -1.39f * fold, -.405f * fold);
    }
    void gesture(const World &w, Move m, float phase = -1) {
        using detail::easeRange;
        float t = phase < 0 ? w.phase : phase, swing = std::sin(w.player.gait);
        bool swim = m == Move::Swim, climb = m == Move::Ladder,
             seated = m == Move::Sit || m == Move::Rise;
        float arc = std::sin(detail::pi * t);
        float mantle = easeRange(.56f, .75f, t) * (1 - easeRange(.75f, .96f, t));
        float lean = swim               ? -.89f - .45f * w.stroking
                     : climb            ? -.105f - .58f * mantle
                     : seated           ? -.09f - .43f * arc
                     : m == Move::Dive  ? -.95f * arc
                     : m == Move::Vault ? -.77f * arc
                                        : -.28f * arc;
        float sink = seated ? -.34f : swim ? .18f : climb ? -.055f - .075f * mantle : -.09f * arc;
        P waist{0, 0, .87f}, neck{0, 0, 1.52f};
        parts[0].attach(waist, {0, 0, .87f + sink}, lean, swim ? .17f * swing : 0);
        parts[9].attach(neck, parts[0].apply(neck), swim ? -.18f : lean * .45f);
        for (int j = 0; j < 2; j++) {
            float side = j ? 1.f : -1.f, stroke = side * swing;
            P hip{side * .105f, 0, .87f}, knee{hip.x, .018f, .48f}, ankle{hip.x, 0, .113f};
            P shoulder{.257f * side, 0, 1.414f}, elbow{.296f * side, -.03f, 1.155f};
            P root = parts[0].apply(hip), socket = parts[0].apply(shoulder);
            float thigh, shin, foot, arm, lower, gripYaw = 0;
            if (climb) {
                // Each shoe stays on its rung while the opposite leg steps up.
                // The lead foot plants on the deck before the trailing knee clears it.
                float k = (t - .205f) / .1225f - j;
                float step = easeRange(0, 1, k) + easeRange(2, 3, k);
                float toe = .07f - 1.75f + .35f * j + .70f * step;
                float plant = j ? easeRange(.67f, .82f, t) : easeRange(.706f, .927f, t);
                float kneeLift = std::sin(detail::pi * plant);
                toe += (.012f - toe) * plant + .095f * kneeLift;
                float ahead = w.player.pos.x + 7.95f + (j ? .46f : .27f) * plant;
                float swingFoot = std::sin(detail::pi * step);
                ahead -= .082f * std::abs(swingFoot);
                reach(std::max(.07f, ahead), root.z + w.lift - toe - ankle.z, .39f, .367f, 1, thigh,
                      shin);
                thigh -= .046f;
                shin += .049f;
                foot = -.17f * (1 - plant);
                float handStep = (t - .17f) / .1225f - (1 - j);
                float rail = std::min(
                    .60f, -.35f * j + .70f * (easeRange(0, 1, handStep) + easeRange(2, 3, handStep)));
                // The hands slide along the two raised rails, then push down.
                float pull = easeRange(.57f, .76f, t);
                float grip = rail + (.57f - rail) * pull;
                float forward = std::max(.025f, w.player.pos.x + 8.01f - socket.y);
                float lateral = .45f - std::abs(socket.x);
                float span = std::sqrt(forward * forward + lateral * lateral - .039f * .039f);
                gripYaw = side * (std::atan2(lateral, forward) - std::atan2(.039f, span));
                reach(span, socket.z + w.lift - grip, .262f, .335f, -1, arm, lower);
                arm = std::min(3.f, arm + .115f);
                lower = std::min(3.10f, lower - .31f);
            } else if (swim) {
                thigh = lean + .18f * stroke;
                shin = lean - .25f + .31f * stroke;
                foot = lean;
                arm = .34f + 1.09f * stroke;
                lower = arm + .75f;
            } else if (seated) {
                thigh = 1.51f;
                shin = -.16f;
                foot = 0;
                arm = .24f + .31f * arc;
                lower = 1.21f;
            } else if (m == Move::Vault) {
                float lead = easeRange(.05f, .5f, t) * (1 - easeRange(.5f, .97f, t));
                thigh = (j ? 1.57f : .83f) * lead;
                shin = (j ? -.47f : -1.44f) * lead;
                foot = shin * .47f;
                arm = (j ? -.15f : 1.38f - 2.44f * t) * arc;
                lower = arm + .49f * arc;
            } else {
                thigh = (.84f + side * .39f) * arc;
                shin = -arc * (.93f - side * .27f);
                foot = shin * .36f;
                arm = (m == Move::Dive ? 2.36f : 1.35f + side * .79f) * arc;
                lower = arm + (m == Move::Dive ? .25f : .59f) * arc;
            }
            parts[1 + j].attach(hip, root, thigh);
            parts[3 + j].attach(knee, parts[1 + j].apply(knee), shin);
            parts[5 + j].attach(ankle, parts[3 + j].apply(ankle), foot);
            parts[7 + j].attach(shoulder, socket, arm, swim ? .48f * side : gripYaw);
            parts[10 + j].attach(elbow, parts[7 + j].apply(elbow), lower, swim ? .41f * side : gripYaw);
        }
    }
    void activity(const World &w) {
        using detail::easeRange;
        const auto m = w.move;
        if (m == Move::Walk)
            return;
        float t = w.phase;
        if (m == Move::Swim) {
            gesture(w, m);
            return;
        }
        Pose pose;
        pose.gesture(w, m);
        if (m==Move::RoofLadder) {
            const auto &r=roofLadders[w.roofLadderActive()];
            float u=w.roofDescending() ? 1-t : t;
            float bottom=bodyHeight(r.bottom()), pitch=(r.deckHeight-bottom)/r.rungs();
            float rise=bodyHeight(w.player.pos)+w.lift-bottom;
            float cycle=rise/pitch;
            // Alternate planted shoes and hands. Blend back to the walking
            // skeleton as weight transfers to the finished deck.
            P waist{0,0,.87f},neck{0,0,1.52f};
            float pull=easeRange(.68f,.81f,u)*(1-easeRange(.81f,.94f,u));
            pose.parts[0].attach(waist,{0,-.14f,.80f},-.17f-.61f*pull);
            pose.parts[9].attach(neck,pose.parts[0].apply(neck),.18f-.45f*pull);
            for (int j=0;j<2;++j) {
                float side=j ? 1.f : -1.f;
                auto step=[&](int parity) {
                    float k=std::floor((cycle+parity)*.5f)*2-parity;
                    return pitch*(k+2*easeRange(.5f,1.5f,cycle-k)-cycle);
                };
                float upper,lower;
                P hip{side*.105f,0,.87f},knee{hip.x,.018f,.48f},ankle{hip.x,0,.113f};
                auto root=pose.parts[0].apply(hip);
                reach(.10f-root.y,root.z-.124f-step(j),.3904f,.3674f,1,upper,lower);
                pose.parts[1+j].attach(hip,root,upper-.0461f);
                pose.parts[3+j].attach(knee,pose.parts[1+j].apply(knee),lower+.049f);
                pose.parts[5+j].attach(ankle,pose.parts[3+j].apply(ankle),-.12f);
                auto socket=pose.parts[0].apply({.257f*side,0,1.414f});
                reach(.22f-socket.y,socket.z-1.56f-step(1-j),.261f,.350f,-1,upper,lower);
                pose.grip(j,upper+.115f,lower-.317f,side*.15f);
            }
            blendTo(pose,easeRange(.015f,.18f,u)*(1-easeRange(.78f,.96f,u)));
        } else if (m == Move::Ladder && t < .26f) {
            gesture(w, Move::Swim);
            blendTo(pose, easeRange(.015f, .26f, t));
        } else if (m == Move::Dive && t > .62f) {
            gesture(w, Move::Swim);
            blendTo(pose, 1 - easeRange(.62f, 1, t));
        } else {
            float weight = m == Move::Sit      ? easeRange(.37f, 1, t)
                           : m == Move::Rise   ? 1 - easeRange(.025f, .87f, t)
                           : m == Move::Ladder ? 1 - easeRange(.754f, 1, t)
                           : m == Move::Dive   ? easeRange(0, .255f, t)
                                               : easeRange(.01f, .29f, t) * (1 - easeRange(.64f, 1, t));
            blendTo(pose, weight);
        }
    }
};
} // namespace tide::rig
