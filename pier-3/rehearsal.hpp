#pragma once
#include "story.hpp"
#include "journal.hpp"

namespace tide::rehearsal {
using namespace shift;
using Text = std::u32string_view;
// Values below Count are real script beats. Keep synthetic entries outside
// the on-disk node space, including playable crossings and the opening acts.
enum Entry : int { FourBack = Count, SixBack, TwoBack, BoardWalk, First = 100 };
struct Page {
    Text zh, en;
    int items[6];
};
inline constexpr Page pages[] = {
    {U"常用片段", U"Quick picks", {First, Shift, Launch, HaiRun, Upper, FourBack}},
    {U"末班船", U"Last ferry", {First, First + 1, First + 2, First + 3, First + 4, First + 5}},
    {U"三号码头", U"Pier 03", {First + 6, First + 7, First + 8, First + 9, First + 10, First + 11}},
    {U"夜班交接", U"Night shift", {Key, Shift, Horn, Twin, Wing, Follow}},
    {U"街坊饭单", U"Neighbours", {Daughter, Meals, Table, WalkKin, Escort, Umbrella}},
    {U"追查尾灯", U"Tail light", {Egg, Tail, Serial, Offer, Call, Pay}},
    {U"签字之前", U"Statement", {Record, Tow, Match, Promise, Read, Closing}},
    {U"三条线索", U"Three leads", {Visit, Accounts, Tape, Correct, Broadcast, Fish}},
    {U"码头夜雨", U"Rain at sea", {Dinner, Stools, Radio, Knock, Light, Cabin}},
    {U"出海准备", U"Departure", {Receipt, Phone, Crew, Launch, Lamp, HaiRun}},
    {U"浮仓救援", U"Offshore", {KamRun, CheungRun, BoardWalk, Upper, Below, Return}},
    {U"送人上岸", U"Landings", {FourBack, Ashore, SixBack, TwoBack, Stretcher, Brothers}},
    {U"夜班人手", U"The rota", {Slippers, Debt, Meeting, Admit, Number, Amend}},
    {U"不同结局", U"Endings", {Last, Fare, Rope, Van, Soup, Order}},
    {U"街坊故事", U"Side stories", {Toy, Seal, Wedding, Roof, shift::Vinyl, Sorry}},
};
inline constexpr int rows = 6, pageCount = std::size(pages), count = rows * pageCount;
constexpr int entry(int i) {
    return pages[i / rows].items[i % rows];
}
constexpr int pageStep(int i, int dir) {
    return (i + count + rows * dir) % count;
}
inline Text title(int id, bool en) {
    switch (id) {
    case HaiRun:
        return en ? U"Hai / signal" : U"海叔出海 挥衣";
    case KamRun:
        return en ? U"Kam / towline" : U"琴姐出海 拖缆";
    case CheungRun:
        return en ? U"Cheung / piles" : U"祥叔出海 木桩";
    case FourBack:
        return en ? U"Return with four" : U"四人返航";
    case TwoBack:
        return en ? U"Return with two" : U"两人返航";
    case SixBack:
        return en ? U"Return with six" : U"六人返航";
    case BoardWalk:
        return en ? U"Walk the ramp" : U"登浮仓看求救";
    case First + 5:
        return en ? U"Relight the pier" : U"点亮引航灯";
    case First + 8:
        return en ? U"Hai's account" : U"海叔的解释";
    case First + 10:
        return en ? U"Pier contract" : U"码头交单";
    case First + 11:
        return en ? U"Market contract" : U"冷库交单";
    default:
        if (id >= First)
            return caseNote(id - First, 0, en).task;
        return en ? beats[id].en : beats[id].zh;
    }
}
inline void begin(World &w, Film &film, int id) {
    const bool mandarin = w.mandarin;
    w = World{};
    w.mandarin = mandarin;
    film = {};
    if (id >= First) {
        using C = Conversation;
        constexpr C opening[] = {C::Cafe,      C::Foreman,  C::Tape,     C::Shop,
                                 C::Frequency, C::Restored, C::Ledger,   C::Meter,
                                 C::Foreman,   C::Decision, C::Handover, C::Handover};
        int index = id - First;
        w.chapter = index == 5 ? 6 : std::min(10, index);
        w.ending = index >= 10 ? index - 9 : 0;
        w.tokens = index >= 5 ? 3 : index >= 3 ? 1 : 0;
        w.hasFuse = index == 4;
        w.pierLights = index >= 5;
        w.talk = opening[index];
        w.player.pos = index == 5 ? pierLightSwitch : index == 8 ? cast[1].pos : w.chapterGoal();
        if (w.talk == C::Cafe || w.talk == C::Foreman || w.talk == C::Shop || w.talk == C::Decision ||
            index == 10) {
            auto contact = cast[w.talk == C::Shop ? 2 : w.talk == C::Foreman || index == 10 ? 1 : 0];
            w.player.pos = detail::offset(contact.pos, contact.yaw, 1.18f);
            w.player.yaw = contact.yaw + detail::pi;
        }
        film.start(w);
        return;
    }
    w.chapter = lastChapter;
    w.ending = id == Lamp ? 2 : 1;
    auto &n = w.story;
    if (id == BoardWalk || id == FourBack || id == TwoBack || id == SixBack) {
        if (id == SixBack)
            n.flags = Stayed;
        n.enter(id == BoardWalk ? Upper : id == FourBack ? Ashore : Stretcher);
        w.carryByLaunch(1);
        w.crossing = 1;
        if (id != BoardWalk)
            w.sailing = -1;
    } else {
        switch (id) {
        case Launch:
        case Light:
            n.flags = Waited;
            break;
        case CheungRun:
            n.flags = Waited | Shortcut;
            break;
        case KamRun:
        case Debt:
            n.flags = Tug;
            break;
        case Below:
            n.flags = Stayed;
            break;
        case Visit:
            n.flags = Hospital;
            break;
        case Accounts:
            n.flags = Account;
            break;
        case Wing:
        case Daughter:
            n.flags = HelpWing;
            break;
        case Egg:
            n.flags = HelpWai;
            break;
        case Match:
            n.flags = Checked;
            w.horn = .15f;
            w.hornEcho = .32f;
            w.testHorn = 1.49f;
            break;
        case Meeting:
        case Fare:
            n.flags = Kin | Wages | Ling | Local;
            break;
        case Van:
        case Number:
        case Amend:
            n.flags = Signed;
            break;
        default:
            break;
        }
        n.enter(Node(id), true);
        w.player.pos = {n.beat().x, n.beat().z};
        if (n.underway())
            w.carryByLaunch(0);
        if (w.coachTrip()) {
            int bus = w.coachIndex(true);
            if (bus >= 0) {
                std::swap(w.model, w.fleet[bus]);
                std::swap(w.car, w.traffic[bus]);
            }
            w.car.pos = w.player.pos;
            w.player = w.car;
            w.driving = true;
        }
    }
    w.setTime(n.beat().minute);
}
} // namespace tide::rehearsal
