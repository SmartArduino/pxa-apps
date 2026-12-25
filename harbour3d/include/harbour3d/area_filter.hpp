#pragma once
#include <algorithm>
namespace harbour3d {
template <auto &hue> struct AreaFilter {
    using B = unsigned char;
    int rgb[256][3]{}, norm[16]{};
    AreaFilter() {
        for (int i = 0; i < 256; i++)
            for (int c = 0; c < 3; c++) {
                rgb[i][c] = int(hue[i / 16][c] * (i % 16) * 16 + .5);
                if (i % 16 == 15)
                    norm[i / 16] += rgb[i][c] * rgb[i][c];
            }
    }
    B nearest(const int (&sum)[3]) const {
        int chosen = 1, best = 200000;
        for (int k = 0; k < 16; k++) {
            if (!norm[k])
                continue;
            const int *v = rgb[16 * k + 15];
            int dot = sum[0] * v[0] + sum[1] * v[1] + sum[2] * v[2];
            int entry = k * 16 + std::clamp((15 * dot + norm[k] / 2) / norm[k], 1, 15);
            int error = 0;
            for (int c = 0; c < 3; c++) {
                int diff = rgb[entry][c] - sum[c];
                error += diff * diff;
            }
            if (error < best) {
                best = error;
                chosen = entry;
            }
        }
        return B(chosen);
    }
    void reduce(const B *pixels, int size, int height, B *dst, int stride, int shift,
                int island = 0) const {
        int step = 1 << shift;
        for (int y = 0; y < height / step; y++)
            for (int x = 0; x < size / step; x++) {
                int sum[3]{};
                // A separable tent suppresses horizontal and vertical
                // shimmer. Never pull a neighbouring shop or glyph into
                // this cell. Negative island means periodic addressing.
                int pad = island ? step / 2 : 0;
                auto sample = [&](int base, int offset, int period) {
                    int at = base + offset;
                    if (island < 0)
                        return (period & (period - 1)) == 0 ? (at & (period - 1))
                                                            : (at % period + period) % period;
                    if (!island)
                        return at;
                    int low = base / island * island;
                    return std::clamp(at, low, low + island - 1);
                };
                auto weight = [&](int i) { return pad ? std::min(i + pad + 1, step + pad - i) : 1; };
                for (int j = -pad; j < step + pad; ++j) {
                    auto row = pixels + size * sample(y * step, j, height);
                    for (int i = -pad; i < step + pad; ++i) {
                        auto color = rgb[row[sample(x * step, i, size)]];
                        int factor = weight(j) * weight(i);
                        for (int c = 0; c < 3; ++c)
                            sum[c] += color[c] * factor;
                    }
                }
                int norm2 = pad ? step * (step + 1) : step;
                int divisor = norm2 * norm2;
                for (int &v : sum)
                    v = (v + divisor / 2) / divisor;
                dst[y * stride + x] = nearest(sum);
            }
    }
    void half(const B *pixels, int size, int height, B *dst, int stride) const {
        reduce(pixels, size, height, dst, stride, 1);
    }
};
} // namespace harbour3d
