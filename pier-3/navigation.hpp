#pragma once
#include "simulation.hpp"

namespace tide::chart {
// Map positions and touch positions use the same design pixels. Only the
// radar rotates. The overview always shows Victoria Harbour at the top.
inline constexpr int left = 5, top = 19, width = 98, height = 76;
inline constexpr int radius = 16, cx = 20;
inline constexpr float worldWidth = eastEdge - westEdge, worldHeight = northEdge - southEdge;
inline float u(float x) {
    return (x - westEdge) / worldWidth;
}
inline float v(float z) {
    return (northEdge - z) / worldHeight;
}
inline int mapX(Vec p) {
    return left + std::clamp(int(u(p.x) * width + .5f), 5, width - 5);
}
inline int mapY(Vec p) {
    return top + std::clamp(int(v(p.z) * height + .5f), 5, height - 5);
}
inline int route(const World &w) {
    return w.job ? w.job : w.gate >= 0 ? Circuit : w.navigation;
}
inline bool locked(const World &w) {
    return w.job || w.gate >= 0;
}
inline bool nightLog(const World &w) {
    return w.nightRoute() && w.story.node != shift::Key;
}
inline bool paging(const World &w) {
    return route(w) == Story && !nightLog(w);
}

inline void select(World &w, int route) {
    if (locked(w) || route < 0 || route >= navCount || !w.canNavigate(route))
        return;
    w.navigation = route;
    if (route != PaperTrail)
        w.trail = {};
}
enum Stamp {
    North,
    Target,
    Disc,
    Mechanic,
    Medical,
    Taxi,
    Box,
    Race,
    Anchor,
    Bike,
    Person,
    Bus,
    Home,
    Stairs,
    Dot,
    Seal
};
inline Stamp symbol(int route) {
    constexpr Stamp symbols[] = {Home,    Taxi,   Box,      Disc, Race, Mechanic, Box,
                                 Medical, Anchor, Mechanic, Bike, Seal, Bus,      Box};
    static_assert(std::size(symbols) == Generator + 1);
    return symbols[route];
}
struct Point {
    Vec pos;
    int route;
    Stamp stamp;
};
struct Key {
    Point points[navCount]{};
    int count = 0;
    explicit Key(const World &w) {
        const auto player = w.player.pos, goal = w.objective();
        auto add = [&](int id, Vec p) {
            if (route(w) == id || !w.canNavigate(id))
                return;
            auto close = [&](Vec q, int gap) {
                int x = mapX(p) - mapX(q), y = mapY(p) - mapY(q);
                return x * x + y * y < gap * gap;
            };
            // Omit covered symbols from both the art and the hit test.
            if (close(player, 9) || close(goal, 9))
                return;
            for (int i = 0; i < count; i++)
                if (close(points[i].pos, 8))
                    return;
            points[count++] = {p, id, symbol(id)};
        };
        if (!w.completed() || w.story.node != shift::Free)
            add(Story, w.completed() ? w.nightGoal() : w.chapterGoal());
        add(PaperTrail, World::clerk.pos);
        add(Medic, clinic);
        add(Freight, freightDepot);
        add(Workshop, garage);
        add(Circuit, gates[0]);
        add(Minibus, w.lineGoal());
        add(TaxiRun, taxiStand);
        add(Salvage, poolEntry);
        add(Parcel, w.target());
        if (!w.bike.riding)
            add(Bicycle, w.bike.frame.pos);
        if (w.nextRecord() >= 0)
            add(Vinyl, w.sideGoal(Vinyl));
    }
    int pick(float x, float y) const {
        int id = -1;
        float nearest = 5.5f * 5.5f;
        for (int i = 0; i < count; ++i) {
            float dx = x - mapX(points[i].pos), dy = y - mapY(points[i].pos);
            if (dx * dx + dy * dy < nearest) {
                nearest = dx * dx + dy * dy;
                id = points[i].route;
            }
        }
        return id;
    }
};
struct Radar {
    Vec center;
    float c, s, metres;
    Radar(const World &w, float heading)
        : center(w.player.pos), c(std::cos(heading)), s(std::sin(heading)),
          metres(2.18f + std::min(1.7f, std::abs(w.bike.riding ? w.bike.speed : w.speed) * .095f)) {}
    Vec local(Vec p) const {
        const float x = p.x - center.x, z = p.z - center.z;
        return {(c * x - s * z) / metres, -(s * x + c * z) / metres};
    }
    Vec world(Vec q) const {
        return {center.x + metres * (c * q.x - s * q.z), center.z - metres * (s * q.x + c * q.z)};
    }
};
} // namespace tide::chart
