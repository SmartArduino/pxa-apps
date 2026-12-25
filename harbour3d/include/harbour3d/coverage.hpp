#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>

namespace harbour3d {
// Area-average a grid of square A8 cells once at upload. Work in units of
// 1/out of a source texel. No sample crosses a cell boundary. The first
// source texel of any footprint is at or beyond its packed destination.
struct CoverageAtlas {
    static bool reduce(std::span<uint8_t> data, int cols, int rows, int in, int out) {
        if (cols < 1 || rows < 1 || in < 1 || out < 1 || out > in || in > 256 || cols > 256 / in ||
            rows > 256 / in || data.size() < size_t(cols * rows * in * in))
            return false;
        if (in == out)
            return true;
        const int stride = in * cols, area = in * in;
        int write = 0;
        for (int row = 0; row < rows; row++)
            for (int y = 0; y < out; y++) {
                const int t = y * in, b = t + in;
                for (int col = 0; col < cols; col++) {
                    const auto src = data.data() + row * in * stride + col * in;
                    for (int x = 0; x < out; x++) {
                        int sum = 0, l = x * in, r = l + in;
                        for (int sy = t / out; sy * out < b; sy++) {
                            int wy = std::min(b, (sy + 1) * out) - std::max(t, sy * out);
                            for (int sx = l / out; sx * out < r; sx++) {
                                int wx = std::min(r, (sx + 1) * out) - std::max(l, sx * out);
                                sum += int(src[sy * stride + sx]) * wx * wy;
                            }
                        }
                        data[write++] = uint8_t((sum + area / 2) / area);
                    }
                }
            }
        return true;
    }
};

// Two A8 three-slice strips packed horizontally. Only the single straight
// center column stretches. Rounded edges and the border stay pixel aligned.
struct PanelCoverage {
    int radius, height;
    int width() const { return 2 * (2 * radius + 1); }
    bool bake(std::span<uint8_t> data, float stroke, uint8_t opacity = 233) const {
        if (radius < 1 || radius > 63 || height < radius * 2 || height > 256 ||
            data.size() < size_t(width() * height) || !(stroke > 0 && stroke <= radius))
            return false;
        for (int y = 0; y < height; y++) {
            float dy = std::max(0.f, radius - std::min(y, height - y - 1) - .5f);
            for (int x = 0; x <= 2 * radius; x++) {
                float dx = std::max(0.f, std::abs(x - radius) - .5f);
                float inward = radius + .5f - std::sqrt(dx * dx + dy * dy);
                float alpha = std::clamp(inward, 0.f, 1.f);
                int pos = y * width() + x;
                data[pos] = uint8_t(opacity * alpha + .5f);
                data[pos + 2 * radius + 1] =
                    uint8_t(126 * (alpha - std::clamp(inward - stroke, 0.f, 1.f)) + .5f);
            }
        }
        return true;
    }
};
} // namespace harbour3d
