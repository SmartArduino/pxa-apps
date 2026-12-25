#pragma once
#include "story.hpp"
namespace tide {
enum Cue {
    Idle,
    Drive,
    Rev,
    Step,
    Heel,
    Land,
    Door,
    Swing,
    Punch,
    Crash,
    Crate,
    Splash,
    Stroke,
    Brake,
    Fare,
    Key,
    Blast,
    Glass,
    Fire,
    Siren,
    Rung,
    Jump,
    Ratchet,
    Horn,
    Pickup,
    Record,
    Fail,
    Quay,
    Avenue,
    Gravel,
    Chime,
    Fizz,
    Count,
    Silence
};
inline constexpr const char *sounds[] = {
    "idle",   "drive",  "rev",   "step",   "heel",   "land",   "door",    "swing",
    "punch",  "crash",  "crate", "splash", "stroke", "brake",  "fare",    "key",
    "blast",  "glass",  "fire",  "siren",  "rung",   "jump",   "ratchet", "horn",
    "pickup", "record", "fail",  "quay",   "avenue", "gravel", "chime",   "fizz"};
static_assert(sizeof(sounds) / sizeof(*sounds) == Count);
// Cue on a crossed time interval, independent of frame rate. A skipped
// entrance emits neither a late door slam nor an out-of-place landing.
template <class F> void filmSounds(const Film &film, float dt, F play) {
    auto at = [&](float mark, Cue sound, int volume) {
        if (film.time < mark && film.time + dt >= mark)
            play(sound, 1, volume, false);
    };
    if (film.arriving()) {
        at(-2.31f, Heel, -30);
        at(-1.82f, Step, -31);
        at(-1.34f, Heel, -30);
        at(-.85f, Step, -32);
    } else if (film.restoring()) {
        at(-1.57f, Gravel, -28);
        at(-.595f, Key, -17);
    } else if (film.prologue()) {
        at(-3.19f, Heel, -32);
        at(-2.68f, Step, -31);
        at(-2.17f, Heel, -30);
        at(-1.66f, Step, -30);
        at(-1.15f, Heel, -30);
        at(-.64f, Step, -31);
    } else if (film.line == sceneId::Tune)
        at(.49f, Key, -25);
}
// Match the quieter first two cassette masters. Leave room for the horn,
// braking and impacts, and keep the motor audible when the radio is off.
struct CarMix {
    static constexpr int radio(int station) { return station < 2 ? -4 : -7; }
    static constexpr int engine(Cue cue, bool music) {
        return !music ? -16 : cue==Idle ? -22 : cue==Drive ? -21 : -20;
    }
};
struct SoundEvents {
    unsigned impact = 0, hits = 0, punches = 0, broken = 0;
    int cash = 38, gate = -1;
    bool airborne = false;
    bool driving = false, step = false, stroke = false, braking = false;
    Move move = Move::Walk;
    Cue motor = Silence, ambient = Silence;
    float priorDwell = 0;
    unsigned blasts = 0, glass = 0, repairs = 0, pickups = 0;
    int found = 0, rung = -1, job = 0, calledStop = -1;
    bool horn = false, nearTram = false, boosted = false;
    int station = 0;
    Conversation dialogue = Conversation::None;
    int shot = -1;
    float storyTime = -1;
    template <class F> void update(const World &w, bool stop, bool brake, F play) {
        const auto &n = w.story;
        const int current = n.showing && !n.picking ? (int(n.node) << 8) | n.line : -1;
        if (current != shot)
            storyTime = -1;
        if (!stop && current >= 0) {
            auto at = [&](float mark, Cue cue, int db) {
                if (storyTime < mark && n.time >= mark)
                    play(cue, 3, db, false);
            };
            if (n.line == shift::q01_02) {
                at(.41f*n.duration(), Ratchet, -23);
                at(.61f*n.duration(), Ratchet, -23);
            } else if (n.line == shift::q01_03 || n.line == shift::q14_03) {
                at(.96f*n.duration(), Door, -18);
            } else if (n.node == shift::Phone && !n.line) {
                at(.34f * n.duration(), Key, -20);
                at(.78f * n.duration(), Heel, -26);
            } else if (n.line == shift::q10_09) {
                at(.62f * n.duration(), Heel, -25);
                at(.84f * n.duration(), Heel, -26);
            } else if (n.line == shift::qI2_01 || n.line == shift::qI2_07 ||
                       n.line == shift::qS5_02) {
                at(.025f, Key, -21);
            } else if (n.underway()) {
                if (n.line == n.beat().first)
                    at(.24f, Splash, -23);
                if (n.line == n.beat().last)
                    at(.62f, Stroke, -25);
            } else if (n.node == shift::Knock || n.node == shift::Upper) {
                float first = n.node == shift::Upper ? shift::Night::knocks : .1f;
                for (int i = 0; i < 3; i++)
                    at(first + shift::Night::knockInterval * i, Rung, -15);
            } else if (n.node == shift::Cabin || n.node == shift::Light) {
                at(.25f, Ratchet, -17);
                at(1.67f, Door, -19);
                at(2.62f, Heel, -23);
                at(3.38f, Key, -23);
                at(4.08f, Heel, -24);
                at(4.77f, Heel, -24);
            } else if (n.firstLift() || n.secondLift()) {
                if (n.firstLift()) {
                    at(.15f, Ratchet, -17);
                    at(.95f, Door, -19);
                }
                float start = n.firstLift() ? 1.12f : .39f;
                at(start + .23f * (3.69f - start), Rung, -19);
                at(start + .49f * (3.69f - start), Rung, -20);
                at(start + .75f * (3.69f - start), Land, -20);
            } else if (n.line == shift::q12_04a || n.line == shift::q12_09) {
                at(1.10f, Heel, -22);
                at(2.11f, Heel, -23);
            } else if (n.line == shift::q03_01) {
                at(.67f, Door, -19);
                at(2.14f, Heel, -23);
                at(2.67f, Heel, -24);
                at(3.17f, Heel, -23);
            } else if (n.line == shift::q03_02) {
                at(.49f * n.duration(), Key, -27);
            } else if (n.line == shift::q13_03) {
                at(.29f * n.duration(), Heel, -22);
            } else if (n.node == shift::Stretcher && !n.line) {
                at(1.88f, Ratchet, -26);
            } else if (n.line == shift::q01_08)
                at(.06f, Drive, -17);
            else if (n.line == shift::qE1_07) {
                at(.16f, Door, -17);
                at(1.25f, Heel, -23);
            } else if (n.line == shift::qC0_01)
                at(.18f, Key, -16);
            else if (n.line == shift::qC1_03)
                at(1.05f, Chime, -18);
        }
        shot = current;
        storyTime = n.time;
        float speed = std::abs(w.speed);
        Cue next = !stop && (w.sailing || (n.showing && n.underway())) ? Drive : !w.driving || stop || w.story.showing || w.talk != Conversation::None ? Silence
                   : speed < 1.45f                                                       ? Idle
                   : speed < 8.f                                                         ? Drive
                                                                                         : Rev;
        if (next != motor) {
            play(next, 0, -16, true);
            motor = next;
        }
        Cue loop = stop || w.talk != Conversation::None    ? Silence
                   : w.car.fire > 0 && w.at(w.car.pos, 18) ? Fire
                   : w.getaway > 0                         ? Siren
                   : detail::sheltered(w.player.pos)            ? Silence
                   : w.player.pos.z > 40                   ? Quay
                                                           : Avenue;
        if (!stop && n.showing)
            loop = n.sheltered() ? Silence
                   : n.beat().set == shift::Quay || n.beat().set == shift::Boat ||
                           n.beat().set == shift::Deck
                       ? Quay
                       : Avenue;
        if (loop != ambient) {
            play(loop, 5, loop == Fire ? -13 : loop == Siren ? -20 : loop == Quay ? -24 : -31, true);
            ambient = loop;
        }
        bool foot = std::sin(w.player.gait) > 0, water = std::cos(w.player.gait) > 0;
        if (!stop) {
            if (driving != w.driving)
                play(Door, 1, -8, false);
            if (w.driving && brake && speed > 4.2f && !braking)
                play(Brake, 4, -15, false);
            if (w.move == Move::Walk && !w.driving && !w.bike.riding && w.talk == Conversation::None &&
                w.player.stride > .3f && step != foot && move == Move::Walk) {
                int gain = w.player.stride > 1.12f ? -23 : w.trail.phase == World::Sneak ? -33 : -28;
                play(w.onDirt() ? Gravel : (foot ? Step : Heel), 1, gain, false);
            }
            if (w.move == Move::Walk &&
                (move == Move::Jump || move == Move::Vault || move == Move::Ladder))
                play(Land, 1, -18, false);
            if (w.move == Move::Swim) {
                if (move != Move::Swim)
                    play(Splash, 2, -8, false);
                else if (water != stroke && w.stroking > .3f)
                    play(Stroke, 1, -14, false);
            }
            if (w.punches > punches)
                play(Swing, 1, -13, false);
            if (w.hits > hits)
                play(Punch, 2, -6, false);
            if ((w.broken & ~broken) != 0)
                play(Crate, 2, -7, false);
            if (w.carImpact.sequence > impact && w.carImpact.strength > .16f)
                play(w.carImpact.kind == ImpactKind::Pedestrian ? Punch : Crash, 2, -7, false);
            if (w.driving && station != w.station)
                play(Key, 4, -19, false);
            if (w.rush > 0 && !boosted)
                play(Fizz, 4, -15, false);
            if (w.repairs != repairs)
                play(Ratchet, 3, -11, false);
            else if (w.found != found)
                play(Record, 3, -10, false);
            else if (w.pickups != pickups)
                play(Pickup, 3, -12, false);
            else if (job && !w.job && w.payout <= 0)
                play(Fail, 3, -12, false);
            else if (w.cash != cash || (gate >= 0 && gate != w.gate && w.gate >= 0))
                play(Fare, 3, -13, false);
            else if (w.talk != dialogue)
                play(Key, 3, -14, false);
        }
        if (!stop) {
            int now = w.move == Move::Ladder && w.phase > .20f && w.phase < .77f
                          ? int((w.phase - .2f) * 8.2f)
                          : -1;
            if (now >= 0 && now != rung)
                play(Rung, 1, -13, false);
            rung = now;
            if (w.bike.riding && airborne!=w.bike.hop.active())
                play(airborne ? Land : Jump,1,airborne ? -15 : -19,false);
            if ((w.move == Move::Jump || w.move == Move::Vault) && move == Move::Walk)
                play(Jump, 1, -12, false);
            if (glass != w.glassHits)
                play(Glass, 4, -8, false);
            if (w.horn > 0 && !horn)
                play(w.bike.riding ? Chime : Horn, 4, w.bike.riding ? -17 : -11, false);
            if (blasts != w.explosions)
                play(Blast, 2, -5, false);
        }
        // One request bell per stop, even if the driver backs up or pauses.
        if (w.job != Minibus)
            calledStop = -1;
        else if (!stop && calledStop != w.leg && w.approachingStop()) {
            calledStop = w.leg;
            play(Chime, 4, -16, false);
        }
        bool passing = w.at({-1.15f, 35.8f}, nearTram ? 14.f : 10.f);
        if (passing && !nearTram && !stop && w.job != Minibus && w.talk == Conversation::None &&
            w.rush <= 0)
            play(Chime, 4, w.driving ? -26 : -21, false);
        if (w.dwell > 0) {
            float close = (w.droppingOff() ? .715f : .96f) * dwellTime;
            float latch = (w.droppingOff() ? .045f : .275f) * dwellTime;
            if (priorDwell < latch && w.dwell >= latch)
                play(Key, 1, -22, false);
            if (priorDwell < close && w.dwell >= close)
                play(Door, 1, -16, false);
        }
        priorDwell = w.dwell;
        nearTram = passing;
        boosted = w.rush > 0;
        station = w.station;
        horn = w.horn > 0;
        blasts = w.explosions;
        glass = w.glassHits;
        repairs = w.repairs;
        pickups = w.pickups;
        found = w.found;
        job = w.job;
        airborne=w.bike.hop.active();
        step = foot;
        stroke = water;
        braking = brake;
        hits = w.hits;
        cash = w.cash;
        gate = w.gate;
        driving = w.driving;
        move = w.move;
        punches = w.punches;
        broken = w.broken;
        impact = w.carImpact.sequence;
        dialogue = w.talk;
    }
};
} // namespace tide
