#pragma once
#include <cmath>
#include <cstdint>
namespace coast {
constexpr float pi = 3.14159265f, step = 1.f / 60, pavement = 5.4f, wall = 7.5f;
constexpr int sections = 144, drivers = 4, laps = 3;
constexpr int course_count = 4;
constexpr int coin_limit = 10;
enum class Car : uint8_t { sunbreak, tide, canyon, gale, count };
constexpr int car_count = int(Car::count);
struct CarSpec {
    float power, drag, grip, steering, drift_charge;
    unsigned paint;
    uint8_t speed_bar, launch_bar, grip_bar;
};
constexpr CarSpec car_specs[] = {
    {11.7f, .0140f, 6.50f, 1.00f, 1.00f, 0xffbc2d, 3, 3, 3},
    {10.9f, .0150f, 7.70f, 1.12f, 1.12f, 0x24cbba, 2, 2, 5},
    {13.2f, .0180f, 6.80f, 1.04f,  .96f, 0xed642f, 2, 5, 4},
    {10.6f, .0108f, 5.85f,  .93f,  .91f, 0x9e82fc, 5, 2, 2},
};
static_assert(sizeof(car_specs) / sizeof(*car_specs) == car_count);
enum class RaceStyle : uint8_t { competitive, time_trial, stunt };
enum class Stunt : uint8_t { drift, jump, pad };
constexpr int stunt_silver = 850;
constexpr int silver_trial_seconds[course_count] = {71, 77, 80, 82};
struct StuntRun {
    int score = 0, combo = 0, points = 0;
    Stunt last = Stunt::drift;
    float until = 0, furthest = 0, last_drift = -100.f;
    uint8_t obstacles = 0; // two ramp and three pad bits, once per lap
    void award(Stunt move, int value, float now, float progress, int obstacle);
};
int drift_level(float charge);
float steering_response(float travel);
struct V {
    float x = 0, z = 0;
    V operator+(V b) const { return {x + b.x, z + b.z}; }
    V operator-(V b) const { return {x - b.x, z - b.z}; }
    V operator*(float k) const { return {x * k, z * k}; }
};
inline float dot(V a, V b) { return a.x * b.x + a.z * b.z; }
inline float length(V v) { return std::sqrt(dot(v, v)); }
inline V unit(V v) { return v * (1.f / (length(v) + .000001f)); }
inline V right(V v) { return {v.z, -v.x}; }
inline V direction(float angle) { return {std::sin(angle), std::cos(angle)}; }
inline float angle(V v) { return std::atan2(v.x, v.z); }
inline float wrap(float a) { return std::remainder(a, 2 * pi); }
V stick_look(int16_t x, int16_t y);
float stick_pedal(int16_t x, int16_t y);
struct Node {
    V p, side;
    float y, s, len;
};
struct Contact {
    int index;
    float t, s, lateral, height;
    V center, normal;
};
struct TrackTree {
    V p;
    float y, height;
    int seed;
};
struct Course {
    Node nodes[sections];
    TrackTree trees[48]{};
    uint8_t roadside[sections]{};
    int tree_count = 0;
    float meters = 0;
    int id = 0;
    void build(int which);
    Contact project(V p, int hint) const;
    Contact at(float s) const;
    bool scenery_clear(V p, float clearance) const;
};
enum class Item : uint8_t { none, turbo, shield, buoy, ring };
struct Pickup {
    V p;
    float y, cooldown;
};
struct CourseItem {
    Item type;
    int owner;
    float s, lane, life, y, heading;
    V p;
};
struct BoostPad {
    V p, forward;
    float y;
};
struct Ramp {
    float s, lane;
    static constexpr float approach = 6.f, half_width = 1.38f, rise = 1.05f;
    float height(float offset, float lateral) const {
        return offset < -approach || offset >= 0 || std::abs(lateral - lane) >= half_width
                   ? 0 : rise * (1 + offset / approach);
    }
};
struct Kart {
    V p, velocity;
    float yaw = 0, spin = 0, y = 0, vy = 0, steer = 0, rider_lean = 0;
    float wheel_phase = 0, drift = 0, boost = 0, progress = 0, finish = 0, hit = 0;
    Item item = Item::none;
    Car car = Car::sunbreak;
    float shield = 0, slow = 0, use_delay = 0;
    float pad_cooldown = 0;
    float surface_y = 0, ramp_grade = 0;
    float airborne = 0, trick_pose = 0;
    bool trick = false;
    int coins = 0;
    int section = 0;
    int launch_ramp = 0;
};
struct Control {
    float steer = 0;
    float brake = 0;
    bool drift = false;
    float throttle = 0;
};
struct TireMark {
    V axle, across;
    float y, cross_slope, time;
    bool joined;
};
struct Race {
    static constexpr int max_marks = 32;
    TireMark marks[max_marks]{};
    int next_mark = 0, mark_count = 0;
    bool marking = false;
    Course course;
    Kart k[drivers];
    Pickup pickups[12]{};
    Pickup coins[18]{};
    BoostPad pads[3]{};
    Ramp ramps[2]{};
    CourseItem objects[8]{};
    uint32_t draw_seed = 1;
    bool use_item(int i, bool backwards = false);
    bool perform_trick();
    void update_items();
    float countdown = 3, time = 0;
    float lap_started = 0, best_lap = 0;
    float last_lap = 0, lap_delta = 0;
    int completed_laps = 0, entrants = drivers;
    RaceStyle style = RaceStyle::competitive;
    int lap_goal = laps;
    StuntRun stunt;
    int trial_boosts = 0, tricks = 0;
    bool start_throttle = false, rocket_start = false;
    int rank = 4;
    void start(int which, RaceStyle kind = RaceStyle::competitive, Car player_car = Car::sunbreak);
    void advance(Control player);
    Control pilot(int i) const;
    int position(int i) const;
};
void collide(Kart &a, Kart &b);
} // namespace coast
