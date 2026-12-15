#include "../race.hpp"
#include <cassert>
#include <cstdio>
#include <initializer_list>
using namespace coast;

void contact_impulses() {
    Kart a, b;
    a.p = {-.34f, -.84f};
    b.p = {.34f, .84f};
    a.velocity = {0, 12};
    b.velocity = {0, -4};
    V momentum = a.velocity + b.velocity;
    collide(a, b);
    assert(a.hit > 0 && b.hit > 0);
    assert(a.velocity.z < 12 && b.velocity.z > -4);
    assert(length(a.velocity + b.velocity - momentum) < .0001f);
    assert(std::abs(a.spin) + std::abs(b.spin) > .1f);

    a = {};
    b = {};
    b.y = 3;
    a.velocity = {0, 12};
    collide(a, b);
    assert(a.velocity.z == 12 && a.hit == 0);
}
void run_course(int id) {
    Race race;
    race.start(id);
    assert(race.course.id == id && race.course.tree_count > 6);
    for (int i = 0; i < race.course.tree_count; ++i) {
        const auto &tree = race.course.trees[i];
        const float canopy = (tree.seed % 3 ? .407f : .667f) * tree.height;
        assert(race.course.scenery_clear(tree.p, pavement + canopy + .5f));
    }
    for (int i = 0; i < 60; ++i)
        race.advance({});
    assert(race.time == 0 && race.k[0].progress < 0);
    float low = 100, high = -100;
    for (const auto &n : race.course.nodes) {
        low = std::min(low, n.y);
        high = std::max(high, n.y);
    }
    assert(high - low > 4);
    for (int i = 0; i < 60 * 180 && race.k[0].finish == 0; ++i) {
        race.advance(race.pilot(0));
        for (auto &v : race.k) {
            assert(std::isfinite(v.p.x) && std::isfinite(v.y) && std::isfinite(v.velocity.z));
            assert(std::abs(race.course.project(v.p, v.section).lateral) < wall + .01f);
        }
    }
    assert(race.k[0].finish > 0 && race.k[0].progress >= laps * race.course.meters);
    for (auto &v : race.k)
        assert(v.progress > 2.6f * race.course.meters);
    assert(race.rank >= 1 && race.rank <= 4);
    std::printf("Course %d: %.1f m, 3 laps in %.2f s, position %d\n", id + 1, race.course.meters,
                race.k[0].finish, race.rank);
}
void barrier_and_drift() {
    Race race;
    race.start(0);
    race.countdown = 0;
    auto c = race.course.at(31);
    auto &v = race.k[0];
    v.p = c.center + c.normal * (wall - 1.42f);
    v.progress = c.s;
    v.section = c.index;
    v.yaw = angle(c.normal);
    v.velocity = c.normal * 19;
    v.y = c.height;
    bool hit = false;
    for (int i = 0; i < 18; ++i) {
        race.advance({});
        hit |= v.hit > 0;
        assert(std::abs(race.course.project(v.p, v.section).lateral) < wall);
    }
    assert(hit && dot(v.velocity, c.normal) < 4);
    for (int i = 0; i < 180; ++i)
        race.advance({1, false, false, true});
    assert(length(v.p - c.center - c.normal * (wall - 1.42f)) > 1.f);
    race.start(0);
    race.countdown = 0;
    c = race.course.at(49);
    v.p = c.center;
    v.section = c.index;
    v.progress = c.s;
    v.yaw = angle({-c.normal.z, c.normal.x});
    v.y = c.height;
    v.velocity = direction(v.yaw) * 14;
    for (int i = 0; i < 43; ++i)
        race.advance({.32f, false, true, true});
    assert(v.drift > .5f);
    assert(race.mark_count >= 2 && !race.marks[0].joined && race.marks[1].joined);
    race.advance({});
    assert(v.boost > .65f && !race.marking);
    race.start(1);
    assert(!race.marking && race.mark_count == 0);
}
void items_and_pedals() {
    Race race;
    race.start(0);
    race.countdown = 0;
    auto &v = race.k[0];
    for (int t = 0; t < 60; ++t)
        race.advance({});
    assert(length(v.velocity) < .01f);
    for (int t = 0; t < 60; ++t)
        race.advance({0, false, false, true});
    float speed = length(v.velocity);
    for (int t = 0; t < 12; ++t)
        race.advance({0, true, false, false});
    assert(speed > 4 && length(v.velocity) < speed);
    race.start(0);
    race.countdown = 0;
    v.p = race.pickups[1].p;
    v.y = race.pickups[1].y;
    race.update_items();
    assert(v.item != Item::none && race.pickups[1].cooldown > 0);
    v.item = Item::turbo;
    assert(race.use_item(0) && v.boost > 1 && !race.use_item(0));
    for (Item type : {Item::ring, Item::buoy}) {
        v.item = type;
        assert(race.use_item(0));
        auto &other = race.k[1];
        other.p = race.objects[0].p;
        other.y = race.objects[0].y;
        other.progress = race.objects[0].s;
        other.item = Item::shield;
        assert(race.use_item(1));
        race.update_items();
        assert(other.shield == 0 && other.slow == 0 && race.objects[0].type == Item::none);
        v.item = type;
        assert(race.use_item(0));
        race.update_items();
        assert(other.slow > 0 && v.slow == 0);
        other.slow = 0;
    }
    race.start(1);
    assert(v.item == Item::none && race.pickups[1].cooldown == 0);
}
void analog_and_trial() {
    assert(steering_response(0) == 0 && steering_response(.13f) == 0);
    assert(steering_response(.25f) > .05f && steering_response(.25f) < .07f);
    assert(steering_response(.50f) > .26f && steering_response(.50f) < .28f);
    assert(steering_response(-1.f) == -1 && steering_response(1.f) == 1);
    assert(steering_response(-.50f) == -steering_response(.50f));
    const V orbit = stick_look(16384, -16384);
    assert(orbit.x > .4f && orbit.x < .5f && std::abs(orbit.x + orbit.z) < .0001f);
    assert(length(stick_look(3000, 3000)) == 0);
    assert(std::abs(length(stick_look(INT16_MIN, INT16_MIN)) - 1) < .0001f);
    assert(stick_pedal(0, INT16_MIN) == -1 && stick_pedal(0, INT16_MAX) == 1);
    assert(stick_pedal(0, -19000) < -.18f && stick_pedal(0, -19000) > -.45f);
    assert(stick_pedal(20000, 20000) == 0);
    for (unsigned level = 0; level < 4; ++level) {
        const float charges[] = {0, .6f, 1.1f, 1.5f};
        assert(drift_level(charges[level]) == int(level));
        Race drift;
        drift.start(0, RaceStyle::time_trial);
        drift.countdown = 0;
        drift.k[0].drift = charges[level];
        drift.advance({});
        assert((drift.k[0].boost > 0) == (level != 0));
    }

    Race trial;
    trial.start(1, RaceStyle::time_trial);
    assert(trial.entrants == 1 && trial.trial_boosts == 3);
    assert(!trial.use_item(0));
    for (int i = 0; i < 180 && trial.countdown > 0; ++i)
        trial.advance({0, 0, false, trial.countdown < .8f ? 1.f : 0.f});
    while (trial.countdown > 0)
        trial.advance({0, false, false, true});
    assert(trial.rocket_start && trial.k[0].boost > 1.f);
    assert(trial.use_item(0) && trial.trial_boosts == 2);
    auto &player = trial.k[0];
    player.boost = 0;
    auto place = [&](V position, float y, float s) {
        auto c = trial.course.at(s);
        player.section = c.index;
        player.p = position;
        player.y = y;
        player.progress = s;
        player.yaw = angle({-c.normal.z, c.normal.x});
        player.velocity = direction(player.yaw) * 9.f;
    };
    place(trial.coins[0].p, trial.coins[0].y, trial.course.meters * .075f);
    trial.advance({});
    assert(player.coins == 1 && trial.coins[0].cooldown > 0);
    place(trial.pads[0].p, trial.pads[0].y, trial.course.meters * .13f);
    trial.advance({});
    assert(player.boost > .95f && player.pad_cooldown > 0);
    assert(trial.k[1].velocity.x == 0 && trial.k[1].velocity.z == 0);
    for (int i = 0; i < 60 * 180 && !player.finish; ++i)
        trial.advance(trial.pilot(0));
    assert(player.finish > 0 && trial.completed_laps == laps && trial.best_lap > 0 && trial.last_lap > 0);
}
void high_speed_steering() {
    const auto turn = [](float speed, float travel, bool drift = false) {
        Race race;
        race.start(0, RaceStyle::time_trial);
        race.countdown = 0;
        auto &kart = race.k[0];
        kart.steer = steering_response(travel);
        kart.velocity = direction(kart.yaw) * speed;
        race.advance({kart.steer, 0, drift, 1});
        return kart.spin;
    };
    const float full = turn(28.f, 1.f);
    assert(turn(28.f, .5f) > 0 && turn(28.f, .5f) < .28f * full);
    assert(std::abs(turn(28.f, -.5f) + turn(28.f, .5f)) < .0001f);
    assert(turn(28.f, 0.f) == 0);
    assert(full < turn(12.f, 1.f) * .66f);
    assert(turn(15.f, .40f, true) > turn(15.f, .40f));
    assert(turn(28.f, 1.f, true) > full);
}
void ramps_reverse_and_balance() {
    for (int id = 0; id < course_count; ++id) {
        Race race;
        race.start(id, RaceStyle::time_trial);
        race.countdown = 0;
        auto &kart = race.k[0];
        for (const Ramp &ramp : race.ramps) {
            const auto place = [&](float s, float lateral, float speed) {
                auto c = race.course.at(s);
                kart = {};
                kart.p = c.center + c.normal * lateral;
                kart.y = c.height;
                kart.progress = s;
                kart.section = c.index;
                kart.yaw = angle(V{-c.normal.z, c.normal.x});
                kart.velocity = direction(kart.yaw) * speed;
            };
            assert(std::abs(ramp.lane) + Ramp::half_width < pavement);
            place(ramp.s - 3.f, ramp.lane, 14.f);
            const int previous_tricks = race.tricks;
            assert(!race.perform_trick());
            for (int n = 0; n < 30 && !kart.airborne; ++n)
                race.advance({0, 0, false, 1});
            assert(kart.airborne && race.perform_trick() && !race.perform_trick());
            for (int n = 0; n < 70 && kart.airborne; ++n)
                race.advance({0, 0, false, 1});
            assert(!kart.airborne && kart.boost > .8f && race.tricks == previous_tricks + 1);
            place(ramp.s - 1.f, 0, 14.f);
            for (int n = 0; n < 12; ++n)
                race.advance({0, 0, false, 1});
            assert(!kart.airborne);

            place(ramp.s - 1.f, 0, 0);
            const float previous = kart.progress;
            for (int n = 0; n < 30; ++n)
                race.advance({0, 1, false, 0});
            assert(kart.progress < previous - .5f && kart.progress > previous - 2.5f);
            place(ramp.s - 1.f, pavement + .5f, 13);
            kart.drift = 1.5f;
            race.advance({});
            assert(kart.drift == 0 && kart.boost == 0);
            place(ramp.s - 1.f, 0, 13);
            kart.hit = .15f;
            kart.drift = 1.5f;
            race.advance({});
            assert(kart.drift == 0 && kart.boost == 0);
        }
    }
    Race race;
    race.start(0, RaceStyle::time_trial);
    race.countdown = 0;
    for (int n = 0; n < 28; ++n)
        race.advance({0, 0, false, .50f});
    const float partial = length(race.k[0].velocity);
    race.start(0, RaceStyle::time_trial);
    race.countdown = 0;
    for (int n = 0; n < 28; ++n)
        race.advance({0, 0, false, 1});
    assert(partial > 1 && partial < length(race.k[0].velocity) * .68f);

    race.start(0);
    race.countdown = 0;
    auto &kart = race.k[0];
    kart.item = Item::buoy;
    assert(race.use_item(0, true) && race.objects[0].s < kart.progress);
    const float before = race.objects[0].s;
    race.update_items();
    assert(race.objects[0].s < before);
}
void stunt_scoring_and_vehicles() {
    StuntRun score;
    score.award(Stunt::jump, 240, 0, 35, 0);
    assert(score.score == 240 && score.combo == 1);
    score.award(Stunt::jump, 240, 1, 40, 0);
    assert(score.score == 240);
    score.award(Stunt::pad, 100, 3, 55, 2);
    assert(score.score == 440 && score.combo == 2);
    score.award(Stunt::drift, 140, 5, 90, 0);
    score.award(Stunt::drift, 140, 6, 105, 0);
    assert(score.score == 860 && score.combo == 3);
    score.furthest = 140;
    score.award(Stunt::pad, 100, 8, 100, 3);
    assert(score.score == 860);
    score.award(Stunt::pad, 100, 15, 145, 3);
    assert(score.score == 960 && score.combo == 1);

    Race race;
    const auto launch_speed = [&](Car car) {
        race.start(0, RaceStyle::stunt, car);
        assert(race.k[0].car == car && race.entrants == 1 && race.lap_goal == 2);
        assert(race.trial_boosts == 0 && race.stunt.score == 0);
        race.countdown = 0;
        assert(!race.use_item(0));
        for (int n = 0; n < 40; ++n) race.advance({0, 0, false, 1});
        return length(race.k[0].velocity);
    };
    const float basic = launch_speed(Car::sunbreak);
    assert(launch_speed(Car::canyon) > basic + .6f);
    assert(launch_speed(Car::gale) < basic - .4f);
    auto &v = race.k[0];
    const float s = race.course.meters - .1f;
    const auto c = race.course.at(s);
    v.p = c.center;
    v.progress = s;
    v.section = c.index;
    v.velocity = V{-c.normal.z, c.normal.x} * 10.f;
    v.yaw = angle(v.velocity);
    race.stunt.obstacles = 31;
    race.advance({0, 0, false, 1});
    assert(race.completed_laps == 1 && race.stunt.obstacles == 0);
    for (int n = 0; n < 60 * 90 && !v.finish; ++n) race.advance(race.pilot(0));
    assert(v.finish > 0 && race.completed_laps == 2 && v.progress >= 2 * race.course.meters);
}
int main() {
    items_and_pedals();
    contact_impulses();
    barrier_and_drift();
    analog_and_trial();
    high_speed_steering();
    ramps_reverse_and_balance();
    stunt_scoring_and_vehicles();
    for (int i = 0; i < course_count; ++i) run_course(i);
}
