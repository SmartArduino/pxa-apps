#pragma once
#include "district.hpp"
#include "simulation.hpp"

namespace tide::weather {
// The city exports the plan and height of its awnings. Querying these small,
// x-sorted bounds doesn't depend on the camera frustum or resident page set.
inline bool fixedCover(Vec p, float y) {
    int room = indoors(p);
    if ((room >= 0 && y < rooms[room].h) ||
        (y < 3.1f && detail::shopAt(p) >= 0) || (y < 2.44f && lowerHold(p)))
        return true;
    int x = int(p.x * 200), z = int(p.z * 200), h = int(y * 200);
    for (const auto &b : rainCovers) {
        if (x < b.x0) break;
        if (x <= b.x1 && z >= b.z0 && z <= b.z1 && h < b.y1) return true;
    }
    return false;
}
inline bool underRoof(Vec p, const Actor &a, float width, float back, float front) {
    float dx = p.x - a.pos.x, dz = p.z - a.pos.z;
    float s = std::sin(a.yaw), c = std::cos(a.yaw);
    float z = dz * c + dx * s;
    return std::abs(dx * c - dz * s) < width && z >= back && z <= front;
}
inline bool dryView(const World &w, Vec eye, float height, bool driver) {
    if (driver || w.story.sheltered() || fixedCover(eye, height))
        return true;
    if (w.story.showing) {
        blocking::Take st(w);
        if (st.inCab() && height < st.ground + 2.05f &&
            underRoof(eye, st.minibus(), .84f, -1.85f, 1.4f))
            return true;
        if (w.story.underway())
            return height < st.ground + 2.48f && underRoof(eye, st.origin, 2.115f, -.51f, 3.42f);
    } else if (!w.sailing && !w.driving) {
        // The boom can remain outside for a few steps after crossing a doorway.
        auto p = w.player.pos;
        if (fixedCover(p, bodyHeight(p) + 1.48f) ||
            (p.z > 63 && underRoof(p, w.workboat(), 2.115f, -.51f, 3.42f)))
            return true;
    }
    return eye.z > 63 && height < 2.64f && underRoof(eye, w.workboat(), 2.115f, -.51f, 3.42f);
}
} // namespace tide::weather
