#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <span>

namespace harbour3d {
// Four or sixteen palette entries per segment, 64 light rows per face.
// Upload tile() as an indexed texture once, then draw with MeshPass::screenUV.
// Adjacent segments have exactly the same thresholds and colour at the join.
template<int First, int Segments = 1, int Side = 2> struct Gradient565 {
    static_assert(Side == 2 || Side == 4);
    static constexpr int count = Side * Side;
    static_assert(First > 0 && First < 256 && Segments > 0 && Segments <= (256 - First) / count);
    struct RGB { float r, g, b; };
    static constexpr int rank(unsigned x, unsigned y) {
        constexpr int bayer[]{0, 2, 3, 1};
        int k = bayer[(x & 1) + 2 * (y & 1)];
        if constexpr (Side == 4)
            k = k * 4 + bayer[((x >> 1) & 1) + (y & 2)];
        return k;
    }
    template<int Segment = 0> static constexpr auto tile() {
        static_assert(Segment >= 0 && Segment < Segments);
        std::array<uint8_t, count> a{};
        for (int i = 0; i < count; ++i)
            a[i] = uint8_t(First + Segment * count + rank(i % Side, i / Side));
        return a;
    }
    static constexpr uint16_t sample(RGB c, unsigned x, unsigned y) {
        return quantize(c, rank(x, y));
    }
    template<class Shade> static constexpr bool bake(std::span<uint16_t> palette, Shade shade) {
        if (palette.size() < 64 * 256)
            return false;
        for (int s = 0; s < Segments; ++s)
            for (int j = 0; j < 64; ++j) {
                auto c = shade(float(s * 63 + j) / (63 * Segments));
                auto base = j * 256 + First + s * count;
                for (int k = 0; k < count; ++k)
                    palette[base + k] = quantize(c, k);
            }
        return true;
    }
    // Transpose four coverage columns into a single contiguous palette
    // row per segment. The affine rasterizer can then use its constant-light
    // span path, with the interpolated intensity carried by texture V.
    static constexpr auto stripTile() requires (Side == 2) {
        std::array<uint8_t, 4 * 64> a{};
        constexpr unsigned phase[] = {0, 2, 1, 3};
        for (unsigned i = 0; i < a.size(); ++i)
            a[i] = uint8_t((i & ~3u) + phase[i & 3]);
        return a;
    }
    static constexpr bool packRows(std::span<uint16_t> palette, unsigned firstRow) requires (Side == 2) {
        if (firstRow < 64 || firstRow > 256 - Segments || palette.size() < (firstRow + Segments) * 256)
            return false;
        for (int s = 0; s < Segments; ++s)
            for (int j = 0; j < 64; ++j)
                for (int k = 0; k < 4; ++k)
                    palette[(firstRow + s) * 256 + j * 4 + k] = palette[j * 256 + First + s * 4 + k];
        return true;
    }
    // Each channel crosses at most one RGB565 threshold as k increases.
    // Keep all sixteen samples, with at most four colours per intensity.
    // Rebuild the 16 x 64 index strip together with its palette row.
    static constexpr bool compactRow(std::span<uint16_t> palette, unsigned row, std::span<uint8_t> strip)
        requires (Side == 4 && Segments == 1) {
        if (row < 64 || row > 255 || palette.size() < (row + 1) * 256 || strip.size() < 16 * 64)
            return false;
        constexpr unsigned phase[] = {0, 8, 4, 12, 2, 10, 6, 14, 1, 9, 5, 13, 3, 11, 7, 15};
        for (unsigned j = 0; j < 64; ++j) {
            const auto *src = palette.data() + j * 256 + First;
            auto *dst = palette.data() + row * 256 + j * 4;
            unsigned code = 0;
            for (unsigned k = 0; k < 16; ++k) {
                if (k && src[k] != src[k - 1] && ++code >= 4)
                    return false;
                dst[code] = src[k];
                strip[j * 16 + phase[k]] = uint8_t(j * 4 + code);
            }
            std::fill(dst + code + 1, dst + 4, src[15]);
        }
        return true;
    }
private:
    static constexpr uint16_t quantize(RGB c, int k) {
        // Oppose green and red/blue thresholds to reduce luminance modulation.
        float q = (k + .5f) / count;
        auto channel = [](float x, int levels, float bias) {
            return int(std::clamp(x, 0.f, 255.f) * (levels / 255.f) + bias);
        };
        return uint16_t(channel(c.r, 31, q) << 11 | channel(c.g, 63, 1 - q) << 5 | channel(c.b, 31, q));
    }
};
} // namespace harbour3d
