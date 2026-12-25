#include "../harbour3d/include/harbour3d/prerender.hpp"
#include "../harbour3d/include/harbour3d/curved_light.hpp"
#include "../harbour3d/include/harbour3d/lighting.hpp"
#include "../harbour3d/include/harbour3d/sky.hpp"
#include "scene.hpp"
#include "district_visibility.hpp"
#include "../harbour3d/include/harbour3d/portal.hpp"
#include "rain_cover.hpp"
#include "street_tiles.hpp"
#include "rig.hpp"
#include "ground_shadow.hpp"
#include "wall_projection.hpp"
#include "../harbour3d/include/harbour3d/projection.hpp"
#include "surface_sampling.hpp"
#include "../harbour3d/include/harbour3d/texture_lod.hpp"
#include "../harbour3d/include/harbour3d/mesh_lod.hpp"
#include "../harbour3d/include/harbour3d/joint_lod.hpp"
#include "../harbour3d/include/harbour3d/detail_budget.hpp"
#include <pxa/game3d.hpp>
#include <algorithm>
#include <cmath>
#include <cstring>

namespace tide {
namespace {
#include "generated/probes.inc"
using V = pxa::game3d::Vec3;
using pxa::game3d::MeshVertex;
using std::abs;
using std::clamp;
constexpr float pi = 3.14159265f;


float sq(float x) {
    return x * x;
}
struct Pose {
    Vec p;
    float s, c;
    explicit Pose(const Actor &a) : p(a.pos), s(std::sin(a.yaw)), c(std::cos(a.yaw)) {}
    V operator()(float x, float y, float z) const {
        return {p.x + x * c + z * s, y, p.z + z * c - x * s};
    }
};
using Stage = blocking::Blocking<V>;
using blocking::location;
// Keep the eye, wheel and dash on one rigid body, even on a banked road.
// Geometry is authored relative to the minibus floor in Blender metres.
struct CabFit {
    float forward, lift;
    bool tall;
    explicit CabFit(CarType type) {
        tall = type == CarType::Shuttle || type == CarType::Lorry;
        forward = tall ? 0.f : type == CarType::Van ? -.09f : -.25f;
        lift = type == CarType::Shuttle ? 0.f : type == CarType::Lorry ? -.084f :
               type == CarType::Van ? -.123f : type == CarType::Wagon ? -.19f : -.245f;
    }
};
struct Camera {
    V eye;
    float s, c, sp, cp, arm;
    float sideSlope, sideRadius;
    static constexpr V cafeEnd{-18.22f, 1.59f, 13.55f}, cafeAim{-19.86f, 1.23f, 16.34f};
    static V mix(V a, V b, float t) {
        return {a.x + (b.x-a.x)*t, a.y + (b.y-a.y)*t, a.z + (b.z-a.z)*t};
    }
    void blendLens(V from, float yaw, float pitch, float t) {
        eye = mix(from, eye, t);
        yaw += detail::wrapAngle(std::atan2(s, c) - yaw) * t;
        pitch += (std::atan2(sp, cp) - pitch) * t;
        s = std::sin(yaw); c = std::cos(yaw);
        sp = std::sin(pitch); cp = std::cos(pitch);
    }
    Camera(const World &w, const View &view, bool gameplayLens = false) {
        sideSlope = std::tan(view.verticalFov() * .5f) * view.width() / view.height() + .071f;
        sideRadius = std::sqrt(1 + sideSlope * sideSlope) + .18f;
        if (w.story.showing) {
            Stage stage(w);
            V to;
            stage.camera(eye, to, float(view.width()) / view.height());
            float dx = to.x - eye.x, dz = to.z - eye.z, dy = eye.y - to.y;
            arm = std::sqrt(dx * dx + dz * dz);
            float d = std::sqrt(arm * arm + dy * dy);
            s = dx / arm;
            c = dz / arm;
            cp = arm / d;
            sp = dy / d;
            return;
        }
        if (!gameplayLens && view.film.playing()) {
            const auto &film = view.film;
            const auto shot = film.current().shot;
            float t = film.fraction();
            t = t * t * (3 - 2 * t);
            // Track along the same side of the eyeline for both reverse angles.
            auto lookAt = [&](V from, V to) {
                eye = from;
                float dx = to.x - from.x, dz = to.z - from.z, dy = from.y - to.y;
                arm = std::sqrt(dx * dx + dz * dz);
                float d = std::sqrt(arm * arm + dy * dy);
                s = dx / arm;
                c = dz / arm;
                cp = arm / d;
                sp = dy / d;
            };
            if (film.arriving()) {
                auto a = film.actor(w);
                lookAt({-30.74f + .36f * t, 1.87f - .4f * t, 45.39f - 1.24f * t},
                       {a.pos.x + .32f * t, 1.21f, a.pos.z - .51f * t});
            } else if (film.restoring()) {
                auto a = film.actor(w);
                lookAt({-10.64f + .97f * t, 1.64f - .27f * t, 39.76f + .87f * t},
                       {a.pos.x + (-8.88f - a.pos.x) * t, 1.31f, a.pos.z});
            } else if (film.cafe()) {
                // One continuous track down the street side of the eyeline. Keys
                // are shared by adjoining takes, even with different voice lengths.
                struct Key { V lens, aim; };
                constexpr Key wide{cafeEnd, cafeAim};
                constexpr Key pair{{-19.29f,1.49f,13.96f}, {-19.84f,1.23f,16.32f}};
                constexpr Key reply{{-20.19f,1.54f,14.21f}, {-19.62f,1.33f,16.32f}};
                constexpr Key keys[]{wide, pair, reply, reply, pair, pair, wide};
                static_assert(std::size(keys) == sceneId::CafeCount + 1);
                auto move = [&](Key a, Key b, float u) {
                    lookAt(mix(a.lens,b.lens,u),mix(a.aim,b.aim,u));
                };
                if (film.prologue()) {
                    const auto a = film.partner();
                    const float u = detail::easeRange(-3.10f, -.06f, film.time);
                    move({{-17.72f,1.69f,13.68f}, {a.pos.x,1.20f,a.pos.z}}, wide, u);
                    if (film.time < -3.1f) {
                        Camera live(w, view, true);
                        blendLens(live.eye, std::atan2(live.s,live.c), std::atan2(live.sp,live.cp),
                                  detail::easeRange(-Film::cafeLead,-3.1f,film.time));
                    }
                } else if (film.line == 2 || film.line == 3) {
                    Pose at(cast[0]);
                    float k = film.line == 2 ? t : 1;
                    Key close{at(.49f-.07f*k,1.61f,1.03f-.17f*k), at(.038f,1.53f,.10f)};
                    if (film.line == 2) move(reply,close,detail::easeRange(0,.40f,film.fraction()));
                    else move(close,pair,detail::easeRange(0,.78f,film.fraction()));
                } else if (film.exchange()) {
                    float h = film.reach();
                    auto lens = mix(pair.lens,wide.lens,t);
                    lookAt(mix(lens,{-19.12f,1.62f,14.96f},h), mix(pair.aim,wide.aim,t));
                } else move(keys[film.line], keys[film.line+1], t);
            } else if (shot == Harbour) {
                lookAt({-19 + 2.2f * t, 2.68f + .22f * t, 46.2f + t * 1.9f}, {-15.4f, 1.6f, 68});
            } else if (film.contact >= 0) {
                Actor a = cast[film.contact];
                float ground = floorHeight(a.pos);
                Pose at(a);
                float side = film.contact == 1 ? -1.f : 1.f;
                if (film.exchange()) {
                    float hand = film.reach();
                    lookAt(
                        at(side * (2.36f - .94f * hand), ground + 1.48f + .18f * hand, .65f + .23f * t),
                        at(0, ground + 1.23f + .055f * hand, .78f));
                } else if (shot == Pair) {
                    lookAt(at(side * (2.72f - t * .39f), ground + 1.47f, .32f + t * .3f),
                           at(0, ground + 1.18f, .78f));
                } else {
                    bool back = shot == Reverse;
                    float dir = back ? -1 : 1;
                    float z = back ? 1.56f : 0;
                    const bool counter = !back && film.contact == 0;
                    float lateral = counter ? .49f - .07f*t : .78f - .17f*t;
                    lookAt(at(side * lateral, ground + 1.61f, z + dir * (1.03f - .17f * t)),
                           at(side * .038f, ground + (counter ? 1.53f : 1.49f), z + .10f * dir));
                }
            } else {
                Actor a = film.actor(w);
                Pose at(a);
                float h = floorHeight(a.pos);
                float side = 1.f;
                if (film.line == sceneId::Waybill + 1) {
                    lookAt({-106.08f + .31f * t, h + 1.67f, -84.55f + .17f * t},
                           {-105.05f, h + 1.49f, -84.22f});
                } else if (film.line == sceneId::ColdStore) {
                    lookAt({115.91f + .41f * t, h + 1.73f, -18.68f + .33f * t},
                           {117.44f, h + 1.51f, -18.11f});
                } else if (film.line == sceneId::MarketFile + 1) {
                    lookAt({116.17f + .29f * t, h + 1.78f, -17.71f + .22f * t},
                           {117.36f, h + 1.41f, -17.1f});
                } else if (shot == Detail) {
                    lookAt(at(side * (1.11f - .29f * t), h + 1.87f, -.81f + .49f * t),
                           at(.135f, h + 1.34f, .4f));
                } else {
                    lookAt(at(side * (1.49f - .17f * t), h + 1.52f, .86f), at(0, h + 1.40f, .09f));
                }
            }
            return;
        }
        if (w.sailing) {
            auto boat=w.workboat();
            float yaw=World::launchAt(w.crossing).yaw+view.orbit+(w.sailing<0 ? pi : 0.f);
            s=std::sin(yaw);
            c=std::cos(yaw);
            arm=7.9f;
            eye={boat.pos.x-arm*s,4.85f,boat.pos.z-arm*c};
            sp=.394f;
            cp=std::sqrt(1-sp*sp);
            return;
        }
        if (view.driverView(w)) {
            arm = 0;
            CabFit cab(w.model);
            rig::RoadPose slope(w.car);
            auto off = slope.body.rotate({.392f, cab.forward - .22f, cab.lift + 1.452f});
            eye = Pose(w.car)(off.x, slope.base + off.z, off.y);
            auto ray = slope.body.rotate({std::sin(view.orbit), std::cos(view.orbit), 0});
            float yaw = w.car.yaw + std::atan2(ray.x, ray.y);
            float pitch = .202f + view.tilt - std::asin(clamp(ray.z, -1.f, 1.f)) - view.pitch;
            s = std::sin(yaw);
            c = std::cos(yaw);
            cp = std::cos(pitch);
            sp = std::sin(pitch);
            return;
        }
        Actor a = w.player;
        float blend = view.transit > 0 ? view.carBlend : float(w.driving);
        if (view.transit > 0) {
            a.pos.x = view.curb.pos.x + (w.car.pos.x - view.curb.pos.x) * blend;
            a.pos.z = view.curb.pos.z + (w.car.pos.z - view.curb.pos.z) * blend;
            a.yaw = view.transitYaw(w);
        }
        const auto yaw = view.followYaw(w, a.yaw);
        s = std::sin(yaw);
        c = std::cos(yaw);
        const float follow = 4.31f + 2.02f * blend + .54f * view.saddle;
        // Clip the camera boom against building walls, independent of the road boundary.
        arm = follow;
        const int roof=w.roofLadderActive()>=0 ? w.roofLadderActive() : w.roofSupport();
        const bool aboveRoof=roof>=0 && bodyHeight(a.pos)+w.lift>=roofLadders[roof].deckHeight-.15f;
        auto clipBuilding = [&](const auto &b) {
            if (aboveRoof) {
                auto wall=roofLadders[roof].wall;
                if (wall.x>=b.x0 && wall.x<=b.x1 && wall.z>=b.z0-.01f && wall.z<=b.z1+.01f)
                    return;
            }
            if (a.pos.x < b.x0 - follow || a.pos.x > b.x1 + follow || a.pos.z < b.z0 - follow ||
                a.pos.z > b.z1 + follow)
                return;
            float lo = 0, hi = arm;
            auto slab = [&](float origin, float dir, float low, float high) {
                if (abs(dir) < 1.e-5f)
                    return origin >= low && origin <= high;
                float p = (low - origin) / dir, q = (high - origin) / dir;
                lo = std::max(lo, std::min(p, q));
                hi = std::min(hi, std::max(p, q));
                return hi >= lo;
            };
            // Keep all four near-plane corners outside the wall, including
            // on wide panels and while looking down across a doorway.
            float inset = .16f * std::sqrt(1.f+sideSlope*sideSlope+.36f);
            if (slab(a.pos.x, -s, b.x0 - inset, b.x1 + inset) &&
                slab(a.pos.z, -c, b.z0 - inset, b.z1 + inset))
                arm = std::max(0.f, lo - .1f);
        };
        // These street cabinets and the shop till are solid up to head
        // height. A side orbit must stop in front of them, just like a wall.
        for (int i : {0,5,10,11}) clipBuilding(detail::streetFixtures[i]);
        if (int shop=detail::shopAt(a.pos);shop>=0)
            clipBuilding(detail::shopFixtures[shop*detail::perShop]);
        if (a.pos.z > 27 && a.pos.z < 45)
            clipBuilding(detail::tramStop);
        if (abs(a.pos.x) < 80)
            for (const auto &b : blocks)
                detail::buildingWalls(b, clipBuilding);
        if (abs(a.pos.x) > 76)
            for (auto &b : workSites)
                clipBuilding(b);
        if (abs(a.pos.x) > 75)
            for (const auto &b : extensions)
                clipBuilding(b);
        if (a.pos.z < -77)
            for (const auto &b : detail::southLots)
                clipBuilding(b);
        const auto &hit = w.driving ? w.carImpact : w.playerImpact;
        float kick = hit.remaining > 0 ? hit.strength * hit.remaining * std::sin(hit.remaining * 53) : 0;
        if (w.blast > 1.08f)
            kick += .56f * (w.blast - 1.08f) * std::sin(w.blast * 53) *
                    std::max(0.f, 1.f - detail::distanceSq(w.blastSite, w.player.pos) / 240.f);
        float pitch = .17f + .052f * blend + kick * .105f;
        float h = 1.55f + .08f * blend + (.185f + .043f * blend) * arm;
        if ((w.move == Move::Sit || w.move == Move::Rise) && detail::shopAt(a.pos) >= 0) {
            float seated = detail::easeRange(.15f, .86f, w.move == Move::Sit ? w.phase : 1 - w.phase);
            h -= .42f * seated;
            pitch += .057f * seated;
        }
        // Lower the lens smoothly on a broadside pass, keeping the vehicle
        // centred. Preserve the raised view over the road when facing ahead.
        float profile = sq(std::sin(view.orbit)) * blend * std::min(arm / follow, 1.f);
        h -= .71f * profile;
        pitch -= .094f * profile;
        if (arm < (w.driving ? 2.7f : 1.32f)) {
            arm = 0;
            pitch = .085f;
        }
        const float base = bodyHeight(a.pos) + (!w.driving ? std::max(-.62f, w.lift * (roof>=0 ? 1.f : .56f)) + .26f*w.bike.hop.lift() : 0.f);
        if (lowerHold(a.pos) || companionway(a.pos) || launchFloor(a.pos,w.berth())) {
            // Keep the boom inside the companionway and under the boat canopy.
            float limit = launchFloor(a.pos,w.berth()) ? 1.88f : 2.54f;
            arm=std::min(arm,limit);
            auto clear=[&](float d) {
                Vec p{a.pos.x-s*d,a.pos.z-c*d};
                return detail::terrainFree(p,.09f) && floorHeight(p)<base+1.18f &&
                     (a.pos.z<97 || p.z<108.62f || a.pos.z>=108.62f || companionway(a.pos));
            };
            for (float d=.14f; d<=arm; d+=.14f)
                if (!clear(d)) {arm=d-.14f; break;}
            if (arm<1.18f) arm=0;
            h=arm>0?1.86f:1.56f;
            pitch=arm>0?.238f:.106f;
        }
        if (indoors(a.pos) >= 0) {
            // Do not let the chase camera pass through the mezzanine fascia.
            while (arm > .25f && floorHeight({a.pos.x - s * arm, a.pos.z - c * arm}) > base + 1.38f)
                arm -= .25f;
            if (arm < 1.25f) {
                arm = 0;
                h = 1.58f;
            }
            h = std::min(h, 2.26f);
        }
        if (view.tilt != 0) {
            float top = detail::sheltered(a.pos) ? 2.26f : 8.f;
            h = clamp(h + arm * view.tilt, .59f, top);
            pitch += view.tilt;
        }
        // Clamp the actual lens after pitch and jump offsets. The player's
        // feet may still be on the stairs when the boom enters the lower hold.
        Vec lens{a.pos.x - s * arm, a.pos.z - c * arm};
        if (lowerHold(lens) && (companionway(a.pos) || lowerHold(a.pos)))
            h = std::min(h, 2.19f - base);
        if (launchFloor(a.pos, w.berth()))
            h = std::min(h, 2.45f - base);
        if (detail::shopAt(a.pos) >= 0 || detail::shopAt(lens) >= 0)
            h = std::min(h, 2.22f - base);
        // Test the swept boom against the same overhangs as the rain
        // pass. Lower the lens before crossing a canopy, even when the
        // target and lens are on opposite sides of the covered strip.
        if (h+base > 2.28f && arm>0 && !w.sailing) {
            float loX=std::min(a.pos.x,lens.x), hiX=std::max(a.pos.x,lens.x);
            float loZ=std::min(a.pos.z,lens.z), hiZ=std::max(a.pos.z,lens.z);
            for (const auto &b:rainCovers) {
                if (b.x0*.005f>hiX+.2f) break;
                if (b.x1*.005f<loX-.2f || b.z1*.005f<loZ-.2f || b.z0*.005f>hiZ+.2f ||
                    b.y0*.005f<base+2.1f || b.y0*.005f>=base+h+.48f) continue;
                float start=0, end=arm;
                auto slab=[&](float origin,float direction,float a,float b) {
                    if (abs(direction)<.00001f) return origin>=a && origin<=b;
                    float p=(a-origin)/direction, q=(b-origin)/direction;
                    start=std::max(start,std::min(p,q));
                    end=std::min(end,std::max(p,q));
                    return start<=end;
                };
                if (slab(a.pos.x,-s,b.x0*.005f-.18f,b.x1*.005f+.18f) &&
                    slab(a.pos.z,-c,b.z0*.005f-.18f,b.z1*.005f+.18f)) {
                    float safe=b.y0*.005f-base-.48f;
                    if (h>safe) {
                        float old=h;
                        h=safe;
                        pitch-=std::atan2(old-1.3f,arm)-std::atan2(h-1.3f,arm);
                    }
                }
            }
        }
        eye = {a.pos.x - s * arm, h + base, a.pos.z - c * arm};
        cp = std::cos(pitch);
        sp = std::sin(pitch);
        if (view.cafeReturn > 0 && !gameplayLens) {
            float dx = cafeAim.x-cafeEnd.x, dz = cafeAim.z-cafeEnd.z;
            blendLens(cafeEnd, std::atan2(dx,dz), std::atan2(cafeEnd.y-cafeAim.y,std::sqrt(dx*dx+dz*dz)),
                      detail::easeRange(0,.92f,.92f-view.cafeReturn));
        }
    }
    V transform(V p) const {
        float x = p.x - eye.x, y = p.y - eye.y, z = p.z - eye.z, d = x * s + z * c;
        return {x * c - z * s, -y * cp - d * sp, d * cp - y * sp};
    }
    bool visible(float x, float z, float r, float range = 91) const {
        x -= eye.x;
        z -= eye.z;
        float d = x * s + z * c;
        // Pitched free-look can see ground behind the horizontal eye
        // plane and beyond a yaw-only wedge. Bound the projected depth
        // before the tighter per-object and per-face tests.
        float far = d*cp + std::max(0.f,sp*eye.y) + abs(sp)*(r+2.f);
        return far+r>0 && d-r<range && abs(x*c-z*s)<sideSlope*far+sideRadius*r+1.f;
    }
    float distance(Vec a) const { return std::sqrt(sq(a.x - eye.x) + sq(a.z - eye.z)); }
};
void planDistrict(const World &w, const View &view, const Camera &cam) {
    Vec focus{cam.eye.x, cam.eye.z}, ahead = focus;
    if (w.story.showing) {
        ahead = w.story.underway() ? seaBerth : Stage(w).origin.pos;
    } else if (view.film.playing()) {
        ahead = view.film.actor(w).pos;
    } else if (w.bike.riding) {
        ahead = detail::offset(focus, w.player.yaw, w.bike.speed * 1.2f);
    } else if (w.driving) {
        ahead = detail::offset(focus, w.car.yaw, w.speed * 1.2f);
    }
    district.plan(focus.x, focus.z, ahead.x, ahead.z);
}

// Extract the distant silhouette from the exported Blender ferry. The hull
// tapers towards the keel. Each row of cabin panes keeps its original pitch.
struct FerryBand {
    int left = 32767, right = -32768, front = 32767, back = -32768;
    int low = 32767, high = -32768, bays = 0;
    constexpr void add(DistrictPoint p) {
        left = std::min(left, int(p.x));
        right = std::max(right, int(p.x));
        front = std::min(front, int(p.z));
        back = std::max(back, int(p.z));
        low = std::min(low, int(p.y));
        high = std::max(high, int(p.y));
    }
};
constexpr auto ferryBands = [] {
    std::array<FerryBand, 5> result{};
    for (auto group : districtGroups) {
        if (group.range != 127 || group.lod != 255)
            continue;
        for (int pass = 0; pass < 2; ++pass)
            for (int i = group.localFirst; i < group.localFirst + group.count; ++i) {
                auto &f = districtFaces[i];
                auto &s = districtSurfaces[f.surface];
                if (!pass) {
                    if (s.material == HULL || s.material == CRANE)
                        for (auto v : f.vertex)
                            result[s.material == HULL ? 0 : 3].add(districtPoints[v]);
                    continue;
                }
                if (s.material == HULL) {
                    for (auto v : f.vertex)
                        if (districtPoints[v].y == result[0].low)
                            result[4].add(districtPoints[v]);
                } else if (s.material == WIND) {
                    auto &deck = result[districtPoints[f.vertex[0]].y == result[0].high ? 1 : 2];
                    for (auto v : f.vertex)
                        deck.add(districtPoints[v]);
                    deck.bays += s.normal[2] < 0;
                }
            }
    }
    return result;
}();
static_assert(ferryBands[1].bays == 8 && ferryBands[2].bays == 7 &&
              ferryBands[4].left < ferryBands[4].right && ferryBands[3].low < ferryBands[3].high);

using Projected = harbour3d::Projection::Screen;
constexpr auto lastPage = districtPages[std::size(districtPages)-1];
constexpr unsigned cityPoints = lastPage.firstPoint + lastPage.points;
Projected *fullProjection = nullptr;
harbour3d::GroupCache<StreetTiles::Demand> streetBatches;
harbour3d::SurfaceCache<harbour3d::Projection::Corner> streetMaterials;
unsigned groupHits=0;
uint16_t *fullStamps = nullptr;
struct Painter : harbour3d::Projection {
    pxa::game::Frame &f;
    const World &w;
    const View &view;
    pxa::game::Renderer *renderer;
    Camera cam;
    const bool night;
    // A 1:1 target has the same command budget as High. Keep geometric
    // LOD and wall spans stable while UV filtering uses the native footprint.
    const int detailScale = view.graphics.native ? 2 : 1;
    const float lodFocal = focal / detailScale;
    inline static harbour3d::SceneLoad sceneLoad{};
    const bool dense = sceneLoad.dense;
    unsigned modelFaces = 0;
    const float sun = w.daylight();
    const float azimuth = clamp((w.minutes - 720.f) / 270.f, -1.f, 1.f);
    const float glassSun = std::round(azimuth * 48) / 48.f;
    const int dayMix = int(256 * sun + .5f), noonMix = int(256 * (1 - abs(azimuth)) + .5f);
    Painter(pxa::game::Frame &frame, const World &world, const View &v, pxa::game::Renderer *r)
        : Projection(v.width(),v.height(),v.verticalFov()), f(frame), w(world), view(v), renderer(r),
          cam(w, v), night(w.isNight()) {}
    float light(float daylight = 21, float dark = 9) const { return dark + (daylight - dark) * sun; }
    inline static constexpr float lampColumns[] = {-49.76f, -21.04f, 31.24f};
    inline static constexpr float lampRows[] = {-45.f, -22.f, 5.f, 24.f, 43.f};
    bool lampOn(float x, float z) const {
        return z != 43 || w.pierLights || x != -21.04f;
    }
    harbour3d::LocalLight incident(Vec p) const {
        if (!view.graphics.lighting) return {};
        harbour3d::LocalLight key;
        // Local flashes also illuminate the nearby cast in daylight.
        const auto &a = w.car;
        if (a.fire > 0 || (a.wreck > 0 && a.wreck < 1.5f)) {
            float flash = a.wreck > 0 ? 1.85f*(1-a.wreck/1.5f)
                                      : .87f+.14f*std::sin(view.elapsed*15);
            auto seat = detail::offset(a.pos,a.yaw,1.24f);
            key.add(seat.x-p.x, seat.z-p.z, 5.5f, flash);
        }
        auto &hit = w.carImpact;
        if (hit.remaining > .16f && hit.kind != ImpactKind::Pedestrian)
            key.add(hit.position.x-p.x, hit.position.z-p.z, 3.1f,
                    hit.strength*(hit.remaining-.16f)*5.4f);
        if (int shop = detail::shopAt(p); shop >= 0) {
            const auto &s = detail::shops[shop];
            key.add(s.back+2.7f*s.side-p.x, (s.door0+s.door1)*.5f-p.z, 5.f, .93f);
            return key;
        }
        if (sun >= .98f || w.story.showing || w.sailing || detail::sheltered(p))
            return key;
        float nightMix = 1.f - sun;
        for (float x : lampColumns)
            if (abs(p.x-x) < 6.6f)
                for (float z : lampRows)
                    if (lampOn(x,z))
                        key.add(x-p.x,z-p.z,6.6f,nightMix);
        if (abs(p.x+20.f)<6.f && p.z>11 && p.z<29) {
            key.add(-20.18f-p.x,17.68f-p.z,5.5f,.86f*nightMix);
            key.add(-19.96f-p.x,23.74f-p.z,4.2f,.72f*nightMix);
        }
        if (w.pierLights && abs(p.z-41.91f)<7)
            for (float x : {-22.525f, -9.625f})
                key.add(x-p.x,41.91f-p.z,6.4f,nightMix);
        return key;
    }
    // Record only static city geometry. A moving light invalidates the run.
    using SavedFace=harbour3d::SavedFace;
    using CityBatch=harbour3d::FaceBatch<320>;
    CityBatch *batch = nullptr;
    harbour3d::BudgetRange *splitRange = nullptr;
    bool splitFits(unsigned cost, unsigned limit) const {
        if (splitRange) return splitRange->fits(f.bytes_used(),batch->bytes()+cost,limit);
        return f.bytes_used()+batch->bytes()+cost<=limit;
    }
    harbour3d::FaceCache *capture = nullptr;
    struct Model {
        Pose p;
        float ex, ez, base, eyeHeight;
        const Actor &actor;
        const rig::RoadPose *slope = nullptr;
        Model(Painter &g, const Actor &a) : p(a), actor(a) {
            float dx = g.cam.eye.x - p.p.x, dz = g.cam.eye.z - p.p.z;
            base = bodyHeight(a.pos);
            eyeHeight = g.cam.eye.y - base;
            ex = dx * p.c - dz * p.s;
            ez = dx * p.s + dz * p.c;
        }
    };
    // A shared reflection field instead of a photograph per window. Project
    // the reflected eye ray in world space: adjacent bus windows sample the
    // same sweep, including when a door or a banked chassis turns.
    void reflectPane(Corner &sample, const Model &m, V n, V p, bool wipers, bool inside, int paneUV) const {
        V eye{m.ex - p.x, m.ez - p.y, m.eyeHeight - p.z};
        float inv = 1.f / std::sqrt(std::max(.0001f, sq(eye.x) + sq(eye.y) + sq(eye.z)));
        float incidence = (n.x * eye.x + n.y * eye.y + n.z * eye.z) * inv;
        V ray{2 * incidence * n.x - eye.x * inv, 2 * incidence * n.y - eye.y * inv,
              2 * incidence * n.z - eye.z * inv};
        if (m.slope)
            ray = m.slope->body.rotate(ray);
        float east = m.p.c * ray.x + m.p.s * ray.y;
        float north = m.p.c * ray.y - m.p.s * ray.x;
        // A little cabin absorption near the sill preserves the darker
        // interior even when the raked backlight points straight at the sky.
        float sky = clamp(.49f + .65f * ray.z + .09f * north + .27f * (p.z - 1.3f), .02f, .95f);
        if (paneUV>=0) {
            // Preserve the window chart under the moving specular term.
            // Leave a half-texel guard on each edge of both cabin islands.
            sample.u = int16_t(10 + paneUV*512 + sample.u*492/1024);
            sample.v = int16_t(522 + sample.v*492/1024);
        } else if (!wipers) {
            sample.u = int16_t(512 + 402 * (.80f * east + .60f * north));
            sample.v = int16_t(486 - 452 * sky);
        }
        // The windscreen keeps its blade UVs. Only the light moves over
        // them. Rain diffuses the broad specular lobe and dims the sky.
        float grazing = sq(1.f - std::min(1.f, abs(incidence)));
        float spec = clamp(.82f * ray.z - .62f * east * glassSun - .36f * north, 0.f, 1.f);
        float mist = w.story.weather() * .25f;
        float shade = light(18.f, 10.f) + 13 * sky + 8 * grazing +
                      sun * (1.f - mist) * 10 * sq(sq(spec)) - 3 * mist;
        if (paneUV>=0) {
            // Sky light and a broad diagonal glint, evaluated at vertices.
            float sweep=std::max(0.f,1.f-abs(.66f*east+.36f*north+ray.z-.54f));
            shade+=sun*(3.0f+5.0f*sq(sweep))-2.2f*mist;
        }
        sample.light = uint8_t(clamp(shade * (inside ? .57f : 1.f) + .5f, 1.f, float(brightest)));
    }
    // Reuse projected geometry for the stationary vehicle and bicycle. Only
    // opaque, non-streamed vehicle textures participate. A moving camera
    // never records a list until the same key occurs twice in succession.
    using Parked=harbour3d::DisplayList<rig::Point, std::array<float,24>, rig::Pose>;
    inline static harbour3d::InstanceLists<Parked,168> parkedFleet{};
    Parked *recording = nullptr;
    bool parked(const Model &m, const rig::Pose &pose, const rig::Point *asset, float light, int instance) {
        if (w.driving || view.transit > 0 || view.film.playing() || w.story.showing ||
            m.actor.damage() != 0 || m.actor.wreck > 0)
            return false;
        bool car = &m.actor == &w.car;
        if (instance) {
            // Only parked traffic is reusable. Stage actors may share the
            // same model and costume number but have their own animation.
            if (instance>fleetCount || &m.actor!=&w.traffic[instance-1] ||
                (instance<=2 && w.occupied[instance-1])) return false;
        } else if (car ? activeDoor != 0 || w.speed != 0
                       : &m.actor != &w.bike.frame || w.bike.riding || view.saddle > 0)
            return false;

        static SavedFace vehicles[192], bikes[96];
        static Parked motor{}, cycle{};
        auto &slot = car ? motor : cycle;
        // The palette interpolates integer light levels. Do not rebuild
        // stationary geometry for a sub-step of the dawn or dusk ramp.
        // Pose, viewpoint, weather and switching the lamps are still exact.
        const Parked::Key key{cam.eye.x, cam.eye.y, cam.eye.z, cam.s, cam.c, cam.sp, cam.cp,
                              float(width), float(height), focal, m.p.p.x, m.p.p.z, m.p.s, m.p.c,
                              m.base, std::round(light*8.f), std::round(sun*64.f),
                              float(w.story.weather()), float(view.scale),
                              float(w.stage), glassSun, float(w.pierLights),
                              float(view.graphics.lighting), float(view.graphics.reflections)};
        if (instance) {
            auto *saved=parkedFleet.begin(instance-1,asset,key,pose,recording);
            return saved && saved->replay(f);
        }
        if (slot.begin(asset,key,pose,car ? std::span<SavedFace>(vehicles):std::span<SavedFace>(bikes))) {
            recording=&slot;
            return false;
        }
        return slot.replay(f);
    }
    void opaqueQuad(Material mat,const std::array<Wire,4> &vertices,pxa::game::PolygonOptions options) {
        if (batch) {
            batch->append({vertices,0,uint8_t(mat),options.affine_uv,options.painter,options.transparent_index0});
            return;
        }
        if (recording && !recording->append({vertices,0,uint8_t(mat),options.affine_uv,options.painter,options.transparent_index0}))
            recording=nullptr;
        f.textured_quad({uint8_t(mat)},vertices,options);
    }
    void precise(Material mat, Wire *out, size_t num,
                 pxa::game::PolygonOptions options = {.lit_palette = true}) {
        // Avoid the 4-bit reciprocal gradients on front-facing sheets.
        if (!options.affine_uv && options.lit_palette)
            options.affine_uv = shallowUV(out, num);
        // Whole-unit reciprocal steps are fast on short spans. Do not use
        // them on extended surfaces or negative atlas coordinates.
        if (!options.painter && options.lit_palette && !options.blend_75 && !options.transparent_index0) {
            options.painter = options.affine_uv;
            if (!options.affine_uv)
                options.painter = harbour3d::shortPerspectiveSpan(out,num);
            else
                for (size_t k = 0; k < num; ++k)
                    if (out[k].u_q4 < 0 || out[k].v_q4 < 0)
                        options.painter = false;
        }
        packDepth(out, num);
        for (size_t j = 1; j + 1 < num; j += 2) {
            const std::array<Wire,4> quad{out[0], out[j], out[j+1], out[std::min(j+2,num-1)]};
            if (capture)
                capture->append({quad, 0xffff, uint8_t(mat), options.affine_uv, options.painter});
            opaqueQuad(mat, quad, options);
        }
    }
    void sky() {
        f.clear({mistColor(int(sun * 16 + .5f), w.story.weather())});
        const int horizon=harbour3d::drawPanorama(f,{SKYLINE},skyLight,width,height,focal,halfU,
                                                   std::atan2(cam.s,cam.c),cam.sp,cam.cp);
        if (horizon<=-4) return;
        // Place the sun behind the geometry, low across the harbour. The
        // draw order lets the silhouette of a crane cut through the disc.
        const float at = (w.minutes - 720.f) / 390.f;
        if (view.graphics.lighting && !w.story.weather() && abs(at) > .58f && abs(at) < 1.04f) {
            const float dx = at > 0 ? -.55f : .55f, dz = .835f;
            const float d = dx * cam.s + dz * cam.c, y = (1.04f - abs(at)) * 1.55f;
            const float depth = d * cam.cp - y * cam.sp;
            if (depth > .45f) {
                int x = width / 2 + int(focal * (dx * cam.c - dz * cam.s) / depth);
                int y0 = height / 2 - int(focal * (y * cam.cp + d * cam.sp) / depth);
                int r = std::max(1, height * 26 / 120);
                if (x > -r && x < width + r && y0 > -r && y0 < horizon + r) {
                    pxa::game::Sprite disc{int16_t(x - r),
                                           int16_t(y0 - r),
                                           uint16_t(2 * r),
                                           uint16_t(2 * r),
                                           effectX(Sunset),
                                           effectY(Sunset),
                                           32,
                                           32};
                    f.sprites({SHADOW}, {&disc, 1}, {.additive = true});
                }
            }
        }
    }
    // A single workspace for every mesh specialization. Nothing is retained
    // once polygon submission has copied these vertices into the frame.
    static inline V transformed[640];
    static inline Screen projected[640];
    void mesh(const Model &model, const rig::Pose &rig, std::span<const rig::Point> points,
              std::span<const rig::Poly> polys, float l, int variant = 0, bool coupe = false,
              bool piece = false, int head = -1) {
        // One transform per shared vertex. Scratch is shared across sequential draws.
        if (points.size() > std::size(transformed))
            return;
        harbour3d::LocalLight lamp;
        if (view.graphics.lighting && !piece) {
            const auto pos = model.actor.pos;
            // Fade out the street field on stairs and roofs. A figure and
            // their vehicle sample the same field regardless of mesh LOD.
            float above = std::abs(model.base - terrain(pos.x, pos.z));
            if (above < 2.f) {
                l += harbour3d::probeLight(streetLight, (pos.x+80)*.5f, (pos.z+76)*.5f, sun)
                     * std::min(1.f, 2.f-above);
                lamp = incident(pos);
                l += 1.8f*lamp.weight;
            }
        }
        // A replayed parked vehicle costs the same as its first draw.
        // Keep the scene LOD stable when the projection cache warms up.
        modelFaces += polys.size();
        if ((coupe || (piece && !variant)) && parked(model, rig, points.data(), l, variant))
            return;
        const bool open = coupe && !variant && activeDoor != 0;
        const bool ownCar = coupe && &model.actor == &w.car;
        const bool frontLit = ownCar && w.lowBeam();
        const bool rearLit = ownCar && w.lightsOn() && w.car.rearDamage < .83f;
        const bool hero = points.data() == rig::courierPoints || points.data() == rig::courierLowPoints;
        const int portrait = head >= 0 ? head :
            points.data() == rig::vendorFarPoints || points.data() == rig::localFarPoints  ? 0
            : points.data() == rig::dockerFarPoints                                        ? 1
            : points.data() == rig::clerkFarPoints                                         ? 2
            : points.data() == rig::fungPoints                                               ? 2
            : points.data() == rig::waiPoints                                              ? 1
            : points.data() == rig::vendorPoints || points.data() == rig::localPoints      ? 0
            : (points.data() == rig::dockerPoints || points.data() == rig::casualtyPoints) ? 1
            : points.data() == rig::clerkPoints                                            ? 2
                                                                                           : 3;
        float mouth = 0;
        if (view.film.playing() && view.film.time >= 0 && !coupe && !piece) {
            auto &film = view.film;
            auto speaker = film.current().speaker;
            if (speaker != Dispatch && (hero == (speaker == Yuan))) {
                float pos = film.time * 16;
                int k = int(pos);
                if (k < 95) {
                    auto samples = (film.mandarin ? jaw : yueJaw)[film.line];
                    mouth = (samples[k] + (samples[k + 1] - samples[k]) * (pos - k)) * (.012f / 255.f);
                }
            }
        }

        bool body = (w.story.showing || streetRole) && !coupe && !piece &&
                    (points.size() > 240 || points.data() == rig::distantPoints);
        float shrink = body && (performer == shift::rBoy || performer == shift::rBoyAlt ||
                                performer == shift::rLok || performer == shift::rGirl)
                           ? .87f
                           : 1.f;
        // Reuse the garment UVs within their original padded 32px cell.
        // Aprons, helmets and trousers retain their own islands.
        int costume = -1;
        if (body) {
            using namespace shift;
            switch (performer) {
            case rKam:
            case rBing: costume = 8; break;
            case rMum:
            case rWhiteshirt:
            case rWingsdaughter: costume = 11; break;
            case rWing:
                if (w.story.node == Visit)
                    costume = 11;
                break;
            case rLing:
            case rMother:
            case rCheung: costume = 15; break;
            case rKuen:
            case rKin:
            case rChow:
            case rMrsChan: costume = 13; break;
            case rLian:
            case rTim: costume = 14; break;
            case rBoyAlt:
            case rBoy:
            case rGirl: costume = 10; break;
            default: break;
            }
        }
        if (body && w.story.showing && Stage(w).speaking(performer)) {
            float t = w.story.time;
            mouth = w.mandarin ? w.story.mouth()
                               : std::max(0.f, .006f * std::sin(23*t) + .004f * std::sin(37*t) + .003f) *
                                     std::sin(pi * w.story.fraction());
        }
        const float range2 = sq(model.ex) + sq(model.ez);
        using harbour3d::MeshRun;
        MeshRun allPoints{0,uint16_t(points.size())}, allFaces{0,uint16_t(polys.size())};
        std::span<const MeshRun> pointRuns{&allPoints,1}, faceRuns{&allFaces,1};
        // The player, the open vehicle and the moving bicycle have dedicated
        // rigs. Sets and background props share baked subsets of their own UVs.
        if (!hero && !coupe && range2 > 9.f && points.data()!=rig::bicyclePoints &&
            points.data()!=rig::bicycleFarPoints) {
            const float scale = clamp(lodFocal / 210.f, .84f, 1.35f);
            const bool busy = dense || f.bytes_used()>21300;
            auto reduce = [&](auto &level, auto &levels, auto &states) {
                auto &lod = states[&level-levels];
                float cut = std::max(3.7f,level.range * scale * (busy ? .84f : 1.f));
                return lod.far(range2, cut*cut, cut*.84f);
            };
            static harbour3d::MeshLod partState[std::size(rig::partLevels)];
            static harbour3d::MeshLod tinyState[std::size(rig::tinyLevels)];
            for (auto &level : rig::partLevels) {
                if (polys.data()!=level.source) continue;
                if (reduce(level,rig::partLevels,partState)) {
                    auto start=rig::lodRuns+level.first;
                    // A body-only kit shares the full mesh's base pointer,
                    // but not its trim. Never index beyond either prefix.
                    if (start[level.vertices-1].end > points.size() ||
                        start[level.vertices+level.faces-1].end > polys.size())
                        break;
                    pointRuns={start,level.vertices};
                    faceRuns={start+level.vertices,level.faces};
                }
                break;
            }
            if (polys.size()<=64) for (auto &level : rig::tinyLevels) {
                if (polys.data()!=level.source) continue;
                if (reduce(level,rig::tinyLevels,tinyState)) {
                    points={level.points,8};
                    polys={level.faces,6};
                    allPoints.end=8;
                    allFaces.end=6;
                }
                break;
            }
        }
        const float inv = 1.f / std::max(1.f, std::sqrt(range2));
        float eyeX = model.ex * inv, eyeY = model.ez * inv;
        // Suppress highlights on damaged panels. Fade towards face light
        // before remote LODs switch to meshes without normal indices.
        const float blend = hero || body ? 1.f :
            coupe ? clamp((100.f-range2)/51.f, 0.f, 1.f) : clamp((49.f-range2)/24.f, 0.f, 1.f);
        const bool smooth = view.graphics.lighting && blend > 0 && !model.actor.wreck && (!coupe || model.actor.damage() < .02f);
        const float keyX = -.036f * (coupe ? glassSun : azimuth) * sun - .018f * (1 - sun) + lamp.x*.016f;
        const float keyZ = .014f + lamp.z*.016f;
        const float keyUp = .024f + .015f * (1 - abs(coupe ? glassSun : azimuth)) + lamp.weight*.018f;
        const float lx = keyX * model.p.c - keyZ * model.p.s;
        const float ly = keyX * model.p.s + keyZ * model.p.c;
        using harbour3d::CurvedLight;
        const float wetCoat = coupe && w.story.weather() && !detail::sheltered(model.actor.pos) ? 1.f : 0.f;
        CurvedLight source{{lx, ly, keyUp}, {eyeX*.0052f, eyeY*.0052f, .0059f},
                           3.f + 4.f*sun + 2.f*wetCoat + 1.5f*lamp.weight};
        if (smooth && model.slope)
            source = source.local(model.slope->body);
        int lastPart = -1;
        CurvedLight local{};
        // Compose model yaw and camera yaw once. Local Y points forward
        // and Z points up, including after the rigid road transform.
        const float side = model.p.c * cam.c + model.p.s * cam.s;
        const float forward = model.p.s * cam.c - model.p.c * cam.s;
        const float dx = model.p.p.x - cam.eye.x, dz = model.p.p.z - cam.eye.z;
        const float origin = dx * cam.c - dz * cam.s, depth = dx * cam.s + dz * cam.c;
        // Choose a single footprint for the whole head, independent of yaw
        // and clipped triangle area. Keep the original for close dialogue.
        const bool smallHead = range2 > sq(focal * (.235f/31.f));
        const auto wardrobe = rig::outfit(polys.data());
        const auto outfit = wardrobe.uv;
        auto controls = wardrobe.weights;
        const bool smallHub = range2 > sq(focal * (.41f/33.f));
        const float up = model.base - cam.eye.y;
        // Bodywork, scenery props and the parked frame are rigid most
        // of the time. Skip identity skinning for both positions and normals.
        const auto &root = rig.parts[0];
        const bool fixed = root.s == 0 && root.sr == 0 && root.sy == 0 &&
                           root.c == 1 && root.cr == 1 && root.cy == 1 &&
                           root.offset.x == 0 && root.offset.y == 0 && root.offset.z == 0;
        V bag{}, hem{}, locks{};
        if (!controls.empty()) {
            const auto &a = model.actor;
            bool live = hero && !w.story.showing && !view.film.playing();
            float swing = std::sin(a.gait)*a.stride, sway = live ? view.sling.x : swing*.43f;
            float lift = live ? view.surge.x : std::abs(swing)*.35f;
            float breeze = .003f*std::sin(view.elapsed*2.8f + a.pos.x);
            bag = root.rotate({.027f*sway, -.013f*std::abs(sway)-.012f*lift, .018f*lift});
            hem = root.rotate({.016f*swing, .025f*std::abs(swing)+breeze, .008f*std::abs(swing)});
            locks = rig.parts[9].rotate({-.021f*rig.parts[9].sy+.006f*swing+breeze,
                                          -.01f*std::abs(swing), .004f*std::abs(swing)});
        }
        for (auto run : pointRuns) {
            while (!controls.empty() && controls.front().index < run.first)
                controls = controls.subspan(1);
            for (size_t i = run.first; i < run.end; ++i) {
                auto &pt = points[i];
                if (coupe && pt.part == 7 && !open)
                    continue;
                bool chin =
                    mouth > 0 && pt.part == 9 && pt.z >= 1500 && pt.z < (hero ? 1610 : 1575) && pt.y > 35;
                V v{pt.x * .001f, pt.y * .001f, pt.z * .001f - (chin ? mouth : 0)};
                const auto rest = v;
                if (pt.part || !fixed)
                    v = rig.parts[pt.part].apply(v);
                if (!controls.empty() && controls.front().index == i) {
                    auto c = controls.front();
                    controls = controls.subspan(1);
                    float weight = c.weight*(1.f/255.f);
                    V delta;
                    if (c.target < 12) {
                        auto alt = rig.parts[c.target].apply(rest);
                        delta = {alt.x-v.x, alt.y-v.y, alt.z-v.z};
                    } else
                        delta = c.target == 12 ? bag : c.target == 13 ? hem : locks;
                    v.x += weight*delta.x;
                    v.y += weight*delta.y;
                    v.z += weight*delta.z;
                }
                if (shrink != 1) {
                    v.x *= shrink;
                    v.y *= shrink;
                    v.z *= shrink;
                }
                const auto &a = model.actor;
                if (a.wreck > 0 && (pt.part == 0 || pt.part >= 5)) {
                    v.z -= std::max(0.f, v.z - .82f) * .43f;
                    v.y += .09f * std::sin(5.f * v.x) * std::max(0.f, v.z - .56f);
                }
                if (coupe && pt.part==0 && (a.frontDamage>0 || a.rearDamage>0))
                    v=crushEnd(v,a);
                if (coupe && (pt.part==0 || pt.part>=5) && (a.leftDamage || a.rightDamage)) {
                    // One continuous field across the door, sill, glass and pillars.
                    float side=v.x>0 ? a.rightDamage : a.leftDamage;
                    float crease=side*clamp((abs(v.x)-.46f)*3,0.f,1.f)*
                                 clamp((1.54f-abs(v.y))*1.48f,0.f,1.f);
                    v.x*=1.f-.19f*crease*clamp(1.3f-abs(v.z-.72f)*1.48f,0.f,1.f);
                }
                // Compress just the tread at the contact patch. The hub and
                // body never bob as polygon corners rotate through the road.
                if (coupe && pt.part >= 1 && pt.part <= 4 && v.z < .050f &&
                    !(abs(abs(int(pt.y))-1237)>300 && (pt.z==0 || pt.z==615)))
                    v.z = .005f + std::max(0.f, v.z - .023f) * 1.66f;
                transformed[i] = v;
                projected[i].clip=0xff; // camera transform deferred until first front face
            }
        }
        // Back-facing triangles need only the skinned position. Project
        // and light a shared corner the first time a facing polygon needs it.
        auto projectCorner = [&](unsigned i) {
            if (projected[i].clip!=0xff) return;
            auto v=transformed[i];
            const auto &pt=points[i];
            if (model.slope) {
                v = model.slope->body.rotate(v);
                if (coupe && pt.part >= 1 && pt.part <= 4)
                    v.z += model.slope->travel[pt.part - 1];
            }
            float lateral = origin + side * v.x + forward * v.y;
            float d = depth + side * v.y - forward * v.x, y = up + v.z;
            projected[i] = screen({lateral, -y * cam.cp - d * cam.sp, d * cam.cp - y * cam.sp}, i);
            if (smooth && pt.normal) {
                if (pt.part != lastPart) {
                    lastPart = pt.part;
                    local = !pt.part && fixed ? source : source.local(rig.parts[pt.part]);
                }
                projected[i].extra = local.sample(rig::normals[pt.normal-1],
                    pt.z < 300 ? -1.5f : 0.f, coupe && (pt.part == 0 || pt.part >= 5));
            }
        };
        for (auto run : faceRuns) for (auto &poly : polys.subspan(run.first,run.end-run.first)) {
            const auto idx = poly.index(0);
            auto part = points[idx].part;
            if (coupe && part == 7 && !open)
                continue;
            V n{float(poly.n[0]), float(poly.n[1]), float(poly.n[2])};
            if (part || !fixed)
                n = rig.parts[part].rotate(n);
            auto p = transformed[idx];
            auto t = poly.surface;
            if (body && performer == shift::rWing && w.story.node == shift::Visit && t == FLEET &&
                part == 9)
                t = BLACK;
            const bool inside =
                (model.ex - p.x) * n.x + (model.ez - p.y) * n.y + (model.eyeHeight - p.z) * n.z <= 0;
            if (inside) {
                if (!open)
                    continue;
                if (part == 5 || part == 6) {
                    if (t == PAINT)
                        t = TRIM;
                } else if (part != 0 || (t != GLASS && t != TRIM && (t != PAINT || p.z < .76f))) {
                    continue;
                } else if (t == PAINT)
                    t = TRIM;
            }
            projectCorner(idx);
            projectCorner(poly.ids[1]);
            projectCorner(poly.ids[2]);
            if (poly.ids[3]!=poly.ids[2]) projectCorner(poly.ids[3]);
            if (projected[idx].clip && (projected[idx].clip & projected[poly.ids[1]].clip &
                                        projected[poly.ids[2]].clip & projected[poly.ids[3]].clip))
                continue;
            Footprint bounds;
            if (missesSamples(projected[idx], projected[poly.ids[1]], projected[poly.ids[2]],
                              projected[poly.ids[3]],bounds))
                continue;
            float intensity = l + .032f * n.z + .019f * (n.x * model.p.c + n.y * model.p.s);
            const int motorTile = t == MOTOR ? poly.uv[0]/64 + 4*(poly.uv[1]/64) : -1;
            const bool painted = t>=COACH0 && t<=COACH7;
            const bool disc = t>=ALLOYDISC && t<=INNERDISC;
            const bool lacquer = coupe && (painted || t == PAINT || t == FLEET ||
                                   (motorTile >= 8 && motorTile <= 11) || motorTile == 13);
            if (view.graphics.lighting && (lacquer || (coupe && t == CAB))) {
                // Broad clear-coat highlight, tighter on chrome. No powf.
                float h = std::max(0.f, (n.x * eyeX + n.y * eyeY) * .0054f + n.z * .00565f);
                float gloss = sq(sq(h));
                intensity += (t == CAB ? 8 * sq(gloss) : (4+2*wetCoat) * gloss) *
                             (.4f + .6f * sun + .18f*lamp.weight);
            }
            if (disc) intensity = t == INNERDISC ? light(13,7) : light(23,15)+lamp.weight*2;
            if (coupe && part == 0) {
                float dent = p.y > 0 ? model.actor.frontDamage : model.actor.rearDamage;
                float side=p.x>0 ? model.actor.rightDamage : model.actor.leftDamage;
                if (side>0 && lacquer)
                    intensity*=1.f-.52f*side*clamp((abs(p.x)-.37f)*3,0.f,1.f)*clamp(1.5f-abs(p.y),0.f,1.f);
                intensity *= 1.f - .45f * dent * clamp((abs(p.y) - 1.15f) * 2, 0.f, 1.f);
            }
            constexpr float skinDiffuse = .44f;
            const bool complexion = t == HEAD || t == SKIN;
            if (complexion)
                intensity = view.graphics.lighting ? l + skinDiffuse*(n.x*lx + n.y*ly + n.z*keyUp) : l;
            if (view.graphics.lighting && body && night) {
                // Side key and a narrow cool rim. The key comes from the shop
                // or the hatch lamp, independent of the cut to a reverse angle.
                float rim = std::max(0.f, 1.f - abs(n.x * eyeX + n.y * eyeY) / 127.f);
                intensity += 2.1f + rim * 4.7f + std::max(0.f, n.x * .019f);
            }
            if (t == LAMP && (w.story.showing || piece)) {
                bool workLight = points.data() == rig::lampPostPoints &&
                                 (w.story.node == shift::Lamp || w.story.node == shift::Light);
                intensity = workLight ? 5 + 31 * detail::easeRange(.29f, .38f, w.story.fraction()) : 36;
            }
            if (t == CLOTH && w.stage == 1 && !variant)
                t = WOOD;
            if (t == REAR && (!ownCar || rearLit))
                intensity = light(24, 28);
            if (t == NOSE && (!ownCar || frontLit))
                intensity = light(frontLit ? 30.f : intensity, 35);

            if (t == TRIM)
                intensity = part == 7 ? light(16, 10) : light(10, 6);
            // The motor atlas stores front/rear, door and glass in fixed rows.
            // Only the wiper strip still uses the motor sheet. The side
            // windows now share GLASS with the coupe at every LOD.
            const bool window = motorTile == 15;
            const bool reflected = view.graphics.reflections && (window || (coupe && t == GLASS)) &&
                                   !model.actor.wreck && model.actor.damage() <= .52f;
            V pane{};
            if (reflected) {
                float invNormal = 1.f / std::sqrt(std::max(1.f, sq(n.x) + sq(n.y) + sq(n.z)));
                pane = {n.x * invNormal, n.y * invNormal, n.z * invNormal};
            }
            if (motorTile >= 0 && motorTile < 8 && (!ownCar || (motorTile < 4 ? frontLit : rearLit)))
                intensity = light(frontLit && motorTile < 4 ? 30.f : 24.f, motorTile < 4 ? 34 : 27);
            if (!reflected && (t == GLASS || window)) {
                float incidence = abs(n.x * eyeX + n.y * eyeY) / 127;
                intensity = light(23, 13) + 4 * (1 - incidence) + n.z * .009f;
            }
            if (model.actor.wreck > 0) {
                if (t == GLASS || window || t == NOSE || t == REAR)
                    t = BLACK;
                intensity = 5.f + std::abs(n.z) * .045f;
            }
            if (inside)
                intensity *= .63f;
            int cell = -1;
            if ((t == JACKET || t == ZIP) && variant) {
                constexpr int coats[] = {8, 10, 11, 12, 14};
                cell = coats[(variant - 1) % 5];
                t = FLEET;
            }
            if (t == JACKET || t == ZIP)
                intensity += 1;
            const unsigned soft = smooth && !inside ? poly.smoothMask() : 0;
            // The same light must reach both copies of a closed door edge.
            // A residual flat component creates a moving vertical stripe.
            const float diffuseMix = painted ? 1.f : blend * (complexion ? .95f : .91f);
            int cloth = costume >= 0 && t == FLEET ? poly.uv[0] / 64 + 4 * (poly.uv[1] / 64) : -1;
            bool change = cloth >= 8 && cloth != 9 && cloth != 12;
            const uint16_t *baked = outfit && t == poly.surface && t != HEAD && !(smallHead && t == HAIR) &&
                                    !change && cell < 0 ? outfit[&poly - polys.data()] : nullptr;
            int count = poly.ids[2] == poly.ids[3] ? 3 : 4;
            Screen *refs[4];
            Corner attr[4];
            const int mul = baked ? 0 : tileSize(t) / 16;
            const auto flat = uint8_t(clamp(intensity+.5f,1.f,float(brightest)));
            for (int i = 0; i < count; i++) {
                refs[i] = projected + poly.index(i);
                attr[i].light=flat;
                if (soft & (1u << i)) {
                    const float delta = CurvedLight::delta(refs[i]->extra);
                    float sheen = t == HAIR ? .55f*std::max(0.f,delta) + .65f : 0.f;
                    float shade = l + delta * (complexion ? skinDiffuse : 1.f) + sheen +
                                  (body && night ? 4.f : 0.f) + (t == JACKET || t == ZIP ? 1.f : 0.f);
                    float mixed = intensity + (shade - intensity) * diffuseMix;
                    attr[i].light = uint8_t(clamp(mixed + .5f, 1.f, float(brightest)));
                }
                if (baked) {
                    attr[i].u = baked[i*2];
                    attr[i].v = baked[i*2+1];
                    continue;
                }
                attr[i].u = int16_t(3 + poly.uv[2*i]*mul);
                attr[i].v = int16_t(3 + poly.uv[2*i+1]*mul);
                if (t == GRIPCOVER) {
                    attr[i].u=16+poly.uv[2*i]*992/255;
                    attr[i].v=209*16+8+poly.uv[2*i+1]*16/255;
                    attr[i].light=uint8_t(light(26,19));
                    continue;
                }
                if (painted) {
                    int chart = 1+(t-COACH0);
                    attr[i].u = (chart%3)*coachSide*16 + (poly.uv[i*2]*coachSide*16+127)/255;
                    attr[i].v = (chart/3)*coachSide*16 + (poly.uv[i*2+1]*coachSide*16+127)/255;
                }
                if (disc) {
                    attr[i].u = (t-ALLOYDISC)*60*16+4+poly.uv[i*2]*952/255;
                    attr[i].v = 192*16+4+poly.uv[i*2+1]*952/255;
                    continue;
                }
                if (t >= HARBOURCOAT && t <= HATCHPLATE) {
                    attr[i].u = ((t - HARBOURCOAT) * 48 + 1) * 16 + poly.uv[2 * i] * 736 / 255;
                    attr[i].v = 185 * 16 + poly.uv[2 * i + 1] * 736 / 255;
                }
                if (t >= RIVETS && t <= TENEMENT) {
                    attr[i].u = setU(t - RIVETS) * 16 + 8 + poly.uv[2 * i] * 624 / 255;
                    attr[i].v = setV(t - RIVETS) * 16 + 8 + poly.uv[2 * i + 1] * 624 / 255;
                }
                if (change) {
                    attr[i].u += ((costume % 4) - (cloth % 4)) * 512;
                    attr[i].v += ((costume / 4) - (cloth / 4)) * 512;
                }
                if (t >= TREADPLATE && t <= WHEELDOOR) {
                    int k = t - TREADPLATE;
                    attr[i].u = portU(k) * 16 + 24 + poly.uv[i * 2] * ((portSize - 3) * 16) / 255;
                    attr[i].v = portV(k) * 16 + 24 + poly.uv[i * 2 + 1] * ((portSize - 3) * 16) / 255;
                }
                if (t == RIM || t == HAIR) {
                    // Inset by half a texel. Perspective rounding at glancing
                    // angles must not sample the next material on this page.
                    attr[i].u = 8 + poly.uv[2 * i] * 1008 / 255;
                    attr[i].v = (t == HAIR ? 128 : 64) * 16 + 8 + poly.uv[2 * i + 1] * 1008 / 255;
                }
                if (t == NOSE || t == REAR) {
                    attr[i].u += (t == REAR ? 64 : 0) * 16;
                    attr[i].v += 128 * 16;
                }
                if (complexion) {
                    int width = tileSize(t) / 2;
                    attr[i].u =
                        ((portrait % 2) * width + 1) * 16 + poly.uv[2 * i] * (width - 2) * 16 / 255;
                    attr[i].v = ((portrait / 2) * width + 1 + (t == SKIN ? 148 : 0)) * 16 +
                                poly.uv[2 * i + 1] * (width - 2) * 16 / 255;
                }
                if (cell >= 0) {
                    attr[i].u = (cell % 4) * 512 + 24 + poly.uv[2 * i] * 464 / 255;
                    attr[i].v = (cell / 4) * 512 + 24 + poly.uv[2 * i + 1] * 464 / 255;
                }
                if (reflected) {
                    // Use the welded glass normal on both sides of a bend.
                    // The door still rotates independently of the fixed pane.
                    V direction=pane;
                    const auto &corner=points[poly.index(i)];
                    if ((poly.smoothMask() & (1u<<i)) && corner.normal) {
                        const auto &axis=rig::normals[corner.normal-1];
                        direction={axis[0]/127.f, axis[1]/127.f, axis[2]/127.f};
                        if (part || !fixed) direction=rig.parts[part].rotate(direction);
                    }
                    int paneUV = !window && std::abs(int(poly.n[0]))>96 ?
                                 (part==5 || part==6 ? 0 : 1) : -1;
                    reflectPane(attr[i],model,direction,transformed[poly.index(i)],window,inside,paneUV);
                } else if (window && !model.actor.wreck && model.actor.damage() > .52f) {
                    attr[i].u = (1 + (poly.uv[2 * i] % 64)) * 16;
                    attr[i].v = 97 * 16 + (poly.uv[2 * i + 1] % 64) * 7;
                } else if (t == GLASS && model.actor.damage() > .52f) {
                    attr[i].u = 16 + poly.uv[2 * i] * 992 / 255;
                    attr[i].v = 97 * 16 + poly.uv[2 * i + 1] * 480 / 255;
                } else if (t == GLASS && coupe && !view.graphics.reflections) {
                    // Keep the welded side-window islands and the sky strip
                    // separated without tracing a reflected eye ray. The
                    // windscreen with wipers stays on its original MOTOR UVs.
                    const bool sidePane = std::abs(int(poly.n[0])) > 96;
                    const int pane = part == 5 || part == 6 ? 0 : 1;
                    attr[i].u = sidePane ? 10 + pane*512 + attr[i].u*492/1024 : 16 + attr[i].u*992/1024;
                    attr[i].v = (sidePane ? 522 : 10) + attr[i].v*492/1024;
                } else if (t == GLASS) {
                    // A moving highlight stays within the glass, including at oblique angles.
                    float sweep = (eyeX * n.y - eyeY * n.x) / 127;
                    attr[i].u = int16_t(220 + 2.25f * poly.uv[2 * i] + sweep * 204);
                    attr[i].v = int16_t(39 + 3.45f * poly.uv[2 * i + 1]);
                } else if (view.graphics.lighting && lacquer && !model.actor.wreck) {
                    const auto &vertex = transformed[poly.index(i)];
                    float highlight = std::max(0.f, 1.f - abs(vertex.z - .785f) * 5.f);
                    attr[i].light =
                        uint8_t(clamp(attr[i].light + highlight * (3.f+wetCoat) +
                                std::min(1.4f,vertex.z) * 2.f - 1.5f, 1.f, float(brightest)));
                }
            }
            // The far side of the junction uses the same padded facades as
            // the harbour. Choose the mip from the building, not the camera.
            if (t >= ESTATE && t <= GODOWN) {
                bool half = view.scale == 1 || p.y > 23 || abs(n.x) > 80;
                int size = half ? shoreSize / 2 : shoreSize;
                for (int i = 0; i < count; ++i) {
                    attr[i].u = shoreU(half) * 16 + 24 + poly.uv[2 * i] * (size - 3) * 16 / 255;
                    attr[i].v = shoreV(t - ESTATE, half) * 16 + 24 +
                                poly.uv[2 * i + 1] * (size - 3) * 16 / 255;
                    attr[i].light = sun > .6f ? mist::sun : mist::mid;
                }
                t = GLASS;
            } else if (piece && points.data() == rig::busStreetPoints && t == FRONTAGE && p.y > 2) {
                for (int i = 0; i < count; i++) {
                    attr[i].u = signMips[0].x * 16 + attr[i].u / 2;
                    attr[i].v = signMips[0].y * 16 + attr[i].v / 2;
                }
                t = GLASS;
            }
            if (t == DASH || t == STEREO) {
                for (int i = 0; i < count; ++i) {
                    attr[i].u = (t == DASH ? 0 : 56 * 16) + 8 + poly.uv[2 * i] * 880 / 255;
                    attr[i].v = 232 * 16 + 8 + poly.uv[2 * i + 1] * 336 / 255;
                    attr[i].light = 35;
                }
                t = PANEL;
            } else if (t >= HARBOURCOAT && t <= HATCHPLATE)
                t = PANEL;
            if (t == SKIN || (t >= TREADPLATE && t <= WHEELDOOR))
                t = SHADOW;
            if (t == NOSE || t == REAR)
                t = DISTANT;
            if ((t == GLASS || (window && t == MOTOR)) && model.actor.damage() > .52f)
                t = DISTANT;
            if (t >= RIVETS && t <= TENEMENT)
                t = HEAD;
            if ((smallHead && (poly.surface == HEAD || t == HAIR)) || (smallHub && t == RIM)) {
                const int island = t == HEAD ? portrait : t == HAIR ? 4 : 5;
                for (int i = 0; i < count; ++i) {
                    attr[i].u = island*512 + 12 + poly.uv[2*i]*488/255;
                    attr[i].v = detailHeight*16 + 12 + poly.uv[2*i+1]*488/255;
                }
                t = GLASS;
            } else if (t == RIM || t == HAIR)
                t = GLASS;
            if (baked)
                t = wardrobe.page;
            if (painted)
                t = NUM;
            if (t == GRIPCOVER)
                t = TYRE;
            Wire out[10];
            auto size = bounds.right<0 ? encode(out,refs,attr,count) : encodeInside(out,refs,attr,count);
            if (size < 3)
                continue;
            if (disc) {
                centerUV(MOTOR,out,size);
                precise(MOTOR,out,size,{.transparent_index0=true,.lit_palette=true});
                continue;
            }
            if (bounds.right<0) {
                bounds=Footprint::clipped(out,size);
                if (bounds.empty()) continue;
            }
            const auto [minX,maxX,minY,maxY]=bounds;
            if (out[0].depth_q8 > 18 * 256) {
                for (size_t j = 0; j < size; j++)
                    out[j].light = (sun > .6f ? mist::mid : mist::shadow) + fogLevel(out[j].depth_q8, 18, 49);
            }
            // A clipped fan can have a short 0-2 chord even when it spans
            // most of the screen. Only flatten tiny, nearly coplanar props.
            int extent = std::max(maxX - minX, maxY - minY);
            // Use the same filtering and physical page dimensions for props,
            // moving cars and actors. Only small, almost flat faces can take
            // the unsigned scanline path, before any signed UV recentering.
            bool filter = t == MOTOR || t == FLEET || t == FRONTAGE || t == WHARF ||
                          t == DETAIL || t == QUARTER || t == PAINT || t == WOOD ||
                          t == WIND || t == HULL || t == IRON || t == TAPE || t == DECK ||
                          t == ROAD || t == ASPHALT || t == CEM || t == WALL;
            auto sample = filter && !baked ? surfaceTexture(t, refs, attr, count, -1, false) : Sampling::original(t);
            if (recording && StreetTiles::source(t)) {
                recording->invalidate();
                recording = nullptr;
            }
            sample = streetTiles.sample(t, attr[0].u, attr[0].v, sample,
                                        (maxX-minX)*(maxY-minY)/256);
            sample.apply(out, size);
            // Close, small polygons have bounded texture error over a
            // scanline. Keep signed, long and distant spans on precise UVs.
            if (extent <= 20 * 16 && size <= 4) {
                int uv = 0, nearest = 65535, farthest = 0;
                for (size_t j = 0; j < size; ++j) {
                    uv |= out[j].u_q4 | out[j].v_q4;
                    nearest = std::min(nearest, int(out[j].depth_q8));
                    farthest = std::max(farthest, int(out[j].depth_q8));
                }
                if (uv >= 0 && farthest < 8 * 256 && uv < nearest * 120) {
                    bool affine = shallowUV(out, size);
                    packDepth(out, size);
                    opaqueQuad(sample.slot, {out[0], out[1], out[2], out[size - 1]},
                               {.affine_uv = affine, .painter = true, .lit_palette = true});
                    continue;
                }
            }
            if (piece || coupe || t == GLASS || t == FLEET || t == PANEL || extent > 32 * 16 ||
                (extent > 3 * 16 && !shallowUV(out, size))) {
                if (extent > 13 * 16)
                    centerUV(sample.slot, out, size);
                precise(sample.slot, out, size);
            } else {
                packDepth(out, size);
                f.textured_depth_polygon({uint8_t(sample.slot)}, {out, size}, {.affine_uv = true});
            }
        }
        if (recording) {
            recording->finish();
            recording = nullptr;
        }
    }
    // Conservative cylinder for animated street actors. The top and
    // bottom planes also include the forward extent of the footprint.
    bool inFrame(Vec pos, float y, float radius, float halfHeight) const {
        V center = cam.transform({pos.x, y, pos.z});
        float far = center.z + radius * cam.cp + halfHeight * abs(cam.sp);
        return far >= nearPlane && abs(center.x) <= halfU * far + radius &&
               abs(center.y) <= halfV * far + halfHeight * cam.cp + radius * abs(cam.sp);
    }
#include "shadows.inc"
    using WalkerLod = harbour3d::JointLod<Material,12>;
    static constexpr WalkerLod walkersFar[] = {
        WalkerLod::bake(rig::dockerFarPoints,rig::dockerFarPolys),
        WalkerLod::bake(rig::localFarPoints,rig::localFarPolys),
        WalkerLod::bake(rig::clerkFarPoints,rig::clerkFarPolys),
        WalkerLod::bake(rig::vendorFarPoints,rig::vendorFarPolys),
        WalkerLod::bake(rig::pedestrianFarPoints,rig::pedestrianFarPolys)
    };
    static_assert([]{ for (auto &p:walkersFar) if (!p.complete()) return false; return true; }());
    void distantWalker(const Model &m, const rig::Pose &sk, int id) {
        static WalkerLod::Geometry proxy;
        constexpr int portraits[] = {1,0,2,0,3};
        int style = id % 5;
        walkersFar[style].pose(proxy,sk.parts,{m.ex,m.ez,m.eyeHeight},
            [](unsigned joint,float front,rig::Poly &face) {
                if (joint!=9) return;
                face.surface = front>.28f ? HEAD : HAIR;
                constexpr uint8_t uv[]{12,249,243,249,243,6,12,6};
                std::copy_n(uv,8,face.uv);
            });
        mesh(m,sk,proxy.points,proxy.faces,light(25,18),1,false,false,portraits[style]);
    }
    void person(const Actor &a, bool main, int id, const Rider *rider = nullptr, float service = 0,
                int post = -1, bool ambient = false) {
        const bool resident = post >= 0;
        // Staff stand several metres behind their doorway. Their visibility
        // is bounded by the portal and must extend to the opposite pavement.
        const float personRange = post >= int(std::size(cast)) ? 27.f : resident ? 20.f : 16.f;
        // A shopkeeper or an actor waiting at a story post retains their
        // original clothing, face and rig even when a car crosses the shot.
        if (!cam.visible(a.pos.x, a.pos.z, 1, main ? 32 : !resident && view.viewport.round ? 13 : personRange+1) ||
            (!main && !rider && streetHidden(a.pos, 1.05f)))
            return;
        float dist = cam.distance(a.pos);
        if ((dist < .8f && !w.story.showing) || (!main && dist > personRange))
            return;
        if (!main && dist > 9.f && indoors(a.pos) != indoors(w.player.pos))
            return;
        Model m(*this, a);
        rig::Pose sk;
        auto &film = view.film;
        bool staged = film.playing() || w.story.showing;
        if (!main && !staged && !rider && !inFrame(a.pos, m.base + .96f, 1.12f, 1.28f))
            return;
        float crouch = main && !staged ? std::max(view.crouch, w.compression()) : 0;
        if (main && !staged && w.inCase() && w.trail.phase == World::Sneak && !w.bike.riding)
            crouch = std::max(crouch, .43f * (1 - detail::easeRange(.96f, 1.36f, a.stride)));
        if (w.story.showing) {
            Stage st(w);
            m.base = st.ground;
            if (w.story.node == shift::Cabin || w.story.node == shift::Light)
                crouch = .29f * (1 - detail::easeRange(.28f, .52f, st.t)) +
                         .65f * detail::easeRange(.43f, .595f, st.t) * (1 - st.pickup());
            if (st.rescue()) {
                bool below = performer == st.right;
                if (below)
                    m.base += st.climbY();
                crouch = below && st.clearHatch() ? 0 : (below ? .31f : 1.13f) * (1 - st.pull());
            }
            m.eyeHeight = cam.eye.y - m.base;
        }
        float punch = main && !staged         ? w.strike
                      : &a == &w.trail.runner ? std::min(.47f, w.trail.windup)
                                              : 0;
        sk.walk(a, view.elapsed, crouch, punch, w.punches % 2, rider, w.model == CarType::Shuttle);
        if (!staged && service > 0) {
            float phase = 1.f-service;
            float nod = std::sin(pi * phase);
            sk.converse(view.elapsed,phase,true,false);
            sk.grip(1, .83f*nod, .16f+1.46f*nod, -.18f*nod);
            V neck{0,0,1.52f};
            sk.parts[9].attach(neck,sk.parts[0].apply(neck),-.22f*nod);
        }
        if (rider) {
            float z = terrain(a.pos.x, a.pos.z);
            m.eyeHeight += m.base - z;
            m.base = z;
        }
        float lift = main && !staged ? w.lift : 0;
        if (w.sailing && main) {
            m.base=.16f;
            m.eyeHeight=cam.eye.y-.16f;
        }
        if (film.restoring()) {
            float reach = film.flick();
            sk.grip(1, .24f + 1.13f * reach, 1.54f - 1.21f * reach, -.16f * reach);
            sk.parts[9].attach({0, 0, 1.52f}, sk.parts[0].apply({0, 0, 1.52f}), .17f * reach);
        } else if (w.story.showing) {
            act(m, sk, Stage(w), performer);
        } else if (staged) {
            auto speaker = film.current().speaker;
            bool speaking = main ? speaker == Yuan : speaker != Yuan && speaker != Dispatch;
            float t = film.fraction();
            bool detailShot = film.current().shot == Detail;
            if (a.stride < .08f && film.time >= 0)
                sk.converse(film.time, t, speaking, detailShot);
            // On the news of the shut-down, both glance towards the quay.
            if (film.line == 2 || film.line == 4 || film.line == 9) {
                float glance = std::sin(pi * t);
                V neck{0, 0, 1.52f};
                sk.parts[9].attach(neck, sk.parts[0].apply(neck), .035f * glance,
                                   (main ? 1.f : -1.f) * glance *
                                       (film.line == 9 ? .57f : film.line == 2 && !main ? .19f : .32f));
            }
            auto prop = [&](V grip, float pitch, float yaw, auto &points, auto &polys) {
                rig::Pose held;
                held.parts[0].attach({}, grip, pitch, yaw);
                mesh(m, held, points, polys, light(28, 19), 1);
            };
            if (!main && film.line <= 5) {
                auto cup = sk.grip(0, .21f, 1.58f, .15f);
                cup.x += .046f;
                cup.z += .046f;
                prop(cup, 0, 0, rig::teaPoints, rig::teaPolys);
            }
            if (film.exchange()) {
                float reach = film.reach();
                int hand = (main == (film.line == sceneId::PierFile + 2)) ? 1 : 0;
                auto palm =
                    sk.grip(hand, .21f + 1.09f * reach, 1.1f + .26f * reach, hand ? -.08f : .08f);
                bool give = film.line == 5 ? !main : main;
                if (give == (t < .5f)) {
                    palm.z += .064f;
                    if (film.line == 5)
                        prop(palm, 1.04f, .38f, rig::stubPoints, rig::stubPolys);
                    else
                        prop(palm, .31f, .18f, rig::logbookPoints, rig::logbookPolys);
                }
            } else if (main && detailShot) {
                float beat = std::sin(pi * t);
                auto palm = sk.grip(1, .39f + .18f * beat, 1.74f + .23f * beat, -.35f);
                palm.x -= .058f;
                palm.z += .058f;
                if (w.talk == Conversation::Tape || w.talk == Conversation::Frequency ||
                    w.talk == Conversation::DispatchCall ||
                    (w.talk == Conversation::Meter && film.line >= sceneId::ColdStore + 2)) {
                    prop(palm, .32f, -.18f, rig::recorderPoints, rig::recorderPolys);
                    sk.grip(0, .44f + .33f * beat, 1.89f + .36f * beat, .55f);
                } else if (w.talk == Conversation::Ledger || w.talk == Conversation::Handover ||
                           w.talk == Conversation::Epilogue || w.talk == Conversation::Decision) {
                    prop(palm, .42f, -.1f, rig::logbookPoints, rig::logbookPolys);
                }
            }
        }
        if (main) {
            m.base += lift;
            m.eyeHeight -= lift;
            if (!staged)
                sk.activity(w);
            rig::RoadPose slope;
            if (!staged && view.saddle > 0) {
                rig::Pose pedalling;
                pedalling.cycle(w.bike);
                sk.blendTo(pedalling, detail::easeRange(0, 1, view.saddle));
                if (w.bike.riding) {
                    slope = rig::RoadPose(w);
                    m.slope = &slope;
                    m.base = slope.base;
                    m.eyeHeight = cam.eye.y - m.base;
                }
            }
            if (view.graphics.shadows == ShadowMode::Full &&
                w.move!=Move::RoofLadder && w.move!=Move::RoofDrop && !w.sailing && !highStreetSteps(a.pos) && !companionway(a.pos) &&
                (staged || (w.move != Move::Swim && w.move != Move::Dive && w.move != Move::Ladder)))
                castPerson(m,sk);
            static harbour3d::MeshLod playerLod;
            // A wall can retract the boom almost vertically. Measure the
            // depth to the torso so a high camera does not briefly promote
            // hundreds of unseen faces just before reaching first person.
            bool reduced = staged ? dist >= (w.story.showing && Stage(w).inCab() ? 2.35f :
                                             view.scale == 1 ? 2.9f : 3.46f)
                                  : playerLod.far(sq(dist)+sq(m.eyeHeight-.85f), sq(1.90f), 1.18f);
            // Stay on the same clothed walking rig throughout the dolly.
            // Tong is the foreground speaker and keeps her portrait rig.
            if (film.cafe())
                reduced = true;
            if (reduced)
                mesh(m, sk, rig::courierLowPoints, rig::courierLowPolys, light(25, 19),
                     w.changedCoat ? 1 : 0);
            else
                mesh(m, sk, rig::courierPoints, rig::courierPolys, light(25, 19), w.changedCoat ? 1 : 0);
            return;
        }
        if (view.graphics.shadows != ShadowMode::Off && !staged && dist<12 && numPeople<int(std::size(pedestrians)) && (!rider || rider->phase<.62f)) {
            auto &p=pedestrians[numPeople++];
            p.root=a.pos;
            if (view.graphics.shadows == ShadowMode::Full) for (int i=0;i<2;++i) {
                V v=sk.parts[5+i].apply({i ? .105f : -.105f,.045f,.015f});
                V q=m.p(v.x,0,v.y);
                p.feet[i]={q.x,q.z};
            }
        }
        if (ambient) {
            static harbour3d::MeshLod lod[crowd];
            const float cut = clamp(lodFocal * (1.78f / (crowded ? 65.f : 34.f)),
                                    crowded ? 4.5f : 8.f, crowded ? 6.2f : 12.5f);
            if (lod[id].far(dist,cut,.54f)) {
                distantWalker(m,sk,id);
                return;
            }
        }
        // Leave room for the street, ground shadows and interface when several
        // people crowd the lens. Never demote a speaking actor in a close shot.
        static harbour3d::MeshLod posts[std::size(cast)+std::size(detail::shops)];
        const bool low = resident
            ? posts[post].far(dist,clamp(lodFocal*.023f,4.f,5.45f),.44f)
            : !(rider && rider->phase > 0 && dist < 10) &&
              ((!staged && (f.bytes_used() > 13500u || (dense && dist > 5.2f))) ||
               dist > (view.viewport.round && !staged ? 3.6f : view.scale==1 && !staged ? 4.8f : 7.1f));
        if (low) {
            // Never use a generic male commuter to stand in for a named
            // contact. Each street outfit has its own Blender silhouette.
            if ((staged || streetRole) && !film.cafe())
                mesh(m,sk,rig::distantPoints,rig::distantPolys,light(25,18),1+id%5);
            else switch (id%5) {
            case 0: mesh(m,sk,rig::dockerFarPoints,rig::dockerFarPolys,light(26,18),1); break;
            case 1: mesh(m,sk,rig::localFarPoints,rig::localFarPolys,light(26,18),1); break;
            case 2: mesh(m,sk,rig::clerkFarPoints,rig::clerkFarPolys,light(25,17),1); break;
            case 3: mesh(m,sk,rig::vendorFarPoints,rig::vendorFarPolys,light(25,18),1); break;
            default: mesh(m,sk,rig::pedestrianFarPoints,rig::pedestrianFarPolys,light(25,17),1);
            }
            return;
        }
        if ((w.story.showing || streetRole) && id == 5) {
            mesh(m, sk, rig::fungPoints, rig::fungPolys, light(25, 19), 1);
            return;
        }
        if ((w.story.showing || streetRole) && id == 6) {
            mesh(m, sk, rig::waiPoints, rig::waiPolys, light(25, 19), 1);
            return;
        }
        if (w.story.showing && performer == shift::rWing && w.story.node == shift::Visit) {
            mesh(m, sk, {rig::dockerPoints, rig::dockerBodyPoints},
                 {rig::dockerPolys, rig::dockerBodyPolys}, light(26, 18), 1);
            return;
        }
        if (w.story.showing && id == 2 && performer != shift::rBing &&
            w.story.node != shift::Stretcher) {
            mesh(m, sk, {rig::clerkPoints, rig::clerkBodyPoints},
                 {rig::clerkPolys, rig::clerkBodyPolys}, light(25, 17), 1);
            return;
        }
        switch (id % 5) {
        case 0: mesh(m, sk, rig::dockerPoints, rig::dockerPolys, light(26, 18), 1); break;
        case 1: mesh(m, sk, rig::localPoints, rig::localPolys, light(26, 18), 1); break;
        case 2: mesh(m, sk, rig::clerkPoints, rig::clerkPolys, light(25, 17), 1); break;
        case 3: mesh(m, sk, rig::vendorPoints, rig::vendorPolys, light(25, 18), 1); break;
        default: mesh(m, sk, rig::pedestrianPoints, rig::pedestrianPolys, light(25, 17), 1);
        }
    }
    void cabin(const Actor &car, CarType type, bool inside, float slide, float steer, float speed) {
        Model m(*this, car);
        CabFit cab(type);
        rig::RoadPose road(car);
        m.slope = &road;
        m.base = road.base;
        auto eye = road.inverse({m.ex, m.ez, cam.eye.y - road.base});
        m.ex = eye.x;
        m.ez = eye.y;
        m.eyeHeight = eye.z;
        rig::Pose trim;
        for (int i = 0; i <= 3; ++i) {
            auto &part = trim.parts[i];
            V pivot{};
            float angle = 0;
            if (i == 1) {
                pivot = {.392f, .454f, .93f};
                angle = -steer * 3.8f;
            } else if (i == 3) {
                pivot = {.519f, .738f, .9975f};
                angle = 1.96f - clamp(abs(speed) * 3.6f / 120.f, 0.f, 1.f) * 3.92f;
            }
            part.cr = std::cos(angle);
            part.sr = std::sin(angle);
            part.attach(pivot, {pivot.x, pivot.y + cab.forward + (i == 2 ? slide : 0),
                                pivot.z + cab.lift}, 0);
        }
        mesh(m, trim, rig::driverCabPoints, rig::driverCabPolys, light(27, 21), 1, false, true);
        if (inside) {
            for (int i=0;i<2;++i) {
                auto &door=trim.parts[5+i];
                float side=i?1.f:-1.f;
                float angle=w.story.showing ? Stage(w).door() : w.rider().door;
                V hinge{side*.842f,.72f,.72f};
                door.attach(hinge,{hinge.x,hinge.y+cab.forward,hinge.z+cab.lift},0,
                            side*angle>0 ? -angle : 0);
            }
            if (cab.tall)
                mesh(m, trim, rig::busLinerPoints, rig::busLinerPolys, light(26, 16), 1, false, true);
            else
                mesh(m, trim, rig::carLinerPoints, rig::carLinerPolys, light(26, 16), 1, false, true);
        }
    }
    bool streetRole = false, crowded = false;
    unsigned visibleCars = 0;
    float activeDoor = 0;
    // Record the deformed lamp anchors with the body. Blend only after
    // buildings and traffic have written depth, before the edge resolve.
    V rearLens[2]{};
    float tailPower=0;
    static V crushEnd(V v,const Actor &a) {
        float crush=(v.y>0 ? a.frontDamage : a.rearDamage)*
                    clamp((abs(v.y)-1.47f)*1.83f,0.f,1.f);
        v.y-=std::copysign(.31f*crush,v.y);
        v.z+=crush*(.13f-.23f*abs(v.x)+.073f*std::sin(v.x*10));
        v.x*=1.f-.047f*crush;
        return v;
    }
    void vehicle(const Actor &a, int id) {
        if (!cam.visible(a.pos.x, a.pos.z, 2.7f, w.sailing ? 20 : 45) || (id && streetHidden(a.pos, 3.35f)))
            return;
        const float distance = cam.distance(a.pos);
        // Keep a distant car's silhouette through small changes of clipping
        // cost. A close pass still wins over background traffic.
        static harbour3d::DetailBudget traffic[fleetCount];
        if (id && distance>9.f && !traffic[id-1].fits(
                25000u-std::min<unsigned>(25000u,f.bytes_used()),1650,1200))
            return;
        Model m(*this, a);
        if (id && !inFrame(a.pos, m.base + 1.1f, 3.4f, 2.4f))
            return;
        rig::RoadPose road;
        if ((a.pos.x >= 26.f && a.pos.x <= 38.f) || (a.pos.z >= -115.f && a.pos.z <= -54.f)) {
            road = rig::RoadPose(a);
            m.slope = &road;
            m.base = road.base;
            auto local = road.inverse({m.ex, m.ez, cam.eye.y - road.base});
            m.ex = local.x;
            m.ez = local.y;
            m.eyeHeight = local.z;
        }
        rig::Pose chassis;
        chassis.car(w, a, !id, id ? 0 : view.pitch, id ? 0 : view.roll, id ? 0 : activeDoor);
        CarType type = id ? w.fleet[id - 1] : w.model;
        if (!id && w.driving && !a.fire && !a.wreck && m.ez < -1.4f && !view.driverView(w)) {
            const auto dims=detail::bodySize(type);
            const float face=detail::easeRange(.02f,.39f,(-m.ez-dims.rear)/std::max(distance,.1f));
            const float run=w.lightsOn() ? (.30f-.16f*sun)*(1-detail::easeRange(.30f,.83f,a.rearDamage)) : 0.f;
            tailPower=face*std::max(run,w.stopLamp.emission(a.rearDamage));
            if (tailPower>.035f) {
                constexpr float lensHeight[]{.605f,.595f,.655f,.649f,.56f,.605f,.68f,.55f};
                static_assert(std::size(lensHeight)==carTypes);
                for (int i=0;i<2;++i) {
                    V q=chassis.parts[0].apply({i ? .575f : -.575f,-dims.rear-.024f,lensHeight[int(type)]});
                    if (a.rearDamage>0) q=crushEnd(q,a);
                    if (m.slope) q=m.slope->body.rotate(q);
                    rearLens[i]=cam.transform(m.p(q.x,m.base+q.z,q.y));
                }
            }
        }
        if (distance < 23.5f) visibleCars |= 1u<<id;
        const float detailed = id ? (view.viewport.round ? 6.f
                                     : view.scale == 1   ? 9.f
                                                         : 12.f)
                                  : (view.scale == 1 ? 14.f : 18.f);
        struct MeshPair {
            std::span<const rig::Point> points;
            std::span<const rig::Poly> faces;
            std::span<const rig::Point> lowPoints;
            std::span<const rig::Poly> lowFaces;
        };
        static constexpr MeshPair vehicles[] = {
            {rig::coupePoints, rig::coupePolys, rig::sedanPoints, rig::sedanPolys},
            {rig::taxiPoints, rig::taxiPolys, rig::taxiFarPoints, rig::taxiFarPolys},
            {rig::vanPoints, rig::vanPolys, rig::vanFarPoints, rig::vanFarPolys},
            {rig::pickupPoints, rig::pickupPolys, rig::pickupFarPoints, rig::pickupFarPolys},
            {rig::hatchPoints, rig::hatchPolys, rig::hatchFarPoints, rig::hatchFarPolys},
            {rig::wagonPoints, rig::wagonPolys, rig::wagonFarPoints, rig::wagonFarPolys},
            {rig::shuttlePoints, rig::shuttlePolys, rig::shuttleFarPoints, rig::shuttleFarPolys},
            {rig::lorryPoints, rig::lorryPolys, rig::lorryFarPoints, rig::lorryFarPolys},
        };
        static_assert(std::size(vehicles) == carTypes);
        const auto &car = vehicles[int(type)];
        // Keep the same silhouette and wheel pivots on both sides of the
        // transition. Only the active car needs door and mirror animation.
        // A parked car shares the street's command budget with the shopfronts.
        // Keep the extra trim for close-ups, entry/exit, driving and story shots.
        const bool parked = !id && !w.driving && !activeDoor && !view.transit &&
                            !view.film.playing() && !w.story.showing;
        // A passing pedestrian changes the command count, not the apparent
        // size of the parked car. Keep its intermediate mesh across the road.
        const float change = id ? std::min(detailed, std::max(5.f, lodFocal / (dense ? 27.f : 20.f)))
                                : parked ? clamp(lodFocal * .061f, 10.f, 16.f) : detailed;
        const bool far = lowDetail[id].far(distance, change, .85f);
        static harbour3d::MeshLod parkedDetail;
        if (far || (id && f.bytes_used() > 14300u && distance > 5.f)) {
            mesh(m, chassis, car.lowPoints, car.lowFaces, light(23, 16), id, true);
        } else if (parked && type == CarType::Coupe && parkedDetail.far(distance, 2.42f, .24f)) {
            mesh(m, chassis, rig::parkedCoupePoints, rig::parkedCoupePolys, light(23, 15), 0, true);
        } else if (type == CarType::Coupe && activeDoor == 0 &&
                   distance > (view.scale == 1 ? 3.4f : 4.1f)) {
            mesh(m, chassis, rig::coupeLowPoints, rig::coupeLowPolys, light(23, 15), id, true);
        } else {
            mesh(m, chassis, car.points, car.faces,
                 light(type == CarType::Pickup ? 27
                       : type == CarType::Taxi ? 24
                                               : 23,
                       17),
                 id, true);
        }
    }
    inline static harbour3d::MeshLod lowDetail[fleetCount + 1]{};
    // Occlusion intervals in horizontal camera space. A bin is covered only
    // when a solid wall crosses its entire width. Never cull roofs this way.
    static constexpr int bins = 32;
    float wallDepth[bins], streetDepth[bins];
    bool hasStreet = false;
    void blockers() {
        // Pitch does not change a vertical wall's horizontal angular span.
        static struct {
            float x, z, s, c;
            float walls[bins], street[bins];
            bool valid;
        } last{};
        hasStreet = true;
        if (last.valid && last.x == cam.eye.x && last.z == cam.eye.z &&
            last.s == cam.s && last.c == cam.c) {
            std::copy_n(last.walls, bins, wallDepth);
            std::copy_n(last.street, bins, streetDepth);
            return;
        }
        std::fill_n(wallDepth, bins, 200.f);
        std::fill_n(streetDepth, bins, 200.f);
        auto blockView = [&](const auto &b, bool tall = false) {
            auto span = [&](float x1, float z1, float x2, float z2) {
                float dx = x1 - cam.eye.x, dz = z1 - cam.eye.z, dx2 = x2 - cam.eye.x,
                      dz2 = z2 - cam.eye.z;
                float d = dx * cam.s + dz * cam.c, e = dx2 * cam.s + dz2 * cam.c;
                if (d <= 0 || e <= 0)
                    return;
                float a = (dx * cam.c - dz * cam.s) / d, b = (dx2 * cam.c - dz2 * cam.s) / e;
                if (a > b)
                    std::swap(a, b);
                int start = clamp(int(std::ceil(16 + 16 * a)), 0, bins),
                    end = clamp(int(16 + 16 * b), 0, bins);
                float farEdge = std::max(d, e) + .16f;
                for (int i = start; i < end; i++) {
                    wallDepth[i] = std::min(wallDepth[i], farEdge);
                    if (tall)
                        streetDepth[i] = std::min(streetDepth[i], farEdge);
                }
            };
            if (cam.eye.z < b.z0)
                span(b.x0, b.z0, b.x1, b.z0);
            if (cam.eye.z > b.z1)
                span(b.x1, b.z1, b.x0, b.z1);
            if (cam.eye.x < b.x0)
                span(b.x0, b.z1, b.x0, b.z0);
            if (cam.eye.x > b.x1)
                span(b.x1, b.z0, b.x1, b.z1);
        };
        if (abs(cam.eye.x) < 130)
            for (const auto &b : blocks)
                detail::buildingWalls(b, [&](detail::Bounds wall) {
                    blockView(wall, b.h >= 4.1f && b.x1 <= 28 && b.z0 >= -56.25f);
                });
        if (abs(cam.eye.x) > 34)
            for (const auto &b : extensions)
                blockView(b);
        if (cam.eye.z < -30)
            for (const auto &b : detail::southLots)
                blockView(b);
        last.x = cam.eye.x;
        last.z = cam.eye.z;
        last.s = cam.s;
        last.c = cam.c;
        last.valid = true;
        std::copy_n(wallDepth, bins, last.walls);
        std::copy_n(streetDepth, bins, last.street);
    }
    // Reject a traffic or pedestrian mesh only if its entire bounding box
    // is behind solid buildings. Elevated streets, interiors and set pieces
    // can look over the roofs; leave those to the per-pixel depth buffer.
    bool streetHidden(Vec pos, float radius, float top = 3.8f) const {
        if (!hasStreet || cam.eye.y > 3.8f || cam.eye.y < .1f || pos.x + radius > 28 ||
            pos.z - radius < -56.25f || pos.z + radius > 56 || indoors(pos) >= 0)
            return false;
        float x = pos.x - cam.eye.x, z = pos.z - cam.eye.z;
        float d = x * cam.s + z * cam.c, lateral = x * cam.c - z * cam.s;
        if (d < radius + .5f || abs(lateral) + radius >= d - radius)
            return false;
        float left = (lateral - radius) / (d + (lateral > radius ? radius : -radius));
        float right = (lateral + radius) / (d + (lateral < -radius ? radius : -radius));
        int lo = clamp(int(16 + 16 * left), 0, bins - 1);
        int hi = clamp(int(16 + 16 * right), 0, bins - 1);
        // Only solid walls >= 4.1 m write these bins. The highest ray to
        // the box must also pass below that wall, with a safety margin.
        float limit = d - radius;
        if (top > 3.95f)
            limit *= (3.95f - cam.eye.y) / (top - cam.eye.y);
        for (int i = lo; i <= hi; ++i)
            if (streetDepth[i] >= limit)
                return false;
        return true;
    }
    bool hidden(Screen *const *points, int count) {
        float lo = 1e6f, hi = -1e6f, d = 180;
        for (int i = 0; i < count; ++i) {
            // The transform already computed horizontal camera coordinates.
            // Undo only the pitch, avoiding a second world transform per face.
            const auto &p = points[i]->v;
            float dist = p.z * cam.cp - p.y * cam.sp;
            if (dist < .25f)
                return false;
            float r = p.x / dist;
            lo = std::min(lo, r);
            hi = std::max(hi, r);
            d = std::min(d, dist);
        }
        // Occluder bins cover slopes [-1,1]. Peripheral rays on wide
        // panels can legitimately be visible beyond that interval.
        if (lo < -1 || hi > 1)
            return false;
        int i = clamp(int(16 + 16 * lo), 0, bins), last = clamp(int(16 + 16 * hi), -1, bins - 1);
        for (; i <= last; i++)
            if (wallDepth[i] >= d)
                return false;
        return true;
    }
    Sampling surfaceTexture(Material t, Screen **refs, const Corner *attr, int count, int faceId, bool floorChart) const {
        static harbour3d::TextureLod<districtFaceCount> filtering;
        float low = refs[0]->v.z, high = low;
        bool wrap = false;
        const int maxU = tileSize(t) * 16, maxV = t == PANEL ? 96 * 16 : maxU;
        for (int k = 0; k < count; ++k) {
            float z = refs[k]->v.z;
            low = std::min(low, z);
            high = std::max(high, z);
            wrap |= attr[k].u < 0 || attr[k].v < 0 || attr[k].u > maxU || attr[k].v > maxV;
        }
        float z = std::max(nearPlane, low) * .70f + high * .30f;
        // Repetitive window bars and deck seams alias earlier than lettering.
        bool fine = t == WIND || t == HULL || t == QUARTER || t == FRONTAGE || t == WHARF || t == STONE;
        if (t==PANEL && !wrap && count==4) {
            const int id = clamp(attr[0].u/1024,0,2) + 3*clamp(attr[0].v/384,0,3);
            const bool cafe = id == Fascia::iceHouse;
            const int size = filtering.printSize(faceId,refs[0]->v,refs[1]->v,refs[3]->v,
                                                 focal,cafe ? 4.6f : 3.2f);
            if (!size) return Sampling::select(t,1,false);
            if (cafe && (size==2 || (size==1 && view.scale==1)))
                return {NOTICE,id,int(size==1),0,Sampling::closeSign};
            if (size==1) return Sampling::original(t);
            return {Fascia::close(id).page,id,0,0,Sampling::closeSign};
        }
        int level = filtering.select(faceId, refs[0]->v, refs[1]->v, refs[count-1]->v,
                                     attr, count-1, z, focal, faceId >= 0 && fine ? 1.52f : 1.f);
        if (t==NEON && !wrap) {
            auto s = Sampling::select(t,level,false);
            if (abs(attr[0].u-attr[1].u)<=32*16 && abs(attr[0].v-attr[count-1].v)<=64*16)
                s.cell=Sampling::blade;
            else if (!level)
                s.cell=128;
            return s;
        }
        if (floorChart)
            return Sampling::shop(t, attr[0].u, level);
        return Sampling::select(t, level, wrap);
    }
    void wall(Wire *out, int count, int w, int h, bool decal, Screen **refs, const Corner *attr,
              bool quad, Sampling sample, bool windowBay) {
        int farthest = 0;
        for (int i = 0; i < count; i++)
            farthest = std::max(farthest, int(out[i].depth_q8));
        // Give an attached layer a two-unit lead in reciprocal depth.
        // Use a common scale on all pieces so the bias cannot bend the UVs.
        int bias = decal ? std::min(410, (farthest + 31) / 32) : 0;
        auto emit = [&](Wire *points, int n) {
            for (int k = 0; k < n; ++k) {
                auto &p = points[k];
                p.depth_q8 -= (p.depth_q8 * bias + 8192) >> 14;
            }
            if (windowBay && sample.cell == 64) {
                // A clipped window still spans a fraction of the original bay.
                // Clamp-only mapping stretches that fraction as it crosses the screen edge.
                const int span = (1024 >> sample.shift) - 20;
                for (int k = 0; k < n; ++k) {
                    auto inset = [&](int q) { return 10 + (std::clamp(q, 0, 1024) * span + 512) / 1024; };
                    points[k].u_q4 = sample.x * 16 + inset(points[k].u_q4);
                    points[k].v_q4 = sample.y * 16 + inset(points[k].v_q4);
                }
            } else
                sample.apply(points, n);
            centerUV(sample.slot, points, n);
            precise(sample.slot, points, n);
        };
        if (windowBay && quad && sample.cell == 64) {
            WallProjection plane(refs[0]->v, refs[1]->v, refs[3]->v, attr, width, height, focal);
            plane.pixelScale = detailScale;
            for (int k = 0; k < count; ++k)
                plane.sample(out[k]);
            if (sample.shift == 2 && splitFits(0,41599)) {
                plane.maxSpan = 14;
                plane.draw(out, count, 2, emit);
                return;
            }
        }
        w /= detailScale;
        h /= detailScale;
        if (!quad || std::max(w, h) < 40 * 16 || w * h < (view.scale == 1 ? 850 : 2450) * 256 ||
            std::min(w, h) < 11 * 16) {
            emit(out, count);
            return;
        }
        // Trapezoids (e.g. the crane braces) keep their authored triangle UVs.
        auto delta = WallProjection::diff(WallProjection::diff(refs[1]->v, refs[0]->v),
                                          WallProjection::diff(refs[2]->v, refs[3]->v));
        if (WallProjection::dot(delta, delta) > .0001f) {
            emit(out, count);
            return;
        }
        int levels = WallProjection::levels;
        // Reserve a full fan for both sides of each possible cut before
        // submitting a foreground polygon. Never drop just half a wall.
        while (levels && !splitFits(60 * (count - 2 + 2 * ((1 << levels) - 1)),44500))
            --levels;
        WallProjection plane(refs[0]->v, refs[1]->v, refs[3]->v, attr, width, height, focal);
        plane.pixelScale = detailScale;
        plane.draw(out, count, levels, emit);
    }
    // Large silhouettes have their own visibility range. Keep all three
    // palette bands aligned at the horizon, including moving vehicles.
    int farLimit() const { return view.scale == 1 ? 99 : districtHorizon; }
    int fogLevel(int depth, int start, int end) const {
        if (w.story.weather() >= 2) {
            start = std::max(4, start - 6);
            end = std::max(start + 5, end * (w.story.weather() == 3 ? 55 : 76) / 100);
        }
        const int span = 256 * (end - start);
        constexpr int last = mist::steps-1;
        return std::clamp(((depth - start * 256) * last + span / 2) / span, 0, last);
    }
    void skylineBlock(const DistrictLod &b) {
        const float x = b.x0 * .005f, X = b.x1 * .005f, z = b.z0 * .005f, Z = b.z1 * .005f;
        const float low = b.y0 * .005f, high = b.y1 * .005f;
        auto side = [&](float a, float c, float e, float g, int band) {
            float u = std::max(64.f, 8.f * (abs(a - e) + abs(c - g)));
            float v = std::max(64.f, 11.f * (high - low));
            MeshVertex m[] = {{cam.transform({a, high, c}), 0, 0, 24},
                              {cam.transform({e, high, g}), u, 0, 24},
                              {cam.transform({e, low, g}), u, v, 24},
                              {cam.transform({a, low, c}), 0, v, 24}};
            Wire out[10];
            auto n = project.project_polygon(m, out).value_or(0);
            if (n < 3)
                return;
            int nearZ = 65535;
            for (size_t i = 0; i < n; i++) {
                nearZ = std::min(nearZ, int(out[i].depth_q8));
                out[i].light = band + fogLevel(out[i].depth_q8, 18, farLimit());
            }
            if (nearZ < farLimit() * 256) {
                auto sample = Sampling::select(b.material, 2, true);
                sample.apply(out, n);
                centerUV(sample.slot, out, n);
                precise(sample.slot, out, n);
            }
        };
        if (cam.eye.z < z)
            side(x, z, X, z, sun > .6f ? mist::sun : mist::shadow);
        else if (cam.eye.z > Z)
            side(X, Z, x, Z, sun > .6f ? mist::mid : mist::shadow);
        if (cam.eye.x < x)
            side(x, Z, x, z, sun > .6f ? mist::mid : mist::shadow);
        else if (cam.eye.x > X)
            side(X, z, X, Z, sun > .6f ? mist::sun : mist::shadow);
    }
    // One outdoor exposure per frame. The same sample on a long road quad
    // and on a junction's small triangles must land on the same palette row.
    // Never interpolate a light index through the panorama or another ramp.
    const int pavementBase = mist::pavement(int(sun * 16 + .5f));
    static constexpr int pavementJoin = 13;
    void pavementLight(Wire *points, size_t size, bool distant) const {
        for (size_t j = 0; j < size; ++j) {
            auto &p = points[j];
            const int z = p.depth_q8;
            if (distant) {
                p.light = mist::road + fogLevel(z, view.scale == 1 ? 15 : 19, view.scale == 1 ? 57 : 68);
            } else {
                // Keep pools of local light and the baked sun close up.
                // Over the last eight metres blend to the unfogged road row.
                const int fade = std::clamp((z - (pavementJoin - 8) * 256) >> 3, 0, 256);
                p.light = (p.light * (256 - fade) + pavementBase * fade + 128) >> 8;
            }
        }
    }
    enum class StreetLayer { Distant, Underlay, Shop };
    // All layers share the same cuts, including fully covered cells.
    // Otherwise a long edge can round away from two short neighbours.
    // Follow the Blender lane and grade breaks, halving long UV spans.
    void streetBase(const DistrictBounds &b, StreetLayer layer) {
        const float x=b.x0*.005f, X=b.x1*.005f, z=b.z0*.005f, Z=b.z1*.005f;
        const float u0=std::fmod(x*20.48f,64.f), v0=-std::fmod(Z*20.48f,64.f);
        float a=x;
        for (float e : {-19.95f,-12.25f,22.9f,28.f,31.1f,36.f,X}) {
            e=std::min(e,X);
            if (e<=a) continue;
            float c=z;
            for (float g : {-112.5f,-87.5f,-75.f,-56.25f,-37.5f,-12.5f,12.5f,37.5f,Z}) {
                g=std::min(g,Z);
                if (g<=c) continue;
                auto corner=[&](float u,float v) {
                    return MeshVertex{cam.transform({u,terrain(u,v)-(layer==StreetLayer::Shop ? .085f : 0.f),v}),
                                      (u-x)*20.48f+u0,(Z-v)*20.48f+v0,22};
                };
                MeshVertex m[]={corner(a,g),corner(e,g),corner(e,c),corner(a,c)};
                Wire out[10];
                auto n=project.project_polygon(m,out).value_or(0);
                if (n>=3) {
                    pavementLight(out,n,true);
                    // Bias the depth after projection. Lowering the actual
                    // road bed would leave a gap along the next tile.
                    if (layer == StreetLayer::Underlay)
                        for (size_t k=0;k<n;++k)
                            out[k].depth_q8 += std::max(2, out[k].depth_q8 >> 5);
                    // Reuse the same mip and global UV phase across the join.
                    const bool asphalt = (a < -12.25f && e > -19.95f && c < 47 && g > -48) ||
                                         (a < 31.1f && e > 22.9f && c < 45 && g > -68);
                    auto sample = Sampling::select(asphalt ? ASPHALT : ROAD, 1, true);
                    sample.apply(out,n);
                    centerUV(sample.slot,out,n);
                    // The two shop guards are flat. Even a subpixel gap in a
                    // street can expose asphalt, so keep its UVs precise.
                    bool span = layer == StreetLayer::Shop && harbour3d::fitsPerspectiveSpan(out,n);
                    precise(sample.slot,out,n,{.painter=span,.lit_palette=true});
                }
                c=g;
            }
            a=e;
        }
    }
    void streetSeams() {
        // Shop floors and the exterior pavement were baked independently.
        // Back their shared boundary with the street subgrade. Its lowered
        // elevation never competes with either finished surface, including
        // at an oblique angle. Submit last to reject covered pixels early.
        if (f.bytes_used()+224>44400 || cam.eye.y<=0) return;
        // The street cell already has a continuous backing. Limit the
        // lower seam guard to the transition between each shop and pavement.
        constexpr auto west=detail::shops[0],east=detail::shops[1];
        constexpr int row=int(west.door0/25.f)*25;
        static_assert(int(east.door0/25.f)*25==row);
        if (cam.eye.z<row-3 || cam.eye.z>row+28 || cam.eye.x<west.back-3 || cam.eye.x>east.back+3)
            return;
        for (const auto &s:detail::shops) {
            const auto &block=blocks[s.block];
            const float lo=std::min(s.back,s.front()-1.f);
            const float hi=std::max(s.back,s.front()+1.f);
            if (!cam.visible((lo+hi)*.5f,(block.z0+block.z1)*.5f,10.f,38.f)) continue;
            const DistrictBounds patch{int16_t(lo*200),0,int16_t((block.z0-.5f)*200),
                                       int16_t(hi*200),0,int16_t((block.z1+.5f)*200)};
            streetBase(patch, StreetLayer::Shop);
        }
    }
    void distantFerry() {
        auto side = [&](V a, V b, V c, V d, int x, int y, int span) {
            float u = x + .8f, v = y + .8f, U = x + span - .8f, V1 = y + 15.2f;
            MeshVertex m[] = {{cam.transform(a), u, v, 24},
                              {cam.transform(b), U, v, 24},
                              {cam.transform(c), U, V1, 24},
                              {cam.transform(d), u, V1, 24}};
            Wire out[10];
            auto count = project.project_polygon(m, out).value_or(0);
            if (count < 3)
                return;
            for (size_t k = 0; k < count; ++k)
                out[k].light = (sun > .6f ? mist::sun : mist::mid) + fogLevel(out[k].depth_q8, 18, farLimit());
            centerUV(farPage, out, count);
            precise(farPage, out, count);
        };
        for (int i = 0; i != 4; ++i) {
            const auto &band = ferryBands[i], &foot = ferryBands[i ? i : 4];
            float l = band.left * .005f, r = band.right * .005f;
            float a = foot.left * .005f, b = foot.right * .005f;
            float z = band.front * .005f, Z = band.back * .005f;
            float h = band.high * .005f, y = band.low * .005f;
            bool stack = i == 3;
            int u = stack ? 80 : i ? 0 : 128, v = stack ? farDetailY : farRows;
            int span = stack ? 16 : i ? band.bays * 16 : 64;
            if (cam.eye.z < z)
                side({l, h, z}, {r, h, z}, {b, y, z}, {a, y, z}, u, v, span);
            else if (cam.eye.z > Z)
                side({r, h, Z}, {l, h, Z}, {a, y, Z}, {b, y, Z}, u, v, span);
            if (cam.eye.x < l)
                side({l, h, Z}, {l, h, z}, {a, y, z}, {a, y, Z}, u, v, i && !stack ? 32 : 16);
            else if (cam.eye.x > r)
                side({r, h, z}, {r, h, Z}, {b, y, Z}, {b, y, z}, u, v, i && !stack ? 32 : 16);
            // Join decks at their setbacks, even from a low viewing angle.
            if (i < 3)
                side({l, h, Z}, {r, h, Z}, {r, h, z}, {l, h, z}, 80, farDetailY + 16, 16);
        }
    }
    // Clip each shop to its doorway before submitting triangles. From
    // outside, project a corner onto the facade without dividing by depth.
    // Points on either side can straddle the aperture even on a grazing ray.
    struct DoorView : harbour3d::DoorPortal {
        DoorView(const detail::Shop &s, V eye)
            : DoorPortal(eye, s.side, s.front(), s.door0, s.door1, 0, 2.52f) {}
    };
    void city() {
        // Visibility is independent of shading. Water and live lights are
        // always evaluated at presentation time.
        const int room = (view.film.playing() || w.story.showing) ? indoors({cam.eye.x, cam.eye.z})
                                                                  : indoors(w.player.pos);
        const int stock = w.chapter >= 9 ? 8 : w.job == Generator ? 0 : 4;
        static struct {
            V eye{};
            float s = 0, c = 0, sp = 0, cp = 0;
            int scale = 0, room = -1, stage = 0, stock = 0, width = 0, height = 0;
            unsigned broken = 0, revision = 0, tileRevision = 0;
            bool night = false, round = false, film = false, inCar = false;
            bool lighting = true, reflections = true;
            float focal = 0;
            int16_t heads[15], next[std::size(districtGroups)];
            uint8_t proxies[std::size(districtLods)];
            uint16_t proxyDistance[std::size(districtLods)];
            uint8_t detail[std::size(districtGroups)];
            unsigned demand = 0;
            bool dense = false;
            int proxyCount = 0;
            bool ferry = false;
            uint8_t skipped[(districtFaceCount + 7) / 8]{};
            uint8_t tested[(districtFaceCount + 7) / 8]{};
        } prior;
        // A new texture page changes the final atlas binding only. Keep
        // the sorted visibility, portal and shared projection results.
        const bool rebound = prior.tileRevision != streetTiles.revision;
        prior.tileRevision = streetTiles.revision;
        const bool repeat = view.graphics.lighting == prior.lighting && view.graphics.reflections == prior.reflections &&
                            focal==prior.focal && (w.driving || view.transit>0)==prior.inCar &&
                            dense == prior.dense && prior.revision == district.revision &&
                            cam.eye.x == prior.eye.x && cam.eye.y == prior.eye.y &&
                            cam.eye.z == prior.eye.z && cam.s == prior.s && cam.c == prior.c &&
                            cam.sp == prior.sp && cam.cp == prior.cp && view.scale == prior.scale &&
                            width == prior.width && height == prior.height && room == prior.room &&
                            night == prior.night && view.viewport.round == prior.round &&
                            (view.film.playing() || w.story.showing) == prior.film && w.stage == prior.stage &&
                            w.broken == prior.broken && stock == prior.stock;
        if (!hasStreet)
            blockers();
        if (!repeat) {
            prior.lighting = view.graphics.lighting;
            prior.reflections = view.graphics.reflections;
            prior.inCar = w.driving || view.transit>0;
            prior.focal = focal;
            prior.revision = district.revision;
            prior.room = room;
            prior.night = night;
            prior.round = view.viewport.round;
            prior.film = view.film.playing() || w.story.showing;
            prior.stage = w.stage;
            prior.broken = w.broken;
            prior.stock = stock;
            std::fill_n(prior.tested, std::size(prior.tested), 0);
            prior.eye = cam.eye;
            prior.s = cam.s;
            prior.c = cam.c;
            prior.sp = cam.sp;
            prior.cp = cam.cp;
            prior.scale = view.scale;
            prior.width = width;
            prior.height = height;
            std::fill_n(prior.skipped, std::size(prior.skipped), 0);
        }
        float scroll = std::fmod(view.elapsed * .052f, 1.f) * 64;
        const float waveA = std::sin(view.elapsed * 1.73f), waveB = std::cos(view.elapsed * 1.73f);
        const float glintA = std::sin(view.elapsed * 2.2f), glintB = std::cos(view.elapsed * 2.2f);
        // Vertex waves use a shared world-space phase, independent of tile UV resets.
        static constexpr float wave[] = {0, .383f,  .707f,  .924f,  1,  .924f,  .707f,  .383f,
                                         0, -.383f, -.707f, -.924f, -1, -.924f, -.707f, -.383f};
        auto ripple = [&](Corner &sample, int x, int z, int intensity) {
            int phase = ((x / 208) + (z / 160)) & 15;
            int gleam = ((x / 320) - z / 136) & 15;
            float u = waveA * wave[phase] + waveB * wave[(phase + 4) & 15];
            float reflection = glintA * wave[gleam] + glintB * wave[(gleam + 4) & 15];
            sample.u += int(16 * scroll + 64 * u);
            sample.v += int(70 * reflection);
            if (!view.graphics.reflections) {
                sample.light = uint8_t(intensity);
                return;
            }
            float sheen = 4 * reflection + 2 * u;
            if (view.graphics.lighting && sun < 1 && w.pierLights && z < 17100) {
                const float axis = abs(abs(x * .005f + 16) - 8);
                sheen += (1 - sun) * std::max(0.f, 1.f - axis * .23f) * (8 + 6 * reflection);
            }
            sample.light = uint8_t(clamp(intensity + sheen, 1.f, float(brightest)));
        };
        // One world-anchored, perspective-correct quad per distant water
        // cell. Use the identical lattice at the map edge and under load.
        auto seaCell = [&](int x0, int z0, int x1, int z1) {
            Screen local[4], *refs[4];
            Corner attr[4];
            const int key = light(21, 12);
            for (int k = 0; k < 4; ++k) {
                int x = k == 1 || k == 2 ? x1 : x0, z = k < 2 ? z1 : z0;
                local[k] = screen(cam.transform({float(x), -.46f, float(z)}), k);
                refs[k] = local + k;
                int u = int(std::round((x * .1f - std::floor(x0 * .1f)) * 256));
                int v = int(std::round((-z * .17f - std::floor(-z1 * .17f)) * 256));
                attr[k] = {int16_t(u * 4), int16_t(v * 4), uint8_t(key)};
                ripple(attr[k], 200 * x, 200 * z, key);
            }
            Wire out[10];
            auto count = encode(out, refs, attr, 4);
            if (count < 3)
                return;
            // Use one exposure ramp on both sides of each shared edge.
            // Switching an entire 25 m tile by its nearest corner drew a
            // moving square of bright water beside the boat.
            int band = key < 14 ? mist::shadow : key < 21 ? mist::mid : mist::sun;
            for (size_t i = 0; i < count; ++i)
                out[i].light = band + fogLevel(out[i].depth_q8, view.scale == 1 ? 15 : 19,
                                               view.scale == 1 ? 57 : 68);
            centerUV(WAKE, out, count);
            precise(WAKE, out, count);
        };
        const Pose beam(w.car);
        const bool headlights = view.graphics.lighting && w.lowBeam();
        const float lampY = headlights ? terrain(w.car.pos.x, w.car.pos.z) + .32f : 0.f;
        const bool flash = view.graphics.lighting && w.carImpact.remaining > .19f && w.carImpact.kind != ImpactKind::Pedestrian;
        // Actors overwrite their scratch buffer between frames. Keep a separate,
        // bounded projection table for the street. A generation invalidates it
        // without clearing the entire array at every small camera movement.
        static Screen compactCache[1024];
        static uint16_t compactStamps[1024]{}, generation = 0;
        auto *cache = fullProjection ? fullProjection : compactCache;
        auto *stamps = fullStamps ? fullStamps : compactStamps;
        // Stopping at a light should not invalidate the entire street
        // every frame. Track the actual beam, not the "lamps on" state.
        static std::array<float,6> previousBeam{};
        const std::array<float,6> beamKey = headlights
            ? std::array{beam.p.x,beam.p.z,beam.s,beam.c,sun,w.car.frontDamage}
            : std::array<float,6>{};
        static bool wasFlash = false;
        const bool steady = repeat && !flash && !wasFlash && beamKey == previousBeam;
        previousBeam = beamKey;
        wasFlash = flash;
        if (!steady) {
            if (++generation == 0) {
                std::fill_n(stamps, fullStamps ? cityPoints : std::size(compactStamps), 0);
                generation = 1;
            }
        }
        static harbour3d::FaceCache saved;
        static_assert(districtFaceCount < 0xffff);
        static int lastDay = -1, lastSun = -1, lastRain = -1, lastNoon = -1, lastBand = -1;
        static bool lastPier = false;
        // Wall light spans just six brightness steps. Reuse the city list
        // between small solar-angle changes without quantizing moving lights.
        const int sunStep = 4 * int(std::round(azimuth * 64));
        // Keep raw UVs and illumination independent of coverage, camera
        // position, selected mip and the current atlas slot. Ground has
        // a third sun sample. Vertical faces use the signed solar angle.
        const bool unpowered = !w.pierLights || (view.film.restoring() && view.film.fraction() < .69f);
        const unsigned baseKey = 1u | (unsigned(unpowered)<<1) | (unsigned(night)<<2) | (unsigned(dayMix)<<3);
        const unsigned groundKey = baseKey | (unsigned(noonMix)<<12) | (unsigned(sunStep<0)<<21);
        const unsigned facadeKey = baseKey | (unsigned(sunStep+256)<<12);
        if (rebound || view.film.restoring() || !steady || dayMix != lastDay || lastSun != sunStep || lastPier != w.pierLights ||
            lastRain != w.story.weather() || lastNoon != noonMix || pavementBase != lastBand) {
            saved.clear();
            streetBatches.clear();
        }
        const bool reuse=streetBatches.enabled() && steady && !view.film.restoring();
        lastBand=pavementBase;
        lastNoon=noonMix;
        lastDay = dayMix;
        lastSun = sunStep;
        lastPier = w.pierLights;
        lastRain = w.story.weather();
        // Fixed ring buckets reserve the draw list for nearby geometry. Sort
        // groups once, with an inexpensive squared-distance lower bound.
        auto &heads = prior.heads;
        auto &next = prior.next;
        const bool compact = view.viewport.round && !view.film.playing();
        const int proxyStart = compact ? (view.scale == 1 ? 20 : 24) : (view.scale == 1 ? 24 : 26);
        static bool reduced[std::size(districtLods)]{};
        if (!repeat) {
            const DistrictFrustum frustum(cam.eye.x, cam.eye.y, cam.eye.z, cam.s, cam.c, cam.sp,
                                          cam.cp, halfU, halfV, nearPlane);
            prior.dense = dense;
            prior.demand = 0;
            prior.proxyCount = 0;
            prior.ferry = false;
            std::fill_n(heads, std::size(heads), -1);
            const float trimAt = clamp(lodFocal * (dense ? .058f : .078f), 9.f, view.scale == 1 ? 11.f : 16.f);
            const auto *hiddenGroups = streetVisibility.reject(cam.eye.x, cam.eye.y, cam.eye.z);
            auto nearby = DistrictGrid::query(cam.eye.x, cam.eye.z, false, hiddenGroups);
            for (int idx; (idx = nearby.next()) >= 0;) {
                const auto &group = districtGroups[idx];
                int shop = (group.lighting >> 4) - 1;
                if (shop >= 0) {
                    auto &s = detail::shops[shop];
                    if (detail::shopAt({cam.eye.x,cam.eye.z}) != shop &&
                        ((cam.eye.x-s.front())*s.side < 0 ||
                         !cam.visible(s.front(), (s.door0+s.door1)*.5f, 1.3f, 45)))
                        continue;
                }
                int interior = group.stages >> 3;
                if (interior >= 3) {
                    if (w.broken & (1u << (interior - 3)))
                        continue;
                } else if (interior && interior != room + 1 &&
                           cam.distance({group.x * .005f, group.z * .005f}) > 13.f)
                    continue;
                if ((group.lighting & 12) && !(group.lighting & stock))
                    continue;
                if (!(group.lighting & (night ? 2 : 1)) || !(group.stages & (1 << w.stage)))
                    continue;
                float x = group.x * .005f, z = group.z * .005f, r = group.radius * .005f;
                float range = groupRange(group);
                if (view.scale == 1)
                    range = std::min(range, group.range == 29 ? 18.f : 53.f);
                if (compact && group.range <= 55)
                    range = std::min(range, group.range <= 29 ? 13.f : 29.f);
                if (group.lod || group.range == 150)
                    range = farLimit();
                float d = sq(x - cam.eye.x) + sq(z - cam.eye.z);
                if (d > sq(range + r))
                    continue;
                const auto &bounds = districtBounds[idx];
                if (!frustum.visible(bounds, farLimit()))
                    continue;
                if (!interior && shop < 0 && room < 0 && !districtSupport(idx) && bounds.y0 >= 0 && (group.range <= 55 || group.lod) &&
                    streetHidden({x, z}, r + .02f, bounds.y1 * .005f))
                    continue;
                float nearest = std::max(0.f, std::sqrt(d) - r);
                if (group.range == 127 && group.lod == 255) {
                    static bool distant = false;
                    distant = nearest > (distant ? 26.f : 32.f);
                    if (distant) {
                        prior.ferry = true;
                        continue;
                    }
                }
                int bin = std::min(9, int(nearest * .16f));
                if (room >= 0 && interior == 0 && nearest > 18)
                    continue;
                if (nearest < 31.f && group.range!=150)
                    prior.demand += group.count;
                if (group.lod && group.lod != 255) {
                    // Hysteresis avoids rapid changes when the camera bobs near a threshold.
                    auto &simple = reduced[group.lod - 1];
                    // Short warehouses lose their fine trim sooner than a
                    // high-rise. Keep the outer threshold inside stream reach.
                    float heightM = (bounds.y1 - bounds.y0) * .005f;
                    float switchAt = clamp(lodFocal * heightM / (view.scale == 1 ? 27.f : 47.f),
                                           float(proxyStart - 9), float(proxyStart));
                    if (dense) switchAt = std::max(15.f, switchAt-3.f);
                    simple = nearest > switchAt + (simple ? -2.f : 2.f);
                    if (simple || !district.ready(group.page)) {
                        // Keep the closest blocks even if the horizon has
                        // to be shortened. Export order is unrelated to view.
                        auto distance = uint16_t(nearest * 32.f);
                        int at = prior.proxyCount++;
                        while (at && prior.proxyDistance[at-1] > distance) {
                            prior.proxies[at] = prior.proxies[at-1];
                            prior.proxyDistance[at] = prior.proxyDistance[at-1];
                            --at;
                        }
                        prior.proxies[at] = group.lod - 1;
                        prior.proxyDistance[at] = distance;
                        continue;
                    }
                }
                if (!district.ready(group.page))
                    continue;
                // Ground, then complete nearby building shells and the
                // storefronts that cover them. A passing bus can otherwise
                // push part of a facade past the command buffer limit.
                // Submit projecting signs before optional balconies. Promoting
                // longer street runs here can starve the pier at wide angles.
                const bool frontage = group.leading == PANEL || group.leading == NEON;
                const bool markings = group.leading == CURB || group.leading == TAPE;
                const bool nameplate = nearest < 18.f && group.leading == PANEL && group.count <= 2;
                if (nearest < 18.f && frontage && group.range <= 38)
                    bin = 0;
                else if (shop >= 0 && nearest < 14.f)
                    bin = 1;
                else if (group.range == 145)
                    bin = nearest < 40.f ? 1 : bin + 1;
                else if (nearest < 18.f && group.count && group.range <= 55 &&
                         group.leading == PANEL)
                    bin = 2;
                else if (nearest < 24.f && group.count && markings &&
                         (group.range == 38 || group.range == 50 || group.range == 54))
                    bin = 2;
                else if (group.range <= 38 && nearest < (group.range == 29 ? 13.f : 9.f))
                    bin = 2;
                else if (group.lod == 255)
                    bin = 3;
                else
                    bin += 3;
                // Distance to the actual tile, not its bounding circle.
                // A near corner used to promote an entire row of distant
                // streets ahead of the pavement underfoot.
                bin += 2;
                bool pavementLod=false;
                if (group.range == 145 || group.range == 150) {
                    float dx = std::max({bounds.x0 * .005f - cam.eye.x, 0.f, cam.eye.x - bounds.x1 * .005f});
                    float dz = std::max({bounds.z0 * .005f - cam.eye.z, 0.f, cam.eye.z - bounds.z1 * .005f});
                    float gap = dx * dx + dz * dz;
                    if (group.range == 150)
                        bin = gap < sq(28.f) ? 0 : gap < sq(54.f) ? 2 : bin;
                    else {
                        const float cut = (dense ? 12.f : 18.f) + (view.scale==1 ? 0.f : 2.f);
                        pavementLod = gap > sq(cut + ((prior.detail[idx]&4) ? -2.f : 2.f));
                        if (!pavementLod) {
                            unsigned byte=(group.first+7u)>>3;
                            for (auto k=pavementStarts[idx]; k<pavementStarts[idx+1]; ++k,++byte) {
                                const auto &b=pavementClusters[k];
                                if (!frustum.visible(b,farLimit())) prior.skipped[byte]=255;
                            }
                        }
                        bin = gap < sq(9.f) ? 0 : gap < sq(21.f) ? 2 : std::max(3, bin);
                    }
                } else if (nameplate || (shop>=0 && nearest < 17.f && group.range==36) ||
                           (group.lod==255 && group.range==55) ||
                           (room >= 0 && interior == room + 1) ||
                           (districtSupport(idx) && nearest < (shop >= 0 ? 14.f : 25.f)))
                    bin = 0;
                else if (group.lod && group.lod != 255)
                    bin = nearest < 17.f ? 1 : 2;
                else if (group.leading==CURB && group.range==38 && nearest<22)
                    bin=0;
                // The apron of a walk-in shop is split across Blender
                // groups. Keep the arcade, counter and fascia ahead of
                // upper-storey decoration, even from across the street.
                bool storefront=false;
                if (nearest < 19.f && group.range <= 38 && bounds.y0 < 740) {
                    for (const auto &s : detail::shops) {
                        const auto &block=blocks[s.block];
                        if (bounds.x1*.005f >= s.front()-.5f && bounds.x0*.005f <= s.front()+.5f &&
                            bounds.z1*.005f >= block.z0 && bounds.z0*.005f <= block.z1) {
                            storefront=true;
                            break;
                        }
                    }
                }
                // A long quay can have a bounding circle that reaches
                // halfway up the street. Only protect the actual footprint.
                if (districtSupport(idx) && group.range>=65 && bin==0 && interior==0) {
                    const float dx=std::max({bounds.x0*.005f-cam.eye.x,0.f,cam.eye.x-bounds.x1*.005f});
                    const float dz=std::max({bounds.z0*.005f-cam.eye.z,0.f,cam.eye.z-bounds.z1*.005f});
                    if (dx*dx+dz*dz>sq(25.f)) bin=3;
                }
                // DoorView clips the interior per face. Keep the furniture
                // that survived this test in the same pass as the door frame.
                if (storefront) bin=std::min(bin, bounds.y0 < 600 && nearest < 15.f ? 0 : 1);
                if (shop >= 0 && nearest < 26.f) bin=0;
                // A solid skyline proxy would brick up the doorway even
                // though the room and the person behind it are both live.
                if (group.lod && group.lod != 255 && nearest < 17.f)
                    for (const auto &s : detail::shops)
                        if (group.lod == s.block + 1) bin=0;
                // A tram or a ferry occupies much of the panel. Keep its
                // shell ahead of bollards, overhead wires and the far shore.
                if ((group.leading==MOTOR && nearest<24.f) ||
                    (group.lod==255 && group.range==127))
                    bin=1;
                if (group.lod==255 && group.leading==CRANE && nearest<28.f)
                    bin=std::min(bin,2);
                // Enterable warehouses export the ceiling and lintel
                // separately from the walls on either side of the door.
                if (!group.lod && group.range==91 && group.leading==IRON && nearest<20.f)
                    bin=1;
                // Detail flags depend only on the camera. Retain them with
                // the sorted list, using a dead band for optional small trim.
                auto &detail = prior.detail[idx];
                // At street level, prioritise the shape of the balcony and
                // booths over their brackets and individual pieces of crockery.
                const bool dining = shop >= 0 && group.range < 36;
                const bool fine = dining || (storefront && bounds.y0 >= 600);
                const float trimDistance = fine ? 4.f : storefront ? 15.f : trimAt;
                const bool trim = (shop < 0 || dining) && group.range <= 55 &&
                                  nearest > trimDistance + (detail & 1 ? -.7f : .7f);
                const bool sparse = group.lod == 255 && nearest > (detail & 2 ? 21.f : 23.f);
                const bool inside = group.count >= 8 && !pavementLod && group.range != 150 &&
                                    frustum.contains(bounds,155.f-nearPlane);
                detail = unsigned(trim) | (unsigned(sparse) << 1) | (unsigned(pavementLod) << 2) |
                         (unsigned(inside) << 3);
                next[idx] = heads[bin];
                heads[bin] = idx;
            }
        }
        // Include visible but simplified groups, not just the commands that
        // fitted last frame. Otherwise a cheaper frame would undo its own LOD.
        sceneLoad.update(prior.demand + modelFaces, 2900, 2160);
        const unsigned limit = w.story.showing ? 35400u :
            (view.film.playing() || w.story.weather()) ? 41600u : 43800u;
        // Reserve room for complete, textured substitutes. A partially
        // emitted optional group must never evict the next road or facade.
        static CityBatch pending;
        static harbour3d::DetailBudget admission[std::size(districtGroups)];
        const unsigned detailLimit = limit - 32 * CityBatch::quadBytes;
        const bool coarseSea = w.sailing || w.story.underway() || f.bytes_used() + 22500u > limit;
        // Lighting, drains and inlaid markings split some street cells
        // into hundreds of pieces. Beyond the foreground, retain the paint
        // and cover the unmarked sections with a single graded road bed.
        const bool wideStreet = width > 320 && dense;
        const float roadDetail = wideStreet ? 10.f : dense ? 11.f : 15.f;
        auto waterBase = [&](const DistrictBounds &b) {
            int x = b.x0 / 200, z = b.z0 / 200;
            if (x == -25 && z == 56) {
                // The stone pier interrupts this tile at the swim ladder.
                seaCell(-25,56,-24,69);
                seaCell(-8,56,0,69);
                seaCell(-25,69,0,80);
            } else
                seaCell(x, z, b.x1 / 200, b.z1 / 200);
        };
        auto substitute = [&](int idx) {
            const auto &g = districtGroups[idx];
            const bool ship = g.lod==255 && g.range==127;
            if (!ship && g.range!=145 && g.range!=150 && (!g.lod || g.lod==255)) return;
            if (f.bytes_used()+CityBatch::quadBytes>limit) return;
            pending.begin(limit-f.bytes_used());
            batch=&pending;
            if (ship) distantFerry();
            else if (g.range==145) streetBase(districtBounds[idx], StreetLayer::Distant);
            else if (g.range==150) waterBase(districtBounds[idx]);
            else skylineBlock(districtLods[g.lod-1]);
            batch=nullptr;
            pending.publish([&](const SavedFace &q) { q.draw(f); });
        };
        // The boat remains visible behind the actors even if the pavement
        // consumes the remaining optional detail budget.
        if (prior.ferry && f.bytes_used() + 960 < limit)
            distantFerry();
        for (size_t ring = 0; ring < std::size(heads); ++ring) {
            if (ring == 2) {
                // The two visible sides of a block usually cost two quads.
                // Submit them before street furniture and distant pavement.
                for (int i = 0; i < prior.proxyCount && f.bytes_used()+336 <= detailLimit; ++i)
                    skylineBlock(districtLods[prior.proxies[i]]);
            }
            if (ring == 3) {
                if (abs(cam.eye.x) > 76 && cam.eye.z > -15) {
                    int sign = cam.eye.x < 0 ? -1 : 1;
                    for (int col = 150; col < 225; col += 25)
                        for (int row = 56; row < 152; row += 24) {
                            int x = sign > 0 ? col : -col-25;
                            if (f.bytes_used() < limit && cam.visible(x+12.5f, row+12, 18, 70))
                                seaCell(x, row, x+25, row+24);
                        }
                }
            }
            for (int idx = heads[ring]; idx >= 0; idx = next[idx]) {
                const auto &group = districtGroups[idx];
                // Let nearby shells borrow from the horizon reserve,
                // leaving at least twelve quads for ground and water.
                const bool shell = group.lod && group.lod != 255;
                const unsigned groupLimit = (ring < 2 || (ring == 2 && shell))
                                                ? limit - 12 * CityBatch::quadBytes : detailLimit;
                if (f.bytes_used() >= groupLimit ||
                    (ring >= 5 && f.bytes_used() > (w.story.showing ? 32500u : 39300u))) {
                    substitute(idx);
                    continue;
                }
                if ((group.range==145 && (prior.detail[idx]&4)) ||
                    (group.range==150 && (ring || coarseSea))) {
                    substitute(idx);
                    continue;
                }
                const bool optional = ring>=3 && group.range<=55 && !group.lod && !(group.lighting>>4);
                const unsigned available = groupLimit-f.bytes_used();
                if (optional && available < CityBatch::quadBytes)
                    continue;
                if (reuse) {
                    if (auto *entry=streetBatches.find(idx,f.bytes_used())) {
                        ++groupHits;
                        streetTiles.replay(entry->demand);
                        auto bytes=entry->faces.size()*CityBatch::quadBytes;
                        if ((optional && !admission[idx].fits(available,bytes,672)) || bytes>available)
                            substitute(idx);
                        else
                            for (auto &q:entry->faces) q.draw(f);
                        continue;
                    }
                }
                bool record=reuse && group.range!=150;
                static StreetTiles::Demand requests;
                harbour3d::BudgetRange range;
                if (record) {
                    requests={};
                    splitRange=&range;
                }
                pending.begin(available);
                batch=&pending;
                // Each shop-street rectangle has one set of baked corners.
                // Keep the whole arcade cell at the same material and light
                // level, even where the other streets switch to the road bed.
                const bool pavement = group.range == 145;
                const bool arcade = pavement && group.x == -2500 && group.z == 2500;
                const auto mesh = district.mesh(group);
                int shop = (group.lighting >> 4) - 1;
                DoorView portal(detail::shops[std::max(0, shop)], cam.eye);
                bool throughDoor = shop >= 0 && portal.offset > .01f;
                const bool trim = prior.detail[idx] & 1, sparse = prior.detail[idx] & 2;
                const bool contained = prior.detail[idx] & 8;
                for (int i = group.first; i < group.first + group.count; i++) {
                    auto &mask = prior.skipped[i >> 3];
                    // A stationary camera frequently rejects whole rows of
                    // windows. Skip runs without fetching each face again.
                    if (mask == 255) {
                        i |= 7;
                        continue;
                    }
                    const uint8_t bit = 1u << (i & 7);
                    if (repeat && (mask & bit))
                        continue;
                    auto &face = mesh.faces[i - group.first];
                    const auto &a = mesh.points[face.vertex[0]];
                    const auto &surface = mesh.surface(face.surface);
                    auto n = surface.normal;
                    auto &tested = prior.tested[i >> 3];
                    bool firstTest = !(tested & bit);
                    if (firstTest) {
                        tested |= bit;
                        if ((sparse && !(surface.flags & 32)) || (trim && (surface.flags & 64))) {
                            mask |= bit;
                            continue;
                        }
                        if (!(surface.flags & 1) && n[0] * (cam.eye.x - .005f * a.x) +
                                                            n[1] * (cam.eye.y - .005f * a.y) +
                                                            n[2] * (cam.eye.z - .005f * a.z) <=
                                                        0) {
                            mask |= bit;
                            continue;
                        }
                        if (throughDoor) {
                            unsigned rejected = 15;
                            for (auto index : face.vertex) {
                                const auto &p = mesh.points[index];
                                rejected &= portal.outside(.005f*p.x, .005f*p.y, .005f*p.z);
                                if (!rejected)
                                    break;
                            }
                            if (rejected) {
                                mask |= bit;
                                continue;
                            }
                        }
                    }
                    // A hanging sign can sit between the chase camera and the car.
                    // Suppress its face and frame together as the boom passes it.
                    if (((surface.flags & 4) ||
                         ((surface.flags & 1) && a.y > 450 &&
                          (surface.material == QUARTER || surface.material == DETAIL ||
                           surface.material == WHARF))) &&
                        (w.driving || view.transit > 0)) {
                        const auto &b = mesh.points[face.vertex[2]];
                        float dx = cam.eye.x - (a.x + b.x) * .0025f;
                        float dz = cam.eye.z - (a.z + b.z) * .0025f;
                        if (dx * dx + dz * dz < 3.15f * 3.15f)
                            continue;
                    }
                    if (!pending.fits()) break;
                    auto t = surface.material;
                    // The sheet on the foundry was authored as one hazard stripe.
                    // Its top is now a walkable surface. Keep the original fascia
                    // and give both accessible decks metre-scale repeating UVs.
                    const RoofLadder *roof=nullptr;
                    if (n[1]>120 && a.y>=800) {
                        for (auto &r:roofLadders) {
                            if (abs(.005f*a.y-r.deckHeight)<.03f &&
                                .005f*a.x>=r.deck.x0-.04f && .005f*a.x<=r.deck.x1+.04f &&
                                .005f*a.z>=r.deck.z0-.04f && .005f*a.z<=r.deck.z1+.04f) {
                                roof=&r;
                                t=CEM;
                                break;
                            }
                        }
                    }
                    if (pavement && !arcade && group.count>48 && t!=TAPE && t!=CURB &&
                        (wideStreet || t!=FRONTAGE)) {
                        bool distant=true;
                        for (auto id:face.vertex) {
                            auto &p=mesh.points[id];
                            if (sq(p.x*.005f-cam.eye.x) + sq(p.z*.005f-cam.eye.z) < sq(roadDetail)) {
                                distant=false;
                                break;
                            }
                        }
                        if (distant) continue;
                    }
                    bool floorChart = surface.flags & 128;
                    // A compact face cannot carry an atlas request or subdivision
                    // thresholds. Re-evaluate those faces on small-memory devices.
                    const bool single = !streetBatches.enabled() && steady && !view.film.restoring() &&
                                        !StreetTiles::source(t) && n[1]!=0 && !(surface.flags&2);
                    auto run = single ? saved.find(i) : std::span<const SavedFace>{};
                    if (!run.empty()) {
                        for (const auto &item : run)
                            pending.append(item);
                        continue;
                    }
                    // Day and night occupy six bits. On street surfaces the top
                    // bits contain two extra baked sun-visibility samples.
                    const bool ground = surface.flags & 8;
                    const int count = face.vertex[2] == face.vertex[3] ? 3 : 4;
                    Screen *refs[4];
                    Corner scratch[4];
                    Screen local[4];
                    int outside = 63;
                    for (int k = 0; k < count; k++) {
                        auto id = face.vertex[k];
                        const uint16_t key = mesh.firstPoint + id;
                        auto slot = fullProjection ? key : key % std::size(compactCache);
                        auto &entry = cache[slot];
                        if (stamps[slot] != generation || entry.id != key) {
                            stamps[slot] = generation;
                            auto p = mesh.points[id];
                            const V world{p.x * .005f, p.y * .005f, p.z * .005f};
                            const V cameraPoint = cam.transform(world);
                            entry = contained ? screenInside(cameraPoint, key) : screen(cameraPoint, key);
                            // Light the shared point once, even across material boundaries.
                            if (headlights && world.y >= 0 && world.y < 4.3f) {
                                float x = world.x - beam.p.x, z = world.z - beam.p.z;
                                float d = beam.s * x + beam.c * z;
                                if (d > 0 && d < 16) {
                                    float spread = 1.4f + d * .31f;
                                    float offset = abs(beam.c * x - beam.s * z);
                                    float h = abs(world.y - lampY);
                                    float gain = std::max(.15f, 1 - sun) * (16 - d) * 1.54f * std::min(1.f, d * .54f)
                                                 * (1-.74f*w.car.frontDamage);
                                    entry.extra = uint8_t(
                                        gain * std::max(0.f, 1 - sq(offset / spread) - .16f * h * h));
                                }
                            }
                            if (flash) {
                                auto hit = w.carImpact.position;
                                float d = sq(world.x - hit.x) + sq(world.z - hit.z) +
                                          sq(world.y - terrain(hit.x, hit.z) - .5f);
                                if (d < 12)
                                    entry.extra +=
                                        uint8_t((12 - d) * (w.carImpact.remaining - .19f) * 11.f);
                            }
                        }
                        // Direct slots have unique keys. A compact hash bucket
                        // may be reused by a later vertex of this same face.
                        if (fullProjection) refs[k]=&entry;
                        else { local[k]=entry; refs[k]=local+k; }
                        outside &= entry.clip;
                    }
                    // Reject the whole polygon before reading UVs, baked light
                    // samples and water animation. Only crossing faces are clipped.
                    Footprint footprint{0,-1,0,-1};
                    if (outside || (firstTest && missesSamples(*refs[0],*refs[1],*refs[2],*refs[count-1],footprint)) ||
                        (firstTest && (ring > 1 || arcade) && cam.eye.y < 3.8f &&
                                    ((n[1] == 127 && a.y < 150) ||
                                     (n[1] == 0 && a.y <= 600 &&
                                      mesh.points[face.vertex[2]].y <= 600 && cam.eye.y < 3.f)) &&
                                    hidden(refs, count))) {
                        mask |= bit;
                        continue;
                    }
                    const bool dynamic = (surface.flags & 2) || ((headlights || flash) &&
                        (refs[0]->extra | refs[1]->extra | refs[2]->extra | refs[count-1]->extra));
                    const auto &attr = streetMaterials.get(i, dynamic ? 0 : ground ? groundKey : facadeKey,
                                                           scratch, [&](Corner (&attr)[4]) {
                        int wallGain = ground ? 0 : int(n[0] * (sunStep * (-.025f / 256)));
                        int mult = (floorChart || t == FRONTAGE) ? 1 : tileSize(t) / 16;
                        const auto *baked = mesh.lightOverride(face.surface);
                        const auto *dayLight = baked ? baked->day : surface.day;
                        const auto *nightLight = baked ? baked->night : surface.night;
                        for (int k = 0; k < count; ++k) {
                            auto id = face.vertex[k];
                            const auto &entry = *refs[k];
                            int evening = dayLight[k] & 63;
                            int dusk = nightLight[k] & 63;
                            int day = evening;
                            if (ground) {
                                int morning = 22 - 3 * (dayLight[k] >> 6);
                                int noon = 24 - 3 * (nightLight[k] >> 6);
                                int edge = sunStep < 0 ? morning : evening;
                                day = edge + ((noon - edge) * noonMix + 128) / 256;
                            } else if (day < 31)
                                day = std::max(1, day + wallGain);
                            int intensity = (dusk * (256 - dayMix) + day * dayMix + 128) >> 8;
                            attr[k] = {int16_t(surface.uv[2 * k] * mult),
                                       int16_t(surface.uv[2 * k + 1] * mult),
                                       uint8_t(std::min(brightest, intensity + entry.extra))};
                            if (!roof && !(surface.flags & 2) && !unpowered) continue;
                            auto pos = mesh.points[id];
                            if (roof) {
                                attr[k].u=int16_t(std::round((.005f*pos.x-roof->deck.x0)*320));
                                attr[k].v=int16_t(std::round((roof->deck.z1-.005f*pos.z)*320));
                            }
                            if (surface.flags & 2) {
                                ripple(attr[k], pos.x, pos.z, intensity);
                            } else if (unpowered && pos.z > 7500 && pos.z < 9250 && pos.x >= -5000 &&
                                       pos.x <= -1550) {
                                if (t == LAMP)
                                    attr[k].light = 6;
                                else if (night && (t == ROAD || t == ASPHALT))
                                    attr[k].light = std::min(9, intensity);
                            }
                        }
                    });
                    Wire out[10];
                    auto size = footprint.right<0 ? encode(out,refs,attr,count) : encodeInside(out,refs,attr,count);
                    if (size < 3) {
                        mask |= bit;
                        continue;
                    }
                    if (((t == TAPE && group.range != 145) || t == CURB || (surface.flags & 16)) && n[1] > 100) {
                        // Raise attached markings, rails and drain covers.
                        // Keep the same projective scale across a sloping quad.
                        unsigned farthest = 0;
                        for (size_t j = 0; j < size; j++)
                            farthest = std::max(farthest, unsigned(out[j].depth_q8));
                        const unsigned lead = std::clamp((farthest + 31) >> 5, 16u, 240u);
                        for (size_t j = 0; j < size; j++) {
                            unsigned z = out[j].depth_q8;
                            out[j].depth_q8 = z - std::max(1u, (z * lead + 8192) >> 14);
                        }
                    }
                    if (footprint.right<0) {
                        footprint=Footprint::clipped(out,size);
                        if (footprint.empty()) {
                            mask |= bit;
                            continue;
                        }
                    }
                    const auto [x0,x1,y0,y1]=footprint;
                    // A circle's invisible corners are outside the glass. Test
                    // the closest point of the bounding box, never the centroid.
                    if (view.viewport.round) {
                        int x = std::max({0, x0 - width * 8, width * 8 - x1});
                        int y = std::max({0, y0 - height * 8, height * 8 - y1});
                        int radius = std::min(width, height) * 8 + 16;
                        if (x * x + y * y > radius * radius) {
                            mask |= bit;
                            continue;
                        }
                    }
                    // Fade in view space before the distance cut. Use a single
                    // exposure band per face, so interpolated indices never cross ramps.
                    int nearZ = 65535, farZ = 0;
                    for (size_t j = 0; j < size; j++) {
                        nearZ = std::min(nearZ, int(out[j].depth_q8));
                        farZ = std::max(farZ, int(out[j].depth_q8));
                    }
                    const int clear = group.lod ? 18 : (view.scale == 1 ? 15 : 19);
                    const bool water = surface.flags & 2;
                    if (water) record=false;
                    const int end = group.lod ? farLimit() : (view.scale == 1 ? 57 : 68);
                    if (nearZ >= (water ? farLimit() : end) * 256)
                        continue;
                    if (pavement && t!=TAPE && t!=CURB) {
                        pavementLight(out, size, nearZ >= pavementJoin * 256);
                    } else if (farZ > clear * 256 && nearZ > 10 * 256) {
                        // A clipped edge must not change the exposure of a
                        // whole building. Meter the original Blender corners.
                        int meter = 0;
                        for (int k = 0; k < count; ++k)
                            meter += attr[k].light;
                        int band = meter < count * 14 ? mist::shadow : meter < count * 21 ? mist::mid : mist::sun;
                        for (size_t j = 0; j < size; j++) {
                            int fog = fogLevel(out[j].depth_q8, clear, end);
                            out[j].light =
                                band + ((t == NUM || surface.flags & 4) ? std::max(0, fog - 2) : fog);
                        }
                    }
                    if (single && !saved.full() && run.empty() && f.bytes_used() < 40000u)
                        capture = &saved;
                    // Keep perspective UVs across all distance buckets, even on slender faces.
                    auto sample = surfaceTexture(t, refs, attr, count, i, floorChart);
                    if (!floorChart)
                        sample = streetTiles.sample(t, attr[0].u, attr[0].v, sample,
                                                    (x1-x0)*(y1-y0)/256,record ? &requests : nullptr);
                    if (n[1] == 0)
                        wall(out, size, x1 - x0, y1 - y0, surface.flags & 16, refs, attr, count == 4, sample, t == WIND);
                    else {
                        sample.apply(out, size);
                        if (!floorChart)
                            centerUV(sample.slot, out, size);
                        precise(sample.slot, out, size);
                    }
                    if (capture) {
                        saved.commit(i);
                        capture = nullptr;
                    }
                }
                // Merged strips have T-junctions. Subpixel rounding can leave
                // gaps even when no face in this cell was simplified.
                if (pavement && pending.fits()) streetBase(districtBounds[idx], StreetLayer::Underlay);
                batch=nullptr;
                splitRange=nullptr;
                if (record) streetBatches.store(idx,pending,requests,range);
                // Most of a shop row can be clipped. Charge only the
                // commands that survived clipping, including cached fans.
                if ((optional && !admission[idx].fits(available,pending.bytes(),672)) ||
                    !pending.publish([&](const SavedFace &q) { q.draw(f); })) {
                    substitute(idx);
                }
            }
        }
    }
    // Project the contact masks only after the opaque pass. Bias towards the eye
    // by a bounded fraction of the depth, test against walls, never write depth.
    void shadow(const Actor &a, bool car, bool hero = false, CarType type = CarType::Coupe,
                const Pedestrian *ped = nullptr) {
        const auto mode = view.graphics.shadows;
        if (mode == ShadowMode::Off || !cam.visible(a.pos.x, a.pos.z, car ? 3.5f : 1.8f, car ? 20 : 14))
            return;
        const bool simple = mode == ShadowMode::Simple;
        if (!simple && !car && hero && drawStamp(0)) return;
        Pose p(a);
        const int roof = simple && hero && !car && !w.story.showing ? w.roofSupport() : -1;
        const float base = roof >= 0 ? roofLadders[roof].deckHeight :
                           w.story.showing ? Stage(w).ground : floorHeight(a.pos);
        const Vec ray = simple ? Vec{} : castRay(a.pos,base);
        auto mask = [&](float cx, float cz, float dx, float dz, float length) {
            // Apply the sun offset to all corners, independent of actor heading.
            // A sheared contact quad could become edge-on or flip when turning.
            float tx = ray.x*length;
            float tz = ray.z*length;
            // Extend the contact ellipse along the solar direction while keeping
            // opposite corners on parallel lines, including when the actor turns.
            dx += .53f * abs(tx*p.c - tz*p.s);
            dz += .53f * abs(tx*p.s + tz*p.c);
            auto corner = [&](float x, float z) {
                V v = p(x, .035f, z);
                v.x += tx;
                v.z += tz;
                if (w.story.showing || roof >= 0) {
                    v.y += base;
                    return cam.transform(v);
                }
                if (car)
                    v.y = .009f + terrain(v.x, v.z);
                else
                    v.y += base + clamp(floorHeight({v.x, v.z}) - base, -.16f, .16f);
                return cam.transform(v);
            };
            const bool oval = simple && !car;
            const auto page = oval ? GLASS : SHADOW;
            const float u = oval ? contactU : 96;
            const float v = oval ? contactV : car || length==0 ? 32 : 0;
            const float right = u + (oval ? contactW : 32);
            const float bottom = v + (oval ? contactH : 32);
            // Stay inside the transparent border, including perspective spans.
            constexpr float guard=.75f;
            MeshVertex m[] = {{corner(cx - dx, cz + dz), u+guard, v+guard, 19},
                              {corner(cx + dx, cz + dz), right-guard, v+guard, 19},
                              {corner(cx + dx, cz - dz), right-guard, bottom-guard, 16},
                              {corner(cx - dx, cz - dz), u+guard, bottom-guard, 16}};
            pxa::game::Vertex out[10];
            auto n = project.project_polygon(m, out);
            if (!n || *n < 3)
                return;
            // A percentage of camera distance can put a mask in front
            // of the tires. Bias by roughly one reciprocal depth step,
            // bounded to 23 mm even at the far shadow cutoff.
            for (size_t i = 0; i < *n; ++i) {
                int z = out[i].depth_q8;
                int bias = car ? std::clamp((z * z) >> 20, 2, 6) : std::min(9, 2 + (z >> 9));
                out[i].depth_q8 = std::max(1, z - bias);
            }
            centerUV(page,out,*n);
            precise(page,out,*n,{.transparent_index0=true,.lit_palette=true,.blend_75=true});
        };
        if (car) {
            auto dims=detail::bodySize(type);
            mask(0,(dims.front-dims.rear)*.5f,.99f,
                 (dims.front+dims.rear)*.5f + (hero ? .15f : .10f),.42f);
        } else if (simple) {
            // One depth-tested soft footprint per actor. The rider shares
            // the frame's footprint, without any dynamic tile uploads.
            if (&a == &w.bike.frame) mask(0, .02f, .24f, .98f, 0);
            else mask(0, 0, .34f, .24f, 0);
        } else {
            const float reach=std::sqrt(sq(ray.x)+sq(ray.z));
            if (reach>.01f) { p.s=ray.x/reach; p.c=ray.z/reach; }
            mask(0, 0, .32f, .19f+.47f*reach, .77f);
            if (ped && cam.distance(a.pos)<7.5f && f.bytes_used()<43800u)
                for (Vec foot:ped->feet) {
                    p.p=foot;
                    mask(0,0,.105f,.15f,0);
                }
            if (hero)
                for (int i : {-1, 1})
                    mask(i * .102f, .033f - i * .29f * a.stride * std::cos(a.gait), .135f, .205f, 0);
        }
    }
    void debris() {
        if (w.fragments <= 0 || !cam.visible(w.burstPosition.x, w.burstPosition.z, 3, 24))
            return;
        const float age = World::burstDuration - w.fragments;
        const Vec p = w.burstPosition, d = w.burstDirection;
        // Twelve independent strips, evaluated analytically. No per-tick allocations.
        for (int i = 0; i < 12; i++) {
            float lateral = ((i * 7) % 12 - 5.5f) * .45f;
            float along = .9f + .55f * (i % 5);
            auto hop = harbour3d::Bounce::at(age,.58f,1.2f+.48f*(i%6));
            float x = p.x + hop.travel * (d.x * along + d.z * lateral);
            float z = p.z + hop.travel * (d.z * along - d.x * lateral);
            float floor = terrain(x, z);
            float y = floor + .035f + hop.height;
            float angle = hop.travel * (5 + i) + i * 1.8f;
            float u = .21f * std::cos(angle), v = .21f * std::sin(angle);
            const float side = .042f + .016f * (i % 3), slope = .08f * (i % 4 - 1);
            auto at = [&](float a, float b) {
                return cam.transform({x + a * u + b * side * d.z,
                                      std::max(floor + .01f, y + a * v + b * side),
                                      z + a * slope - b * side * d.x});
            };
            float k = float(light(23, 14) + i % 6);
            MeshVertex m[] = {{at(-1, -1), 147, 155, k},
                              {at(1, -1), 188, 155, k},
                              {at(.84f, 1), 185, 167, k},
                              {at(-.8f, 1), 149, 167, k}};
            Wire out[10];
            if (auto n = project.project_polygon(m, out); n && *n >= 3) {
                auto sample = streetTiles.sample(QUARTER, 147 * 16, 155 * 16, Sampling::original(QUARTER));
                sample.apply(out, *n);
                precise(sample.slot, out, *n);
            }
        }
    }
    void ripples() {
        if (!view.graphics.reflections || cam.eye.z < 34 || !cam.visible(-16, 70, 16, 45))
            return;
        // Reflections are narrow broken streaks on the water plane. The depth
        // buffer occludes them behind the hull, pier rails and quay.
        for (int bank : {-1, 1})
            for (int i = 0; i < 15; i++) {
                if (night && !w.pierLights)
                    return;
                float t = view.elapsed * 2.15f + i * 2.72f + bank;
                float z = 60 + i * 1.16f + .28f * std::cos(t * .7f);
                float x = -16 + bank * (9.4f + .68f * std::sin(t * .31f) + .2f * std::cos(t));
                float r = .14f + (.55f + .44f * std::sin(t)) * (.58f + i * .035f);
                float width = .04f + .04f * (i % 4);
                float k = float(light(28, 36) + 7 * std::sin(t));
                auto at = [&](float a, float b) {
                    return cam.transform({x + a * r, -.432f, z + b * width});
                };
                MeshVertex m[] = {{at(-1, 0), 3, 7, k},
                                  {at(.62f, -1), 32, 7, k},
                                  {at(1, 0), 34, 21, k},
                                  {at(-.6f, 1), 3, 21, k}};
                Wire out[10];
                if (auto n = project.project_polygon(m, out); n && *n >= 3)
                    precise(night ? LAMP : WAKE, out, *n);
            }
    }
    // Small textured billboards use the same depth buffer as the car and
    // buildings. The blast expands, lofts fragments, then cools into smoke.
    void puff(V point, float width, float height, bool smoke, int intensity) {
        auto p = cam.transform(point);
        if (p.z < .34f)
            return;
        float v = smoke ? 65.f : 1.f;
        MeshVertex quad[] = {{{p.x - width, p.y - height, p.z}, 161, v, float(intensity)},
                             {{p.x + width, p.y - height, p.z}, 223, v, float(intensity)},
                             {{p.x + width, p.y + height, p.z}, 223, v + 62, float(intensity)},
                             {{p.x - width, p.y + height, p.z}, 161, v + 62, float(intensity)}};
        Wire vertices[10];
        auto n = project.project_polygon(quad, vertices);
        if (n && *n >= 3)
            precise(DISTANT, vertices, *n,
                    {.transparent_index0 = true, .lit_palette = true, .blend_75 = smoke});
    }
    void fireEffects(const Actor &a) {
        if ((a.fire <= 0 && (a.wreck <= 0 || a.wreck > 12)) || !cam.visible(a.pos.x, a.pos.z, 4, 32))
            return;
        const Pose pose(a);
        auto local = [&](float x, float y, float z) {
            auto p = pose(x, y, z);
            p.y += terrain(p.x, p.z);
            return p;
        };
        bool blast = a.wreck > 0 && a.wreck < 1.5f;
        if (blast) {
            float t = a.wreck;
            int count = view.scale == 1 ? 9 : 14;
            for (int i = 0; i < count; i++) {
                float theta = i * 2.4f, s = std::sin(theta), c = std::cos(theta);
                float age = t - i * .017f;
                if (age <= 0 || age > 1.04f)
                    continue;
                float travel = (i % 3 + .8f) * age * (1.55f - .83f * age);
                float radius = (.44f + .15f * (i % 4)) * std::sin(std::sqrt(age) * 3.09f);
                puff(local(s * travel, .6f + age * (1.9f + i % 4 * .53f), c * travel), radius,
                     radius * 1.16f, age > .64f, age > .64f ? 18 : 35);
            }
            // Ballistic hot fragments and tumbling pieces of blackened metal.
            for (int i = 0; i < 12; i++) {
                float speed = 2.2f + (i % 4) * .74f, angle = 2.4f * i;
                float h = .85f + t * (3.4f + i % 5) - 6.6f * t * t;
                if (h < .1f)
                    continue;
                auto p = local(std::sin(angle) * t * speed, h, std::cos(angle) * t * speed);
                if (i % 3)
                    puff(p, .036f, .083f, false, 36);
                else {
                    auto c = cam.transform(p);
                    float dx = .145f * std::cos(angle + 13 * t), dy = .145f * std::sin(angle + 13 * t);
                    MeshVertex frag[] = {{{c.x - dx, c.y - dy, c.z}, 0, 0, 14},
                                         {{c.x + dx, c.y + dy, c.z}, 64, 0, 16},
                                         {{c.x - dy, c.y + dx, c.z}, 0, 64, 11}};
                    Wire out[10];
                    if (auto n = project.project_polygon(frag, out); n && *n >= 3)
                        precise(IRON, out, *n);
                }
            }
        }
        if (a.fire > 0 || a.wreck < 3) {
            for (int i = 0; i < 5; i++) {
                float phase = std::fmod(view.elapsed * 1.86f + i * .217f, 1.f);
                float f = a.fire > 0 ? 1.f : 1 - a.wreck / 3.f;
                float r = (.17f + .175f * (1 - phase)) * f;
                puff(local(.47f * std::sin(2.3f * i + phase), .81f + phase * .68f,
                           1.46f - .23f * (i % 3)),
                     r, r * 1.62f, false, 37);
            }
        }
        for (int i = 0; i < 5; i++) {
            float t = std::fmod(view.elapsed * .53f + i * .2f, 1.f);
            float r = (.28f + .42f * t) * (a.wreck > 0 ? std::min(1.f, (12 - a.wreck) / 4) : 1.f);
            puff(local(.42f * std::sin(i + 2 * t) + t * .85f, 1.34f + 2.76f * t, 1.16f - t * .4f), r,
                 r * 1.3f, true, 13 + int(10 * t));
        }
    }
    void particles() {
        // Reuse the foam fan in the harbour atlas. Blended
        // quads test depth without writing it. Keep lamp and HUD headroom.
        if (w.story.weather() && !w.story.showing && !view.film.playing() &&
            !view.driverView(w) && (w.driving || w.bike.riding) && f.bytes_used() < 43100) {
            for (auto &drop : view.spray.drops) {
                if (drop.age >= drop.life || drop.energy <= 0) continue;
                const Vec at = drop.position();
                const float t = drop.age / drop.life;
                const float r = (.125f + .34f*t) * drop.energy * (1.f - t*t);
                const float h = r * (.4f + .36f*t);
                const V p = cam.transform({at.x, terrain(at.x, at.z) + .025f + h +
                                          drop.rise() * (.4f + .8f*drop.energy), at.z});
                if (p.z < .42f || r*focal < .62f*p.z) continue;
                const float k = light(30,25) * (1-.39f*t);
                const float drift = (cam.c * drop.velocity.x - cam.s * drop.velocity.z) * r * .25f;
                MeshVertex m[] = {{{p.x-r+drift,p.y-h,p.z},192.5f,128.5f,k},
                                  {{p.x+r+drift,p.y-h,p.z},223.5f,128.5f,k},
                                  {{p.x+r,p.y+h,p.z},223.5f,191.5f,k},
                                  {{p.x-r,p.y+h,p.z},192.5f,191.5f,k}};
                Wire out[10];
                if (auto n = project.project_polygon(m,out); n && *n>=3)
                    precise(DISTANT,out,*n,{.transparent_index0=true,.lit_palette=true,.blend_75=true});
            }
        }
        for (const auto &step : view.steps) {
            float t = step.age/(step.wet ? .31f : .43f);
            if (t>=1 || w.story.showing || view.film.playing() || f.bytes_used()>43900)
                continue;
            float base = bodyHeight(step.pos);
            for (int i=-1; i<=1; ++i) {
                float rise = step.wet ? (.18f-.065f*abs(i))*4*t*(1-t) : .16f*t;
                float dx = i*(.044f+.18f*t)*step.energy;
                V p = cam.transform({step.pos.x+dx*cam.c,base+.038f+rise*step.energy,step.pos.z-dx*cam.s});
                if (p.z < .3f) continue;
                float r = (step.wet ? .061f : .067f+.12f*t)*(1-t*t)*step.energy;
                float h = std::min(.03f+rise*step.energy,r*(step.wet?1.36f:.77f));
                float u = step.wet ? 19.5f : 1.5f;
                float k = light(step.wet ? 32 : 23,step.wet ? 23 : 14)*(1-.35f*t);
                MeshVertex m[] = {{{p.x-r,p.y-h,p.z},u,193.5f,k},{{p.x+r,p.y-h,p.z},u+15,193.5f,k},
                                  {{p.x+r,p.y+h,p.z},u+15,208.5f,k},{{p.x-r,p.y+h,p.z},u,208.5f,k}};
                Wire out[10];
                if (auto n = project.project_polygon(m,out); n && *n>=3)
                    precise(TYRE,out,*n,{.transparent_index0=true,.lit_palette=true,.blend_75=true});
            }
        }
        // Small stippled puffs trail the damaged engine. Derive position
        // analytically so there are no dynamic particle allocations.
        if (!w.car.wreck && !w.car.fire && w.car.frontDamage > .52f &&
            cam.visible(w.car.pos.x, w.car.pos.z, 3, 25)) {
            Pose car(w.car);
            for (int i = 0; i < 6; i++) {
                float t = std::fmod(view.elapsed * .83f + i / 6.f, 1.f);
                auto q = car(.18f * std::sin(i * 2.7f + t), .79f + 1.18f * t,
                             1.56f - t * (.34f + std::max(0.f, w.speed) * .19f));
                q.y += terrain(q.x, q.z);
                float r = (.08f + .26f * t) * w.car.frontDamage;
                auto at = [&](int dx, int dy) {
                    return cam.transform({q.x + dx * r * cam.c, q.y + dy * r, q.z - dx * r * cam.s});
                };
                MeshVertex m[] = {{at(-1, 1), 0, 0, 36},
                                  {at(1, 1), 64, 0, 36},
                                  {at(1, -1), 64, 64, 22},
                                  {at(-1, -1), 0, 64, 22}};
                Wire out[10];
                if (auto n = project.project_polygon(m, out); n && *n >= 3)
                    precise(SHADOW, out, *n,
                            {.transparent_index0 = true, .lit_palette = true, .blend_75 = true});
            }
        }
        if (w.move != Move::Swim && w.move != Move::Dive && w.move != Move::Ladder)
            return;
        auto foam = [&](V a, V b, V c, V d, bool spray, float gain) {
            if (f.bytes_used() > 44800)
                return;
            float x = spray ? 192.5f : 128.5f;
            MeshVertex quad[] = {{a, x, 128.5f, gain},
                                 {b, 223.5f - (spray ? 0 : 32), 128.5f, gain},
                                 {c, 223.5f - (spray ? 0 : 32), 191.5f, gain},
                                 {d, x, 191.5f, gain}};
            Wire out[10];
            if (auto n = project.project_polygon(quad, out); n && *n >= 3)
                precise(DISTANT, out, *n,
                        {.transparent_index0 = true, .lit_palette = true, .blend_75 = true});
        };
        for (auto &r : w.wake) {
            float life = .92f + .41f * r.strength;
            if (r.age >= life || r.strength <= 0)
                continue;
            float age = r.age / life;
            float x = r.center.x, z = r.center.z;
            float radius = (.13f + .98f * age) * (.52f + .67f * r.strength);
            auto at = [&](float a, float b) {
                return cam.transform({x + a * radius, -.429f, z + b * radius});
            };
            foam(at(-1, 1), at(1, 1), at(1, -1), at(-1, -1), false, light(29, 23) * (1 - .79f * age));
            float t = r.age / (.28f + .19f * r.strength);
            if (t >= 1 || r.strength < .32f)
                continue;
            // Two jets rise from the hand entry, separate, then fall under gravity.
            int fans = r.strength > 1 ? 5 : 2;
            for (int j = 0; j < fans; j++) {
                float a = 2 * pi * j / fans + .57f;
                float speed = .23f + .43f * r.strength;
                float reach = (.08f + .61f * t) * speed;
                V point = cam.transform({x + reach * std::cos(a), -.439f, z + reach * std::sin(a)});
                float height = 4 * t * (1 - t) * (.27f + .17f * (j % 3)) * r.strength;
                float span = (.082f + .052f * t) * r.strength;
                float skew = std::cos(a) * .21f * t;
                auto corner = [&](float dx, float h) {
                    return V{point.x + dx * span + h * skew, point.y - h * height * cam.cp,
                             point.z - h * height * cam.sp};
                };
                foam(corner(-1, 1), corner(1, 1), corner(1, 0), corner(-1, 0), true,
                     light(33, 26) - t * 9);
            }
        }
    }
    void impact(const Impact &hit) {
        if (hit.remaining <= 0 || hit.strength < .18f || hit.kind == ImpactKind::Pedestrian ||
            !cam.visible(hit.position.x, hit.position.z, 2, 23))
            return;
        const float age = .34f - hit.remaining;
        const float base = terrain(hit.position.x,hit.position.z)+.41f;
        for (int i = 0; i < 5 && f.bytes_used()<42700; i++) {
            auto at = [&](float t) {
                float k = (i-2)*.53f, length = (.15f+t*3.8f)*hit.strength;
                float x = hit.position.x+length*(hit.direction.z*k-hit.direction.x);
                float z = hit.position.z-length*(hit.direction.x*k+hit.direction.z);
                float y = base+t*(1.17f+.59f*((i*3)%5)-4.9f*t);
                return cam.transform({x,std::max(terrain(x,z)+.023f,y),z});
            };
            V head = at(age+.014f), tail = at(std::max(0.f,age-.046f));
            if (head.z<nearPlane || tail.z<nearPlane) continue;
            float x = tail.y*head.z-head.y*tail.z, y = head.x*tail.z-tail.x*head.z;
            float r = std::max(.01f+.036f*hit.remaining,.71f*head.z/focal) /
                      std::sqrt(std::max(.000001f,x*x+y*y));
            x *= r; y *= r;
            float light = 26.f+59.f*hit.remaining;
            MeshVertex m[] = {{{tail.x-x*.4f,tail.y-y*.4f,tail.z},37.5f,193.5f,17},
                              {{head.x-x,head.y-y,head.z},52.5f,193.5f,light},
                              {{head.x+x,head.y+y,head.z},52.5f,208.5f,light},
                              {{tail.x+x*.4f,tail.y+y*.4f,tail.z},37.5f,208.5f,17}};
            Wire out[10];
            auto size = project.project_polygon(m, out);
            if (size && *size >= 3)
                precise(TYRE,out,*size,{.transparent_index0=true,.lit_palette=true,.blend_75=true});
        }
    }
    void records() {
        for (int i = 0; i < recordCount; i++) {
            const auto p = recordSpots[i];
            if ((w.records & (1 << i)) || !cam.visible(p.x, p.z, .54f, 17))
                continue;
            const float h = floorHeight(p) + .94f + .08f * std::sin(view.elapsed * 3);
            float a = view.elapsed * 2.2f + i;
            float dx = std::cos(a), dz = std::sin(a);
            // The record really turns in world space. Its alpha-tested
            // silhouette, grooves and foil label share one depth surface.
            auto at = [&](float x, float y) {
                return cam.transform({p.x + dx * x, h + y, p.z + dz * x});
            };
            constexpr float r = .407f, u = vinylX + .5f, v = vinylY + .5f;
            constexpr float U = vinylX + vinylSide - .5f, V1 = vinylY + vinylSide - .5f;
            MeshVertex plate[] = {{at(-r, r), u, v, 30}, {at(r, r), U, v, 30},
                                  {at(r, -r), U, V1, 23}, {at(-r, -r), u, V1, 23}};
            Wire out[10];
            auto n = project.project_polygon(plate, out).value_or(0);
            if (n >= 3) {
                centerUV(GLASS, out, n);
                precise(GLASS, out, n, {.transparent_index0 = true, .lit_palette = true});
            }
        }
    }
    // Two reflective lines mark the active bay. The same clipped, depth-tested
    // path as road paint keeps them behind cars and street furniture.
    void busBay(Vec stop) {
        if (!cam.visible(stop.x, stop.z, 4, 24))
            return;
        bool north = w.stopIndex() == 0;
        for (int side : {-1, 1}) {
            MeshVertex strip[4];
            for (int k = 0; k < 4; ++k) {
                float a = (k < 2 ? -1.f : 1.f) * 2.72f;
                float b = side * (k == 0 || k == 3 ? 1.42f : 1.57f);
                float x = stop.x + (north ? b : a), z = stop.z + (north ? a : b);
                strip[k] = {cam.transform({x, terrain(x, z) + .026f, z}), k < 2 ? 0.f : 64.f,
                            k == 0 || k == 3 ? 0.f : 32.f, 37};
            }
            Wire out[10];
            auto n = project.project_polygon(strip, out);
            if (n && *n >= 3)
                precise(TAPE, out, *n);
        }
    }
    // Front and return faces share their edges. A rung has a visible top
    // when looking down from the deck. Use the same pitch as the foot IK.
    void roofAccess() {
        for (const auto &ladder:roofLadders) {
            auto [x,z]=ladder.wall;
            const bool showLadder = cam.visible(x, z, 4, 34);
            float base=bodyHeight(ladder.bottom()), top=ladder.deckHeight;
            float face=z+.212f;
            auto quad=[&](V a,V b,V c,V d,Material mat,int shade) {
                float l=light(shade,shade-8);
                MeshVertex m[]={{cam.transform(a),4,4,l},{cam.transform(b),60,4,l},
                                {cam.transform(c),60,59,l},{cam.transform(d),4,59,l}};
                Wire out[10];
                if (auto n=project.project_polygon(m,out); n && *n>=3)
                    precise(mat,out,*n);
            };
            int index=int(&ladder-roofLadders);
            if (w.roofSupport() == index && !(w.roofLookouts & (1u << index))) {
                const Vec mark = ladder.lookout();
                const float y = top + 1.05f + .08f * std::sin(view.elapsed * 3);
                auto at = [&](float u, float v) -> V { return {mark.x + cam.c*u, y + v, mark.z - cam.s*u}; };
                quad(at(0, -.32f), at(.25f, 0), at(0, .32f), at(-.25f, 0), TAPE, 34);
            }
            if (!showLadder)
                continue;
            if (cam.eye.y>top && w.supplyTime[index]<=0) {
                auto p=ladder.supply();
                float y=top+.69f+.057f*std::sin(view.elapsed*3);
                // A world-space first-aid cross or a vest silhouette. Separate
                // strips with common edges avoid overlapping transparent quads.
                auto patch=[&](float x0,float x1,float y0,float y1) {
                    auto at=[&](float u,float v)->V {return {p.x+cam.c*u,y+v,p.z-cam.s*u};};
                    quad(at(x0,y0),at(x1,y0),at(x1,y1),at(x0,y1),index ? IRON : LAMP,32);
                };
                if (index) {
                    patch(-.24f,.24f,-.26f,.13f);
                    patch(-.24f,-.105f,.13f,.29f);
                    patch(.105f,.24f,.13f,.29f);
                } else {
                    patch(-.29f,.29f,-.095f,.095f);
                    patch(-.095f,.095f,.095f,.29f);
                    patch(-.095f,.095f,-.29f,-.095f);
                }
            }
            bool near=cam.distance(ladder.wall)<12;
            for (float dx:{-.405f,.405f}) {
                float left=x+dx-.040f,right=left+.08f, low=base+.05f, high=top+.86f;
                quad({left,low,face},{right,low,face},{right,high,face},{left,high,face},TAPE,30);
                float side=cam.eye.x<left ? left : right;
                if (near) {
                    quad({side,low,face},{side,low,face-.09f},{side,high,face-.09f},{side,high,face},IRON,17);
                    quad({left,high,face},{right,high,face},{right,high,face-.09f},{left,high,face-.09f},TAPE,32);
                    quad({left,top,face-.09f},{right,top,face-.09f},{right,high,face-.09f},{left,high,face-.09f},TAPE,23);
                }
            }
            int count=ladder.rungs();
            for (int i=1;i<=count;++i) {
                float height=base+i*(top-base)/count;
                float left=x-.365f,right=x+.365f;
                quad({left,height-.055f,face},{right,height-.055f,face},{right,height,face},{left,height,face},IRON,26);
                if (near) {
                    float y=cam.eye.y>height ? height : height-.055f;
                    quad({left,y,face},{right,y,face},{right,y,face-.115f},{left,y,face-.115f},TAPE,27);
                }
            }
        }
    }
    void marker(Vec t) {
        int room = indoors(t);
        if (room >= 0 && indoors(w.player.pos) != room) {
            auto b = rooms[room];
            t = {b.x1 + .45f, room == 0 ? 45.5f : -38.5f};
        } else if (room >= 0 && floorHeight(t) > 2 && floorHeight(w.player.pos) < .2f) {
            auto l = lofts[room];
            t = {l.toe, (l.stairNorth + l.stairSouth) * .5f};
        }
        if (!cam.visible(t.x, t.z, 1, 43))
            return;
        float h = floorHeight(t) + 1.91f + .098f * std::sin(view.elapsed * 3);
        float size = clamp(cam.distance(t) * .035f, .29f, .86f);
        V bottom{t.x, h, t.z};
        V a{t.x - cam.c * size, h + size, t.z + cam.s * size},
            b{t.x + cam.c * size, h + size, t.z - cam.s * size};
        MeshVertex m[] = {{cam.transform(a), 0, 0, brightest},
                          {cam.transform(b), 64, 0, brightest},
                          {cam.transform(bottom), 32, 64, 36}};
        Wire output[10];
        auto count = project.project_polygon(m, output);
        if (count && *count >= 3)
            precise(TAPE, output, *count);
    }
    // All surface light and steam uses the scene depth buffer. Only a small
    // luminous core is additive, rejected against the street's occlusion bins.
    // Draw after opaque surfaces. One converging pool anchored to the
    // bumper, two short broken reflections below the rear lamps in rain.
    // Use the terrain and collision footprint, including on the hill road.
    void roadLights() {
        if (!w.driving || w.car.wreck || w.car.fire || f.bytes_used() > 44400u)
            return;
        const float dusk = clamp(1.35f*(1-sun) + .13f*w.story.weather(), 0.f, 1.f);
        // A compact red core cut from the lamp atlas, clipped and depth
        // tested like a particle. It cannot shine through a wall or cabin.
        if (tailPower>.035f) for (auto q:rearLens) {
            if (q.z < .32f) continue;
            const float rx=.090f+.056f*tailPower, ry=.42f*rx;
            const float u=lensU+8.f, v=lensV+4.f;
            const float gain=13.f+25.f*tailPower;
            MeshVertex card[] = {{{q.x-rx,q.y-ry,q.z},u-7.5f,v-3.5f,gain},
                                 {{q.x+rx,q.y-ry,q.z},u+7.5f,v-3.5f,gain},
                                 {{q.x+rx,q.y+ry,q.z},u+7.5f,v+3.5f,gain},
                                 {{q.x-rx,q.y+ry,q.z},u-7.5f,v+3.5f,gain}};
            Wire out[10];
            if (auto n=project.project_polygon(card,out); n && *n>=3)
                precise(GLASS,out,*n,{.transparent_index0=true,.lit_palette=true,.blend_75=true});
        }
        if (!view.graphics.lighting || dusk < .18f) return;
        const Pose pose(w.car);
        const auto dims = detail::bodySize(w.model);
        auto ground = [&](float x, float z) {
            auto p = pose(x,0,z);
            p.y = terrain(p.x,p.z)+.046f;
            return cam.transform(p);
        };
        auto projectLight = [&](Material mat, float u, float v, float du, float dv,
                                float x, float z, float reach, float start, float end, float gain) {
            MeshVertex patch[] = {{ground(x-start,z),u,v,gain},
                                  {ground(x+start,z),u+du,v,gain},
                                  {ground(x+end,z+reach),u+du,v+dv,gain},
                                  {ground(x-end,z+reach),u,v+dv,gain}};
            Wire out[10];
            if (auto n = project.project_polygon(patch,out); n && *n >= 3)
                precise(mat,out,*n,{.transparent_index0=true,.lit_palette=true,.blend_75=true});
        };
        if (w.lowBeam()) {
            const float length = harbour3d::LowBeam::range(7.3f, [&](float d) {
                const auto p = pose(0,0,dims.front+d);
                return detail::terrainFree({p.x,p.z},.56f);
            });
            if (length > .9f)
                projectLight(MAP,beamU+.5f,beamV+.5f,beamWidth-1,beamRows-1,
                             0,dims.front,length,1.14f,1.14f+.23f*length,
                             10+14*dusk*(1-.74f*w.car.frontDamage));
        }
        const float braking=w.stopLamp.emission(w.car.rearDamage);
        if ((!w.lightsOn() && braking <= .035f) || !view.graphics.reflections ||
            view.driverView(w) || !w.story.weather() || w.car.rearDamage >= .83f)
            return;
        for (int side : {-1,1}) {
            auto p = pose(side*.61f,0,-dims.rear-.73f);
            if (detail::terrainFree({p.x,p.z},.34f))
                projectLight(GLASS,streakU+.5f,streakV+.5f,streakWidth-1,streakHeight-1,
                             side*.61f,-dims.rear+.06f,-1.02f-.54f*braking,.17f,.265f,
                             14.f+7*dusk*(1-w.car.rearDamage)+11*braking);
        }
    }
    void atmosphere() {
        const bool film = view.film.playing();
        const unsigned limit = w.story.showing     ? 38300
                               : film              ? 42100
                               : w.story.weather() ? 42500
                                                   : 44300;
        if (f.bytes_used() >= limit || (!w.story.showing && detail::sheltered({cam.eye.x, cam.eye.z})))
            return;
        auto patch = [&](Effect fx, V a, V b, V c, V d, float brightness) {
            if (f.bytes_used() >= limit)
                return;
            const float x = effectX(fx) + .5f, y = effectY(fx) + .5f;
            MeshVertex m[] = {{a, x, y, brightness},
                              {b, x + 31, y, brightness},
                              {c, x + 31, y + 31, brightness},
                              {d, x, y + 31, brightness}};
            Wire clipped[10];
            if (auto count = project.project_polygon(m, clipped); count && *count >= 3)
                precise(SHADOW, clipped, *count,
                        {.transparent_index0 = true, .lit_palette = true, .blend_75 = true});
        };
        auto plume = [&](V base, float rise, float drift, int count) {
            if (!view.graphics.particles) return;
            if (!cam.visible(base.x, base.z, 1, 15))
                return;
            for (int i = 0; i < count; ++i) {
                float phase = view.elapsed * .66f + i * .34f;
                float s = phase - std::floor(phase);
                V p = cam.transform(
                    {base.x + drift * s * s, base.y + rise * s, base.z + .12f * std::sin(6 * s + i)});
                if (p.z < .46f)
                    continue;
                float r = .086f + .16f * s, h = r * 1.39f;
                patch(Vapour, {p.x - r, p.y - h, p.z}, {p.x + r, p.y - h, p.z}, {p.x + r, p.y + h, p.z},
                      {p.x - r, p.y + h, p.z}, 31 - 20 * s);
            }
        };
        if (w.story.showing) {
            Stage st(w);
            if (w.story.beat().set == shift::Stall || w.story.node == shift::Soup)
                plume(st.at(0, 1.14f, 1.19f), .46f, .13f, 3);
            if (w.story.sheltered())
                return;
        } else if (abs(cam.eye.x + 22) < 14 && abs(cam.eye.z - 20) < 15)
            plume({-21.943f, 1.31f, 18.19f}, .88f, .25f, 3);
        if (!w.story.showing && w.chapter >= 9 && cam.eye.x > 101)
            plume({118.33f, terrain(118.33f, -18.71f) + 4.17f, -18.71f}, 1.11f, -.84f, 3);
        if (!view.graphics.lighting || (sun > .975f && w.talk != Conversation::Restored && !w.story.weather()))
            return;
        const float strength = clamp((1 - sun) * 1.48f + .15f * w.story.weather(), 0.f, 1.f);
        const int weather = w.story.weather();
        const bool mist = weather >= 2;
        const uint8_t lightPage = mist ? GLASS : SHADOW;
        pxa::game::Sprite sprites[14];
        unsigned count = 0;
        V emitter{};
        float closest = 13.f;
        Effect tint = Sodium;
        auto motes = [&] {
            if (!view.graphics.particles || closest >= 13.f || strength < .2f || f.bytes_used()+400u >= limit)
                return;
            const float fade = strength * std::min(1.f, (13.f-closest)*.36f);
            float seed = emitter.x*.17f + emitter.z*.31f;
            for (unsigned i = 0; i < (view.scale == 1 ? 3u : 5u); ++i) {
                const auto m = harbour3d::LightMote::drift(view.elapsed, i, seed);
                float energy = m.energy*fade;
                if (energy < .12f)
                    continue;
                V p = cam.transform({emitter.x+m.x, emitter.y+m.y, emitter.z+m.z});
                if (p.z < .64f)
                    continue;
                // A small luminous fleck cut from the core of the lamp atlas.
                // Test the scene depth and leave it intact for the rain pass.
                const float r = clamp(.027f*focal/p.z, .72f, 1.52f)*p.z/focal;
                const float h = weather >= 2 ? r*1.75f : r;
                const float u = effectX(tint)+16.f, v = effectY(tint)+16.f;
                const float power = 10.f+27.f*energy;
                MeshVertex card[] = {{{p.x-r,p.y-h,p.z},u-3,v-3,power},
                                     {{p.x+r,p.y-h,p.z},u+3,v-3,power},
                                     {{p.x+r,p.y+h,p.z},u+3,v+3,power},
                                     {{p.x-r,p.y+h,p.z},u-3,v+3,power}};
                Wire out[10];
                if (auto n = project.project_polygon(card,out); n && *n >= 3)
                    precise(SHADOW,out,*n,{.lit_palette=true,.blend_75=true});
            }
        };
        auto lightAt = [&](V p, Effect color, float radius, bool wet = false, float spark = 0.f) {
            if (count >= std::size(sprites) || !cam.visible(p.x, p.z, 1, 33))
                return;
            const float dx = p.x - cam.eye.x, dz = p.z - cam.eye.z;
            const float depth = dx * cam.s + dz * cam.c;
            if (depth < (spark ? .35f : 1.3f))
                return;
            const int bin = clamp(int(16 + 16 * (dx * cam.c - dz * cam.s) / depth), 0, bins - 1);
            if (hasStreet && depth > wallDepth[bin] + .25f)
                return;
            if (view.graphics.reflections && wet && weather && strength > .18f && depth < 23 && cam.eye.y > .2f && cam.eye.y < 7) {
                // Keep the reflection on the pavement between the light and
                // the observer. This band is interrupted by cars and feet.
                float distance = std::sqrt(dx * dx + dz * dz);
                if (distance < .01f)
                    return;
                float ax = dx / distance, az = dz / distance;
                float extent = std::min(1.95f, distance * (.18f + .04f * weather));
                float base = terrain(p.x, p.z);
                float reach = std::min(
                    distance * (p.y - base) / std::max(1.f, cam.eye.y + p.y - 2 * base), extent * 1.06f);
                float x = p.x - ax * reach, z = p.z - az * reach;
                float width = .26f + extent * .14f;
                auto corner = [&](float a, float b) {
                    float X = x + ax * b * extent + az * a * width,
                          Z = z + az * b * extent - ax * a * width;
                    return cam.transform({X, terrain(X, Z) + .018f, Z});
                };
                patch(Effect(WetRed + color), corner(-1, 1), corner(1, 1), corner(1, -1), corner(-1, -1),
                      8 + strength * 9 + 2 * weather);
            }
            if (film && view.film.current().shot != Harbour && !view.film.prologue() && !spark)
                return;
            auto v = cam.transform(p);
            if (v.z < (spark ? .35f : 1.f))
                return;
            float gain = std::max(strength, spark);
            if (mist)
                gain *= 1.f + (.09f * weather + .18f) * std::min(1.f, depth * .14f);
            int r = std::min((mist ? 28 : 23) * view.scale, int(focal * radius * gain / v.z + .5f));
            if (r < 2)
                return;
            int x = int(width * .5f + focal * v.x / v.z), y = int(height * .5f + focal * v.y / v.z);
            if (x < 0 || x >= width || y < 0 || y >= height)
                return;
            // Prevent a distant sign from shining through the avatar.
            if (!w.story.showing && !film && cam.arm > 0 && depth > cam.arm &&
                abs(x - width / 2) < (w.driving ? 19 : 9) * height / 120 &&
                y > (w.driving ? 56 : 48) * height / 120)
                return;
            if (!spark && v.z < closest && radius >= .45f) {
                closest = v.z;
                emitter = p;
                tint = color;
            }
            sprites[count++] = {int16_t(x - r),
                                int16_t(y - r),
                                uint16_t(2 * r),
                                uint16_t(2 * r),
                                uint16_t(mist ? haloU(color) : effectX(color)),
                                uint16_t(mist ? haloV(color) : effectY(color)),
                                uint16_t(mist ? haloSide : 32),
                                uint16_t(mist ? haloSide : 32)};
        };
        if (w.story.showing) {
            Stage stage(w);
            if (stage.hold())
                lightAt(stage.at(.47f, 2.51f, 2.13f), Sodium, .54f, false);
            else if (w.story.underway())
                lightAt(stage.at(0, 2.212f, .82f), Sodium, .34f);
            else if (w.story.beat().set == shift::Boat)
                lightAt(stage.at(0, 2.4f, 1.39f), Sodium, .48f, true);
            if (stage.cutaway && stage.bus) {
                // The original van has a matching pair. Follow the actual
                // bumper, including the two-car comparison at West Quay.
                auto lamps = [&](bool original, bool broken) {
                    Actor a = stage.minibus(original);
                    for (int side : {-1, 1})
                        if (side < 0 || !broken)
                            lightAt(Pose(a)(side * .648f, stage.ground + .682f, -2.05f), NeonRed,
                                    .32f, true);
                };
                lamps(false, w.story.node != shift::Horn);
                if (w.story.node == shift::Match)
                    lamps(true, false);
            }
            // Do not project street lamps from the free-roam map onto a set.
            motes();
            if (count && f.bytes_used() < limit)
                f.sprites({lightPage}, {sprites, count}, {.additive = true});
            return;
        }
        if (abs(cam.eye.x + 16) < 32 && cam.eye.z > -14 && cam.eye.z < 55) {
            lightAt({-20.18f, 3.55f, 17.68f}, NeonRed, 1.42f, true);
            lightAt({-20.18f, 5.56f, 17.68f}, NeonRed, 1.05f);
            lightAt({-22.04f, 2.33f, 16.36f}, Sodium, .65f, true);
            for (float z : {15.30f, 19.86f, 22.18f})
                lightAt({-22.09f, 2.09f, z}, Sodium, .35f);
            lightAt({-19.96f, 2.64f, 23.74f}, NeonRed, .53f, true);
        }
        if (w.pierLights && (!view.film.restoring() || view.film.fraction() >= .69f) && cam.eye.z > 8 && abs(cam.eye.x + 16) < 34) {
            for (float x : {-22.525f, -9.625f})
                lightAt({x, 4.94f, 41.91f}, IceBlue, 1.31f, true);
            if (film && view.film.line == sceneId::Relit && view.film.time >= 0 &&
                view.film.time < .48f) {
                float pulse = 1.f - view.film.time / .48f;
                lightAt({-9.04f, 1.3f, 41.82f}, IceBlue, .32f, false, pulse);
            }
        }
        if (cam.eye.z > 24.55f && abs(cam.eye.x - 13) < 26)
            for (float x : {10.88f, 15.09f})
                lightAt({x, 2.41f, 24.62f}, x < 13 ? NeonRed : IceBlue, .83f, true);
        if (cam.eye.x > 87 && cam.eye.x < 117.6f)
            lightAt({117.48f, terrain(117.48f, -18) + 2.24f, -18}, w.chapter >= 9 ? Sodium : IceBlue,
                    .71f, true);
        if (cam.eye.x < -105 && cam.eye.z < -53)
            lightAt({-105.1f, 5.3f, -84.2f}, Sodium, .74f);
        for (float x : lampColumns)
            if (abs(cam.eye.x - x) < 25)
                for (float z : lampRows)
                    if (abs(cam.eye.z - z) < 31 && lampOn(x,z))
                        lightAt({x, terrain(x, z) + 4.96f, z}, Sodium, 1.06f, true);
        motes();
        if (count && f.bytes_used() < limit)
            f.sprites({lightPage}, {sprites, count}, {.additive = true});
    }
#include "night_scene.inc"
    void paint() {
        planDistrict(w, view, cam);
        sky();
        if (w.story.showing) {
            filmNight();
            return;
        }
        if (view.film.playing()) {
            auto &film = view.film;
            bool insert = film.line == sceneId::Waybill + 1 || film.line == sceneId::ColdStore ||
                          film.line == sceneId::MarketFile + 1;
            bool onPier = film.current().shot == Harbour || insert;
            auto actor = film.actor(w);
            bool together = film.contact >= 0;
            auto partner = together ? film.partner() : Actor{};
            if (!onPier) {
                person(actor, true, 0);
                if (together)
                    person(partner, false, film.contact == 0 ? 3 : film.contact == 1 ? 0 : 2);
            }
            streetCars(nullptr);
            fixtures();
            city();
            if (!onPier) {
                shadow(actor, false, true);
                if (together)
                    shadow(partner, false);
            }
            atmosphere();
            return;
        }
        blockers();
        const auto player = view.actor(w);
        const Rider rider = view.transit > 0 ? Rider{} : w.rider();
        activeDoor = view.transit > 0 ? view.door : rider.door;
        const bool onFoot = cam.arm > 0 && (view.transit > 0 ? view.carBlend < .905f : !w.driving);
        if (onFoot)
            person(player, true, 0);
        if (w.sailing) {
            auto boat=w.workboat();
            auto p=Pose(boat)(.90f,.16f,2.08f);
            rig::Pose pilot;
            Actor driver{{p.x,p.z},boat.yaw,0};
            Model helm(*this,driver);
            helm.base=.16f;
            helm.eyeHeight=cam.eye.y-.16f;
            pilot.walk(driver,view.elapsed,0,0,0,nullptr,false);
            for (int i=0;i<2;++i) pilot.grip(i,.51f,1.71f,0);
            mesh(helm,pilot,rig::distantPoints,rig::distantPolys,light(25,19),2);
        }
        bool simpleBike = false;
        if (!w.sailing && cam.visible(w.bike.frame.pos.x, w.bike.frame.pos.z, 1.5f, 15) &&
            (w.bike.riding ? onFoot : !streetHidden(w.bike.frame.pos, .8f))) {
            Model frame(*this, w.bike.frame);
            rig::Pose hardware;
            rig::RoadPose slope(w);
            hardware.roadster(w.bike, view.saddle);
            frame.slope = &slope;
            frame.base = slope.base;
            frame.eyeHeight = cam.eye.y - slope.base;
            if (w.bike.riding || cam.distance(w.bike.frame.pos)<10) {
                simpleBike = view.graphics.shadows == ShadowMode::Simple;
                if (view.graphics.shadows == ShadowMode::Full) castBicycle(frame,hardware);
            }
            // At a projected wheel diameter below about 30 pixels the
            // thin spokes alias. Keep the full rig while riding or mounting.
            static harbour3d::MeshLod bikeLod;
            const float bikeRange = clamp(.672f * lodFocal / 39.f, 2.9f, 4.8f);
            if (w.bike.riding || view.saddle != 0)
                bikeLod.level = 0;
            else
                bikeLod.far(cam.distance(w.bike.frame.pos), bikeRange, .32f);
            if (bikeLod.level)
                mesh(frame, hardware, rig::bicycleFarPoints, rig::bicycleFarPolys, light(28,19),0,false,true);
            else
                mesh(frame, hardware, rig::bicyclePoints, rig::bicyclePolys, light(28,19),0,false,true);
        }
        streetRole=true;
        for (auto &e:w.castAway)
            if(e.active && cam.visible(e.actor.pos.x,e.actor.pos.z,1,15)) {
                castMember(e.actor,e.role);
            }
        streetRole=false;
        evacuation();
        if (w.inCase() && cam.visible(World::clue.x, World::clue.z, 1, 16)) {
            Actor desk{World::clue, 1.57f, 0};
            stageProp(desk, rig::stoolPoints, rig::stoolPolys);
            stageProp(desk, rig::logbookPoints, rig::logbookPolys, .486f);
        }
        if (w.inCase() && w.trail.phase >= World::Sneak &&
            cam.visible(World::seal.x, World::seal.z, 1, 16)) {
            Actor cache{World::seal, 1.57f, 0};
            stageProp(cache, rig::fishTubPoints, rig::fishTubPolys);
            stageProp(cache, rig::workSlipPoints, rig::workSlipPolys, .516f);
        }
        if (w.inCase() && w.trail.phase >= World::Sneak) {
            person(w.trail.runner, false, 1);
        }
        if (cam.distance(World::clerk.pos) < 17) {
            person(World::clerk, false, 0);
        }
        if (view.driverView(w))
            cabin(w.car, w.model, true, 0, w.frontSteer, w.speed);
        else if (!w.driving || cam.arm > 0)
            vehicle(w.car, 0);
        if (rider.visible)
            person(rider.actor, false, rider.style, &rider);
        if (w.nightRoute() && w.story.node == shift::Escort)
            person(w.follower, false, 4);
        if (w.nightRoute() && (w.story.node == shift::Follow || w.story.node == shift::Match)) {
            const bool chase = w.story.node == shift::Follow;
            float t = w.story.run;
            Actor target = chase ? Actor{{std::min(41.f, -13.f + 4.8f * t), 32.2f}, pi / 2, t * 10}
                                 : Actor{{std::max(-53.f, 33.f - 5.f * t), 31.f}, -pi / 2, t * 11};
            if (cam.visible(target.pos.x, target.pos.z, 3, 23))
                stageBus(target, true, true);
        }
        if (w.afterStop > 0)
            person(w.departed.actor, false, w.departed.style);
        for (int i = 0; i < 3; i++)
            if (w.atPost(i)) {
                auto &a = i == 0 && w.chapter == 0 ? detail::tongInside : cast[i];
                person(a, false, i == 0 ? 3 : i == 1 ? 0 : 2, nullptr, 0, i);
            }
        for (int i = 0; i < int(std::size(detail::shops)); ++i) {
            const auto &s = detail::shops[i];
            auto &staff = w.staff[i];
            Vec p = staff.actor.pos;
            if (detail::shopAt({cam.eye.x, cam.eye.z}) == i || (cam.eye.x - s.front()) * s.side > 0) {
                if (DoorView(s, cam.eye).sees(p, .5f))
                    person(staff.actor, false, i ? 4 : 3, nullptr, staff.response, int(std::size(cast))+i);
            }
        }
        for (int i = 0; i < fleetCount; i++)
            vehicle(w.traffic[i], i + 1);
        // Estimate demand before choosing any extra LOD. An already cheaper
        // crowd must not promote itself on the following frame.
        unsigned nearby=0;
        for (int i=0;i<crowd;++i) {
            const auto &a=w.people[i];
            if (w.active(i) && cam.visible(a.pos.x,a.pos.z,1,17) && !streetHidden(a.pos,1.05f))
                nearby |= 1u<<i;
        }
        static harbour3d::SceneLoad crowdLoad;
        crowded = crowdLoad.update(unsigned(f.bytes_used())+2300u*std::popcount(nearby),26000,22100);
        for (;nearby;nearby&=nearby-1) {
            int i=std::countr_zero(nearby);
            person(w.people[i], false, i,nullptr,0,-1,true);
        }
        if (w.nightRoute() && w.onDeck() && cam.distance({19,104}) < 16) {
            auto cart = w.dolly();
            stageProp(cart, rig::dollyPoints, rig::dollyPolys);

        }
        if (w.navigation == Minibus && w.driving && w.model == CarType::Shuttle)
            busBay(w.lineGoal());
        roofAccess();
        records();
        if (!w.sailing) marker(w.guidedGoal());
        if (w.completed() && w.story.node == shift::Free && w.navigation == Story && w.freeRoam()) {
            for (int i = shift::Toy; i < shift::sideEnd; ++i) {
                auto &b = shift::beats[i];
                Vec at{b.x, b.z};
                if (!w.story.has(shift::Side << (i - shift::Toy)) && cam.distance(at) < 22)
                    marker(at);
            }
        }
        if (w.gate < 0 && w.driving && w.player.pos.z < -42)
            marker(gates[0]);
        if (!w.chapter && w.navigation != Story && cam.distance(cast[0].pos) < 19)
            marker(cast[0].pos);
        impact(w.carImpact);
        for (auto &hit : w.trafficImpact)
            impact(hit);
        if (view.graphics.particles) debris();
        ripples();
        fixtures();
        fireEffects(w.car);
        for (auto &a : w.traffic)
            fireEffects(a);
        city();
        streetSeams();
        if (simpleBike || (walkers[1].stamp.count && !drawStamp(1)))
            shadow(w.bike.frame,false);
        if (view.graphics.particles) particles();
        if (onFoot && !w.sailing && !(simpleBike && w.bike.riding) &&
            w.move != Move::Swim && w.move != Move::Ladder && w.move != Move::Dive)
            shadow(player, false, true);
        if (visibleCars & 1u)
            shadow(w.car, true, true, w.model);
        for (int i=0;i<numPeople;++i)
            shadow(Actor{pedestrians[i].root,0,0},false,false,CarType::Coupe,&pedestrians[i]);
        for (int i=0; i<fleetCount; ++i)
            if (visibleCars & (2u<<i))
                shadow(w.traffic[i], true, false, w.fleet[i]);
        roadLights();
        atmosphere();
        rain();
    }
};
} // namespace
unsigned replayedGroups() { return groupHits; }
unsigned expandSceneCache(harbour3d::MemoryBudget &memory) {
    auto previous=memory.storage.size();
    if (streetBatches.bind(memory,std::size(districtGroups),1024))
        Painter::parkedFleet.bind(memory,fleetCount);
    streetMaterials.bind(memory,districtFaceCount);
    return unsigned(previous-memory.storage.size());
}
unsigned expandProjectionCache(std::span<std::byte> memory) {
    constexpr unsigned bytes = cityPoints * (sizeof(Projected) + sizeof(uint16_t));
    if (memory.size() < bytes || reinterpret_cast<uintptr_t>(memory.data()) % alignof(Projected))
        return 0;
    fullProjection = reinterpret_cast<Projected *>(memory.data());
    fullStamps = reinterpret_cast<uint16_t *>(memory.data() + cityPoints * sizeof(Projected));
    std::fill_n(fullStamps, cityPoints, 0);
    return bytes;
}
void prepareDistrict(const World &w, const View &v) {
    planDistrict(w, v, Camera(w, v));
}
void scene(pxa::game::Frame &f, const World &w, const View &v, pxa::game::Renderer *renderer) {
    streetTiles.beginFrame();
    if (v.largeMap && w.talk == Conversation::None) {
        f.clear({0x0905});
        return;
    }
    if (w.talk != Conversation::None && v.film.end && !v.film.playing() && !v.paused) {
        View hold = v;
        hold.film.line = hold.film.end - 1;
        hold.film.time = hold.film.duration();
        Painter(f, w, hold, renderer).paint();
    } else
        Painter(f, w, v, renderer).paint();
    if (v.graphics.edgeAA && !v.paused && f.bytes_used() < 46800u)
        harbour3d::smoothForeground(f, v.width(), v.height(), w.story.showing || v.film.playing());
}
} // namespace tide
