#pragma once
#include <algorithm>
#include <cmath>

namespace harbour3d {
// Exact critically damped response to a piecewise constant target.
struct Spring {
    float x = 0, velocity = 0;
    void step(float goal, float dt, float omega) {
        if (dt <= 0 || omega <= 0) return;
        float a = x-goal, b = velocity + omega*a, decay = std::exp(-omega*dt);
        x = goal + (a+b*dt)*decay;
        velocity = (velocity-omega*b*dt)*decay;
    }
};
// One inelastic bounce followed by rest. Travel is in seconds of the
// initial horizontal velocity and can also drive the tumble angle.
struct Bounce {
    float height, travel;
    static Bounce at(float age, float start, float speed, float restitution=.33f) {
        age = std::max(0.f, age);
        start = std::max(0.f, start);
        const float impact = std::sqrt(speed*speed+19.6f*start);
        const float hit = (speed+impact)/9.8f;
        if (age < hit) return {std::max(0.f,start+age*(speed-4.9f*age)), age};
        const float up = impact*std::clamp(restitution,0.f,1.f);
        const float t = std::min(age-hit, up/4.9f);
        return {std::max(0.f,t*(up-4.9f*t)),hit+t*.41f};
    }
};
} // namespace harbour3d
