#include "race.hpp"
#include <algorithm>
#include <iterator>
namespace coast {
namespace {
constexpr int knots = 12, divs = sections / knots;
struct RouteDefinition {
    V waypoints[knots];
    float base, swell, detail;
};
#include "art/blender/course_routes.inc"
static_assert(std::size(route_definitions) == course_count);
V spline(V a, V b, V c, V d, float t) {
    return (b * 2 + (c - a) * t + (a * 2 - b * 5 + c * 4 - d) * (t * t) +
            (b * 3 - a - c * 3 + d) * (t * t * t)) *
           .5f;
}
int loop(int i) { return (i + sections) % sections; }
float clamp(float x, float lo, float hi) { return std::clamp(x, lo, hi); }
float axis_position(int16_t axis) {
    return axis / (axis < 0 ? 32768.f : 32767.f);
}
float stick_curve(float input, float linear_weight) {
    constexpr float deadzone = .13f;
    const float travel = clamp((std::abs(input) - deadzone) / (1.f - deadzone), 0.f, 1.f);
    return std::copysign(travel * (linear_weight + (1.f - linear_weight) * travel), input);
}
Contact point(const Course &c, int i, float t) {
    const auto &a = c.nodes[i], &b = c.nodes[loop(i + 1)];
    return {i,
            t,
            a.s + t * a.len,
            0,
            a.y + (b.y - a.y) * t,
            a.p + (b.p - a.p) * t,
            unit(a.side * (1 - t) + b.side * t)};
}
} // namespace
int drift_level(float charge) {
    return int(charge >= .50f) + int(charge >= .95f) + int(charge >= 1.45f);
}

float steering_response(float input) {
    return stick_curve(input, .35f);
}
V stick_look(int16_t x, int16_t y) {
    V input{axis_position(x), axis_position(y)};
    const float radius = length(input);
    constexpr float deadzone = .17f;
    if (radius <= deadzone) return {};
    const float travel = clamp((radius - deadzone) / (1 - deadzone), 0, 1);
    return input * (travel / radius);
}
float stick_pedal(int16_t x, int16_t y) {
    // Leave diagonal steering alone. A deliberate push towards the top or
    // bottom of the stick gates acceleration or braking.
    const float vertical = stick_curve(axis_position(y), .65f);
    const float gate = clamp(std::abs(stick_curve(axis_position(x), .65f)) * 1.35f, .20f, .98f);
    const float travel = std::max(0.f, (std::abs(vertical) - gate) / (1.f - gate));
    return std::copysign(travel, vertical);
}

void Course::build(int which) {
    id = std::clamp(which, 0, course_count - 1);
    meters = 0;
    const auto &route = route_definitions[id];
    const auto &v = route.waypoints;
    for (int i = 0; i < sections; ++i) {
        int j = i / divs;
        float t = float(i % divs) / divs, phase = 2 * pi * i / sections;
        nodes[i].p = spline(v[(j + 11) % 12], v[j], v[(j + 1) % 12], v[(j + 2) % 12], t);
        nodes[i].y = route.base + route.swell * std::sin(2 * phase - .5f) +
                     route.detail * std::sin(3 * phase + .4f);
    }
    for (int i = 0; i < sections; ++i) {
        auto &n = nodes[i];
        n.side = right(unit(nodes[loop(i + 1)].p - nodes[loop(i - 1)].p));
        n.s = meters;
        n.len = length(nodes[loop(i + 1)].p - n.p);
        meters += n.len;
    }
    tree_count = 0;
    for (int i = 0; i < sections; ++i) {
        const auto &n = nodes[i];
        roadside[i] = 0;
        if (id < 2 && i % 36 == 6 && scenery_clear(n.p + n.side * 10.9f, 8.6f))
            roadside[i] |= 1;
        if (id < 2 && i % 32 == 10 && scenery_clear(n.p - n.side * 8.9f, 7.9f))
            roadside[i] |= 2;
        const auto grow = [&](float offset, float size, int seed) {
            if (tree_count >= int(std::size(trees))) return;
            const float height = 5.7f * size;
            const auto p = n.p + n.side * offset;
            // Test both the trunk and the facing sprite's full canopy against
            // every bend, including remote portions of a nearby switchback.
            const float half_canopy = (seed % 3 ? .407f : .667f) * height;
            const float clearance = std::max(wall + .18f, pavement + half_canopy + .5f);
            if (scenery_clear(p, clearance)) trees[tree_count++] = {p, n.y, height, seed};
        };
        if (id == 2) {
            if (i % 13 == 3) grow(11.5f, .74f, i);
            continue;
        }
        const int beacon = id == 0 ? 12 : 26;
        if ((i % 5 == 2 || i % 13 == 3) && (id >= 2 || std::abs(i - beacon) > 2))
            grow(10.4f + float(i % 4), .8f + (i % 3) * .20f, id == 3 ? 3 * i : i);
        if (i % 17 == 8) grow(-8.7f, .91f, id == 3 ? 3 * i : i);
    }
}
bool Course::scenery_clear(V p, float clearance) const {
    const float limit = clearance * clearance;
    for (int i = 0; i < sections; ++i) {
        const auto &node = nodes[i];
        const V line = nodes[loop(i + 1)].p - node.p;
        const V offset = p - node.p;
        const V delta = offset - line * clamp(dot(offset, line) / (node.len * node.len), 0, 1);
        if (dot(delta, delta) < limit) return false;
    }
    return true;
}
Contact Course::at(float s) const {
    s = std::fmod(s, meters);
    if (s < 0)
        s += meters;
    int lo = 0, hi = sections;
    while (lo + 1 < hi) {
        int m = (lo + hi) / 2;
        if (nodes[m].s <= s)
            lo = m;
        else
            hi = m;
    }
    return point(*this, lo, (s - nodes[lo].s) / nodes[lo].len);
}
Contact Course::project(V p, int hint) const {
    int best = hint;
    float dist = 1e20f, fraction = 0;
    for (int j = -4; j <= 4; ++j) {
        int i = loop(hint + j);
        const Node &n = nodes[i];
        V delta = nodes[loop(i + 1)].p - n.p;
        float t = clamp(dot(p - n.p, delta) / (n.len * n.len), 0, 1);
        V v = p - (n.p + delta * t);
        float d = dot(v, v);
        if (d < dist) {
            dist = d;
            best = i;
            fraction = t;
        }
    }
    auto c = point(*this, best, fraction);
    c.lateral = dot(p - c.center, c.normal);
    return c;
}
void StuntRun::award(Stunt move, int value, float now, float progress, int obstacle) {
    if (progress < furthest - 2.f || progress < 0)
        return;
    if (move == Stunt::drift) {
        if (progress - last_drift < 17.f) return;
        last_drift = progress;
    } else {
        const uint8_t bit = 1u << obstacle;
        if (obstacles & bit) return;
        obstacles |= bit;
    }
    combo = now < until ? std::min(3, combo + 1) : 1;
    until = now + 7.5f;
    points = value * combo;
    score += points;
    last = move;
}

void Race::start(int which, RaceStyle kind, Car player_car) {
    course.build(which);
    countdown = 3;
    time = 0;
    style = kind;
    const bool solo = kind != RaceStyle::competitive;
    entrants = solo ? 1 : drivers;
    rank = entrants;
    lap_goal = kind == RaceStyle::stunt ? 2 : laps;
    trial_boosts = kind == RaceStyle::time_trial ? laps : 0;
    stunt = {};
    lap_started = best_lap = last_lap = lap_delta = 0;
    completed_laps = tricks = 0;
    start_throttle = rocket_start = false;
    next_mark = mark_count = 0;
    marking = false;
    draw_seed = 17u + which;
    for (auto &o : objects)
        o = {};
    for (int row = 0; row < 4; ++row) {
        auto c = course.at(12.f + course.meters * row / 4);
        for (int lane = 0; lane < 3; ++lane)
            pickups[row * 3 + lane] = {c.center + c.normal * ((lane - 1) * 3.f), c.height, 0};
    }
    for (int row = 0; row < 6; ++row) {
        const float s = course.meters * (.075f + row * .15f);
        const float lane = (row % 3 - 1) * 2.65f;
        for (int j = 0; j < 3; ++j) {
            auto c = course.at(s + 2.8f * j);
            coins[3 * row + j] = {c.center + c.normal * lane, c.height, 0};
        }
    }
    constexpr float pad_position[course_count][3] = {
        {.17f, .56f, .88f}, {.13f, .43f, .78f}, {.16f, .49f, .81f}, {.19f, .53f, .91f}};
    for (int j = 0; j < 3; ++j) {
        const auto c = course.at(course.meters * pad_position[course.id][j]);
        pads[j] = {c.center + c.normal * ((j % 2 ? -1.f : 1.f) * 2.9f),
                   {-c.normal.z, c.normal.x}, c.height};
    }
    // Place each ramp's takeoff on a straight piece of the course.
    constexpr int takeoff[course_count][2] = {{9, 79}, {10, 83}, {12, 97}, {9, 65}};
    for (int j = 0; j < 2; ++j)
        ramps[j] = {course.nodes[takeoff[course.id][j]].s, j ? -3.50f : 3.50f};
    for (int i = 0; i < drivers; ++i) {
        k[i] = {};
        auto &v = k[i];
        v.car = i == 0 ? player_car : Car::sunbreak;
        v.progress = solo && i == 0 ? -.35f : -9.f + (i / 2) * 4.6f;
        auto c = course.at(v.progress);
        v.p = c.center + c.normal * (solo ? 0.f : i % 2 ? 1.65f : -1.65f);
        v.y = v.surface_y = c.height;
        v.section = c.index;
        v.yaw = angle({-c.normal.z, c.normal.x});
    }
}
namespace {
// Two rounded contact patches form the chassis. Impulses act at the patch,
// exchanging linear momentum and applying torque about the centre of mass.
constexpr float axle = .59f, radius = .63f, inverse_inertia = .83f;
float lever(V r, V normal) { return dot(right(r), normal); }
V patch_speed(const Kart &a, V r) { return a.velocity + right(r) * a.spin; }
void impulse(Kart &a, V r, V j) {
    a.velocity = a.velocity + j;
    a.spin += lever(r, j) * inverse_inertia;
}
void barriers(Kart &a, const Course &c) {
    V f = direction(a.yaw);
    for (float off : {-axle, axle}) {
        V arm = f * off;
        Contact foot = c.project(a.p + arm, a.section);
        float penetration = std::abs(foot.lateral) + radius - wall;
        if (penetration <= 0)
            continue;
        V n = foot.normal * (foot.lateral > 0 ? -1.f : 1.f);
        a.p = a.p + n * (penetration + .002f);
        float closing = dot(patch_speed(a, arm), n);
        if (closing >= 0)
            continue;
        float torque = lever(arm, n), j = -1.20f * closing / (1 + torque * torque * inverse_inertia);
        impulse(a, arm, n * j);
        V tangent = right(n);
        float drag = clamp(-dot(patch_speed(a, arm), tangent), -.32f * j, .32f * j);
        impulse(a, arm, tangent * drag);
        if (closing < -2.5f)
            a.hit = .2f;
    }
}
} // namespace
void collide(Kart &a, Kart &b) {
    if (dot(a.p - b.p, a.p - b.p) > 6.3f || std::abs(a.y - b.y) > 1.6f)
        return;
    V af = direction(a.yaw), bf = direction(b.yaw);
    for (float x : {-axle, axle})
        for (float z : {-axle, axle}) {
            V ra = af * x, rb = bf * z, delta = (a.p + ra) - (b.p + rb);
            float d = length(delta);
            if (d >= 2 * radius)
                continue;
            V n = d > .0001f ? delta * (1 / d) : right(af);
            V correction = n * ((2 * radius - d) * .5f + .001f);
            a.p = a.p + correction;
            b.p = b.p - correction;
            V rel = patch_speed(a, ra) - patch_speed(b, rb);
            float approach = dot(rel, n);
            if (approach >= 0)
                continue;
            float u = lever(ra, n), v = lever(rb, n);
            float j = -1.24f * approach / (2 + (u * u + v * v) * inverse_inertia);
            V t = right(n);
            V push = n * j + t * clamp(-dot(rel, t) * .35f, -.22f * j, .22f * j);
            impulse(a, ra, push);
            impulse(b, rb, push * (-1));
            if (approach < -2)
                a.hit = b.hit = .2f;
        }
}
Control Race::pilot(int i) const {
    const auto &v = k[i];
    float speed = length(v.velocity);
    auto target = course.at(v.progress + 4.8f + .36f * speed);
    float lane = (i - 1.5f) * 1.05f + .45f * std::sin(.038f * v.progress + i);
    float turn = wrap(angle(target.center + target.normal * lane - v.p) - v.yaw);
    const float brake = speed > 12 ? clamp((std::abs(turn) - .32f) * 2.2f, 0, 1) : 0;
    return {clamp(turn * 1.8f, -1, 1), brake, false, 1};
}
int Race::position(int i) const {
    int ahead = 0;
    for (int j = 0; j < entrants; ++j)
        if (i != j) {
            const auto &other = k[j], &self = k[i];
            if (other.finish > 0
                    ? self.finish == 0 || other.finish < self.finish ||
                          (other.finish == self.finish && j < i)
                    : self.finish == 0 && (other.progress > self.progress ||
                          (other.progress == self.progress && j < i)))
                ++ahead;
        }
    return ahead + 1;
}
bool Race::use_item(int i, bool backwards) {
    Kart &v = k[i];
    if (countdown > 0 || v.finish)
        return false;
    if (entrants == 1) {
        if (!trial_boosts) return false;
        --trial_boosts;
        v.boost = std::max(v.boost, 1.55f);
        return true;
    }
    if (v.item == Item::none) return false;
    if (v.item == Item::turbo)
        v.boost = std::max(v.boost, 1.55f);
    else if (v.item == Item::shield)
        v.shield = 5.f;
    else {
        CourseItem *slot = nullptr;
        for (auto &o : objects)
            if (o.type == Item::none) {
                slot = &o;
                break;
            }
        if (!slot)
            return false;
        auto c = course.at(v.progress);
        const float lane = clamp(dot(v.p - c.center, c.normal), -pavement + .5f, pavement - .5f);
        const bool forward = v.item == Item::buoy && !backwards;
        const float heading = forward ? 1.f : -1.f;
        const float s = v.progress + heading * 2.5f;
        auto start = course.at(s);
        *slot = {v.item,
                 i,
                 s,
                 lane,
                 v.item == Item::buoy ? 3.f : 9.f,
                 start.height,
                 heading,
                 start.center + start.normal * lane};
    }
    v.item = Item::none;
    return true;
}
bool Race::perform_trick() {
    auto &v = k[0];
    if (v.airborne <= 0 || v.trick || v.vy < -.9f || v.hit > 0)
        return false;
    v.trick = true;
    v.trick_pose = .42f;
    return true;
}
void Race::update_items() {
    if (entrants == 1) return;
    for (auto &b : pickups) {
        b.cooldown = std::max(0.f, b.cooldown - step);
        if (b.cooldown > 0)
            continue;
        for (int i = 0; i < drivers; ++i) {
            auto &v = k[i];
            V d = v.p - b.p;
            if (v.finish || v.item != Item::none || dot(d, d) > 3.6f || std::abs(v.y - b.y) > 2)
                continue;
            draw_seed = draw_seed * 1664525u + 1013904223u;
            int draw = (draw_seed >> 24) % 6;
            v.item = draw < 4           ? Item(1 + draw)
                     : position(i) >= 3 ? (draw == 4 ? Item::turbo : Item::buoy)
                                        : (draw == 4 ? Item::shield : Item::ring);
            v.use_delay = 1.2f + .4f * i;
            b.cooldown = 3.2f;
            break;
        }
    }
    for (int i = 1; i < drivers; ++i) {
        auto &v = k[i];
        if (v.item != Item::none && (v.use_delay -= step) <= 0)
            use_item(i);
    }
    for (auto &o : objects) {
        if (o.type == Item::none)
            continue;
        if ((o.life -= step) <= 0) {
            o.type = Item::none;
            continue;
        }
        if (o.type == Item::buoy) {
            o.s += 28.f * o.heading * step;
            auto c = course.at(o.s);
            float nearest = 18.f, lane = o.lane;
            for (int i = 0; i < drivers; ++i) {
                if (i == o.owner || k[i].finish)
                    continue;
                float ahead = o.heading * std::remainder(k[i].progress - o.s, course.meters);
                if (ahead < 0 || ahead >= nearest)
                    continue;
                nearest = ahead;
                const auto &n = course.nodes[k[i].section];
                lane = clamp(dot(k[i].p - n.p, n.side), -pavement + .5f, pavement - .5f);
            }
            o.lane += std::clamp(lane - o.lane, -4.f * step, 4.f * step);
            o.p = c.center + c.normal * o.lane;
            o.y = c.height;
        }
        for (int i = 0; i < drivers; ++i) {
            auto &v = k[i];
            V d = v.p - o.p;
            if (i == o.owner || v.finish || v.slow > 0 || dot(d, d) > 2.6f || std::abs(v.y - o.y) > 1.2f ||
                std::abs(std::remainder(v.progress - o.s, course.meters)) > 3.5f)
                continue;
            if (v.shield > 0)
                v.shield = 0;
            else {
                v.velocity = v.velocity * .68f;
                v.slow = .64f;
                v.hit = .32f;
                v.boost = 0;
            }
            o.type = Item::none;
            break;
        }
    }
}
static void record_tires(Race &race, const Kart &kart, const Contact &ground, bool slipping) {
    // Keep both footprints on the asphalt. A new stroke never joins the last
    // one after straight driving, a jump, a verge crossing or a restart.
    const V heading = direction(kart.yaw), across = right(heading);
    const V axle = kart.p - heading * .72f;
    const float lane = dot(axle - ground.center, ground.normal);
    if (!slipping || std::abs(lane) + 1.10f > pavement || kart.y - ground.height > .20f) {
        race.marking = false;
        return;
    }
    const auto &previous = race.marks[(race.next_mark + Race::max_marks - 1) % Race::max_marks];
    const V delta = axle - previous.axle;
    if (race.marking && dot(delta, delta) < .64f)
        return;
    const auto &a = race.course.nodes[ground.index];
    const auto &b = race.course.nodes[(ground.index + 1) % sections];
    const V slope = (b.p - a.p) * ((b.y - a.y) / (a.len * a.len));
    race.marks[race.next_mark] = {axle, across, ground.height + dot(slope, axle - ground.center) + .022f,
                                  dot(slope, across), race.time, race.marking && dot(delta, delta) < 4.f};
    race.marking = true;
    race.next_mark = (race.next_mark + 1) % Race::max_marks;
    race.mark_count = std::min(race.mark_count + 1, Race::max_marks);
}
void Race::advance(Control player) {
    if (countdown > 0) {
        const bool pressed = player.throttle >= .65f;
        if (!start_throttle && pressed)
            rocket_start = countdown <= .92f && countdown >= .12f;
        if (!pressed || player.brake > .1f) rocket_start = false;
        start_throttle = pressed;
        countdown = std::max(0.f, countdown - step);
        if (countdown == 0 && rocket_start) k[0].boost = 1.10f;
        return;
    }
    if (k[0].finish > 0)
        return;
    time += step;
    const bool scoring = style == RaceStyle::stunt;
    bool player_slipping = false;
    for (int i = 0; i < entrants; ++i) {
        Kart &v = k[i];
        auto in = i ? pilot(i) : player;
        auto c = course.project(v.p, v.section);
        const auto &spec = car_specs[int(v.car)];
        V f = direction(v.yaw), r = right(f);
        float forward = dot(v.velocity, f), lateral = dot(v.velocity, r);
        v.steer += (in.steer - v.steer) * .15f;
        const bool grass = std::abs(c.lateral) > pavement + .32f;
        const float drift_threshold = i ? .20f : .15f;
        const bool slide = in.drift && !v.airborne && !grass && !v.hit && !v.slow &&
                           in.brake < .15f && forward > 8.5f && std::abs(v.steer) > drift_threshold;
        if (!i)
            player_slipping = slide || (in.brake > .25f && forward > 8.f);
        if (slide)
            v.drift = std::min(1.5f, v.drift + step * spec.drift_charge *
                               clamp(std::abs(v.steer) * 2.8f, .6f, 1.f));
        else {
            constexpr float boost_time[] = {0, .70f, 1.05f, 1.40f};
            if (!in.drift && in.brake < .15f && !v.hit && !v.slow && !grass && !v.airborne) {
                const int level = drift_level(v.drift);
                v.boost = std::max(v.boost, boost_time[level]);
                if (scoring && level && forward > 8.f &&
                    dot(v.velocity, V{-c.normal.z, c.normal.x}) > 6.f)
                    stunt.award(Stunt::drift, 75 + 65 * level, time, v.progress, 0);
            }
            v.drift = 0;
        }
        const float grip = v.airborne ? .9f : slide ? 2.1f : spec.grip;
        const float throttle = v.boost > 0 ? 1.f : in.throttle;
        const float power = (v.boost > 0 ? 18.5f + (spec.power - 11.7f) * .35f : spec.power) + .10f * v.coins;
        float accel = throttle * power;
        if (v.slow > 0 && accel > 0)
            accel *= .35f;
        if (!v.airborne && in.brake > .01f)
            accel = accel * (1 - in.brake) - 19.f * in.brake;
        if (!v.airborne && !throttle && in.brake <= .01f)
            accel = forward > .05f ? -1.6f : forward < -.05f ? 1.6f : 0;
        accel -= forward * (grass ? 1.05f : .19f) + forward * std::abs(forward) * spec.drag;
        if ((throttle || std::abs(forward) > .15f) && !v.airborne)
            accel -= 9.8f * (course.nodes[loop(c.index + 1)].y - course.nodes[c.index].y) /
                     course.nodes[c.index].len;
        const bool reverse = !in.throttle && in.brake >= .55f && forward <= .35f && !v.airborne;
        float next = forward + accel * step;
        if (!reverse && next < 0)
            next = std::max(next, std::min(0.f, forward + 7.f * step));
        v.velocity = f * clamp(next, -4.5f, 32.f) + r * (lateral * (1 - grip * step));
        const float turn_rate = std::max(.48f, std::abs(forward) * .19f);
        float target_spin = v.steer * std::min(turn_rate, v.airborne ? .9f : slide ? 2.65f : 2.02f) *
                            spec.steering;
        if (!i && !v.airborne) {
            // Soften normal steering as speed builds and retain drift authority.
            target_spin *= slide
                ? 1.f - .18f * clamp((forward - 10.f) / 16.f, 0.f, 1.f)
                : .90f - .40f * clamp((forward - 7.f) / 19.f, 0.f, 1.f);
        }
        if (forward < -.2f) target_spin *= -.75f;
        v.spin += (target_spin - v.spin) * .13f;
        v.spin = clamp(v.spin, -4, 4);
        v.yaw = wrap(v.yaw + v.spin * step);
        v.p = v.p + v.velocity * step;
        v.wheel_phase = std::fmod(v.wheel_phase + forward * step * 19.f + 32.f, 32.f);
        // The driver braces into a moving turn, relative to the seat.
        v.rider_lean += (clamp(-v.spin * forward * .0045f, -.095f, .095f) - v.rider_lean) * .12f;
        v.boost = std::max(0.f, v.boost - step);
        v.shield = std::max(0.f, v.shield - step);
        v.slow = std::max(0.f, v.slow - step);
        v.hit = std::max(0.f, v.hit - step);
        v.pad_cooldown = std::max(0.f, v.pad_cooldown - step);
        v.trick_pose = std::max(0.f, v.trick_pose - step);
        for (const auto &pad : pads) {
            V delta = v.p - pad.p;
            if (!v.airborne && !v.pad_cooldown && std::abs(v.y - pad.y) < 1.25f &&
                std::abs(dot(delta, pad.forward)) < 1.35f &&
                std::abs(dot(delta, right(pad.forward))) < 1.05f &&
                dot(v.velocity, pad.forward) > 3.f) {
                v.boost = std::max(v.boost, 1.05f);
                v.pad_cooldown = 1.8f;
                if (scoring && !v.hit)
                    stunt.award(Stunt::pad, 100, time, v.progress, 2 + int(&pad - pads));
            }
        }
    }
    for (int i = 0; i < entrants; ++i)
        for (int j = i + 1; j < entrants; ++j)
            collide(k[i], k[j]);
    for (int i = 0; i < entrants; ++i) {
        auto &v = k[i];
        auto c = course.project(v.p, v.section);
        // A centreline projection bounds both contact patches away from the wall.
        if (std::abs(c.lateral) > wall - axle - radius - .35f) {
            barriers(v, course);
            c = course.project(v.p, c.index);
        }
        v.section = c.index;
        if (&v == k && (player_slipping || marking))
            record_tires(*this, v, c, player_slipping);
        float delta = std::remainder(c.s - v.progress, course.meters);
        v.progress += delta;
        if (scoring) {
            if (v.hit || (!v.airborne && std::abs(c.lateral) > pavement + .32f)) {
                stunt.combo = 0;
                stunt.until = 0;
            }
            stunt.furthest = std::max(stunt.furthest, v.progress);
        }
        float floor =
            c.height +
            ((std::abs(c.lateral) > pavement && std::abs(c.lateral) < pavement + .35f) ? .095f : 0.f);
        v.ramp_grade = 0;
        for (const Ramp &ramp : ramps) {
            const float offset = std::remainder(c.s - ramp.s, course.meters);
            if (std::abs(c.lateral - ramp.lane) >= Ramp::half_width) continue;
            const float rise = ramp.height(offset, c.lateral);
            if (rise > 0) {
                floor = c.height + rise;
                v.ramp_grade = Ramp::rise / Ramp::approach;
            }
            if (!v.airborne && delta > 0 && offset >= 0 && offset < delta &&
                dot(v.velocity, V{-c.normal.z, c.normal.x}) > 9.5f) {
                v.y = std::max(v.y, c.height + Ramp::rise);
                v.vy = 3.6f;
                v.airborne = step;
                v.trick = false;
                v.launch_ramp = int(&ramp - ramps);
            }
        }
        v.surface_y = floor;
        if (v.airborne) {
            v.airborne += step;
            v.vy -= 13.f * step;
            v.y += v.vy * step;
            if (v.y <= floor) {
                if (!i && v.trick && !v.hit && std::abs(c.lateral) <= pavement) {
                    v.boost = std::max(v.boost, .95f);
                    ++tricks;
                    if (scoring) stunt.award(Stunt::jump, 240, time, v.progress, v.launch_ramp);
                }
                v.airborne = v.trick_pose = v.vy = 0;
                v.y = floor;
            }
        } else {
            v.vy += ((floor - v.y) * 115.f - v.vy * 15.f) * step;
            v.y = std::max(v.y + v.vy * step, floor - .1f);
        }
        if (!v.finish && v.progress >= lap_goal * course.meters)
            v.finish =
                time -
                step * std::clamp((v.progress - lap_goal * course.meters) / std::max(delta, .00001f), 0.f, 1.f);
        if (!i && completed_laps < lap_goal && v.progress >= (completed_laps + 1) * course.meters) {
            ++completed_laps;
            stunt.obstacles = 0;
            const float crossed = time - step * clamp((v.progress - completed_laps * course.meters) /
                                                      std::max(delta, .00001f), 0.f, 1.f);
            const float lap = crossed - lap_started;
            last_lap = lap;
            lap_delta = best_lap ? lap - best_lap : 0;
            best_lap = !best_lap ? lap : std::min(lap, best_lap);
            lap_started = crossed;
        }
    }
    for (auto &coin : coins) {
        coin.cooldown = std::max(0.f, coin.cooldown - step);
        if (coin.cooldown) continue;
        for (int i = 0; i < entrants; ++i) {
            auto &v = k[i];
            const V delta = v.p - coin.p;
            if (v.finish || v.coins == coin_limit || std::abs(coin.y - v.y) > 1.25f ||
                dot(delta, delta) > 1.25f) continue;
            ++v.coins;
            coin.cooldown = 4.f;
            break;
        }
    }
    update_items();
    rank = position(0);
}
} // namespace coast
