#include "district_reader.hpp"
#include "street_reader.hpp"
#include "../scene.hpp"
#include "../surface_sampling.hpp"
#include "../touch.hpp"
#include "../rig.hpp"
#include "../rain_cover.hpp"
#include "../ground_shadow.hpp"
#include "../sound_events.hpp"
#include <pxa/raster.h>
#include <png.h>
#include <cassert>
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <chrono>
namespace {
uint16_t color[320 * 240], depth[320 * 240], palette[64 * 256];
uint8_t images[48][256 * 256];
pxa_raster_resources_t assets{};
pxa_raster_target_t target{color, depth, 320, 320, 320, 240, 0, PXA_RASTER_SCRATCH_DEPTH16};
unsigned peak, frameBytes;
pxa_raster_telemetry_t stats{};
bool checkWorkers;
unsigned workerFrames;
unsigned shadowUploads;
void compareWorkers(const uint8_t *data, const pxa_raster_draw_list_view_t &list,
                    const pxa_raster_telemetry_t &full) {
    static uint16_t rgb[854 * 480], z[854 * 480];
    assert(size_t(target.width)*target.height <= std::size(rgb));
    assert(target.stride_pixels == target.width && target.depth_stride_pixels == target.width);
    const auto bytes = target.width * target.height * sizeof(uint16_t);
    auto copy = target;
    copy.pixels = rgb;
    copy.depth_pixels = z;
    const uint16_t split = target.height / 4 + workerFrames * 47 % (target.height / 2);
    for (auto run : {pxa_raster_execute_draw_list_rows, pxa_raster_execute_transient_depth_rows}) {
        // These scene frames clear their targets. Poison colour to catch holes.
        std::memset(rgb, 0x5a, sizeof(rgb));
        pxa_raster_telemetry_t top{}, bottom{};
        run(data, &list, &copy, &assets, split, target.height, &bottom);
        run(data, &list, &copy, &assets, 0, split, &top);
        assert(top.covered_pixels + bottom.covered_pixels == full.covered_pixels);
        assert(!std::memcmp(rgb, target.pixels, bytes));
        if (run == pxa_raster_execute_draw_list_rows)
            assert(!std::memcmp(z, target.depth_pixels, bytes));
    }
    ++workerFrames;
}
void capture(const char *filename) {
    static unsigned char rgb[854 * 480 * 3];
    // The default test panel is 320x240, with a padded pitch in fast mode.
    // Use the same integer scanout as PXA. A custom target is a raw surface.
    unsigned zoom = target.pixels == color ? pxa_surface_fit_scale(target.width,target.height,320,240) : 1;
    unsigned width = target.width*zoom, height = target.height*zoom;
    assert(zoom && size_t(width)*height <= sizeof(rgb)/3 && target.width <= target.stride_pixels);
    if (target.pixels == color) assert(width==320 && height==240);
    for (unsigned y = 0; y < height; ++y) for (unsigned x = 0; x < width; ++x) {
        unsigned i = y*width+x;
        auto c = target.pixels[y/zoom*target.stride_pixels+x/zoom];
        rgb[i * 3] = (c >> 11) * 255 / 31;
        rgb[i * 3 + 1] = ((c >> 5) & 63) * 255 / 63;
        rgb[i * 3 + 2] = (c & 31) * 255 / 31;
    }
    png_image img{};
    img.version = PNG_IMAGE_VERSION;
    img.width = width;
    img.height = height;
    img.format = PNG_FORMAT_RGB;
    assert(png_image_write_to_file(&img, filename, 0, rgb, 0, nullptr));
}
} // namespace
namespace pxa {
Result<void> Transport::close(uint64_t) noexcept {
    return {};
}
Result<uint32_t> Transport::io(uint64_t, uint32_t op, std::span<std::byte> bytes) noexcept {
    auto data = reinterpret_cast<const uint8_t *>(bytes.data());
    if (op == 0x100) {
        pxa_raster_upload_view_t u{};
        assert(!pxa_raster_decode_upload(data, bytes.size(), &u));
        if (u.kind == 3) {
            assert(u.payload_bytes == sizeof(palette));
            memcpy(palette, u.payload, sizeof(palette));
            assets.palette = palette;
            assets.palette_light_levels = 64;
        } else if (u.kind == 4) {
            auto &image = assets.textures[u.slot];
            if (u.slot == tide::SHADOW) ++shadowUploads;
            const bool compass = u.slot==tide::MAP && u.origin_x==tide::chipU &&
                u.origin_y>=tide::bearingY && u.origin_y+u.height<=tide::bearingY+48 &&
                u.width==2*u.height && u.height<=24;
            assert((u.slot == tide::StreetTiles::atlas && u.width == 48 && u.height == 48) ||
                   (u.slot == tide::SHADOW && u.origin_x + u.width <= 96 &&
                    u.origin_y + u.height <= 64 && u.height <= 16) ||
                   compass || u.slot == tide::FONT || u.slot == tide::FONT2);
            assert(u.origin_x + u.width <= image.width && u.origin_y + u.height <= image.height);
            for (unsigned y = 0; y < u.height; ++y)
                memcpy(images[u.slot] + (u.origin_y + y) * image.width + u.origin_x,
                       u.payload + y * u.width, u.width);
        } else {
            assert(u.kind == 2 && u.slot < 48 && u.payload_bytes <= sizeof(images[0]));
            memcpy(images[u.slot], u.payload, u.payload_bytes);
            assets.textures[u.slot] = {images[u.slot], u.width, u.height};
        }
    } else if (op == 0x101) {
        pxa_raster_draw_list_view_t list{};
        pxa_raster_rejection_t reject{};
        int err =
            pxa_raster_validate_draw_list_detailed(data, bytes.size(), &target, &assets, &list, &reject);
        if (err)
            fprintf(stderr, "error=%d reason=%d at command %u, slot %u\n", err, reject.reason,
                    reject.command_index, reject.slot);
        assert(!err);
        pxa_raster_telemetry_t telemetry{};
        pxa_raster_execute_draw_list(data, &list, &target, &assets, &telemetry);
        if (checkWorkers)
            compareWorkers(data, list, telemetry);
        stats = telemetry;
        frameBytes = unsigned(bytes.size());
        peak = std::max(peak, frameBytes);
    }
    return uint32_t(bytes.size());
}
} // namespace pxa
static void checkRider() {
    using namespace tide;
    for (int service : {int(Minibus), int(TaxiRun), int(Medic)}) {
        for (bool leaving : {false, true}) {
            for (float heading : {0.f, detail::pi, .91f, -1.57f}) {
                for (auto p : {taxiStand, lineStops[0], Vec{32, -71}}) {
                    World w;
                    w.driving = true;
                    w.job = w.navigation = service;
                    w.leg = leaving ? (service == Minibus ? lastStop : 1) : 0;
                    w.model = service == Minibus ? CarType::Shuttle : CarType::Taxi;
                    w.player = w.car = {p, heading, 0};
                    w.prepareStop();
                    bool open = false, lifted = false;
                    Actor prior{};
                    for (int k = 1; k <= 150; ++k) {
                        w.dwell = dwellTime * k / 150;
                        Rider r = w.rider();
                        assert(r.leaving == leaving);
                        assert(std::abs(r.actor.gait) <= detail::pi + .001f);
                        assert(r.door * r.side >= 0);
                        if (k > 1)
                            assert(detail::distanceSq(prior.pos, r.actor.pos) < .15f * .15f);
                        prior = r.actor;
                        open |= std::abs(r.door) > 1;
                        rig::Pose pose;
                        pose.walk(r.actor, 0, 0, 0, 0, &r, w.model == CarType::Shuttle);
                        for (auto &b : pose.parts) {
                            auto q = b.apply({.1f, .3f, .5f});
                            assert(std::isfinite(q.x) && std::isfinite(q.y) && std::isfinite(q.z));
                        }
                        for (int foot = 0; foot < 2; foot++) {
                            auto ankle = pose.parts[5 + foot].apply({foot ? .105f : -.105f, 0, .113f});
                            // Compare to the road beneath this sole on both slopes.
                            auto at = detail::offset(r.actor.pos, r.actor.yaw, ankle.y);
                            at = detail::offset(at, r.actor.yaw + detail::pi * .5f, ankle.x);
                            float clearance = ankle.z - .113f + terrain(r.actor.pos.x, r.actor.pos.z) -
                                              terrain(at.x, at.z);
                            assert(clearance > -.008f);
                            lifted |= clearance > .22f;
                        }
                        if (r.phase > .49f && r.phase < .81f)
                            assert(std::abs(r.door) > 1.f);
                    }
                    assert(open && lifted);
                }
            }
        }
    }
}
int main(int argc, char **argv) {
    using tide::Viewport;
    for (bool rotate : {false, true}) {
        int w = rotate ? 480 : 854, h = rotate ? 854 : 480;
        auto crisp = Viewport::fit(w, h, Viewport::preferred(w, h, false));
        assert(crisp.width == w / 2 && crisp.height == h / 2);
        auto fast = Viewport::fit(w, h, 1);
        assert(fast.width == w / 4 && fast.height == h / 4);
    }
    assert(Viewport::preferred(412, 412, true) == 2);
    assert(Viewport::preferred(320, 240, false) == 1);
    checkRider();
    // Check the packed Blender shell against the collision and steering data.
    int front = 0, rear = 0;
    for (auto pt : tide::rig::coupePoints) {
        front = std::max(front, int(pt.y));
        rear = std::min(rear, int(pt.y));
    }
    assert(front == std::lround(1000 * tide::detail::carFront));
    assert(rear == -std::lround(1000 * tide::detail::carRear));
    for (int wheel = 1; wheel <= 4; ++wheel) {
        int lo = 3000, hi = -3000;
        for (auto pt : tide::rig::coupePoints)
            if (pt.part == wheel) {
                lo = std::min(lo, int(pt.y));
                hi = std::max(hi, int(pt.y));
            }
        float axle = (wheel <= 2 ? tide::detail::wheelbase : 0) - tide::detail::rearAxleOffset;
        assert(lo < hi && std::abs((lo + hi) * .0005f - axle) < .001f);
    }
    pxa::Transport transport;
    pxa::game::RenderInfo info{};
    assets.capabilities = info.capabilities = 0xffffffff;
    info.max_draw_bytes = 49152;
    info.max_textures = 48;
    info.max_texture_dimension = 256;
    pxa::game::Renderer renderer(transport, 1, info);
    // Diagnostic palettes contain numeric U/V coordinates, not colours.
    // Read them before the colour resolve using the legacy capability set.
    auto baselineInfo = info;
    baselineInfo.capabilities &= ~PXA_RASTER_CAP_DEPTH_EDGE_AA;
    pxa::game::Renderer unfiltered(transport, 2, baselineInfo);
    pxa::game::DrawBuffer<49152> commands;
    assert(tide::upload(renderer, commands.bytes()));
    streetTest::exercise(renderer, commands.bytes());
    tide::World w;
    tide::View v;
    v.scale = 2;
    int lastSky = 16, atlasScale = 2;
    float atlasUnit = 2;
    // The same hour can be shown dry, in rain, then dry again. A cached
    // daylight step alone used to leave the previous sky in the next shot.
    {
        static uint8_t dry[256 * 128];
        uint16_t ui[256], clearSky[256];
        auto *sky = palette + tide::skyLight * 256;
        std::memcpy(clearSky, sky, sizeof(clearSky));
        std::memcpy(dry, images[tide::SKYLINE], sizeof(dry));
        std::memcpy(ui, palette, sizeof(ui));
        tide::syncSky(renderer, commands.bytes(), 1.f, lastSky, 3);
        assert(!std::memcmp(dry, images[tide::SKYLINE], sizeof(dry)));
        assert(std::memcmp(clearSky, sky, sizeof(clearSky)));
        assert(!std::memcmp(ui, palette, sizeof(ui)));
        tide::syncSky(renderer, commands.bytes(), 1.f, lastSky, 0);
        assert(!std::memcmp(dry, images[tide::SKYLINE], sizeof(dry)));
        assert(!std::memcmp(clearSky, sky, sizeof(clearSky)));
        for (int y = 0; y < 64; ++y)
            assert(dry[y * 256] == dry[(y + 64) * 256 + 255]);
        // Sunset warms the lit ramp without tinting the HUD. Night shadows
        // keep blue skylight, and a return to noon restores the same rows.
        auto neutral = palette[24 * 256 + 136], shade = palette[9 * 256 + 136];
        tide::syncSky(renderer, commands.bytes(), .5f, lastSky, 0);
        auto dusk = palette[24 * 256 + 136];
        assert((dusk >> 11) > (neutral >> 11) && (dusk & 31) < (neutral & 31));
        assert(!std::memcmp(ui, palette, sizeof(ui)));
        tide::syncSky(renderer, commands.bytes(), 0.f, lastSky, 0);
        assert((palette[9 * 256 + 136] & 31) > (shade & 31));
        tide::syncSky(renderer, commands.bytes(), 1.f, lastSky, 0);
        assert(palette[24 * 256 + 136] == neutral && palette[9 * 256 + 136] == shade);
        // Verify the two inset edges used by the raster, after palette
        // quantisation, tile decompression and in-place atlas expansion.
        const auto &port = assets.textures[tide::SHADOW];
        assert(port.width == tide::shadowWidth && port.height == tide::shadowHeight);
        for (int k = 0; k <= tide::WHEELDOOR - tide::TREADPLATE; ++k) {
            auto at = [&](int x, int y) {
                return images[tide::SHADOW][(tide::portV(k) + y) * port.width + tide::portU(k) + x];
            };
            constexpr int end = tide::portSize - 2;
            for (int i = 1; i <= end; ++i) {
                for (int j = 1; j <= end; ++j)
                    assert(at(i, j) != 0);
                if (k <= 3 || tide::TREADPLATE + k == tide::BEDCOVER ||
                    tide::TREADPLATE + k == tide::COUNTERTOP) {
                    assert(at(1, i) == at(end, i));
                    assert(at(i, 1) == at(i, end));
                }
            }
        }
        // Both prelit shop charts and both mips are live even before the
        // first street page arrives. No gutter or transparent floor sample.
        for (auto mat : {tide::QUARTER,tide::FRONTAGE}) {
            auto &image = assets.textures[mat];
            assert(image.width == 240 && image.height == 200);
            bool occupied[200][240]{};
            auto region = [&](int x0, int y0, int span, int rows) {
                for (int y=y0; y<y0+rows; ++y)
                    for (int x=x0; x<x0+span; ++x) {
                        assert(x >= 0 && y >= 0 && x < 240 && y < 200 && !occupied[y][x]);
                        occupied[y][x] = true;
                        assert(images[mat][y*240+x] & 15);
                    }
            };
            for (int level=0; level<3; ++level) {
                int x0 = level ? 160 : 0, y0 = level == 2 ? 100 : 0;
                region(x0,y0,160>>level,200>>level);
                // The shared edge must not shift towards either panel.
                for (int j=1; j<4; ++j) {
                    pxa::game::Vertex edge[2]{};
                    edge[0].u_q4 = edge[1].u_q4 = j*640;
                    edge[0].v_q4 = 640;
                    edge[1].v_q4 = 1280;
                    tide::Sampling::shop(mat,j*640,level).apply(edge,2);
                    for (int k=0; k<2; ++k) {
                        assert(edge[k].u_q4 == x0*16 + ((j*640)>>level));
                        assert(edge[k].v_q4 == y0*16 + (((k+1)*640)>>level));
                    }
                }
                for (int i=0; i<(mat == tide::QUARTER ? 5 : 4); ++i) {
                    using Island = tide::ShopIsland;
                    int x=Island::x(i,level), y=Island::y(i,level), side=24>>level;
                    region(x,y,side,side);
                    int base = (Island::start+24*i)*16;
                    pxa::game::Vertex corners[2]{};
                    corners[0].u_q4=base+16; corners[0].v_q4=16;
                    corners[1].u_q4=base+23*16; corners[1].v_q4=23*16;
                    tide::Sampling::shop(mat,base+16,level).apply(corners,2);
                    for (auto &p : corners) {
                        assert(p.u_q4 >= x*16+10 && p.u_q4 <= (x+side)*16-10);
                        assert(p.v_q4 >= y*16+10 && p.v_q4 <= (y+side)*16-10);
                    }
                }
            }
        }
        // Centre a steep perspective triangle above the old page midpoint.
        // Repeating by the logical height instead of the physical upload
        // used to pull skin and black bands into the hair chart.
        for (auto slot : {tide::GLASS, tide::TYRE}) {
            const auto &page = assets.textures[slot];
            for (int v : {132, 174, 221}) {
                pxa::game::Vertex corners[3]{};
                for (int j=0; j<3; ++j) {
                    corners[j].u_q4 = (145+j)*16;
                    corners[j].v_q4 = (v+j)*16;
                    corners[j].depth_q8 = 256+j*432;
                }
                tide::centerUV(slot, corners, 3);
                for (int j=0; j<3; ++j) {
                    assert(((145+j)*16 - corners[j].u_q4) % (page.width*16) == 0);
                    assert(((v+j)*16 - corners[j].v_q4) % (page.height*16) == 0);
                }
            }
        }
        // Check the actual upload, including the in-place PANEL downsample.
        for (auto page : tide::signMips) {
            int width = tide::tileSize(page.source) / 2;
            int height = page.source == tide::PANEL ? 48 : width;
            assert(page.x >= 64 && page.x + width <= tide::detailWidth);
            assert(page.y + height <= tide::detailHeight);
            for (int row = 0; row < height; ++row) {
                const auto *line = images[page.atlas] + (page.y + row) * tide::detailWidth + page.x;
                assert(std::find(line, line + width, 0) == line + width);
            }
        }
    }
    // Test the exported vertices as well as the hinge. The stand must
    // clear the road, crank and tyre even at a standstill in the saddle.
    {
        using namespace tide;
        rig::Pose pose;
        World::Roadster bike{};
        for (bool riding : {true, false}) {
            bike.riding = riding;
            pose.roadster(bike);
            float low = 1, outside = 0;
            for (const auto &v : rig::bicyclePoints) {
                if (v.part != 6)
                    continue;
                auto q = pose.parts[6].apply({v.x * .001f, v.y * .001f, v.z * .001f});
                low = std::min(low, q.z);
                outside = std::max(outside, -q.x);
                assert(q.x < -.03f);
                if (riding && v.z < 100)
                    assert(q.y < -.60f);
            }
            assert(riding ? low > .28f && outside < .15f : low < .01f && outside > .24f);
        }
    }
    // Check the exported soles through two handoffs. At least one foot
    // supports the rider and planted feet must not slide in world space.
    {
        using namespace tide;
        World::Roadster b{};
        b.riding = true;
        b.speed = -.88f;
        b.walkBack = 1;
        float highest[2]{}, previous[2]{};
        for (int frame = 0; frame < 100; ++frame) {
            b.stepPhase = frame * .01f;
            rig::Pose rider;
            rider.cycle(b);
            int planted = 0;
            for (int i = 0; i < 2; ++i) {
                const auto &foot = rider.parts[5 + i];
                float sole = 1, inner = 1;
                for (const auto &v : rig::courierPoints) {
                    if (v.part != i + 5)
                        continue;
                    auto p = foot.apply({v.x * .001f, v.y * .001f, v.z * .001f});
                    sole = std::min(sole, p.z);
                    inner = std::min(inner, std::abs(p.x));
                }
                assert(sole > -.002f && inner > .16f);
                highest[i] = std::max(highest[i], sole);
                int phase = (frame + 50 * i) % 100;
                float groundY = foot.offset.y - b.stepPhase * b.stride;
                if (phase <= 54) {
                    ++planted;
                    assert(sole < .008f);
                    if (frame && phase)
                        assert(std::abs(groundY - previous[i]) < .0002f);
                }
                previous[i] = groundY;
            }
            assert(planted >= 1);
        }
        assert(highest[0] > .075f && highest[1] > .075f);
    }
    auto draw = [&](const char *file = nullptr, bool preload = true, bool resolve = true, bool overlay = true) {
        if (target.pixels == color) {
            assert(v.width()<=320 && v.height()<=240);
            target.width=uint16_t(v.width());
            target.height=uint16_t(v.height());
        }
        assert(target.width==v.width() && target.height==v.height());
        if (preload) {
            tide::prepareDistrict(w, v);
            districtTest::drain(tide::district);
        }
        if (atlasScale != v.scale || atlasUnit != v.viewport.ui(v.scale).unit) {
            atlasScale = v.scale;
            atlasUnit = v.viewport.ui(v.scale).unit;
            assert(tide::upload(renderer, commands.bytes(), atlasScale, atlasUnit));
            lastSky = 16;
        }
        tide::syncSky(renderer, commands.bytes(), w.daylight(), lastSky, w.story.weather());
        bool refreshed = false;
        for (int pass = 0; pass < 20; pass++) {
            auto f = (resolve ? renderer : unfiltered).frame(commands);
            tide::scene(f, w, v, &renderer);
            // U/V probes replace the scene palette with numeric indices.
            // Never blend HUD alpha coverage into those measurements.
            if (overlay) tide::hud(f, w, v, &renderer);
            if (tide::fontChanged()) {
                assert(!refreshed && tide::flushFont(renderer, commands.bytes(), v.scale));
                refreshed = true;
                continue;
            }
            if (preload && streetTest::read(tide::streetTiles)) {
                assert(tide::streetTiles.flush(renderer, commands.bytes()) && pass < 19);
                continue;
            }
            if (f.bytes_used() >= 49000)
                std::fprintf(stderr, "Full %ux%u node %u cue %d choice %d time %.2f bytes %u\n",
                             v.width(), v.height(), unsigned(w.story.node), w.story.line,
                             w.story.picking, w.story.time, unsigned(f.bytes_used()));
            assert(f.bytes_used() < 49152);
            assert(f.submit());
            if (file && argc > 1) {
                printf("%s %u\n", file, unsigned(f.bytes_used()));
                capture(file);
            }
            break;
        }
    };
    {
        using namespace tide;
        using weather::fixedCover;
        assert(fixedCover({-25,16},1.6f) && fixedCover({-5,19},1.6f));
        assert(fixedCover({-21.4f,14.8f},1.6f) && !fixedCover({-19.6f,14.8f},1.6f));
        assert(fixedCover({10.88f,25.36f},1.6f) && !fixedCover({13.f,25.36f},1.6f));
        assert(fixedCover({-40,42},4.51f) && !fixedCover({-40,42},6.55f));
        assert(fixedCover({17,111},1.6f) && !fixedCover({17,111},4.f));
        World rain;
        rain.story.enter(shift::Upper);
        rain.player.pos={-25,16};
        assert(weather::dryView(rain,{-19,14},2,false));
        rain.player.pos={-16,14};
        assert(!weather::dryView(rain,{-16,14},2,false));
        assert(weather::dryView(rain,{-16,14},2,true));
        rain.player.pos=quayBerth;
        assert(weather::dryView(rain,{-7,65},2,false));
        rain.player.pos.z -= 1.75f;
        assert(!weather::dryView(rain, rain.player.pos, 2, false));
        assert(weather::dryView(rain, {quayBerth.x, quayBerth.z+2.8f}, 2, false));
        rain.story.enter(shift::Shift,true);
        auto a=blocking::Take(rain).minibus();
        assert(weather::dryView(rain,a.pos,1.4f,false));
        assert(!weather::dryView(rain,a.pos,3.f,false));
    }
    if (argc>2 && std::strcmp(argv[2],"pavement")==0) {
        using namespace tide;
        static uint16_t rgb[854*480], z[854*480];
        // Check the colour at both ends of every exposure ramp. Adjacent
        // triangles switch from regular to fogged indices at the first row.
        for (int rain=0; rain<=3; ++rain) for (int step=0; step<=16; ++step) {
            syncSky(renderer,commands.bytes(),step/16.f,lastSky,rain);
            int row = mist::shadow;
            for (int light : {10,17,24,mist::pavement(step)}) {
                for (int i=0; i<256; ++i) {
                    assert(palette[row*256+i]==palette[light*256+i]);
                    assert(palette[(row+mist::steps-1)*256+i]==mistColor(step,rain));
                }
                row+=mist::steps;
            }
            assert(row==64);
        }
        auto setup = [&](int panel,int quality) {
            v={};
            v.tilt=.105f;
            v.scale=std::min(2,quality);
            v.graphics.native=quality==3;
            v.viewport=Viewport::fit(panel,panel==854 ? 480 : 240,quality);
            auto width=uint16_t(v.width()), height=uint16_t(v.height());
            target={rgb,z,width,width,width,height,0,PXA_RASTER_SCRATCH_DEPTH16};
        };
        setup(854,2);
        w={};
        w.player={{-16,-35},0,0};
        for (int hour : {5,6,12,17,18,19}) {
            w.setTime(hour*60);
            char name[48];
            std::snprintf(name,sizeof(name),"street-%02d.png",hour);
            draw(name,true,false,false);
            // This strip of asphalt crosses two LOD boundaries but avoids
            // paint, lamps and the player. Compare adjacent four-row means.
            auto sample=[&](int y) {
                int sum=0;
                for (int i=y;i<y+4;++i) for (int x=175;x<193;++x) {
                    auto c=rgb[i*427+x];
                    sum+=(c>>11)*255/31+((c>>5)&63)*255/63+(c&31)*255/31;
                }
                return sum/(4.f*18*3);
            };
            float jump=0;
            for (int y=80;y<163;++y)
                jump=std::max(jump,std::abs(sample(y)-sample(y-4)));
            printf("Street %02d:00 peak strip difference %.2f/255\n",hour,jump);
            assert(jump<8.f);
        }
        unsigned frames=0, holes=0;
        for (int panel : {320,854}) for (int quality=1; quality<=(panel==854 ? 3 : 2); ++quality) {
            setup(panel,quality);
            // Walk diagonally past the crossing, across the joint between
            // two pavement cells. A static orbit cannot expose every seam.
            for (auto at : {Actor{{-16,29},-2.79f,0}, Actor{{-16,-35},0,0},
                            Actor{{27,-32},0,0}, Actor{{-13,-60},3.12f,0}}) {
                w={};
                w.setTime(360);
                for (int i=0;i<36;++i) {
                    w.player=at;
                    w.player.pos.z+=i*.114f;
                    w.player.pos.x+=i*.023f;
                    checkWorkers=i==29;
                    draw(nullptr,true,false,false);
                    checkWorkers=false;
                    const int first=v.height()*110/240;
                    int missing=std::count(z+first*v.width(),z+v.height()*v.width(),uint16_t(0));
                    if (missing) {
                        char name[80];
                        std::snprintf(name,sizeof(name),"gap-%d-%d-%.0f-%02d.png",panel,quality,at.pos.z,i);
                        printf("%s %d missing\n",name,missing);
                        if (!holes) capture(name);
                    }
                    holes+=missing;
                    ++frames;
                }
            }
        }
        printf("Street walk %u frames, %u uncovered pixels, peak %u bytes\n",frames,holes,peak);
        assert(frames==720 && !holes);
        return 0;
    }
    if (argc>2 && std::strcmp(argv[2],"graphics")==0) {
        using namespace tide;
        using namespace pxa::input;
        // Legacy scale bytes, every valid combination and reserved values.
        int valid = 0;
        for (int code = 0; code < 256; ++code) {
            Graphics g{ShadowMode::Simple,false,false,false,false};
            int scale = 2;
            auto prior = g;
            if (!g.restore(code,scale)) {
                assert(g==prior && scale==2);
                continue;
            }
            if (code==1 || code==2) assert(scale==code && g==Graphics{});
            else {
                assert(scale>=1 && scale<=2 && g.pack(scale)==code && g.shadows<=ShadowMode::Off);
                ++valid;
            }
        }
        assert(valid==144);
        Graphics low{};
        low.native=true;
        int tier=2;
        assert(low.lowerResolution(tier) && !low.native && tier==2);
        assert(low.lowerResolution(tier) && tier==1);
        assert(!low.lowerResolution(tier));
        v.paused = true;
        TouchPad touch;
        TouchPad::Pointer tap{};
        tap.phase = uint8_t(PointerPhase::down);
        assert(touch.pointer(tap,68,74,w,v)==controller_x);
        v.touch = false;
        draw("pause.png");
        v.graphicsMenu.row = GraphicsMenu::Resolution;
        auto press = [&](uint32_t key) { graphicsInput(v,key,2); };
        press(controller_up);
        assert(v.graphicsMenu.row==GraphicsMenu::Particles);
        press(controller_down);
        press(controller_left);
        assert(v.scale==1);
        draw("graphics-fast.png");
        press(controller_a);
        assert(v.scale==2);
        // Simulate two separate row taps arriving before the next tick.
        auto first = touch.pointer(tap,136,40,w,v);
        auto second = touch.pointer(tap,136,52,w,v);
        press(first);
        press(second);
        assert(!v.graphics.lighting && v.graphics.shadows==ShadowMode::Simple);
        draw("graphics.png");
        press(touch.pointer(tap,89,52,w,v));
        assert(v.graphics.shadows==ShadowMode::Full);
        press(controller_left);
        assert(v.graphics.shadows==ShadowMode::Off);
        v.english=true; v.touch=false;
        draw("graphics-en.png");
        press(controller_right);
        for (int row=GraphicsMenu::EdgeAA;row<=GraphicsMenu::Particles;++row) {
            press(controller_down);
            press(controller_a);
        }
        assert(!v.graphics.edgeAA && !v.graphics.reflections && !v.graphics.particles);
        press(touch.pointer(tap,50,105,w,v));
        assert(v.scale==2 && v.graphics==Graphics{});
        press(touch.pointer(tap,109,105,w,v));
        assert(!v.graphicsMenu.open() && v.paused);

        static uint16_t rgb[854*480],z[854*480];
        for (int width : {412,480,854}) for (int quality : {1,3,2}) {
            v={}; v.paused=true; v.touch=true; v.scale=std::min(2,quality);
            v.graphics.native=quality==3;
            const int height=width==412 ? 412 : width==480 ? 854 : 480;
            v.viewport=Viewport::fit(width,height,quality,width==412);
            info.render_width=v.width(); info.render_height=v.height();
            target={rgb,z,info.render_width,info.render_width,info.render_width,info.render_height,
                    0,PXA_RASTER_SCRATCH_DEPTH16};
            v.graphicsMenu.row=GraphicsMenu::Resolution;
            auto ui=v.viewport.hud;
            int zoom=pxa_surface_fit_scale(v.width(),v.height(),width,height);
            for (int row=0;row<GraphicsMenu::Count;++row) {
                int x=(width-v.width()*zoom)/2 + int((ui.x+136*ui.unit)*zoom);
                int y=(height-v.height()*zoom)/2 + int((ui.y+(28+12*row)*ui.unit)*zoom);
                auto key=touch.surfacePointer(tap,x,y,width,height,info,w,v);
                assert((key>>graphicsRowShift)==unsigned(row+1));
            }
            press(controller_right);
            assert(v.graphics.resolution(v.scale)==quality%3+1);
            press(controller_left);
            assert(v.graphics.resolution(v.scale)==quality);
            if (quality==3) {
                assert(zoom==1 && v.width()==width && v.height()==height);
                v.english=width==480;
                draw(width==412 ? "circle-native.png" : width==480 ? "portrait-native.png" : "native.png");
                v.paused=false; v.graphicsMenu={};
                checkWorkers=true;
                for (int i=0;i<16;++i) {
                    v.orbit=i*detail::pi/8;
                    draw(!i && width==854 ? "native-street.png" : nullptr);
                }
                checkWorkers=false;
            } else if (width!=480)
                draw(width==412 ? (quality==1?"circle-fast.png":"circle.png")
                                : (quality==1?"wide-fast.png":"wide.png"));
        }
        // Warm real street and parked-vehicle caches before changing options
        // without moving the camera. Overlay passes must not cut depth holes.
        alignas(16) static std::byte arena[2*1024*1024];
        harbour3d::MemoryBudget budget{0,sizeof arena,arena};
        budget.take(expandProjectionCache(budget.storage));
        assert(expandSceneCache(budget));
        v={}; v.scale=2; v.viewport=Viewport::fit(854,480,2); v.tilt=.19f;
        w={}; w.setTime(990);
        constexpr int pixels=427*240;
        static uint16_t previous[pixels], depthBefore[pixels];
        auto snapshot = [&] {
            std::copy_n(rgb,pixels,previous);
            std::copy_n(z,pixels,depthBefore);
        };
        auto changed = [&](int tolerance=0) {
            for (int i=0;i<pixels;++i) {
                assert(bool(z[i])==bool(depthBefore[i]));
                assert(std::abs(z[i]-depthBefore[i])<=tolerance);
            }
            return !std::equal(rgb,rgb+pixels,previous);
        };
        auto frame = [&](const char *file=nullptr) { draw(file,true,true,false); };
        frame(); frame(); frame("full.png");
        snapshot();
        auto uploads=shadowUploads;
        v.graphics.shadows=ShadowMode::Simple;
        frame("simple.png");
        assert(changed());
        snapshot();
        v.graphics.shadows=ShadowMode::Off;
        frame("off.png");
        assert(changed());
        w.player.gait=2; w.player.stride=1;
        frame();
        v.graphics.shadows=ShadowMode::Simple;
        frame();
        assert(shadowUploads==uploads);
        v.graphics.shadows=ShadowMode::Full;
        frame();
        assert(shadowUploads>uploads);
        snapshot();
        v.graphics.edgeAA=false;
        frame("no-aa.png");
        assert(changed());
        snapshot();
        draw(nullptr,true,false,false);
        assert(!changed());
        v.graphics.edgeAA=true;
        w.setTime(1260);
        frame(); frame(); frame("lit.png");
        snapshot();
        v.graphics.lighting=false;
        frame("unlit.png");
        assert(changed());
        v.graphics.lighting=true;
        frame();
        assert(!changed());
        v.graphics.reflections=false;
        frame("matte.png");
        // Changing glass UVs can select a different reciprocal precision
        // for a pane. Allow sub-step differences, never a coverage change.
        assert(changed(16));
        v.graphics.reflections=true;
        frame();
        assert(!changed());
        w.story.node=shift::Stools;
        w.car=w.player={{-16.f,11.f},0,0};
        w.driving=true; w.speed=10;
        for (int i=0;i<4;++i) v.advance(w,{.up=true},.08f);
        frame(); frame(); frame("rain.png");
        snapshot();
        unsigned rainBytes=frameBytes;
        v.graphics.particles=false;
        frame("reduced-rain.png");
        assert(changed() && frameBytes<rainBytes);
        v.graphics={ShadowMode::Off,false,false,false,false};
        frame("minimum.png");
        assert(changed() && frameBytes<rainBytes);
        printf("Graphics controls, 144 profiles, native resolution and cached render transitions passed. Rain %u -> %u bytes, peak %u.\n",
               rainBytes,frameBytes,peak);
        return 0;
    }
    if (argc>2 && (std::strcmp(argv[2],"replay")==0 || std::strcmp(argv[2],"live")==0 ||
                   std::strcmp(argv[2],"traversal")==0)) {
        using namespace tide;
        static uint16_t rgb[427*240],z[427*240];
        target={rgb,z,427,427,427,240,0,PXA_RASTER_SCRATCH_DEPTH16};
        v={}; v.touch=true; v.scale=2; v.viewport=Viewport::fit(854,480,2);
        alignas(16) static std::byte arena[2*1024*1024];
        harbour3d::MemoryBudget budget{0,sizeof arena,arena};
        auto bytes=expandProjectionCache(budget.storage);
        assert(bytes);
        budget.take(bytes);
        bool live=std::strcmp(argv[2],"live")==0;
        if (!live) assert(expandSceneCache(budget));
        if (std::strcmp(argv[2],"traversal")==0) {
            // The same X edge controls both the touch lamp and the pad.
            // No clock jump, including when the street reuses its draw list.
            {
                using namespace pxa::input;
                TouchPad touch;
                w={}; w.car=w.player={{-16,11},0,0}; w.driving=true;
                w.setTime(1260);
                auto pressLamp = [&] {
                    TouchPad::Pointer tap{};
                    tap.phase=uint8_t(PointerPhase::down);
                    auto key=touch.pointer(tap,buttonX[2],buttonY[2],w,v);
                    assert(key==controller_x);
                    tap.phase=uint8_t(PointerPhase::up);
                    assert(!touch.pointer(tap,buttonX[2],buttonY[2],w,v));
                    assert(!(v.touchHeld & controller_x));
                    w.step({.light=bool(key & controller_x)},0);
                };
                for (bool cabin : {false,true}) {
                    v.cockpit=cabin;
                    draw(); draw();
                    draw(cabin ? "cabin-on.png" : "lamps-on.png");
                    draw(nullptr,true,true,false);
                    static uint16_t on[427*240];
                    std::copy_n(rgb,std::size(on),on);
                    pressLamp();
                    assert(!w.lightsOn() && w.minutes==1260);
                    draw(nullptr,true,true,false);
                    unsigned changed=0;
                    for (unsigned i=0;i<std::size(on);++i) changed+=on[i]!=rgb[i];
                    assert(changed>40);
                    draw(cabin ? "cabin-off.png" : "lamps-off.png");
                    pressLamp();
                    draw(nullptr,true,true,false);
                    assert(w.lightsOn() && w.minutes==1260 && std::equal(rgb,rgb+std::size(on),on));
                }
                v.cockpit=false;
            }
            // Rear lights must respond to braking across the fleet. No
            // light is allowed through the cabin when viewed from in front.
            for (int car=0;car<carTypes;++car) {
                w={};w.model=CarType(car);w.driving=true;
                w.car=w.player={{-16,14},0,0};
                w.setTime(1270);
                v.orbit=0;
                char name[48];
                draw(nullptr,true,true,false);
                std::array<uint16_t,427*240> coast;
                std::copy_n(rgb,coast.size(),coast.data());
                w.stopLamp.step(true,.02f);
                std::snprintf(name,sizeof name,"brake-%d.png",car);
                draw(name,true,true,false);
                int red=0;
                for (unsigned k=0;k<coast.size();++k)
                    red+=(rgb[k]>>11)>(coast[k]>>11)+3;
                assert(red>4);
                if (car==0 || car==carTypes-1) {
                    v.orbit=detail::pi;
                    draw(nullptr,true,true,false);
                    std::copy_n(rgb,coast.size(),coast.data());
                    w.stopLamp.step(false,.3f);
                    draw(nullptr,true,true,false);
                    assert(std::equal(coast.begin(),coast.end(),rgb));
                    v.orbit=0;
                    w.story.node=shift::Stools;
                    assert(w.story.weather());
                    w.stopLamp.step(true,.02f);
                    draw(car ? "wet-lorry.png" : "wet-coupe.png",true,true,false);
                }
            }
            // Drive in the rain. Real wheel travel leaves a world-space
            // fan at each rear tyre. Removing it must restore identical depth.
            for (bool bike : {false,true}) {
                w={};v={};v.touch=true;v.scale=2;v.viewport=Viewport::fit(854,480,2);
                w.setTime(1250); w.story.node=shift::Stools;
                w.player={{-16.f,11.f},0,0};
                if (bike) {
                    w.bike.riding=true;w.bike.frame=w.player;w.bike.speed=7;
                    v.saddle=1;v.orbit=.6f;
                } else {
                    w.driving=true;w.car=w.player;w.speed=10;
                }
                for (int i=0;i<4;++i) v.advance(w,{.up=true},.08f);
                assert(v.spray.cursor || v.spray.drops[0].energy>0);
                draw(bike ? "spray-bike.png" : "spray-car.png",true,true,false);
                std::array<uint16_t,427*240> colors, depths;
                std::copy_n(rgb,colors.size(),colors.data());
                std::copy_n(z,depths.size(),depths.data());
                v.spray={};
                draw(nullptr,true,true,false);
                assert(std::equal(depths.begin(),depths.end(),z));
                assert(!std::equal(colors.begin(),colors.end(),rgb));
                if (bike) {
                    v.advance(w,{.up=true,.jump=true},.08f);
                    v.advance(w,{.up=true},.08f);
                    assert(w.bike.hop.active() && !v.spray.cursor);
                }
            }
            w={};v={};v.touch=true;v.scale=2;v.viewport=Viewport::fit(854,480,2);
            for (auto &r:roofLadders) {
                w={}; w.player={r.bottom(),r.yaw,0};
                assert(w.roofLadderHint()>=0);
                for (int j=0;j<2;++j) {
                    char file[48];
                    for (int k=0;k<9;++k) {
                        std::snprintf(file,sizeof file,"ladder-%td-%d-%d.png",&r-roofLadders,j,k);
                        draw(file);
                        if (k==8) break;
                        if (!k) w.step({.action=true},.01f);
                        for (int frame=0;frame<120 && w.move==Move::RoofLadder &&
                             w.phase<(k+1)/8.f;++frame) w.step({},1.f/60);
                    }
                    assert(w.move==Move::Walk && (w.roofSupport()>=0)==!j);
                }
            }
            w={}; w.bike.riding=true;
            w.bike.frame=w.player={{-16.2f,10},0,0}; w.bike.speed=6;
            v.saddle=1; v.orbit=1.34f;
            for (int j=0;j<7;++j) {
                char file[32];std::snprintf(file,sizeof file,"hop-%d.png",j);
                draw(file);
                w.step({.up=true,.jump=j==0},.095f);
            }
            w={};v.saddle=0;v.orbit=0;
            w.life={54,37,0}; draw("vitals.png");
            w.hurt(19);
            draw("vest-block.png");
            assert(w.life.absorbed() && !w.life.wounded());
            w.hurt(34,true);
            draw("vest-break.png");
            assert(w.life.wounded() && w.life.absorbed());
            w.life.step(.5f);
            draw("damage-trail.png");
            w.life.step(.2f);
            draw("damage-settled.png");
            w.talk=Conversation::Shop;w.choice=3;draw("vest.png");
            w={};w.driving=true;w.player=w.car;
            w.car.rightDamage=.74f;w.car.frontDamage=.28f;
            w.life={25,0,0};v.orbit=1.65f;draw("dent.png");
            return 0;
        }
        for (int mode=0;mode<4;++mode) {
            w={};w.setTime(980);
            w.player={{-15.2f,15.52f},-1.570796f,0};
            for(int i=0;i<mode*2;i++) w.people[i]={{-20.6f+(i%2)*.6f,13.1f+i*1.72f},1.7f,0};
            if(mode>1) {
                w.traffic[0]={{-17.55f,19.4f},0,0};
                w.traffic[1]={{-17.55f,11.58f},-3.14f,0};
            }
            if(mode>2) {
                w.traffic[2]={{-14.5f,22.8f},3.14f,0};
                w.traffic[3]={{-17.7f,25.5f},0,0};
            }
            for (int j=0;j<49;++j) {
                v.orbit=(j-24)*.045f;
                draw(nullptr,true,true,false);
                if (mode==3 && j==32) {
                    unsigned gold=0;
                    for (int y=45;y<71;++y)
                        for (int x=144;x<243;++x) {
                            uint16_t c=rgb[y*427+x];
                            gold+=((c>>11)>24 && ((c>>5)&63)>34 && (c&31)<15);
                        }
                    assert(gold>110);
                    capture("crowd.png");
                }
            }
        }
        // Run live and replay in separate processes to include identical
        // hysteresis, streaming, lighting transitions and active actors.
        for (Vec pos:{Vec{-15.2f,15.52f},Vec{-8,52},Vec{29,-37},Vec{-24.3f,15}}) {
            w={};w.player={pos,-1.570796f,0};
            for (int j=0;j<72;++j) {
                w.setTime(j<32 ? 978 : j<52 ? 1270 : 520);
                v.orbit=j<18 ? 0 : .43f;
                v.elapsed+=.068f;
                w.people[0]={{-20.6f,12.f+j*.07f},1.4f,j*.17f};
                draw(nullptr,true,true,false);
                uint32_t hash=2166136261u;
                for (auto c:rgb) hash=(hash^c)*16777619u;
                for (auto d:z) hash=(hash^d)*16777619u;
                std::printf("pixel %08x\n",hash);
            }
        }
        // Same static faces, changing yaw, headlights, a collision flash,
        // a pier blackout, and a return to the original lighting. Exercise
        // the object-space cache even when no display list can be replayed.
        for (Vec pos : {Vec{-17.f,14.8f}, Vec{-16.f,41.f}, Vec{-9.f,52.f}}) {
            w={};w.player=w.car={pos,0,0};
            for (int i=0;i<60;++i) {
                w.setTime(i<10 || i>=50 ? 765 : 1270);
                w.driving=i>=15 && i<40;
                if (i==20 || i==29) w.step({.light=true},0);
                w.pierLights=i<24 || i>=43;
                w.carImpact.position={pos.x,pos.z+3};
                w.carImpact.remaining=i==30 ? .39f : 0;
                v.orbit=std::sin(i*.23f)*1.37f;
                v.tilt=.2f*std::sin(i*.31f);
                v.elapsed+=.069f;
                draw(nullptr,true,true,false);
                uint32_t hash=2166136261u;
                for (auto c:rgb) hash=(hash^c)*16777619u;
                for (auto d:z) hash=(hash^d)*16777619u;
                std::printf("pixel %08x\n",hash);
            }
        }
        std::printf("Reused %u groups\n",replayedGroups());
        assert(live ? !replayedGroups() : replayedGroups()>300);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "cafe") == 0) {
        using namespace tide;
        for (int scale : {1,2}) {
            w={}; v={}; v.scale=scale;
            w.player={{-16,14},-1.47f,0};
            draw(scale==2 ? "fascia.png" : "fascia-small.png");
            v.paused=true;
            v.clip=0;
            auto checkCorners = [&](int margin, const char *file) {
                draw(nullptr,true,true,false);
                unsigned x0=margin*scale, x1=v.width()-1-x0, y=(v.height()-1)*target.stride_pixels;
                uint16_t under[]{color[x0],color[x1],color[y+x0],color[y+x1]};
                draw(file);
                assert(color[x0]==under[0] && color[x1]==under[1] &&
                       color[y+x0]==under[2] && color[y+x1]==under[3]);
            };
            checkCorners(4,scale==2 ? "clips.png" : "clips-small.png");
            v.clip=-1;
            checkCorners(4,scale==2 ? "pause.png" : nullptr);
            v.paused=false;
            w.talk=Conversation::Shop;
            checkCorners(0,scale==2 ? "counter.png" : nullptr);
        }
        w={}; v={}; v.scale=2;
        w.player={{-16,11},-.49f,0}; v.tilt=-.12f; w.setTime(991);
        draw("blade.png");
        v={}; v.scale=2;
        rehearsal::begin(w,v.film,rehearsal::First);
        auto &film=v.film;
        auto previous=film.partner();
        assert(detail::shopAt(previous.pos)==0);
        int crossings=0;
        for (int i=0;i<=435;++i) {
            film.time=(i-435)*.01f;
            auto a=film.partner();
            assert(detail::distanceSq(a.pos,previous.pos)<.016f*.016f);
            const auto &shop=detail::shops[0];
            if (previous.pos.x<shop.front() && a.pos.x>=shop.front()) {
                ++crossings;
                assert(a.pos.z>shop.door0+.30f && a.pos.z<shop.door1-.30f);
            }
            assert(a.pos.x>detail::streetFixtures[0].x1+.26f || a.pos.z<detail::streetFixtures[0].z0-.26f);
            if (i%30==0 || i==435) {
                char file[48];
                std::snprintf(file,sizeof(file),"doorstep-%03d.png",i);
                draw(file);
                // The balcony used to cut a grey horizontal strip across
                // the gold lettering as the camera tracked past the stall.
                if (i == 0 || i == 30) {
                    for (int y = 34; y <= 42; ++y) {
                        int painted = 0;
                        for (int x = 109; x < 240; ++x) {
                            unsigned c = color[y*target.stride_pixels+x];
                            painted += 2*(c>>11) > ((c>>5)&63) && (c>>11) > 2*(c&31);
                        }
                        assert(painted > 95);
                    }
                }
            }
            previous=a;
        }
        assert(crossings==1 && detail::distanceSq(previous.pos,cast[0].pos)<.0001f);
        for (film.line=0;film.line<film.end;++film.line)
            for(int k=0;k<=4;++k) {
                film.time=film.duration()*k*.25f;
                char file[48];
                std::snprintf(file,sizeof(file),"track-%d-%d.png",film.line,k);
                draw(file);
            }
        // The wide street view includes the full parked car, the ferry and
        // both shop signs. A warm cache must not crowd out the horizontal one.
        static uint16_t wide[427*240], wideDepth[427*240];
        w = {}; v = {}; v.scale = 2; v.touch = true;
        v.viewport = Viewport::fit(854,480,v.scale);
        assert(v.width() == 427 && v.height() == 240);
        target = {wide,wideDepth,427,427,427,240,0,PXA_RASTER_SCRATCH_DEPTH16};
        for (int i = 0; i < 10; ++i) draw();
        draw("wide-street.png",true,true,false);
        int gold = 0;
        for (int y = 24; y < 62; ++y)
            for (int x = 5; x < 96; ++x) {
                unsigned c = wide[y*427+x];
                gold += (c>>11) > 18 && ((c>>5)&63) > 24 && (c&31) < 17;
            }
        assert(gold > 250);
        rehearsal::begin(w,v.film,rehearsal::First);
        v.film.time = -Film::cafeLead + .46f;
        draw(nullptr,true,true,false);
        uint16_t top[20*75];
        for (int y = 0; y < 20; ++y)
            std::copy_n(wide+(y+6)*427+292,75,top+y*75);
        draw("wide-fascia.png");
        for (int y = 0; y < 20; ++y)
            assert(std::equal(top+y*75,top+(y+1)*75,wide+(y+6)*427+292));
        // On the wide panel a solid proxy used to seal the doorway 0.72 s
        // into the dolly. Check Tong's red blouse through the opening, then
        // follow the shot past the distant launch with split raster workers.
        checkWorkers = true;
        for (bool expanded : {false,true}) {
            if (expanded) {
                alignas(8) static std::byte points[640*1024], pages[DistrictStream::allPages];
                assert(expandProjectionCache(points));
                district = {};
                assert(district.expand(pages));
                streetTest::replay(renderer,commands.bytes());
                prepareDistrict(w,v);
                assert(district.awaitingSupport());
                while (district.awaitingSupport()) assert(districtTest::read(district,601));
                for (const auto &g : districtGroups)
                    if (g.lod==detail::shops[0].block+1 || (g.lighting>>4)==1)
                        assert(district.ready(g.page));
            }
            for (int i=0;i<=60;++i) {
                v.film.time = -Film::cafeLead + i*.09f;
                assert(streetTiles.flush(renderer,commands.bytes()));
                draw(nullptr,true,true,false);
                if (i<=22) {
                    unsigned blouse=0;
                    for (int y=75;y<146;++y)
                        for (int x=92;x<235;++x) {
                            unsigned c=wide[y*427+x], red=c>>11;
                            blouse+=red>11 && red>((c>>5)&63) && red>2*(c&31);
                        }
                    assert(blouse>85);
                }
                unsigned grounded=0;
                for (int x=0;x<427;++x) grounded+=wideDepth[225*427+x]>100;
                assert(grounded>415);
            }
        }
        printf("Wide cafe dolly: %u split frames, peak %u bytes\n",workerFrames,peak);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "contact") == 0) {
        using namespace tide;
        // The first column of the pier tiles shares a page with the right
        // edge of the car contact mask. Its colour must never reach the road.
        unsigned leaks=0, worst=0, frames=0;
        for (int scale : {1,2}) {
            v={}; v.scale=scale;
            w={}; w.driving=true;
            draw();
            uint8_t edge[32];
            for (int y=0; y<32; ++y)
                edge[y]=images[SHADOW][(32+y)*shadowWidth+128];
            for (int car=0; car<carTypes; ++car) for (int i=0; i<32; ++i) {
                w.model=CarType(car);
                w.car=w.player={{-16,24.f+.14f*i},.12f*car,0};
                v.orbit=i*detail::pi/16;
                v.tilt=.08f+.21f*(i%3);
                for (int y=0; y<32; ++y) images[SHADOW][(32+y)*shadowWidth+128]=0;
                draw(nullptr,true,false,false);
                static uint16_t reference[320*240];
                std::copy_n(color,320*240,reference);
                for (int y=0; y<32; ++y) images[SHADOW][(32+y)*shadowWidth+128]=191;
                // Replay identical commands. Lod, streamed textures and
                // palette changes must not contribute to this difference.
                auto data=reinterpret_cast<const uint8_t*>(commands.bytes().data());
                pxa_raster_draw_list_view_t list{};
                pxa_raster_rejection_t reject{};
                assert(!pxa_raster_validate_draw_list_detailed(data,frameBytes,&target,&assets,&list,&reject));
                pxa_raster_telemetry_t telemetry{};
                pxa_raster_execute_draw_list(data,&list,&target,&assets,&telemetry);
                unsigned diff=0;
                for (int k=0;k<320*240;k++) diff+=reference[k]!=color[k];
                if (diff>worst) {
                    capture("contact-leak.png");
                    for (int k=0;k<320*240;++k)
                        color[k]=reference[k]!=color[k] ? 0xf800 : reference[k];
                    capture("contact-probe.png");
                    worst=diff;
                    std::printf("Worst %u px at scale %d model %d view %d\n",worst,scale,car,i);
                }
                leaks+=diff;
                ++frames;
                for (int y=0; y<32; ++y) images[SHADOW][(32+y)*shadowWidth+128]=edge[y];
            }
        }
        std::printf("Contact edge: %u pixels affected in %u views\n",leaks,frames);
        assert(!leaks);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "shadows") == 0) {
        using namespace tide;
        v.tilt = .19f;
        w.setTime(990);
        auto check = [](int slot) {
            auto &tile = groundTiles[slot];
            assert(tile.valid && !tile.stamp.overflow);
            assert(tile.rect.x0 >= 0 && tile.rect.x1 <= tile.width);
            assert(tile.rect.y0 >= 0 && tile.rect.y1 <= tile.height);
            int n=0;
            for (int y=0;y<tile.height;++y)
                for (int x=0;x<tile.width;++x) {
                    auto p=images[SHADOW][y*shadowWidth+slot*tile.width+x];
                    assert(p == tile.resident[y*tile.width+x]);
                    if (p) ++n;
                }
            assert(n>40 && n<tile.width*tile.height/2);
        };
        draw("afternoon.png");
        check(0);
        check(1);
        auto sunlit = groundTiles[0].stamp;
        unsigned before = shadowUploads;
        for (int i=0;i<10;++i) {
            v.orbit=.08f*i;
            draw();
        }
        assert(shadowUploads==before);
        v.orbit=0;
        w.setTime(500);
        draw("morning.png");
        assert(!sunlit.same(groundTiles[0].stamp));
        w.setTime(720);
        draw("noon.png");
        w.setTime(1260);
        draw("night.png");
        w.setTime(990);
        w.player.stride=1.4f;
        for (int i=0;i<40;++i) {
            w.player.gait=i*.15708f;
            draw(i==9 ? "run.png" : nullptr);
            check(0);
        }
        w.move=Move::Jump;
        w.phase=.5f;
        w.lift=.65f;
        draw("jump.png");
        check(0);
        w={};
        v={};
        v.scale=2;
        v.saddle=1;
        v.tilt=.16f;
        w.bike.riding=true;
        w.bike.speed=3;
        w.bike.frame=w.player={{31,-62},.82f,0};
        for (int i=0;i<64;++i) {
            w.bike.steer=.53f*std::sin(i*.1f);
            w.bike.bank=w.bike.steer*.36f;
            w.bike.crank=i*.15f;
            w.bike.frame.gait=i*.29f;
            v.orbit=std::sin(i*.098f)*1.45f;
            draw(i==5 ? "slope.png" : i==16 ? "bank.png" : nullptr);
            check(0);
            assert(groundTiles[0].stamp.count>55);
        }
        std::printf("Shadow pose, cache, atlas and slope checks passed. Peak %u bytes.\n",peak);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "glazing") == 0) {
        // The wall behind the camera brings the lens close to the A post.
        // Sweep through the grazing angle on each body profile.
        for (int car=0; car<tide::carTypes; ++car) {
            w={}; v={}; v.scale=2;
            w.model=tide::CarType(car);
            w.driving=true;
            w.car=w.player={{-18.55f,17.3f},0,0};
            v.tilt=-.14f;
            for (int i=0;i<=36;++i) {
                v.orbit=1.12f+.025f*i;
                char label[48];
                std::snprintf(label,sizeof label,"pillar-%d-%02d.png",car,i);
                draw(i%9==0 ? label : nullptr,true,true,false);
            }
        }
        // Clearance at the counter, readable near-side door, opposite
        // side and front quarter. Use the normal gameplay camera and AA.
        for (int car=0; car<tide::carTypes; ++car) {
            w={}; v={}; v.scale=2; w.model=tide::CarType(car);
            w.driving=true;
            v.tilt=-.14f;
            for (int shot=0; shot<4; ++shot) {
                constexpr float z[]={22,30,30,12};
                constexpr float angle[]={1.9f,-1.84f,2.25f,.85f};
                w.car=w.player={{-18.40f,z[shot]},0,0};
                v.orbit=angle[shot];
                char label[48];
                std::snprintf(label,sizeof label,"fleet-%d-%d.png",car,shot);
                draw(label,true,true,false);
            }
        }
        printf("Cabin camera sweeps passed, peak %u bytes\n",peak);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "coatings") == 0) {
        using namespace tide;
        // One pigment per body even where a broad reflection crosses the
        // two hinges. Stripe and checker rows intentionally use other inks.
        for (int i=0; i<carTypes; ++i) {
            int x0=(i+1)%3*coachSide, y0=(i+1)/3*coachSide;
            auto pigment=[&](int x,int y) {
                return images[NUM][(y0+y)*coachWidth+x0+x] >> 4;
            };
            int base=pigment(55,60);
            for (int x=3; x<69; ++x) {
                // Sample the belt, lower door and bonnet on both sides.
                // Leave out the two-tone mouldings and the lamp islands.
                for (int y : {2, 11, 16, 25, 34, 39, 51, 64}) {
                    if (y>45 && ((i==1 && x>=19 && x<=41) || (i==6 && x>=12 && x<=52)))
                        continue;
                    if (i==6 && (y==11 || y==34)) continue;
                    if ((i==2 || i==7 || i==0 || i==5) && (y==16 || y==39)) continue;
                    // The last four texels of the wing wrap the grille,
                    // with an amber turn signal and a white side light.
                    if (x>=66 && y<45) continue;
                    assert(pigment(x,y)==base);
                }
            }
            if (i==1) {
                assert(base==6 && pigment(24,48)!=base); // red body, white door lettering
                assert(pigment(23,65)!=pigment(20,65));  // dark ink on the roof lamp
            }
        }
        // Face centre, folded-back temple, and the fallback skin tile
        // must use the diffuse entries in both portrait resolutions.
        for (int id=0; id<4; ++id) {
            int x=id%2, y=id/2;
            auto edge=images[HEAD][(64*y+32)*castPageSize+64*x+1];
            assert(edge && !(edge & 15));
            assert(edge==images[SHADOW][(148+32*y+16)*shadowWidth+32*x+16]);
            assert(edge==images[GLASS][(detailHeight+16)*detailWidth+32*id]);
        }
        // Sample the lit cheek and exposed forearm in the cafe close-up.
        // Red used to jump by 25/255 while blue stayed almost constant.
        w={}; v={}; v.scale=2;
        w.talk=Conversation::Cafe;
        v.film.start(w);
        w.player=v.film.actor(w);
        v.film.line=2;
        for (int phase : {40,54,75,90}) {
            v.film.time=v.film.duration()*phase*.01f;
            draw(phase==54 ? "cafe-skin.png" : nullptr);
            auto sample=[](int x,int y,int shift,int mask) {
                int sum=0;
                for(int j=0;j<9;j++) for(int i=0;i<9;i++)
                    sum+=(color[(y+j)*320+x+i]>>shift)&mask;
                return sum*255/(81*mask);
            };
            for(int shift : {11,5,0}) {
                int mask=shift==5 ? 63 : 31;
                int cheek=sample(158,103,shift,mask), arm=sample(212,188,shift,mask);
                assert(cheek>50 && std::abs(arm-cheek)<=12);
            }
        }
        for (int scale : {1,2}) {
            v = {};
            w = {};
            v.scale = scale;
            draw();
            assert(assets.textures[NUM].width == coachWidth && assets.textures[MOTOR].height == motorHeight);
            int d=scale*32, partial=0;
            for(int y=0; y<d; ++y) for(int x=0; x<d; ++x) {
                auto at=[&](int x,int y){ return images[NOTICE][y*dialWidth+64+x]; };
                int a=at(x,y);
                assert(a==at(y,x) && a==at(d-1-x,y));
                partial+=a>0 && a<255;
            }
            assert(partial>3*d);
            assert(assets.textures[MAP].width==mapStride && assets.textures[MAP].height==mapRows);
            assert(bearingCache[0]>=0);
            for (int style=0;style<3;++style) {
                const int side=bezel(scale).side;
                auto panel=[&](int x,int y) {
                    return images[MAP][(chartHeight+y)*mapStride+style*plateSide+x];
                };
                for (int i=0;i<side;++i) for (int j=0;j<side;++j) {
                    assert(panel(i,j)==panel(side-1-i,j));
                    assert(panel(i,j)==panel(j,i));
                }
                assert(!panel(0,0) && !panel(0,side-1) && !panel(side-1,0) && !panel(side-1,side-1));
                assert(panel(side/2,0) && panel(side/2,side/2));
                assert(panel(side/2,scale)!=panel(side/2,side/2));
            }
            for (int i=0; i<3; ++i) {
                auto at=[&](int x,int y){ return images[MOTOR][(192+y)*192+60*i+x]; };
                assert(!at(0,0) && !at(59,59) && at(30,30) && at(29,0));
            }
            char name[80];
            for (int i=0; i<carTypes; ++i) {
                w = {};
                w.model = CarType(i);
                w.driving = true;
                w.car = w.player = {{-16,28.8f},0,0};
                // transit drives the active hinge. An orbit with no transit
                // would silently test only a closed door.
                v.transit=.5f;
                v.carBlend=1;
                v.curb=w.car;
                for (int hour : {990,1320}) for (int side : {-1,1}) {
                    w.setTime(hour);
                    v.orbit=-side*1.46f;
                    v.door=0;
                    draw(nullptr,true,true,false);
                    static uint16_t shut[320*240];
                    memcpy(shut,color,sizeof(color));
                    v.door=side*.93f;
                    std::snprintf(name,sizeof(name),"door-%d-%d-%d-%d.png",scale,i,hour,side);
                    draw(scale==2 && (i==0 || i==1) ? name : nullptr,true,true,false);
                    assert(memcmp(shut,color,sizeof(color))!=0);
                    v.door=0;
                    draw(nullptr,true,true,false);
                    assert(!memcmp(shut,color,sizeof(color)));
                }
                v.transit=0;
                w.setTime(990);
                for (int j=0; j<16; ++j) {
                    v.orbit = (j<8 ? 1.f : -1.f) * (.86f + (j%8)*.107f);
                    for (auto &roll : w.wheelRoll) roll = .14f*j;
                    w.frontSteer = .29f*std::sin(.4f*j);
                    std::snprintf(name,sizeof(name),"car-%d-%d-%d.png",scale,i,j);
                    draw(j==4 || j==12 ? name : nullptr);
                }
            }
            v={}; v.scale=scale; w={};
            w.player.pos={-16,16};
            w.car={{-15,18.5f},-.8f,0};
            w.car.fire=1;
            w.carImpact={ImpactKind::Vehicle,1,.21f,{-15.8f,17.7f},{.2f,1}};
            v.steps[0]={{-16.1f,15.92f},.082f,1.15f,true};
            v.steps[1]={{-15.86f,16.07f},.084f,1.16f,false};
            draw(scale==1 ? "effects-low.png" : "effects.png");
            v.advance(w,{},0);
            assert(v.steps[0].age==.082f);
            for(int i=0;i<30;++i) v.advance(w,{},.02f);
            assert(v.steps[0].age>.5f);
        }
        printf("Wheel, paint, radar and particle sweeps passed, peak %u bytes\n",peak);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "drivers") == 0) {
        using namespace tide;
        using namespace tide::shift;
        v.scale = 2;
        v.touch = true;
        w.driving = true;
        w.speed = 12;
        w.frontSteer = .19f;
        w.car = w.player = {{-13.5f, 16}, 0, 0};
        TouchPad button;
        TouchPad::Pointer press{};
        press.phase=uint8_t(pxa::input::PointerPhase::down);
        assert(!button.pointer(press,148,37,w,v) && v.driverView(w));
        assert(!button.pointer(press,148,37,w,v) && !v.driverView(w));
        assert(!button.pointer(press,148,37,w,v) && v.driverView(w));
        for (int i = 0; i < carTypes; ++i) {
            w.model = CarType(i);
            w.setTime(i == 6 ? 1300 : 890);
            for (int look = 0; look < 4; ++look) {
                v.orbit = look * detail::pi / 2;
                char name[64];
                std::snprintf(name, sizeof(name), "cab-%d-%d.png", i, look);
                draw(name);
            }
        }
        v.orbit = v.tilt = 0;
        for (Node node : {Shift, Last, shift::Horn, shift::Fare, Twin, Phone, Table, Call, Read, Meeting}) {
            w = {};
            w.story.enter(node, true);
            w.setTime(w.story.beat().minute);
            w.player.pos = w.nightGoal();
            for (int j = w.story.line; j <= w.story.beat().last; ++j) {
                if (j && j < w.story.beat().first) continue;
                w.story.line = j;
                for (int k : {1, 5, 9}) {
                    w.story.time = w.story.duration() * (.1f * k);
                    char name[64];
                    std::snprintf(name, sizeof(name), "cast-%02d-%03d-%d.png", int(node), j, k);
                    draw(name);
                }
            }
        }
        w={};
        w.chapter=lastChapter;
        w.ending=1;
        w.story.enter(Upper);
        w.setTime(1300);
        auto bay=[&](const char *file,float x,float z,float heading) {
            v.orbit=0;
            w.player={{x,z},heading,0};
            draw(file);
        };
        bay("rain-street.png",-16,16.5f,0);
        bay("rain-arcade.png",-21.5f,14.5f,1.570796f);
        bay("rain-shop.png",-25.5f,15.81f,-1.57f);
        bay("rain-office.png",11.5f,-37.2f,0);
        w.driving=true;
        w.car={{-13,16},0,0};
        w.model=CarType::Shuttle;
        bay("rain-cab.png",-13,16,0);
        v.changeCamera();
        bay("rain-chase.png",-13,16,0);
        w.driving=false;
        bay("launch.png",-11,66.5f,1.570796f);
        bay("aboard.png",6,102.5f,1.570796f);
        bay("walkway.png",12,102.5f,1.570796f);
        bay("deck.png",18.6f,103.1f,.12f);
        bay("steps.png",15.68f,104.3f,0);
        bay("companion.png",15.68f,106.4f,0);
        bay("bunks.png",15.7f,111.3f,1.21f);
        bay("climb.png",15.68f,110.1f,detail::pi);
        w.story.enter(shift::Stretcher);
        w.story.flags |= Stayed;
        w.sailing=-1;
        for (int i=1;i<10;++i) {
            w.crossing=i*.1f;
            w.carryByLaunch(w.crossing);
            char name[32];
            std::snprintf(name,sizeof(name),"return-%d.png",i);
            draw(name);
        }
        w.sailing=0;
        w.story.enter(HaiRun,true);
        w.story.line=qW1_03;
        w.story.time=w.story.duration()*.84f;
        draw("arrival.png");
        w.story.enter(shift::Stretcher,true);
        w.player.pos=w.nightGoal();
        w.nightTick(.1f,false,true,0);
        w.nightTick(.1f,false,true,0);
        w.nightTick(.1f,false,true,0);
        bay("follow.png",-17,45,-1.13f);
        for(int i=0;i<40;++i) w.step({},.05f);
        bay("follow2.png",-20,45,-1.13f);
        w={};
        w.chapter=lastChapter;
        w.ending=1;
        w.story.enter(Phone,true);
        w.player.pos=w.nightGoal();
        w.nightTick(.02f,false,true,0);
        for(int i=0;i<25;++i) w.step({},.05f);
        bay("after.png",-25.69f,15.14f,-1.53f);
        w.step({.action=true},.02f);
        for(int i=0;i<41;++i) w.step({},.05f);
        draw("chat.png");
        return 0;
    }
    if (argc > 2 && (std::strcmp(argv[2],"wide")==0 || std::strcmp(argv[2],"native")==0)) {
        // Run the same framing and coverage probes at both P4 resolutions.
        // Sample the same ray grid in the native buffer, including its edges.
        const bool native=std::strcmp(argv[2],"native")==0;
        const int zoom=native ? 2 : 1;
        static uint16_t rgb[854*480], z[854*480];
        v={};
        v.touch=true;
        v.scale=2;
        v.graphics.native=native;
        v.viewport=tide::Viewport::fit(854,480,native ? 3 : 2);
        const auto width=uint16_t(v.width()), height=uint16_t(v.height());
        assert(width==427*zoom && height==240*zoom);
        target={rgb,z,width,width,width,height,0,PXA_RASTER_SCRATCH_DEPTH16};
        struct Probe {
            const char *name;
            tide::Vec site;
            int bearing, x, y, right, bottom, depth, percent;
        };
        // Check inverse depth so sky, distant hulls and the wall behind
        // a missing tram cannot satisfy a foreground coverage assertion.
        const Probe probes[] = {
            {"awning",{-19.16f,16.48f},44,100,0,330,50,800,95},
            {"tram",{0,31},20,337,49,420,117,240,95},
            {"warehouse",{-16,45},28,2,1,110,28,190,60},
            {"crane",{0,47},37,335,12,403,90,160,45},
            {"block",{0,47},70,120,49,148,94,90,32},
        };
        checkWorkers=true;
        for (const auto &probe:probes) {
            w={};
            w.setTime(840);
            w.bike.riding=true;
            v.saddle=1;
            w.bike.frame=w.player={probe.site,0,0};
            for (int i=0;i<72;++i) {
                v.orbit=(i-36)*tide::detail::pi/36;
                draw(nullptr,true,true,false);
                if (std::abs(i-probe.bearing)>1) continue;
                for (int repeat=0;repeat<3;++repeat) {
                    if (repeat) draw(nullptr,true,true,false);
                    int covered=0;
                    for (int y=probe.y;y<probe.bottom;++y)
                        for (int x=probe.x;x<probe.right;++x)
                            covered+=z[width*y*zoom+x*zoom]>probe.depth;
                    int area=(probe.right-probe.x)*(probe.bottom-probe.y);
                    if (i==probe.bearing && !repeat) {
                        char name[48];
                        std::snprintf(name,sizeof(name),"wide-%s.png",probe.name);
                        capture(name);
                        std::printf("%s %d/%d pixels\n",name,covered,area);
                    }
                    assert(100*covered>=probe.percent*area);
                }
            }
        }
        // The saved-game spawn has a parked bicycle AND car. Their
        // combined cost used to replace the roast shop with an opaque
        // grey proxy. Depth alone cannot distinguish that from the shop.
        w={};
        w.chapter=1;
        w.cash=50;
        v.saddle=0;
        v.orbit=0;
        for (int i=0;i<4;++i) draw();
        for (int i=-5;i<=5;++i) {
            v.orbit=i*.025f;
            draw(i==0 ? "wide-storefront.png" : nullptr);
            unsigned shop=0, crossing=0;
            for (int y=84;y<117;++y) for (int x=365;x<427;++x) {
                auto c=rgb[width*y*zoom+x*zoom];
                shop+=(c>>11)>=10 && (c>>11)*5 > (c&31)*7;
            }
            for (int y=105;y<117;++y) for (int x=100;x<300;++x) {
                auto c=rgb[width*y*zoom+x*zoom];
                crossing+=(c>>11)>=20 && ((c>>5)&63)>=40 && (c&31)>=17;
            }
            assert(shop>200 && crossing>120);
        }
        // Retreat from the two shop entrances with both parked vehicles
        // and the original street crowd present. A single fixed orbit misses
        // the abrupt change of command load as the coupe enters the picture.
        for (int path=0; path<6; ++path) {
            w={};
            v={};
            v.touch=true;
            v.scale=2;
            v.graphics.native=native;
            v.viewport=tide::Viewport::fit(854,480,native ? 3 : 2);
            w.setTime(path==2 ? 850 : 1215);
            if (path>=4) w.chapter=1;
            for (int step=0; step<=(path==5 ? 52 : 48); ++step) {
                float d=step*.225f;
                if (path==1 || path==3)
                    w.player={{-16.12f,19.f-d},path==1 ? 0.f : -.72f,0};
                else
                    w.player={{-21.48f+d,path==4 ? 16.48f : path==5 ? 13.63f : 14.28f},
                              -tide::detail::pi*.5f,0};
                draw(nullptr,true,true,false);
                auto warm = [&](int x0,int y0,int x1,int y1) {
                    int n=0;
                    for (int y=y0; y<y1; ++y) for (int x=x0; x<x1; ++x) {
                        auto c=rgb[width*y*zoom+x*zoom];
                        n += (c>>11)*20 > ((c>>5)&63)*13;
                    }
                    return n;
                };
                // The blank wall behind the service shelves has nearly
                // the same depth but loses the red and amber wood grain.
                if (path==3 && step>=18 && step<=22)
                    assert(warm(52,83,106,104)>450);
                if (path==1 && step>=44)
                    assert(warm(302,80,383,130)>950);
                // The player has passed the rear bumper. The camera now
                // looks around the opposite shop, 22 m from the rear shelf.
                if (path==5 && step>=44) {
                    assert(warm(212,94,230,111)>150);
                    if (step==50) capture("wide-cafe-opposite.png");
                }
                if (path!=3 || step!=20) continue;
                capture("wide-cafe-retreat.png");
                // Replay exactly the same list with the wet-road kernels
                // zeroed. A clear night must never sample those texels.
                static uint16_t reference[854*480];
                std::copy_n(rgb,width*height,reference);
                using namespace tide;
                uint8_t wet[32][96];
                for (int y=0;y<32;++y) {
                    auto row=images[SHADOW]+(effectY(WetRed)+y)*shadowWidth;
                    std::memcpy(wet[y],row,96);
                    std::memset(row,0,96);
                }
                auto data=reinterpret_cast<const uint8_t*>(commands.bytes().data());
                pxa_raster_draw_list_view_t list{};
                pxa_raster_rejection_t reject{};
                assert(!pxa_raster_validate_draw_list_detailed(data,frameBytes,&target,&assets,&list,&reject));
                pxa_raster_telemetry_t telemetry{};
                pxa_raster_execute_draw_list(data,&list,&target,&assets,&telemetry);
                assert(std::equal(rgb,rgb+width*height,reference));
                for (int y=0;y<32;++y)
                    std::memcpy(images[SHADOW]+(effectY(WetRed)+y)*shadowWidth,wet[y],96);
            }
        }
        std::printf("Wide visibility and worker parity passed, %u frames, peak %u bytes\n",workerFrames,peak);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "orbit") == 0) {
        // Inspect the depth buffer before touch buttons can hide a missing
        // patch. Even at maximum upward tilt these rays hit the street.
        static uint16_t rgb[512*320], z[512*320];
        unsigned frames=0, bad=0, worst=0;
        constexpr int bearings=72; // 5 degrees, including oblique doorway edges
        w.setTime(840);
        for (int panel : {320,854}) for (int scale : {1,2}) {
            v={};
            v.touch=true;
            v.scale=scale;
            v.viewport=tide::Viewport::fit(panel,panel==320 ? 240 : 480,scale);
            const int width=v.width(), height=v.height();
            assert(width<=512 && height<=320);
            target={rgb,z,unsigned(width),unsigned(width),uint16_t(width),uint16_t(height),0,PXA_RASTER_SCRATCH_DEPTH16};
            int site=0;
            for (auto p : {tide::Vec{-16,14},tide::Vec{-19.16f,16.48f},tide::Vec{-12.6f,15.15f},
                           tide::Vec{-21.47f,14.28f},tide::Vec{-25.1f,15.25f}}) {
                w.player={p,0,0};
                for (float tilt : {-.31f,0.f,.51f}) for (int i=0;i<bearings;++i) {
                    v.orbit=(i-bearings/2)*tide::detail::pi/(bearings/2);
                    v.tilt=tilt;
                    draw(nullptr,true,true,false);
                    ++frames;
                    unsigned holes=0;
                    const int first=height*(tilt<0 ? 84 : tilt>0 ? 50 : 69)/100;
                    for (int y=first;y<height;++y) for (int x=0;x<width;++x)
                        holes+=z[y*width+x]==0;
                    if (holes) ++bad;
                    if (holes>worst || (scale==2 && tilt==0 && (i==bearings/2 || i==bearings/4)) ||
                        (panel==854 && scale==2 && site==1 && tilt>0 && i==40)) {
                        char name[80];
                        std::snprintf(name,sizeof(name),"orbit-%d-%d-%d-%d-%02d.png",panel,scale,site,int(tilt*100),i);
                        std::printf("%s missing %u bytes %u\n",name,holes,frameBytes);
                        if (argc>1) capture(name);
                    }
                    worst=std::max(worst,holes);
                }
                ++site;
            }
        }
        std::printf("Touch orbit %u frames, %u nonempty gaps, worst %u pixels, peak %u bytes\n",frames,bad,worst,peak);
        assert(frames==2*2*5*3*bearings && worst==0 && bad==0);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "shopfront") == 0) {
        w.setTime(840);
        const auto &shop=tide::detail::shops[0];
        for (int scale : {1,2}) for (int path : {0,1}) {
            v={};
            v.scale=scale;
            for (int step=0;step<=44;++step) {
                int i=22-std::abs(22-step);
                float z=path ? 15.28f : (shop.door0+shop.door1)*.5f;
                w.player={{shop.front()+shop.side*(.60f+i*.48f),z},-shop.side*1.5708f,0};
                char file[80];
                std::snprintf(file,sizeof(file),"cafe-%d-%d-%02d.png",scale,path,step);
                draw(file);
            }
        }
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "shops") == 0) {
        auto point = [&](const char *file, float x, float z, float yaw) {
            w.player = {{x, z}, yaw, 0};
            draw(file);
        };
        w.setTime(840);
        point("ice-entry.png", -20.5f, 14.28f, -1.5708f);
        point("ice-threshold.png", -22.86f, 14.28f, -1.5708f);
        point("ice-counter.png", -27.15f, 15.56f, -1.35f);
        point("ice-dining.png", -25.23f, 18.42f, 0);
        w.player = {{-25.64f, 22.31f}, .08f, 0};
        tide::Input sit{};
        sit.action = true;
        v.advance(w, sit, 1.f/60);
        for (int j = 0; j < 55; ++j)
            v.advance(w, {}, 1.f/60);
        assert(w.move == tide::Move::Sit);
        draw("ice-seat.png");
        v = {};
        v.scale = 2;
        w = {};
        w.setTime(840);
        point("ice-exit.png", -23.48f, 14.28f, 1.5708f);
        point("rice-entry.png", -10.15f, 19.f, 1.5708f);
        point("rice-counter.png", -3.76f, 19.f, 1.5708f);
        point("rice-dining.png", -5.14f, 18.44f, 3.14f);
        v.tilt = .34f;
        point("ice-mat.png", -22.06f, 14.28f, -1.45f);
        point("ice-table.png", -25.20f, 18.13f, -1.05f);
        point("rice-table.png", -5.43f, 17.37f, 2.70f);
        point("rice-mat.png", -8.48f, 19.f, 1.42f);
        point("gully.png", -19.52f, 15.34f, -.23f);
        point("kerb.png", -11.11f, 17.6f, -.15f);
        point("quay-stone.png", -17.45f, 47.85f, -.32f);
        point("gutter-east.png", -10.83f, 21.4f, .02f);
        point("kerb-west.png", -19.09f, 22.46f, .17f);
        // Each attendant must approach along the staff aisle and gesture
        // only once the order is paid for. Exercise the actual input path.
        for (int shop=0; shop<2; ++shop) {
            w = {};
            v = {};
            v.scale = 2;
            v.tilt = .12f;
            w.setTime(840);
            const auto &s = tide::detail::shops[shop];
            const auto &b = tide::detail::shopFixtures[shop*tide::detail::perShop];
            w.player = {{s.back+s.side*3.1f, shop ? b.z0+1.5f : b.z1-1.2f},
                        -s.side*1.29f,0};
            assert(w.foodCounter() == shop);
            draw(shop ? "rice-wait.png" : "ice-wait.png");
            tide::Input pay{};
            pay.action = true;
            v.advance(w,pay,1.f/60);
            int frame=0;
            while (w.staff[shop].response == 0 && ++frame<300)
                v.advance(w,{},1.f/60);
            assert(frame<300 && w.rush>0);
            for (int i=0; i<28; ++i) v.advance(w,{},1.f/60);
            draw(shop ? "rice-service.png" : "ice-service.png");
        }
        w = {};
        v = {};
        v.scale = 2;
        v.tilt = 0;
        w.setTime(1300);
        point("night-entry.png", -21.72f, 14.28f, -1.5708f);
        point("night-room.png", -25.08f, 17.42f, -.46f);
        for (int scale : {1, 2}) {
            v.scale = scale;
            for (auto s : tide::detail::shops)
                for (int i = -7; i <= 10; ++i)
                    point(nullptr, s.front() - s.side * i * .47f, (s.door0 + s.door1) * .5f,
                          -s.side * 1.5708f);
        }
        return 0;
    }
    checkWorkers = argc > 2 && std::strcmp(argv[2], "workers") == 0;
    if (checkWorkers || (argc > 2 && std::strcmp(argv[2], "profile") == 0)) {
        using namespace tide;
        using Clock = std::chrono::steady_clock;
        // Use the real raster and resident pages. No file I/O in the timed loop.
        auto measure = [&](const char *name, bool moving) {
            v.orbit = 0;
            draw(name);
            constexpr int frames = 180;
            double bytes = 0, quads = 0, pixels = 0;
            auto start = Clock::now();
            for (int i = 0; i < frames; ++i) {
                if (moving)
                    v.orbit = .95f * std::sin(i * .035f);
                draw(nullptr, false);
                bytes += frameBytes;
                quads += stats.textured_quad_commands;
                pixels += stats.covered_pixels;
            }
            double us = std::chrono::duration<double, std::micro>(Clock::now() - start).count();
            if (checkWorkers) {
                std::printf("%s worker checks passed through frame %u\n", name, workerFrames);
                return;
            }
            std::printf("%s %.1f us %.0f bytes %.1f quads %.0f pixels\n", name, us / frames,
                        bytes / frames, quads / frames, pixels / frames);
        };
        measure("still.png", false);
        measure("street.png", true);
        w.player = {{-33,24.5f}, -.72f, 0};
        measure("market.png", true);
        w.player = {{-12,67}, .84f, 0};
        w.setTime(740);
        measure("pier.png", true);
        v.tilt = -.32f;
        measure("sky.png", true);
        w.setTime(1260);
        measure("night.png", true);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "locations") == 0) {
        using namespace tide;
        auto point = [&](const char *file, float x, float z, float yaw) {
            w.player = {{x,z}, yaw, 0};
            draw(file);
        };
        for (int scale : {1, 2}) {
            v.scale = scale;
            for (int time : {740, 1260}) {
                w.setTime(time);
                point(time == 740 ? "pier-day.png" : "pier-night.png", -12, 67, .84f);
                point(time == 740 ? "shore-day.png" : "shore-night.png", -110, 94, 0);
                point("coast.png", 106, 54, -.3f);
                point("west.png", -129, 93, -.64f);
                point("deck.png", -16, 62, 0);
                w.move = Move::Swim;
                w.lift = -1.73f;
                point(time == 740 ? "water-day.png" : "water-night.png", -4, 65, .93f);
                w.move = Move::Walk;
                w.lift = 0;
                point(time == 740 ? "tree-day.png" : "tree-night.png", -33, 24.5f, -.72f);
                point("tree-east.png", 40, 28, 0);
                point("tree-back.png", -35, 29.2f, 3.14f);
            }
        }
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "navigation") == 0) {
        using namespace tide;
        v.touch = true;
        v.scale = 2;
        draw("radar.png");
        v.orbit = 1.17f;
        draw("rotated.png");
        for (float a : {0.f, .72f, 1.57f, -3.1f}) {
            chart::Radar r(w, a);
            for (Vec p : {w.player.pos, w.objective(), garage, clinic}) {
                auto q = r.world(r.local(p));
                assert(detail::distanceSq(p, q) < .00001f);
            }
            auto forward = r.local(detail::offset(w.player.pos, a, 12));
            assert(std::abs(forward.x) < .001f && forward.z < 0);
        }
        w.player.pos = {-129, 91};
        draw("shore.png");
        for (float x : {westEdge + .5f, eastEdge - .5f})
            for (float z : {southEdge + .5f, nearShore - .5f})
                for (int turn = 0; turn < 16; ++turn) {
                    w.player.pos = {x, z};
                    w.speed = 20.f;
                    v.orbit = turn * .392699f;
                    draw();
                }
        w = {};
        v.orbit = 0;
        v.largeMap = true;
        draw("map.png");
        TouchPad pad;
        pxa::input::Pointer tap{};
        tap.phase = uint8_t(pxa::input::PointerPhase::down);
        chart::Key key(w);
        assert(key.count > 3);
        for (int i = 0; i < key.count; i++) {
            auto p = key.points[i];
            w = {};
            pad.pointer(tap, chart::mapX(p.pos), chart::mapY(p.pos), w, v);
            assert(w.navigation == p.route);
            w.job = w.navigation = Freight;
            pad.pointer(tap, chart::mapX(p.pos), chart::mapY(p.pos), w, v);
            assert(w.navigation == Freight);
        }
        w = {};
        v.entry = 0;
        draw("guide.png");
        v.english = true;
        draw("guide-en.png");
        v.entry = -1;
        draw("map-en.png");
        w.navigation = PaperTrail;
        v.entry = 0;
        for (bool en : {true, false}) {
            v.english = en;
            for (auto phase :
                 {World::Idle, World::Search, World::Sneak, World::Chase, World::Fight, World::Return}) {
                w.trail.phase = phase;
                draw(phase == World::Sneak ? (en ? "sneak-en.png" : "sneak.png") : nullptr);
            }
        }
        for (bool en : {true, false}) {
            v.english = en;
            for (int service : {TaxiRun, Freight, Medic, Minibus, Generator}) {
                w = {};
                w.job = w.navigation = service;
                for (w.leg = 0; w.leg <= (service == Minibus   ? lastStop
                                          : service == Freight ? 2
                                                               : 1);
                     ++w.leg)
                    draw();
            }
            w = {};
            w.navigation = Salvage;
            w.move = Move::Swim;
            draw();
            w.buoy = 3;
            draw();
        }
        w = {};
        w.navigation = Bicycle;
        w.bike.riding = true;
        draw("bike.png");
        w = {};
        w.navigation = Minibus;
        v.entry = -1;
        draw("bus.png");
        v.scale = 1;
        draw("small-map.png");
        v.entry = 0;
        draw("small-guide.png");
        v.largeMap = false;
        draw("small-street.png");
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "roadster") == 0) {
        using namespace tide;
        v.touch = true;
        w.navigation = Bicycle;
        draw("park.png");
        w.player = {{-17, 15}, 0, 0};
        v.advance(w, {.action = true}, .05f);
        assert(w.bike.riding);
        for (int i = 0; i < 26; i++)
            v.advance(w, {.up = true}, .05f);
        v.tilt = -.10f;
        v.orbit = 1.36f;
        draw("ride.png");
        v.orbit = -.68f;
        draw("turn.png");
        v.orbit = 0;
        draw("pedal.png");
        {
            // Same starting line and steering input for bank comparisons.
            auto straight = w;
            for (int side : {-1, 1}) {
                w = straight;
                for (int i = 0; i < 9; ++i)
                    w.pedal({.up=true, .left=side<0, .right=side>0}, .04f);
                assert(w.bike.speed > 4 && w.bike.bank * side > 0 && std::abs(w.bike.bank)<.13f);
                std::printf("Corner %.2f m/s %.2f degrees\n", w.bike.speed, w.bike.bank*57.29578f);
                draw(side < 0 ? "left.png" : "right.png");
            }
            w = straight;
        }
        for (int i = 0; i < 20; ++i)
            v.advance(w, {.brake = true}, .05f);
        for (int i = 0; i < 20; ++i) {
            v.advance(w, {.down = true}, .05f);
            if (i == 9 || i == 17) {
                v.orbit = 1.3f;
                draw(i == 9 ? "push-left.png" : "push-right.png");
            }
        }
        assert(w.bike.walkBack == 1 && w.bike.speed < 0);
        v.orbit = 0;
        v.saddle = 0;
        w.bike.riding = false;
        w.player = {{-125, 91}, -2.23f, 0};
        w.navigation = PaperTrail;
        w.trail.phase = World::Search;
        draw("seam.png");
        w.player = {{-129.45f, 75.6f}, 0, 0};
        draw("clue.png");
        w.player = {{-115.4f, 81.5f}, 2.95f, 0};
        w.trail.phase = World::Sneak;
        w.trail.seen = .46f;
        draw("sneak.png");
        w.trail.phase = World::Chase;
        w.trail.limit = 22;
        w.player = {{-110, 80}, 3.14f, 0};
        draw("run.png");
        v.orbit = 1.34f;
        w.player.pos.z = 77.15f;
        w.trail.phase = World::Fight;
        w.trail.windup = .54f;
        draw("fight.png");
        v.largeMap = true;
        v.entry = 0;
        draw("note.png");
        v.largeMap = false;
        for (bool english : {false, true})
            for (int scale : {1,2}) {
                v.english = english;
                v.scale = scale;
                for (auto phase : {World::Idle,World::Search,World::Sneak,World::Chase,
                                   World::Fight,World::Return}) {
                    w.trail.phase=phase;
                    w.trail.line=3;
                    w.player.pos=detail::offset(w.trailGoal(),0,-1.3f);
                    draw();
                    if (phase==World::Chase) {
                        w.trail.quiet=!w.trail.quiet;
                        draw();
                    }
                }
                w.caseThanks=1;
                draw();
                w.caseThanks=0;
                w.bulletin=2;
                w.failure=Failure::Lost;
                draw();
                w.bulletin=0;
            }
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "quay") == 0) {
        w.driving = true;
        w.model = tide::CarType::Lorry;
        w.job = tide::Freight;
        w.jobClock = 41;
        w.leg = 2;
        w.hauls = 1;
        w.car = {{-110, 43}, 0, 0};
        w.player = w.car;
        v.tilt = -.17f;
        w.setTime(970);
        draw("approach.png");
        w.car.pos.z = 58;
        w.player = w.car;
        v.tilt = -.27f;
        v.orbit = -.065f;
        draw("loading.png");
        w.car.pos.z = 87;
        w.player = w.car;
        v.tilt = -.12f;
        v.orbit = -1.87f;
        draw("berth.png");
        w.driving = false;
        w.player = {{-128.8f, 84.2f}, -2.07f, 0};
        v.orbit = 0;
        draw("tug.png");
        w.driving = true;
        w.player = w.car;
        v.tilt = -.26f;
        v.orbit = 3.04f;
        w.setTime(1100);
        draw("gantry.png");
        v.largeMap = true;
        draw("map.png");
        assert(!tide::streetTiles.stats.errors);
        return 0;
    }
    if (argc > 2 && std::strcmp(argv[2], "district") == 0) {
        // Cold start, partial reads, camera cuts and return to the same street.
        // Keep the camera still while pages arrive to exercise cached draw lists.
        auto &stream = tide::district;
        draw("cold.png", false);
        std::array<uint16_t, std::size(color)> cold, loaded;
        std::copy_n(color, cold.size(), cold.begin());
        assert(districtTest::read(stream, 1));
        draw(nullptr, false);
        assert(std::equal(cold.begin(), cold.end(), color));
        draw("loaded.png");
        std::copy_n(color, loaded.size(), loaded.begin());
        assert(loaded != cold);
        auto initial = w;
        for (auto destination : {tide::Vec{110, -52}, tide::Vec{-133, -84}, tide::Vec{-16, 47}}) {
            w.player.pos = destination;
            draw(nullptr, false);
            for (int i = 0; i < 120 && stream.waiting(); ++i) {
                districtTest::read(stream);
                draw(nullptr, false);
            }
            assert(!stream.urgent());
        }
        w = initial;
        draw("return.png");
        assert(std::equal(loaded.begin(), loaded.end(), color));
        assert(stream.stats.evictions > 0 && !stream.stats.errors);
        printf("Cold start and return passed after %u evictions.\n", stream.stats.evictions);
        return 0;
    }
#include "night_render.inc"
    // Repeatable real-time inputs, with camera cuts between independent checks.
    if (argc > 2) {
        FILE *movie = std::fopen("playback.rgb565", "wb");
        assert(movie);
        FILE *audio = std::fopen("events.tsv", "w");
        assert(audio);
        unsigned frame = 0;
        tide::SoundEvents foley;
        auto cue = [&](tide::Cue id, int track, int gain, bool loop) {
            std::fprintf(audio, "%u %s %d %d %d\n", frame,
                         id == tide::Silence ? "stop" : tide::sounds[id], track, gain, int(loop));
        };
        auto play = [&](int frames, tide::Input input, float orbit = 0.f, bool fixedBearing = false) {
            for (int i = 0; i < frames; i++) {
                v.orbit += (orbit - v.orbit) * .12f;
                v.advance(w, input, 1 / 30.f);
                // Hold a side view through the half-turn to inspect hand/foot contacts.
                if (fixedBearing)
                    v.orbit = orbit - w.player.yaw - v.lag;
                foley.update(w, false, input.brake, cue);
                frame++;
                input.action = input.light = input.attack = input.jump = false;
                draw();
                assert(fwrite(color, sizeof(color), 1, movie) == 1);
            }
        };
        auto reset = [&]() {
            for (int ch = 0; ch < 6; ch++)
                cue(tide::Silence, ch, 0, false);
            foley = {};
            w = {};
            v = {};
            v.scale = 2;
        };
        if (argc > 3) {
            auto dialogue = [&](int chapter, tide::Conversation kind, int ending = 0) {
                reset();
                v.touch = true;
                w.chapter = chapter;
                w.talk = kind;
                w.ending = ending;
                v.film.start(w);
                assert(v.film.playing());
                w.player = v.film.actor(w);
                if (v.film.arriving()) w.player.pos = {-29.34f, 42.91f};
                if (v.film.restoring()) w.player.pos = {-9.3f, 41.04f};
                int prior = -1;
                while (v.film.playing()) {
                    if (prior != v.film.take()) {
                        prior = v.film.take();
                        std::fprintf(audio, "%u %s%02d 5 -2 0\n", frame, w.mandarin ? "take" : "yue",
                                     prior);
                    }
                    draw();
                    assert(fwrite(color, sizeof(color), 1, movie) == 1);
                    frame++;
                    v.elapsed += 1.f / 30;
                    tide::filmSounds(v.film, 1.f / 30, cue);
                    v.film.tick(1.f / 30, false, false);
                }
                cue(tide::Silence, 5, 0, false);
            };
            using C = tide::Conversation;
            auto still = [&](int frames) {
                draw();
                for (int i = 0; i < frames; i++) {
                    assert(fwrite(color, sizeof(color), 1, movie) == 1);
                    frame++;
                }
            };
            if (argc > 4) {
                dialogue(0, C::Cafe);
                dialogue(1, C::Foreman);
                dialogue(2, C::Tape);
                dialogue(3, C::Shop);
                dialogue(4, C::Frequency);
                dialogue(5, C::DispatchCall);
                dialogue(6, C::Restored);
                dialogue(6, C::Ledger);
                dialogue(7, C::Foreman);
                dialogue(7, C::Meter);
                dialogue(9, C::Decision);
                still(66);
                for (int path : {1, 2}) {
                    dialogue(10, C::Handover, path);
                    dialogue(11, C::Epilogue, path);
                }
                std::fclose(movie);
                std::fclose(audio);
                return 0;
            }
            auto drive = [&](tide::Vec p, float yaw, tide::CarType type) {
                reset();
                w.car = {p, yaw, 0};
                w.player = w.car;
                w.driving = true;
                w.model = type;
                v.carBlend = 1;
                v.touch = true;
            };
            v.touch = true;
            play(28, {});
            play(38, {.up = true, .sprint = true});
            tide::TouchPad touch;
            auto contact = [&](int id, pxa::input::PointerPhase phase, float x, float y) {
                pxa::input::Pointer e{};
                e.phase = uint8_t(phase);
                e.pointer_id = id;
                touch.pointer(e, x, y, w, v);
            };
            using enum pxa::input::PointerPhase;
            contact(0, down, 51, 93);
            contact(1, down, 98, 51);
            for (int i = 0; i < 90; i++) {
                contact(0, move, 51 - 8.f * std::sin(i * .035f), 81);
                contact(1, move, 98 + i * .44f, 51 + 11 * std::sin(i * .035f));
                tide::Input input;
                tide::TouchPad::move(v, w, input);
                play(1, input, v.orbit);
            }
            contact(0, up, 51, 81);
            contact(1, up, 137, 51);
            play(25, {}, v.orbit);
            dialogue(0, C::Cafe);
            still(30);
            reset();
            v.touch = true;
            w.player = {{-8.4f, 29.2f}, .83f, 0};
            play(68, {}, -.31f);
            reset();
            v.touch = true;
            w.player = {{8.2f, 32.6f}, 2.72f, 0};
            v.tilt = -.28f;
            play(55, {}, .26f);
            reset();
            v.touch = true;
            w.player = {{-23.86f, -91.7f}, 3.14f, 0};
            play(68, {.up = true}, .15f);
            reset();
            v.touch = true;
            v.largeMap = true;
            w.chapter = 1;
            v.entry = 1;
            still(54);
            dialogue(2, C::Tape);
            drive(tide::generatorYard, 1.57f, tide::CarType::Pickup);
            w.chapter = 8;
            play(28, {});
            play(21, {.action = true});
            assert(w.job == tide::Generator);
            play(68, {.up = true}, -.5f);
            drive(tide::clinic, 0, tide::CarType::Van);
            play(30, {}, -1.2f);
            play(20, {.action = true}, -1.2f);
            assert(w.job == tide::Medic);
            play(51, {.up = true}, -.37f);
            reset();
            v.touch = true;
            w.navigation = tide::Salvage;
            w.player = {tide::poolEntry, 1.57f, 0};
            play(29, {});
            play(40, {.action = true});
            play(72, {.up = true, .sprint = true}, .43f);
            dialogue(9, C::Decision);
            still(56);
            drive(tide::taxiStand, 1.57f, tide::CarType::Taxi);
            play(18, {});
            play(21, {.action = true});
            assert(w.job == 1);
            play(42, {.up = true, .attack = true}, -.60f);
            drive({110, 4}, 0, tide::CarType::Taxi);
            w.navigation = w.job = 1;
            w.leg = 1;
            w.jobClock = 26;
            w.speed = 9;
            play(44, {.up = true}, .26f);
            play(44, {.brake = true});
            play(92, {});
            assert(w.fares == 1);
            drive(tide::freightDepot, 0, tide::CarType::Van);
            v.orbit = -1.19f;
            play(21, {.action = true}, -1.19f);
            assert(w.job == 2);
            play(62, {.up = true}, -.31f);
            drive({-16, -124}, tide::detail::pi, tide::CarType::Coupe);
            w.car.frontDamage = .47f;
            w.speed = 12;
            play(36, {.up = true}, .65f);
            assert(w.car.fire > 0);
            play(66, {}, 1.26f);
            play(46, {}, .84f);
            play(35, {}, .93f);
            assert(w.explosions == 1 && !w.driving);
            play(62, {}, 1.09f);
            reset();
            w.player = {{-16, 38}, 0, 0};
            for (int j = 0; j < 79; j++) {
                w.setTime(960 + j * 2.7f);
                play(1, {}, .44f);
            }
            play(19, {}, .53f);
            dialogue(11, C::Epilogue, 1);
            std::fclose(movie);
            std::fclose(audio);
            return 0;
        }
        play(20, {});
        play(38, {.up = true}, -1.05f);
        draw("walk.png");
        play(47, {.up = true, .sprint = true}, -1.36f);
        draw("run.png");
        play(28, {.up = true, .sprint = true}, -.12f);
        play(17, {});
        play(28, {.right = true});
        play(17, {});
        reset();
        play(13, {});
        play(40, {.action = true}, -.36f);
        play(38, {.up = true}, 1.23f);
        draw("road.png");
        play(43, {.up = true});
        play(31, {.brake = true, .light = true});
        play(21, {}, .42f);
        play(41, {.action = true});
        play(17, {}, -.34f);
        reset();
        w.player = {{-20.9f, 13.33f}, 0, 0};
        play(68, {.up = true}, -.47f);
        draw("shopwalk.png");
        w.setTime(1260);
        play(35, {.up = true}, -.72f);
        reset();
        w.player = {{-16, 64.5f}, 1.22f, 0};
        play(25, {});
        draw("water.png");
        play(43, {}, -.86f);
        w.setTime(1260);
        play(45, {}, .51f);
        draw("tide.png");
        reset();
        w.driving = true;
        w.car = {{-16, 32}, 0, 0};
        w.player = w.car;
        play(42, {.up = true, .right = true}, -1.13f);
        draw("steer.png");
        play(32, {.up = true, .right = true}, -.58f);
        play(21, {.brake = true});
        reset();
        w.player = {{-19.09f, 16.36f}, -1.56f, 0};
        play(21, {});
        play(65, {.action = true});
        play(12, {.action = true});
        reset();
        w.player = {{-20.97f, 23.05f}, 0, 0};
        v.orbit = -.84f;
        play(22, {}, -.84f);
        play(37, {.attack = true}, -.87f);
        assert(w.broken == 1);
        play(32, {.up = true}, -.56f);
        reset();
        w.player = {{-11.55f, 20.1f}, 0, 0};
        play(17, {}, -.46f);
        play(51, {.action = true}, -1.63f);
        assert(w.thefts == 1);
        play(29, {.up = true}, -1.24f);
        for (auto model : {tide::CarType::Van, tide::CarType::Pickup}) {
            reset();
            w.car = {{-16, 26}, 0, 0};
            w.driving = true;
            w.player = w.car;
            w.model = model;
            v.orbit = -2.04f;
            play(49, {.up = true, .right = true}, -1.58f);
        }
        reset();
        w.player = {{-16, 32}, 0, 0};
        w.people[0] = {{-16, 33.08f}, tide::detail::pi, 0};
        v.orbit = 1.18f;
        play(6, {}, 1.18f);
        play(33, {.attack = true}, 1.18f);
        reset();
        w.player = {{-30.1f, 49.15f}, -1.57f, 0};
        play(85, {.up = true, .sprint = true});
        reset();
        w.chapter = 3;
        w.cash = 58;
        w.player = {{13.45f, -37.36f}, .15f, 0};
        play(33, {.action = true});
        assert(w.talk == tide::Conversation::Shop);
        play(45, {.action = true});
        assert(w.chapter == 4 && w.hasFuse);
        w.step({.cancel = true}, 0);
        w.player = {{7.46f, -36.52f}, .7f, 0};
        play(15, {.action = true});
        assert(w.talk == tide::Conversation::Frequency);
        for (int i = 0; i < 3; i++) {
            w.step({.up = true}, 0);
            play(8, {});
        }
        play(21, {});
        w.step({.action = true}, 0);
        assert(w.chapter == 5 && w.talk == tide::Conversation::DispatchCall);
        // Close the call before interacting with the pier switch.
        play(15, {.action = true});
        w.player = {{-9.72f, 41.54f}, 1.55f, 0};
        play(57, {.action = true});
        assert(w.chapter == 6);
        reset();
        w.player = {{-16, 32}, 0, 0};
        v.orbit = 1.23f;
        play(11, {}, 1.23f);
        play(31, {.up = true, .jump = true}, 1.30f);
        reset();
        w.player = {{-5.9f, 30.4f}, 0, 0};
        v.orbit = -1.14f;
        play(11, {}, -1.14f);
        play(36, {.jump = true}, -1.3f);
        reset();
        w.player = {{-4, 27.42f}, 0, 0};
        v.orbit = -.78f;
        play(45, {.action = true}, -1.95f);
        reset();
        w.player = {{-8.73f, 62}, 1.57f, 0};
        v.orbit = -1.12f;
        play(30, {.action = true}, -1.53f);
        play(22, {.up = true}, -1.59f);
        play(24, {.down = true}, -.98f);
        play(58, {.action = true}, 1.07f);
        reset();
        w.car = {{28.f, 11.f}, 0.f, 0};
        w.player = w.car;
        w.driving = true;
        w.model = tide::CarType::Van;
        v.orbit = -2.12f;
        play(44, {}, -1.15f);
        reset();
        w.car = {{-16, -81}, tide::detail::pi, 0};
        w.player = w.car;
        w.driving = true;
        play(100, {.up = true, .action = true});
        play(67, {.up = true}, 2.12f);
        assert(w.car.frontDamage > .35f);
        play(35, {}, 2.32f);
        reset();
        // Time-lapse of the same street, with a fixed camera.
        for (int frame = 0; frame < 168; ++frame) {
            w.setTime(270 + frame * 6.f);
            play(1, {});
        }
        std::fclose(movie);
        std::fclose(audio);
    }
    w = {};
    v = {};
    v.scale = 2;
    w.player = {{-7.8f, 41.95f}, -1.66f, 0};
    w.setTime(1260);
    draw("lightson.png");
    v.advance(w, {.action = true}, 1 / 30.f);
    assert(!w.pierLights);
    draw("lightsoff.png");
    w = {};
    v = {};
    v.scale = 2;
    w.driving = true;
    w.car = {{25, -27.5f}, tide::detail::pi, 0};
    w.player = w.car;
    w.speed = 11;
    v.orbit = .94f;
    for (int i = 0; i < 70 && !w.carImpact.sequence; i++)
        v.advance(w, {.up = true}, 1 / 60.f);
    assert(w.carImpact.kind == tide::ImpactKind::Vehicle);
    draw("impact.png");
    w = {};
    v = {};
    v.scale = 2;
    v.scale = 1;
    draw();
    v.scale = 2;
    draw("start.png");
    // Exercise two independent pointer captures across the screen midpoint.
    {
        using namespace pxa::input;
        tide::TouchPad touches;
        {
            pxa::game::RenderInfo panel{};
            panel.render_width = 160;
            panel.render_height = 120;
            Pointer down{};
            down.phase = uint8_t(PointerPhase::down);
            assert(touches.surfacePointer(down, 789, 420, 854, 480, panel, w, v) == 0);
            assert(touches.surfacePointer(down, 699, 420, 854, 480, panel, w, v) == controller_a);
            assert(v.touchHeld == controller_a);
            down.phase = uint8_t(PointerPhase::up);
            touches.surfacePointer(down, 811, 400, 854, 480, panel, w, v);
            assert(!v.touchHeld);
            down.phase = uint8_t(PointerPhase::down);
            assert(touches.surfacePointer(down, 607, 424, 854, 480, panel, w, v) == controller_b);
            touches.clear(v);
            panel.render_width = 320;
            panel.render_height = 240;
            assert(touches.surfacePointer(down, 699, 420, 854, 480, panel, w, v) == controller_a);
            touches.clear(v);
            assert(touches.surfacePointer(down, 296, 210, 320, 240, panel, w, v) == controller_a);
            touches.clear(v);
        }
        auto event = [&](int id, PointerPhase phase, float x, float y) {
            Pointer e{};
            e.phase = uint8_t(phase);
            e.pointer_id = id;
            return touches.pointer(e, x, y, w, v);
        };
        event(0, PointerPhase::down, 30, 93);
        event(1, PointerPhase::down, 101, 55);
        event(0, PointerPhase::move, 30, 76);
        event(1, PointerPhase::move, 122, 67);
        assert(v.stickY > .99f && v.tilt > .11f && v.orbit > .55f);
        draw("touch.png");
        auto start = w.player.pos;
        float target = w.player.yaw + v.lag + v.orbit;
        for (int i = 0; i < 15; i++) {
            tide::Input in;
            tide::TouchPad::move(v, w, in);
            v.advance(w, in, 1 / 60.f);
            assert(std::abs(tide::detail::wrapAngle(w.player.yaw + v.orbit + v.lag - target)) < .001f);
        }
        assert(w.player.pos.x > start.x && w.player.pos.z > start.z);
        event(1, PointerPhase::move, 72, 14);
        event(1, PointerPhase::up, 72, 14);
        assert(!event(0, PointerPhase::up, 30, 76) && !v.stickVisible && v.tilt < -.26f);
        assert(event(2, PointerPhase::down, 148, 105) == controller_a);
        event(2, PointerPhase::cancel, 82, 24);
        assert(v.touchHeld == 0);
        event(0, PointerPhase::down, 55, 90);
        event(0, PointerPhase::move, 83, 89);
        assert(v.stickX > .9f);
        event(0, PointerPhase::cancel, 113, 88);
        assert(v.stickX == 0 && !v.stickVisible);
        w = {};
        v = {};
        v.scale = 2;
        v.touch = true;
        draw("touch-idle.png");
        assert(event(0, PointerPhase::down, 10, 32) == controller_select);
        v.largeMap = true;
        assert(event(0, PointerPhase::down, 91, 9) == controller_x);
        v.entry = 1;
        assert(event(0, PointerPhase::down, 29, 100) == controller_left);
        assert(event(0, PointerPhase::down, 129, 100) == controller_a);
        v.largeMap = false;
        v.entry = -1;
        w.talk = tide::Conversation::Decision;
        v.film.start(w);
        assert(event(0, PointerPhase::down, 142, 8) == controller_b);
        v.film.tick(0, false, true);
        assert(!event(0, PointerPhase::down, 66, 74) && w.choice == 1);
        assert(event(0, PointerPhase::down, 48, 100) == controller_a);
        w = {};
        v.film = {};
        for (int scale : {1, 2})
            for (float tilt : {-.31f, .0f, .51f})
                for (int i = 0; i < 34; i++) {
                    v.scale = scale;
                    v.tilt = tilt;
                    v.orbit = (i - 17) * .185f;
                    draw();
                }
        w = {};
        v = {};
        v.scale = 2;
    }

    v.paused = true;
    draw("pause.png");
    v.paused = false;
    v.largeMap = true;
    draw("map.png");
    v.largeMap = false;
    w.setTime(1260);
    draw("night.png");
    w.setTime(990);
    v.orbit = 3.14159f;
    draw("portrait.png");
    // Backing up to the door while looking at the cafe must not leave
    // the chase camera pointing back at the grille. The radar uses this yaw too.
    for (float look : {-3.12f, -1.6f, .7f, 3.12f}) {
        auto driver = w;
        auto camera = v;
        camera.touch = true;
        camera.orbit = look;
        const float initial = driver.player.yaw + look;
        camera.advance(driver, {.action = true}, 1.f / 30);
        assert(driver.driving && camera.transit > 0);
        float last = initial;
        for (int i = 0; i < 40; ++i) {
            const float facing = camera.transit > 0 ? camera.transitYaw(driver) : driver.car.yaw;
            const float yaw = camera.followYaw(driver, facing);
            assert(std::abs(tide::detail::wrapAngle(yaw - last)) < .15f);
            if (!i) assert(std::abs(tide::detail::wrapAngle(yaw - initial)) < .001f);
            last = yaw;
            camera.advance(driver, {}, 1.f / 30);
        }
        assert(std::abs(tide::detail::wrapAngle(last - driver.car.yaw)) < .001f);
        camera.orbit = .58f;
        camera.advance(driver, {}, 1.f / 30);
        assert(std::abs(camera.orbit - .58f) < .001f);
    }
    v.orbit = 0;
    for (int i = 0; i < 40; i++) {
        v.advance(w, {.action = i == 0}, 1 / 30.f);
        if (i == 16)
            draw("open.png");
        if (i == 22)
            draw("seat.png");
    }
    assert(w.driving && v.transit == 0 && v.door == 0);
    for (int i = 0; i < 40; i++)
        v.advance(w, {.action = i == 0}, 1 / 30.f);
    assert(!w.driving && v.transit == 0);
    w = {};
    v = {};
    v.scale = 2;
    w.player = {{-18.5f, 11.5f}, -.32f, 0};
    draw("sign-front.png");
    w.player = {{-18.5f, 23.9f}, tide::detail::pi + .32f, 0};
    draw("sign-back.png");
    w.player = {{-16, 34}, 0, 0};
    draw("gate-front.png");
    w.player = {{-16, 50}, tide::detail::pi, 0};
    draw("gate-back.png");
    w.player = {{-19.95f, 18}, -1.5707963f, 0};
    draw("straight.png");
    w.player = {{-19.95f, 14}, -.67f, 0};
    draw("angle.png");
    w.player = {{-21.1f, 14}, -.14f, 0};
    draw("grazing.png");
    w.player = {{-20.75f, 22}, .51f, 0};
    draw("corner.png");
    w.player = {{-4.6f, 11}, .07f, 0};
    draw("shop.png");
    w = {};
    w.driving = true;
    w.player = w.car;
    draw("drive.png");
    v.orbit = 1.1f;
    draw("coupe.png");
    for (int i = 0; i < 72; i++) {
        v.orbit = i * tide::detail::pi / 36;
        if (i % 9 == 0) {
            char name[32];
            sprintf(name, "car-%02d.png", i);
            draw(name);
        } else
            draw();
    }
    // Check the opening door from both sides. The posts must stay with the roof.
    w.car = {{-16, 33}, 0, 0};
    w.player = w.car;
    v.orbit = -1.95f;
    draw("quarter.png");
    v.transit = .5f;
    v.carBlend = 1;
    v.curb = w.car;
    v.door = .93f;
    draw("quarter-open.png");
    v.door = -.93f;
    v.orbit = 1.95f;
    draw("reverse-open.png");
    for (int side : {-1, 1}) {
        v.door = side;
        for (int i = 0; i < 72; ++i) {
            v.orbit = i * tide::detail::pi / 36;
            draw();
        }
    }
    v.orbit = 1.95f;
    v.door = 0;
    v.transit = 0;
    w.setTime(1260);
    draw("side-night.png");
    w.setTime(990);
    v.orbit = -1.5707963f;
    draw("profile.png");
    w = {};
    v = {};
    v.scale = 2;
    for (int mode : {0, 1}) {
        w.driving = mode;
        for (auto p : {tide::Vec{-16, 14}, tide::Vec{-21, 17}, tide::Vec{-30, 46}, tide::Vec{11, -38},
                       tide::Vec{23, -12}, tide::Vec{-16, 54}}) {
            w.player.pos = p;
            if (mode)
                w.car.pos = p;
            for (int i = 0; i < 48; ++i) {
                v.orbit = i * (tide::detail::pi / 24);
                w.setTime(i % 2 ? 1260 : 990);
                draw();
            }
        }
    }
    // Interact with both shop floors and actors in their actual world coordinates.
    auto visit = [&](float x, float z, float yaw) {
        v = {};
        v.scale = 2;
        w.player = {{x, z}, yaw, 0};
    };
    auto accept = [&]() { w.step({.action = true}, 0); };
    {
        using namespace pxa::input;
        static uint16_t panelColor[512 * 512], panelDepth[512 * 512];
        const auto regular = target;
        struct Panel {
            int width, height;
            bool circle;
            int corner;
        };
        for (auto screen :
             {Panel{854, 480, false, 0}, Panel{412, 412, true, 206}, Panel{480, 320, false, 32},
              Panel{240, 320, false, 0}, Panel{320, 240, false, 0}, Panel{240, 240, false, 0}}) {
            for (int quality : {1, 2}) {
                w = {};
                v = {};
                v.touch = true;
                v.scale = quality;
                auto &vp = v.viewport;
                vp = tide::Viewport::fit(screen.width, screen.height, quality, screen.circle, 0, 0, 0, 0,
                                         screen.corner);
                auto u = vp.hud;
                int zoom = pxa_surface_fit_scale(vp.width, vp.height, screen.width, screen.height);
                assert(zoom && screen.width - vp.width * zoom < zoom &&
                       screen.height - vp.height * zoom < zoom);
                assert(u.left() >= -.01f && u.top() >= -.01f &&
                       u.right() + 160 * u.unit <= vp.width + .01f &&
                       u.bottom() + 120 * u.unit <= vp.height + .01f);
                if (screen.circle)
                    assert(std::hypot(80.f * u.unit, 60.f * u.unit) <= vp.width * .5f + .01f);
                pxa::game::RenderInfo geometry{};
                geometry.render_width = vp.width;
                geometry.render_height = vp.height;
                tide::TouchPad pad;
                Pointer event{};
                auto touch = [&](float x, float y) {
                    int dx = (screen.width - zoom * vp.width) / 2,
                        dy = (screen.height - zoom * vp.height) / 2;
                    event.phase = uint8_t(PointerPhase::down);
                    auto key = pad.surfacePointer(event, int(x * zoom) + dx, int(y * zoom) + dy,
                                                  screen.width, screen.height, geometry, w, v);
                    event.phase = uint8_t(PointerPhase::up);
                    pad.surfacePointer(event, 0, 0, screen.width, screen.height, geometry, w, v);
                    return key;
                };
                assert(touch(u.right() + 148 * u.unit, u.bottom() + 105 * u.unit) == controller_a);
                assert(touch(u.right() + 125 * u.unit, u.bottom() + 106 * u.unit) == controller_b);
                assert(touch(u.right() + 142 * u.unit, u.top() + 10 * u.unit) == controller_start);
                assert(touch(u.left() + 14 * u.unit, u.top() + 33 * u.unit) == controller_select);
                assert(touch(u.left() + 19 * u.unit, u.top() + 10 * u.unit) ==
                       (controller_select | controller_x));
                v.largeMap = true;
                assert(touch(u.x + 99 * u.unit, u.y + 9 * u.unit) == controller_x);
                auto clerk = tide::World::clerk.pos;
                touch(u.x + tide::chart::mapX(clerk) * u.unit, u.y + tide::chart::mapY(clerk) * u.unit);
                assert(w.navigation == tide::PaperTrail);
                w.navigation = tide::Story;
                v.largeMap = false;
                target = {panelColor,
                          panelDepth,
                          uint32_t(vp.width),
                          uint32_t(vp.width),
                          uint16_t(vp.width),
                          uint16_t(vp.height),
                          0,
                          PXA_RASTER_SCRATCH_DEPTH16};
                auto frameAt = [&](const char *kind) {
                    char name[56];
                    std::snprintf(name, sizeof name, "%dx%d-%d-%s.png", screen.width, screen.height,
                                  quality, kind);
                    draw(name);
                };
                frameAt("street");
                if (vp.width == 427 && vp.height == 240) {
                    // A parked camera must not lose the facade when a pedestrian
                    // crosses the other edge of the frame. Test depth independently
                    // of changing evening lights, mobile UI and palette cycling.
                    auto prior = w;
                    w.setTime(19 * 60);
                    unsigned short shop[20 * 26];
                    for (int sample = 0; sample < 14; ++sample) {
                        for (int j = 0; j < 125; ++j)
                            w.step(tide::Input{}, .05f);
                        draw();
                        for (int y = 0; y < 26; ++y)
                            for (int x = 0; x < 20; ++x) {
                                auto d = panelDepth[(y + 91) * vp.width + x + 402];
                                auto &reference = shop[y * 20 + x];
                                if (!sample)
                                    reference = d;
                                assert(d && d == reference);
                            }
                    }
                    w = prior;
                }
                v.paused = true;
                frameAt("pause");
                v.clip=0;
                frameAt("clips");
                v.clip=-1;
                v.paused = false;
                v.largeMap = true;
                w.navigation = tide::Minibus;
                frameAt("map");
                v.largeMap = false;
                w.player = {{24.85f, 18.7f}, 0, 0};
                accept();
                accept();
                frameAt("bus");
                for (int j = 0; j < 32; ++j) {
                    v.orbit = 2 * tide::detail::pi * j / 32;
                    v.tilt = .16f * std::sin(v.orbit);
                    if (j == 16)
                        w.setTime(1230);
                    draw();
                }
            }
        }
        target = regular;
        w = {};
        v = {};
    }
    for (int scale : {1, 2})
        for (bool english : {false, true}) {
            w = {};
            visit(24.85f, 18.7f, -1.57f);
            v.english = english;
            v.touch = true;
            v.scale = scale;
            w.navigation = tide::Minibus;
            bool save = scale == 2 && !english;
            v.largeMap = true;
            draw(save ? "minibus-map.png" : nullptr);
            v.entry = 0;
            draw(save ? "minibus-notes.png" : nullptr);
            v.entry = -1;
            v.largeMap = false;
            accept();
            assert(w.model == tide::CarType::Shuttle && w.driving);
            draw(save ? "minibus-depot.png" : nullptr);
            accept();
            for (int i = 0; i < 5; ++i)
                w.step({}, .14f);
            v.orbit = 1.04f;
            draw(save ? "minibus-pickup.png" : nullptr);
            for (int i = 0; i < 14; ++i) {
                w.step({}, .14f);
                if (i == 5)
                    draw(save ? "minibus-step.png" : nullptr);
            }
            assert(w.leg == 1);
            v.orbit = 0;
            draw(save ? "minibus-hill.png" : nullptr);
            w.leg = 3;
            w.car = {{-7.f, 33.f}, -1.57f, 0};
            w.player = w.car;
            draw(save ? "minibus-pier.png" : nullptr);
            w.leg = tide::lastStop;
            w.car.pos = tide::lineStops[tide::lastStop];
            w.player = w.car;
            w.prepareStop();
            w.dwell = .98f;
            v.orbit = -1.3f;
            draw(save ? "minibus-arrival.png" : nullptr);
        }
    w = {};
    w.setTime(1260);
    visit(-17.35f, 14.45f, -.71f);
    v.elapsed = 1.19f;
    draw("neon.png");
    visit(-19.8f, 19.88f, -1.54f);
    draw("dim-sum.png");
    visit(13, 27.8f, 3.14f);
    draw("market-night.png");
    visit(-16, 33.45f, 0);
    w.pierLights = false;
    draw("pier-off.png");
    w.pierLights = true;
    draw("pier-on.png");
    visit(-106.2f, -84.3f, 1.57f);
    draw("waybill.png");
    visit(115.31f, -18, 1.57f);
    w.chapter = 7;
    draw("meter-off.png");
    static uint16_t unpowered[320 * 240];
    std::copy_n(color, 320 * 240, unpowered);
    w.chapter = 9;
    draw("meter-on.png");
    // Same view and time. The backup appears above the meter on delivery.
    assert(!std::equal(color + 32 * 320, color + 71 * 320, unpowered + 32 * 320));
    w.chapter = 7;
    draw();
    assert(std::equal(color + 32 * 320, color + 71 * 320, unpowered + 32 * 320));
    visit(-111, 28, -1.57f);
    w.chapter = 8;
    draw("yard-stock.png");
    w.job = tide::Generator;
    draw("loaded.png");
    w.job = 0;
    draw("stock-restored.png");
    w = {};
    w.setTime(18 * 60 + 9);
    visit(-17.6f, 43, -.45f);
    v.tilt = -.24f;
    draw("evening.png");
    w.setTime(21 * 60);
    {
        // Compare the same frame on the legacy and edge-aware renderers.
        visit(-16, 14.8f, -.78f);
        v.tilt = -.24f;
        v.elapsed = 5.5f;
        draw();
        draw("sodium-raw.png", true, false);
        static uint16_t rgb[320*240], z[320*240];
        memcpy(rgb, color, sizeof(rgb));
        memcpy(z, depth, sizeof(z));
        draw("sodium.png");
        int changed = 0;
        for (int i = 0; i < 320*240; ++i) {
            assert(z[i] == depth[i]);
            if (rgb[i] == color[i]) continue;
            assert(i%320 >= 72 && i%320 < 248 && i/320 >= 80 && i/320 < 200);
            ++changed;
        }
        assert(changed > 0 && changed < 320*240/10);
        printf("Depth resolve changed %d colours, no depth or HUD changes\n", changed);
        v.elapsed += 1.25f;
        draw("sodium-drift.png");
    }
    visit(-16, 10.1f, -.49f);
    v.tilt = -.18f;
    draw("arcade-night.png");
    visit(-16, 22.3f, -.04f);
    w.pierLights = true;
    draw("quay-night.png");
    visit(-18.9f, 17.02f, -1.14f);
    draw("ice-house.png");
    visit(-12.71f, 17.68f, 1.55f);
    v.tilt = -.169f;
    draw("roast.png");
    visit(-42.2f, -6.6f, 0);
    draw("herbal.png");
    visit(-.55f, -6.6f, 0);
    draw("tailor.png");
    visit(-16, 18.07f, .61f);
    v.tilt = -.16f;
    draw("lamplit.png");
    w = {};
    visit(-19.09f, 16.36f, -1.56f);
    draw("tea.png");
    accept();
    assert(w.talk == tide::Conversation::Cafe);
    draw("cafe.png");
    accept();
    assert(w.chapter == 1);
    visit(-28.78f, 44.f, 3.05f);
    accept();
    assert(w.talk == tide::Conversation::Foreman);
    draw("docktalk.png");
    accept();
    assert(w.chapter == 2);
    visit(-30.1f, 48.99f, -1.57f);
    draw("stairs.png");
    visit(-33.56f, 49.21f, -1.57f);
    draw("climb.png");
    visit(-40.22f, 46.65f, 3.1f);
    draw("upper.png");
    visit(-40.32f, 42.89f, 3.1f);
    accept();
    assert(w.talk == tide::Conversation::Tape);
    draw("tape.png");
    accept();
    assert(w.chapter == 3);
    visit(14.36f, -38.64f, -1.4f);
    draw("store.png");
    visit(13.28f, -37.42f, .15f);
    accept();
    assert(w.talk == tide::Conversation::Shop);
    draw("shop-menu.png");
    accept();
    assert(w.hasFuse && w.cash == 38);
    draw("purchased.png");
    w.step({.cancel = true}, 0);
    visit(7.23f, -39.82f, 0);
    draw("arcade.png");
    visit(7.1f, -36.4f, .7f);
    accept();
    assert(w.talk == tide::Conversation::Frequency);
    for (int i = 0; i < 3; i++)
        w.step({.up = true}, 0);
    draw("tune.png");
    accept();
    assert(w.chapter == 5 && w.talk == tide::Conversation::DispatchCall);
    accept();
    assert(w.talk == tide::Conversation::None);
    visit(-9.84f, 41.86f, 1.55f);
    accept();
    assert(w.chapter == 6 && w.cash == 158);
    draw("finale.png");
    w = {};
    visit(-11.55f, 20.1f, 0);
    draw("hail.png");
    accept();
    assert(w.thefts == 1 && w.model == tide::CarType::Taxi);
    v.orbit = -2.17f;
    draw("taxi.png");
    for (auto type : {tide::CarType::Van, tide::CarType::Pickup}) {
        w.car = {{-16, 32}, 0, 0};
        w.player = w.car;
        w.model = type;
        v.orbit = -2.12f;
        draw(type == tide::CarType::Van ? "van.png" : "pickup.png");
        v.orbit = 1.04f;
        draw(type == tide::CarType::Van ? "van-back.png" : "pickup-back.png");
    }
    w = {};
    visit(28, 12, 1.57f);
    draw("hill.png");
    visit(40, 29.1f, 1.57f);
    draw("park.png");
    visit(51.4f, 48.7f, 1.54f);
    draw("freight.png");
    visit(-16, 32, 0);
    w.people[0] = {{-16, 33.08f}, tide::detail::pi, 0};
    v.orbit = 1.24f;
    w.step({.attack = true}, .19f);
    assert(w.hits == 1);
    draw("attack.png");
    w = {};
    visit(-16, 32, 0);
    for (int i = 0; i < 5; i++) {
        w.people[i] = {{-16.f + (i - 2) * 1.08f, 34.12f}, 3.14f, 0};
    }
    draw("crowd.png");
    // A parked car, the cafe owner and passing pedestrians used to displace
    // the entire pavement batch. Check the depth buffer below the horizon.
    for (int step = 0; step < 9; step++) {
        w = {};
        visit(-19.16f, 16.48f, -1.11f);
        v.orbit = 1.11f;
        v.touch = true;
        for (int i = 0; i < 3; ++i)
            w.people[i] = {{-18.24f + i * .84f, 14.1f + .55f * step + .65f * i}, 3.14f, 0};
        draw(step == 3 ? "cafe-crowd.png" : nullptr);
        int missing = 0;
        for (int y = 135; y < 222; y++)
            for (int x = 24; x < 297; x++)
                missing += depth[y * 320 + x] == 0;
        std::printf("Cafe floor %d uncovered %d\n", step, missing);
        assert(missing < 100);
    }
    w = {};
    visit(-20.97f, 23.05f, 0);
    v.orbit = -.84f;
    draw("cargo.png");
    w.step({.attack = true}, .20f);
    w.step({}, .19f);
    assert(w.broken == 1);
    draw("break.png");
    w = {};
    visit(-16, 63.6f, .41f);
    draw("sea.png");
    w.setTime(1260);
    v.elapsed = 1.8f;
    draw("waves.png");
    w = {};
    visit(-14, 29, 0);
    w.driving = true;
    w.setTime(1260);
    w.car = w.player;
    draw("lamps.png");
    // Exercise every translated panel at both native scales. HUD asserts
    // that the complete text run fits its own cell before any downscaling.
    for (int scale : {1, 2})
        for (bool en : {false, true}) {
            w = {};
            v = {};
            v.english = en;
            v.scale = scale;
            w.cash = 99999;
            for (int stage = 0; stage <= 2; stage++) {
                w.stage = stage;
                for (int ch = 0; ch <= 6; ch++) {
                    w.chapter = ch;
                    w.deliveries = 99999;
                    draw();
                }
            }
            v.paused = true;
            draw(en && scale == 2 ? "pause-en.png" : nullptr);
            v.paused = false;
            v.largeMap = true;
            draw(en && scale == 2 ? "map-en.png" : nullptr);
            v.largeMap = false;
            for (auto talk :
                 {tide::Conversation::Cafe, tide::Conversation::Foreman, tide::Conversation::Tape,
                  tide::Conversation::Frequency, tide::Conversation::Restored}) {
                w.talk = talk;
                for (int ch : {0, 1, 6}) {
                    w.chapter = ch;
                    draw(en && scale == 2 && talk == tide::Conversation::Cafe && ch == 0 ? "cafe-en.png"
                                                                                         : nullptr);
                }
            }
            w.talk = tide::Conversation::Shop;
            for (int ch : {0, 3, 4})
                for (auto msg : {tide::Purchase::None, tide::Purchase::Bought, tide::Purchase::Wait,
                                 tide::Purchase::Owned, tide::Purchase::Poor}) {
                    w.receipt = msg;
                    w.chapter = ch;
                    draw(en && scale == 2 && ch == 3 && msg == tide::Purchase::None ? "shop-en.png"
                                                                                    : nullptr);
                }
        }
    w = {};
    v = {};
    v.scale = 2;
    for (int hour : {5, 8, 12, 16, 18, 21}) {
        w.setTime(hour * 60.f);
        char name[32];
        sprintf(name, "sun-%02d.png", hour);
        draw(name);
    }
    visit(-10.1f, 64.5f, 1.31f);
    draw("sea-night.png");
    w.setTime(9 * 60);
    draw("sea-day.png");
    w = {};
    visit(-16, 31, 0);
    v.orbit = -1.08f;
    w.step({.jump = true}, .17f);
    w.step({}, .14f);
    draw("jump.png");
    w = {};
    visit(-5.9f, 30.37f, 0);
    v.orbit = -1.2f;
    assert(w.canVault());
    w.step({.jump = true}, .2f);
    w.step({}, .2f);
    assert(w.move == tide::Move::Vault);
    draw("vault.png");
    w = {};
    visit(-4, 27.7f, 0);
    accept();
    w.step({}, .2f);
    w.step({}, .2f);
    w.step({}, .18f);
    w.step({}, .12f);
    assert(w.move == tide::Move::Sit);
    v.orbit = 2.35f;
    draw("sit.png");
    w = {};
    visit(-8.8f, 62, 1.57f);
    accept();
    for (int i = 0; i < 6; i++)
        w.step({}, .18f);
    assert(w.move == tide::Move::Swim);
    v.orbit = -1.56f;
    draw("swim.png");
    {
        auto saved = w;
        assert(w.wake[0].strength > 1);
        tide::Vec center = w.wake[0].center;
        for (int i = 0; i < 60; i++) {
            w.step({.up = true, .sprint = true}, 1 / 30.f);
            v.elapsed += 1 / 30.f;
            if (i == 7)
                assert(center.x == w.wake[0].center.x && center.z == w.wake[0].center.z);
            if (i == 25)
                draw("stroke.png");
            if (i == 52)
                draw("wake.png");
        }
        assert(w.nextWake != 1 || w.wake[0].strength <= 1);
        w = saved;
    }
    accept();
    w.step({}, .2f);
    w.step({}, .2f);
    w.step({}, .2f);
    v.orbit = 1.f;
    assert(w.move == tide::Move::Ladder);
    draw("ladder.png");
    w = {};
    visit(-16, -81, 3.14f);
    w.car = w.player;
    w.driving = true;
    accept();
    assert(w.gate == 1);
    draw("south.png");
    v.largeMap = true;
    draw("town.png");
    w = {};
    visit(-16, 30, 0);
    w.car = w.player;
    w.car.frontDamage = .99f;
    w.driving = true;
    v.orbit = 2.32f;
    draw("dent.png");
    w = {};
    visit(28, 11, 0);
    w.car = w.player;
    w.driving = true;
    v.orbit = -2.f;
    draw("bank.png");
    w.model = tide::CarType::Van;
    v.orbit = -1.42f;
    draw("van-slope.png");
    // MOTOR cell 12 was a city photograph, and now belongs only to the
    // tram. Poison both mips off the tram line to find any stale car UVs.
    auto checkWindows = [&](bool tram = false) {
        using namespace tide;
        static uint16_t reference[320 * 240];
        static uint8_t old[2][48 * 48];
        auto car = w.car, player = w.player;
        if (!tram) {
            w.car.pos.x -= 64;
            w.player.pos.x -= 64;
            draw();
        }
        std::memcpy(reference, color, sizeof(color));
        auto cell = [&](int pass) {
            for (int mip : {0, 2}) {
                auto p = Sampling::select(MOTOR, mip, false);
                int side = 48 >> p.shift, stride = assets.textures[p.slot].width;
                for (int row = 0; row < side; ++row) {
                    auto *line = images[p.slot] + (p.y + side * 3 + row) * stride + p.x;
                    auto *backup = old[mip / 2] + row * side;
                    if (!pass) {
                        std::memcpy(backup, line, side);
                        std::memset(line, 255, side);
                    } else
                        std::memcpy(line, backup, side);
                }
            }
        };
        cell(0);
        draw();
        cell(1);
        if (tram) {
            int pixels = 0;
            for (unsigned k = 0; k < std::size(reference); ++k)
                pixels += reference[k] != color[k];
            assert(pixels > 1700);
        } else
            assert(!std::memcmp(reference, color, sizeof(color)));
        w.car = car;
        w.player = player;
    };
    for (int car = 0; car < tide::carTypes; ++car) {
        w = {};
        visit(-16, 28.8f, 0);
        w.driving = true;
        w.model = tide::CarType(car);
        w.car = w.player;
        char label[40];
        for (int i = 0; i < 3; i++) {
            v.orbit = i == 0 ? -2.24f : i == 1 ? .99f : 1.57f;
            std::snprintf(label, sizeof label, "vehicle-%d-%d.png", car, i);
            draw(label);
            checkWindows();
        }
        w.car.frontDamage = .72f;
        draw(car == int(tide::CarType::Shuttle) ? "glass-cracked.png" : nullptr);
        checkWindows();
        w.car.frontDamage = 0;
        w.setTime(1320);
        v.orbit = -1.12f;
        draw(car == int(tide::CarType::Shuttle) ? "glass-night.png" : nullptr);
        checkWindows();
        w.setTime(990);
        w.driving = false;
        v.orbit = 0;
        w.player.pos = {-16, 15};
        w.car = {{-13.5f, 28.8f}, 1.16f, 0};
        std::snprintf(label, sizeof label, "vehicle-%d-far.png", car);
        draw(label);
        checkWindows();
        // Beyond the high-detail threshold even on the wide profile.
        w.car.pos.z = 35;
        draw();
        checkWindows();
    }
    {
        using namespace tide;
        w = {};
        v = {};
        v.scale = 2;
        w.driving = true;
        w.setTime(1278);
        w.player = w.car = {{-16,17.8f}, 0, 0};
        draw("low-beam.png");
        v.cockpit = true;
        draw("low-beam-cab.png");
        v.cockpit = false;
        v.orbit = -.83f;
        draw("low-beam-side.png");
        w.story.node = shift::Knock;
        draw("low-beam-rain.png");
        w.story = {};
        v.orbit = 0;
        w.setTime(990);
    }
    for (float x = 25; x < 39; x += .1f)
        for (int i = 0; i < 36; i++) {
            tide::Actor a{{x, 10}, i * tide::detail::pi / 18, 0};
            tide::rig::RoadPose pose(a);
            tide::rig::P axis{1.465f, 2.475f, 1.6f}, b = pose.body.rotate(axis);
            auto norm = [](auto r) { return r.x * r.x + r.y * r.y + r.z * r.z; };
            assert(std::abs(norm(b) - norm(axis)) < .00001f);
            auto c = pose.inverse(b);
            assert(std::abs(c.x - axis.x) + std::abs(c.y - axis.y) + std::abs(c.z - axis.z) < .00001f);
        }
    w = {};
    visit(110, 6, .08f);
    draw("east.png");
    visit(-110, -98, 0);
    draw("west.png");
    visit(-16, 11, 0);
    draw("harbour.png");
    visit(-16, -14, 0);
    draw("far.png");
    visit(-16, 26, 0);
    draw("port.png");
    w.setTime(21 * 60);
    draw("moon.png");
    w = {};
    visit(-19, 8.7f, 0);
    w.navigation = 3;
    draw("vinyl.png");
    w.navigation = 2;
    v.largeMap = true;
    draw("map-west.png");
    w = {};
    visit(-16, 28, 0);
    w.car = {{-13, 30}, .35f, 0};
    w.car.frontDamage = 1;
    for (int i = 0; i < 90; i++)
        v.advance(w, {}, 1 / 60.f);
    draw("burn.png");
    for (int i = 0; i < 193; i++)
        v.advance(w, {}, 1 / 60.f);
    assert(w.explosions == 1);
    draw("blast.png");
    for (int i = 0; i < 180; i++)
        v.advance(w, {}, 1 / 60.f);
    draw("wreck.png");
    w = {};
    visit(-8.7f, 30.3f, 1.03f);
    v.touch = true;
    draw("terminus.png");
    visit(-1, 31.4f, 0);
    draw("tram.png");
    checkWindows(true);
    visit(-8.2f, 29.4f, .71f);
    draw("tram-corner.png");
    w.setTime(1280);
    visit(5.75f, 39.25f, -2.13f);
    draw("tram-night.png");
    w.setTime(990);
    visit(8.2f, 32.6f, 2.72f);
    v.tilt = -.28f;
    draw("market.png");
    visit(10.88f, 25.87f, 3.14159f);
    v.touch = true;
    draw("fruit-stand.png");
    {
        using namespace pxa::input;
        tide::TouchPad pad;
        Pointer tap{};
        tap.phase = uint8_t(PointerPhase::down);
        v.paused = true;
        assert(pad.pointer(tap, 82, 51, w, v) == controller_right);
        v.paused = false;
        w.driving = true;
        w.player = w.car;
        assert(pad.pointer(tap, 108, 59, w, v) == controller_l);
        assert(pad.pointer(tap, 148, 59, w, v) == controller_r);
        for (int scale : {1, 2})
            for (bool en : {false, true}) {
                v.scale = scale;
                v.english = en;
                for (int song = 0; song <= tide::World::stereoOff; song++) {
                    w.station = song;
                    w.alarm = 5;
                    w.cash = 12345;
                    w.car.frontDamage = .42f;
                    draw();
                }
                w.alarm = 0;
                w.station = 1;
                w.cash = 38;
                draw(scale == 2 && !en ? "stereo.png" : nullptr);
                v.paused = true;
                w.mandarin = true;
                draw();
                w.mandarin = false;
                draw();
                v.paused = false;
            }
    }
    w = {};
    visit(-16, 11, -.49f);
    v.tilt = -.12f;
    draw("arcade.png");
    visit(-16, -109, 0);
    v.tilt = .085f;
    draw("downhill.png");
    visit(-18, -73, 3.14f);
    draw("ridge.png");
    visit(-23.87, -92.3f, 3.14f);
    draw("steps.png");
    for (float z = -116; z < -53; z += .25f)
        for (int i = 0; i < 12; i++) {
            tide::Actor a{{32, z}, i * tide::detail::pi / 6, 0};
            tide::rig::RoadPose pose(a);
            tide::rig::P axis{1.46f, 2.47f, 1.6f}, rest = pose.inverse(pose.body.rotate(axis));
            assert(std::abs(rest.x - axis.x) + std::abs(rest.y - axis.y) + std::abs(rest.z - axis.z) <
                   .00001f);
            assert(std::abs(pose.base - tide::terrain(a.pos.x, z)) < .29f);
        }
    // Walk every casebook page and dialogue through both font atlas sizes.
    for (int scale : {1, 2})
        for (bool english : {false, true}) {
            using namespace tide;
            bool save = scale == 2 && !english;
            w = {};
            v = {};
            v.scale = scale;
            v.english = english;
            v.touch = true;
            v.largeMap = true;
            for (int chapter = 0; chapter <= lastChapter; ++chapter) {
                w.chapter = v.entry = chapter;
                w.ending = chapter >= 10 ? 1 : 0;
                draw(save && chapter == 7 ? "journal.png" : nullptr);
                if (chapter >= 10) {
                    w.ending = 2;
                    draw();
                }
            }
            for (int route = 1; route <= Generator; route++) {
                w.navigation = route;
                v.entry = 0;
                draw();
                v.entry = -1;
                draw();
            }
            v.largeMap = false;
            v.paused = true;
            v.confirmReset = true;
            draw(save ? "confirm.png" : nullptr);
            v.paused = v.confirmReset = false;
            using C = Conversation;
            auto sequence = [&](int chapter, C talk, int ending = 0) {
                w = {};
                w.chapter = chapter;
                w.ending = ending;
                w.talk = talk;
                v.film.start(w);
                assert(v.film.playing());
                w.player = v.film.actor(w);
                if (v.film.arriving()) w.player.pos = {-29.34f, 42.91f};
                if (v.film.restoring()) w.player.pos = {-9.3f, 41.04f};
                int last = v.film.end;
                while (v.film.playing()) {
                    auto &film = v.film;
                    char name[24];
                    std::snprintf(name, sizeof name, "shot-%02d.png", film.line);
                    draw(save && film.prologue() ? "prologue.png" : nullptr);
                    if (film.arriving() || film.restoring()) {
                        float start = film.time;
                        for (int k = 1; k < 12; k++) {
                            film.time = start * (1.f - k / 12.f);
                            assert(film.take() < 0);
                            char pose[32];
                            std::snprintf(pose, sizeof pose, "%s-%02d.png",
                                          film.arriving() ? "arrival" : "breaker", k);
                            draw(save ? pose : nullptr);
                        }
                    }
                    film.time = film.duration() * .54f;
                    draw(save ? name : nullptr);
                    film.tick(film.duration(), false, false);
                }
                assert(w.talk == talk && w.chapter == chapter);
                draw(save && talk == C::Decision ? "sign.png" : nullptr);
                v.film.start(w);
                v.film.tick(.02f, false, true);
                assert(!v.film.playing() && v.film.end == last && w.talk == talk);
            };
            sequence(0, C::Cafe);
            sequence(1, C::Foreman);
            sequence(2, C::Tape);
            sequence(3, C::Shop);
            sequence(4, C::Frequency);
            sequence(5, C::DispatchCall);
            w.radio = 3;
            draw();
            sequence(6, C::Restored);
            sequence(6, C::Ledger);
            sequence(7, C::Foreman);
            sequence(7, C::Meter);
            sequence(9, C::Decision);
            for (int ending : {1, 2}) {
                sequence(10, C::Handover, ending);
                sequence(11, C::Epilogue, ending);
            }
            w = {};
            w.driving = true;
            v.carBlend = 1;
            w.chapter = 8;
            w.player = w.car = {generatorYard, 1.57f, 0};
            draw(save ? "yard.png" : nullptr);
            accept();
            assert(w.job == Generator);
            draw(save ? "power.png" : nullptr);
            w.jobClock = .002f;
            w.step({}, .05f);
            draw(save ? "failure.png" : nullptr);
            w = {};
            w.driving = true;
            w.player = w.car = {clinic, 0, 0};
            draw(save ? "rescue.png" : nullptr);
            accept();
            assert(w.job == Medic);
            w.player = w.car = {{-16, -18}, 0, 0};
            draw(save ? "patient.png" : nullptr);
            w = {};
            v.carBlend = 0;
            w.navigation = Salvage;
            w.player = {floats[0], 1.02f, 0};
            w.move = Move::Swim;
            w.lift = -1.51f;
            draw(save ? "salvage.png" : nullptr);
        }
    // Compare the rendered skeleton over a continuous dive, climb and run.
    // Use body-local coordinates so camera lag cannot conceal a limb snap.
    w = {};
    visit(-8.73f, 62, 1.57f);
    tide::rig::Pose previousPose{};
    tide::Move last = tide::Move::Walk;
    int samples = 0;
    for (int frame = 0; frame < 205; frame++) {
        tide::Input in{};
        in.action = frame == 0 || frame == 69;
        in.up = in.sprint = frame >= 69;
        auto before = w.player;
        float cameraYaw = before.yaw + v.lag;
        float height = w.lift;
        v.advance(w, in, 1.f / 60);
        assert(std::abs(tide::detail::wrapAngle(w.player.yaw - before.yaw)) < .2f);
        assert(std::abs(tide::detail::wrapAngle(w.player.yaw + v.lag - cameraYaw)) < .079f);
        assert(tide::detail::distanceSq(before.pos, w.player.pos) < .011f);
        assert(std::abs(w.lift - height) < .13f);
        tide::rig::Pose pose;
        pose.walk(w.player, v.elapsed, w.compression());
        pose.activity(w);
        for (int j = 0; j < 2; j++) {
            float s = j ? 1.f : -1.f;
            auto check = [&](int bone, tide::rig::P p) {
                auto a = pose.parts[bone].apply(p), b = previousPose.parts[bone].apply(p);
                float delta = std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) +
                                        (a.z - b.z) * (a.z - b.z));
                assert(std::isfinite(delta));
                if (frame && (delta > .245f || (last != w.move && delta > .16f))) {
                    std::fprintf(stderr, "Pose discontinuity at frame %d part %d, %.4f m\n", frame, bone,
                                 delta);
                    assert(false);
                }
            };
            check(10 + j, {s * .30f, .07f, .84f});
            check(5 + j, {s * .105f, 0, .113f});
            check(9, {0, 0, 1.74f});
        }
        if (last != w.move) {
            samples++;
            if (last == tide::Move::Ladder)
                assert(w.move == tide::Move::Walk && w.player.stride > 1.35f);
        }
        if (frame == 99 || frame == 130 || frame == 146 || frame == 161 || frame == 180) {
            float orbit = v.orbit;
            v.orbit = 1.32f;
            draw(frame == 99    ? "grip.png"
                 : frame == 130 ? "rungs.png"
                 : frame == 146 ? "mantle.png"
                 : frame == 161 ? "step-on.png"
                                : "run-out.png");
            v.orbit = orbit;
        }
        last = w.move;
        previousPose = pose;
    }
    assert(samples == 4 && w.player.pos.x < -10.8f);
    // A tiny pan across the pier lettering, hull and storefronts exercises
    // both mip thresholds. Freeze time after each step. Replaying cached
    // polygons must not change a pixel compared with the moving frame.
    for (int scale : {1, 2}) {
        for (auto pos : {tide::Vec{-16, 23}, tide::Vec{-12, 47}, tide::Vec{-17, 18}}) {
            w = {};
            for (int step = 0; step < 32; step++) {
                visit(pos.x, pos.z, (pos.z > 40 ? .38f : pos.x < -16 ? 1.84f : 0.f) + .0015f * step);
                v.scale = scale;
                draw();
                static uint16_t moving[320 * 240];
                std::memcpy(moving, color, sizeof(color));
                for (int repeat = 0; repeat < 2; repeat++) {
                    draw();
                    if (std::memcmp(moving, color, sizeof(color))) {
                        std::fprintf(stderr,
                                     "Unstable cache at %.1f %.1f scale %d, step %d, repeat %d\n", pos.x,
                                     pos.z, scale, step, repeat);
                        assert(false);
                    }
                }
            }
        }
    }
    // Draw two constant versions of the same asset to measure its visible
    // silhouette, independent of palette, UVs, time-of-day or texture content.
    // Always restore the real artwork before saving any reference frame.
    auto coverage = [&](tide::Material tile, int left, int right, int top, int bottom, int minArea) {
        static uint16_t reference[320 * 240];
        static uint8_t original[2][256 * 256];
        auto &base = images[tile], &far = images[tide::DISTANT];
        std::memcpy(original[0], base, sizeof(base));
        std::memcpy(original[1], far, sizeof(far));
        for (int pass : {1, 15}) {
            // NUM and NOTICE share their physical atlas with paint and HUD masks.
            for (int row=0; row<tide::tileSize(tile); ++row)
                std::memset(base+row*assets.textures[tile].width,pass,tide::tileSize(tile));
            for (auto page : tide::filtered)
                if (page.source == tile) {
                    int size = tide::tileSize(tile) / 2;
                    for (int r = 0; r < size; r++)
                        std::memset(far + tide::filterWidth * (page.y + r) + page.x, pass, size);
                }
            // Measure coverage before edge AA. A partial sample on a
            // passing car's silhouette can otherwise extend the sign by a
            // single pixel below the true end of a slanted column.
            draw(nullptr,true,false,false);
            if (pass == 1)
                std::memcpy(reference, color, sizeof(color));
        }
        std::memcpy(base, original[0], sizeof(base));
        std::memcpy(far, original[1], sizeof(far));
        int area = 0, holes = 0;
        for (int x = left * v.scale; x < right * v.scale; x++) {
            int start = -1;
            for (int y = top * v.scale; y < bottom * v.scale; y++) {
                int i = y * 320 + x;
                if (reference[i] == color[i])
                    continue;
                if (start >= 0)
                    holes += y - start - 1;
                start = y;
                area++;
            }
        }
        if (holes || area < minArea * v.scale * v.scale)
            std::fprintf(stderr, "Layer %d at %.2f %.2f yaw %.3f scale %d: %d pixels, %d gaps\n", tile,
                         w.player.pos.x, w.player.pos.z, w.player.yaw, v.scale, area, holes);
        assert(!holes && area >= minArea * v.scale * v.scale);
        return area;
    };
    for (int scale : {1, 2}) {
        for (auto pos :
             {tide::Vec{-16, 14}, tide::Vec{-16, 23}, tide::Vec{-11, 18}, tide::Vec{-19, 64}}) {
            w = {};
            visit(pos.x, pos.z, std::atan2(-16 - pos.x, 42 - pos.z));
            v.scale = scale;
            coverage(tide::NUM, 65, 95, 20, 50, 36);
            if (scale == 2)
                draw(pos.z > 42     ? "pier-back.png"
                     : pos.x == -11 ? "pier-angle.png"
                     : pos.z == 23  ? "pier-front.png"
                                    : "pier-far.png");
        }
        w = {};
        int previous = 0;
        for (int i = 0; i <= 90; i++) {
            float z = 24.8f + i * .061f;
            visit(-15.8f, z, std::atan2(7.36f, 23.17f - z) - .24f);
            v.scale = scale;
            int area = coverage(tide::NOTICE, 87, 110, 36, 60, 10);
            if (previous)
                assert(area >= previous / 2 && area <= previous * 2);
            previous = area;
            if (scale == 2 && (i == 0 || i == 80))
                draw(i ? "notice-angle.png" : "notice-front.png");
        }
    }
    // The 11 m east wall at (-27, -3..8) has 4 m brick repeats. Read the
    // actual sampled texels from the host and compare them with an independent
    // camera ray/plane intersection, including near-grazing viewport clips.
    {
        static uint16_t savedPalette[64 * 256], mask[320 * 240], uImage[320 * 240];
        uint8_t savedBrick[64 * 64];
        memcpy(savedPalette, palette, sizeof(palette));
        memcpy(savedBrick, images[tide::BRICK], sizeof(savedBrick));
        for (int scale : {1, 2})
            for (float yaw : {-1.5707963f, -1.03f, -.52f, -.22f, -2.62f, -2.92f}) {
                w = {};
                const float sn = std::sin(yaw), cs = std::cos(yaw);
                const float ex = -27 - 5.95f * sn, ez = 2.5f - 5.95f * cs;
                visit(ex + 4.31f * sn, ez + 4.31f * cs, yaw);
                v.scale = scale;
                draw(); // Switch font pages before substituting the diagnostic palette.
                if (scale == 2) {
                    char shot[64];
                    std::snprintf(shot, sizeof(shot), "brick-%03d.png", int(-100 * yaw));
                    draw(shot);
                }
                for (unsigned i = 0; i < std::size(palette); ++i)
                    palette[i] = 0x4000 + (i % 256);
                for (int k = 0; k < 3; k++) {
                    for (int i = 0; i < 4096; i++)
                        images[tide::BRICK][i] = k == 0 ? 0 : 1 + (k == 1 ? i % 64 : i / 64);
                    draw(nullptr, true, false, false);
                    if (k < 2)
                        memcpy(k ? uImage : mask, color, sizeof(color));
                }
                memcpy(palette, savedPalette, sizeof(palette));
                memcpy(images[tide::BRICK], savedBrick, sizeof(savedBrick));
                int count = 0;
                float total = 0, worst = 0;
                int large = 0;
                const float focal = 60 * scale / std::tan(1.035f / 2), cp = std::cos(.17f),
                            sp = std::sin(.17f);
                for (int y = 0; y < 120 * scale; y++)
                    for (int x = 0; x < 160 * scale; x++) {
                        int i = 320 * y + x;
                        if (mask[i] != 0x4000 || uImage[i] <= 0x4000 || color[i] <= 0x4000)
                            continue;
                        float dx = (x + .5f - 80 * scale) / focal, dy = (y + .5f - 60 * scale) / focal;
                        float d = (-27 - ex) / (dx * cs + (cp - dy * sp) * sn);
                        float z = ez + d * ((cp - dy * sp) * cs - dx * sn),
                              h = 1.55f + .185f * 4.31f - d * (sp + dy * cp);
                        if (d < 0 || z < -2.99f || z > 7.99f || h < .01f || h > 2.99f)
                            continue;
                        auto error = [](float expected, int sample) {
                            return std::abs(std::remainder(expected - (sample - 0x4001 + .5f), 64.f));
                        };
                        float err =
                            std::max(error((z + 3) * 16, uImage[i]), error((3 - h) * 64 / 3, color[i]));
                        worst = std::max(worst, err);
                        total += err;
                        count++;
                        large += err > 1.5f;
                    }
                printf("Wall %d %.2f samples %d mean %.3f max %.3f over 1.5 texels %d\n", scale, yaw,
                       count, total / count, worst, large);
                assert(count > 250 && total / count < .39f && worst < 1.5f && large == 0);
            }
    }
    // Confirm that the ground stays fixed to the deck as the camera
    // swings past the bags and looks down. Use local metres and the shot
    // marks, independent of the projected corners and the raster clipper.
    {
        using namespace tide;
        w = {};
        static uint16_t savedPalette[64 * 256], mask[320 * 240], uimg[320 * 240];
        static uint8_t page[64 * 64];
        w.chapter = lastChapter;
        w.ending = 1;
        for (int scale : {1, 2})
            // Begin after the cut from the four passengers to the bag rack.
            for (float t : {.24f, .34f, .54f, .72f, .84f, .97f}) {
                w.story.enter(shift::Upper, true);
                w.setTime(w.story.beat().minute);
                w.story.time = t * w.story.duration();
                v.scale = scale;
                draw();
                memcpy(savedPalette, palette, sizeof(palette));
                memcpy(page, images[IRON], sizeof(page));
                for (unsigned i = 0; i < std::size(palette); ++i)
                    palette[i] = 0x4000 + (i % 256);
                for (int k = 0; k < 3; k++) {
                    for (int y = 0; y < 64; y++)
                        for (int x = 0; x < 64; x++)
                            images[IRON][y * 64 + x] =
                                k == 0 ? 1 : 2 + (k == 1 ? x : y);
                    draw(nullptr, true, false);
                    if (k < 2)
                        memcpy(k ? uimg : mask, color, sizeof(color));
                }
                memcpy(palette, savedPalette, sizeof(palette));
                memcpy(images[IRON], page, sizeof(page));
                float pan = detail::easeRange(.235f, .54f, t), tilt = detail::easeRange(.54f, .94f, t);
                float ex = -1.34f + 2.22f * pan, ey = 1.6f + .59f * tilt, ez = -1.73f - .55f * tilt;
                float dx = -.88f + 1.76f * pan - .19f * tilt - ex, dy = ey - (1.5f - 1.33f * tilt),
                      dz = .97f - .59f * tilt - ez;
                float arm = std::hypot(dx, dz), length = std::hypot(arm, dy);
                float sn = dx / arm, cs = dz / arm, sp = dy / length, cp = arm / length;
                float total = 0, worst = 0;
                int count = 0, large = 0;
                const float f = v.height() * .5f / std::tan(v.verticalFov() * .5f);
                for (int y = 0; y < v.height(); y++)
                    for (int x = 0; x < v.width(); x++) {
                        int i = 320 * y + x;
                        if (mask[i] != 0x4001 || uimg[i] < 0x4002 || color[i] < 0x4002)
                            continue;
                        float u = (x + .5f - v.width() / 2) / f, a = (y + .5f - v.height() / 2) / f;
                        float d = ey / (sp + a * cp);
                        float X = ex + d * (u * cs + (cp - a * sp) * sn);
                        float Z = ez + d * (-u * sn + (cp - a * sp) * cs);
                        // Stop at the foot of the raised metal partition, not its wall.
                        if (d < 0 || X <= -2.44f || X >= 3.25f || Z >= 2.30f || Z < -5.9f ||
                            (X >= .09f && X <= 1.37f && Z > -.35f && Z < 1.16f))
                            continue;
                        // The crane, hatch and rails also use IRON. Only test
                        // samples on the actual deck plane (16-bit inverse z).
                        if (std::abs(depth[i] - 4096.f / d) > 7.f) continue;
                        // The metal barge deck has a common world-space UV datum
                        // at (14,114.8), including both sides of the working hatch.
                        auto diff = [](float expected, int reading) {
                            return std::abs(std::remainder(64 * expected - (reading - 0x4002 + .5f), 64.f));
                        };
                        float err = std::max(diff((X + 5) * .32f, uimg[i]),
                                             diff((8.8f - Z) * .32f, color[i]));
                        count++;
                        total += err;
                        worst = std::max(worst, err);
                        large += err > 1.5f;
                    }
                printf("Deck %d %.2f samples %d mean %.3f max %.3f over 1.5 texels %d\n", scale, t,
                       count, total / std::max(1, count), worst, large);
                assert(count > 1000 && total / count < .4f && worst < 1.5f && large == 0);
            }
    }
    // Reproduce the actual Ashore reverse shot. Sample the visible ferry
    // windows through the full camera move with rain, actors and HUD present.
    // A stationary UV test misses changes in clipped edges and depth slopes.
    {
        using namespace tide;
        w = {};
        v = {};
        w.chapter = lastChapter;
        w.ending = 1;
        auto &n = w.story;
        n.enter(shift::Ashore, true);
        n.line = shift::q12_06;
        w.setTime(n.beat().minute);
        w.player.pos = {n.beat().x, n.beat().z};
        static uint16_t savedPalette[64 * 256], mask[320 * 240], uimg[320 * 240];
        static uint8_t page[farWidth * farHeight];
        for (int scale : {1, 2}) {
            int samples = 0, big = 0;
            double sum = 0;
            float peakErr = 0;
            for (int frame = 0; frame < 37; frame++) {
                float t = frame / 36.f;
                n.time = n.duration() * t;
                v.elapsed = 12 + t;
                v.scale = scale;
                draw();
                const float turn = t * t * (3 - 2 * t);
                float ex = -.36f + .14f * turn, ey = 1.62f + .048f * turn, ez = -1.22f + .17f * turn;
                float dx = .59f - ex, dy = ey - (1.43f + .046f * turn), dz = .018f - ez;
                float arm = std::hypot(dx, dz), length = std::hypot(arm, dy);
                float sn = dx / arm, cs = dz / arm, sp = dy / length, cp = arm / length;
                float f = v.height() * .5f / std::tan(v.verticalFov() * .5f);
                const auto bay = Sampling::select(WIND, 2, false);
                const int slot = bay.slot, wAtlas = farWidth, width = bay.cell >> bay.shift;
                const int offU = bay.x, offV = bay.y;
                memcpy(savedPalette, palette, sizeof(palette));
                memcpy(page, images[slot], sizeof(page));
                for (unsigned i = 0; i < std::size(palette); ++i)
                    palette[i] = 0x4000 + (i % 256);
                for (int k = 0; k < 3; k++) {
                    for (int y = 0; y < width; y++)
                        for (int x = 0; x < width; x++)
                            images[slot][(offV + y) * wAtlas + offU + x] =
                                k == 0 ? 1 : 2 + (k == 1 ? x : y);
                    draw(nullptr, true, false);
                    if (k < 2)
                        memcpy(k ? uimg : mask, color, sizeof(color));
                }
                memcpy(palette, savedPalette, sizeof(palette));
                memcpy(images[slot], page, sizeof(page));
                for (int y = 0; y < v.height(); y++)
                    for (int x = 0; x < v.width(); x++) {
                        int i = 320 * y + x;
                        if (mask[i] != 0x4001 || uimg[i] < 0x4002 || color[i] < 0x4002)
                            continue;
                        float sx = (x + .5f - v.width() / 2) / f, sy = (y + .5f - v.height() / 2) / f;
                        float rx = sx * cs + (cp - sy * sp) * sn, ry = -sp - sy * cp,
                              rz = -sx * sn + (cp - sy * sp) * cs;
                        // The physical lower saloon has eight separate bays at z=76.01.
                        // Intersect the unprojected pixel ray with the ferry, in world metres.
                        if (rz <= 0) continue;
                        float d = (76.01f - n.beat().z - ez) / rz;
                        float X = n.beat().x + ex + d * rx, Y = ey + d * ry;
                        if (X <= -32.f || X >= -1.f || Y < 3.61f || Y > 5.92f) continue;
                        float u = std::fmod((X + 32) * 8 / 31, 1.f), vfrac = (5.93f - Y) / 2.33f;
                        if (u < .03f || u > .97f || vfrac < .03f || vfrac > .97f) continue;
                        float err = std::max(
                            std::abs(.625f + (width - 1.25f) * u - (uimg[i] - 0x4002 + .5f)),
                            std::abs(.625f + (width - 1.25f) * vfrac - (color[i] - 0x4002 + .5f)));
                        sum += err;
                        samples++;
                        if (err > 1.f)
                            std::fprintf(stderr, "Bay deviation %.3f frame %d at %d,%d (%.3f, %.3f)\n", err, frame, x, y, u, vfrac);
                        big += err > 1.f;
                        peakErr = std::max(peakErr, err);
                    }
            }
            printf("Quay %d samples %d mean %.3f max %.3f over 1 texel %d\n", scale, samples,
                   sum / std::max(1, samples), peakErr, big);
            assert(samples > 3000 && sum / samples < .42 && peakErr < 1.f && big == 0);
        }
    }
#include "texture_stability.inc"
    // A full return trip used to consume the draw list before any water
    // was submitted. Check the depth of the moving deck, not its colour:
    // occupants can be in front of the deck, water must never replace it.
    {
        using namespace tide;
        const auto normal = target;
        static uint16_t pixels[512*240], depths[512*240];
        w = {};
        w.chapter = lastChapter;
        w.ending = 1;
        w.story.enter(shift::Stretcher);
        w.story.flags |= shift::Stayed;
        w.sailing = -1;
        w.setTime(1300);
        assert(w.rescuedAboard() == 6);
        for (int mode : {1, 2, 3}) {
            v = {};
            v.touch = true;
            v.scale = mode == 1 ? 1 : 2;
            v.viewport = Viewport::fit(mode == 3 ? 854 : 320, mode == 3 ? 480 : 240, v.scale);
            uint16_t width = v.width(), height = v.height();
            assert(width <= 512 && height <= 240);
            target = {pixels, depths, width, width, width, height, 0, PXA_RASTER_SCRATCH_DEPTH16};
            const float focal = height * .5f / std::tan(v.verticalFov() * .5f);
            constexpr float sp = .394f;
            const float cp = std::sqrt(1 - sp * sp);
            unsigned tested = 0, holes = 0;
            for (int j = 0; j < 48; ++j) {
                w.crossing = .5f + .47f * std::cos(j * detail::pi / 24);
                w.carryByLaunch(w.crossing);
                v.orbit = j % 2 ? j * detail::pi / 12 : 0;
                v.elapsed += .047f;
                draw();
                float a = World::launchAt(w.crossing).yaw + detail::pi + v.orbit - w.workboat().yaw;
                float c = std::cos(a), s = std::sin(a);
                unsigned empty = 0;
                for (int y = 0; y < height; y += 2) {
                    float down = (y + .5f - .5f * height) / focal;
                    float dy = sp + down * cp;
                    if (dy <= 0) continue;
                    float d = (4.85f - .16f) / dy, along = d * (cp - down * sp) - 7.9f;
                    for (int x = 0; x < width; x += 2) {
                        float lateral = (x + .5f - .5f * width) * d / focal;
                        float u = lateral * c + along * s, z = along * c - lateral * s;
                        unsigned depth = depths[y*width+x];
                        if ((4.85f + .46f) / dy < 20 && !depth) ++empty;
                        if (std::abs(u) < 2.51f && z > -2.92f && z < 1.58f) {
                            ++tested;
                            if (depth + 8 < 4096.f / d) ++holes;
                        }
                    }
                }
                // Shared, rounded subpixel edges can lose an isolated sample.
                assert(empty < 10);
            }
            std::printf("Launch %ux%u: %u depth samples, %u deck holes\n", width, height, tested, holes);
            assert(tested > 9000 && !holes);
        }
        target = normal;
    }
    printf("All camera sweeps passed. Peak %u of 49152 bytes.\n", peak);
}
