#include "../progress.hpp"
#include "../sound_events.hpp"
#include <cassert>
#include <cstdio>
using namespace tide::shift;
using tide::lastChapter;
using tide::World;

static void validateCheckpoint(const World &before) {
    World w;
    auto bytes = tide::checkpoint(before);
    assert(tide::restoreProgress(w, bytes));
    assert(w.story.node == before.story.node && w.story.flags == before.story.flags);
    assert(w.story.showing == before.story.showing);
    assert(w.ending == before.ending && w.chapter == before.chapter);
    assert(tide::checkpoint(w) == bytes);
}
static void route(int script, int ending) {
    World w;
    w.chapter = lastChapter;
    w.ending = ending;
    int guard = 0, last = 0, lower = 0;
    while (w.story.node != Free) {
        auto &n = w.story;
        if (++guard > 110) {
            std::fprintf(stderr, "Loop at %d\n", int(n.node));
            assert(false);
        }
        validateCheckpoint(w);
        if (!n.showing) {
            assert(n.beat().travel && w.nightRoute());
            if (w.driving && !w.coachTrip()) {
                w.step({.action=true}, .02f);
                assert(!w.driving);
            }
            if (w.crossingNeeded()) {
                w.player.pos=w.berth();
                w.step({.action=true},.02f);
                assert(w.sailing);
                for (int tick=0;tick<500 && w.sailing;++tick)
                    w.step({},.02f);
                assert(!w.sailing && !w.crossingNeeded());
            }
            w.player.pos = w.objective();
            if (w.coachTrip()) {
                assert(w.ridingCoach());
                w.car.pos=w.player.pos;
            }
            if (n.node == Escort)
                w.follower.pos = w.player.pos;
            tide::Input action{};
            action.action = true;
            w.step(action, .02f);
            assert(n.showing && w.talk == tide::Conversation::None);
        }
        if (n.node == Below || n.node == Return)
            ++lower;
        if (n.node == Fare || n.node == Rope || n.node == Van)
            last = int(n.node);
        Node prev = n.node;
        int choices = n.choices();
        if (prev == Read) {
            w.nightTick(.1f, true, true, 0);
            assert(n.node == Read && !n.picking && !n.has(Signed));
            w.nightTick(2.f, false, false, 0);
        }
        w.nightTick(.04f, false, true, 0);
        if (choices) {
            assert(n.node == prev && n.picking && n.line == n.beat().last);
            validateCheckpoint(w);
            w.nightTick(.04f, false, true, 0);
            assert(n.node == prev && n.picking && n.line == n.beat().last);
            int selection = 0;
            switch (n.node) {
            case Twin:
            case Table:
            case Call:
            case Tape:
            case Fish:
            case Knock:
            case Upper: selection = script & 1; break;
            case Launch: selection = script == 2 ? 2 : 1; break;
            case Promise: selection = script >= 2 ? 2 : script; break;
            case Read: selection = 1; break;
            case Number: selection = script == 3; break;
            default: break;
            }
            assert(selection < choices);
            w.nightTick(.04f, false, false, selection);
            w.nightTick(.04f, true, false, 0);
        }
    }
    assert(lower == 1 && w.story.saved() == 6);
    assert(w.story.has(HelpWing) == !(script & 1));
    assert(w.story.has(Waited) == !(script & 1));
    assert(w.story.has(Stayed) == bool(script & 1));
    assert(w.story.has(Signed) == (script >= 2));
    assert(w.story.has(Retracted) == (script == 2));
    assert(w.story.has(Shortcut) == (script == 2));
    assert(w.story.has(Tug) == (script != 2));
    assert((script == 0 || script == 2) ? last == Fare : script == 1 ? last == Rope : last == Van);
    assert(w.repairPrice() == (ending == 1 ? 0 : 12) && w.coOp() == (ending == 2));
    for (int i = Toy; i < sideEnd; ++i) {
        w.player.pos = {beats[i].x, beats[i].z};
        assert(w.streetScene() == i);
        tide::Input a{};
        a.action = true;
        w.step(a, .02f);
        assert(w.story.showing && w.story.node == i);
        w.nightTick(.02f, false, true, 0);
        assert(w.story.node == Free && w.streetScene() < 0);
        validateCheckpoint(w);
    }
}
// Play through the actual timings. The skip path alone cannot catch a missing
// second rescue, a cut to the wrong actor, or an unreachable hand-off.
static void playRescue(bool stay) {
    Night n;
    n.enter(Phone, true);
    assert(n.weather() == 3 && n.sheltered());
    n.enter(Upper);
    assert(n.saved() == 0 && !n.sheltered());
    n.enter(Upper, true);
    auto firstMessage = n.insert().zh;
    n.tick(Night::knocks - .016f, false, false, 0, false);
    assert(firstMessage == n.insert().zh);
    n.tick(.032f, false, false, 0, false);
    assert(firstMessage != n.insert().zh);
    n.tick(3, false, false, 0, false);
    assert(n.picking && n.saved() == 4 && !n.sheltered());
    n.tick(.016f, true, false, stay ? 1 : 0, false);
    if (!stay) {
        assert(n.node == Ashore && n.saved() == 4);
        n.enter(Ashore, true);
        for (int k = 0; k < 5 && n.node == Ashore; ++k)
            n.tick(.1f, true, false, 0, false);
    }
    const Node route = stay ? Below : Return;
    assert(n.node == route && n.has(Stayed) == stay);
    n.enter(route, true);
    bool first = false, second = false, keiSpoke = false;
    for (int frame = 0; frame < 3000 && n.node == route; ++frame) {
        assert(n.showing && n.saved() == 4);
        if (n.firstLift())
            first = true;
        if (n.cue().who == rKei) {
            assert(n.withKei() && first);
            keiSpoke = true;
        }
        if (n.secondLift()) {
            assert(n.withKei() && keiSpoke);
            second = true;
        }
        n.tick(1.f / 30, false, false, 0, false);
    }
    assert(first && second && n.node == Stretcher && n.saved() == 6);
}
// Play every departure with and without the preceding blackout. A
// checkpoint in the boat must not grant a van, pay a side quest or let
// somebody who caught the earlier launch reappear as our pilot.
static void departure(int ending, bool waited, int choice) {
    World w;
    w.chapter = lastChapter;
    w.ending = ending;
    auto &n = w.story;
    n.flags = Signed;
    if (waited)
        n.flags |= Waited;
    n.enter(Launch, true);
    int cash = w.cash;
    assert(n.choices() == (waited ? 3 : 2));
    w.nightTick(6, false, false, 0);
    assert(n.picking);
    w.nightTick(.02f, true, false, choice);
    if (ending == 2) {
        assert(n.node == Lamp && !w.pierLights);
        n.enter(Lamp, true);
        w.nightTick(6, false, false, 0);
        assert(w.pierLights && !n.showing);
        // The operator has to return from the gantry to the actual launch.
        w.player.pos = tide::pierLightSwitch;
        assert(!w.nightNear());
        w.player.pos = w.nightGoal();
        assert(w.nightNear());
        tide::Input board{};
        board.action = true;
        w.step(board, .02f);
    }
    assert(n.node == HaiRun + choice && n.underway() && n.showing);
    assert(!n.saved() && !n.sheltered() && n.weather() == 3);
    assert(n.has(Tug) == (choice == 1) && n.has(Shortcut) == (choice == 2));
    assert(n.cue().who == (choice == 0 ? rHai : choice == 1 ? rKam : rCheung));
    validateCheckpoint(w);
    World replay;
    assert(tide::restoreProgress(replay, tide::checkpoint(w)));
    assert(replay.model != tide::CarType::Van);
    for (int i = 0; i < 3; i++) {
        assert(n.showing && n.line == n.beat().first + i);
        w.nightTick(n.duration() + .007f, false, false, 0);
    }
    assert(n.node == Upper && !n.showing && !n.saved());
    assert(w.cash == cash && (n.flags >> 18) == 0);
    replay.nightTick(.01f, false, true, 0);
    assert(replay.story.node == Upper && replay.story.flags == n.flags);
}
static void timedCues() {
    World w;
    auto &n = w.story;
    tide::SoundEvents sound;
    int pickup = 0;
    n.enter(Phone, true);
    auto sample = [&]() {
        sound.update(w, false, false, [&](tide::Cue cue, int track, int, bool) {
            if (cue == tide::Key && track == 3)
                ++pickup;
        });
    };
    sample();
    n.time = n.duration() * .33f;
    sample();
    assert(!pickup);
    n.time = n.duration() * .36f;
    sample();
    sample();
    assert(pickup == 1);
    n.enter(Visit, true);
    sample();
    assert(pickup == 1);
}
int main() {
    for (int ending : {1, 2})
        for (bool waited : {false, true})
            for (int choice = 0; choice < (waited ? 3 : 2); ++choice)
                departure(ending, waited, choice);
    timedCues();
    Night timed;
    timed.enter(Meals, true);
    timed.time = timed.duration() - .01f;
    timed.tick(.04f, false, false, 0, false);
    assert(timed.line == q03_01 && std::abs(timed.time - .03f) < .0001f);
    timed.tick(.04f, true, false, 0, false);
    assert(timed.line == q03_02 && timed.time == 0);
    playRescue(false);
    playRescue(true);
    for (int i = 0; i < Count; ++i) {
        auto &b = beats[i];
        if (!b.travel)
            continue;
        const tide::Vec at{b.x, b.z};
        auto r = tide::detail::footRadius;
        bool valid = tide::detail::terrainFree(at, r);
        for (const auto &crate : tide::detail::looseCargo)
            valid &= !tide::detail::hitsRect(at, r*r, crate);
        if (!valid)
            std::fprintf(stderr, "Unreachable %d\n", i);
        assert(valid);
    }
    for (int s = 0; s < 4; s++)
        for (int e = 1; e <= 2; e++)
            route(s, e);
    for (auto node : {Below, Return})
        assert(beats[node].x == beats[Upper].x && beats[node].z == beats[Upper].z);
    for (auto node : {HaiRun, KamRun, CheungRun})
        assert(beats[node].x == beats[Launch].x && beats[node].z == beats[Launch].z);
    assert(tide::floorHeight({beats[Roof].x, beats[Roof].z}) == tide::lofts[0].rise);
    Night n;
    n.enter(Read, true);
    n.time = 4;
    n.tick(.03f, true, false, 0, false);
    n.tick(.03f, true, false, 0, false);
    assert(n.node == Promise && n.showing && !n.has(Signed));
    World w;
    w.chapter = lastChapter;
    w.ending = 1;
    w.story.enter(Shift, true);
    // Let the opening animation advance without any controller input.
    for (int i = 0; i < 650 && w.story.showing; i++)
        w.step({}, .025f);
    assert(w.story.node == Horn && !w.story.showing);
    assert(w.model == tide::CarType::Shuttle);
    w.driving=false;
    w.story.enter(Escort);
    w.player.pos = w.objective();
    for (int i = 0; i < 800 && w.waiting(); ++i)
        w.step({}, .025f);
    assert(!w.waiting());
    std::puts("Night routes, confirmations, 6 side scenes and checkpoints passed");
}
