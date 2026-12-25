#pragma once
#include "simulation.hpp"
#include <array>
#include <cstddef>
#include <cstdint>
namespace tide {
// A checkpoint contains durable outcomes. A timed job must be restarted at its
// dispatch point so a save can never leave the player in a missing vehicle.
using Progress = std::array<std::byte, 64>;
inline uint32_t checkProgress(const Progress &data) {
    uint32_t n = 2166136261u;
    for (unsigned i = 0; i < 60; i++)
        n = (n ^ unsigned(data[i])) * 16777619u;
    return n;
}
inline Progress checkpoint(const World &w) {
    Progress data{};
    unsigned cursor = 0;
    auto put = [&](uint32_t v) {
        for (int i = 0; i < 4; i++)
            data[cursor++] = std::byte((v >> (8 * i)) & 255u);
    };
    put(0x01505443u);
    // Keep the last landing during a crossing. A reload must not skip a
    // rescue trip or strand the player on the wrong side of the channel.
    bool offshore = w.completed() && !w.story.showing && (w.sailing ? w.sailing < 0 : w.atSea());
    put(w.chapter | (w.ending << 4) | (w.stage << 6) | (int(w.changedCoat) << 8) |
        (int(w.pierLights) << 9) | (uint32_t(w.story.node) << 10) | (uint32_t(w.story.showing) << 17) |
        // Missing health, rather than health, makes every legacy save start at 100.
        (uint32_t(offshore) << 18) | (uint32_t(100-w.life.health)<<19) |
        (uint32_t(w.life.armor)<<26));
    put(w.cash);
    put(w.deliveries);
    put(w.wins);
    put(w.records);
    put(w.checks);
    put(w.fares);
    put(w.hauls);
    put(w.rescues);
    put(w.salvaged);
    put(w.buoy);
    put(w.escaped);
    put(uint32_t(w.mandarin) | (uint32_t(w.station) << 1) | (w.story.flags << 4));
    // Previously zero-filled. Keep old 64-byte records and checksum valid.
    // The shift count fits below bit 30. Two rooftop survey flags use the spare bits.
    put(uint32_t(w.shifts) | (w.roofLookouts << 30));
    put(checkProgress(data));
    return data;
}
inline bool restoreProgress(World &w, const Progress &data) {
    auto get = [&](int index) {
        uint32_t n = 0;
        for (int j = 0; j < 4; j++)
            n |= uint32_t(data[index * 4 + j]) << (j * 8);
        return n;
    };
    if (get(0) != 0x01505443u || get(15) != checkProgress(data))
        return false;
    auto flags = get(1);
    unsigned chapter = flags & 15, ending = (flags >> 4) & 3, stage = (flags >> 6) & 3;
    const unsigned node = (flags >> 10) & 127, outcomes = get(13) >> 4;
    const bool playing = flags & (1u << 17);
    const bool offshore = flags & (1u << 18);
    if (offshore && (playing || chapter != lastChapter)) return false;
    if (node >= shift::Count || (playing && node == shift::Free) || (outcomes >> 26) ||
        (chapter != lastChapter && (node || playing || outcomes)) ||
        (!playing && !shift::beats[node].travel && node != shift::Free))
        return false;
    unsigned lost=(flags>>19)&127u, armor=flags>>26;
    if (lost>=100 || armor>50 || chapter > lastChapter || ending > 2 || (chapter >= 10) != (ending != 0) ||
        stage > 2 || get(5) >= (1u << recordCount) || get(6) > allChecked || get(11) > 3)
        return false;
    for (int i = 2; i <= 12; i++)
        if (get(i) > 1000000000)
            return false;
    if ((get(14) & 0x3fffffffu) > 1000000000)
        return false;
    unsigned audio = get(13) & 15;
    int found = 0;
    for (unsigned mask = get(5); mask; mask &= mask - 1)
        ++found;
    if ((audio >> 1) != World::stereoOff && (audio >> 1) >= unsigned(World::songCount(found)))
        return false;
    w = World{};
    w.mandarin = audio & 1;
    w.station = audio >> 1;
    w.chapter = chapter;
    w.ending = ending;
    w.story.flags = outcomes;
    w.story.enter(shift::Node(node), playing);
    if ((node || playing) && node != shift::Free)
        w.setTime(w.story.beat().minute);
    if (playing)
        w.player.pos = {w.story.beat().x,w.story.beat().z};
    if (node == shift::Horn || node == shift::Fare) {
        int bus = w.coachIndex(true);
        std::swap(w.model,w.fleet[bus]);
        std::swap(w.car,w.traffic[bus]);
        if (playing) w.car.pos=w.player.pos;
        w.player=w.car;
        w.driving=true;
    }
    if (offshore)
        w.carryByLaunch(1);
    else if (!playing && (w.onDeck() || node == shift::Ashore || node == shift::Stretcher))
        w.carryByLaunch(0);
    if (playing && w.story.underway())
        w.carryByLaunch(0);
    if (node >= shift::Soup && node < shift::sideEnd && w.story.outcome() == 3)
        w.grantVan();
    w.stage = stage;
    w.changedCoat = flags & 256;
    w.pierLights = flags & 512;
    w.life={100-int(lost),int(armor),0};
    w.cash = get(2);
    w.deliveries = get(3);
    w.wins = get(4);
    w.records = get(5);
    w.checks = get(6);
    w.fares = get(7);
    w.hauls = get(8);
    w.rescues = get(9);
    w.salvaged = get(10);
    w.buoy = get(11);
    w.escaped = get(12);
    w.shifts = get(14) & 0x3fffffffu;
    w.roofLookouts = get(14) >> 30;
    w.found = found;
    w.tokens = chapter >= 5 ? 3 : chapter >= 3 ? 1 : 0;
    w.hasFuse = chapter == 4 || chapter == 5;
    return true;
}
} // namespace tide
