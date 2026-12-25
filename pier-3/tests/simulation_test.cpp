#include "../progress.hpp"
#include "../story.hpp"
#include "../speech.hpp"
#include "../sound_events.hpp"

#include <cassert>
#include <cstdio>
#include <iterator>

namespace {

constexpr float frame = 1.0f / 60.0f;

void hold(tide::World &world, tide::Input input, int frames) {
    for (int i = 0; i < frames; ++i)
        world.step(input, frame);
}

void interact(tide::World &world) {
    tide::Input input;
    input.action = true;
    world.step(input, frame);
}

void walkTo(tide::World &world, tide::Vec destination) {
    assert(!world.driving);
    for (int i = 0; i < 1500; ++i) {
        const auto position = world.player.pos;
        if (tide::detail::distanceSq(position, destination) < 0.01f)
            return;
        const float heading = std::atan2(destination.x - position.x, destination.z - position.z);
        const float turn = tide::detail::wrapAngle(heading - world.player.yaw);
        tide::Input input;
        if (std::fabs(turn) > 0.015f) {
            input.right = turn > 0.0f;
            input.left = turn < 0.0f;
            world.step(input, std::min(frame, std::fabs(turn) / 2.6f));
        } else {
            input.up = true;
            input.sprint = true;
            world.step(input, frame);
        }
    }
    std::fprintf(stderr, "Blocked going to (%.1f, %.1f) from (%.2f, %.2f)\n", destination.x,
                 destination.z, world.player.pos.x, world.player.pos.z);
    assert(false);
}

void testBumperContact() {
    using namespace tide::detail;
    for (float yaw : {0.f, .82f, 2.1f, -2.7f}) {
        tide::Actor car{{2.5f, -6.1f}, yaw, 0};
        for (int i=0; i<tide::carTypes; ++i) {
            auto type=tide::CarType(i);
            auto size=bodySize(type);
            for (float limit : {-size.rear, size.front}) {
                float contact = limit + std::copysign(footRadius, limit);
                float epsilon = std::copysign(.002f, limit);
                assert(clearOfCar(offset(car.pos,yaw,contact+epsilon),footRadius,car,type));
                assert(!clearOfCar(offset(car.pos,yaw,contact-epsilon),footRadius,car,type));
            }
        }
    }
}

void testDriving() {
    tide::World world;
    assert(world.canBoard() && !world.canExit());
    interact(world);
    assert(world.driving && !world.canBoard() && world.canExit());

    tide::Input input;
    input.up = true;
    hold(world, input, 150);
    assert(world.car.pos.z >= 31.0f && world.speed > 10.0f);
    assert(!world.canExit());
    interact(world);
    assert(world.driving);

    input.right = true;
    hold(world, input, 15);
    assert(world.car.yaw > 0.075f && world.car.yaw < 0.2f);
    const float lateral =
        world.speed * world.speed * std::tan(world.frontSteer) / tide::detail::wheelbase;
    assert(lateral < 6.6f);
    const auto coast = world;
    input = {};
    input.brake = true;
    input.right = true;
    hold(world, input, 15);
    assert(world.speed < coast.speed - 2.5f);
    assert(world.car.yaw > coast.car.yaw + 0.06f);
    input.right = false;
    hold(world, input, 90);
    assert(world.speed == 0.0f);

    const auto stopped = world.car.pos;
    const float forward = world.car.yaw;
    input = {};
    input.down = true;
    hold(world, input, 45);
    assert(world.speed < -2.0f);
    const float forwardTravel = (world.car.pos.x - stopped.x) * std::sin(forward) +
                                (world.car.pos.z - stopped.z) * std::cos(forward);
    assert(forwardTravel < -0.5f);
    input.right = true;
    hold(world, input, 15);
    assert(tide::detail::wrapAngle(world.car.yaw - forward) < -0.06f);

    input = {};
    input.brake = true;
    hold(world, input, 30);
    interact(world);
    assert(!world.driving && world.canBoard());
    assert(tide::detail::distanceSq(world.player.pos, world.car.pos) > 2.0f);
}

void testSteeringGeometry() {
    tide::World world;
    interact(world);
    const tide::Actor parked = world.car;
    tide::Input input;
    input.right = true;
    hold(world, input, 24);
    assert(world.frontSteer >= 0.61f);
    assert(world.wheelSteer(1) > world.wheelSteer(0) && world.wheelSteer(0) > 0.0f);
    assert(world.wheelSteer(2) == 0.0f && world.wheelSteer(3) == 0.0f);
    assert(world.car.yaw == parked.yaw && tide::detail::distanceSq(world.car.pos, parked.pos) == 0.0f);
    for (float distance : world.wheelDistance)
        assert(distance == 0.0f);

    hold(world, {}, 4);
    assert(world.frontSteer > 0.0f && world.frontSteer < 0.61f);
    hold(world, {}, 20);
    assert(world.frontSteer == 0.0f);
    hold(world, input, 24);

    // Constant low-speed steering follows an arc around the center of the rear axle.
    input.up = true;
    hold(world, input, 45);
    const float curvature = std::tan(world.frontSteer) / tide::detail::wheelbase;
    const auto rear = tide::detail::offset(world.car.pos, world.car.yaw, -tide::detail::rearAxleOffset);
    assert(std::fabs(rear.x - parked.pos.x - (1.0f - std::cos(world.car.yaw)) / curvature) < 0.002f);
    assert(std::fabs(rear.z - (parked.pos.z - tide::detail::rearAxleOffset) -
                     std::sin(world.car.yaw) / curvature) < 0.002f);
    assert(world.wheelDistance[0] > world.wheelDistance[1]);
    assert(world.wheelDistance[2] > world.wheelDistance[3]);
    assert(std::fabs(world.wheelRoll[0]) > 0.1f && std::fabs(world.wheelRoll[1]) > 0.1f);
}

void testDelivery() {
    tide::World world;
    interact(world);
    tide::Input input;
    input.up = true;
    hold(world, input, 144);
    input = {};
    input.brake = true;
    hold(world, input, 60);
    interact(world);
    assert(!world.driving && world.stage == 0);

    const tide::Vec deliveryRoute[] = {
        tide::pickup,   {-31.0f, 45.5f}, {-21.0f, 45.5f}, {-18.0f, -9.0f},
        {19.0f, -9.0f}, {19.0f, -38.5f}, tide::dropoff,
    };
    walkTo(world, {-21.0f, 45.5f});
    walkTo(world, {-31.0f, 45.5f});
    walkTo(world, tide::pickup);
    for (int completed = 0; completed < 2; ++completed) {
        assert(world.canUseTarget());
        interact(world);
        assert(world.stage == 1 && world.deliveries == completed);
        interact(world);
        assert(world.stage == 1 && world.deliveries == completed);

        for (auto stop : deliveryRoute)
            walkTo(world, stop);
        assert(world.canUseTarget());
        interact(world);
        assert(world.stage == 2 && world.deliveries == completed + 1);
        assert(world.canUseTarget());
        if (completed == 1)
            break;

        interact(world);
        assert(world.stage == 0 && world.deliveries == completed + 1);
        assert(!world.canUseTarget());
        for (auto stop = std::rbegin(deliveryRoute); stop != std::rend(deliveryRoute); ++stop) {
            walkTo(world, *stop);
        }
    }
}

void testBoundaries() {
    tide::World world;
    tide::Input input;
    input.up = true;
    input.sprint = true;
    world.player = {{-46.6f, 15}, tide::detail::pi / 4.0f, 0};
    hold(world, input, 54);
    assert(world.player.pos.x <= -46.33f && world.player.pos.z > 18.0f);

    world.player = {{0, 54}, 0, 0};
    hold(world, input, 90);
    assert(world.player.pos.z > 55.5f && world.player.pos.z < 55.67f);
    // Both aisles of the stone quay reach its curb. The hatch is offshore.
    world.player = {{-16, 55}, 0, 0};
    hold(world, input, 210);
    assert(world.player.pos.z > 68.5f && world.player.pos.z < 68.67f);
    world.player = {{-12, 55}, 0, 0};
    hold(world, input, 210);
    assert(world.player.pos.z > 68.5f && world.player.pos.z < 68.67f);

    world.player = {{-26, 49.75f}, 0, 0};
    world.car = {{-29, 47.8f}, 0, 0};
    assert(!world.canBoard());

    world.driving = true;
    world.car = {{0, 51}, 0, 0};
    input.sprint = false;
    hold(world, input, 180);
    const float nose = world.car.pos.z + tide::detail::carFront;
    assert(nose > tide::nearShore - .06f && nose <= tide::nearShore + .0001f);
    assert(world.speed < 1.0f);
    const auto contact = world.car;
    const float contactTravel = world.wheelDistance[2];
    input.right = true;
    hold(world, input, 60);
    assert(std::fabs(world.car.yaw - contact.yaw) < 0.001f);
    assert(std::fabs(world.wheelDistance[2] - contactTravel) < 0.001f);
}

void testWalkingAnimation() {
    tide::World world;
    const auto start = world.player.pos;
    const float gait = world.player.gait;
    tide::Input input;
    input.right = true;
    for (int tick = 0; tick < 12; ++tick) {
        const float side = std::cos(world.player.turnGait) >= 0 ? -.105f : .105f;
        const auto planted =
            tide::detail::offset(world.player.pos, world.player.yaw + tide::detail::pi * .5f, side);
        world.step(input, frame);
        const auto support =
            tide::detail::offset(world.player.pos, world.player.yaw + tide::detail::pi * .5f, side);
        assert(tide::detail::distanceSq(planted, support) < .000001f);
    }
    assert(tide::detail::distanceSq(start, world.player.pos) > .00001f);
    assert(world.player.gait == gait && world.player.stride == 0.0f);
    assert(world.player.yaw > 0.4f && world.player.turnLean > 0.7f && world.player.turnGait > 2.0f);
    const float pivot = world.player.turnGait;
    input.up = true;
    hold(world, input, 14);
    assert(world.player.gait > 2.5f && world.player.stride > 0.9f);
    assert(world.player.turnGait == pivot && world.player.turnLean > 0.9f);
    input.sprint = true;
    input.right = false;
    hold(world, input, 10);
    assert(world.player.stride > 1.3f && world.player.turnLean == 0.0f);
    hold(world, {}, 20);
    assert(world.player.stride == 0.0f);
}

void testSceneInteraction() {
    tide::World world;
    assert(world.pierLights && !world.canUsePierSwitch());
    walkTo(world, {-7.8f, 41.95f});
    assert(world.canUsePierSwitch());
    interact(world);
    assert(world.canUsePierSwitch() && !world.pierLights && !world.isNight());
    interact(world);
    assert(world.pierLights);
    assert(!tide::detail::terrainFree({32.4f, 24.0f}, tide::detail::footRadius));
    assert(!tide::detail::terrainFree({-41.6f, 42.0f}, tide::detail::footRadius));
    assert(tide::detail::terrainFree(tide::pickup, tide::detail::footRadius));
}

void testCollisionResponse() {
    tide::Input throttle;
    throttle.up = true;
    tide::World wall;
    wall.driving = true;
    wall.car = {{0, 52}, 0, 0};
    wall.speed = 7;
    for (int i = 0; i < 40 && wall.carImpact.sequence == 0; ++i)
        wall.step(throttle, frame);
    assert(wall.carImpact.kind == tide::ImpactKind::Solid && wall.carImpact.strength > .65f);
    assert(wall.speed < 0.0f && wall.speed >= -.85f &&
           wall.car.pos.z + tide::detail::carFront <= tide::nearShore + .0001f);
    const unsigned wallImpact = wall.carImpact.sequence;
    hold(wall, throttle, 95);
    assert(wall.carImpact.sequence == wallImpact && wall.carImpact.remaining == 0);

    tide::World traffic;
    traffic.driving = true;
    traffic.car = {{25, -27.5f}, tide::detail::pi, 0};
    traffic.speed = 11;
    for (int i = 0; i < 60 && traffic.carImpact.sequence == 0; ++i)
        traffic.step(throttle, frame);
    assert(traffic.carImpact.kind == tide::ImpactKind::Vehicle);
    assert(traffic.trafficImpact[0].kind == tide::ImpactKind::Vehicle && traffic.speed < 0);

    tide::World pedestrian;
    pedestrian.driving = true;
    pedestrian.car = {{-4, 26}, tide::detail::pi / 2, 0};
    pedestrian.speed = 10;
    for (int i = 0; i < 60 && pedestrian.carImpact.sequence == 0; ++i)
        pedestrian.step(throttle, frame);
    assert(pedestrian.carImpact.kind == tide::ImpactKind::Pedestrian && pedestrian.speed == 0);
    assert(pedestrian.people[1].stumble > .75f && pedestrian.people[1].stumbleDirection.x > .9f);
    const float struckX = pedestrian.people[1].pos.x;
    hold(pedestrian, {}, 75);
    assert(pedestrian.people[1].stumble == 0 && pedestrian.people[1].pos.x > struckX + .5f);
    assert(tide::detail::clearOfCar(pedestrian.people[1].pos, tide::detail::footRadius, pedestrian.car));

    tide::World againstWall;
    againstWall.driving = true;
    // The middle bay at z=19 is now an open restaurant door.
    againstWall.car = {{-14, 17.45f}, tide::detail::pi / 2, 0};
    againstWall.people[1].pos = {-8.73f, 17.45f};
    againstWall.speed = 11;
    for (int i = 0; i < 60 && againstWall.carImpact.sequence == 0; ++i)
        againstWall.step(throttle, frame);
    assert(againstWall.carImpact.kind == tide::ImpactKind::Pedestrian);
    for (int i = 0; i < 18; ++i) {
        againstWall.step({}, frame);
        const auto &person = againstWall.people[1];
        assert(person.pos.x < -8.68f && tide::detail::terrainFree(person.pos, tide::detail::footRadius));
    }

    tide::World walking;
    walking.player = {{2, 24.4f}, 0, 0};
    throttle.sprint = true;
    for (int i = 0; i < 30 && walking.playerImpact.sequence == 0; ++i)
        walking.step(throttle, frame);
    assert(walking.playerImpact.kind == tide::ImpactKind::Pedestrian && walking.people[1].stumble > 0.0f);
    assert(tide::detail::distanceSq(walking.player.pos, walking.people[1].pos) >= .67f * .67f);
}

void testTrafficYield() {
    tide::World world;
    world.player.pos = {25, -39};
    for (int i = 0; i < 130; ++i) {
        world.step({}, frame);
        assert(tide::detail::clearOfCar(world.player.pos, tide::detail::footRadius, world.traffic[0]));
    }
    const float stopped = world.traffic[0].pos.z;
    assert(world.playerImpact.sequence == 0 && stopped > world.player.pos.z + 2.43f);
    walkTo(world, {29, -39});
    hold(world, {}, 110);
    assert(world.traffic[0].pos.z < stopped - 2.0f);
}

void testHeadlights() {
    using namespace tide;
    World w;
    const Input toggle{.light=true};
    w.setTime(720);
    w.step(toggle,0);
    assert(!w.lightsOn() && w.minutes==720);
    w.step({.action=true},0);
    assert(w.driving && !w.lightsOn());
    w.step(toggle,0);
    assert(w.lowBeam() && w.minutes==720);
    w.step({},.2f);
    assert(w.lowBeam() && std::abs(w.minutes-720.4f)<.001f);
    w.setTime(1260);
    w.step(toggle,0);
    assert(!w.lightsOn() && w.minutes==1260);
    w.step({.brake=true},.1f);
    assert(!w.lightsOn() && w.stopLamp.emission(0)>.5f);
    w.step(toggle,0);
    assert(w.lowBeam());
    w.car.frontDamage=.86f;
    assert(w.lightsOn() && !w.lowBeam());
    w.car.fire=1.f;
    assert(!w.lightsOn());
    w.car.repair();
    w.step(toggle,0);
    assert(!w.lightsOn());
    w.step({.action=true},0);
    assert(!w.driving && !w.lightsOn());
    w.step({.action=true},0);
    assert(w.lowBeam());
    w.setTime(720);
    assert(!w.lightsOn());
    w.story.node=shift::Stools;
    assert(w.lowBeam());
    w.step(toggle,0);
    assert(!w.lightsOn() && w.minutes==720);
}

void testAmbientLife() {
    tide::World world;
    const auto original = world;
    bool reversed[5] = {};
    bool hasTurnStep[5] = {};
    for (int frameNumber = 0; frameNumber < 3300; ++frameNumber) {
        const auto previous = world;
        world.step({}, frame);
        for (int i = 0; i < 5; ++i) {
            const auto &person = world.people[i];
            assert(tide::detail::terrainFree(person.pos, tide::detail::footRadius));
            assert(std::fabs(tide::detail::wrapAngle(person.yaw - previous.people[i].yaw)) < 0.044f);
            reversed[i] |= std::fabs(tide::detail::wrapAngle(person.yaw - original.people[i].yaw)) > 3.0f;
            hasTurnStep[i] |= std::fabs(person.turnGait) > 0.5f && person.stride < 0.3f;
        }
        for (const auto &vehicle : world.traffic) {
            for (float probe : {tide::detail::rearProbe, 0.0f, tide::detail::frontProbe}) {
                const auto position = tide::detail::offset(vehicle.pos, vehicle.yaw, probe);
                assert(tide::detail::terrainFree(position, tide::detail::carRadius));
            }
        }
    }
    for (bool turned : reversed)
        assert(turned);
    for (bool animated : hasTurnStep)
        assert(animated);
    for (int i = 0; i < 2; ++i) {
        assert(tide::detail::distanceSq(world.traffic[i].pos, original.traffic[i].pos) > 10.0f);
    }
}

void testRadio() {
    using C = tide::Conversation;
    tide::World w;
    walkTo(w, {-19.7f, 16.1f});
    interact(w);
    assert(w.talk == C::Cafe);
    tide::Input leave;
    leave.cancel = true;
    w.step(leave, frame);
    assert(!w.chapter && w.talk == C::None);
    interact(w);
    interact(w);
    assert(w.chapter == 1);
    for (tide::Vec p :
         {tide::Vec{-17.5f, 18}, {-17.5f, 37}, {-21, 45.5f}, {-29.3f, 45.5f}, {-29.3f, 43.6f}})
        walkTo(w, p);
    interact(w);
    assert(w.talk == C::Foreman);
    interact(w);
    for (tide::Vec p : {tide::Vec{-30.6f, 45.55f}, {-30.6f, 49.25f}, {-39.4f, 49.25f}, {-39.4f, 42.7f}})
        walkTo(w, p);
    assert(w.bonusHere() == 0 && tide::floorHeight(w.player.pos) > 2.7f);
    interact(w);
    interact(w);
    assert(w.chapter == 3 && w.cash == 58);
    for (tide::Vec p : {tide::Vec{-39.4f, 49.25f},
                        {-30.6f, 49.25f},
                        {-30.6f, 45.55f},
                        {-21, 45.5f},
                        {-17.5f, 35},
                        {-17.5f, -9},
                        {19, -9},
                        {19, -38.55f},
                        {13.45f, -38.55f},
                        {13.45f, -37.36f}})
        walkTo(w, p);
    interact(w);
    assert(w.talk == C::Shop);
    int saved = w.cash;
    w.cash = 5;
    interact(w);
    assert(w.receipt == tide::Purchase::Poor && !w.hasFuse && w.cash == 5);
    w.cash = saved;
    interact(w);
    interact(w);
    assert(w.chapter == 4 && w.cash == 38 && w.hasFuse);
    tide::Input back;
    back.cancel = true;
    w.step(back, frame);
    for (tide::Vec p : {tide::Vec{15.3f, -38.6f}, {15.3f, -41.52f}, {7.46f, -41.52f}, {7.46f, -36.52f}})
        walkTo(w, p);
    assert(w.bonusHere() == 1);
    interact(w);
    interact(w);
    assert(w.chapter == 4 && w.talk == C::Frequency && w.receipt == tide::Purchase::Wait);
    tide::Input up;
    up.up = true;
    for (int i = 0; i < 3; i++)
        w.step(up, frame);
    interact(w);
    assert(w.chapter == 5 && w.talk == C::DispatchCall);
    tide::Film call;
    call.start(w);
    assert(call.line == tide::sceneId::DispatchCall && call.current().speaker == tide::Dispatch);
    interact(w);
    assert(w.chapter == 5 && w.talk == C::None);
    for (tide::Vec p : {tide::Vec{7.46f, -41.52f},
                        {15.3f, -41.52f},
                        {15.3f, -38.6f},
                        {19, -38.6f},
                        {19, -9},
                        {-17.5f, -9},
                        {-17.5f, 37},
                        {-9.72f, 41.54f}})
        walkTo(w, p);
    interact(w);
    assert(w.talk == C::Restored && w.chapter == 6 && w.pierLights && w.cash == 158 && !w.hasFuse);
    interact(w);
    interact(w);
    assert(w.cash == 158);
}

void testStreetPlay() {
    tide::World w;
    const auto original = w.car;
    w.player = {{-11.55f, 20.12f}, 0, 0};
    assert(w.canSteal());
    interact(w);
    assert(w.driving && w.model == tide::CarType::Taxi && w.thefts == 1 && w.active(tide::walkers + 2));
    assert(w.fleet[2] == tide::CarType::Coupe &&
           tide::detail::distanceSq(w.traffic[2].pos, original.pos) < .01f);
    hold(w, {}, 90);
    assert(!w.occupied[2] && w.alarm > 0);
    interact(w);
    assert(!w.driving);
    w.player = {{-28.75f, 35.1f}, 0, 0};
    interact(w);
    assert(w.driving && w.model == tide::CarType::Van && w.thefts == 1);
    w = {};
    w.player = {{-16, 32}, 0, 0};
    w.people[0] = {{-16, 33.1f}, tide::detail::pi, 0};
    tide::Input punch;
    punch.attack = true;
    w.step(punch, .08f);
    assert(w.hits == 0);
    w.step(punch, .11f);
    assert(w.hits == 1 && w.punches == 1 && w.people[0].stumble > 0);
    hold(w, {}, 42);
    assert(w.strike == 0 && w.panic[0] > 0);
    w = {};
    w.player = {{-16, 32}, tide::detail::pi, 0};
    w.people[0] = {{-16, 33.1f}, 0, 0};
    w.step(punch, .2f);
    assert(w.hits == 0);
    w = {};
    w.player = tide::Actor{tide::detail::offset(w.traffic[0].pos, w.traffic[0].yaw, 2.85f), 0, 0};
    interact(w);
    assert(!w.driving);
    hold(w, {}, 36);
    interact(w);
    assert(w.driving && w.model == tide::CarType::Van && w.thefts == 1);
}

void testCargo() {
    tide::World w;
    w.player = {{-20.97f, 23.05f}, 0, 0};
    tide::Input fist{};
    fist.attack = true;
    w.step(fist, .14f);
    assert(w.broken == 0);
    hold(w, {}, 4);
    assert(w.broken == 1 && w.fragments > 0);
    tide::Input go{};
    go.up = true;
    hold(w, go, 70);
    assert(w.fragments == 0 && w.player.pos.z > 24.88f && w.broken == 1);
    w = {};
    w.driving = true;
    w.car = {{-10.97f, 30.8f}, 0, 0};
    w.player = w.car;
    w.speed = 1.8f;
    hold(w, {}, 18);
    assert(w.broken == 0 && w.car.pos.z < 31.1f);
    w.car.pos.z = 29;
    w.speed = 8;
    hold(w, go, 25);
    assert(w.broken == 2 && w.fragments > 0 && w.car.pos.z > 31.5f);
    w = {};
    assert(w.broken == 0 && w.fragments == 0);
}
} // namespace

void testTransitions() {
    using namespace tide;
    Input jump{}, attack{}, run{};
    jump.jump = true;
    attack.attack = true;
    run.up = run.sprint = true;
    for (float dt : {1.f / 60, 1.f / 30, 1.f / 15, .10f}) {
        World w;
        w.player = {{-8.73f, 62}, 1.57f, 0};
        interact(w);
        hold(w, {}, 55);
        assert(w.move == Move::Swim);
        Input grab = run;
        grab.action = true;
        w.step(grab, dt);
        float last = w.player.pos.x;
        for (int i = 0; i < 120 && w.move == Move::Ladder; i++) {
            w.step(run, dt);
            assert(w.player.pos.x <= last + .0001f && last - w.player.pos.x < 6 * dt);
            last = w.player.pos.x;
        }
        assert(w.move == Move::Walk && w.player.stride > 1.35f && w.player.pos.x <= -8.72f);
        w.step(jump, dt);
        assert(w.move == Move::Jump); // Facing away from water should not dive back in.
    }
    World w;
    w.step(jump, frame);
    hold(w, {}, 36);
    w.step(attack, frame);
    hold(w, {}, 6);
    assert(w.punches == 1 && w.strike > 0);
    hold(w, {}, 15);
    assert(w.punches == 1);
    w = {};
    w.step(jump, frame);
    hold(w, {}, 36);
    w.step(jump, frame);
    hold(w, {}, 8);
    assert(w.move == Move::Jump && w.phase < .18f);
    w.step(attack, frame);
    hold(w, {}, 50);
    assert(w.punches == 0 && w.move == Move::Walk);
    w.player = {{-4, 27.5f}, 0, 0};
    Input sit = run;
    sit.action = true;
    w.step(sit, frame);
    hold(w, run, 55);
    assert(w.move == Move::Sit && w.phase == 1);
    w.step({}, frame);
    hold(w, run, 34);
    assert(w.move == Move::Walk && w.player.pos.z < 27.85f);
}

void testWalkInShops() {
    using namespace tide;
    for (int i = 0; i < int(std::size(detail::shops)); ++i) {
        auto s = detail::shops[i];
        float mid = (s.door0 + s.door1) * .5f;
        Vec threshold{s.front(), mid}, outside{s.front() + s.side * 1.64f, mid};
        assert(detail::terrainFree(threshold, detail::footRadius));
        assert(!detail::terrainFree(threshold, detail::carRadius));
        for (float jamb : {s.door0, s.door1})
            assert(!detail::terrainFree({s.front(), jamb}, detail::footRadius));
        assert(!detail::terrainFree({s.back, mid}, detail::footRadius));
        for (int j = 0; j < detail::perShop; ++j) {
            auto b = detail::shopFixtures[i * detail::perShop + j];
            assert(!detail::terrainFree({(b.x0 + b.x1) * .5f, (b.z0 + b.z1) * .5f}, .1f));
        }
        World w;
        w.player = {outside, -s.side * detail::pi * .5f, 0};
        assert(w.foodCounter() == -1 && !detail::sheltered(w.player.pos));
        Vec counter{s.back + s.side * 3.f, mid};
        walkTo(w, counter);
        assert(detail::shopAt(w.player.pos) == i && w.foodCounter() == i && w.nearCast() < 0);
        assert(indoors(w.player.pos) < 0 && floorHeight(w.player.pos) == 0 && w.bonusHere() < 0);
        w.cash = w.mealPrice(i) - 1;
        interact(w);
        assert(!w.rush && w.cash == w.mealPrice(i) - 1);
        assert(!w.staff[i].paid && !w.staff[i].response);
        w.cash = 30;
        interact(w);
        interact(w);
        assert(w.cash == 30 - w.mealPrice(i) && w.rush > 0 && w.chapter == 0);
        bool served = false;
        for (int f = 0; f < 180; ++f) {
            auto &server = w.staff[i];
            Vec prior = server.actor.pos;
            w.step({}, frame);
            assert(server.actor.pos.x == prior.x && std::abs(server.actor.pos.z-prior.z)<.024f);
            if (server.response > 0) {
                assert(std::abs(server.actor.pos.z-mid)<.25f);
                assert(server.actor.yaw == s.side*detail::pi*.5f);
                served = true;
            }
        }
        assert(served && !w.staff[i].response && !w.staff[i].paid);
        float aisle = i ? -5.34f : -25.2f;
        walkTo(w, {aisle, mid});
        walkTo(w, {aisle, 22.35f});
        assert(w.atSeat());
        auto seat = w.seat();
        interact(w);
        hold(w, {}, 54);
        assert(w.move == Move::Sit && detail::distanceSq(w.player.pos, seat) < .001f);
        interact(w);
        hold(w, {}, 48);
        assert(w.move == Move::Walk && detail::terrainFree(w.player.pos, detail::footRadius));
        walkTo(w, {aisle, 22.35f});
        walkTo(w, {aisle, mid});
        walkTo(w, outside);
        assert(!detail::sheltered(w.player.pos) && !w.atSeat() && w.foodCounter() < 0);
        assert(w.staff[i].actor.pos.z == w.staff[i].home);
        w.player.pos = {s.front() - s.side * .58f, i ? 15.55f : 20.f};
        assert(!w.atSoda() && w.nearCast() == -1 && w.nearestDoor() == -2);
    }
}

void testDistrictJobs() {
    using namespace tide;
    for (auto p : recordSpots)
        assert(detail::terrainFree(p, detail::footRadius));
    for (auto p : fareStops)
        assert(detail::terrainFree(p, detail::carRadius));
    for (auto p : freightStops)
        assert(detail::terrainFree(p, detail::carRadius));
    for (float z = 33; z < cargoEnd - 2; z += .25f)
        assert(detail::terrainFree({-110, z}, detail::carRadius));
    for (auto p : quayStops)
        assert(detail::terrainFree(p, detail::carRadius));
    for (Vec p : {Vec{-130.9f, 67}, {-89.1f, 67}, {-110, 95.9f}, {-110, 98}, {-120, 67},
                  {-98, 72}, {-80, 57}, {-16, 70}})
        assert(!detail::terrainFree(p, .35f));
    assert(!detail::terrainFree({130, 45}, .5f));
    assert(!detail::terrainFree({-132, -27}, .5f));
    World w;
    int cash = w.cash;
    w.navigation = 3;
    for (auto p : recordSpots) {
        w.player.pos = p;
        assert(w.canCollect());
        interact(w);
        assert(!w.canCollect());
    }
    assert(w.nextRecord() == -1 && w.found == recordCount && !w.navigation && w.cash == cash + 160);
    w = {};
    auto park = [&](Vec p) {
        w.driving = true;
        w.car = {p, 0, 0};
        w.player = w.car;
        w.speed = 0;
    };
    park(taxiStand);
    interact(w);
    assert(w.job == 1 && w.navigation == 1 && w.jobClock > 42);
    assert(w.dwell > 0 && !w.leg);
    hold(w, {.up = true}, 150);
    assert(w.leg == 1 && w.job == TaxiRun);
    park(fareStops[0]);
    hold(w, {}, 2);
    assert(w.job == TaxiRun && w.droppingOff());
    hold(w, {}, 150);
    assert(w.afterStop > 0);
    assert(!w.job && w.fares == 1 && w.cash > cash + 35);
    park(taxiStand);
    interact(w);
    w.jobClock = .01f;
    hold(w, {}, 2);
    assert(!w.job && w.fares == 1 && w.payout == 0);
    park(freightDepot);
    interact(w);
    assert(w.job == 2);
    w.car = {{-16, -133}, detail::pi, 0};
    w.speed = 11;
    hold(w, {}, 20);
    assert(w.cargoHealth < 1 && w.cargoHealth > 0);
    for (auto p : freightStops) {
        park(p);
        hold(w, {}, 2);
    }
    assert(w.hauls == 1 && !w.job && w.payout < 115);
    park(freightDepot);
    interact(w);
    assert(w.job == Freight);
    for (auto p : quayStops) {
        assert(detail::distanceSq(w.sideGoal(Freight), p) == 0);
        park(p);
        hold(w, {}, 2);
    }
    assert(w.hauls == 2 && !w.job && w.payout > 0);
    w.job = TaxiRun;
    w.leg = 1;
    w.fares = 3;
    assert(w.sideGoal(TaxiRun).z == 60);
    w = {};
    w.driving = true;
    w.car = {{-16, -133}, detail::pi, 0};
    // Exercise wreck recovery independently of a hospital discharge.
    w.life.armor=50;
    w.car.frontDamage = .53f;
    w.player = w.car;
    w.speed = 11;
    hold(w, {}, 20);
    assert(w.car.fire > 0 && w.ignitions == 1);
    hold(w, {}, 285);
    assert(w.life.health<100 && w.life.armor==0 && !w.discharge);
    assert(!w.driving && w.explosions == 1 && w.car.wreck > 0 && !w.canBoard());
    hold(w, {}, 160);
    w.player = {{-13.5f, -134}, 0, 0};
    assert(w.towable());
    interact(w);
    assert(!w.car.wreck && !w.car.damage() && w.repairs == 1 && w.cash == cash - 12);
    w = {};
    park({-16, -80});
    w.car.frontDamage = 1;
    hold(w, {}, 4);
    interact(w);
    assert(!w.driving && w.car.fire > 0);
    w.traffic[0].pos = {-13, -80};
    w.traffic[0].frontDamage = .65f;
    w.occupied[0] = false;
    hold(w, {}, 280);
    assert(w.traffic[0].fire > 0);
}
static void testMinibus() {
    using namespace tide;
    World w;
    w.navigation = Minibus;
    assert(w.canNavigate(Minibus) && detail::distanceSq(w.objective(), lineStops[0]) == 0);
    w.player = {{24.85f, 18.7f}, 0, 0};
    interact(w);
    assert(w.driving && w.model == CarType::Shuttle && w.stopHere() == Minibus);
    const int startCash = w.cash;
    interact(w);
    assert(w.job == Minibus && !w.leg);
    hold(w, {}, 28);
    assert(w.dwell > .4f && w.leg == 0);
    interact(w);
    assert(w.driving);
    Input go{};
    go.up = true;
    hold(w, go, 12);
    assert(w.dwell == 0 && w.leg == 0);
    World failed = w;
    failed.jobClock = .01f;
    hold(failed, {}, 2);
    assert(!failed.job && failed.navigation == Minibus && failed.failure == Failure::Time);
    assert(failed.cash == startCash && !failed.shifts && failed.dwell == 0);
    failed = w;
    failed.driving = false;
    hold(failed, {}, 1);
    assert(failed.failure == Failure::Abandoned && !failed.shifts);
    failed = w;
    failed.cargoHealth = 0;
    hold(failed, {}, 1);
    assert(failed.failure == Failure::Damage && !failed.shifts);
    failed = w;
    failed.car.fire = 3;
    hold(failed, {}, 1);
    assert(failed.failure == Failure::Burning && !failed.shifts);
    World restored;
    assert(restoreProgress(restored, checkpoint(w)) && !restored.job && !restored.shifts);

    // Run the entire westbound service with steering, throttle and brake.
    // Live traffic, pedestrians and the breakable crates remain enabled.
    w = World{};
    w.player = {{24.85f, 18.7f}, 0, 0};
    w.navigation = Minibus;
    SoundEvents sound;
    int calls = 0;
    for (int i = 0; i < 2400 && !w.shifts; ++i) {
        Input input{};
        input.action = i == 0 || i == 10;
        if (w.job && w.leg) {
            Vec goal = w.objective();
            float dx = goal.x - w.car.pos.x, dz = goal.z - w.car.pos.z;
            float turn = detail::wrapAngle(std::atan2(dx, dz) - w.car.yaw);
            float d = std::hypot(dx, dz) - (w.leg == 1 ? 2.22f : 0.f);
            input.brake = d < .3f + w.speed * w.speed / 21.f || w.dwell > 0;
            input.up = !input.brake && w.speed < (std::abs(turn) > .12f ? 3.55f : 5.75f);
            input.right = turn > .07f;
            input.left = turn < -.07f;
        }
        w.step(input, frame);
        sound.update(w, false, input.brake, [&](Cue cue, int, int, bool) { calls += cue == Chime; });
    }
    assert(calls == lastStop);
    assert(w.shifts == 1 && !w.job && w.smoothTrip && w.payout == 105 && w.cash == startCash + 105);
    assert(restoreProgress(restored, checkpoint(w)) && restored.shifts == 1);
    restored.navigation = Minibus;
    assert(detail::distanceSq(restored.objective(), lineStops[0]) == 0);
    restored.player = {{24.85f, 18.7f}, 0, 0};
    interact(restored);
    assert(detail::distanceSq(restored.objective(), lineStops[lastStop]) == 0);
    assert(!restored.stopHere());
    w.navigation = Minibus;
    interact(w);
    assert(w.job == Minibus && w.stopIndex() == lastStop);
    w.cargoHealth = .7f;
    for (int i = lastStop; i >= 0; --i) {
        assert(w.stopIndex() == i);
        w.car.pos = lineStops[i];
        w.player = w.car;
        hold(w, {}, 150);
    }
    assert(w.shifts == 2 && !w.smoothTrip && !w.job && w.payout == 70);
    w = World{};
    w.player.pos = {24.85f, 18.7f};
    w.traffic[fleetCount - 1].wreck = 3;
    assert(w.towable());
    interact(w);
    assert(!w.towable() && !w.traffic[fleetCount - 1].wreck);
    interact(w);
    assert(w.driving && w.model == CarType::Shuttle && !w.stopHere());
}
static void testCasebookAndJobs() {
    using namespace tide;
    World w;
    auto walk = [&](Vec p) {
        w.driving = false;
        w.player = {p, 0, 0};
        w.move = Move::Walk;
    };
    auto park = [&](Vec p) {
        w.driving = true;
        w.car = {p, 0, 0};
        w.player = w.car;
        w.speed = 0;
    };
    w.chapter = 6;
    walk(manifestDesk);
    interact(w);
    assert(w.talk == Conversation::Ledger);
    Input cancel;
    cancel.cancel = true;
    w.step(cancel, frame);
    assert(w.chapter == 6 && w.talk == Conversation::None);
    interact(w);
    interact(w);
    assert(w.chapter == 7);
    World detour = w;
    detour.player.pos = cast[1].pos;
    interact(detour);
    assert(detour.talk == Conversation::Foreman);
    Film visit;
    visit.start(detour);
    assert(visit.line == sceneId::Confession && visit.end == int(std::size(script)));
    interact(detour);
    assert(detour.chapter == 7 && detour.cash == w.cash && detour.talk == Conversation::None);
    walk(coldMeter);
    interact(w);
    assert(w.talk == Conversation::Meter);
    interact(w);
    assert(w.chapter == 8);
    int start = w.cash;
    park(generatorYard);
    interact(w);
    assert(w.job == Generator);
    World restored;
    assert(restoreProgress(restored, checkpoint(w)));
    assert(!restored.job && !restored.driving && restored.chapter == 8);
    w.jobClock = .005f;
    hold(w, {}, 2);
    assert(!w.job && w.failure == Failure::Time && w.cash == start && w.chapter == 8);
    park(generatorYard);
    interact(w);
    w.cargoHealth = 0;
    hold(w, {}, 1);
    assert(!w.job && w.failure == Failure::Damage && w.cash == start && w.chapter == 8);
    park(generatorYard);
    interact(w);
    park(generatorStops[1]);
    hold(w, {}, 2);
    assert(w.leg == 0 && w.job == Generator);
    park(generatorStops[0]);
    hold(w, {}, 1);
    assert(w.leg == 1);
    park(generatorStops[1]);
    hold(w, {}, 1);
    assert(w.chapter == 9 && !w.job && w.cash == start + 80);
    const World choice = w;
    for (int option = 1; option <= 2; option++) {
        w = choice;
        walk(cast[0].pos);
        interact(w);
        assert(w.talk == Conversation::Decision);
        w.step(cancel, frame);
        assert(w.chapter == 9 && !w.ending);
        interact(w);
        if (option == 2) {
            Input next;
            next.down = true;
            w.step(next, frame);
        }
        interact(w);
        assert(w.ending == option && w.chapter == 10);
        auto data = checkpoint(w);
        assert(restoreProgress(w, data) && w.ending == option && w.chapter == 10);
        walk(option == 1 ? cast[1].pos : coldMeter);
        interact(w);
        assert(w.talk == Conversation::Handover);
        interact(w);
        assert(w.talk == Conversation::Epilogue && w.completed());
        interact(w);
        assert(w.cash == start + 145 && w.talk == Conversation::None);
        assert((w.repairPrice() == 0) == (option == 1) && w.coOp() == (option == 2));
        w.job = TaxiRun;
        w.jobClock = 10;
        w.finishJob();
        assert(w.payout == (option == 1 ? 41 : 59));
        assert(restoreProgress(restored, checkpoint(w)) && restored.completed() &&
               restored.ending == option && restored.cash == w.cash);
        data[8] ^= std::byte(1);
        assert(!restoreProgress(restored, data) && restored.completed());
    }
    w = {};
    park(clinic);
    interact(w);
    assert(w.job == Medic);
    park(patients[0]);
    w.speed = 4;
    hold(w, {}, 1);
    assert(!w.leg);
    park(patients[0]);
    hold(w, {}, 150);
    assert(w.leg == 1);
    w.cargoHealth = .5f;
    park(clinic);
    hold(w, {}, 150);
    assert(!w.job && w.rescues == 1 && w.payout == 82);
    w = {};
    w.move = Move::Swim;
    for (int i = 0; i < 3; i++) {
        w.player.pos = floats[i];
        interact(w);
        assert(w.buoy == i + 1);
        assert(restoreProgress(restored, checkpoint(w)) && restored.buoy == i + 1);
    }
    w.player.pos = waterLadder;
    interact(w);
    assert(w.move == Move::Ladder && !w.buoy && w.salvaged == 1 && w.payout == 75);
    w = {};
    w.navigation = Inspection;
    for (int i = 0; i < carTypes; i++) {
        if (i == 4) {
            assert(restoreProgress(restored, checkpoint(w)));
            assert(restored.checks == 15 && restored.canNavigate(Inspection));
        }
        park(garage);
        w.model = CarType(i);
        assert(w.canInspect());
        interact(w);
        assert(!w.canInspect() && w.payout == (i == carTypes - 1 ? 160 : 45));
    }
    assert(!w.canNavigate(Inspection) && w.navigation == Story);
    w.chapter = 4;
    w.records = 17;
    w.pierLights = false;
    assert(restoreProgress(restored, checkpoint(w)) && restored.hasFuse && restored.tokens == 1 &&
           restored.found == 2 && restored.checks == allChecked && !restored.pierLights);
}

static void testIslandGrade() {
    using namespace tide;
    assert(terrain(-16, 14) == 0 && std::abs(terrain(-16, -81) - 3) < .001f);
    assert(std::abs(terrain(-16, -119) - 7.25f) < .001f);
    assert(!detail::terrainFree({-2, 35.81f}, detail::footRadius));
    assert(detail::terrainFree({-2, 33}, detail::carRadius));
    World w;
    w.player = {{-23.87f, -87.46f}, detail::pi, 0};
    Input go;
    go.up = true;
    float old = floorHeight(w.player.pos);
    for (int k = 0; k < 560; k++) {
        w.step(go, frame);
        float h = floorHeight(w.player.pos);
        assert(h >= old - .001f && h <= old + .171f);
        old = h;
    }
    assert(w.player.pos.z < -112.5f && std::abs(old - 7.25f) < .001f);
    w.player.yaw = 0;
    for (int k = 0; k < 570; k++) {
        float base = bodyHeight(w.player.pos);
        w.step(go, frame);
        assert(std::abs(bodyHeight(w.player.pos) - base) < .02f);
    }
    assert(w.player.pos.z > -87.5f);
}
static void testStereo() {
    using namespace tide;
    World w, loaded;
    auto old = checkpoint(w);
    assert(!w.mandarin && w.station == 0 && w.songs() == 3);
    for (int discs = 0; discs <= recordCount; discs++) {
        w.records = (1 << discs) - 1;
        w.found = discs;
        w.station = 0;
        w.mandarin = discs & 1;
        assert(w.songs() == (discs >= 3 ? 5 : discs ? 4 : 3));
        w.tune(-1);
        assert(w.station == World::stereoOff);
        assert(restoreProgress(loaded, checkpoint(w)) && loaded.station == World::stereoOff);
        for (int i = 0; i < w.songs(); i++) {
            w.tune(1);
            assert(w.station == i);
            assert(restoreProgress(loaded, checkpoint(w)) && loaded.station == i &&
                   loaded.mandarin == w.mandarin && loaded.found == discs);
        }
        w.tune(1);
        assert(w.station == World::stereoOff);
    }
    assert(restoreProgress(loaded, old) && !loaded.mandarin && loaded.station == 0);
    w = {};
    w.station = 4;
    assert(!restoreProgress(loaded, checkpoint(w)));
    for (bool ordinary : {false, true}) {
        w.mandarin = ordinary;
        w.talk = Conversation::Cafe;
        Film f;
        f.start(w);
        assert(f.mandarin == ordinary && f.prologue());
        for (int i = 0; i < int(std::size(script)); ++i) {
            f.line = i;
            assert(f.subtitle(true) == script[i].en);
            assert(f.subtitle(false) == (ordinary ? script[i].zh : cantonese[i].text));
            auto ms = ordinary ? takeMs[i] : yueMs[i];
            assert(ms > 700 && ms < 6000);
            assert(replyMs[i] >= 40 && replyMs[i] <= 280);
            assert(std::abs(f.duration() - .001f * (ms + replyMs[i])) < .001f);
        }
    }
    w = {};
    // The two acts share the decoder with the radio. Silence, lead-ins and
    // unvoiced choices must release it, including the missing-horn cutaway.
    static_assert(speech::mainCount == 61 && speech::count == 339);
    assert(speech::cue(w, 0) == 0);
    w.mandarin = true;
    assert(speech::cue(w, 0) == speech::mainCount && speech::cue(w, -1) == -1);
    auto &night = w.story;
    night.enter(shift::Shift, true);
    night.voiced = true;
    night.line = 0;
    assert(speech::cue(w, 0) == -1);
    for (int i = 1; i < int(std::size(shift::cues)); ++i) {
        night.line = i;
        assert(speech::cue(w, -1) == speech::nightStart + i - 1);
        assert(night.duration() > shift::voiceMs[i] * .001f);
        bool talked = false;
        for (night.time = 0; night.time < night.duration(); night.time += .03125f)
            talked |= night.mouth() > 0;
        assert(talked && night.mouth() == 0);
    }
    night.picking = true;
    assert(speech::cue(w, -1) == -1);
    night.enter(shift::Match, true);
    assert(speech::cue(w, -1) == -1);
    night.time = night.voiceDelay();
    assert(speech::cue(w, -1) >= speech::nightStart && night.duration() >= 4.18f);
    w.mandarin = false;
    assert(speech::cue(w, -1) == -1);
    w = {};
    // Staging must never play the next voice early, mutate the game vehicle
    // or consume a line when the player advances past an entrance.
    for (auto kind : {Conversation::Foreman, Conversation::Restored}) {
        w.talk = kind;
        w.chapter = 1;
        w.player.pos = kind == Conversation::Foreman ? Vec{-29.34f, 42.91f} : Vec{-9.3f, 41.04f};
        Film f;
        f.start(w);
        auto before = w.player;
        assert(detail::distanceSq(f.actor(w).pos, before.pos) < .0001f);
        assert(f.take() == -1 && f.time < 0);
        for (float delta : {.016f, .083f}) {
            Film rolling = f;
            int steps = 0, clicks = 0;
            while (rolling.time < 0) {
                filmSounds(rolling, delta, [&](Cue c, int, int, bool) {
                    steps += c == Step;
                    clicks += c == Key;
                });
                rolling.tick(delta, false, false);
            }
            assert(steps == 2 * int(f.arriving()) && clicks == int(f.restoring()));
        }
        int first = f.line;
        f.time *= .5f;
        auto pose = f.actor(w);
        assert(detail::distanceSq(pose.pos, before.pos) < 4.f);
        f.time = -.0001f;
        auto lastStep = f.actor(w);
        f.tick(.01f, true, false);
        assert(f.take() == first && f.time == 0 && before.pos.x == w.player.pos.x);
        assert(detail::distanceSq(lastStep.pos, f.actor(w).pos) < .0001f);
        f.tick(.01f, false, true);
        assert(!f.playing() && f.take() < 0);
    }
    w = {};
    w.player.pos = {10.88f, 25.87f};
    assert(w.atMarket() && detail::terrainFree(w.player.pos, detail::footRadius));
    assert(!detail::terrainFree({10.88f, 24.92f}, detail::footRadius));
    assert(!detail::terrainFree({-21.86f, 19.8f}, detail::footRadius));
    w.step({.action = true}, frame);
    assert(w.cash == 33 && w.rush > 29);
    w.step({.action = true}, frame);
    assert(w.cash == 33);
    SoundEvents events;
    w = {};
    int stepGain = 0;
    auto listen = [&](Cue c, int channel, int db, bool loop) {
        if (c == Step || c == Heel || c == Gravel) {
            assert(channel == 1 && !loop);
            stepGain = db;
        }
    };
    w.player.stride = 1;
    w.player.gait = 1;
    events.update(w, false, false, listen);
    assert(stepGain == -28);
    w.player.stride = 1.4f;
    w.player.gait = 4;
    events.update(w, false, false, listen);
    assert(stepGain == -23);
    stepGain = 0;
    w.player.gait = 1;
    events.update(w, true, false, listen);
    assert(!stepGain);
}
static void testRoadsterAndSeal() {
    using namespace tide;
    for (int i=0;i<World::stereoOff;i++) {
        const int gain=CarMix::radio(i);
        assert(gain>=-7 && gain<=-4);
        assert(CarMix::engine(Drive,false)==-16 && CarMix::engine(Drive,true)<=-20);
    }
    World w;
    w.navigation = Bicycle;
    auto home = w.bike.frame.pos;
    assert(detail::distanceSq(w.objective(), home) == 0);
    w.player.pos = {-17, 15};
    interact(w);
    assert(w.bike.riding && !w.driving && !w.station);
    Input turn, front, brake, ring, shift;
    front.up = turn.right = brake.brake = ring.attack = shift.jump = true;
    hold(w, turn, 18);
    assert(w.bike.steer > .5f && w.player.yaw == 0 && !w.bike.bank);
    hold(w, {}, 18);
    w.step(shift, frame);
    w.step(ring, frame);
    assert(w.bike.fast && w.horn > 0 && !w.punches && w.move == Move::Walk);
    hold(w, front, 90);
    assert(w.bike.speed > 5 && w.player.pos.z > home.z + 3 && w.bike.crank != 0);
    interact(w);
    assert(w.bike.riding);
    auto pin = w.bike.crank, wheel = w.bike.frame.gait;
    hold(w, turn, 12);
    assert(w.player.yaw > 0 && w.bike.crank == pin && w.bike.frame.gait != wheel);
    assert(w.bike.bank>0 && w.bike.bank<.13f);
    hold(w, brake, 40);
    assert(w.bike.speed == 0);
    interact(w);
    assert(!w.bike.riding && w.bikeHere());
    interact(w);
    assert(w.bike.riding);
    w.player = w.bike.frame = {{-110, 94}, 0, 0};
    hold(w, front, 150);
    assert(w.player.pos.z < 95.17f && w.player.pos.z > 94.9f && w.bike.speed == 0);
    Input back;
    back.down = true;
    pin = w.bike.crank;
    wheel = w.bike.frame.gait;
    auto start = w.player.pos.z;
    hold(w, back, 7);
    assert(w.player.pos.z == start && w.bike.walkBack > 0 && w.bike.stepPhase == 0);
    hold(w, back, 33);
    assert(w.player.pos.z < 94.85f && w.bike.speed < 0 && w.bike.walkBack == 1);
    assert(w.bike.bank==0);
    assert(w.bike.frame.gait != wheel && w.bike.crank == pin);
    assert(std::abs(w.bike.stepPhase * World::Roadster::stride - (start - w.player.pos.z)) < .001f);
    hold(w, front, 3);
    assert(w.bike.crank == pin && w.bike.speed < 0);
    hold(w, front, 16);
    assert(w.bike.walkBack == 0 && w.bike.speed > 0 && w.bike.crank != pin);
    hold(w, brake, 12);
    hold(w, back, 65);
    assert(w.player.pos.z < 94.6f);
    hold(w, {}, 20);
    assert(w.bike.speed == 0 && w.bike.walkBack == 0 && w.bike.stepPhase == 0);
    w = {};
    w.player = {{-111, 55}, 0, 0};
    interact(w);
    assert(w.inCase() && w.trail.phase == World::Search);
    int cash = w.cash;
    walkTo(w, {-129.38f, 58});
    walkTo(w, {-129.38f, 77});
    interact(w);
    assert(w.trail.phase == World::Sneak && !w.trailSight());
    hold(w, {}, 300);
    assert(w.trail.seen == 0);
    auto fail = w;
    fail.player = {{-110, 73.f}, 0, 0};
    hold(fail, {}, 100);
    assert(fail.trail.phase == World::Chase && !fail.trail.quiet);
    fail.player.pos = {-128, 83};
    hold(fail, {}, 1600);
    assert(!fail.inCase() && fail.failure == Failure::Lost && fail.cash == cash);
    // Walk around the end of the shed, using cover instead of a teleport.
    auto stepTo = [&](Vec p, float strength) {
        for (int i = 0; i < 550; i++) {
            if (w.at(p, .09f))
                return;
            Input in;
            in.up = true;
            in.strength = strength;
            in.bearing = std::atan2(p.x - w.player.pos.x, p.z - w.player.pos.z);
            w.step(in, frame);
        }
        assert(false);
    };
    stepTo({-130.24f, 77}, 1);
    stepTo({-130.24f, 81}, 1);
    stepTo({-116.9f, 81}, 1);
    stepTo({-116.9f, 78.55f}, 1);
    interact(w);
    assert(w.trail.phase == World::Chase && w.trail.quiet);
    Input run;
    run.up = run.sprint = true;
    run.strength = 1;
    for (int i = 0; i < 600 && w.trail.phase == World::Chase; ++i) {
        auto foe = w.trail.runner.pos;
        run.bearing = std::atan2(foe.x - w.player.pos.x, foe.z - w.player.pos.z);
        w.step(run, frame);
    }
    assert(w.trail.phase == World::Fight);
    hold(w, {}, 36);
    fail = w;
    hold(fail, {}, 420);
    assert(!fail.inCase() && fail.failure == Failure::Lost && fail.cash == cash);
    auto altered = w;
    altered.navigation = Story;
    altered.step({}, frame);
    assert(altered.trail.phase == World::Idle);
    Input punch;
    punch.attack = true;
    for (int i = 0; i < 3; ++i) {
        w.step(punch, frame);
        hold(w, {}, 30);
        assert(w.trail.blows == i + 1);
    }
    assert(w.trail.phase == World::Return && w.cash == cash);
    walkTo(w, {-110, 74});
    walkTo(w, {-110, 55});
    walkTo(w, {-111, 55});
    interact(w);
    assert(!w.inCase() && w.cash == cash + 125 && w.navigation == Story);
    interact(w);
    assert(w.cash == cash + 125);
}

static void testBoarding() {
    using namespace tide;
    for (auto b : {quayBerth, seaBerth}) {
        assert(!detail::terrainFree({b.x, b.z-2.45f}, detail::footRadius));
        assert(!detail::terrainFree({b.x, b.z+1.38f}, detail::footRadius));
        for (float x : {-1.89f,1.89f}) {
            assert(detail::terrainFree({b.x+x,b.z}, detail::footRadius));
            assert(!detail::terrainFree({b.x+x,b.z-.46f}, detail::footRadius));
        }
    }
    World w;
    w.chapter=lastChapter;
    w.ending=1;
    w.story.enter(shift::Launch);
    w.player={{-10,66.5f},detail::pi/2,0};
    walkTo(w,quayBerth);
    assert(w.nightNear());
    interact(w);
    assert(w.story.showing);
    w.nightTick(6,false,false,0);
    w.nightTick(.02f,true,false,0);
    assert(w.story.underway());
    while(w.story.underway()) {
        const Vec before=w.player.pos;
        w.nightTick(frame,false,false,0);
        assert(detail::distanceSq(before,w.player.pos)<.25f);
        if(w.player.pos.z>74 && w.player.pos.z<86) assert(w.player.pos.x>4.9f);
    }
    assert(w.atSea() && w.onDeck() && w.at(seaBerth,1.4f));
    assert(w.awaitingRescue() && !w.rescuedAboard());
    assert(std::abs(w.player.yaw-detail::pi/2)<.01f);
    walkTo(w,{6,102.5f});
    walkTo(w,{15.64f,102.5f});
    walkTo(w,{15.64f,110.9f});
    walkTo(w,{20.75f,111.7f});
    assert(lowerHold(w.player.pos) && floorHeight(w.player.pos)<.1f && !w.nightNear());
    walkTo(w,{15.64f,110.9f});
    walkTo(w,{15.64f,103.3f});
    walkTo(w,{19,103.3f});
    walkTo(w,w.nightGoal());
    assert(w.nightNear());
    interact(w);
    w.nightTick(6,false,false,0);
    w.nightTick(.02f,true,false,0);
    assert(w.story.node==shift::Ashore && w.crossingNeeded());
    assert(!w.awaitingRescue() && w.rescuedAboard()==4);
    walkTo(w,{19,102.5f});
    walkTo(w,seaBerth);
    assert(w.helm());
    interact(w);
    assert(w.sailing==-1 && w.rescuedAboard()==4);
    World loaded;
    assert(restoreProgress(loaded, checkpoint(w)) && loaded.atSea() && loaded.helm());
    World second=loaded;
    second.story.enter(shift::Stretcher);
    interact(second);
    assert(second.sailing==-1 && second.rescuedAboard()==2);
    second.story.flags|=shift::Stayed;
    assert(second.rescuedAboard()==6);
    hold(w,{},600);
    assert(w.at(quayBerth,1.3f) && !w.atSea() && !w.sailing);
    assert(!w.rescuedAboard() && !w.awaitingRescue());
    assert(restoreProgress(loaded,checkpoint(w)) && !loaded.atSea() && !loaded.crossingNeeded());
    walkTo(w,{-5.13f,66.5f});
    walkTo(w,{-10,66.5f});
}
static void testStreetContinuity() {
    using namespace tide;
    World w;
    w.chapter=lastChapter;
    w.ending=1;
    w.story.enter(shift::Shift);
    w.player.pos=w.nightGoal();
    Actor bus=w.coach(true);
    interact(w);
    w.nightTick(.02f,false,true,0);
    assert(w.driving && w.ridingCoach() && detail::distanceSq(bus.pos,w.car.pos)<.0001f);
    auto &fung=w.castAway[0];
    assert(fung.active && fung.role==shift::rFung);
    Vec start=fung.actor.pos;
    hold(w,{},144);
    assert(detail::distanceSq(fung.actor.pos,start)>1);
    w.driving=false;
    w.player.pos={fung.actor.pos.x+.84f,fung.actor.pos.z};
    assert(w.nearbyExtra()==0);
    interact(w);
    assert(w.chat>4 && !w.story.showing);
    auto pos=fung.actor.pos;
    hold(w,{},200);
    assert(detail::distanceSq(pos,fung.actor.pos)<.01f);
    hold(w,{},217);
    assert(!w.chat && detail::distanceSq(pos,fung.actor.pos)>.25f);
    w.story.enter(shift::Table);
    w.player.pos={-21.84f,15.87f};
    assert(!w.nightNear() && w.guidedGoal().x>-23);
    w.player.pos=w.nightGoal();
    assert(w.nightNear() && detail::shopAt(w.player.pos)==0);
    w.story.enter(shift::Stretcher,true);
    w.player.pos=w.nightGoal();
    w.nightTick(.02f,false,true,0);
    assert(w.stretcherTime==0 && w.story.node==shift::Brothers);
    w.nightTick(.1f,false,true,0);
    w.nightTick(.1f,false,true,0);
    assert(!w.story.showing && w.stretcherTime>.19f);
}

static void testInjuryAndImpact() {
    using namespace tide;
    World w;
    auto legacy=checkpoint(w);
    w.talk=Conversation::Shop;
    w.choice=3;
    interact(w);
    assert(w.life.armor==50 && w.cash==13);
    interact(w);
    assert(w.receipt==Purchase::Owned && w.cash==13);
    w.hurt(18); w.hurt(20);
    assert(w.life.armor==32 && w.life.health==100);
    assert(w.life.absorbed() && !w.life.wounded() && !w.hitFlash);
    World loaded;
    assert(restoreProgress(loaded,checkpoint(w)) && loaded.life.armor==32);
    assert(!loaded.life.feedback && !loaded.life.absorbed());
    w.hurt(70,true);
    assert(w.life.health==62 && w.life.armor==0);
    assert(w.life.absorbed() && w.life.wounded());
    w.choice=1;
    interact(w);
    assert(w.life.health==82 && w.cash==7);
    assert(restoreProgress(loaded,checkpoint(w)) && loaded.life.health==82 && !loaded.life.armor);
    assert(restoreProgress(loaded,legacy) && loaded.life.health==100 && !loaded.life.armor);
    w.talk=Conversation::None;
    w.chapter=2;
    w.life={1,0,0};
    w.driving=true;
    w.car={{0,52},0,0};
    w.player=w.car;
    w.speed=10.f;
    hold(w,{},28);
    assert(w.life.health==100 && w.discharge>0 && !w.driving && w.life.grace>0);
    assert(!w.life.feedback && !w.hitFlash);
    assert(w.car.damage()>.45f && w.cash==0 && w.treatmentFee==7 && w.chapter==2);
    assert(w.at(clinic,6) && detail::terrainFree(w.player.pos,detail::footRadius));
    // An impact into the broad side dents the struck door. End panels stay
    // intact. A subsequent repair must clear all four damage channels.
    World side;
    side.driving=true; side.speed=9.7f;
    side.player=side.car={{-107,71},0,0};
    side.traffic[3]={{-107,75.4f},detail::pi*.5f,0};
    hold(side,{},19);
    const auto &other=side.traffic[3];
    assert(side.carImpact.kind==ImpactKind::Vehicle && side.car.frontDamage>.1f);
    assert(other.rightDamage>.1f && other.leftDamage==0 && other.frontDamage<.001f);
    assert(other.damage()>0);
    side.traffic[3].repair(); assert(!other.damage());
    // A moving car must not lose dents when it advances along a lane.
    World moving;
    auto &npc=moving.traffic[0];
    auto start=npc.pos;
    npc.frontDamage=.36f; npc.leftDamage=.19f; npc.rearDamage=.13f; npc.rightDamage=.05f;
    hold(moving,{},60);
    float travel=detail::distanceSq(start,npc.pos);
    assert(travel>8 && travel<24 && npc.frontDamage==.36f && npc.leftDamage==.19f &&
           npc.rightDamage==.05f && npc.rearDamage==.13f);
    moving.driving=true; moving.player=moving.car; moving.speed=4.f;
    hold(moving,{.down=true},2);
    assert(moving.stopLamp.glow==1.f);
    hold(moving,{},15);
    assert(!moving.stopLamp.glow);
    // Head-on meeting on a clear stretch of pavement. The passer-by
    // veers before contact, walks past and rejoins the original path.
    World pavement;
    pavement.player.pos={-38,39};
    float clearance=999;
    for(int i=0;i<420;++i) {
        pavement.step({},frame);
        clearance=std::min(clearance,detail::distanceSq(pavement.people[0].pos,pavement.player.pos));
    }
    assert(clearance>.82f*.82f && pavement.people[0].pos.x>-36 &&
           std::abs(pavement.people[0].pos.z-39)<.14f);
    // Repeatable finite bike jump across render cadences. Steering and
    // braking on an airborne frame cannot redirect the centre of mass.
    for (float dt:{frame,1.f/30.f,.1f,.2f}) {
        World bike;
        bike.bike.riding=true;
        bike.bike.frame=bike.player={{-110,60},0,0};
        bike.bike.speed=6;
        bike.step({.jump=true},dt);
        assert(bike.bike.hop.active() && !bike.bike.fast && bike.bike.hop.lift()>0);
        float start=bike.bike.hop.age;
        bike.step({.right=true,.brake=true,.jump=true},dt);
        assert(bike.bike.hop.age>start && bike.bike.speed==6 && bike.player.yaw==0);
        for(int i=0;i<90 && bike.bike.hop.active();++i) bike.step({},dt);
        assert(!bike.bike.hop.active() && bike.bike.hop.lift()==0 && bike.player.pos.z>63);
        assert(bike.bike.frame.pos.z==bike.player.pos.z && bike.bike.riding);
    }
}

int main() {
    testInjuryAndImpact();
    testBoarding();
    testStreetContinuity();
    testRoadsterAndSeal();
    testStereo();
    testIslandGrade();
    testMinibus();
    testCasebookAndJobs();
    testDistrictJobs();
    testTransitions();
    tide::World clock;
    clock.setTime(1439.9f);
    clock.step({}, .1f);
    assert(clock.minutes < .11f && clock.isNight() && clock.daylight() == 0);
    clock.setTime(360);
    assert(std::fabs(clock.daylight() - .5f) < .001f);
    clock.setTime(720);
    assert(clock.daylight() == 1);
    clock.setTime(1080);
    assert(std::fabs(clock.daylight() - .5f) < .001f);
    clock.talk = tide::Conversation::Cafe;
    clock.step({}, .1f);
    assert(clock.minutes == 1080);
    {
        tide::World w;
        tide::Input jump{};
        jump.jump = true;
        w.step(jump, .17f);
        hold(w, {}, 10);
        assert(w.lift > .7f);
        hold(w, {}, 30);
        assert(w.move == tide::Move::Walk && w.lift == 0);
        w.player = {{-5.9f, 30.5f}, 0, 0};
        w.step(jump, frame);
        hold(w, {}, 54);
        assert(w.move == tide::Move::Walk && w.player.pos.z > 32);
        w.player = {{-4, 27.5f}, 0, 0};
        interact(w);
        hold(w, {}, 42);
        assert(w.move == tide::Move::Sit);
        interact(w);
        assert(w.move == tide::Move::Rise && w.player.pos.z > 28.65f);
        hold(w, {}, 34);
        assert(w.move == tide::Move::Walk && w.player.pos.z < 28.1f);
        w.player = {{-8.78f, 62}, 1.57f, 0};
        interact(w);
        hold(w, {}, 55);
        assert(w.move == tide::Move::Swim);
        interact(w);
        hold(w, {}, 109);
        assert(w.move == tide::Move::Walk && w.player.pos.x < -8);
        w.driving = true;
        w.car.pos = tide::gates[0];
        w.player = w.car;
        interact(w);
        assert(w.gate == 1);
        int before = w.cash;
        for (int gate : {1, 2, 3, 0}) {
            w.car.pos = tide::gates[gate];
            w.player = w.car;
            w.step({}, frame);
        }
        assert(w.wins == 1 && w.gate == -1 && w.cash == before + 90);
        w.car = {{-16, -133}, tide::detail::pi, 0};
        w.speed = 11;
        hold(w, {}, 18);
        assert(w.car.frontDamage > .5f);
        w.car.pos = tide::garage;
        w.player = w.car;
        interact(w);
        assert(w.car.frontDamage == 0 && w.cash == before + 78);
    }
    testWalkInShops();
    testCargo();
    testRadio();
    testStreetPlay();
    testBumperContact();
    testDriving();
    testSteeringGeometry();
    testDelivery();
    testBoundaries();
    testWalkingAnimation();
    testSceneInteraction();
    testCollisionResponse();
    testTrafficYield();
    testHeadlights();
    testAmbientLife();
    std::puts("Tideport simulation tests passed");
}
