#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstddef>

namespace harbour3d {
// Radial falloff in the horizontal plane. The same vector drives the
// diffuse term and the opposite displacement of the ground shadow.
struct LocalLight {
    float x = 0, z = 0, weight = 0;
    void add(float dx, float dz, float radius, float intensity) {
        float d2 = dx*dx + dz*dz;
        if (radius <= 0 || d2 >= radius*radius || intensity <= 0) return;
        float t = 1 - d2/(radius*radius);
        float k = intensity*t*t;
        x += dx*k;
        z += dz*k;
        weight += k;
    }
};

struct LightMote {
    float x, y, z, energy;
    // Staggered lifetimes, with zero intensity at the wrap. Analytic
    // positions remain in world space even after a cut or a dropped frame.
    static LightMote drift(float seconds, unsigned i, float seed) {
        float t = seconds*(.23f + .039f*(i%3)) + i*.381966f + seed;
        t -= std::floor(t);
        float phase = seed*6.2831853f + i*2.4f + 3.8f*t;
        float envelope = 4*t*(1-t);
        return {(.24f+.045f*i)*std::cos(phase) + .28f*t*t,
                -.87f + .82f*t + .078f*std::sin(2*phase),
                .42f*std::sin(phase), envelope*envelope};
    }
};

// Unit road footprint, lateral [-1,1], longitudinal [0,1]. The two
// headlamps overlap as the beams spread. Bake into a small indexed tile
// once, then transform the footprint with the chassis.
struct LowBeam {
    static float intensity(float x, float t) {
        if (t <= 0 || t >= 1 || std::abs(x) >= 1) return 0;
        const float d = (std::abs(x) - (.46f-.25f*t)) / (.34f+.39f*t);
        const float lobe = std::max(0.f, 1-d*d);
        const float reach = 1-t*t;
        return lobe*lobe * reach*reach * std::min(1.f, 6*t);
    }
    template<class Clear>
    static float range(float limit, Clear clear) {
        float length = 0;
        for (float next = .6f; next <= limit; next += .6f) {
            if (!clear(next)) break;
            length = next;
        }
        return length;
    }
};

inline float daylight(float minutes) {
    float t = std::clamp((435.f - std::abs(minutes - 720.f)) / 150.f, 0.f, 1.f);
    return t * t * (3 - 2 * t);
}
// A one-byte, ground-relative probe stores occlusion above the street and
// incident lamp intensity. Interpolate unpacked channels, never the byte.
template <std::size_t Rows, std::size_t Cols>
float probeLight(const uint8_t (&map)[Rows][Cols], float x, float z, float sun) {
    static_assert(Rows >= 2 && Cols >= 2);
    if (!(x >= 0 && z >= 0 && x < Cols-1 && z < Rows-1))
        return 0.f;
    int i = int(x), j = int(z);
    float u = x - i, v = z - j;
    const float shade = (-1.5f - 4.f*sun) / 15.f;
    const float glow = (5.f - 4.f*sun) / 15.f;
    auto read = [=](int p) { return (p >> 4)*shade + (p & 15)*glow; };
    auto row = [&](int r) {
        float a = read(map[r][i]);
        return a + (read(map[r][i+1]) - a)*u;
    };
    float a = row(j);
    return a + (row(j+1) - a)*v;
}
struct FogRamp {
    int light;
    bool softStart = false;
};
// 64 RGB565 palette rows. Sixteen hues with sixteen intensities, one
// panoramic sky row (day/night RGB pairs), then 24 fog rows. Games may
// trade density steps for independent exposure ramps without growing the LUT.
template <class Hues, class Sky, class Pack, std::size_t Bands = 3>
void bakePalette(uint16_t *palette, const Hues &hue, const Sky &skyColors, int skyStep, int rain,
                 uint16_t haze, Pack c565, const uint8_t (*matte)[3] = nullptr,
                 std::array<FogRamp, Bands> ramps = {{{10}, {17}, {24}}}) {
    constexpr int skyLight = 39;
    skyStep = std::clamp(skyStep, 0, 16);
    rain = std::clamp(rain, 0, 3);
    // Ramp coefficients are constant across all 256 albedos. Update them
    // with the panorama, never in the span loop. Cool skylight in shadows,
    // warm shafts at dusk and sodium highlights under the shop lights.
    const float daylight = skyStep * (1.f / 16);
    const float twilight = 4 * daylight * (1 - daylight) * (1 - .24f * rain);
    const float cool = .045f + .13f * (1 - daylight) + .027f * rain;
    // A soft shoulder keeps bright plaster, painted metal and neon from
    // clipping to the same solid primary. It runs only during palette updates.
    auto shoulder = [](float value) {
        if (value <= 205.f) return value;
        float excess = value - 205.f;
        return 205.f + 50.f * excess / (50.f + excess);
    };
    for (int j = 0; j < skyLight; ++j) {
        float hot = std::max(0, j - 21) * (1.f / 42);
        float l = .085f + .915f * std::min(1.f, j / 24.f);
        // Diffuse skylight in the middle of the shadow ramp. Preserve
        // black contact points and the full daylight white point.
        l += .21f * (1-daylight) * l * (1-l);
        const float q = 1-l;
        float shade = std::max(0.f, 1 - j / 22.f);
        float gold = twilight * std::clamp((j - 10) / 14.f, 0.f, 1.f);
        float r = l + 1.22f * hot - .16f * q + .145f * gold - shade * cool;
        float g = l + .51f * hot - .016f * gold + shade * .015f;
        float b = l - .11f * hot + .18f * q - .165f * gold + shade * cool;
        for (int i = 0; i < 256; ++i) {
            const auto &h = hue[i / 16];
            float v = 17 * (i % 16);
            // Row zero colours the controls and HUD portraits.
            if (!j)
                palette[i] = c565(v * h[0] * (1 + 3.66 / 42), v * h[1] * (1 + 1.53 / 42),
                                  v * h[2] * (1 - .33 / 42));
            else
                palette[j * 256 + i] = c565(shoulder(v * float(h[0]) * r + q * 6),
                                            shoulder(v * float(h[1]) * g + q * 8),
                                            shoulder(v * float(h[2]) * b + q * 13));
        }
        // Optional diffuse ramp in the otherwise black slot of each hue.
        // Keep the same skylight and dusk, but roll highlights off without
        // the red boost used for metal, lamps and painted shop fronts.
        if (matte && j) {
            float bounce = .42f * std::max(0, j - 24) / 42.f;
            float mr = l + bounce - .07f*q + .065f*gold - shade*cool*.6f;
            float mg = l + bounce + shade*.015f;
            float mb = l + bounce + .095f*q - .08f*gold + shade*cool*.6f;
            for (int k = 1; k < 16; ++k)
                palette[j*256 + k*16] = c565(matte[k][0]*mr + q*6, matte[k][1]*mg + q*8,
                                              matte[k][2]*mb + q*13);
        }
    }
    // The first colour must match the unfogged light exactly at the join.
    static_assert(Bands > 0 && Bands <= 12 && 24 % Bands == 0);
    constexpr int steps = 24 / Bands, last = steps - 1;
    for (std::size_t band = 0; band < Bands; band++)
        for (int i = 0; i < 256; i++) {
            uint16_t base = palette[std::clamp(ramps[band].light, 1, skyLight - 1) * 256 + i];
            for (int k = 0; k < steps; k++) {
                // On long ground planes a linear first step can form a
                // screen-wide stripe. Keep that step small, preserving both ends.
                const int mix = k * (ramps[band].softStart ? k : last);
                constexpr int full = last * last;
                auto component = [&](int shift, int mask) {
                    int a = (base >> shift) & mask, b = (haze >> shift) & mask;
                    return ((a * (full - mix) + b * mix + full / 2) / full) << shift;
                };
                palette[(40 + steps * band + k) * 256 + i] =
                    component(11, 31) | component(5, 63) | component(0, 31);
            }
        }

    for (int i = 0; i < 256; ++i) {
        const auto &pair = skyColors[i];
        auto sky = [&](int channel, int shift, int mask) {
            int rgb = pair[channel] * skyStep + pair[channel + 3] * (16 - skyStep);
            int mist = (haze >> shift) & mask;
            int value = (rgb * mask * (8 - rain) + mist * rain * 4080 + 16320) / 32640;
            return value << shift;
        };
        palette[skyLight * 256 + i] = sky(0, 11, 31) | sky(1, 5, 63) | sky(2, 0, 31);
    }
}

} // namespace harbour3d
