#include "../progress.hpp"

#include <cassert>
#include <cstdio>

namespace {
using namespace tide;

constexpr float tick = 1.f / 60.f;

void walkToward(World &world, float yaw, int frames) {
    Input input{};
    input.up = true;
    input.bearing = yaw;
    input.strength = 1.f;
    for (int i = 0; i < frames; ++i)
        world.step(input, tick);
}

void press(World &world, bool Input::*button, float dt) {
    Input input{};
    input.*button = true;
    world.step(input, dt);
}

void settle(World &world, float dt) {
    for (int i = 0; i < 600 && world.move != Move::Walk; ++i)
        world.step({}, dt);
    assert(world.move == Move::Walk);
}

void vault(Vec start, float heading, float dt) {
    World world;
    world.player = {start, heading, 0};
    walkToward(world, heading, 40);
    const Vec before = world.player.pos;
    assert(world.canVault());
    press(world, &Input::jump, dt);
    assert(world.move == Move::Vault);
    float peak = 0;
    for (int i = 0; i < 120 && world.move == Move::Vault; ++i) {
        peak = std::max(peak, world.lift);
        world.step({}, dt);
    }
    const Vec after = world.player.pos;
    assert(world.move == Move::Walk && world.lift == 0 && peak > 1.f);
    assert(detail::distanceSq(before, after) > 1.f && detail::terrainFree(after, detail::footRadius));

    world.player.yaw = detail::wrapAngle(heading + detail::pi);
    assert(world.canVault());
    press(world, &Input::jump, dt);
    settle(world, dt);
    assert(detail::distanceSq(world.player.pos, before) < .15f);
}

void blockedVault(float dt) {
    World world;
    world.player = {{-5.f, 30.5f}, 0, 0};
    world.car.pos = {-5.f, 33.1f};
    assert(!world.canVault());
    press(world, &Input::jump, dt);
    assert(world.move == Move::Jump);
    walkToward(world, 0, 40);
    assert(world.player.pos.z < detail::lowWall.z0 - detail::footRadius + .02f);

    World building;
    building.player = {{-67.5f, 47.f}, detail::pi, 0};
    press(building, &Input::jump, dt);
    assert(building.move == Move::Jump);
    walkToward(building, detail::pi, 60);
    assert(building.player.pos.z > roofLadders[0].wall.z + detail::footRadius - .01f);
    assert(building.roofSupport() < 0);
}

void checkClimb(World &world, int id, bool down, float dt) {
    const auto &ladder = roofLadders[id];
    const float start = bodyHeight(world.player.pos) + world.lift;
    press(world, &Input::action, dt);
    assert(world.move == Move::RoofLadder && world.roofLadderActive() == id);
    assert(world.roofDescending() == down);
    float previous = start;
    for (int i = 0; i < 600 && world.move == Move::RoofLadder; ++i) {
        const float height = bodyHeight(world.player.pos) + world.lift;
        assert(std::abs(height - previous) < 3.5f * dt + .02f);
        previous = height;
        // The mantle must clear the roof before the body crosses the wall plane.
        if (world.player.pos.z < ladder.wall.z)
            assert(height >= ladder.deckHeight - .02f);
        world.step({}, dt);
    }
    assert(world.move == Move::Walk);
    assert(world.roofSupport() == (down ? -1 : id));
    const auto dest = down ? ladder.bottom() : ladder.top();
    assert(detail::distanceSq(world.player.pos, dest) < .0001f);
    const float finish = down ? bodyHeight(dest) : ladder.deckHeight;
    assert(std::abs(bodyHeight(dest) + world.lift - finish) < .001f);
    assert(std::abs(finish - previous) < 3.5f * dt + .02f);
}

void roofRoute(int id, float dt) {
    const auto &ladder = roofLadders[id];
    World world;
    world.player = {{ladder.wall.x, ladder.bottom().z + 1.52f}, ladder.yaw, 0};
    walkToward(world, ladder.yaw, 25);
    world.player.yaw = 0;
    assert(world.roofLadderHint() < 0);
    world.player.yaw = ladder.yaw;
    assert(world.roofLadderHint() == id);
    const Progress atStreet = checkpoint(world);

    checkClimb(world, id, false, dt);
    assert(checkpoint(world) == atStreet);
    World supplies=world;
    supplies.life.health=35;
    supplies.player.pos=ladder.supply();
    supplies.step({},tick);
    assert(supplies.supplyTime[id]>119.f && supplies.pickups==1);
    assert(id ? supplies.life.armor==50 : supplies.life.health==80);
    supplies.step({},tick);
    assert(supplies.pickups==1);
    assert(!world.samePlace(world.player.pos, 2.f) && world.nearestDoor() == -2);

    walkToward(world, ladder.yaw, 30);
    assert(world.player.pos.z < ladder.top().z - 1.2f);
    assert(std::abs(bodyHeight(world.player.pos) + world.lift - ladder.deckHeight) < .001f);
    press(world, &Input::jump, dt);
    settle(world, dt);
    assert(world.roofSupport() == id && world.lift > 3.f);
    walkToward(world, 0, 30);
    assert(world.roofLadderHint() == id);

    World restored = world;
    assert(restoreProgress(restored, checkpoint(world)));
    assert(restored.move == Move::Walk && restored.roofSupport() < 0 && restored.lift == 0);
    assert(detail::terrainFree(restored.player.pos, detail::footRadius));

    checkClimb(world, id, true, dt);
    walkToward(world, 0, 20);
    assert(world.player.pos.z > ladder.bottom().z + .8f);
    assert(world.lift == 0 && world.move == Move::Walk);
}

void roofObstacles() {
    const auto &ladder = roofLadders[0];
    World world;
    world.player = {ladder.bottom(), ladder.yaw, 0};
    checkClimb(world, 0, false, tick);

    world.car.pos = ladder.bottom();
    assert(world.roofLadderHint() < 0);
    press(world, &Input::action, tick);
    assert(world.move == Move::Walk && world.roofSupport() == 0);
    world.car.pos = World{}.car.pos;

    walkToward(world, detail::pi, 92);
    walkToward(world, -detail::pi / 2, 48);
    assert(world.roofSupport() == 0 && world.move == Move::Walk);
    assert(world.player.pos.x > ladder.obstacle.x1 + detail::footRadius - .01f);
}

void roofLookouts() {
    World world;
    world.shifts = 24;
    const int cash = world.cash;
    for (int id = 0; id < int(std::size(roofLadders)); ++id) {
        const auto &ladder = roofLadders[id];
        world.player = {ladder.lookout(), 0.f, 0};
        assert(!world.roofLookoutHere());
        world.player = {ladder.bottom(), ladder.yaw, 0};
        checkClimb(world, id, false, tick);

        // Steer across and along the deck using the normal walking input.
        const Vec mark = ladder.lookout();
        walkToward(world, detail::pi / 2, int((mark.x - world.player.pos.x) / (2.8f * tick)));
        walkToward(world, detail::pi, int((world.player.pos.z - mark.z) / (2.8f * tick)));
        assert(world.roofLookoutHere());
        press(world, &Input::action, tick);
        assert(!world.roofLookoutHere());
        const int paid = cash + 15 * (id + 1);
        press(world, &Input::action, tick);
        assert(world.cash == paid && world.roofLookouts == (2u << id) - 1);

        World restored;
        assert(restoreProgress(restored, checkpoint(world)));
        assert(restored.shifts == 24 && restored.cash == paid && restored.roofLookouts == world.roofLookouts);
        assert(restored.roofSupport() < 0);
        world = restored;
    }
}

void roundedCorner() {
    constexpr detail::Bounds fixture{-21.52f, 20.99f, -20.87f, 22.41f};
    const Vec normal = harbour3d::circleCornerNormal({-20.72f, 20.69f}, fixture);
    const Vec slide = harbour3d::slideVector({0, .08f}, normal);
    assert(slide.x > 0 && slide.z > 0 && slide.z < .08f);
    assert(std::abs(slide.x * normal.x + slide.z * normal.z) < .0001f);

    World world;
    world.player = {{-20.72f, 20.68f}, 0.f, 0};
    for (int i = 0; i < 64; ++i) {
        walkToward(world, 0.f, 1);
        assert(detail::terrainFree(world.player.pos, detail::footRadius));
    }
    assert(world.player.pos.z > fixture.z1 && world.player.pos.x > fixture.x1);
}

void roofEdge() {
    World world;
    world.player = {roofLadders[0].bottom(), detail::pi, 0};
    checkClimb(world, 0, false, tick);
    walkToward(world, -detail::pi / 2, 110);
    assert(world.move == Move::RoofDrop && world.lift > 0);
    settle(world, tick);
    assert(world.roofSupport() < 0 && world.lift == 0);
    assert(world.life.health<100 && world.life.health>70);
    assert(world.player.pos.x < roofLadders[0].deck.x0 - detail::footRadius);
    assert(detail::terrainFree(world.player.pos, detail::footRadius));
}
} // namespace

int main() {
    for (float dt : {tick, 1.f / 30.f, .1f, .2f}) {
        vault({-5.7f, 29.6f}, 0, dt);
        vault({-21.2f, -95.4f}, -detail::pi / 2, dt);
        blockedVault(dt);
        roofRoute(0, dt);
        roofRoute(1, dt);
    }
    roofObstacles();
    roofLookouts();
    roofEdge();
    roundedCorner();
    std::puts("traversal tests passed");
}
