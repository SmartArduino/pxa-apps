#pragma once
#include "scene.hpp"

namespace harbour3d {
// Inverse-project a local area on a horizontal plane into a tight A8 sprite.
// The caller owns memory and uploads just the source rectangle. A scanline
// intersects the plane at a constant depth, even when viewed from below.
struct PlaneCoverage {
    template<class Sample>
    static pxa::game::Sprite bake(std::span<uint8_t> dest, int limit, const Camera &camera,
                                  int width, int height, float focal, P center, float radius, Sample sample) {
        pxa::game::Sprite result{};
        if (width <= 0 || height <= 0 || width > 32767 || height > 32767 ||
            !(focal > 0 && radius > 0) || limit < 1 || limit > 256)
            return result;
        auto p = camera.transform(center);
        if (!(p.z - radius > Projection::nearPlane) || std::abs(camera.eye.y - center.y) < .0001f)
            return result;
        float left = width, top = height, right = 0, bottom = 0;
        for (float d : {-radius, radius}) {
            float k = focal / (p.z + d * camera.cp);
            float y = height * .5f + (p.y - d * camera.sp) * k;
            left = std::min(left, width * .5f + (p.x - radius) * k);
            right = std::max(right, width * .5f + (p.x + radius) * k);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
        if (!(right > left && bottom > top))
            return result;
        int x0 = int(std::max(0.f, left)), y0 = int(std::max(0.f, top));
        int w = int(std::min(float(width), std::ceil(right))) - x0;
        int h = int(std::min(float(height), std::ceil(bottom))) - y0;
        int sw = std::min(w, limit), sh = std::min(h, limit);
        if (sw < 1 || sh < 1 || dest.size() < size_t(sw * sh))
            return result;
        float dx = float(w) / sw, dy = float(h) / sh;
        for (int j = 0; j < sh; ++j) {
            float sy = (y0 + (j + .5f) * dy - height * .5f) / focal;
            float divisor = camera.sp + sy * camera.cp;
            auto row = dest.data() + j * sw;
            if (std::abs(divisor) < 1.e-6f) {
                std::fill_n(row, sw, 0);
                continue;
            }
            float d = (p.y - sy * p.z) / divisor;
            if (std::abs(d) > radius) {
                std::fill_n(row, sw, 0);
                continue;
            }
            float k = (p.z + camera.cp * d) / focal;
            float u = (x0 + .5f * dx - width * .5f) * k - p.x;
            float x = u * camera.c + d * camera.s, z = d * camera.c - u * camera.s;
            for (int i = 0; i < sw; ++i) {
                row[i] = sample(x, z);
                x += dx * k * camera.c;
                z -= dx * k * camera.s;
            }
        }
        return {int16_t(x0), int16_t(y0), uint16_t(w), uint16_t(h), 0, 0, uint16_t(sw), uint16_t(sh)};
    }
};
} // namespace harbour3d
