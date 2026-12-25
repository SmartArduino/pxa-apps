#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include "physics.hpp"

namespace harbour3d {
struct Block {
    float x0, z0, x1, z1, h;
    int style;
};

// Split an X-facing room into its solid rear, returns and two pieces of
// frontage. Both the camera and the collision pass use exactly this doorway.
template <class Visit>
void shopWalls(const Block &b, int side, float back, float door0, float door1, float shopWall,
               Visit visit) {
    float left = side == 1 ? back : b.x0, right = side == 1 ? b.x1 : back;
    float x = side == 1 ? b.x1 - shopWall : b.x0;
    visit(Bounds{side == 1 ? b.x0 : back, b.z0, side == 1 ? back : b.x1, b.z1});
    visit(Bounds{left, b.z0, right, b.z0 + shopWall});
    visit(Bounds{left, b.z1 - shopWall, right, b.z1});
    visit(Bounds{x, b.z0, x + shopWall, door0});
    visit(Bounds{x, door1, x + shopWall, b.z1});
}
// One tread per fixed interval. The ascending direction may be either axis.
inline float stairHeight(float position, float start, float end, float rise, int steps) {
    if (steps <= 0 || start == end)
        return 0;
    float u = std::clamp((position - start) / (end - start), 0.f, 1.f);
    return rise * std::ceil(u * steps) / steps;
}

} // namespace harbour3d
