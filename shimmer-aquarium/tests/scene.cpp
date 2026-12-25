// Exercise the actual Guest encoder and Host command validator outside the simulator.
#include "../view.hpp"
#include "../pages.hpp"
#include "../hud.hpp"
#include <pxa/raster.h>
#include <cassert>
#include <cstdio>
#include <vector>

static pxa_raster_resources_t resources{};
static pxa_raster_target_t target{};
static uint16_t colors[bay::Materials::rows * 256];
static unsigned peak = 0;
static unsigned partialChecks = 0;
static std::vector<uint8_t> masks[48];
namespace pxa {
Result<void> Transport::close(uint64_t) noexcept { return {}; }
Result<uint32_t> Transport::io(uint64_t, uint32_t op, std::span<std::byte> bytes) noexcept {
    if (op == 0x100) {
        if (uint8_t(bytes[8]) == 2) {
            unsigned slot = uint8_t(bytes[9]);
            auto &mask = masks[slot];
            auto pixels = reinterpret_cast<const uint8_t *>(bytes.data() + 20);
            mask.assign(pixels, pixels + bytes.size() - 20);
            resources.textures[slot] = {mask.data(), wire::get16(bytes.data() + 12),
                                        wire::get16(bytes.data() + 14)};
        } else if (uint8_t(bytes[8]) == 4) {
            auto &t = resources.textures[uint8_t(bytes[9])];
            auto &mask = masks[uint8_t(bytes[9])];
            int width = wire::get16(bytes.data() + 12), height = wire::get16(bytes.data() + 14);
            assert(width <= t.width && height <= t.height && bytes.size() == 20 + size_t(width * height));
            for (int j = 0; j < height; ++j)
                std::memcpy(mask.data() + j * t.width, bytes.data() + 20 + j * width, width);
        } else {
            assert(bytes.size() == sizeof(colors) + 20);
            std::memcpy(colors, bytes.data() + 20, sizeof(colors));
        }
    } else {
        assert(op == 0x101);
        auto data = reinterpret_cast<const uint8_t *>(bytes.data());
        pxa_raster_draw_list_view_t list{};
        pxa_raster_rejection_t reject{};
        if (int err = pxa_raster_validate_draw_list_detailed(data, bytes.size(), &target, &resources, &list,
                                                             &reject)) {
            std::fprintf(stderr, "Rejected %d at %u, reason %d\n", err, reject.command_index, reject.reason);
            return std::unexpected(Error::invalid_argument);
        }
        peak = std::max(peak, unsigned(bytes.size()));
        bool partial = data[PXA_RASTER_DRAW_HEADER_BYTES] != PXA_RASTER_RECORD_CLEAR_RGB565;
        if (list.frame_id % 60 == 1 || (partial && list.frame_id % 17 == 0)) {
            pxa_raster_telemetry_t stats{};
            size_t count = size_t(target.stride_pixels) * target.height;
            if (partial) {
                assert(!target.depth_pixels);
                std::fill_n(target.pixels, count, 0xf81f);
            }
            pxa_raster_execute_draw_list(data, &list, &target, &resources, &stats);
            assert(stats.covered_pixels > 1000);
            if (partial) {
                // Rotating buffers can contain unrelated pixels. A wrong
                // inset or a T-junction must not leak the previous frame.
                std::vector<uint16_t> cleared(count, 0x0843);
                auto reference = target;
                reference.pixels = cleared.data();
                pxa_raster_execute_draw_list(data, &list, &reference, &resources, &stats);
                assert(std::equal(cleared.begin(), cleared.end(), target.pixels));
                ++partialChecks;
            }
        }
    }
    return uint32_t(bytes.size());
}
} // namespace pxa

using namespace bay;
int main() {
    // Non-integral downsampling must preserve cell edges, even in-place.
    std::array<uint8_t, 50> cells{};
    for (int j = 0; j < 5; ++j)
        for (int i = 0; i < 5; ++i)
            cells[j * 10 + i + 5] = 255;
    assert(harbour3d::CoverageAtlas::reduce(cells, 2, 1, 5, 3));
    for (int i = 0; i < 18; ++i)
        assert(cells[i] == (i % 6 >= 3 ? 255 : 0));
    assert(!harbour3d::CoverageAtlas::reduce(cells, 2, 1, 3, 5));
    assert(!harbour3d::CoverageAtlas::reduce(cells, 2, 2, 5, 3));
    std::array<uint8_t, 208> panel{};
    assert((harbour3d::PanelCoverage{5, 9}.bake(panel, 1.f) == false));
    assert((harbour3d::PanelCoverage{4, 10}.bake(panel, 1.f)));
    assert(panel[0] == 0 && panel[4] == 233 && panel[13] == 126);
    assert((harbour3d::PanelCoverage{4, 10}.bake(panel, 1.f, 255)));
    assert(panel[4] == 255 && panel[13] == 126);
    pxa::Transport transport;
    pxa::game::RenderInfo info{};
    resources.palette = colors;
    resources.palette_light_levels = Materials::rows;
    resources.capabilities = info.capabilities = 0xffffffff;
    info.max_draw_bytes = 49152;
    pxa::game::Renderer r(transport, 1, info);
    alignas(8) pxa::game::DrawBuffer<49152> buffer;
    Materials mat;
    FILE *in = std::fopen("assets/garden.bin", "rb");
    assert(in);
    assert(std::fread(mat.rgb.data(), 1, mat.rgb.size(), in) == mat.rgb.size());
    std::vector<uint8_t> textures[48];
    for (int i = 0; i < int(std::size(pages)); i++) {
        auto &p = textures[pages[i].slot];
        p.resize(pages[i].width * pages[i].height);
        assert(std::fread(p.data(), 1, p.size(), in) == p.size());
        resources.textures[pages[i].slot] = {p.data(), uint16_t(pages[i].width), uint16_t(pages[i].height)};
    }
    assert(std::fgetc(in) == EOF);
    std::fclose(in);
    assert(Materials::patterns(r, buffer.bytes()));
    for (auto index : textures[39])
        assert(index >= 67 && index <= 84);
    for (int slot : {2, 12, 13, 20, 29, 37, 38, 40})
        for (auto index : textures[slot])
            assert((index < 43 || index > 84) && index < 248);
    View view;
    Tank tank;
    tank.stock();
    view.layout(800, 480, 0, 0, false);
    for (int i = -16; i <= 16; i++) {
        view.yaw = i * Shoal::PI / 8;
        view.pitch = .045f + (i + 16) * 1.19f / 32;
        view.zoom = .85f + (i + 16) * .75f / 32;
        auto q = view.at({1.75f, view.bed(1.75f, .83f), .83f});
        auto p = view.point(q.x, q.y, true);
        assert(std::abs(p.x - 1.75f) < .01f && std::abs(p.z - .83f) < .01f);
    }
    view.resetCamera();
    {
        Tank delivery;
        View camera;
        camera.layout(720, 1280, 0, 0, false);
        for (int kind = 0; kind < 3; ++kind) {
            camera.menu = 2;
            camera.pick = kind;
            assert(camera.tap(delivery, 360, 610));
            auto &pet = delivery.pets[kind];
            assert(camera.creature(pet, kind).y > View::rimY);
            pet.entryLeft = settleTime;
            assert(std::abs(camera.creature(pet, kind).y - View::waterY) < .0001f);
        }
        camera.menu = 0;
        camera.pick = 1;
        assert(camera.tap(delivery, 360, 640));
        auto &fish = delivery.school.fish[0];
        assert(camera.entryY(fish.y, fish.entryLeft) > View::rimY);
        Tank saved;
        assert(saved.restore(delivery.snapshot(100), 100));
        assert(saved.school.fish[0].entryLeft == 0 && saved.pets[0].entryLeft == 0);
        for (int j = 0; j < 64; ++j)
            delivery.step(1.f / 30);
        assert(fish.entryLeft == 0 && delivery.pets[1].entryLeft == 0);
        assert(camera.creature(delivery.pets[0], 0).y < View::waterY);
    }
    {
        View test;
        test.layout(480, 854, 0, 0, false);
        test.pitch = .89f;
        test.rippleAt = 0;
        test.now = .64f;
        test.prepareWave(r, buffer.bytes());
        auto patch = test.waveMask;
        assert(patch.width && patch.source_width && patch.source_height && test.waveReady);
        auto sample = masks[View::waveSlot.slot];
        assert(*std::max_element(sample.begin(), sample.end()) > 80);
        assert(std::count_if(sample.begin(), sample.end(), [](uint8_t alpha) {
            return alpha > 8 && alpha < 80;
        }) > 100);
        test.now += .08f;
        test.prepareWave(r, buffer.bytes());
        assert(masks[View::waveSlot.slot] != sample);
        test.now = test.waveLife;
        test.prepareWave(r, buffer.bytes());
        assert(!test.waveMask.width);
        test.now = .44f;
        test.wild = true;
        test.prepareWave(r, buffer.bytes());
        assert(!test.waveMask.width);
    }
    auto home = view.at({1, 2, 1});
    for (int i = 0; i < 4; ++i)
        view.orbit(view.yaw, view.pitch, -view.w * .5f, 0);
    assert(std::abs(home.x - view.at({1, 2, 1}).x) < .001f);
    view.orbit(0, View::homePitch, view.w * .25f, view.h * .25f);
    assert(view.yaw > 0 && view.pitch > View::homePitch);
    view.orbit(view.yaw, view.pitch, -view.w * .25f, -view.h * .25f);
    assert(!view.moved());
    view.orbit(0, View::homePitch, -view.w * .5f, view.h);
    assert(view.moved() && view.pitch == 1.24f);
    assert(!view.tap(tank, view.w * .5f + 40 * view.unit, view.top + 31 * view.unit) && view.zoom > 1);
    assert(!view.tap(tank, view.w * .5f, view.top + 31 * view.unit) && !view.moved());
    assert(!view.tap(tank, view.w * .5f, view.top) && view.ecology);
    for (int i = 0; i <= tank.other; i++) {
        assert(!view.tap(tank, view.w * .5f + 66 * view.unit, view.top + 33 * view.unit));
        assert(view.observedGroup == 2 && view.observedIndex == i % tank.other);
    }
    auto crown = view.location(tank, 1, 0);
    assert(!view.tap(tank, crown.x, crown.y) && view.observedGroup == 1);
    assert(!tank.school.crumbs);
    assert(!view.tap(tank, view.w * .5f, view.top) && !view.ecology);
    tank.time = 17 * 30;
    for (int hours : {18, 0, 6, 12}) {
        assert(view.tap(tank, view.w / 2 - view.edge() + 18 * view.unit, view.top));
        assert(tank.time == hours * 30);
    }
    view.orbit(0, View::homePitch, -view.w * .33f, view.h * .17f);
    float tankYaw = view.yaw, tankPitch = view.pitch;
    view.explore(tank);
    auto hit = view.location(view.creek, 0, 0);
    view.tap(tank, hit.x, hit.y);
    assert(view.casts == 4 && !view.settle(tank));
    view.now += .4f;
    assert(view.settle(tank) && view.caught == 1 && tank.school.count == 11);
    assert(!view.settle(tank) && tank.school.count == 11);
    view.tap(tank, view.w * .5f + 50 * view.unit, view.dock);
    assert(!view.wild && view.yaw == tankYaw && view.pitch == tankPitch);
    view.resetCamera();
    for (int g = 0; g < 4; g++)
        for (int i = 0; i < 25; i++)
            tank.place(g, i % Tank::choices[g], (i % 8 - 4) * .87f, 1.4f + i % 4, (i % 5 - 2) * .5f, true);
    int dims[][2] = {{296, 240}, {800, 480}, {480, 854}, {720, 1280}, {412, 412}};
    for (auto &dim : dims) {
        auto w = dim[0], h = dim[1];
        view.layout(w, h, 0, 0, w == h);
        Hud hud{view.unit};
        assert(hud.width(U"10:08") == hud.width(U"23:51"));
        assert(hud.width(U"鱼群") == hud.width(U"水草"));
        assert(hud.width(U"23:59") < 46 * view.unit);
        assert(hud.width(U"999") + hud.icon(1) + 4 * view.unit < 54 * view.unit);
        for (int group = 0; group < 4; group++)
            for (int k = 0; k < Tank::choices[group]; ++k)
                assert(hud.width(Tank::names[group][k]) < view.itemWidth(group));
        for (int i = 16; i < 20; i++) {
            std::memcpy(buffer.bytes().data() + 20, textures[i].data(), textures[i].size());
            assert(Hud{view.unit}.prepare(r, buffer.bytes(), i));
        }
        std::vector<uint16_t> pixels(w * h), depth(w * h);
        target = {pixels.data(), depth.data(), uint32_t(w), uint32_t(w),
                  uint16_t(w),   uint16_t(h),  0,           PXA_RASTER_SCRATCH_DEPTH16};
        if (view.ordered()) {
            target.depth_pixels = nullptr;
            target.scratch_mode = PXA_RASTER_SCRATCH_NONE;
        }
        view.explore(tank);
        assert(mat.light(r, buffer.bytes(), 320));
        auto creekFrame = r.frame(buffer);
        view.draw(creekFrame, tank);
        assert(creekFrame.submit());
        view.wild = false;
        for (int n = 0; n < 480; n++) {
            if (n % 80 == 0) {
                for (auto &p : tank.pets) {
                    p.kind = n / 80 % 3;
                    p.age = 180;
                }
                for (auto &p : tank.decor)
                    p.kind = (n / 160) % 3;
                for (auto &p : tank.plants) {
                    p.kind = n / 80 % 3;
                    p.age = 360;
                }
                for (auto &p : tank.school.fish)
                    p.kind = 2;
            }
            view.fastWater = (n % 2 == 1);
            view.yaw = std::remainder(n * .103f, Shoal::TWO_PI);
            view.pitch = .644f + .596f * std::sin(n * .074f);
            view.zoom = 1.225f + .375f * std::cos(n * .071f);
            view.ecology = n % 11 == 0;
            view.menu = view.ecology ? -1 : (n / 7) % 5;
            view.observedGroup = n % 3;
            view.observedIndex = 0;
            view.now += 1.f / 30;
            if (n % 30 == 0)
                for (int i = 0; i < 9; i++)
                    tank.school.feed(0, 0);
            tank.step(1.f / 30);
            tank.grow(1.f / 30);
            assert(mat.light(r, buffer.bytes(), tank.time));
            if (n % 60 == 0) {
                view.rippleAt = view.now;
                view.rippleX = (n % 120 ? .91f : 0.f) * view.glassX();
                view.rippleZ = (n % 120 ? -.9f : 0.f) * view.glassZ;
            }
            view.prepareWave(r, buffer.bytes());
            if (n % 60 == 54)
                assert(!view.waveMask.width);
            auto f = r.frame(buffer);
            view.draw(f, tank);
            auto result = f.submit();
            if (!result) {
                std::fprintf(stderr, "Frame %d failed %d (%zu bytes)\n", n, int(result.error()),
                             f.bytes_used());
                return 1;
            }
        }
    }
    assert(partialChecks > 0);
    std::printf("%zu full tank frames validated. Peak %u / 49152 draw bytes.\n", 480 * std::size(dims), peak);
}
