#pragma once

#include <algorithm>
#include <cmath>
#include <iterator>
#include "../harbour3d/include/harbour3d/buildings.hpp"
#include "../harbour3d/include/harbour3d/blockmap.hpp"
#include "../harbour3d/include/harbour3d/vehicle.hpp"
#include "../harbour3d/include/harbour3d/lighting.hpp"
#include "../harbour3d/include/harbour3d/impact.hpp"
#include "night.hpp"

namespace tide {

using harbour3d::Vec;
using harbour3d::Block;
using Room = Block;

inline constexpr float westEdge = -149.0f;
inline constexpr float eastEdge = 149.0f;
inline constexpr float southEdge = -136.5f;
inline constexpr float nearShore = 56.0f;
inline constexpr float pierEnd = 69.0f;
inline constexpr float pierWest = -24.0f;
inline constexpr float pierEast = -8.0f;
inline constexpr float cargoWest = -131, cargoEast = -89, cargoEnd = 96;
inline constexpr float northEdge = 115;
inline constexpr Vec quayBerth{-4.4f,66.5f}, seaBerth{6.6f,102.5f};
inline bool launchFloor(Vec p, Vec berth, float r=0) {
    return std::abs(p.x-berth.x) <= 2.45f-r && p.z>=berth.z-2.78f+r && p.z<=berth.z+1.49f-r;
}
inline bool companionway(Vec p) {
    return p.x>=14.75f && p.x<=16.55f && p.z>=104.3f && p.z<108.62f;
}
inline bool lowerHold(Vec p) {
    return p.x>=14 && p.x<=24 && p.z>=108.62f && p.z<=114.8f;
}
inline bool boarding(Vec p, float r=0) {
    // The short gangway ends overlap the walkable decks by a foot radius.
    return launchFloor(p,quayBerth,r) || launchFloor(p,seaBerth,r) ||
        (p.x>=-8.6f && p.x<=-6.21f && std::abs(p.z-66.5f)<=.82f-r) ||
        (p.x>=8.4f && p.x<=14.6f && std::abs(p.z-102.5f)<=.82f-r) ||
        (p.x>=14+r && p.x<=24-r && p.z>=100.08f+r && p.z<=114.74f-r);
}
// A circle can cross either quay mouth without colliding with a fictitious
// seawall. Beyond the waterfront, each pier has its own width and length.
inline bool onLand(Vec p, float r = 0) {
    if (p.x - r < westEdge || p.x + r > eastEdge || p.z - r < southEdge)
        return false;
    return p.z + r <= nearShore || (p.z > 63 && r < .55f && boarding(p,r)) ||
           (p.x - r >= pierWest && p.x + r <= pierEast && p.z + r <= pierEnd) ||
           (p.x - r >= cargoWest && p.x + r <= cargoEast && p.z + r <= cargoEnd);
}
inline constexpr Vec pickup = {-35.0f, 46.0f};
inline constexpr Vec dropoff = {10.0f, -38.5f};
inline constexpr Vec pierLightSwitch = {-8.71f, 41.93f};

// Room footprints for roof drawing. Wall sections appear in blocks.
inline constexpr Room rooms[] = {
    {-43, 40, -27, 51, 6.45f, 2},
    {5, -43, 17, -34, 6.25f, 3},
};

// 0 housing, 1 mixed commercial/residential, 2 industrial, 3 shop, 4 civic/office.
inline constexpr Block blocks[] = {
    {-72, 39, -63, 46, 4.2f, 2},
    {37, 40, 47, 46, 4.5f, 2},
    {52, 40, 65, 47, 6.1f, 2},

    {-43, 40, -42.5f, 51, 6.45f, 2},
    {-42.5f, 40, -27.5f, 40.5f, 6.45f, 2},
    {-42.5f, 50.5f, -27.5f, 51, 6.45f, 2},
    {-27.5f, 40, -27, 43, 6.45f, 2},
    {-27.5f, 48, -27, 51, 6.45f, 2},

    {-72, 13, -63, 25, 6.5f, 0},
    {-71, -3, -62, 8, 9.0f, 0},
    {-46, 13, -22.35f, 24, 9.3f, 1},
    {-46, -3, -38, 8, 7.0f, 0},
    {-35, -3, -27, 8, 7.8f, 0},
    {-8.35f, 14, 6, 24, 8.5f, 1},
    {9, 14, 17, 24, 6.8f, 1},
    {-5, -3, 4, 9, 5.8f, 3},
    {8, -3, 17, 9, 11.0f, 4},
    {37, 15, 50, 25, 10.0f, 4},
    {55, 14, 70, 25, 9.2f, 0},
    {37, -3, 48, 10, 7.5f, 1},
    {52, -3, 70, 9, 12.4f, 4},

    {-71, -42, -63, -26, 7.8f, 0},
    {-46, -42, -37, -25, 6.5f, 0},
    {-33, -41, -26, -25, 8.2f, 0},
    {-5, -42, 2, -33, 7.0f, 0},
    {-5, -29, 16, -21, 9.8f, 1},
    {5, -43, 5.4f, -34, 6.25f, 3},
    {5.4f, -43, 16.6f, -42.6f, 6.25f, 3},
    {5.4f, -34.4f, 16.6f, -34, 6.25f, 3},
    {16.6f, -43, 17, -40, 6.25f, 3},
    {16.6f, -37, 17, -34, 6.25f, 3},
    {37, -42, 51, -23, 9.8f, 4},
    {55, -41, 70, -23, 8.5f, 0},

    {-72, -72, -63, -61, 7.4f, 0},
    {-45, -71, -28, -61, 9.0f, 0},
    {-5, -71, 5, -61, 6.0f, 3},
    {9, -71, 17, -61, 8.0f, 1},
    {37, -71, 52, -61, 8.4f, 1},
    {56, -71, 70, -61, 11.0f, 0},
};

// Freight quay in the west, the upper town in the east. Each block is also
// read by Blender, the minimap and the chase camera.
inline constexpr Block extensions[] = {
    {-146, 39, -119, 51, 5.7f, 0},   {-103, 39, -85, 50, 4.6f, 2},      {-144, 13, -118, 25, 7.8f, 0},
    {-103, 14, -94, 22, 3.1f, 1},    {-91, 14, -85, 22, 5.6f, 1},       {-145, -4, -124, 6, 4.2f, 1},
    {-102, -3, -85, 6, 6.9f, 0},     {-144, -41, -118, -21, 6.1f, 2},   {-104, -40, -86, -27, 3.8f, 1},
    {-146, -71, -119, -61, 7.3f, 0}, {-103, -71, -84, -62, 8.9f, 2},    {-144, -112, -119, -92, 4.9f, 1},
    {-103, -110, -86, -88, 6.3f, 0}, {-143, -135, -116, -127, 4.5f, 2}, {-102, -134, -83, -127, 4.3f, 0},
    {84, 39, 102, 52, 12.1f, 3},     {123, 39, 144, 52, 14.3f, 4},      {84, 14, 103, 25, 8.2f, 4},
    {119, 14, 130, 25, 6.9f, 5},     {134, 14, 145, 25, 12.2f, 4},      {84, -4, 102, 6, 17.f, 3},
    {119, -4, 145, 6, 5.1f, 5},      {83, -42, 102, -23, 9.2f, 4},      {127, -42, 145, -23, 13.7f, 3},
    {84, -71, 102, -61, 7.2f, 5},    {119, -71, 143, -62, 15.9f, 4},    {84, -109, 102, -88, 5.2f, 5},
    {119, -110, 145, -90, 16.3f, 3}, {84, -135, 102, -127, 5.9f, 3},    {118, -134, 144, -126, 8.8f, 5},
    {-128, 63, -118, 80, 6.3f, 0},   {-102, 64, -92, 80, 5.3f, 1},
};
inline constexpr Vec avenues[] = {{121, -25}, {121, -31}, {121, -37}, {121, -43}, {105, 47}, {115, 47},
                                  {105, 18},  {115, 18},  {87, -20},  {93, -20},  {99, -20}, {132, 10}};

// Shared with the Blender scene builder. The west end of each staircase
// meets a full-height, walkable mezzanine overlooking the ground floor.
struct Loft {
    float west, south, landing, north, toe, stairSouth, stairNorth, rise;
};
inline constexpr Loft lofts[] = {
    {-42.5f, 40.5f, -37.75f, 50.5f, -31.5f, 48.1f, 50.5f, 2.8f},
    {5.4f, -42.6f, 8.25f, -34.4f, 14.15f, -42.6f, -40.55f, 2.8f},
};
inline constexpr Vec bonus[] = {{-40.4f, 42.7f}, {7.1f, -36.1f}};
inline constexpr int stairCount = 16;
inline int indoors(Vec p) {
    for (int i = 0; i < 2; i++) {
        auto b = rooms[i];
        if (p.x > b.x0 && p.x < b.x1 && p.z > b.z0 && p.z < b.z1)
            return i;
    }
    return -1;
}
// The island climbs away from the waterfront. Junctions are level and
// both grades start on district mesh seams. See hillside() in Blender.
inline float hillRise(float z) {
    return std::clamp((-56.25f - z) * .16f, 0.f, 3.f) + std::clamp((-87.5f - z) * .17f, 0.f, 4.25f);
}
inline float terrain(float x, float z) {
    return std::clamp((x - 28.f) * .2f, 0.f, 1.6f) + hillRise(z);
}
inline bool highStreetSteps(Vec p) {
    return p.x >= -24.96f && p.x <= -22.96f && p.z < -87.5f && p.z >= -112.5f;
}
inline float floorHeight(Vec p) {
    if (p.z>63 && p.x>=-8.1f && p.x<-.9f && p.z<69)
        return .16f*std::clamp((p.x+8.06f)/1.15f,0.f,1.f);
    if (p.z>97 && p.x>=3 && p.x<=24.5f) {
        if (companionway(p))
            return 2.44f-.2f*std::floor((p.z-104.3f)/.36f);
        if (lowerHold(p)) return .04f;
        return .16f+2.28f*std::clamp((p.x-9.12f)/4.88f,0.f,1.f);
    }
    int i = indoors(p);
    if (i < 0) {
        if (highStreetSteps(p))
            return 3.f + .17f * std::ceil(-87.5f - p.z);
        return terrain(p.x, p.z);
    }
    auto l = lofts[i];
    if (p.x <= l.landing)
        return l.rise;
    if (p.z < l.stairSouth || p.z > l.stairNorth || p.x >= l.toe)
        return 0;
    return l.rise * (l.toe - p.x) / (l.toe - l.landing);
}
// Follow the continuous slope with the pelvis and camera. The feet use
// the individual risers from floorHeight, including the top landing.
inline float bodyHeight(Vec p) {
    if (companionway(p))
        return 2.44f-(p.z-104.3f)*2.4f/4.32f;
    if (!highStreetSteps(p))
        return floorHeight(p);
    float edge = std::min(-87.5f - p.z, p.z + 112.5f);
    return terrain(p.x, p.z) + .085f * std::clamp(edge * 2.f, 0.f, 1.f);
}
enum class Move { Walk, Jump, Vault, Sit, Rise, Dive, Swim, Ladder, RoofLadder, RoofDrop };
inline constexpr Vec bench{-4, 28.7f}, poolEntry{-8.73f, 62}, waterLadder{-7.43f, 62};
inline constexpr Vec garage{-42, -81};
inline constexpr Vec gates[] = {{-16, -81}, {-16, -119}, {27, -119}, {27, -81}};
inline constexpr float waterLevel = -.46f;
inline constexpr Vec taxiStand{-16, 27}, freightDepot{-110, -81};
inline constexpr Vec fareStops[] = {{110, 33}, {-110, -12}, {28, -119}, {-110, 60}};
inline constexpr Vec freightStops[] = {{-78, -52}, {78, -52}, {110, -81}};
inline constexpr Vec quayStops[] = {{-110, -12}, {-110, 33}, {-110, 87}};
static_assert(std::size(quayStops) == std::size(freightStops));
inline constexpr Vec recordSpots[] = {{-19, 11}, {-106, 33},  {-133, -84},
                                      {113, 9},  {107, -118}, {-13, 53}};
inline constexpr int recordCount = sizeof(recordSpots) / sizeof(Vec);
enum Route {
    Story,
    TaxiRun,
    Freight,
    Vinyl,
    Circuit,
    Workshop,
    Parcel,
    Medic,
    Salvage,
    Inspection,
    Bicycle,
    PaperTrail,
    Minibus,
    Generator
};
inline constexpr int navCount = Generator;
// One turn at the foot of the market hill, then west along the waterfront.
// The two termini are also the dispatch points for the opposite shift.
inline constexpr Vec lineStops[] = {
    {23.4f, 18.7f}, {23.4f, 33.f}, {7.5f, 33.f}, {-17.8f, 33.f}, {-53.f, 30.55f}};
inline constexpr int lastStop = int(sizeof(lineStops) / sizeof(Vec)) - 1;
inline constexpr float dwellTime = 2.45f, stopRadius = 2.85f;
enum class Failure { None, Time, Damage, Abandoned, Burning, Lost };
inline constexpr Vec manifestDesk{-105.8f, -84.3f}, coldMeter{116.7f, -18}, generatorYard{-110, 33};
inline constexpr Vec generatorStops[] = {{28, 33}, {110, -15}};
inline constexpr Vec clinic{shift::beats[shift::Visit].x, shift::beats[shift::Visit].z}, patients[] = {{-16, -12}, {-54, 33}, {27, -119}};
inline constexpr Vec floats[] = {{-1, 60}, {9, 66}, {18, 59}};
inline constexpr int lastChapter = 11;
// Solid loading kiosks and parcels from the same footprints as the Blender scene.
inline constexpr Block workSites[] = {
    {-105, -85.7f, -103.8f, -82.7f, 2.6f, 0},
    {117.6f, -19.4f, 118.6f, -16.6f, 2.55f, 1},
    {-116, 27, -113, 29, 2.1f, 2},
    {-116, 37, -113, 38, 2.6f, 3},
    {115, -58, 117, -55, 2.7f, 4},
    {115, -48, 117, -45, 2.7f, 4},
    {-140, 27, -133, 29, 2.2f, 5},
    {-133, 27, -127, 29, 2.2f, 6},
    {127, 27, 132, 29, 2.35f, 7},
    {134, 27, 139, 29, 2.35f, 8},
    {88, -58, 93, -56, 2.2f, 7},
    {95, -58, 100, -56, 2.2f, 8},
    {-98, -60, -92, -58, 2.2f, 6},
    {-91, -60, -86, -58, 2.2f, 5},
};
enum class CarType { Coupe, Taxi, Van, Pickup, Hatch, Wagon, Shuttle, Lorry };
inline constexpr int carTypes = int(CarType::Lorry) + 1;
inline constexpr int allChecked = (1 << carTypes) - 1;
struct Motor {
    float speed, acceleration;
};
inline constexpr Motor motors[carTypes] = {{15, 5},    {14.5f, 4.85f}, {11.6f, 4.35f}, {13, 4.7f},
                                           {14, 5.6f}, {14.7f, 4.8f},  {11.8f, 3.95f}, {11.2f, 3.65f}};
inline constexpr int fleetCount = 9, walkers = 12, crowd = walkers + 3;

struct Actor {
    Vec pos;
    float yaw;
    float gait;
    float stride = 0;
    float turnGait = 0;
    float turnLean = 0;
    float stumble = 0;
    Vec stumbleDirection{};
    float frontDamage = 0, rearDamage = 0;
    float fire = 0, wreck = 0;
    float leftDamage=0, rightDamage=0;
    float damage() const {
        return std::min(1.f,frontDamage+.78f*rearDamage+.58f*(leftDamage+rightDamage));
    }
    void repair() { frontDamage=rearDamage=leftDamage=rightDamage=fire=wreck=0; }
    void dent(Vec normal, float load) {
        if (wreck || load<=0) return;
        float s=std::sin(yaw), c=std::cos(yaw);
        float along=s*normal.x+c*normal.z, side=c*normal.x-s*normal.z;
        auto &end=along>0 ? frontDamage : rearDamage;
        auto &door=side>0 ? rightDamage : leftDamage;
        end=std::min(1.f,end+load*along*along);
        door=std::min(1.f,door+load*side*side);
    }
};

// Phase always runs from kerb (0) to seat (1). Alighting reverses
// the joint choreography, while walking still faces the direction of travel.
struct Rider {
    Actor actor{};
    float phase = 0, side = 1, door = 0;
    int style = 1;
    bool visible = false, leaving = false;
};
inline constexpr Actor cast[] = {
    {{-20.64f, 16.38f}, 1.62f, 0}, {{-28.55f, 42.37f}, .22f, 0}, {{13.39f, -35.98f}, 3.14f, 0}};
enum class Conversation {
    None,
    Cafe,
    Foreman,
    Shop,
    Tape,
    Frequency,
    DispatchCall,
    Restored,
    Ledger,
    Meter,
    Decision,
    Handover,
    Epilogue
};
enum class Purchase { None, Bought, Poor, Owned, Wait };
enum class ImpactKind { None, Solid, Vehicle, Pedestrian, Cargo };

struct Impact {
    ImpactKind kind = ImpactKind::None;
    float strength = 0;
    float remaining = 0;
    Vec position{};
    Vec direction{};
    unsigned sequence = 0;
    int object = -1;
};

struct Input {
    bool up = false;
    bool down = false;
    bool left = false;
    bool right = false;
    bool action = false;
    bool sprint = false;
    bool brake = false;
    bool light = false;
    bool attack = false;
    bool cancel = false;
    bool jump = false;
    float bearing = 0, strength = 0, steering = 0;
};

namespace detail {

inline constexpr float pi = 3.14159265358979323846f;
inline constexpr float footRadius = 0.34f;
// The bumper probes follow the body, independently of the steering pivots.
struct BodySize { float front, rear; };
inline constexpr BodySize bodySizes[] = {
#define ROAD_BODY(name, front, rear) {front * .001f, rear * .001f},
#include "vehicle_size.inc"
#undef ROAD_BODY
};
static_assert(std::size(bodySizes) == carTypes);
constexpr BodySize bodySize(CarType type) { return bodySizes[int(type)]; }
inline constexpr float carRear = bodySize(CarType::Coupe).rear, carFront = bodySize(CarType::Coupe).front;
inline constexpr float carRadius = .925f;
inline constexpr float rearProbe = -carRear + carRadius;
inline constexpr float frontProbe = carFront - carRadius;
inline constexpr float rearAxleOffset = 1.238f;
inline constexpr float wheelbase = 2.475f;
inline constexpr float halfTrack = 0.7325f;
inline constexpr float frontWheelRadius = 0.3075f;
inline constexpr float rearWheelRadius = 0.3075f;

using harbour3d::offset;
using harbour3d::distanceSq;
using harbour3d::unitVector;
using harbour3d::translate;
using harbour3d::approach;
using harbour3d::wrapAngle;
using harbour3d::easeRange;
using harbour3d::animateWalk;
using harbour3d::Bounds;

// Blender reads these same dimensions. Side is the outward X normal.
// The upper floors and the unused rear of each building remain solid.
struct Shop {
    int block, side;
    float back, door0, door1;
    constexpr float front() const { return side > 0 ? blocks[block].x1 : blocks[block].x0; }
};
inline constexpr Shop shops[] = {
    {10, 1, -30.3f, 13.46f, 15.1f},
    {13, -1, -.55f, 18.05f, 19.95f},
};
inline constexpr float cafeDoor = (shops[0].door0 + shops[0].door1) * .5f;
inline constexpr Actor tongInside{{shops[0].front() - .58f, cafeDoor}, pi * .5f, 0};
inline constexpr Vec cafeCall{cast[0].pos.x, cafeDoor + .46f};
inline constexpr float shopWall = .16f;
// Each row starts with a staffed counter, followed by booths and a window seat.
inline constexpr Bounds shopFixtures[] = {
    {-30.14f, 13.32f, -27.94f, 19.56f}, {-27.18f, 17.28f, -25.72f, 19.84f},
    {-24.68f, 17.28f, -23.22f, 19.84f}, {-26.84f, 23.16f, -24.44f, 23.84f},
    {-2.94f, 15.74f, -.71f, 22.26f},    {-7.54f, 14.54f, -6.08f, 17.1f},
    {-5.26f, 14.54f, -3.8f, 17.1f},     {-6.54f, 23.16f, -4.14f, 23.84f},
};
inline constexpr int perShop = std::size(shopFixtures) / std::size(shops);
inline int shopAt(Vec p) {
    for (int i = 0; i < int(std::size(shops)); ++i) {
        const auto &s = shops[i];
        const auto &b = blocks[s.block];
        if (p.z > b.z0 && p.z < b.z1 && (p.x - s.back) * s.side > 0 &&
            (s.front() - p.x) * s.side > 0)
            return i;
    }
    return -1;
}
inline bool sheltered(Vec p) { return indoors(p) >= 0 || shopAt(p) >= 0; }
template <class Visit> inline void buildingWalls(const Block &b, Visit visit) {
    for (const auto &s : shops) {
        if (&b != &blocks[s.block])
            continue;
        harbour3d::shopWalls(b,s.side,s.back,s.door0,s.door1,shopWall,visit);
        return;
    }
    visit(Bounds{b.x0, b.z0, b.x1, b.z1});
}

// Loose cargo only. Blender reads these bounds and gives each crate its own group.
inline constexpr Bounds looseCargo[] = {
    {-21.50f, 23.9f, -20.44f, 24.88f}, {-11.5f, 33.1f, -10.44f, 34.08f},
    {-26.7f, 51.6f, -25.64f, 52.58f},  {-20.6f, 62.1f, -19.54f, 63.08f},
    {42.4f, 31.0f, 43.46f, 31.98f},
    {-116.1f, 70.1f, -114.96f, 71.12f}, {-105.2f, 73.4f, -104.06f, 74.42f},
    {-122.2f, 85.1f, -121.06f, 86.12f},
};
static_assert(sizeof(looseCargo) / sizeof(Bounds) <= 29);

inline constexpr Bounds southLots[] = {
    {-71, -110, -60, -88}, {-47, -112, -25, -89},  {-7, -111, 16, -90},  {37, -108, 54, -89},
    {60, -119, 72, -95},   {-68, -134, -33, -128}, {-5, -135, 21, -129}, {36, -134, 64, -128},
};
inline constexpr Bounds counters[] = {{9.94f, 24.21f, 11.82f, 25.20f}, {14.15f, 24.21f, 16.03f, 25.20f}};
inline constexpr Bounds tramStop{-5.45f, 34.8f, 3.12f, 36.8f};
inline constexpr float tramPoles[] = {-142, -114, -89, -65, -40, -25, 4.85f};
inline constexpr Bounds lowWall{-8, 31.065f, -1, 31.515f};
struct VaultBarrier {
    Bounds box;
    float height;
    bool alongX;
};
inline constexpr VaultBarrier vaultBarriers[] = {
    {lowWall, .98f, true},
    {{-23.023f, -112.5f, -22.977f, -87.5f}, 1.045f, false},
    {{-24.923f, -112.5f, -24.877f, -87.5f}, 1.045f, false},
};
inline constexpr Bounds streetFixtures[] = {
    {-22.31f, 15.19f, -21.07f, 17.89f}, {17.12f, 19.68f, 18.44f, 22.32f},
    {10.17f, -36.18f, 12.83f, -35.54f},
     {-4.72f, 24.26f, -3.28f, 24.93f},
    {12.28f, 24.26f, 13.72f, 24.93f}, {-21.52f, 20.99f, -20.87f, 22.41f},
    {-5.18f, 28.42f, -2.82f, 28.98f},   {-20.80f, 16.22f, -20.48f, 16.54f},
    {-28.71f, 42.21f, -28.39f, 42.53f}, {13.23f, -36.14f, 13.55f, -35.82f},
    {-8.98f, 15.05f, -8.35f, 16.05f},   {-22.35f, 19.55f, -21.74f, 20.48f},
    {-39.f, 27.f, -35.f, 28.f},         {-31.3f, 27.f, -29.5f, 27.65f},
    {39.f, 27.25f, 47.f, 28.f},         {53.f, 28.1f, 54.f, 29.1f},
    {54.f, 48.f, 60.f, 50.4f},          {60.1f, 49.f, 66.1f, 51.4f},
    {-40.85f, 41.05f, -38.65f, 41.76f}, {7.45f, -35.31f, 8.12f, -34.5f},
    {-29.8f, 49.43f, -27.8f, 50.35f},   {12.f, -35.45f, 14.5f, -34.6f},
    {-35.2f, 27.f, -34.8f, 27.4f},      {39.65f, 29.58f, 40.05f, 29.98f},
    {61.15f, 29.6f, 61.55f, 30.f},

    {-23.54f, 41.87f, -22.99f, 42.44f}, {-9.14f, 41.87f, -8.59f, 42.44f},
    {-22.27f, 13.04f, -22.15f, 13.16f},   {-22.27f, 18.4f, -22.15f, 18.52f},
    {-22.27f, 22.8f, -22.15f, 22.92f},  {-42.44f, 41, -41.16f, 42.93f},
    {-42.44f, 43.44f, -41.16f, 45.37f}, {-42.44f, 45.88f, -41.16f, 47.81f},
    {5.56f, -42, 6.84f, -40.07f},       {5.56f, -39.56f, 6.84f, -37.63f},
    {5.56f, -37.12f, 6.84f, -35.19f},   {-25.1f, 68.95f, -22.1f, 69.10f},
    {-21.3f, 68.95f, -18.3f, 69.10f},   {-17.5f, 68.95f, -14.5f, 69.10f},
    {-13.7f, 68.95f, -10.7f, 69.10f},   {-9.9f, 68.95f, -6.9f, 69.10f},
};

using harbour3d::hitsRect;

// Only the immutable street shells and fixtures participate. Door openings
// and movable cargo are resolved by their existing narrow-phase tests.
inline constexpr bool streetInCell(harbour3d::GridCell cell, std::size_t i) {
    auto overlaps = [&](const auto &b) {
        return cell.box(b.x0, b.z0, b.x1, b.z1, carRadius + .005f);
    };
    return i < std::size(blocks) ? overlaps(blocks[i]) : overlaps(streetFixtures[i - std::size(blocks)]);
}
using StreetGrid = harbour3d::BlockMap<std::size(blocks) + std::size(streetFixtures), 16, 5, streetInCell>;

inline bool terrainFree(Vec point, float radius, const VaultBarrier *crossing = nullptr,
                        const Bounds **hitFixture = nullptr) {
    if (!onLand(point, radius))
        return false;

    const float radiusSq = radius * radius;
    if (point.z>63) {
        if (point.z>97) {
            constexpr Bounds obstacles[]={{14.65f,104.4f,14.75f,108.54f},
                {16.55f,104.4f,16.63f,108.54f},{16.55f,108.37f,24,108.77f},
                {14,108.46f,14.75f,108.7f},{22.33f,105.36f,23.64f,108.01f},
                {22.6f,104.14f,23.52f,105.1f},{16.84f,113.39f,23.37f,114.5f},
                {14.24f,112.43f,15.21f,114.4f},{18.72f,108.66f,20,109.28f},
                {21.6f,109.11f,23.61f,110.07f},{17.02f,107.94f,18.13f,108.58f}};
            for(auto &b:obstacles)
                if(hitsRect(point,radiusSq,b)) return false;
        }
        for (Vec b:{quayBerth,seaBerth}) {
            // The shelter posts straddle the boarding passage. Keep the
            // actual centreline through both side openings clear.
            if (std::abs(std::abs(point.x-b.x)-1.89f) < .038f+radius &&
                std::abs(point.z-b.z+.46f) < .038f+radius)
                return false;
            if (hitsRect(point,radiusSq,Bounds{b.x-2.21f,b.z-2.83f,b.x+2.21f,b.z-2.33f}) ||
                hitsRect(point,radiusSq,Bounds{b.x-.67f,b.z+1.41f,b.x+.67f,b.z+1.51f}))
                return false;
        }
    }
    if (point.x < -21.65f + radius && point.z > 18.59f - radius && point.z < 21.02f + radius &&
        hitsRect(point, radiusSq, Bounds{-22.33f, 18.59f, -21.65f, 21.02f}))
        return false;
    if (point.z > 24.2f - radius && point.z < 25.21f + radius)
        for (const auto &counter : counters)
            if (hitsRect(point, radiusSq, counter))
                return false;
    if (point.z > 34.f - radius && point.z < 38.1f + radius) {
        if (hitsRect(point, radiusSq, tramStop))
            return false;
        for (float x : tramPoles)
            if (distanceSq(point, {x, 38}) < (radius + .075f) * (radius + .075f))
                return false;
    }
    if (std::abs(point.x) > 79.f - radius) {
        if (hitsRect(point, radiusSq, Bounds{113.67f, -47.6f, 114.93f, -45.4f}))
            return false;
        for (auto &b : workSites)
            if (hitsRect(point, radiusSq, b))
                return false;
        for (auto &b : extensions)
            if (hitsRect(point, radiusSq, b))
                return false;
        for (auto p : avenues)
            if (distanceSq(p, point) < (radius + .17f) * (radius + .17f))
                return false;
        return true;
    }
    if (point.z < -75) {
        for (const auto &building : southLots)
            if (hitsRect(point, radiusSq, building))
                return false;
    }
    for (const auto &barrier : vaultBarriers)
        if (&barrier != crossing && hitsRect(point, radiusSq, barrier.box))
            return false;
    auto nearby = StreetGrid::query(point.x, point.z, radius > carRadius);
    for (int id; (id = nearby.next()) >= 0;) {
        if (unsigned(id) >= std::size(blocks)) {
            const auto &fixture = streetFixtures[id - std::size(blocks)];
            if (hitsRect(point, radiusSq, fixture)) {
                if (hitFixture)
                    *hitFixture = &fixture;
                return false;
            }
            continue;
        }
        const auto &block = blocks[id];
        if (!hitsRect(point, radiusSq, block))
            continue;
        if (radius >= carRadius)
            return false;
        bool hit = false;
        buildingWalls(block, [&](Bounds b) { hit |= hitsRect(point, radiusSq, b); });
        if (hit)
            return false;
        for (const auto &b : shopFixtures)
            if (hitsRect(point, radiusSq, b))
                return false;
    }
    for (float x : {-48.6f, -22.2f, 32.4f}) {
        if (std::fabs(point.x - x) > radius + .073f)
            continue;
        for (float z : {-45.f, -22.f, 5.f, 24.f, 43.f}) {
            if (hitsRect(point, radiusSq, Bounds{x - .073f, z - .073f, x + .073f, z + .073f}))
                return false;
        }
    }
    return true;
}

inline bool clearOfCar(Vec point, float radius, const Actor &vehicle, CarType type=CarType::Coupe) {
    const auto dims=bodySize(type);
    const float reach=std::max(dims.front,dims.rear)+radius;
    const float dx = point.x - vehicle.pos.x;
    const float dz = point.z - vehicle.pos.z;
    // Reject a distant capsule before computing its orientation.
    if (std::abs(dx) > reach || std::abs(dz) > reach)
        return true;
    const float directionX = std::sin(vehicle.yaw);
    const float directionZ = std::cos(vehicle.yaw);
    const float projection = std::clamp(dx * directionX + dz * directionZ, carRadius-dims.rear, dims.front-carRadius);
    const float lateralX = dx - directionX * projection;
    const float lateralZ = dz - directionZ * projection;
    const float minGap = radius + carRadius;
    return lateralX * lateralX + lateralZ * lateralZ >= minGap * minGap;
}

struct Walk {
    Vec start, end;
    float length, speed;
};

inline constexpr Walk walks[] = {
    {{-45, 39}, {-26, 39}, 19, 1.20f},       {{-6, 26}, {18, 26}, 24, 1.32f},
    {{36, -44}, {66, -44}, 30, 1.11f},       {{-46, -22}, {-26, -22}, 20, 1.28f},
    {{18, -43.5f}, {18, -20}, 23.5f, 1.16f}, {{-19.35f, 13}, {-19.35f, 24}, 11, .94f},
    {{36, 12}, {58, 12}, 22, 1.25f},         {{19.75f, 12}, {19.75f, 28}, 16, 1.06f},
    {{85, 28}, {105, 28}, 20, 1.28f},        {{119, -16}, {143, -16}, 24, 1.15f},
    {{-140, -16}, {-116, -16}, 24, 1.31f},   {{-105, 30}, {-84, 30}, 21, 1.09f},
};
static_assert(sizeof(walks) / sizeof(Walk) == walkers);

struct TrafficRoute {
    float x0, x1, z0, z1, speed;
};

inline constexpr TrafficRoute trafficRoutes[] = {
    {-11, 25, -54, -14, 5.0f},
    {-55, -16, -10, 34, 4.3f},
};

inline Actor trafficAlong(const TrafficRoute &route, float progress, float gait) {
    constexpr float radius = 4.0f;
    constexpr float arc = radius * pi / 2.0f;
    const float width = route.x1 - route.x0 - 2.0f * radius;
    const float depth = route.z1 - route.z0 - 2.0f * radius;
    if (progress < width)
        return {{route.x0 + radius + progress, route.z1}, pi / 2.0f, gait};
    progress -= width;
    if (progress < arc) {
        const float angle = progress / radius;
        return {
            {route.x1 - radius + radius * std::sin(angle), route.z1 - radius + radius * std::cos(angle)},
            pi / 2.0f + angle,
            gait};
    }
    progress -= arc;
    if (progress < depth)
        return {{route.x1, route.z1 - radius - progress}, pi, gait};
    progress -= depth;
    if (progress < arc) {
        const float angle = progress / radius;
        return {
            {route.x1 - radius + radius * std::cos(angle), route.z0 + radius - radius * std::sin(angle)},
            -pi + angle,
            gait};
    }
    progress -= arc;
    if (progress < width)
        return {{route.x1 - radius - progress, route.z0}, -pi / 2.0f, gait};
    progress -= width;
    if (progress < arc) {
        const float angle = progress / radius;
        return {
            {route.x0 + radius - radius * std::sin(angle), route.z0 + radius - radius * std::cos(angle)},
            -pi / 2.0f + angle,
            gait};
    }
    progress -= arc;
    if (progress < depth)
        return {{route.x0, route.z0 + radius + progress}, 0.0f, gait};
    progress -= depth;
    const float angle = progress / radius;
    return {{route.x0 + radius - radius * std::cos(angle), route.z1 - radius + radius * std::sin(angle)},
            angle,
            gait};
}

inline float routeLength(const TrafficRoute &route) {
    return 2.0f * (route.x1 - route.x0 + route.z1 - route.z0 - 16.0f) + 8.0f * pi;
}

} // namespace detail

inline constexpr harbour3d::Chassis chassis{detail::wheelbase,detail::rearAxleOffset,detail::halfTrack,
    .730f,detail::frontWheelRadius,detail::rearWheelRadius};
#include "traversal_geometry.inc"

struct World {
    shift::Night story;
    // Transient choreography is reconstructed from the last durable beat.
    Actor follower{{-19, 25}, 0, 0};
    float hornEcho = 0, testHorn = 0;
    bool nightRoute() const {
        return completed() && freeRoam() && navigation == Story && story.node != shift::Free;
    }
    // One set of live positions for the camera, player controls and street AI.
    struct Extra {
        Actor actor{};
        Vec via{}, goal{};
        shift::Role role{};
        shift::Node source = shift::Free;
        float age = 0;
        bool active = false, turning = false;
    };
    Extra castAway[6]{};
    float thought = 0, chat = 0, stretcherTime = -1;
    int contactExtra = -1;
    shift::Node lastScene = shift::Free;
    // The first crossing is scored to the pilot's lines. Subsequent crossings
    // use the same route, helmsman and moving deck without changing the story.
    int sailing = 0;
    float crossing = 0;
    static Actor launchAt(float u) {
        // Clear the east end of the ferry before turning north up the channel.
        float a=detail::easeRange(0,.335f,u), b=detail::easeRange(.16f,1,u);
        float turn=detail::easeRange(0,.15f,u)*(1-detail::easeRange(.18f,.365f,u));
        return {{quayBerth.x+11*a,quayBerth.z+36*b},turn*1.515f,0};
    }
    bool atSea() const { return player.pos.z>94 && player.pos.x>2; }
    Vec berth() const { return atSea()? seaBerth:quayBerth; }
    Actor movingLaunch(float u) const {
        Actor boat = launchAt(u);
        // Turn in the channel and swing back parallel to the landing before docking.
        if (sailing < 0)
            boat.yaw += detail::pi * detail::easeRange(0,.14f,u) * (1-detail::easeRange(.86f,1,u));
        return boat;
    }
    Actor workboat() const { return sailing ? movingLaunch(crossing) : Actor{berth(),0,0}; }
    bool awaitingRescue() const {
        return story.underway() || (story.node == shift::Upper && !story.showing);
    }
    int rescuedAboard() const {
        // Keep the passengers on the launch between the decision at the
        // hatch and the return crossing. The second trip only brings two.
        if (sailing > 0 || (!sailing && !atSea())) return 0;
        if ((story.node == shift::Upper && story.showing) || story.node == shift::Below) return 4;
        if (story.node == shift::Ashore) return 4;
        if (story.node == shift::Stretcher) return story.has(shift::Stayed) ? 6 : 2;
        return 0;
    }
    bool crossingNeeded() const {
        return nightRoute() && !story.showing && (onDeck()!=atSea()) &&
               (onDeck() || story.node==shift::Ashore || story.node==shift::Stretcher);
    }
    bool helm() const {
        return !driving && !bike.riding && move==Move::Walk && !sailing &&
               launchFloor(player.pos,berth()) && at(berth(),1.47f) &&
               (crossingNeeded() || (atSea() && !nightRoute()) ||
                (completed() && story.node==shift::Free));
    }
    void carryByLaunch(float u) {
        Actor hull=movingLaunch(u);
        player={detail::offset(detail::offset(hull.pos,hull.yaw,-.89f),
                    hull.yaw-detail::pi/2,.59f),hull.yaw,0};
        // Face the gangway on arrival. The hero should see the workers
        // beyond the rail, rather than the rear of the wheelhouse.
        if (u==1 && story.node==shift::Upper && !story.showing) player.yaw+=detail::pi/2;
    }
    bool depot() const { return story.node == shift::Shift || story.node == shift::Last; }
    bool coachTrip() const { return story.node == shift::Horn || story.node == shift::Fare; }
    bool ridingCoach() const { return driving && model == CarType::Shuttle && !car.wreck && !car.fire; }
    int coachIndex(bool bay) const {
        for (int i = -1; i < fleetCount; ++i) {
            const Actor &a = i < 0 ? car : traffic[i];
            if ((i < 0 ? model : fleet[i]) == CarType::Shuttle && !a.wreck && !a.fire &&
                (!bay || detail::distanceSq(a.pos, lineStops[0]) < 38))
                return i;
        }
        return -2;
    }
    const Actor &coach(bool bay) const {
        int id = coachIndex(bay);
        return id < 0 ? car : traffic[id];
    }
    void dispatchCoach();
    void leaveScene(shift::Night);
    void walkOff(float);
    int nearbyExtra() const;
    bool samePlace(Vec p, float radius) const {
        if (roofIndex >= 0 || !at(p, radius) || detail::shopAt(player.pos) != detail::shopAt(p) ||
            indoors(player.pos) != indoors(p) || std::abs(floorHeight(player.pos)-floorHeight(p)) > .39f)
            return false;
        // Opposite sides of a partition must not share an interaction.
        for (int i=1; i<5; ++i) {
            float t = i * .2f;
            if (!detail::terrainFree({player.pos.x + (p.x-player.pos.x)*t,
                                      player.pos.z + (p.z-player.pos.z)*t}, .06f))
                return false;
        }
        return true;
    }
    Vec nightGoal() const {
        if (crossingNeeded()) return berth();
        if (depot() && coachIndex(true) != -2) {
            auto &a = coach(true);
            Vec door = detail::offset(a.pos, a.yaw + detail::pi/2, 1.48f);
            if (detail::terrainFree(door,.27f))
                return door;
        }
        if (coachTrip() && !ridingCoach() && coachIndex(false) != -2)
            return coach(false).pos;
        return {story.beat().x, story.beat().z};
    }
    Vec guidedGoal() const {
        if (sailing) return sailing > 0 ? seaBerth : quayBerth;
        Vec p = objective();
        if (nightRoute() && !sailing) {
            if (atSea() && onDeck() && player.pos.x<13.99f)
                return {14.46f,102.5f};
            if (crossingNeeded() && atSea() && player.pos.x>14.05f)
                return {13.74f,102.5f};
            if (p.z==quayBerth.z && p.x==quayBerth.x && player.pos.x < -8)
                return {-8.01f,66.5f};
        }
        int shop = detail::shopAt(p);
        if (nightRoute() && shop >= 0 && detail::shopAt(player.pos) != shop) {
            auto &s = detail::shops[shop];
            return {s.front() + .16f*s.side, (s.door0+s.door1)*.5f};
        }
        return p;
    }
    bool nightNear() const {
        if (!nightRoute() || move != Move::Walk || bike.riding || crossingNeeded() || sailing ||
            (story.beat().set==shift::Boat && !launchFloor(player.pos,quayBerth)))
            return false;
        if (coachTrip())
            return ridingCoach() && samePlace(nightGoal(), 2.85f);
        return samePlace(nightGoal(), driving ? 3.1f : depot() ? 1.14f : 1.64f);
    }
    int streetScene() const {
        if (!completed() || story.node != shift::Free || !freeRoam() || navigation != Story || driving)
            return -1;
        for (int i = shift::Toy; i < shift::sideEnd; ++i) {
            auto &b = shift::beats[i];
            if (!story.has(shift::Side << (i - shift::Toy)) && samePlace({b.x, b.z}, 1.64f))
                return i;
        }
        return -1;
    }
    bool waiting() const {
        return story.node == shift::Escort && detail::distanceSq(player.pos, follower.pos) > 7.f;
    }
    void nightTick(float dt, bool action, bool skip, int dir) {
        auto before = story;
        auto old = story.node;
        if (stretcherTime >= 0)
            stretcherTime += dt;
        story.voiced = mandarin;
        story.tick(dt, action, skip, dir, ending == 2);
        horn = std::max(0.f, horn - dt);
        if (hornEcho > 0 && (hornEcho -= dt) <= 0)
            horn = .18f;
        if (testHorn > 0 && (testHorn -= dt) <= 0 && story.showing)
            horn = .16f;
        if (story.underway())
            carryByLaunch((story.line-int(story.beat().first)+story.fraction())/3.f);
        if (old == story.node)
            return;
        testHorn = hornEcho = horn = 0;
        if (old >= shift::HaiRun && old <= shift::CheungRun && story.node == shift::Upper) {
            carryByLaunch(1);
            speed = 0;
        }
        leaveScene(before);
        if (depot())
            dispatchCoach();
        if (old == shift::Pay || old == shift::Accounts || old == shift::Dinner)
            reward(15);
        if (old == shift::Stretcher)
            reward(60);
        if (old == shift::Van)
            grantVan();
        if (old >= shift::Toy && old < shift::sideEnd)
            reward(12);
        if (story.showing)
            setTime(story.beat().minute);
        if (story.node == shift::Lamp)
            pierLights = false;
        if (old == shift::Lamp)
            pierLights = true;
    }
    void grantVan() {
        // The loan is still in force after loading a checkpoint. Keep the
        // player's current vehicle under them when they arrive by car.
        if (driving) {
            if (model != CarType::Van) {
                traffic[5] = {{-13.5f, 24.7f}, 0, 0};
                fleet[5] = CarType::Van;
            }
        } else {
            car = {{-14, 19}, 0, 0};
            model = CarType::Van;
        }
    }
    bool onDeck() const {
        return story.node == shift::Upper || story.node == shift::Return || story.node == shift::Below;
    }
    Actor dolly() const { return {{19 + 2.4f * std::sin(story.run * 1.13f), 103.95f}, 0, 0}; }
    void followKin(float dt) {
        float d = std::sqrt(detail::distanceSq(player.pos, follower.pos));
        follower.stride = 0;
        if (d < 1.28f || dt <= 0)
            return;
        follower.yaw = std::atan2(player.pos.x - follower.pos.x, player.pos.z - follower.pos.z);
        float step = std::min(d - 1.25f, dt * 1.85f);
        Vec to = detail::offset(follower.pos, follower.yaw, step);
        if (!footFree(to)) {
            if (footFree({to.x, follower.pos.z}))
                to.z = follower.pos.z;
            else if (footFree({follower.pos.x, to.z}))
                to.x = follower.pos.x;
            else {
                to = follower.pos;
            }
        }
        follower.pos = to;
        follower.stride = .76f;
        follower.gait += step * 4.6f;
    }

    Actor player{{-16, 14}, 0, 0};
    Actor car{{-13.5f, 16}, 0, 0};
    Actor people[crowd] = {
        {{-42, 39}, detail::pi / 2, 0},     {{2, 26}, detail::pi / 2, 1.0f},
        {{45, -44}, -detail::pi / 2, 2.0f}, {{-35, -22}, detail::pi / 2, -1.0f},
        {{18, -31.5f}, 0, -2.0f},           {{-19.35f, 18}, 0, 1.f},
        {{44, 12}, detail::pi / 2, 0},      {{19.75f, 17}, 0, 1.f},
        {{98, 28}, detail::pi / 2, 1.f},    {{124, -16}, detail::pi / 2, 2.f},
        {{-134, -16}, detail::pi / 2, 0},   {{-99, 30}, detail::pi / 2, 1.6f},
    };
    Actor traffic[fleetCount] = {
        detail::trafficAlong(detail::trafficRoutes[0], 50, 0),
        detail::trafficAlong(detail::trafficRoutes[1], 114, 0),
        {{-11.55f, 22.45f}, detail::pi, 0},
        {{-30.5f, 36.65f}, detail::pi / 2, 0},
        {{50.35f, 28.9f}, -.42f, 0},
        {{114.2f, 22.7f}, detail::pi, 0},
        {{-114, -87}, 0, 0},
        {{-11.56f, -1.3f}, detail::pi, 0},
        {lineStops[0], 0, 0},
    };
    float speed = 0;
    bool driving = false;
    enum class Lamps : uint8_t { Auto, Off, On };
    Lamps lamps = Lamps::Auto;
    bool lightsOn() const {
        if (!driving || car.wreck || car.fire) return false;
        return lamps == Lamps::Auto ? daylight() < .87f || story.weather() >= 2 : lamps == Lamps::On;
    }
    bool lowBeam() const { return lightsOn() && car.frontDamage < .84f; }
    harbour3d::StopLamp stopLamp{};
    // Twelve real minutes per game day. Menus and dialogue do not advance time.
    float minutes = 16 * 60.f + 30;
    void setTime(float t) {
        minutes = std::fmod(t, 1440.f);
        if (minutes < 0)
            minutes += 1440.f;
    }
    bool isNight() const { return minutes < 360 || minutes >= 1080; }
    float daylight() const { return harbour3d::daylight(minutes); }
    int stage = 0;
    int deliveries = 0;
    float frontSteer = 0;
    // Front left, front right, rear left, rear right.
    float wheelDistance[4] = {};
    float wheelRoll[4] = {};
    bool pierLights = true;
    Impact carImpact, playerImpact, trafficImpact[fleetCount];
    CarType model = CarType::Coupe;
    CarType fleet[fleetCount] = {CarType::Van,   CarType::Pickup, CarType::Taxi,
                                 CarType::Van,   CarType::Pickup, CarType::Wagon,
                                 CarType::Lorry, CarType::Hatch,  CarType::Shuttle};
    bool occupied[fleetCount] = {true, true, true, false, false};
    unsigned punches = 0, hits = 0, thefts = 0, tokens = 0;
    Conversation talk = Conversation::None;
    Purchase receipt = Purchase::None;
    int chapter = 0, cash = 38, choice = 0, radio = 0;
    harbour3d::Vitality life;
    float discharge = 0;
    int treatmentFee = 0;
    void hurt(int amount, bool blastHit=false) {
        if (life.hit(amount,blastHit)) hitFlash=0;
    }
    void rescuePlayer() {
        // Finish the current physics tick before relocating. All timed jobs
        // can be accepted again. Keep story flags, rewards and damaged cars.
        if (job) finishJob(Failure::Abandoned);
        trail={};
        gate=-1;
        talk=Conversation::None;
        strike=hitFlash=getaway=alarm=rush=queueTime=recovery=0;
        speed=frontSteer=0;
        driving=bike.riding=bike.fast=false;
        bike.speed=bike.steer=bike.bank=0;
        bike.hop={};
        move=Move::Walk;
        roofIndex=roofLadder=-1;
        vaultBarrier=nullptr;
        lift=phase=0;
        carImpact.remaining=playerImpact.remaining=0;
        treatmentFee=std::min(cash,15);
        cash-=treatmentFee;
        life={100,0,3};
        discharge=3;
        if (atSea()) {
            carryByLaunch(1);
        } else {
            Vec exit=clinic;
            for (int i=0; i<48 && !footFree(exit); ++i)
                exit=detail::offset(clinic,i*2.4f,1.35f+i*.11f);
            if (!footFree(exit)) exit=taxiStand;
            player={exit,-detail::pi*.5f,0};
        }
    }
    // Zero-filled words in existing saves select Cantonese and the first song.
    bool mandarin = false;
    static constexpr int stereoOff = 5;
    int station = 0;
    static constexpr int songCount(int discs) { return 3 + (discs >= 1) + (discs >= 3); }
    int songs() const { return songCount(found); }
    void tune(int dir) {
        int n = songs();
        int slot = station == stereoOff ? n : station;
        slot = (slot + n + 1 + dir) % (n + 1);
        station = slot == n ? stereoOff : slot;
    }
    int foodCounter() const {
        int i = detail::shopAt(player.pos);
        if (i < 0 || driving || bike.riding)
            return -1;
        auto b = detail::shopFixtures[i * detail::perShop];
        return player.pos.z >= b.z0 && player.pos.z <= b.z1 &&
                       detail::hitsRect(player.pos, 1.45f * 1.45f, b) ? i : -1;
    }
    static int mealPrice(int shop) { return shop == 0 ? 6 : 9; }
    // The staff aisle is inside the counter's collision box. Only the
    // longitudinal coordinate is free. Keep motion independent of the camera.
    struct ShopStaff {
        Actor actor;
        float home, response = 0;
        bool paid = false;
        explicit ShopStaff(int i) : actor{} {
            const auto &s = detail::shops[i];
            const auto &b = detail::shopFixtures[i*detail::perShop];
            home = std::clamp((s.door0+s.door1)*.5f + (i ? .92f : 0.f), b.z0+1.15f, b.z1-.58f);
            actor.pos = {s.back+s.side*1.08f, home};
            actor.yaw = s.side*detail::pi*.5f;
        }
        void advance(int i, bool near, float customerZ, float dt) {
            const auto &b = detail::shopFixtures[i*detail::perShop];
            const float front = detail::shops[i].side*detail::pi*.5f;
            if (!near) paid = false;
            if (!near && !response && actor.pos.z == home && actor.yaw == front &&
                !actor.stride && !actor.turnLean) return;
            response = std::max(0.f, response-dt);
            // Finish a nod before walking away. Avoid pacing in response
            // to small movements while the customer stands at the till.
            float goal = near ? std::clamp(customerZ,b.z0+.56f,b.z1-.56f) : home;
            float dz = goal-actor.pos.z;
            if (response > 0 || (near && std::abs(dz)<.24f)) dz = 0;
            float face = dz == 0 ? front : dz > 0 ? 0.f : detail::shops[i].side*detail::pi;
            float turn = std::clamp(detail::wrapAngle(face-actor.yaw),-4.9f*dt,4.9f*dt);
            actor.yaw = detail::wrapAngle(actor.yaw+turn);
            if (std::abs(detail::wrapAngle(face-actor.yaw)) < .0001f) actor.yaw = face;
            float step = std::abs(detail::wrapAngle(face-actor.yaw)) < .38f
                             ? std::clamp(dz,-1.38f*dt,1.38f*dt) : 0.f;
            actor.pos.z = step == dz && dz != 0 ? goal : actor.pos.z + step;
            detail::animateWalk(actor,std::abs(step),std::abs(step)/(1.38f*dt),turn,dt);
            if (paid && !dz && actor.yaw == front && actor.stride < .1f) {
                paid = false;
                response = 1.f;
            }
        }
    };
    ShopStaff staff[2]{ShopStaff(0),ShopStaff(1)};
    Vec seat() const {
        int i = detail::shopAt(player.pos);
        if (i < 0)
            return bench;
        auto b = detail::shopFixtures[(i + 1) * detail::perShop - 1];
        return {(b.x0 + b.x1) * .5f, b.z0 + .25f};
    }
    bool atSeat() const { return !driving && !bike.riding && at(seat(), 1.85f); }
    bool atMarket() const {
        return !driving && (at({10.88f, 25.2f}, 1.52f) || at({15.09f, 25.2f}, 1.52f));
    }
    bool hasFuse = false, changedCoat = false;
    unsigned broken = 0;
    Vec burstPosition{}, burstDirection{};
    float fragments = 0;
    static constexpr float burstDuration = .96f;
    Move move = Move::Walk;
    float lift = 0, phase = 0, stroking = 0;
    struct Ripple {
        Vec center{};
        float age = 2.f, strength = 0;
    };
    Ripple wake[4]{};
    int nextWake = 0;
    void splash(Vec p, float strength) {
        wake[nextWake] = {p, 0, strength};
        nextWake = (nextWake + 1) % 4;
    }
    Vec launch{}, landing{};
    float startYaw = 0, turnTo = 0, initialLift = 0, recovery = 0, queueTime = 0, exitPace = 0;
    bool seatHeld = false, standRequested = false, queueJump = false;
    float compression() const {
        // Contact and follow-through. Both ends meet the normal walking pose.
        float p = (move == Move::Jump || move == Move::Vault) ? phase : 0;
        float down = detail::easeRange(.82f, 1.f, p);
        return .38f * std::max(down, detail::easeRange(0, .17f, recovery));
    }
    int gate = -1, wins = 0;
    float raceTime = 0, resultTime = 0;
    bool victory = false;
    bool at(Vec p, float r) const { return detail::distanceSq(player.pos, p) < r * r; }
    // Jobs use the same vehicle, collision results and game clock as free roam.
    int navigation = 0, job = 0, leg = 0, fares = 0, hauls = 0, records = 0, found = 0;
    float jobClock = 0, cargoHealth = 1, bulletin = 0, getaway = 0;
    int payout = 0, escaped = 0;
    int shifts = 0;
    float dwell = 0, afterStop = 0;
    Rider departed{};
    Vec boardingPoint{};
    float boardingSide = 1;
    bool smoothTrip = false;
    int stopIndex() const { return (shifts & 1) ? lastStop - leg : leg; }
    Vec lineGoal() const {
        if (model == CarType::Shuttle)
            return driving ? lineStops[stopIndex()] : car.pos;
        for (int i = 0; i < fleetCount; ++i)
            if (fleet[i] == CarType::Shuttle)
                return traffic[i].pos;
        return lineStops[0];
    }
    bool inBay() const {
        return driving && model == CarType::Shuttle && at(lineStops[stopIndex()], stopRadius);
    }
    bool approachingStop() const {
        // A little over one second of reaction time plus braking distance.
        float speedAbs = std::abs(speed);
        float radius = std::clamp(3.8f + speedAbs * .85f + speedAbs * speedAbs / 20.f, 6.f, 16.f);
        return job == Minibus && leg > 0 && at(lineStops[stopIndex()], radius);
    }
    Vec theftScene{}, blastSite{};
    float blast = 0, horn = 0;
    unsigned explosions = 0, ignitions = 0, glassHits = 0, repairs = 0, pickups = 0;
    int ending = 0, rescues = 0, salvaged = 0, checks = 0, buoy = 0;
    Failure failure = Failure::None;
    bool completed() const { return chapter == lastChapter; }
    bool coOp() const { return completed() && ending == 2; }
    int repairPrice() const { return completed() && ending == 1 ? 0 : 12; }
    bool freeRoam() const { return job == 0 && gate < 0; }
    bool canInspect() const {
        return driving && freeRoam() && navigation == Inspection && at(garage, 4.7f) &&
               !(checks & (1 << int(model))) && !car.fire && std::abs(speed) < 1.65f;
    }
    bool canRead() const {
        return !driving && move == Move::Walk &&
               ((chapter == 6 && at(manifestDesk, 1.95f)) || (chapter == 7 && at(coldMeter, 1.95f)) ||
                (chapter == 10 && ending == 2 && at(coldMeter, 1.95f)));
    }
    bool cargoJob() const {
        return job == Freight || job == Medic || job == Generator || job == Minibus;
    }
    bool needsStop() const {
        return job == TaxiRun || job == Medic || (job == Freight && leg == 2) ||
               (job == Generator && leg == 1);
    }
    bool hasBuoy() const { return move == Move::Swim && buoy < 3 && at(floats[buoy], 2.1f); }
    bool canNavigate(int id) const {
        return !(id == Vinyl && found == recordCount) && !(id == Inspection && checks == allChecked);
    }
    Vec inspectionGoal() const {
        if (!(checks & (1 << int(model))) && !car.wreck && !car.fire)
            return driving ? garage : car.pos;
        Vec best = garage;
        float d = 1.e9f;
        for (int i = 0; i < fleetCount; i++) {
            if ((checks & (1 << int(fleet[i]))) || traffic[i].fire || traffic[i].wreck)
                continue;
            float test = detail::distanceSq(player.pos, traffic[i].pos);
            if (test < d) {
                best = traffic[i].pos;
                d = test;
            }
        }
        return best;
    }
    int nextRecord() const {
        int selected = -1;
        float best = 1.e9f;
        for (int i = 0; i < recordCount; i++)
            if (!(records & (1 << i))) {
                float d = detail::distanceSq(player.pos, recordSpots[i]);
                if (d < best) {
                    best = d;
                    selected = i;
                }
            }
        return selected;
    }
    bool canCollect() const {
        int i = nextRecord();
        return !driving && move == Move::Walk && i >= 0 && at(recordSpots[i], 1.64f);
    }
    int stopHere() const {
        if (!driving || job || gate >= 0 || car.fire > 0)
            return 0;
        if (navigation == Minibus && inBay())
            return Minibus;
        if (chapter == 8 && at(generatorYard, 4.3f))
            return Generator;
        if (at(clinic, 4.3f))
            return Medic;
        if (at(taxiStand, 3.2f))
            return 1;
        if (at(freightDepot, 4.4f))
            return 2;
        return 0;
    }
#include "street_action.inc"
    Vec sideGoal(int id) const {
        switch (id) {
        case 1: return job == TaxiRun && leg ? fareStops[fares % std::size(fareStops)] : taxiStand;
        case Freight:
            return job == Freight ? (hauls % 2 ? quayStops[leg] : freightStops[leg]) : freightDepot;
        case 3: {
            int i = nextRecord();
            return i >= 0 ? recordSpots[i] : garage;
        }
        case Circuit: return gates[0];
        case Parcel: return target();
        case Bicycle:
            return bike.riding ? clerk.pos : bike.frame.pos;
        case PaperTrail:
            return trailGoal();
        case Minibus: return lineGoal();
        case Inspection: return inspectionGoal();
        case Medic: return job == Medic && !leg ? patients[rescues % 3] : clinic;
        case Generator: return job == Generator ? generatorStops[leg] : generatorYard;
        case Salvage: return move == Move::Swim ? (buoy < 3 ? floats[buoy] : waterLadder) : poolEntry;
        default: return garage;
        }
    }
    bool passengerJob() const { return job == Minibus || job == TaxiRun || job == Medic; }
    bool droppingOff() const { return job == Minibus ? leg == lastStop : leg != 0; }
    Vec kerb() const {
        if (job == Minibus || (!job && navigation == Minibus)) {
            Vec p = lineStops[stopIndex()];
            return stopIndex() == 0 ? Vec{p.x - 2.9f, p.z + .3f} : Vec{p.x, p.z + 3.1f};
        }
        Vec p = job == Medic ? sideGoal(Medic) : sideGoal(TaxiRun);
        p.x += 3.1f;
        return p;
    }
    Vec doorPoint(float side, float distance, float along) const {
        auto pivot = detail::offset(car.pos, car.yaw, along);
        return detail::offset(pivot, car.yaw + side * detail::pi * .5f, distance);
    }
    void prepareStop() {
        boardingPoint = kerb();
        float dx = boardingPoint.x - car.pos.x, dz = boardingPoint.z - car.pos.z;
        float s = std::sin(car.yaw), c = std::cos(car.yaw);
        float lateral = dx * c - dz * s;
        boardingSide = lateral > 0 ? 1.f : -1.f;
        // A stop beside a wall may only have room on the opposite side.
        auto clear = [&](float side) {
            return detail::terrainFree(doorPoint(side, 1.48f, -.37f), .27f) &&
                   detail::terrainFree(doorPoint(side, 1.81f, .20f), .18f);
        };
        if (!clear(boardingSide) && clear(-boardingSide))
            boardingSide *= -1;
        // Approach from behind the swinging door. Never walk across the bonnet.
        float distance = std::clamp(lateral * boardingSide, 2.12f, 3.18f);
        float along = std::clamp(dx * s + dz * c, -1.42f, .65f);
        boardingPoint = doorPoint(boardingSide, distance, along);
        if (!detail::terrainFree(boardingPoint, .24f))
            boardingPoint = doorPoint(boardingSide, 1.91f, -.81f);
    }
    Rider rider() const {
        using detail::easeRange;
        Rider r;
        if (!driving || car.fire > 0 || car.wreck > 0)
            return r;
        bool bus = job == Minibus || (!job && navigation == Minibus && model == CarType::Shuttle);
        if (!bus && job != Medic && job != TaxiRun && (job || !at(taxiStand, 8)))
            return r;
        r.leaving = job && droppingOff();
        if (r.leaving && dwell <= 0)
            return r;
        r.style = bus ? (r.leaving ? lastStop : leg + 1) : job == Medic ? 4 : 1 + fares % 4;
        r.visible = true;
        if (dwell <= 0) {
            r.actor.pos = kerb();
            r.actor.yaw = std::atan2(car.pos.x - r.actor.pos.x, car.pos.z - r.actor.pos.z);
            return r;
        }
        r.side = boardingSide;
        float t = std::clamp(dwell / dwellTime, 0.f, 1.f);
        if (r.leaving)
            t = 1 - t;
        r.phase = t;
        float walk = easeRange(0, .425f, t), sit = easeRange(.54f, .86f, t);
        float pass = easeRange(.39f, .66f, t);
        r.door = r.side * 1.13f * easeRange(.27f, .49f, t) * (1 - easeRange(.82f, 1, t));
        Vec outside = doorPoint(r.side, 1.43f, -.57f);
        Vec seat = doorPoint(r.side, .372f, .016f);
        auto mix = [](Vec a, Vec b, float k) {
            return Vec{a.x + (b.x - a.x) * k, a.z + (b.z - a.z) * k};
        };
        auto &a = r.actor;
        a.pos = mix(boardingPoint, outside, walk);
        a.pos = mix(a.pos, doorPoint(r.side, 1.18f, -.16f), pass);
        a.pos = mix(a.pos, seat, sit);
        float heading = std::atan2(outside.x - boardingPoint.x, outside.z - boardingPoint.z);
        if (r.leaving)
            heading += detail::pi;
        a.yaw =
            heading + detail::wrapAngle(car.yaw - r.side * 1.18f - heading) * easeRange(.23f, .51f, t);
        a.yaw += detail::wrapAngle(car.yaw - a.yaw) * easeRange(.52f, .81f, t);
        float length = std::sqrt(detail::distanceSq(boardingPoint, outside));
        a.stride = std::min(1.f, length) * std::sin(detail::pi * walk);
        a.gait = std::remainder((r.leaving ? 1 - walk : walk) * length * 4.62f, 2.f * detail::pi);
        r.visible = t < .925f;
        return r;
    }
    bool newTrack = false;
    void reward(int amount) {
        newTrack = smoothTrip = false;
        failure = Failure::None;
        payout = amount;
        cash = std::max(0, cash + amount);
        bulletin = 3.f;
    }
    void finishJob(Failure reason = Failure::None) {
        int route = job;
        if (reason != Failure::None) {
            reward(0);
            failure = reason;
        } else if (job == TaxiRun) {
            fares++;
            reward(35 + int(jobClock * .6f) + (coOp() ? 18 : 0));
        } else if (job == Medic) {
            rescues++;
            reward(60 + int(cargoHealth * 45));
        } else if (job == Minibus) {
            ++shifts;
            // Flat fare, plus a passenger tip for a smooth ride. No speed bonus.
            bool smooth = cargoHealth >= .90f;
            reward(70 + (smooth ? 35 : 0) + (coOp() ? 18 : 0));
            smoothTrip = smooth;
        } else if (job == Generator) {
            chapter = 9;
            reward(80);
        } else {
            hauls++;
            reward(50 + int(cargoHealth * 65));
        }
        job = leg = 0;
        jobClock = dwell = 0;
        navigation = reason != Failure::None && route != Generator ? route : Story;
    }
    void jobs(float dt) {
        bulletin = std::max(0.f, bulletin - dt);
        if (getaway > 0) {
            getaway = std::max(0.f, getaway - dt);
            if (detail::distanceSq(player.pos, theftScene) > 24 * 24) {
                getaway = alarm = 0;
                escaped++;
                reward(20);
            } else if (getaway == 0 || !driving) {
                getaway = 0;
                reward(-std::min(15, cash));
            }
        }
        if (afterStop > 0) {
            afterStop = std::max(0.f, afterStop - dt);
            auto &a = departed.actor;
            auto p = detail::offset(a.pos, a.yaw, 1.19f * dt);
            if (detail::terrainFree(p, .26f) && detail::clearOfCar(p, .28f, car, model)) {
                a.pos = p;
                a.stride = std::min(1.f, a.stride + 6 * dt);
                a.gait = detail::wrapAngle(a.gait + 5.5f * dt);
            } else
                a.stride = 0;
        }
        if (!job)
            return;
        jobClock -= dt;
        if (!driving || jobClock <= 0 || cargoHealth <= 0 || car.fire > 0) {
            finishJob(!driving           ? Failure::Abandoned
                      : car.fire         ? Failure::Burning
                      : cargoHealth <= 0 ? Failure::Damage
                                         : Failure::Time);
            return;
        }
        if (passengerJob()) {
            const bool here =
                job == Minibus ? inBay() : at(sideGoal(job), job == TaxiRun && !leg ? 3.25f : 4.95f);
            if (!here || std::abs(speed) > .24f) {
                dwell = 0;
                return;
            }
            if (dwell == 0)
                prepareStop();
            dwell += dt;
            if (dwell >= dwellTime) {
                if (droppingOff()) {
                    departed = rider();
                    departed.leaving = false;
                    afterStop = 5.5f;
                    finishJob();
                } else {
                    dwell = 0;
                    ++leg;
                    ++pickups;
                }
            }
            return;
        }
        if (!at(sideGoal(job), 4.95f))
            return;
        if ((job == Generator && !leg) || (job == Freight && leg < 2)) {
            leg++;
            ++pickups;
            return;
        }
        if (std::abs(speed) < 1.65f)
            finishJob();
    }
    // A wreck in a parking slot must remain recoverable after changing cars.
    int towSlot() const {
        if (driving || move != Move::Walk)
            return -2;
        int slot = -2;
        float nearest = 4.5f * 4.5f;
        for (int i = -1; i < fleetCount; ++i) {
            const auto &a = i < 0 ? car : traffic[i];
            if (a.wreck <= 2.5f)
                continue;
            float d = detail::distanceSq(player.pos, a.pos);
            if (d < nearest) {
                nearest = d;
                slot = i;
            }
        }
        return slot;
    }
    bool towable() const { return towSlot() != -2; }
    void fixCar() {
        car.repair();
        ++repairs;
    }
    void fireTick(Actor &a, float dt, bool mine) {
        if (a.wreck > 0) {
            a.wreck = std::min(60.f, a.wreck + dt);
            return;
        }
        if (a.fire <= 0) {
            if (a.damage() < .999f)
                return;
            a.fire = 4.5f;
            if (at(a.pos, 32))
                ++ignitions;
        }
        a.fire = std::max(0.f, a.fire - dt);
        if (a.fire > 0)
            return;
        a.wreck = .001f;
        if (at(a.pos, 42)) {
            ++explosions;
            blastSite = a.pos;
            blast = 1.65f;
        }
        bool passenger = mine && driving;
        if (passenger) {
            speed = frontSteer = 0;
            Vec exit;
            if (!exitPosition(exit)) {
                // A wreck can be wedged between two walls. Find clear pavement.
                exit = taxiStand;
                for (int i = 0; i < 48; i++) {
                    auto test = detail::offset(a.pos, a.yaw + i * 2.4f, 2.3f + i * .12f);
                    if (footFree(test)) {
                        exit = test;
                        break;
                    }
                }
            }
            driving = false;
            player = {exit, a.yaw, 0};
        }
        float blastDistance=std::sqrt(detail::distanceSq(player.pos,a.pos));
        if (passenger) hurt(85,true);
        else if (blastDistance<5.f && std::abs(bodyHeight(player.pos)+lift-terrain(a.pos.x,a.pos.z))<3)
            hurt(int((5.f-blastDistance)*(driving ? 8.f : 16.f)),true);
        if (!driving && roofIndex < 0 && move == Move::Walk && at(a.pos, 4.25f)) {
            trip(player, detail::unitVector(a.pos, player.pos, {1, 0}), passenger ? 1.f : .6f);
        }
        for (int i = 0; i < crowd; i++)
            if (active(i) && detail::distanceSq(a.pos, people[i].pos) < 26.f)
                trip(people[i], detail::unitVector(a.pos, people[i].pos, {1, 0}), .86f);
        int i = 0;
        for (auto box : detail::looseCargo) {
            if (!(broken & (1u << i)) && detail::hitsRect(a.pos, 11.f, box)) {
                Vec center{(box.x0 + box.x1) * .5f, (box.z0 + box.z1) * .5f};
                smash({ImpactKind::Cargo, i, center}, detail::unitVector(a.pos, center, {1, 0}));
            }
            ++i;
        }
        auto scorch = [&](Actor &other) {
            if (&other != &a && !other.wreck && detail::distanceSq(a.pos, other.pos) < 13.f)
                other.frontDamage = std::min(1.f, other.frontDamage + .45f);
        };
        scorch(car);
        for (auto &other : traffic)
            scorch(other);
    }
    bool atStart() const { return driving && car.fire <= 0 && !job && gate < 0 && at(gates[0], 4.3f); }
    bool atShopBay() const {
        return driving && at(garage, 4.7f) && car.damage() > 0;
    }
#include "traversal.inc"
    void startMotion(Move next, Vec dest, float face) {
        launch = player.pos;
        landing = dest;
        startYaw = player.yaw;
        turnTo = detail::wrapAngle(face - startYaw);
        initialLift = lift;
        exitPace = 0;
        move = next;
        phase = 0;
        strike = 0;
    }
    bool special(Input in) {
        if (in.action) {
            if (roofLookoutHere()) {
                roofLookouts |= 1u << roofIndex;
                ++pickups;
                reward(15);
                return true;
            }
            const int id = roofLadderHint();
            if (id >= 0) {
                roofLadder = id;
                const auto &ladder = roofLadders[id];
                startMotion(Move::RoofLadder, roofIndex >= 0 ? ladder.bottom() : ladder.top(), ladder.yaw);
                return true;
            }
        }
        if (roofIndex >= 0 || move == Move::RoofLadder) {
            if (move == Move::Walk && in.jump && strike <= 0 && player.stumble <= 0)
                startMotion(Move::Jump, player.pos, player.yaw);
            return true;
        }
        if (bike.riding) {
            if (in.action)
                bikeAction();
            else if (in.attack)
                horn = .48f;
            else if (in.jump && !bike.hop.active()) {
                if (bike.canHop()) bike.hop.start();
                else if (std::abs(bike.speed)<1.15f) bike.fast = !bike.fast;
            }
            return true;
        }
        if (in.action && trailHere()) {
            investigate();
            return true;
        }
        if (in.action && bikeAction())
            return true;
        if (driving) {
            // A second tap at a stop must not eject the driver during boarding.
            if (in.action && (dwell > 0 || (job == Minibus && inBay())))
                return true;
            if (in.action && canInspect()) {
                checks |= 1 << int(model);
                reward(checks == allChecked ? 160 : 45);
                fixCar();
                if (checks == allChecked)
                    navigation = Story;
                return true;
            }
            if (in.action && stopHere() && std::abs(speed) < 1.65f) {
                job = stopHere();
                leg = 0;
                navigation = job == Generator ? Story : job;
                bulletin = 0;
                failure = Failure::None;
                cargoHealth = 1;
                dwell = 0;
                jobClock = job == Minibus     ? 75.f
                           : job == TaxiRun   ? 43.f
                           : job == Medic     ? 65.f
                           : job == Generator ? 48.f
                                              : 55.f;
                if (job == TaxiRun)
                    speed = 0;
                ++pickups;
                return true;
            }
            if (in.action && atStart()) {
                navigation = 0;
                gate = 1;
                raceTime = 38;
                resultTime = 0;
                return true;
            }
            if (in.action && atShopBay() && cash >= repairPrice()) {
                cash -= repairPrice();
                fixCar();
                return true;
            }
            return false;
        }
        if (move == Move::Sit) {
            if (!in.up && !in.down)
                seatHeld = false;
            standRequested |= in.action || in.jump || (!seatHeld && (in.up || in.down));
            if (phase >= 1 && standRequested) {
                // Leave from the open side. Another actor may have walked up to the seat.
                for (float dx : {0.f, -.68f, .68f}) {
                    Vec end{landing.x + dx, landing.z - .86f};
                    if (footFree(end)) {
                        startMotion(Move::Rise, end, detail::pi);
                        break;
                    }
                }
            }
            return true;
        }
        if (move == Move::Swim) {
            if (in.action && hasBuoy()) {
                ++buoy;
                ++pickups;
                navigation = Salvage;
            } else if (in.action && at(waterLadder, 1.8f) && footFree(poolEntry)) {
                if (buoy == 3) {
                    buoy = 0;
                    salvaged++;
                    navigation = Story;
                    reward(75);
                }
                startMotion(Move::Ladder, poolEntry, -detail::pi * .5f);
            }
            return true;
        }
        if (move != Move::Walk)
            return true;
        if (in.action && towable()) {
            cash = std::max(0, cash - repairPrice());
            int slot = towSlot();
            if (slot < 0)
                fixCar();
            else {
                auto &a = traffic[slot];
                a.repair();
                ++repairs;
            }
            return true;
        }
        if (in.action && canRead()) {
            talk = chapter == 6   ? Conversation::Ledger
                   : chapter == 7 ? Conversation::Meter
                                  : Conversation::Handover;
            return true;
        }
        if (in.action && canCollect()) {
            records |= 1 << nextRecord();
            ++found;
            ++pickups;
            reward(found == recordCount ? 100 : 12);
            newTrack = songCount(found) != songCount(found - 1);
            if (found == recordCount && navigation == 3)
                navigation = 0;
            return true;
        }
        if (in.action && atSeat()) {
            seatHeld = in.up || in.down;
            standRequested = false;
            startMotion(Move::Sit, seat(), detail::pi);
            return true;
        }
        if ((in.action || (in.jump && std::sin(player.yaw) > .25f)) && at(poolEntry, 1.44f)) {
            stroking = 0;
            for (auto &r : wake)
                r.age = 2.f;
            startMotion(Move::Dive, {-6.85f, 62}, detail::pi * .5f);
            return true;
        }
        if (in.jump && strike <= 0 && player.stumble <= 0) {
            Vec dest{};
            float face = 0;
            vaultBarrier = chooseVault(dest, face);
            if (vaultBarrier)
                startMotion(Move::Vault, dest, face);
            else
                startMotion(Move::Jump, player.pos, player.yaw);
            return true;
        }
        return false;
    }
    void advanceMotion(Input in, float dt) {
        if (move == Move::RoofLadder)
            return advanceRoofLadder(in, dt);
        if (move == Move::RoofDrop)
            return advanceRoofDrop(dt);
        if (move == Move::Vault)
            return advanceVault(in, dt);
        if (move == Move::Dive || move == Move::Swim || move == Move::Ladder)
            for (auto &r : wake)
                r.age = std::min(2.f, r.age + dt);
        if (move == Move::Walk) {
            walk(in, dt);
            return;
        }
        if (move == Move::Swim) {
            const int turn = int(in.right) - int(in.left), dir = int(in.up) - int(in.down);
            player.yaw = detail::wrapAngle(
                player.yaw + (in.strength > 0 ? std::clamp(detail::wrapAngle(in.bearing - player.yaw),
                                                           -5 * dt, 5 * dt)
                                              : turn * 2.3f * dt));
            stroking = std::min(1.f, stroking + dt * (dir ? 6.f : -4.f));
            stroking = std::max(0.f, stroking);
            const float previousGait = player.gait;
            player.gait = detail::wrapAngle(player.gait + dt * (2.1f + 3.6f * stroking));
            // Each palm strikes once per cycle. Leave rings in world space
            // rather than attaching old splashes to the swimmer's heading.
            if ((previousGait < 0) != (player.gait < 0)) {
                float side = player.gait < 0 ? -.41f : .41f;
                auto at = detail::offset(player.pos, player.yaw, .26f + stroking * .17f);
                splash(detail::offset(at, player.yaw + detail::pi * .5f, side),
                       .22f + stroking * (in.sprint ? .78f : .56f));
            }
            auto p = detail::offset(player.pos, in.strength > 0 ? in.bearing : player.yaw,
                                    dir * dt * (in.sprint ? 2.5f : 1.64f) *
                                        (in.strength > 0 ? in.strength : 1.f));
            // Swim in the sheltered basin, clear of the ferry's hull.
            player.pos = {std::clamp(p.x, -7.52f, 23.f), std::clamp(p.z, 56.6f, 68.4f)};
            lift = -1.73f + .138f * stroking + .043f * std::sin(player.gait);
            return;
        }
        using detail::easeRange;
        const float duration = move == Move::Jump     ? .69f
                               : move == Move::Ladder ? 1.74f
                               : move == Move::Dive   ? .88f
                               : move == Move::Sit    ? .66f
                                                      : .52f;
        if (move == Move::Dive && phase < .825f && phase + dt / duration >= .825f)
            splash(landing, 1.55f);
        phase = std::min(1.f, phase + dt / duration);
        const float t = phase;
        if (move == Move::Jump) {
            walk(in, dt);
            float flight = std::max(0.f, (t - .085f) / .915f);
            const float support = roofIndex >= 0 ? roofLadders[roofIndex].deckHeight - bodyHeight(player.pos) : 0.f;
            lift = support + 4 * flight * (1 - flight) * (detail::sheltered(player.pos) ? .46f : .79f);
        } else {
            float turnEnd = move == Move::Sit ? .67f : move == Move::Ladder ? .26f : .36f;
            player.yaw = detail::wrapAngle(startYaw + turnTo * easeRange(0, turnEnd, t));
            Vec previous = player.pos;
            auto mix = [](Vec a, Vec b, float p) {
                return Vec{a.x + (b.x - a.x) * p, a.z + (b.z - a.z) * p};
            };
            float travel = easeRange(0, 1, t);
            if (move == Move::Ladder) {
                // Catch the rails, climb four rungs, transfer the load to the pier.
                Vec grip{-7.68f, 62};
                auto reach = mix(launch, grip, easeRange(0, .235f, t));
                float rise = std::clamp((t - .205f) / .49f, 0.f, 1.f);
                float step = rise * 4, f = step - std::floor(step);
                lift = initialLift + (-.35f - initialLift) * rise +
                       .028f * std::sin(2 * detail::pi * f) + .35f * easeRange(.675f, .885f, t);
                travel = std::clamp((t - .67f) / .33f, 0.f, 1.f);
                // Match the terminal derivative to the held walking/running
                // speed while keeping the same exact landing for an idle exit.
                float pace = in.up ? (in.sprint ? (rush > 0 ? 6.3f : 5.f) : 2.8f) : 0.f;
                exitPace = detail::approach(exitPace, pace, 18.f * dt);
                float k = exitPace * duration * .33f / (grip.x - landing.x);
                float s = travel * travel;
                player.pos =
                    mix(reach, landing, s * (3 - 2 * travel) + k * s * s * travel * (travel - 1));
                // During the plant neither pose uses the old swim cycle.
                if (t > .5f && t < .7f)
                    player.gait = 1.72f;
            } else {
                if (move == Move::Dive) {
                    lift = .62f * 4 * t * (1 - t) + (-1.73f + .043f * std::sin(player.gait)) * t * t;
                } else if (move == Move::Sit)
                    travel = easeRange(0, .93f, t);
                else if (move == Move::Rise)
                    travel = easeRange(.07f, 1, t);
                player.pos = mix(launch, landing, travel);
            }
            float distance = std::sqrt(detail::distanceSq(previous, player.pos));
            // The incoming walk keeps its phase. The first exit step is already
            // in progress when the player regains steering.
            bool exit = (move == Move::Ladder && t > .76f) || (move == Move::Rise && t > .57f);
            if (exit || (move == Move::Sit && t < .57f)) {
                float stride = exit ? (in.up ? (in.sprint ? 1.4f : 1.f) : 0.f)
                                    : std::min(1.f, distance / (dt * 2.8f));
                detail::animateWalk(player, distance, stride, 0, dt);
            } else if (t > .26f) {
                detail::animateWalk(player, 0, 0, 0, dt);
            }
            if (move == Move::Sit)
                return;
        }
        if (phase >= 1) {
            if (move == Move::Jump)
                recovery = .17f;
            if (move == Move::Dive) {
                move = Move::Swim;
                phase = 0;
            } else
                finishFootMotion();
        }
    }
    void runRace(float dt) {
        resultTime = std::max(0.f, resultTime - dt);
        if (gate < 0)
            return;
        raceTime -= dt;
        if (!driving || raceTime <= 0) {
            gate = -1;
            resultTime = 3;
            victory = false;
            return;
        }
        if (!at(gates[gate], 5.5f))
            return;
        if (gate == 0) {
            ++wins;
            cash += 90;
            resultTime = 4;
            gate = -1;
            victory = true;
        } else
            gate = (gate + 1) % 4;
    }
    bool atPost(int i) const {
        constexpr shift::Role posted[] = {shift::rTong, shift::rHai, shift::rLin};
        for (const auto &e : castAway)
            if (e.active && e.role == posted[i]) return false;
        return true;
    }
    int nearCast() const {
        if (driving || floorHeight(player.pos) > .2f || strike > 0 || detail::shopAt(player.pos) >= 0)
            return -1;
        if (chapter == 0 && atPost(0) && detail::distanceSq(player.pos, detail::cafeCall) < 1.6f * 1.6f)
            return 0;
        for (int i = 0; i < 3; i++)
            if (detail::distanceSq(player.pos, cast[i].pos) < 2.12f * 2.12f && atPost(i))
                return i;
        return -1;
    }
    Vec objective() const {
        if (nightRoute())
            return nightGoal();
        if (job)
            return sideGoal(job);
        if (navigation > 0 && gate < 0)
            return sideGoal(navigation);
        if (gate >= 0)
            return gates[gate];
        return chapterGoal();
    }
    Vec chapterGoal() const {
        switch (chapter) {
        case 0: return detail::cafeCall;
        case 6: return manifestDesk;
        case 7: return coldMeter;
        case 8: return generatorYard;
        case 9: return cast[0].pos;
        case 10: return ending == 1 ? cast[1].pos : coldMeter;
        case 1: return cast[1].pos;
        case 2: return bonus[0];
        case 3: return cast[2].pos;
        case 4: return bonus[1];
        case 5: return pierLightSwitch;
        default: return target();
        }
    }
    bool radioQuest() const { return !completed() && navigation != Parcel; }
    static constexpr int shopPrices[]={20,6,12,25};
    int shopCost() const { return shopPrices[choice]; }
    void answer(Input in) {
        if (in.cancel) {
            talk = Conversation::None;
            return;
        }
        if (talk == Conversation::Decision) {
            if (in.up || in.down)
                choice = 1 - choice;
            if (in.action && chapter == 9) {
                ending = choice + 1;
                chapter = 10;
                navigation = Story;
                talk = Conversation::None;
            }
            return;
        }
        if (talk == Conversation::Handover && in.action && chapter == 10) {
            chapter = lastChapter;
            navigation = Story;
            reward(65);
            talk = Conversation::Epilogue;
            return;
        }
        if (talk == Conversation::Shop) {
            if (in.up || in.down) {
                choice = (choice + (in.down ? 1 : 3)) % 4;
                receipt = Purchase::None;
            }
            if (!in.action)
                return;
            if (choice == 0 && chapter != 3) {
                receipt = chapter > 3 ? Purchase::Owned : Purchase::Wait;
                return;
            }
            if ((choice == 1 && rush > 0) || (choice == 3 && life.armor==50)) {
                receipt = Purchase::Owned;
                return;
            }
            if (choice == 2 && alarm <= 0) {
                receipt = Purchase::Wait;
                return;
            }
            if (cash < shopCost()) {
                receipt = Purchase::Poor;
                return;
            }
            cash -= shopCost();
            receipt = Purchase::Bought;
            if (choice == 0) {
                hasFuse = true;
                chapter = 4;
                navigation = Story;
            }
            if (choice == 1) {
                rush = 20;
                life.heal(20);
            }
            if (choice == 3) life.armor=50;
            if (choice == 2) {
                alarm = 0;
                changedCoat = !changedCoat;
            }
            return;
        }
        if (talk == Conversation::Frequency) {
            if (in.up || in.down)
                radio = (radio + (in.up ? 1 : 4)) % 5;
            if (!in.action)
                return;
            if (radio != 3) {
                receipt = Purchase::Wait;
                return;
            }
            chapter = 5;
            navigation = Story;
            tokens |= 2;
            talk = Conversation::DispatchCall;
            return;
        }
        if (!in.action)
            return;
        if (talk == Conversation::Ledger && chapter == 6) {
            chapter = 7;
            navigation = Story;
        }
        if (talk == Conversation::Meter && chapter == 7) {
            chapter = 8;
            navigation = Story;
        }
        if (talk == Conversation::Cafe && chapter == 0) {
            auto mark = detail::offset(cast[0].pos, cast[0].yaw, 1.56f);
            if (footFree(mark)) player = {mark, cast[0].yaw + detail::pi, 0};
            chapter = 1;
            navigation = Story;
            pierLights = false;
        }
        if (talk == Conversation::Foreman && chapter == 1) {
            chapter = 2;
            navigation = Story;
        }
        if (talk == Conversation::Tape && chapter == 2) {
            chapter = 3;
            navigation = Story;
            tokens |= 1;
            cash += 20;
        }
        talk = Conversation::None;
    }
    float strike = 0, alarm = 0, hitFlash = 0, rush = 0;
    float panic[crowd] = {};
    bool active(int i) const { return i < walkers || !occupied[i - walkers]; }
    int bonusHere() const {
        const int i = indoors(player.pos);
        if (driving || i < 0 || (tokens & (1u << i)) || floorHeight(player.pos) < 2.7f)
            return -1;
        if ((i == 0 && chapter != 2) || (i == 1 && chapter != 4))
            return -1;
        return detail::distanceSq(player.pos, bonus[i]) < 1.5f * 1.5f ? i : -1;
    }
    bool atSoda() const {
        return !driving && detail::shopAt(player.pos) < 0 &&
               (at({-9.1f, 15.5f}, 1.5f) || at({-21.6f, 20.f}, 1.5f));
    }
    bool onDirt() const {
        const auto p = player.pos;
        return (p.x > 36 && p.z > 47) || (p.x < -27 && p.x > -46 && p.z > 26 && p.z < 31);
    }

    float wheelSteer(int i) const { return chassis.steer(frontSteer,i); }

    Vec target() const { return stage == 0 ? pickup : dropoff; }

    bool canUseTarget() const {
        return !driving && floorHeight(player.pos) < .25f &&
               detail::distanceSq(player.pos, target()) <= 1.85f * 1.85f;
    }

    bool canUsePierSwitch() const {
        return !driving && (chapter == 0 || chapter == 5 || completed()) &&
               detail::distanceSq(player.pos, pierLightSwitch) <= 1.35f * 1.35f;
    }

    // -2 means no door in reach, -1 is the last car used by the player.
    int nearestDoor() const {
        if (driving || roofIndex >= 0 || player.stumble > 0 || strike > 0 || detail::shopAt(player.pos) >= 0 ||
            floorHeight(player.pos) > terrain(player.pos.x, player.pos.z) + .18f)
            return -2;
        int best = -2;
        float limit = 3.6f * 3.6f;
        for (int i = -1; i < fleetCount; i++) {
            const auto &vehicle = i < 0 ? car : traffic[i];
            if (vehicle.wreck > 0 || vehicle.fire > 0)
                continue;
            Vec p = vehicle.pos;
            float d = detail::distanceSq(p, player.pos);
            if (d > limit || (i >= 0 && d > 3.25f * 3.25f))
                continue;
            bool clear = true;
            for (int j = 1; j < 12; j++) {
                Vec q{player.pos.x + (p.x - player.pos.x) * j / 12,
                      player.pos.z + (p.z - player.pos.z) * j / 12};
                if (!detail::terrainFree(q, .1f) || floorHeight(q) - terrain(q.x, q.z) > .25f) {
                    clear = false;
                    break;
                }
            }
            if (clear) {
                limit = d;
                best = i;
            }
        }
        return best;
    }
    bool canBoard() const { return nearestDoor() != -2; }
    bool canSteal() const {
        int i = nearestDoor();
        return i >= 0 && occupied[i];
    }
    bool moving(int i) const { return i >= 0 && i < 2 && occupied[i] && trafficSpeed[i] > 1.8f; }
    bool canExit() const {
        Vec exit;
        return driving && exitPosition(exit);
    }

    void step(Input in, float dt) {
        if (story.showing) {
            nightTick(dt, in.action, in.cancel, int(in.down || in.right) - int(in.up || in.left));
            return;
        }
        if (sailing) {
            crossing=std::clamp(crossing+sailing*dt/9.4f,0.f,1.f);
            if (in.cancel) crossing=sailing>0?1.f:0.f;
            carryByLaunch(crossing);
            if (crossing==0 || crossing==1) sailing=0;
            return;
        }
        if (talk == Conversation::None && in.action && helm()) {
            sailing=atSea()?-1:1;
            crossing=sailing>0?0.f:1.f;
            for (auto &e : castAway)
                if (e.active && shift::beats[e.source].set == shift::Deck) e.active=false;
            thought=chat=0;
            return;
        }
        if (talk == Conversation::None) {
            walkOff(dt);
            if (nightRoute() && (depot() || coachTrip()))
                dispatchCoach();
        }
        if (!bike.riding && roofIndex < 0 && nightRoute() && talk == Conversation::None) {
            story.run += dt;
            if (story.node == shift::Escort)
                followKin(dt);
            if (onDeck() && !driving && move == Move::Walk && player.stumble <= 0 &&
                std::abs(player.pos.z - 103.95f) < .63f && std::abs(player.pos.x - dolly().pos.x) < .96f) {
                trip(player, {0, -1}, .61f);
                hurt(12);
                ++hits;
            }
            if (nightNear() && (in.action || (in.attack && story.node == shift::Horn))) {
                if (std::abs(speed) > 1.5f || waiting() || (driving && !coachTrip())) {
                    in.action = false;
                    if (driving && !coachTrip())
                        interact();
                } else {
                    speed = 0;
                    float elapsed = story.run;
                    if (story.node == shift::Horn || story.node == shift::Match) {
                        horn = .15f;
                        hornEcho = .32f;
                    }
                    if (story.node == shift::Match && elapsed < 24.f) {
                        story.flags |= shift::Checked;
                        testHorn = 1.49f;
                    }
                    if (story.node == shift::Horn && driving && model == CarType::Shuttle)
                        story.flags |= shift::Aboard;
                    thought = chat = 0;
                    story.enter(story.node, true);
                    setTime(story.beat().minute);
                    return;
                }
            }
        } else if (!bike.riding && roofIndex < 0 && in.action && talk == Conversation::None && move == Move::Walk) {
            int scene = streetScene();
            if (scene >= 0) {
                thought = chat = 0;
                story.enter(shift::Node(scene), true);
                setTime(story.beat().minute);
                return;
            }
        }
        if (in.action && talk == Conversation::None && !driving && !bike.riding && roofIndex < 0) {
            int id = nearbyExtra();
            if (id >= 0) {
                contactExtra = id;
                chat = 4.4f;
                thought = 0;
                in.action = false;
            }
        }
        if (talk != Conversation::None) {
            answer(in);
            return;
        }
        // X is a press edge. Manual control lasts until the next drive.
        if (in.light && driving && !car.wreck && !car.fire)
            lamps = lightsOn() ? Lamps::Off : Lamps::On;
        // Keep the last button edge for a short landing window. Never carry
        // a contextual A press into another interaction on the far side.
        if (driving || bike.riding || in.action)
            queueTime = 0;
        else if (move == Move::Walk && queueTime > 0 && strike <= 0 && player.stumble <= 0) {
            if (!in.attack && !in.jump) {
                in.jump = queueJump;
                in.attack = !queueJump;
            }
            queueTime = 0;
        } else if ((in.jump || in.attack) &&
                   (move == Move::Jump || move == Move::Vault || move == Move::Rise ||
                    move == Move::Ladder || move == Move::RoofLadder || move == Move::RoofDrop ||
                    (move == Move::Walk && strike > 0))) {
            queueTime = .18f;
            queueJump = in.jump;
        }
        if (driving && in.attack) {
            horn = .55f;
            for (int i = 0; i < crowd; i++)
                if (active(i) && detail::distanceSq(people[i].pos, car.pos) < 49)
                    panic[i] = 1.2f;
        }
        bool consumed = special(in);
        if (!consumed && in.action)
            interact();
        else if (!consumed && in.attack && !driving && player.stumble <= 0 && strike <= 0) {
            ++punches;
            strike = .47f;
        }

        if (talk != Conversation::None)
            return;
        // A delayed frame can advance only a bounded amount of game time.
        if (!(dt > 0.0f))
            return;
        dt = std::min(dt, 0.20f);
        int counter = foodCounter();
        for (int i=0; i<int(std::size(staff)); ++i)
            staff[i].advance(i, counter == i, player.pos.z, dt);
        minutes += (nightRoute() && story.node != shift::Key ? .12f : 2.f) * dt;
        if (minutes >= 1440)
            minutes -= 1440;
        const int steps = static_cast<int>(std::ceil(dt * 60.0f));
        const float tick = dt / static_cast<float>(steps);
        for (int i = 0; i < steps; ++i) {
            if (move != Move::Walk || strike > 0 || player.stumble > 0)
                queueTime = std::max(0.f, queueTime - tick);
            life.step(tick);
            stopLamp.step(driving && (in.brake || dwell>0 || (in.up && in.down) ||
                                   (in.down && speed>.05f) || (in.up && speed<-.05f)), tick);
            discharge=std::max(0.f,discharge-tick);
            recovery = std::max(0.f, recovery - tick);
            alarm = std::max(0.f, alarm - tick);
            fragments = std::max(0.f, fragments - tick);
            hitFlash = std::max(0.f, hitFlash - tick);
            rush = std::max(0.f, rush - tick);
            for (auto &f : panic)
                f = std::max(0.f, f - tick);
            for (auto &f : brakeTimer)
                f = std::max(0.f, f - tick);
            if (strike > .30f && strike - tick <= .30f && !driving)
                strikeContact();
            strike = std::max(0.f, strike - tick);
            decayImpact(carImpact, tick);
            decayImpact(playerImpact, tick);
            for (auto &impact : trafficImpact)
                decayImpact(impact, tick);
            const bool dropping=move==Move::RoofDrop;
            const int fromRoof=roofIndex;
            if (driving && dwell > 0 && (job != Minibus || droppingOff() || dwell > .27f * dwellTime)) {
                // Once the door is moving, keep the vehicle still until the
                // passenger has cleared it. Early departures cancel the wait.
                speed = 0;
                player = car;
            } else if (driving)
                drive(in, tick);
            else if (bike.riding && player.stumble <= 0)
                pedal(in, tick);
            else if (player.stumble > 0.0f) {
                bike.riding = false;
                bike.hop={};
                bike.speed = bike.steer = bike.bank = 0;
                stagger(player, -1, tick);
            } else
                advanceMotion(in, tick);
            if (dropping && fromRoof>=0 && move==Move::Walk && roofIndex<0) {
                const float drop=roofLadders[fromRoof].deckHeight-bodyHeight(player.pos);
                if (drop>2.8f) hurt(int((drop-2.8f)*9));
            }
            horn = std::max(0.f, horn - tick);
            blast = std::max(0.f, blast - tick);
            fireTick(car, tick, true);
            for (int k = 0; k < fleetCount; k++) {
                fireTick(traffic[k], tick, false);
                if (traffic[k].wreck > 0 || traffic[k].fire > 0)
                    trafficSpeed[k] = 0;
            }
            caseTick(in, tick);
            jobs(tick);
            runRace(tick);
            movePedestrians(tick);
            moveTraffic(tick);
            roofSupplies(tick);
            if (life.health<=0) {
                rescuePlayer();
                break;
            }
        }
    }

  private:
    harbour3d::PassingLane passing[walkers]{};
    bool pedestrianForward[walkers] = {true, true, false, true, true, true,
                                       true, true, true,  true, true, true};
    float brakeTimer[2] = {};
    float trafficProgress[2] = {50, 114};
    float trafficSpeed[fleetCount] = {5.f, 4.3f};

    struct Contact {
        ImpactKind kind = ImpactKind::None;
        int index = -1;
        Vec point{}, normal{};

        explicit operator bool() const { return kind != ImpactKind::None; }
    };

    static void decayImpact(Impact &impact, float dt) {
        impact.remaining = std::max(0.0f, impact.remaining - dt);
    }

    static bool registerImpact(Impact &effect, Contact hit, float strength, Vec direction) {
        if (effect.kind == hit.kind && effect.object==hit.index && effect.remaining > .15f && strength < effect.strength + .12f)
            return false;
        effect = {hit.kind,           std::clamp(strength, 0.0f, 1.0f), .34f, hit.point, direction,
                  effect.sequence + 1,hit.index};
        return true;
    }

    static void trip(Actor &person, Vec direction, float strength) {
        const float impulse = std::clamp(strength, .20f, 1.0f);
        if (person.stumble >= impulse)
            return;
        person.stumble = impulse;
        person.stumbleDirection = direction;
    }

    Contact cargoContact(Vec pos, float radius) const {
        int i = 0;
        for (auto b : detail::looseCargo) {
            if (!(broken & (1u << i)) && detail::hitsRect(pos, radius * radius, b))
                return {ImpactKind::Cargo, i, {(b.x0 + b.x1) * .5f, (b.z0 + b.z1) * .5f}};
            ++i;
        }
        return {};
    }
    void smash(Contact c, Vec direction) {
        broken |= 1u << c.index;
        fragments = burstDuration;
        burstDirection = direction;
        burstPosition = c.point;
    }
    Contact footContact(Vec point, int self = -1, const detail::VaultBarrier *crossing = nullptr,
                        const Vec *slideFrom = nullptr) const {
        if (point.z>63 && (bike.riding && (boarding(point) || point.x>-8)) )
            return {ImpactKind::Solid, -1, point};
        if (detail::distanceSq(point, clerk.pos) < .41f ||
            (inCase() && detail::distanceSq(point, clue) < .27f) ||
            (inCase() && trail.phase >= Sneak && detail::distanceSq(point, seal) < .38f) ||
            (inCase() && trail.phase >= Sneak && detail::distanceSq(point, trail.runner.pos) < .41f))
            return {ImpactKind::Solid, -1, point};
        const detail::Bounds *fixture = nullptr;
        if (!detail::terrainFree(point, detail::footRadius, crossing, slideFrom ? &fixture : nullptr)) {
            const Vec normal = fixture ? harbour3d::circleCornerNormal(*slideFrom, *fixture) : Vec{};
            return {ImpactKind::Solid, -1, point, normal};
        }
        if (auto hit = cargoContact(point, detail::footRadius))
            return hit;
        if (!detail::clearOfCar(point, detail::footRadius, car, model))
            return {ImpactKind::Vehicle, -1, point};
        for (int i = 0; i < fleetCount; ++i) {
            if (!detail::clearOfCar(point, detail::footRadius, traffic[i], fleet[i]))
                return {ImpactKind::Vehicle, i, point};
        }
        constexpr float gap = 2.0f * detail::footRadius;
        for (int i = 0; i < crowd; ++i) {
            if (!active(i))
                continue;
            if (self != i && detail::distanceSq(point, people[i].pos) < gap * gap) {
                return {ImpactKind::Pedestrian, i, people[i].pos};
            }
        }
        // Reserve a checked landing until the actor is grounded. Otherwise
        // a passing pedestrian can immobilise a vault half way through.
        if (self>=0 && landingReserved() && detail::distanceSq(point,landing)<gap*gap)
            return {ImpactKind::Pedestrian,-1,landing};
        if (self >= 0 && !driving && roofIndex < 0 && detail::distanceSq(point, player.pos) < gap * gap) {
            return {ImpactKind::Pedestrian, -1, player.pos};
        }
        return {};
    }

    bool footFree(Vec point) const { return !footContact(point); }

    static harbour3d::VehicleHull hull(const Actor &a, CarType type) {
        auto dims=detail::bodySize(type);
        return {a.pos,a.yaw,dims.front,dims.rear,detail::carRadius};
    }
    static float mass(CarType type) {
        return type==CarType::Lorry || type==CarType::Shuttle ? 2.2f :
               type==CarType::Van || type==CarType::Pickup ? 1.4f : type==CarType::Hatch ? .82f : 1.f;
    }
    void crash(Actor &a, CarType type, Actor *b, CarType other, Vec axis, harbour3d::CollisionLoad load,
               bool driverA, bool driverB) {
        const float weight=mass(type), share=b ? mass(other)/(weight+mass(other)) : .5f;
        const float cost=load.severity();
        float before=driverA ? a.damage() : b ? b->damage() : 0;
        a.dent(axis,cost*(b ? 1.65f*share : 1.f));
        if (b) b->dent({-axis.x,-axis.z},cost*1.65f*(1-share));
        if (!driverA && !driverB) return;
        float after=driverA ? a.damage() : b->damage();
        if (before<.52f && after>=.52f) ++glassHits;
        float impulse=load.normal*(b ? 1.6f*(driverA ? share : 1-share) : 1.f);
        if (impulse>6) hurt(std::min(55,int((impulse-6)*4.5f)));
        if (cargoJob()) cargoHealth=std::max(0.f,cargoHealth-.054f*impulse);
    }
    Contact carContact(const Actor &pose, float move) const {
        auto dims=detail::bodySize(model);
        const float front=dims.front-detail::carRadius, rear=detail::carRadius-dims.rear;
        const float lead = move >= 0 ? front : rear;
        const float trail = move >= 0 ? rear : front;
        for (float probe : {lead, 0.0f, trail}) {
            const Vec circle = detail::offset(pose.pos, pose.yaw, probe);
            if (auto hit = cargoContact(circle, detail::carRadius))
                return hit;
            auto blocked=[](Vec p) {
                return !detail::terrainFree(p,detail::carRadius) ||
                       floorHeight(p)-terrain(p.x,p.z)>.09f;
            };
            if (blocked(circle)) {
                Vec from=detail::offset(car.pos,car.yaw,probe);
                Vec n=detail::unitVector(from,circle,detail::offset({},pose.yaw,std::copysign(1.f,move)));
                bool x=blocked({circle.x,from.z}), z=blocked({from.x,circle.z});
                if (x!=z) n=x ? Vec{std::copysign(1.f,n.x),0} : Vec{0,std::copysign(1.f,n.z)};
                return {ImpactKind::Solid,-1,detail::translate(circle,n,detail::carRadius),n};
            }
        }
        auto movingHull=hull(pose,model);
        for (int i=0;i<fleetCount;++i) {
            harbour3d::VehicleHull::Hit hit;
            if (movingHull.contact(hull(traffic[i],fleet[i]),hit))
                return {ImpactKind::Vehicle,i,hit.point,hit.normal};
        }
        for (int i = 0; i < crowd; ++i) {
            if (!active(i))
                continue;
            if (!detail::clearOfCar(people[i].pos, detail::footRadius, pose, model)) {
                return {ImpactKind::Pedestrian, i, people[i].pos};
            }
        }
        return {};
    }

    bool exitPosition(Vec &position) const {
        if (std::fabs(speed) > 1.0f)
            return false;
        for (float direction : {-detail::pi / 2.0f, detail::pi / 2.0f, detail::pi, 0.0f}) {
            const bool sideways = std::fabs(direction) == detail::pi / 2.0f;
            const float bumper = direction == 0 ? detail::bodySize(model).front : detail::bodySize(model).rear;
            position = detail::offset(car.pos, car.yaw + direction, sideways ? 1.65f : bumper + .46f);
            if (footFree(position))
                return true;
        }
        return false;
    }

    void startAlarm(Vec pos) {
        alarm = 8;
        for (int i = 0; i < crowd; i++)
            if (active(i) && detail::distanceSq(pos, people[i].pos) < 42.25f)
                panic[i] = 3.6f;
    }
    void strikeContact() {
        const Vec forward = detail::offset({}, player.yaw, 1);
        if (hitRunner(forward))
            return;
        int victim = -1;
        float range = 1.45f * 1.45f;
        for (int i = 0; i < crowd; i++) {
            if (!active(i))
                continue;
            Vec p = people[i].pos;
            float dist = detail::distanceSq(p, player.pos);
            if (dist >= range || std::abs(floorHeight(p) - floorHeight(player.pos)) > .54f)
                continue;
            Vec dir = detail::unitVector(player.pos, p, forward);
            if (dir.x * forward.x + dir.z * forward.z < .56f)
                continue;
            bool clear = true;
            for (int k = 1; k <= 4; k++)
                if (!detail::terrainFree(detail::translate(player.pos, dir, std::sqrt(dist) * k / 5.f),
                                         .06f))
                    clear = false;
            if (clear) {
                range = dist;
                victim = i;
            }
        }
        // Sweep the fist up to the first obstacle along the facing direction.
        for (float r = .22f; r <= 1.36f && r * r < range; r += .16f) {
            const Vec p = detail::translate(player.pos, forward, r);
            if (!detail::terrainFree(p, .085f))
                break;
            if (!car.wreck && !detail::clearOfCar(p, .12f, car, model)) {
                float before = car.damage();
                car.frontDamage = std::min(1.f, car.frontDamage + .13f);
                if (before < .52f && car.damage() >= .52f)
                    ++glassHits;
                registerImpact(carImpact, {ImpactKind::Solid, -1, p}, .23f, forward);
                startAlarm(player.pos);
                return;
            }
            if (auto hit = cargoContact(p, .16f)) {
                smash(hit, forward);
                return;
            }
        }
        if (victim >= 0) {
            Actor &a = people[victim];
            trip(a, detail::unitVector(player.pos, a.pos, forward), .93f);
            startAlarm(a.pos);
            ++hits;
            hitFlash = .27f;
        }
    }
    void takeVehicle(int i) {
        if (moving(i)) {
            brakeTimer[i] = 3.4f;
            return;
        }
        if (i >= 0) {
            if (occupied[i]) {
                // Find a clear kerb for the driver on the far side before swapping ownership.
                Vec escape{};
                bool room = false;
                for (float angle : {detail::pi / 2, -detail::pi / 2, detail::pi, 0.f}) {
                    Vec p = detail::offset(traffic[i].pos, traffic[i].yaw + angle,
                                           std::abs(angle) == detail::pi / 2 ? 1.59f : 2.65f);
                    if (detail::distanceSq(player.pos, p) > .92f && footFree(p)) {
                        escape = p;
                        room = true;
                        break;
                    }
                }
                if (!room)
                    return;
                people[walkers + i] = {escape, traffic[i].yaw, 0};
                occupied[i] = false;
                trafficSpeed[i] = 0;
                ++thefts;
                theftScene = traffic[i].pos;
                getaway = 8;
                startAlarm(escape);
            }
            std::swap(car, traffic[i]);
            std::swap(model, fleet[i]);
            trafficImpact[i] = {};
            carImpact = {};
        }
        speed = frontSteer = 0;
        for (auto &roll : wheelRoll)
            roll = car.gait;
        lamps = Lamps::Auto;
        driving = true;
        player = car;
    }
    void interact() {
        if (driving) {
            Vec exit;
            if (exitPosition(exit)) {
                driving = false;
                speed = 0;
                player = {exit, car.yaw, 0};
            }
        } else if (nearCast() >= 0 && (!canUseTarget() || radioQuest())) {
            int contact = nearCast();
            talk = contact == 0 && chapter == 9                   ? Conversation::Decision
                   : contact == 1 && chapter == 10 && ending == 1 ? Conversation::Handover
                   : contact == 0                                 ? Conversation::Cafe
                   : contact == 1                                 ? Conversation::Foreman
                                                                  : Conversation::Shop;
            receipt = Purchase::None;
            choice = 0;
        } else if (canUseTarget()) {
            if (stage == 1) {
                ++deliveries;
                cash += 40;
            }
            stage = (stage + 1) % 3;
            navigation = stage == 2 ? Story : Parcel;
        } else if (canUsePierSwitch()) {
            if (chapter == 5 && hasFuse) {
                pierLights = true;
                navigation = Story;
                hasFuse = false;
                chapter = 6;
                cash += 120;
                talk = Conversation::Restored;
            } else
                pierLights = !pierLights;
        } else if (bonusHere() >= 0) {
            radio = 0;
            receipt = Purchase::None;
            talk = bonusHere() == 1 ? Conversation::Frequency : Conversation::Tape;
        } else if (int shop = foodCounter(); shop >= 0) {
            if (cash >= mealPrice(shop) && rush <= 0) {
                cash -= mealPrice(shop);
                rush = shop == 0 ? 25 : 40;
                life.heal(shop==0 ? 35 : 55);
                staff[shop].paid = true;
            }
        } else if (atSoda() || atMarket()) {
            bool fruit = atMarket();
            int price = fruit ? 5 : 3;
            if (cash >= price && rush <= 0) {
                cash -= price;
                life.heal(fruit ? 25 : 15);
                rush = fruit ? 30 : 15;
            }
        } else {
            int i = nearestDoor();
            if (i != -2)
                takeVehicle(i);
        }
    }

    Contact slideFoot(Actor &person, Vec next, int self) {
        Contact hit;
        Vec corner{};
        const Vec start = person.pos;
        const Vec *slideFrom = self < 0 ? &person.pos : nullptr;
        float stepLimit = (companionway(next) || companionway(person.pos)) ? .23f : (highStreetSteps(next) || highStreetSteps(person.pos)) ? .18f : .16f;
        if (next.x != person.pos.x &&
            std::abs(floorHeight({next.x, person.pos.z}) - floorHeight(person.pos)) < stepLimit) {
            hit = footContact({next.x, person.pos.z}, self, nullptr, slideFrom);
            corner = hit.normal;
            if (!hit)
                person.pos.x = next.x;
        }
        if (next.z != person.pos.z &&
            std::abs(floorHeight({person.pos.x, next.z}) - floorHeight(person.pos)) < stepLimit) {
            const auto forward = footContact({person.pos.x, next.z}, self, nullptr, slideFrom);
            if (!forward)
                person.pos.z = next.z;
            else {
                if (forward.normal.x != 0)
                    corner = forward.normal;
                if (!hit)
                    hit = forward;
            }
        }
        if (self < 0 && corner.x != 0 && corner.z != 0 &&
            detail::distanceSq(start, person.pos) < .04f * detail::distanceSq(start, next)) {
            const Vec remaining{next.x - person.pos.x, next.z - person.pos.z};
            const Vec delta = harbour3d::slideVector(remaining, corner);
            const Vec tangent{person.pos.x + delta.x, person.pos.z + delta.z};
            if (std::abs(floorHeight(tangent) - floorHeight(person.pos)) < stepLimit && !footContact(tangent, self))
                person.pos = tangent;
        }
        return hit;
    }

    void stagger(Actor &person, int self, float dt) {
        const auto displaced =
            detail::translate(person.pos, person.stumbleDirection, 2.8f * person.stumble * dt);
        const Vec before = person.pos;
        slideFoot(person, displaced, self);
        const float moved = std::sqrt(detail::distanceSq(before, person.pos));
        detail::animateWalk(person, -moved, .58f * person.stumble, 0, dt);
        person.stumble = std::max(0.0f, person.stumble - 1.6f * dt);
    }

    void walk(Input in, float dt) {
        const int turn = static_cast<int>(in.right) - static_cast<int>(in.left);
        const float rotation =
            in.strength > 0 ? std::clamp(detail::wrapAngle(in.bearing - player.yaw), -8.f * dt, 8.f * dt)
                            : turn * 2.6f * dt;
        const float oldYaw = player.yaw;
        player.yaw = detail::wrapAngle(player.yaw + rotation);
        const int direction = static_cast<int>(in.up) - static_cast<int>(in.down);
        if (direction == 0) {
            if (turn) {
                // During a step turn the planted shoe, not the pelvis, is the pivot.
                const float support = std::cos(player.turnGait) >= 0 ? -.105f : .105f;
                const auto planted = detail::offset(player.pos, oldYaw + detail::pi * .5f, support);
                const auto center = detail::offset(planted, player.yaw + detail::pi * .5f, -support);
                if (roofIndex >= 0 ? roofFootFree(center) : footFree(center))
                    player.pos = center;
            }
            detail::animateWalk(player, 0, 0, rotation, dt);
            return;
        }
        const bool running = direction > 0 && in.sprint;
        const float pace = direction < 0 ? 1.65f : running ? (rush > 0 ? 6.3f : 5.0f) : 2.8f;
        const Vec start = player.pos;
        const Vec next = in.strength > 0
                             ? detail::offset(start, in.bearing, in.strength * pace * dt)
                             : detail::offset(start, oldYaw + rotation * .5f, direction * pace * dt);
        if (roofIndex >= 0) {
            if (move == Move::Walk && leaveRoof(next))
                return;
            if (roofFootFree({next.x, player.pos.z}))
                player.pos.x = next.x;
            if (roofFootFree({player.pos.x, next.z}))
                player.pos.z = next.z;
            lift = roofLadders[roofIndex].deckHeight - bodyHeight(player.pos);
        }
        const Contact hit = roofIndex >= 0 ? Contact{} : slideFoot(player, next, -1);
        if (hit) {
            const Vec force = detail::unitVector(start, next, {});
            const bool fresh = registerImpact(playerImpact, hit, running ? .33f : .13f, force);
            if (fresh && running && hit.kind == ImpactKind::Pedestrian) {
                trip(people[hit.index], force, .36f);
            }
        }
        const float distance = std::sqrt(detail::distanceSq(start, player.pos));
        const float stride = (running ? 1.4f : 1.0f) * std::min(distance / (pace * dt), 1.0f);
        detail::animateWalk(player, direction * distance, stride, rotation, dt);
    }

    Actor poseAfterDrive(float distance, float curvature) const {
        return chassis.integrate(car,distance,curvature);
    }
    void rollWheels(float distance, float rotation) {
        chassis.rollWheels(distance,rotation,wheelDistance,wheelRoll);
        car.gait=wheelRoll[2];
    }

    void drive(Input in, float dt) {
        const float oldSpeed = speed;
        if (in.brake || (in.up && in.down)) {
            speed = detail::approach(speed, 0.0f, 11.0f * dt);
        } else if (in.up) {
            const auto motor = motors[int(model)];
            speed = detail::approach(speed, onDirt() ? 9.f : motor.speed,
                                     (speed < 0 ? 9.f : motor.acceleration*(1.f-.52f*car.frontDamage)) * dt);
        } else if (in.down) {
            speed = detail::approach(speed, -4.5f, (speed > 0.0f ? 9.0f : 3.5f) * dt);
        } else {
            speed = detail::approach(speed, 0.0f, 1.3f * dt);
        }

        speed = std::min(speed, 15.f - 7.f * car.frontDamage);
        if (car.fire > 0)
            speed = detail::approach(speed, 0, dt * 15.f);
        const float movementSpeed = (oldSpeed + speed) * 0.5f;
        if (job == Minibus) {
            // Integrate discomfort by time, not display frames. Braking at
            // walking pace to line up with the kerb is deliberately free.
            float corner =
                std::abs(std::tan(frontSteer)) * movementSpeed * movementSpeed / detail::wheelbase;
            if ((in.brake && std::abs(oldSpeed) > 6.f) || corner > 5.5f)
                cargoHealth = std::max(0.f, cargoHealth - dt * .20f);
        }
        const int turn = static_cast<int>(in.right) - static_cast<int>(in.left);
        const float lateralLimit = in.brake ? 4.5f : 6.3f;
        const float steerLimit =
            std::min(0.62f, std::atan2(detail::wheelbase * lateralLimit, movementSpeed * movementSpeed));
        const float steerSpeed = (turn == 0 ? 2.9f : 2.5f) *
                                 (1.f-.28f*std::max(car.leftDamage,car.rightDamage));
        frontSteer = detail::approach(
            frontSteer, (in.steering != 0 ? in.steering : float(turn)) * steerLimit, steerSpeed * dt);

        const float move = movementSpeed * dt;
        if (move != 0.0f) {
            const float curvature = std::tan(frontSteer) / detail::wheelbase;
            Actor next = poseAfterDrive(move, curvature);
            float fraction = 1.0f;
            Contact hit = carContact(next, move);
            if (hit.kind == ImpactKind::Cargo && std::fabs(movementSpeed) > 3.0f) {
                smash(hit, detail::offset({}, next.yaw, std::copysign(1.f, move)));
                speed *= .77f;
                hit = carContact(next, move);
            }
            if (hit) {
                // Stop at contact along the same arc. A blocked car cannot gain yaw
                // independently of translation, including against angled corners.
                fraction=harbour3d::safeFraction([&](float u) {
                    return u==1.f || bool(carContact(poseAfterDrive(move*u,curvature),move));
                },5);
                if (fraction > 0.0f)
                    next = poseAfterDrive(move * fraction, curvature);
                const bool vehicle=hit.kind==ImpactKind::Vehicle;
                Vec forward=detail::offset({},next.yaw,std::copysign(1.f,move));
                Vec direction=(vehicle || hit.kind==ImpactKind::Solid) ? hit.normal : forward;
                Vec otherVelocity=vehicle && hit.index<2 && occupied[hit.index] ?
                    detail::offset({},traffic[hit.index].yaw,trafficSpeed[hit.index]) : Vec{};
                auto load=harbour3d::CollisionLoad::measure(detail::offset({},next.yaw,movementSpeed),
                                                          otherVelocity,direction);
                const float impactSpeed=load.impulse();
                const float minimumImpact = hit.kind == ImpactKind::Pedestrian ? .34f : .9f;
                if (impactSpeed > minimumImpact) {
                    const float strength = std::clamp(impactSpeed / 10.0f, .10f, 1.0f);
                    bool fresh = registerImpact(carImpact, hit, strength, direction);
                    if (fresh && job == Minibus && hit.kind == ImpactKind::Pedestrian)
                        cargoHealth = std::max(0.f, cargoHealth - .45f);
                    if (fresh && (vehicle || hit.kind==ImpactKind::Solid))
                        crash(next,model,vehicle ? &traffic[hit.index] : nullptr,
                              vehicle ? fleet[hit.index] : model,direction,load,true,false);
                    if (hit.kind == ImpactKind::Pedestrian) {
                        trip(people[hit.index], detail::unitVector(next.pos, hit.point, direction),
                             strength);
                    } else if (hit.kind == ImpactKind::Vehicle) {
                        registerImpact(trafficImpact[hit.index], {ImpactKind::Vehicle, -1, hit.point},
                                       strength, direction);
                        trafficSpeed[hit.index] = 0.0f;
                    }
                }
                speed = hit.kind != ImpactKind::Pedestrian && impactSpeed > 2.0f
                            ? -std::copysign(std::min(.85f, impactSpeed * .10f), movementSpeed)
                            : 0.0f;
            }
            if (fraction <= 0) {
                car.frontDamage = next.frontDamage;
                car.rearDamage = next.rearDamage;
                car.leftDamage = next.leftDamage;
                car.rightDamage = next.rightDamage;
            }
            if (fraction > 0.0f) {
                car = next;
                rollWheels(move * fraction, curvature * move * fraction);
            }
        }
        player = car;
    }

    void movePedestrians(float dt) {
        for (int i = 0; i < crowd; ++i) {
            if (!active(i))
                continue;

            Actor &person = people[i];
            if (i >= 8 && i < walkers && detail::distanceSq(person.pos, player.pos) > 36 * 36)
                continue;
            if (person.stumble > 0.0f) {
                stagger(person, i, dt);
                continue;
            }
            if (panic[i] > 0) {
                Vec dir = detail::unitVector(player.pos, person.pos, {1, 0});
                float turn = std::clamp(detail::wrapAngle(std::atan2(dir.x, dir.z) - person.yaw),
                                        -7 * dt, 7 * dt);
                person.yaw = detail::wrapAngle(person.yaw + turn);
                Vec old = person.pos;
                slideFoot(person, detail::offset(old, person.yaw, 3.45f * dt), i);
                float run = std::sqrt(detail::distanceSq(old, person.pos));
                detail::animateWalk(person, run, run > 0 ? 1.4f : 0, turn, dt);
                continue;
            }
            if (i >= walkers) {
                detail::animateWalk(person, 0, 0, 0, dt);
                continue;
            }
            const auto &route = detail::walks[i];
            bool &forward = pedestrianForward[i];
            const Vec axis{(route.end.x - route.start.x) / route.length,
                           (route.end.z - route.start.z) / route.length};
            const float along =
                (person.pos.x - route.start.x) * axis.x + (person.pos.z - route.start.z) * axis.z;
            const float progress = std::clamp(along, 0.0f, route.length);
            const auto end = forward ? route.end : route.start;
            Vec direction = forward ? axis : Vec{-axis.x, -axis.z};
            const bool turning = detail::distanceSq(person.pos, end) < .06f * .06f;
            const Vec before = person.pos;
            if (turning) {
                direction = {-direction.x, -direction.z};
                passing[i].side=0;
            } else {
                const float toEndpoint = std::min(progress, route.length - progress);
                const float ease = .42f + .58f * std::clamp(toEndpoint / .86f, 0.0f, 1.0f);
                const float ahead = std::clamp(progress + (forward ? .74f : -.74f), 0.0f, route.length);
                Vec aim = detail::translate(route.start, axis, ahead);
                if (!driving && roofIndex<0 && !sailing && detail::distanceSq(player.pos,person.pos)<9.f)
                    aim=passing[i].aim(person.pos,direction,aim,player.pos,bike.riding ? 1.32f : 1.08f);
                else passing[i].side=0;
                direction = detail::unitVector(person.pos, aim, direction);
                const float move =
                    std::min(route.speed * ease * dt, std::sqrt(detail::distanceSq(person.pos, aim)));
                const auto next = detail::translate(person.pos, direction, move);
                if (!footContact(next, i)) {
                    person.pos = next;
                } else {
                    for (float side : {1.0f, -1.0f}) {
                        const Vec detour{direction.x * .25f + side * direction.z * .96f,
                                         direction.z * .25f - side * direction.x * .96f};
                        const auto sideStep = detail::translate(person.pos, detour, move * .78f);
                        if (footContact(sideStep, i))
                            continue;
                        person.pos = sideStep;
                        direction = detour;
                        break;
                    }
                }
            }
            const float desired = std::atan2(direction.x, direction.z);
            const float difference = detail::wrapAngle(desired - person.yaw);
            const float rotation = std::clamp(difference, -2.6f * dt, 2.6f * dt);
            person.yaw = detail::wrapAngle(person.yaw + rotation);
            if (turning && std::fabs(difference) <= 2.6f * dt)
                forward = !forward;
            const float moved = std::sqrt(detail::distanceSq(before, person.pos));
            detail::animateWalk(person, moved, std::min(1.0f, moved / (route.speed * dt)), rotation, dt);
        }
    }

    void moveTraffic(float dt) {
        for (int i = 0; i < 2; ++i) {
            if (!occupied[i] || traffic[i].fire > 0 || traffic[i].wreck > 0)
                continue;
            const auto &route = detail::trafficRoutes[i];
            const float length = detail::routeLength(route);
            auto along = [&](float offset) {
                const float progress = trafficProgress[i] + offset;
                return progress >= length ? progress - length : progress;
            };
            const Actor preview = detail::trafficAlong(route, along(.95f + trafficSpeed[i] * .28f), 0);
            auto detects = [&](const Actor &pose, float buffer) -> Contact {
                auto movingHull=hull(pose,fleet[i]);
                harbour3d::VehicleHull::Hit surface;
                if (movingHull.contact(hull(car,model),surface,buffer))
                    return {ImpactKind::Vehicle,-1,surface.point,surface.normal};
                for (int j=0;j<fleetCount;j++)
                    if (j!=i && movingHull.contact(hull(traffic[j],fleet[j]),surface,buffer))
                        return {ImpactKind::Vehicle,j,surface.point,surface.normal};
                if (landingReserved() && !detail::clearOfCar(landing,detail::footRadius+buffer,pose,fleet[i]))
                    return {ImpactKind::Solid,-1,landing};
                if (!driving && roofIndex<0 && move!=Move::RoofLadder && !detail::clearOfCar(player.pos, detail::footRadius + buffer, pose, fleet[i])) {
                    return {ImpactKind::Pedestrian, -1, player.pos};
                }
                for (int j = 0; j < crowd; ++j) {
                    if (!active(j))
                        continue;
                    if (!detail::clearOfCar(people[j].pos, detail::footRadius + buffer, pose, fleet[i])) {
                        return {ImpactKind::Pedestrian, j, people[j].pos};
                    }
                }
                return {};
            };
            const bool yielding = brakeTimer[i] > 0 || static_cast<bool>(detects(preview, .35f));
            auto &vehicle = traffic[i];
            const float power = 1.f-.52f*vehicle.frontDamage;
            trafficSpeed[i] = detail::approach(trafficSpeed[i], yielding ? 0.0f : route.speed*power,
                                               (yielding ? 8.5f : 3.0f*power) * dt);
            const float distance = trafficSpeed[i] * dt;
            if (distance == 0)
                continue;
            const float progress = along(distance);
            const Actor next = detail::trafficAlong(
                route, progress, detail::wrapAngle(traffic[i].gait + distance * 2.9f));
            const Contact hit = detects(next, 0);
            if (hit) {
                const Vec direction =
                    detail::unitVector(next.pos, hit.point, detail::offset({}, next.yaw, 1));
                const float strength = trafficSpeed[i] * .17f;
                if (strength > .11f) {
                    bool fresh=registerImpact(trafficImpact[i], hit, strength, direction);
                    if (fresh && hit.kind==ImpactKind::Vehicle) {
                        int j=hit.index;
                        auto &other=j<0 ? car : traffic[j];
                        float previous=j<0 ? speed : j<2 && occupied[j] ? trafficSpeed[j] : 0.f;
                        auto load=harbour3d::CollisionLoad::measure(detail::offset({},next.yaw,trafficSpeed[i]),
                            detail::offset({},other.yaw,previous),hit.normal);
                        Vec reverse{-hit.normal.x,-hit.normal.z};
                        if (registerImpact(j<0 ? carImpact : trafficImpact[j],
                                           {ImpactKind::Vehicle,i,hit.point},strength,reverse))
                            crash(traffic[i],fleet[i],&other,j<0 ? model : fleet[j],hit.normal,load,false,j<0 && driving);
                        if (j>=0) trafficSpeed[j]=0;
                    }
                    if (hit.kind == ImpactKind::Pedestrian) {
                        Actor &pedestrian = hit.index < 0 ? player : people[hit.index];
                        trip(pedestrian, direction, strength);
                        if (hit.index < 0 &&
                            registerImpact(playerImpact, {ImpactKind::Vehicle, i, player.pos}, strength,direction))
                            hurt(int(strength*38));
                    }
                }
                trafficSpeed[i] = 0;
                continue;
            }
            trafficProgress[i] = progress;
            // trafficAlong only computes a pose. Replacing the actor here
            // would silently repair it on its first step after a crash.
            vehicle.pos = next.pos;
            vehicle.yaw = next.yaw;
            vehicle.gait = next.gait;
        }
    }
};

#include "continuity.inc"
} // namespace tide
