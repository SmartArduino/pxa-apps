#include "../tank.hpp"
#include <cassert>
#include <cstdio>
using namespace bay;
int main() {
    Tank a;
    a.stock();
    assert(a.green == 4 && a.school.count == 10 && a.other == 3);
    a.stars = 0;
    assert(!a.place(0, 3, 0, 2, 0) && a.school.count == 10);
    assert(!a.sell(3, 0));
    assert(a.sell(0, 2) && a.stars == 10);
    assert(a.place(1, 2, 1, 0, 0) && a.stars == 3);
    int g = a.green - 1;
    float sprout = a.plants[g].size();
    a.meals = 8;
    a.grow(54);
    assert(a.births == 0 && a.plants[g].size() > sprout);
    auto record = a.snapshot(1234);
    Tank b;
    assert(b.restore(record, 1294));
    assert(b.births == 2 && b.meals == 0);
    assert(b.school.count == 11 && b.school.fish[9].age == 59 && b.school.fish[10].age == 4);
    int infant = b.value(0, 9);
    b.grow(310);
    assert(b.value(0, 9) > infant && b.adult(1, g));
    int beforeSale = b.green;
    assert(b.sell(1, g) && b.green == beforeSale - 1);
    assert(!b.sell(1, b.green));
    // A nursery fish is visibly young and cannot be a parent before maturity.
    Tank nursery;
    assert(nursery.place(0, 1, 0, 2, 0) && nursery.place(0, 1, 1, 2, 0));
    assert(!nursery.hasPair() && nursery.school.fish[0].growth() < .75f);
    nursery.grow(155);
    assert(!nursery.hasPair());
    nursery.grow(1);
    assert(nursery.hasPair() && nursery.school.fish[1].growth() == 1);
    nursery.meals = 4;
    nursery.grow(55);
    assert(nursery.births == 1 && nursery.school.fish[2].age == 0);
    for (int kind = 0; kind < 3; ++kind) {
        Tank garden;
        assert(garden.place(1, kind, 4.32f, 0, 1.39f));
        garden.grow(449);
        assert(garden.green == 1 && garden.runner == 89);
        auto v3 = garden.snapshot(101);
        Tank offline;
        assert(offline.restore(v3, 112));
        assert(offline.sprouts == 1 && offline.green == 2 && offline.runner == 10);
        auto seed = offline.plants[1];
        assert(seed.kind == kind && seed.age == 10 && std::abs(seed.x) < 4.4f && std::abs(seed.z) < 1.45f);
        assert(std::hypot(seed.x - offline.plants[0].x, seed.z - offline.plants[0].z) > .49f);
        assert(offline.sell(1, 0) && offline.root() == -1 && offline.runner == 0);
        assert(offline.sell(1, 0) && !offline.sell(1, 0));
        offline.grow(86400);
        assert(offline.green == 0);
        // Synthesize a valid previous-version save with the original unused tail.
        v3[0] = std::byte{2};
        std::fill(v3.begin() + 320, v3.end(), std::byte{0});
        uint32_t hash = Tank::checksum(v3);
        for (int i = 0; i < 4; ++i)
            v3[380 + i] = std::byte(hash >> (8 * i));
        assert(offline.restore(v3, 6000) && offline.green == 1 && offline.sprouts == 0);
        offline.grow(90);
        assert(offline.green == 2 && offline.sprouts == 1);
    }
    Tank garden;
    garden.stock();
    auto prior = garden.snapshot(1000);
    Tank longIdle;
    assert(longIdle.restore(prior, 100000));
    assert(longIdle.green == Tank::wildGrowthLimit && longIdle.sprouts == 8);
    for (int i = 0; i < longIdle.green; ++i)
        assert(longIdle.adult(1, i));
    assert(longIdle.place(1, 0, 0, 0, 0) && longIdle.place(1, 1, 0, 0, 0) && longIdle.green == 14);
    assert(longIdle.sell(1, 10) && longIdle.sell(1, 10) && longIdle.sell(1, 10));
    longIdle.grow(90);
    assert(longIdle.green == 12 && longIdle.sprouts == 9);
    Tank together, split;
    together.stock();
    split.stock();
    together.grow(633);
    for (int j = 0; j < 633; j++)
        split.grow(1);
    assert(together.green == split.green && together.nextRoot == split.nextRoot);
    for (int i = 0; i < split.green; ++i)
        assert(together.plants[i].age == split.plants[i].age);
    Tank solo;
    assert(solo.place(2, 0, 0, 0, 0));
    solo.meals = 4;
    solo.grow(300);
    assert(solo.other == 1 && solo.meals == 4 && !solo.hasPair());
    assert(solo.place(2, 0, 1, 0, 0));
    assert(solo.hasPair());
    solo.grow(55);
    assert(solo.other == 3 && !solo.adult(2, 2));
    assert(!solo.place(0, 5, 0, 0, 0));
    Tank full;
    for (int g = 0; g < 4; g++) {
        int limit[] = {24, 14, 8, 8};
        for (int i = 0; i < limit[g]; i++)
            assert(full.place(g, i % Tank::choices[g], i * .33f - 4, 1.5f, .8f, true));
        assert(!full.place(g, 0, 0, 0, 0, true));
    }
    full.meals = 24;
    full.grow(86400);
    assert(full.births == 0 && full.meals == 24);
    auto packed = full.snapshot(90000);
    assert(b.restore(packed, 10) && b.school.count == 24 && b.green == 14 && b.other == 8 && b.ornaments == 8);
    for (int i = 0; i < 8; i++)
        assert(b.decor[i].kind == i % 3);
    assert(b.meals == 24 && b.school.fish[4].kind == 4);
    packed[17] ^= std::byte{1};
    assert(!b.restore(packed, 90001) && b.school.count == 24);
    assert(full.stars == 300 && !full.hasPair());
    full.stars = 998;
    assert(full.value(0, 0) == 1 && full.sell(0, 0) && full.stars == 999);
    assert(full.value(0, 0) == 0 && full.sell(0, 0) && full.stars == 999);
    Tank fed;
    fed.stock();
    fed.school.feed(0, 0);
    fed.school.feed(.5f, .3f);
    for (int i = 0; i < 2200; i++) {
        fed.step(1.f / 30);
        fed.grow(1.f / 30);
    }
    assert(fed.taught && fed.births >= 1);
    std::printf("Fed from surface, eaten=%d births=%d. All economy and restore checks passed.\n",
                fed.school.eaten, fed.births);
}
