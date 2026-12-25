// Desktop example. Only the adapter at the end is host-specific.
#include <harbour3d/scene.hpp>
#include <pxa/raster.h>
#include <cstdio>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

namespace {
using namespace harbour3d;
constexpr int W = 320, H = 240;
void render(pxa::game::Frame &frame, float t) {
    const float yaw = t * .44f;
    Scene scene(frame, W, H, .91f, {{-9 * std::sin(yaw), 4.4f, -9 * std::cos(yaw)}, yaw, .20f});
    frame.clear({0xfdd1});
    // Painter-ordered sky precedes all depth-tested scenery.
    auto strip = [&](int left, int top, int right, int bottom, uint16_t color) {
        int16_t l = left * 16, r = right * 16, a = top * 16, b = bottom * 16;
        frame.quad({l, a, r, a, r, b, l, b}, {color});
    };
    for (int h = 0; h < 76; h += 2) {
        float u = std::min(1.f, h / 64.f);
        strip(0, h, W, h + 2,
              uint16_t((int(10 + 21 * u) << 11) | (int(18 + 26 * u) << 5) | int(19 - 6 * u)));
    }
    int sx = 244 + int(32 * std::sin(.5f - yaw));
    for (int h = -19; h <= 19; ++h) {
        int w = int(std::sqrt(float(400 - h * h)));
        strip(sx - w, 53 + h, sx + w, 54 + h, 0xff33);
    }
    for (int x = 0; x < W; x += 4) {
        float k = .027f * x + yaw;
        int y = 66 - int(16 * std::sin(k) + 6 * std::sin(k * 2.5f) + 2.7f * std::sin(k * 7));
        strip(x, std::min(74, y), x + 4, 94, 0x7210);
    }
    strip(0, 79, W, 119, 0x3390);
    auto ring = [&](float y, float radius, float top, float r2, uint16_t color, int sides = 12) {
        auto pos = [&](int i, float r, float h) {
            float a = 6.2831853f * i / sides;
            return P{r * std::cos(a), h, r * std::sin(a)};
        };
        for (int i = 0; i < sides; i++) {
            P face[] = {pos(i, radius, y), pos(i + 1, radius, y), pos(i + 1, r2, top), pos(i, r2, top)};
            float k = .65f + .33f * std::cos((i + .5f) * 6.2831853f / sides + 1.86f);
            auto lit = uint16_t((int((color >> 11) * k) << 11) | (int(((color >> 5) & 63) * k) << 5) |
                                int((color & 31) * k));
            scene.solid(face, lit);
        }
    };
    auto cap = [&](float y, float r, uint16_t color) {
        for (int i = 0; i < 12; ++i) {
            auto edge = [&](int j) {
                return P{r * std::cos(j * .52359878f), y, r * std::sin(j * .52359878f)};
            };
            P tri[] = {{0, y, 0}, edge(i), edge(i + 1)};
            scene.solid(tri, color);
        }
    };
    // Rows share their edges as the swell passes the breakwater.
    // A camera-aligned patch extends into the horizon. Sample the height
    // in world coordinates to prevent the waves rotating with the lens.
    for (int z = 0; z < 27; ++z) {
        auto water = [&](int x, int j) {
            float far = 3 + .38f * j + .00011f * j * j * j * j, side = x * .107f * far;
            float wx = side * scene.camera.c + (far - 9) * scene.camera.s;
            float wz = -side * scene.camera.s + (far - 9) * scene.camera.c;
            return P{wx, .056f * std::sin(t * 3 + wz * 2.2f + wx * .49f), wz};
        };
        for (int x = -7; x < 7; ++x) {
            P face[] = {water(x, z), water(x + 1, z), water(x + 1, z + 1), water(x, z + 1)};
            float glint = std::sin(x * 12.45f + z * 23.73f + t * 1.85f);
            uint16_t col = uint16_t(0x198e + 32 * int(3 + z * .56f + 2 * glint));
            if (x >= 2 && x < 4 && z > 13 && glint > .52f)
                col = 0xfd6d;
            scene.solid(face, col);
        }
    }
    ring(-.25f, 2.21f, .54f, 2.1f, 0x8c73);
    cap(.54f, 2.1f, 0xad54);
    ring(.54f, 1.16f, .85f, 1.15f, 0x4269);
    cap(.85f, 1.15f, 0x6b6d);
    for (int i = 0; i < 5; i++)
        ring(.85f + .64f * i, 1.04f - .084f * i, 1.49f + .64f * i, .956f - .084f * i,
             i % 2 ? 0xf206 : 0xffdb);
    ring(4.05f, .69f, 4.19f, .9f, 0x3230);
    cap(4.19f, .9f, 0x432c);
    ring(4.19f, .53f, 4.85f, .53f, 0xff82);
    for (int i = 0; i < 8; i++) {
        float a = i * .78539816f;
        auto post = [&](float r, float h) {
            return P{.555f * std::cos(a + r), h, .555f * std::sin(a + r)};
        };
        P frame[] = {post(-.06f, 4.19f), post(.06f, 4.19f), post(.06f, 4.85f), post(-.06f, 4.85f)};
        scene.solid(frame, 0x2186);
    }
    ring(4.85f, .78f, 5.31f, .086f, 0xda07);
    ring(5.31f, .06f, 5.67f, .056f, 0x1966);
}
uint16_t pixels[W * H], depth[W * H];
pxa_raster_resources_t resources{};
pxa_raster_target_t target{pixels, depth, W, W, W, H, 0, PXA_RASTER_SCRATCH_DEPTH16};
} // namespace

// Use the actual PXA command decoder and software rasterizer, without a board.
namespace pxa {
Result<void> Transport::close(uint64_t) noexcept { return {}; }
Result<uint32_t> Transport::io(uint64_t, uint32_t op, std::span<std::byte> bytes) noexcept {
    if (op != 0x101)
        return std::unexpected(Error::invalid_argument);
    auto data = reinterpret_cast<const uint8_t *>(bytes.data());
    pxa_raster_draw_list_view_t list{};
    pxa_raster_rejection_t reject{};
    if (int err = pxa_raster_validate_draw_list_detailed(data, bytes.size(), &target, &resources, &list,
                                                         &reject)) {
        std::fprintf(stderr, "Rejected draw list %d at %u (reason %d)\n", err, reject.command_index,
                     reject.reason);
        return std::unexpected(Error::invalid_argument);
    }
    pxa_raster_telemetry_t stats{};
    pxa_raster_execute_draw_list(data, &list, &target, &resources, &stats);
    return uint32_t(bytes.size());
}
} // namespace pxa
int main(int argc, char **argv) {
    pxa::Transport transport;
    pxa::game::RenderInfo info{};
    static uint16_t palette[256]{};
    resources.palette = palette;
    resources.palette_light_levels = 1;
    resources.capabilities = info.capabilities = 0xffffffff;
    info.max_draw_bytes = 49152;
    pxa::game::Renderer renderer(transport, 1, info);
    pxa::game::DrawBuffer<49152> buffer;
    harbour3d::Clock<> clock;
    float t = 0;
    for (int i = 0; i < 36; i++) {
        clock.tick(33333, [&](float step) { t += step; });
        auto f = renderer.frame(buffer);
        render(f, t);
        if (auto result = f.submit(); !result) {
            std::fprintf(stderr, "Frame %d failed (%d), %zu bytes\n", i, int(result.error()),
                         f.bytes_used());
            return 1;
        }
        if (std::count_if(std::begin(depth), std::end(depth), [](auto d) { return d != 0; }) < 2000) {
            std::fprintf(stderr, "Frame %d has insufficient depth coverage\n", i);
            return 1;
        }
    }
    if (argc > 1) {
        FILE *out = std::fopen(argv[1], "wb");
        if (!out)
            return 2;
        std::fprintf(out, "P6\n%d %d\n255\n", W, H);
        for (auto p : pixels) {
            std::fputc((p >> 11) * 255 / 31, out);
            std::fputc(((p >> 5) & 63) * 255 / 63, out);
            std::fputc((p & 31) * 255 / 31, out);
        }
        if (std::fclose(out))
            return 3;
    }
    std::puts("36 frames rendered by PXA");
}
