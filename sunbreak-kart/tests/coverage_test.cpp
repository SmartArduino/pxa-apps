// Standalone white-box test for the rasterizer. Compile this file with race.cpp.
#include "../scene.cpp"
#include <array>
#include <cassert>

using namespace coast;
namespace {
constexpr int w = 53, h = 37;
struct FlatTriangle {
    Screen a, b, c;
    uint16_t color;
};
Screen point(float x, float y, float q) { return {x, y, q, 0, 0}; }
float side(Screen a, Screen b, float x, float y) { return (b.x - a.x) * (y - a.y) - (b.y - a.y) * (x - a.x); }
bool contains(const FlatTriangle &t, float x, float y) {
    const float ab = side(t.a, t.b, x, y), bc = side(t.b, t.c, x, y), ca = side(t.c, t.a, x, y);
    return std::min({ab, bc, ca}) > 0 || std::max({ab, bc, ca}) < 0;
}
void run(int samples, bool reverse) {
    // Fractional endpoints avoid ties with the reference point-in-triangle test.
    // Include a long shallow diagonal, a subpixel sliver and intersecting solids.
    std::array<FlatTriangle, 4> mesh{{
        {point(-6.13f, 3.31f, 1600), point(58.26f, 26.61f, 1600), point(13.39f, 31.03f, 1600), 0xb6bd},
        {point(22.13f, -4.47f, 1700), point(40.37f, 36.43f, 1700), point(19.39f, 38.14f, 1700), 0xfa89},
        {point(-2.13f, 33.02f, 1800), point(54.64f, 8.13f, 1800), point(45.47f, 12.62f, 1800), 0x4efb},
        {point(2.33f, 13.47f, 1400), point(53.87f, -2.09f, 1400), point(53.22f, 30.31f, 1400), 0x31d4},
    }};
    if (reverse)
        std::reverse(mesh.begin(), mesh.end());
    std::array<uint16_t, w * h> pixels{};
    view.w = w;
    view.h = h;
    view.pixels = pixels.data();
    view.color_stride = w;
    view.zbuf = depth;
    std::fill_n(depth, w * h, 0);
    coverage_samples = samples;
    reset_edges(w * h);
    for (const auto &t : mesh)
        triangle(t.a, t.b, t.c, {t.color});
    constexpr Atmosphere clear{0, 20, 100, 0};
    for (int i = 0; i < edge_count; i++) {
        auto &p = edge_pixels[i];
        if (p.position != unused_edge)
            pixels[p.position] = resolve_samples(p, pixels[p.position], clear);
    }
    assert(!edge_overflow);
    int partial = 0, full = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            int r = 0, g = 0, b = 0;
            std::array<uint16_t, 4> colors{};
            for (int lane = 0; lane < 4; lane += samples == 4 ? 1 : 3) {
                int nearest = 0;
                for (const auto &t : mesh) {
                    if (t.a.q >= nearest &&
                        contains(t, x + ((lane & 1) ? .75f : .25f), y + ((lane & 2) ? .75f : .25f))) {
                        nearest = int(t.a.q);
                        colors[lane] = t.color;
                    }
                }
                r += colors[lane] >> 11;
                g += (colors[lane] >> 5) & 63;
                b += colors[lane] & 31;
            }
            uint16_t expected = uint16_t(((r + samples / 2) / samples << 11) | ((g + samples / 2) / samples << 5) |
                                         (b + samples / 2) / samples);
            assert(pixels[y * w + x] == expected);
            partial += expected != colors[0];
            full += expected != 0 && expected == colors[0];
        }
    assert(partial > 30 && full > 250);
}
void fog_and_edge_reuse() {
    const auto &air = atmospheres[0];
    constexpr auto red = rgb(0xe89757);
    assert(air.blend(red, 0) == red);
    assert(air.blend(red, 64) == air.color);
    assert(air.surface(red, 6000) == red);
    assert(air.surface(red, 450) != air.surface(red, 900));
    assert(air.surface(red, 380) == air.surface(red, 150));
    for (unsigned i = 1; i < fog_depth_bins; ++i)
        assert(air.strength[i] <= air.strength[i - 1]);

    reset_edges(w * h);
    auto *edge = acquire_edge(13);
    edge->z[0] = 600;
    edge->z[1] = 100;
    supersede_edges(13, 500);
    assert(edge_indices[13] != 0 && edge->z[0] == 600 && !edge->z[1]);
    supersede_edges(13, 600);
    assert(edge->position == unused_edge && !edge_indices[13]);
    assert(acquire_edge(24) == edge && edge->position == 24 && edge_count == 1);
    for (auto z : edge->z) assert(!z);
}
} // namespace
int main() {
    fog_and_edge_reuse();
    for (int samples : {2, 4})
        for (bool reverse : {false, true})
            run(samples, reverse);
}
