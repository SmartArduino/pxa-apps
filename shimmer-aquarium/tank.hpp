#pragma once
#include "shoal.hpp"
#include <array>
#include <cstddef>
#include <cstring>

namespace bay {
struct Plant {
    float x, z, age;
    int kind;
    float size() const {
        return (kind == 0 ? 1.98f : kind == 1 ? 1.61f : 1.17f) * (.28f + .72f * std::sqrt(age / 360.f));
    }
};
struct Resident {
    float x, z, y;
    int kind;
    float age = 180, entryLeft=0;
};

struct Tank {
    Shoal school;
    Plant plants[14]{};
    Resident pets[8]{};
    Resident decor[8]{};
    int green = 0, other = 0, ornaments = 0, stars = 70;
    int meals = 0, family = 0, births = 0, trips = 0;
    float incubation = 0;
    // Shared nursery keeps an unattended tank from filling every planting spot.
    static constexpr int wildGrowthLimit = 12;
    static constexpr float runnerTime = 90.f;
    int sprouts = 0, nextRoot = 0;
    float runner = 0;
    bool taught = false;
    static constexpr float nurseryTime = 55;
    static constexpr int choices[] = {5, 3, 3, 3};
    static constexpr int price[][5] = {{18, 6, 24, 15, 48}, {5, 9, 7}, {9, 8, 26}, {12, 22, 35}};
    static constexpr const char32_t *names[][5] = {{U"锦鲤", U"红绿灯", U"神仙鱼", U"金鱼", U"蓝钻"},
                                                   {U"苦草", U"红蝴蝶", U"小水榕"},
                                                   {U"樱花虾", U"斑马螺", U"月光水母"},
                                                   {U"陶罐", U"石桥", U"水晶"}};
    int count(int group) const {
        return group == 0 ? school.count : group == 1 ? green : group == 2 ? other : ornaments;
    }
    int kind(int group, int i) const {
        return group == 0   ? school.fish[i].kind
               : group == 1 ? plants[i].kind
               : group == 2 ? pets[i].kind
                            : decor[i].kind;
    }
    bool adult(int group, int i) const {
        return group == 0   ? school.fish[i].age >= 180
               : group == 1 ? plants[i].age >= 360
               : group == 2 ? pets[i].age >= 180
                            : true;
    }
    int value(int group, int i) const {
        int base = price[group][kind(group, i)];
        int priceNow = group == 1 && adult(group, i) ? base + base / 2
                                                     : std::max(1, base * (adult(group, i) ? 7 : 3) / 10);
        return std::min(999 - stars, priceNow);
    }
    float time = 315, reward = 0;
    void stock() {
        auto fish = [&](int k, float x, float y, float z, int dir) {
            school.add(k, x, y, z);
            Fish &f = school.fish[school.count - 1];
            f.hd = dir > 0 ? .08f : 3.06f;
            f.vx = Shoal::CRUISE[k] * dir;
            f.vz = .025f;
        };
        fish(0, -2.32f, 3.31f, -.82f, 1);
        fish(2, 2.36f, 2.67f, -.54f, -1);
        fish(3, 1.31f, 1.52f, -.87f, -1);
        fish(0, -3.36f, 1.97f, .87f, 1);
        fish(1, -1.23f, 2.4f, .52f, 1);
        fish(1, -1.81f, 2.19f, .27f, 1);
        fish(1, -1.68f, 2.64f, .05f, 1);
        fish(1, 1.85f, 3.86f, .51f, -1);
        fish(1, 2.49f, 4.14f, .77f, -1);
        fish(1, 2.76f, 3.72f, .72f, -1);
        plants[green++] = {-3.52f, -1.15f, 360, 0};
        plants[green++] = {-2.52f, -.99f, 254, 2};
        plants[green++] = {3.42f, -.65f, 269, 1};
        plants[green++] = {2.63f, -1.3f, 145, 0};
        pets[other++] = {-.89f, .6f, .05f, 0};
        pets[other++] = {1.31f, .27f, .05f, 1};
        pets[other++] = {3.48f, 1.03f, 3.57f, 2};
    }
    bool hasPair() const {
        for (int group : {0, 2}) {
            if (count(group) >= (group == 0 ? 24 : 8))
                continue;
            int seen[5]{};
            for (int i = 0; i < count(group); ++i)
                if (adult(group, i) && ++seen[kind(group, i)] == 2)
                    return true;
        }
        return false;
    }
    // Round-robin eligible families. Food pays for one brood, never for a failed spawn.
    bool breed() {
        for (int n = 0; n < 8; n++) {
            int id = (family + n) % 8, group = id < 5 ? 0 : 2, species = id < 5 ? id : id - 5;
            if (count(group) >= (group == 0 ? 24 : 8))
                continue;
            int pair = 0;
            for (int i = 0; i < count(group); i++) {
                if (kind(group, i) != species || !adult(group, i) || ++pair < 2)
                    continue;
                if (group == 0) {
                    Fish f = school.fish[i];
                    if (!school.add(species, f.x + .23f, f.y - .14f, f.z - .16f))
                        return false;
                    school.fish[school.count - 1].age = 0;
                } else {
                    auto r = pets[i];
                    r.age = 0;
                    r.x = std::clamp(r.x + .35f, -4.2f, 4.2f);
                    pets[other++] = r;
                }
                family = (id + 1) % 8;
                meals -= 4;
                births = std::min(65535, births + 1);
                return true;
            }
        }
        return false;
    }
    int root() const {
        if (green >= wildGrowthLimit)
            return -1;
        for (int j = 0; j < green; ++j) {
            int i = (nextRoot + j) % green;
            if (adult(1, i))
                return i;
        }
        return -1;
    }
    // Alternate offsets along the substrate. A new crown needs space of its
    // own and stays close to its parent even beside the glass.
    bool divide() {
        if (green >= wildGrowthLimit)
            return false;
        for (int n = 0; n < green; ++n) {
            int i = (nextRoot + n) % green;
            if (!adult(1, i))
                continue;
            const Plant &mother = plants[i];
            const float reach = mother.kind == 0 ? .89f : mother.kind == 1 ? .7f : .55f;
            constexpr float directions[][2] = {{1, .21f}, {-1, -.21f}, {.78f, -.69f}, {-.78f, .69f},
                                               {1, .84f}, {-1, -.84f}, {.37f, .97f},  {-.37f, -.97f}};
            for (int j = 0; j < 8; ++j) {
                auto &dir = directions[(j + sprouts) % 8];
                float x = mother.x + dir[0] * reach, z = mother.z + dir[1] * reach;
                if (std::abs(x) > 4.37f || std::abs(z) > 1.43f)
                    continue;
                bool free = true;
                auto near = [&](float px, float pz, float minDist) {
                    float dx = x - px, dz = z - pz;
                    return dx * dx + dz * dz < minDist * minDist;
                };
                for (int k = 0; k < green; ++k)
                    if (near(plants[k].x, plants[k].z, .50f))
                        free = false;
                for (int k = 0; k < ornaments; ++k)
                    if (near(decor[k].x, decor[k].z, .68f))
                        free = false;
                if (!free)
                    continue;
                plants[green++] = {x, z, 0, mother.kind};
                sprouts = std::min(65535, sprouts + 1);
                nextRoot = (i + 1) % green;
                return true;
            }
        }
        return false;
    }
    void growGarden(float seconds, bool propagate) {
        // Split at first maturity and each new shoot, just as for fish births.
        // A long absence charges only for time each plant actually existed.
        while (seconds > 0) {
            float dt = seconds;
            bool growing = propagate && green && green < wildGrowthLimit;
            bool eligible = growing && root() >= 0;
            if (eligible)
                dt = std::min(dt, runnerTime - runner);
            else if (growing) {
                for (int i = 0; i < green; ++i)
                    dt = std::min(dt, 360.f - plants[i].age);
            }
            reward += dt * (1 + .1f * green);
            for (int i = 0; i < green; ++i)
                plants[i].age = std::min(360.f, plants[i].age + dt);
            seconds -= dt;
            if (!eligible)
                continue;
            runner += dt;
            if (runner >= runnerTime) {
                runner = 0;
                if (!divide()) {
                    // No space can open up during the remainder of this offline step.
                    runner = std::fmod(seconds, runnerTime);
                    propagate = false;
                }
            }
        }
    }
    void grow(float sec, bool propagate = true) {
        if (!(sec > 0))
            return;
        time = std::fmod(time + sec, 720.f);
        float left = sec;
        // Split idle time at birth events, so newborns age only after they arrive.
        while (left > 0) {
            // Full nurseries cannot change during offline catch-up. Age once
            // even with a whole day of banked incubation ticks.
            bool noRoom = school.count >= 24 && other >= 8;
            float dt = meals >= 4 && !noRoom ? std::min(left, nurseryTime - incubation) : left;
            for (int i = 0; i < school.count; i++)
                school.fish[i].age = std::min(180.f, school.fish[i].age + dt);
            for (int i = 0; i < other; i++)
                pets[i].age = std::min(180.f, pets[i].age + dt);
            left -= dt;
            if (meals >= 4) {
                incubation += dt;
                if (incubation >= nurseryTime) {
                    if (!noRoom)
                        (void)breed();
                    incubation = std::fmod(incubation, nurseryTime);
                }
            }
        }
        growGarden(sec, propagate);
        // Leave wallet space for sales after extended absences.
        if (stars < 300)
            stars = std::min(300, stars + int(reward / 24));
        reward = std::fmod(reward, 24.f);
    }
    void step(float dt) {
        int before = school.eaten;
        school.step(dt);
        for(int i=0;i<other;++i) pets[i].entryLeft=std::max(0.f,pets[i].entryLeft-dt);
        if (school.eaten != before) {
            meals = std::min(24, meals + school.eaten - before);
            taught = true;
            for (int i = 0; i < green; i++)
                plants[i].age = std::min(360.f, plants[i].age + 2 * (school.eaten - before));
        }
    }
    bool place(int group, int kind, float x, float y, float z, bool caught = false) {
        if (group < 0 || group > 3 || kind < 0 || kind >= choices[group])
            return false;
        int cost = caught ? 0 : price[group][kind];
        if (stars < cost)
            return false;
        x = std::clamp(x, -4.42f, 4.42f);
        z = std::clamp(z, -1.47f, 1.48f);
        if (group == 0) {
            if (!school.add(kind, x, y, z))
                return false;
            // The nursery sells young fish. Net catches retain adult size.
            if (!caught)
                school.fish[school.count - 1].age = 24.f;
        }
        if (group == 1) {
            if (green == 14)
                return false;
            plants[green++] = {x, z, caught ? 125.f : 0.f, kind};
        }
        if (group == 2) {
            if (other == 8)
                return false;
            pets[other++] = {x, z, kind == 2 ? std::clamp(y, .6f, 4.5f) : .05f, kind};
        }
        if (group == 3) {
            if (ornaments == 8)
                return false;
            decor[ornaments++] = {x, z, 0, kind};
        }
        stars -= cost;
        return true;
    }
    bool sell(int group, int index) {
        if (group < 0 || group > 3 || index < 0 || index >= count(group))
            return false;
        int pay = value(group, index);
        if (group == 0)
            school.fish[index] = school.fish[--school.count];
        if (group == 1) {
            plants[index] = plants[--green];
            if (nextRoot >= green)
                nextRoot = 0;
            if (root() < 0 && green < wildGrowthLimit)
                runner = 0;
        }
        if (group == 2)
            pets[index] = pets[--other];
        if (group == 3)
            decor[index] = decor[--ornaments];
        stars += pay;
        return true;
    }
    // Stable little-endian wire format. A save contains no pointers, padding, or transient food.
    using Save = std::array<std::byte, 384>;
    static uint32_t checksum(const Save &s) {
        uint32_t h = 2166136261u;
        for (int i = 0; i < 380; i++)
            h = (h ^ uint8_t(s[i])) * 16777619u;
        return h;
    }
    Save snapshot(uint32_t utc) const {
        Save s{};
        size_t n = 0;
        auto put = [&](uint32_t v, int bytes = 1) {
            for (int i = 0; i < bytes; i++, v >>= 8)
                s[n++] = std::byte(v & 255);
        };
        put(3);
        put(utc, 4);
        put(int(time * 10), 2);
        put(stars, 2);
        put(int(reward * 10));
        put(school.count);
        put(green);
        put(other);
        put(ornaments);
        put(meals);
        put(family);
        put(int(incubation * 4));
        put(births, 2);
        put(trips, 2);
        put(taught);
        auto pos = [&](int k, float x, float z) {
            put(k);
            put(int(128 + x * 26));
            put(int(128 + z * 78));
        };
        for (int i = 0; i < school.count; i++) {
            auto &f = school.fish[i];
            pos(f.kind, f.x, f.z);
            put(int(f.y * 48));
            put(int(128 + f.hd * 40));
            put(int(f.age));
        }
        for (int i = 0; i < green; i++) {
            auto &p = plants[i];
            pos(p.kind, p.x, p.z);
            put(int(p.age * 2 / 3));
        }
        for (int i = 0; i < other; i++) {
            auto &p = pets[i];
            pos(p.kind, p.x, p.z);
            put(int(p.y * 48));
            put(int(p.age));
        }
        for (int i = 0; i < ornaments; i++) {
            auto &p = decor[i];
            pos(p.kind, p.x, p.z);
        }
        // v2 used at most 286 bytes. Reserve a fixed tail for the garden.
        static_assert(22 + 24 * 6 + 14 * 4 + 8 * 5 + 8 * 3 <= 320);
        n = 320;
        put(sprouts, 2);
        put(nextRoot);
        put(int(runner * 100), 2);
        n = 380;
        put(checksum(s), 4);
        return s;
    }
    bool restore(const Save &s, uint32_t utc) {
        size_t n = 380;
        auto get = [&](int bytes = 1) {
            uint32_t r = 0;
            for (int i = 0; i < bytes; i++)
                r |= uint32_t(s[n++]) << (8 * i);
            return r;
        };
        if (checksum(s) != get(4))
            return false;
        n = 0;
        auto version = get();
        if (version != 2 && version != 3)
            return false;
        uint32_t saved = get(4);
        Tank next;
        next.time = get(2) * .1f;
        next.stars = get(2);
        next.reward = get() * .1f;
        int count = get(), g = get(), m = get(), d = get();
        next.meals = get();
        next.family = get();
        next.incubation = get() * .25f;
        next.births = get(2);
        next.trips = get(2);
        next.taught = get() != 0;
        if (d > 8 || next.meals > 24 || next.family > 7 || next.incubation >= nurseryTime)
            return false;
        if (count > 24 || g > 14 || m > 8 || next.stars > 999 || next.time >= 720)
            return false;
        for (int i = 0; i < count + g + m + d; i++) {
            int k = get();
            float x = (int(get()) - 128) / 26.f, z = (int(get()) - 128) / 78.f;
            int value = i < count + g + m ? int(get()) : 0;
            if (k >= (i < count ? 5 : 3) || std::abs(x) > 4.7f || std::abs(z) > 1.6f)
                return false;
            if (i < count) {
                next.school.add(k, x, value / 48.f, z);
                Fish &f = next.school.fish[i];
                f.hd = (int(get()) - 128) / 40.f;
                f.age = std::min(180.f, float(get()));
                f.vx = std::cos(f.hd) * Shoal::CRUISE[k];
                f.vz = std::sin(f.hd) * Shoal::CRUISE[k];
            } else if (i < count + g)
                next.plants[next.green++] = {x, z, std::min(value * 1.5f, 360.f), k};
            else if (i < count + g + m)
                next.pets[next.other++] = {x, z, value / 48.f, k, std::min(180.f, float(get()))};
            else
                next.decor[next.ornaments++] = {x, z, 0, k};
        }
        if (version == 3) {
            n = 320;
            next.sprouts = get(2);
            next.nextRoot = get();
            next.runner = get(2) * .01f;
            if (next.nextRoot >= std::max(1, g) || next.runner >= runnerTime)
                return false;
        }
        // Existing saves never retrospectively acquire a tank full of plants.
        if (saved && utc > saved)
            next.grow(float(std::min(utc - saved, 86400u)), version >= 3);
        *this = next;
        return true;
    }
};
} // namespace bay
