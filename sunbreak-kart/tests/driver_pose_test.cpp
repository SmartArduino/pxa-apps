#include "../scene.hpp"
#include <algorithm>
#include <array>
#include <cassert>

using namespace coast;

int main() {
    constexpr int w = 320, h = 240;
    static std::array<uint16_t, w * h> left, right;
    load_art();
    Race race;
    race.start(0);
    for (float steer : {-1.f, 1.f}) {
        auto &driver = race.k[0];
        driver.steer = steer;
        float yaw = driver.yaw - steer * .22f;
        driver.rider_lean = -.095f;
        render_race(left.data(), {w, h}, race, Camera::chase, yaw, 0, 1);
        driver.rider_lean = .095f;
        render_race(right.data(), {w, h}, race, Camera::chase, yaw, 0, 1);
        int changed = 0;
        for (int i = 0; i < w * h; ++i)
            changed += left[i] != right[i];
        assert(changed > 25);
        // Lean moves the torso, but the rear bumper, wheels and road remain fixed.
        assert(std::equal(left.begin() + h * 4 / 5 * w, left.end(), right.begin() + h * 4 / 5 * w));
    }
}
