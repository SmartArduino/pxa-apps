#include "view.hpp"
#include "residents.hpp"
#include "habitat.hpp"
#include "glass.hpp"
#include <harbour3d/gradient.hpp>
#include <harbour3d/plane_coverage.hpp>
#include "hud.hpp"
#include "hull.hpp"
#include <cstdio>
#include <type_traits>

namespace bay {
using namespace pxa::game;
static uint16_t color(int r, int g, int b) {
    return (std::clamp(r, 0, 255) >> 3) << 11 | (std::clamp(g, 0, 255) >> 2) << 5 |
           (std::clamp(b, 0, 255) >> 3);
}
// Columns 67..84 belong exclusively to the sand mesh. All screen-space
// ramps occupy disjoint columns, including the two adjoining glass panels.
using Floor = harbour3d::Gradient565<43, 1, 4>;
using Plinth = harbour3d::Gradient565<59>;
using Soil = harbour3d::Gradient565<63>;
using Volume = harbour3d::Gradient565<248, 2>;

bool Materials::patterns(Renderer &r, std::span<std::byte> scratch) {
    Upload upload(r, scratch);
    constexpr auto wall = Volume::stripTile();
    return upload.texture({1}, 4, 64, std::as_bytes(std::span{wall})).has_value();
}

bool Materials::light(Renderer &r, std::span<std::byte> scratch, float seconds) {
    // Minute hand advances at 120 times real time. Interpolate between four light spectra.
    float hr = seconds / 30, e = std::sin((hr - 6) * .2617994f);
    float daylight = std::clamp(.49f + .99f * e, 0.f, 1.f), warm = std::max(0.f, 1 - std::abs(e) * 2.4f);
    // No palette transfer when the sun is steady at noon or midnight.
    int phase = int(daylight * 63 + .5f) * 64 + int(warm * 47 + .5f);
    if (phase == sun)
        return true;
    if (scratch.size() < Upload::header_bytes + 2 * rows * 256)
        return false;
    auto p = reinterpret_cast<uint16_t *>(scratch.data() + Upload::header_bytes);
    for (int i = 0; i < 256; i++) {
        if ((i >= 43 && i < 67) || i >= 248)
            continue;
        float d = i >= 137 && i < 248 ? .44f + .56f * daylight : daylight;
        float red = rgb[3 * i] * (.23f + .77f * d + .43f * warm);
        float green = rgb[3 * i + 1] * (.42f + .58f * d - .035f * warm);
        float blue = rgb[3 * i + 2] * (.79f + .21f * d - .20f * warm);
        if (i >= 67 && i <= 84) {
            for (int j = 0; j < 64; ++j) {
                float k = .57f + .58f * j / 63;
                p[j * 256 + i] = color(int(red * k * .93f + 1), int(green * k * .945f + 4 + 3 * d),
                                       int(blue * k * .955f + 14 - 6 * d));
            }
            continue;
        }
        for (int j = 0; j < 64; j++) {
            // Four depth bands, each with sixteen smooth lighting levels.
            // Water absorbs reds before blue and fills distant shadows with scattered light.
            int light = j % 16;
            float fog = j == 0 ? 0.f : .055f + .082f * (j / 16);
            float l = j == 0 ? 1.f : .48f + .052f * light;
            float spec = light > 12 ? float((light - 12) * (light - 12)) : 0.f;
            float r = red * l * (1 - 1.25f * fog) + fog * 13 + spec * 2.6f;
            float g = green * l * (1 - fog) + fog * (61 + daylight * 68) + spec * 3.8f;
            float b = blue * l * (1 - .82f * fog) + fog * (130 + daylight * 22) + spec * 4.1f;
            p[j * 256 + i] = color(int(r + .5f), int(g + .5f), int(b + (.99f - d) * 6 + .5f));
        }
    }
    std::span<uint16_t> palette{p, rows * 256};
    Volume::bake(palette, [&](float x) {
        float beam = x * x * x;
        return Volume::RGB{(4 + 4 * x + 38 * beam) * (.36f + .64f * daylight + .58f * warm),
                           (31 + 106 * x + 51 * beam) * (.41f + .59f * daylight - .045f * warm),
                           (44 + 105 * x + 48 * beam) * (.71f + .29f * daylight - .21f * warm)};
    });
    Floor::bake(palette, [&](float t) {
        // The outer edge resolves to the same 0x0843 as the clear colour.
        // A narrow contact shadow gives way to soft, reflected water light.
        float k = t * t * (1 - t) * 6.75f * (.35f + .65f * daylight);
        return Floor::RGB{255.f / 31 + 5 * k, 510.f / 63 + 25 * k, 765.f / 31 + 19 * k - 6 * t * t};
    });
    Plinth::bake(palette, [&](float t) {
        float k = t * (.53f + .47f * daylight);
        return Plinth::RGB{5 + 36 * k * k, 13 + 55 * k, 22 + 55 * k};
    });
    Soil::bake(palette, [&](float t) {
        float k = t * (.63f + .37f * t);
        return Soil::RGB{(23 + 107 * k) * (.33f + .67f * daylight + .42f * warm),
                         (26 + 86 * k) * (.50f + .50f * daylight),
                         (27 + 48 * k) * (.78f + .22f * daylight - .18f * warm)};
    });
    std::array<uint8_t, 16 * 64> floor;
    Upload upload(r, scratch);
    if (!Volume::packRows(palette, waterRow) || !Plinth::packRows(palette, plinthRow) ||
        !Soil::packRows(palette, soilRow) || !Floor::compactRow(palette, floorRow, floor) ||
        !upload.palette(palette, rows))
        return false;
    auto data = std::as_bytes(std::span{floor});
    bool update = sun >= 0 && r.supports(RenderCapability::region_upload);
    if (!(update ? upload.update_region({4}, 0, 0, 16, 64, data) : upload.texture({4}, 16, 64, data)))
        return false;
    sun = phase;
    return true;
}

// Only an active impact needs an alpha patch. Reuse the draw-list scratch
// before opening the frame, and keep one bounded texture across impacts.
void View::prepareWave(Renderer &r, std::span<std::byte> scratch) {
    waveMask = {};
    float age = now - rippleAt;
    if (wild || age < 0 || age >= waveLife || scratch.size() < Upload::header_bytes + waveSize * waveSize)
        return;
    auto cam = camera();
    float front = .055f + 1.22f * age, decay = 1 - age / waveLife;
    float energy = decay * (1 + .4f * age) * 195;
    float reach = front + .18f, half = glassX();
    float focal = h * .5f / std::tan(.5f * fov());
    P hit{rippleX, waterY, rippleZ};
    auto eye = cam.transform(hit);
    float pixel = eye.z / focal;
    // Widen the filter where a shallow view compresses the crests.
    float footprint = pixel * eye.z / std::max(.12f, std::abs(cam.eye.y - waterY));
    int limit = fastWater ? 192 : waveSize;
    float blur = .023f + std::min(.082f, .38f * footprint) + .012f * age + 1.65f * reach / limit;
    float drift = std::sin(now * 2.4f) * .025f, swell = std::cos(now * 1.65f) * .019f;
    float width = 1 / blur, separation = .15f + .065f * age;
    float rise = std::min(1.f, 4.8f * age);
    auto raw = scratch.subspan(Upload::header_bytes, waveSize * waveSize);
    auto samples = std::span{reinterpret_cast<uint8_t *>(raw.data()), raw.size()};
    auto coverage = [&](float x, float z) -> uint8_t {
        if (std::abs(x + rippleX) > half || std::abs(z + rippleZ) > glassZ)
            return 0;
        float d2 = x * x + z * z;
        if (d2 > reach * reach)
            return 0;
        float d = std::sqrt(d2);
        float inverse = 1 / (d + .04f);
        float u = x * inverse, v = z * inverse;
        float slant = u * u - v * v;
        float a = d - front + age * (drift * slant + swell * u * v * slant * 4);
        if (a < -2 * separation - .19f)
            return 0;
        // Three dispersing capillary crests. The broad shoulder under
        // each highlight keeps subpixel edges soft as the camera turns.
        auto lobe = [](float t) {
            float k = std::max(0.f, 1 - t * t);
            return k * k;
        };
        float across = u * cam.c - v * cam.s;
        float light = .30f + .60f * across * across + .19f * (u * v * 2 + .6f * slant * slant);
        float main = lobe(a * width) + .17f * lobe(a * width * .38f);
        float echo = .64f * lobe((a + separation + .025f * u) * width * .84f)
                   + .32f * lobe((a + 2 * separation - .035f * v) * width * .72f);
        return uint8_t(std::min(255.f, energy * light * (main + echo * rise)));
    };
    auto sprite = harbour3d::PlaneCoverage::bake(samples, limit, cam, w, h, focal,
                                                 hit, reach, coverage);
    if (!sprite.width)
        return;
    Upload uploader(r, scratch);
    size_t n = sprite.source_width * sprite.source_height;
    bool region = r.supports(RenderCapability::region_upload);
    if (region && !waveReady) {
        for (int j = sprite.source_height; j-- > 0;) {
            auto row = raw.data() + j * waveSize;
            std::memmove(row, raw.data() + j * sprite.source_width, sprite.source_width);
            std::fill(row + sprite.source_width, row + waveSize, std::byte{});
        }
        std::fill(raw.begin() + sprite.source_height * waveSize, raw.end(), std::byte{});
        waveReady = bool(uploader.texture(waveSlot, waveSize, waveSize, raw));
        if (!waveReady)
            return;
    } else if (region) {
        if (!uploader.update_region(waveSlot, 0, 0, sprite.source_width, sprite.source_height, raw.first(n)))
            return;
    } else if (!uploader.texture(waveSlot, sprite.source_width, sprite.source_height, raw.first(n)))
        return;
    waveMask = sprite;
}

void View::explore(Tank &a) {
    creek = Tank{};
    casts = 5;
    caught = 0;
    castEnd = 0;
    menu = pick = sellGroup = -1;
    if (!wild) {
        tankYaw = yaw;
        tankPitch = pitch;
        tankZoom = zoom;
    }
    wild = true;
    resetCamera();
    a.trips = (a.trips + 1) % 65536;
    auto &s = creek.school;
    s.rng ^= uint32_t(a.trips) * 73856093u;
    for (int i = 0; i < 9; i++) {
        int k = i == 0 ? 4 : (i + a.trips) % 4;
        s.add(k, (i % 3 - 1) * 2.58f + s.rnd(-.55f, .55f), 3.86f - (i / 3) * 1.24f + s.rnd(-.27f, .27f),
              s.rnd(-1.1f, 1.1f));
    }
    creek.pets[creek.other++] = {-1.52f, .86f, .47f, 0};
    creek.pets[creek.other++] = {1.75f, 1.05f, .46f, 1};
    creek.plants[creek.green++] = {-3.29f, .7f, 233, 2};
    creek.plants[creek.green++] = {3.3f, .8f, 280, 1};
    say(U"点按下网");
}
bool View::settle(Tank &a) {
    if (!wild || castEnd <= 0 || now < castEnd)
        return false;
    castEnd = 0;
    int group = -1, index = -1;
    float best = netRadius();
    for (int g = 0; g < 3; g++)
        for (int i = 0; i < creek.count(g); i++) {
            auto q = location(creek, g, i);
            float d = std::hypot(netX - q.x, netY - q.y);
            if (d < best) {
                group = g;
                index = i;
                best = d;
            }
        }
    if (group < 0) {
        say(U"空网");
        return false;
    }
    int k = creek.kind(group, index);
    auto &s = creek.school;
    if (!a.place(group, k, s.rnd(-2.8f, 2.8f), s.rnd(1.4f, 3.85f), s.rnd(-1.22f, 1.15f), true)) {
        ++casts;
        say(U"鱼缸满了");
        return false;
    }
    (void)creek.sell(group, index);
    caught++;
    say(Tank::names[group][k]);
    flash(netX, netY);
    return true;
}

bool View::tap(Tank &a, float x, float y) {
    if (hide) {
        hide = false;
        return false;
    }
    float u = unit;
    bool hintVisible = message && now < messageUntil;
    message = nullptr;
    if (wild) {
        if (castEnd > 0)
            return false;
        if (std::abs(y - dock) < 25 * u) {
            if (x > w * .5f + 20 * u) {
                wild = false;
                yaw = tankYaw;
                pitch = tankPitch;
                zoom = tankZoom;
                menu = -1;
                return false;
            }
            if (casts == 0) {
                explore(a);
                return true;
            }
        }
        if (casts == 0) {
            say(U"请回缸");
            return false;
        }
        netX = x;
        netY = y;
        castEnd = now + .38f;
        --casts;
        return false;
    }
    if (std::abs(y - top) < 17 * u) {
        if (x < w * .5f - edge() + 76 * u) {
            a.time = std::fmod(180.f * (1 + int(a.time / 180)), 720.f);
            return true;
        }
        if (x > w * .5f + edge() - 32 * u) {
            ecology = false;
            hide = true;
            menu = pick = sellGroup = -1;
            return false;
        }
        if (std::abs(x - w * .5f) < 46 * u && menu < 0) {
            ecology = !ecology;
            observedGroup = -1;
            return false;
        }
    }
    if (!hintVisible && menu < 0 && !ecology && moved() && std::abs(y - top - 31 * u) < 14 * u &&
        std::abs(x - w * .5f) < 58 * u) {
        if (std::abs(x - w * .5f) <= 22 * u)
            resetCamera();
        else
            setZoom(zoom + (x < w * .5f ? -.15f : .15f));
        return false;
    }
    if (std::abs(y - dock) < 24 * u && std::abs(x - w * .5f) < slot() * 3.08f) {
        ecology = false;
        int id = std::clamp(int((x - w * .5f) / slot() + 3.f), 0, 5);
        if (id == 5) {
            explore(a);
            return true;
        }
        menu = (menu == id ? -1 : id);
        pick = sellGroup = -1;
        return false;
    }
    if (menu >= 0 && menu < 4 && pick < 0) {
        int n = Tank::choices[menu];
        float id = (x - w * .5f) / itemWidth(menu) + n * .5f;
        if (std::abs(y - dock + 54 * u) < 28 * u && id >= 0 && id < n) {
            if (a.stars >= Tank::price[menu][int(id)])
                pick = int(id);
            else
                say(U"星币不足");
        } else
            menu = -1;
        return false;
    }
    if (ecology && a.other && std::abs(y - top - 33 * u) < 16 * u &&
        std::abs(x - w * .5f - 66 * u) < 33 * u) {
        observedIndex = observedGroup == 2 ? (observedIndex + 1) % a.other : 0;
        observedGroup = 2;
        return false;
    }
    if (menu == 4 || ecology) {
        if (!ecology && sellGroup >= 0 && std::abs(y - dock + 49 * u) < 19 * u &&
            std::abs(x - w * .5f) < 95 * u) {
            bool sold = x > w * .5f + 14 * u && a.sell(sellGroup, sellIndex);

            if (sold) {
                flash(x, y);
                menu = -1;
            }
            sellGroup = -1;
            return sold;
        }
        int match = -1, index = -1;
        float best = std::max(19 * u, h * .065f);
        for (int g = 0; g < (ecology ? 3 : 4); g++)
            for (int i = 0; i < a.count(g); i++) {
                auto q = location(a, g, i);
                float dx = x - q.x, dy = y - q.y;
                if (g == 1)
                    dy = std::copysign(std::max(0.f, std::abs(dy) - a.plants[i].size() * .31f * q.s), dy);
                float d = std::hypot(dx, dy);
                if (d < best) {
                    best = d;
                    match = g;
                    index = i;
                }
            }
        if (ecology) {
            observedGroup = match;
            observedIndex = index;
            if (match < 0)
                ecology = false;
        } else {
            sellGroup = match;
            sellIndex = index;
        }
        return false;
    }
    if (menu < 0) {
        auto p = point(x, y, false);
        if (!a.school.feed(p.x, p.z)) {
            say(U"请稍后");
            return false;
        }
        rippleX = std::clamp(p.x, Shoal::XMIN + .35f, Shoal::XMAX - .35f) * spread();
        rippleZ = std::clamp(p.z, Shoal::ZMIN + .25f, Shoal::ZMAX - .25f);
        rippleAt = now;
        return false;
    }
    auto p = point(x, y, menu == 1 || menu == 3 || (menu == 2 && pick != 2));
    if (!a.place(menu, pick, p.x, p.y, p.z)) {
        say(U"鱼缸满了");
        return false;
    }
    int last = a.count(menu) - 1;
    if (menu == 0 || menu == 2) {
        if (menu == 0) {
            auto &fish = a.school.fish[last];
            fish.entryLeft = entryTime;
            rippleX = fish.x * spread();
            rippleZ = fish.z;
        } else {
            auto &pet = a.pets[last];
            pet.entryLeft = entryTime;
            rippleX = pet.x * spread();
            rippleZ = pet.z;
        }
        rippleAt = now + fallTime;
    } else {
        auto q = location(a, menu, last);
        flash(q.x, q.y);
    }
    menu = pick = -1;
    return true;
}
} // namespace bay

namespace bay {
namespace {
using Scene = harbour3d::Scene;
using Corner = Scene::Corner;
struct Painter {
    Frame &f;
    const View &v;
    const Tank &a;
    Scene scene;
    Habitat habitat;
    int w, h;
    float t, u, sun;
    P petPosition[std::extent_v<decltype(Tank::pets)>];
    Painter(Frame &frame, const View &view, const Tank &tank)
        : f(frame), v(view), a(tank), scene(f, v.w, v.h, v.fov(), v.camera()), habitat(scene, v, a), w(v.w),
          h(v.h), t(v.now), u(v.unit),
          sun(std::clamp(.5f + std::sin((a.time / 30 - 6) * .2617994f), 0.f, 1.f)) {
        for (int i = 0; i < a.other; ++i)
            petPosition[i] = v.creature(a.pets[i], i);
    }
    static Sprite rect(int x, int y, int width, int height, int left, int top, int sw, int sh) {
        return {int16_t(x),
                int16_t(y),
                uint16_t(std::max(1, width)),
                uint16_t(std::max(1, height)),
                uint16_t(left),
                uint16_t(top),
                uint16_t(sw),
                uint16_t(sh)};
    }
    static Sprite center(float x, float y, float width, float height, int left, int top, int sw, int sh) {
        return rect(int(x - width * .5f + .5f), int(y - height * .5f + .5f), int(width + .5f),
                    int(height + .5f), left, top, sw, sh);
    }
    static SpriteOptions mask(uint16_t c) { return {.solid_color = true, .texel_alpha = true, .color = {c}}; }
    void blit(int id, Sprite s, SpriteOptions options = {}) { f.sprites({uint8_t(id)}, {&s, 1}, options); }
    void glow(float x, float y, float width, float height, uint16_t rgb) {
        blit(15, center(x, y, width, height, 64, 0, 64, 64), mask(rgb));
    }
    View::XY project(P p) const {
        p.x *= v.spread();
        auto q = scene.camera.transform(p);
        float scale = scene.focal / q.z;
        return {w * .5f + q.x * scale, h * .5f + q.y * scale, scale};
    }
    void water() {
        if (v.wild)
            f.clear({0x048c});
        else
            Glass{scene, v}.studio();
        if (!v.wild && scene.camera.eye.y < v.waterY)
            habitat.surface(sun);
        habitat.bed();
        if (v.wild)
            habitat.shore();
        Sprite shadows[56];
        int n = 0;
        auto shade = [&](float x, float z, float size, float stretch, int layer = 1) {
            auto p = project({x, v.bed(x, z), z});
            shadows[n++] =
                center(p.x, p.y, p.s * size * v.scale(), p.s * stretch * v.scale(), 64 * layer, 64, 64, 64);
        };
        for (int i = 0; i < a.school.count; i++) {
            auto &b = a.school.fish[i];
            if (b.entryLeft <= 0 && b.y < (v.fastWater ? 1.95f : 2.75f)) {
                float d = b.y * .15f;
                float axis = std::abs(std::cos(b.hd));
                float radius = Shoal::BODY[b.kind] * b.growth();
                shade(b.x - b.y * .25f, b.z + .1f * b.y, (.70f + axis * 1.68f) * radius + d,
                      .16f + d + .32f * (1 - axis) * radius, b.y > 1.25f ? 0 : 1);
            }
        }
        for (int i = 0; i < a.green; i++)
            shade(a.plants[i].x, a.plants[i].z, a.plants[i].size() * .51f, .19f);
        for (int i = 0; i < a.other; i++) {
            auto p = petPosition[i];
            if (p.y < 1)
                shade(p.x, p.z, 2.4f * v.animalSize(a.pets[i]) / v.scale(), .155f, 2);
        }
        for (int i = 0; i < a.ornaments; i++) {
            auto &d = a.decor[i];
            shade(d.x, d.z, d.kind == 1 ? 2.02f : 1.25f, .38f, 2);
        }
        f.sprites({15}, {shadows, size_t(n)}, mask(0x21e6));
    }
    // Painter polygons still use the 3D clipper, subpixel screen vertices and
    // interpolated palette lighting. Only the per-pixel depth test is omitted.
    void paint(AtlasBinding binding, std::span<const Vertex> vertices, bool cut, bool soft) {
        auto at = [&](size_t i) {
            Vertex v = vertices[i];
            v.depth_q8 = 0;
            return v;
        };
        for (size_t j = 1; j + 1 < vertices.size(); j += 2) {
            auto a = at(0), b = at(j), c = at(j + 1), d = at(std::min(j + 2, vertices.size() - 1));
            f.textured_quad(
                binding, {a, b, c, d},
                {.affine_uv = true, .painter = true, .transparent_index0 = cut, .blend_75 = soft});
        }
    }
    void quad(int id, P q0, P q1, P q2, P q3, float x, float y, float x2, float y2, int top, int bottom,
              bool cut = true, bool soft = false) {
        const P points[] = {q0, q1, q2, q3};
        int16_t l = int(x * 16), r = int(x2 * 16), a = int(y * 16), b = int(y2 * 16);
        Corner uv[] = {
            {l, a, uint8_t(top)}, {r, a, uint8_t(top)}, {r, b, uint8_t(bottom)}, {l, b, uint8_t(bottom)}};
        if (v.ordered())
            scene.polygon(points, uv, [&](auto wire) { paint({uint8_t(id)}, wire, cut, soft); });
        else
            scene.textured(points, uv, {uint8_t(id)}, {.transparent_index0 = cut, .blend_75 = soft});
    }
    void swimmer(const Fish &b, int index) {
        static constexpr float length[] = {1.50f, .65f, .98f, 1.12f, 1.04f};
        static constexpr float depth[] = {.20f, .089f, .36f, .203f, .245f};
        static constexpr float tailL[] = {.265f, .30f, .55f, .56f, .36f};
        static constexpr float tailH[] = {1.26f, 1.26f, 1.04f, 1.51f, 1.19f};
        int kind = b.kind;
        float growth = b.growth();
        const float L = length[kind] * v.scale() * growth, H = depth[kind] * v.scale() * growth;
        const float cx = std::cos(b.hd), sz = std::sin(b.hd),
                    pitch = b.entryLeft > 0 ? -.59f * std::min(1.f, b.entryLeft / settleTime)
                                            : std::clamp(b.vy * .86f, -.53f, .53f);
        const float wave = std::sin(b.phase), phase = std::sin(b.phase - 1.22f);
        float up = std::sin(pitch), along = std::cos(pitch);
        float bx = b.x * v.spread();
        // Keep the tail and fins behind the glass during a turn at a wall.
        float sideMargin = std::abs(cx) * L * (.5f + tailL[kind]) + .07f * L;
        float endMargin = std::abs(sz) * L * (.5f + tailL[kind]) + .07f * L;
        float bodyX = std::clamp(bx, -v.glassX() + sideMargin, v.glassX() - sideMargin);
        float bodyZ = std::clamp(b.z, -v.glassZ + endMargin, v.glassZ - endMargin);
        float bodyY = std::clamp(b.y, v.bed(b.x, b.z) + 1.1f * H, v.waterY - 1.4f * H);
        bodyY = v.entryY(bodyY, b.entryLeft);
        auto local = [&](float x, float y, float z) {
            float dx = (x - .5f) * L;
            float flex = std::clamp(.60f - x, 0.f, .6f);
            z += L * flex * flex * .29f * wave;
            float forward = dx * along - y * H * up;
            return P{bodyX + forward * cx - z * sz, bodyY + y * H * along + dx * up,
                     bodyZ + forward * sz + z * cx};
        };
        const float top = kind * 48 + .3f, bot = top + 47.1f;
        const auto &shape = hull[kind];
        const bool small = habitat.dense || (v.ecology && index >= 4) || kind == 1 || growth < .72f ||
                           a.school.count > 11 || f.bytes_used() > 28700;
        const int fog =
            std::clamp(int((b.z * scene.camera.c + bx * scene.camera.s + 1.6f) * 1.25f), 0, 3) * 16;
        // The oblique sun shaft hits each flank at a different point as fish
        // pass from open water under the overhanging plants.
        float shaft = std::max(0.f, 1.f - std::abs(b.x - .74f * b.y + 1.66f + .23f * b.z) * .51f);
        float glint = v.wild ? .6f : sun * shaft * shaft;
        int shine =
            fog +
            std::clamp(int(8.25f + .45f * b.y + 2.3f * glint + .76f * std::sin(t * 1.6f + b.x * 2 + index)),
                       7, 13);
        constexpr float py6[] = {1, .5f, -.5f, -1, -.5f, .5f, 1};
        constexpr float pz6[] = {0, -.866f, -.866f, 0, .866f, .866f, 0};
        constexpr float py4[] = {1, 0, -1, 0}, pz4[] = {0, -1, 0, 1};
        const bool coarse = habitat.dense && small;
        const int facets = coarse ? 4 : 6;
        const float *py = coarse ? py4 : py6, *pz = coarse ? pz4 : pz6;
        constexpr int reduced[] = {0, 2, 4, 6, 8};
        constexpr int sparse[] = {0, 3, 5, 8};
        const bool sparseBody = habitat.packed || f.bytes_used() > 30000;
        int last = sparseBody ? 3 : small ? 4 : 8;
        const float girth = (kind == 2 ? .106f : .123f) * L;
        float side = (scene.camera.eye.z - b.z) * cx - (scene.camera.eye.x - bx) * sz;
        const bool tailNear = !v.ordered() || sz * scene.camera.c + cx * scene.camera.s > 0;
        auto tail = [&]() {
            float fan = tailH[kind], q = -tailL[kind];
            float bend = L * (phase * .21f - .084f * wave);
            quad(tailSlot, local(q, fan, bend), local(.025f, fan, 0), local(.025f, -fan, 0),
                 local(q, -fan, bend), 1.7f, top + .25f, 63.1f, bot - .25f, shine + 1, shine - 2, true, true);
        };
        if (!tailNear)
            tail();
        // Transform each ring once so adjacent strips share subpixel positions.
        harbour3d::MeshPass body{scene, {12}, !v.ordered()};
        harbour3d::MeshPass::Node ring[2][7];
        const float reflection = .55f * std::cos(b.y * 4 + t * 1.4f);
        for (int j = 0; j <= last; ++j) {
            const auto &section = shape[sparseBody ? sparse[j] : small ? reduced[j] : j];
            float mid = (section.dorsal + section.belly) * .5f,
                  radius = (section.dorsal - section.belly) * .5f;
            float x = b.x + cx * (section.x - .5f) * L;
            float ridge = std::sin(6.9f * x + 2.5f * b.z + t * 2.1f + std::sin(2.7f * x - t)) + reflection;
            float sparkle = std::max(0.f, 1 - std::abs(ridge) * 1.72f);
            int now = j & 1, prev = 1 - now;
            for (int k = 0; k < facets; ++k) {
                auto point = local(section.x, mid + py[k] * radius, pz[k] * girth * radius);
                ring[now][k].p = scene.screen(scene.camera.transform(point), uint16_t(j * 6 + k));
                int light = std::clamp(
                    shine - fog + int(py[k] * 2.4f + (py[k] > 0 ? (2.1f + 2.8f * glint) * sparkle : 0)), 3,
                    15);
                ring[now][k].uv = {int16_t((.28f + 126.8f * section.x) * 16),
                                   int16_t((top + (1 - py[k]) * 23.45f) * 16), uint8_t(fog + light)};
            }
            ring[now][facets] = ring[now][0];
            if (j)
                for (int k = 0; k < facets; ++k)
                    body.face(ring[prev][k], ring[now][k], ring[now][k + 1], ring[prev][k + 1]);
        }
        if (tailNear)
            tail();
        if (kind != 1 && (!small || f.bytes_used() < 29000)) {
            float hi = kind == 2 ? 1.65f : kind == 4 ? 1.54f : 1.46f;
            float left = kind == 2 ? -.37f : .235f;
            int offset = kind == 3 ? 64 : (kind == 2 || kind == 4) ? 128 : 0;
            quad(20, local(left, hi, .03f * wave), local(.69f, 1.12f, 0), local(.66f, .71f, 0),
                 local(.18f, .54f, 0), offset + .2f, 64.4f, offset + 31.6f, 111.6f, shine + 1, shine - 2,
                 true, true);
            if (habitat.packed || f.bytes_used() > 25700)
                return;
            float near = side > 0 ? 1 : -1;
            float spread = girth * (1.53f + .27f * phase) * near;
            quad(20, local(.46f, -.35f, spread), local(.79f, .06f, near * girth * .9f),
                 local(.76f, -.35f, near * girth * .76f), local(.46f, -1.27f + .17f * wave, spread),
                 offset + 32.3f, 64.4f, offset + 63.6f, 111.6f, shine, shine - 3, true, true);
            if (kind == 2)
                quad(20, local(-.25f, -1.93f, .043f * wave), local(.6f, -1.f, 0), local(.56f, -.53f, 0),
                     local(.10f, -.20f, 0), offset + .1f, 64.4f, offset + 31.6f, 111.6f, shine - 2, shine - 4,
                     true, true);
        }
    }
    void object(int group, int i) {
        if (group == 0) {
            swimmer(a.school.fish[i], i);
        } else if (group == 5) {
            habitat.food(a.school.food[i], i);
        } else if (group == 3) {
            habitat.ornament(a.decor[i]);
        } else if (group == 4) {
            habitat.bank(i ? 1 : -1);
        } else if (group == 1) {
            habitat.plant(a.plants[i], i);
        } else {
            const auto &pet = a.pets[i];
            float phase = v.motion(pet, i);
            auto pos = petPosition[i];
            pos.x *= v.spread();
            auto origin = scene.camera.transform(pos);
            float size = v.animalSize(pet);
            float pixels = size * scene.focal / origin.z;
            if (std::abs(origin.x) > scene.halfU * origin.z + 2.4f * size ||
                std::abs(origin.y) > scene.halfV * origin.z + 2.4f * size)
                return;
            // Face the tangent of the swimming path. Ease through turns
            // instead of mirroring a flat silhouette at the glass.
            float dx = std::cos(phase), dz = -.36f * std::sin(phase);
            float norm = 1.f / std::sqrt(dx * dx + dz * dz);
            float c = (dx * scene.camera.c + dz * scene.camera.s) * norm;
            float s = (dz * scene.camera.c - dx * scene.camera.s) * norm;
            int haze =
                16 * std::clamp(int((pos.z * scene.camera.c + pos.x * scene.camera.s + 1.45f) * .88f), 0, 2);
            bool detail = !habitat.dense && !v.ecology && pixels >= 22 && f.bytes_used() < 25000 &&
                          (a.other <= 4 || (pos.z < 0 && i < 4));
            ResidentMesh{scene, origin, size, c, s, t + i * 2.4f, haze, !v.ordered(), detail}.draw(pet.kind);
        }
    }
    void inhabitants() {
        struct Item {
            float depth;
            uint8_t group, index;
        };
        std::array<Item, 24 + 14 + 8 + 8 + 2 + 40> order;
        int count = 0;
        for (int group : {4, 3, 1, 2, 0, 5}) {
            int n = group == 5 ? a.school.crumbs : group == 4 ? 2 : a.count(group);
            for (int i = 0; i < n; ++i) {
                if (!v.ordered()) {
                    object(group, i);
                    continue;
                }
                P pos;
                if (group == 0) {
                    const auto &fish = a.school.fish[i];
                    pos = {fish.x, v.entryY(fish.y, fish.entryLeft), fish.z};
                } else if (group == 5) {
                    const auto &p = a.school.food[i];
                    pos = {p.x, p.y, p.z};
                } else if (group == 2) {
                    pos = petPosition[i];
                } else {
                    float x = group == 4 ? (i ? 3.87f : -3.87f) : group == 1 ? a.plants[i].x : a.decor[i].x;
                    float z = group == 4 ? (i ? .72f : -.72f) : group == 1 ? a.plants[i].z : a.decor[i].z;
                    pos = {x, v.bed(x, z), z};
                }
                auto [x, y, z] = pos;
                float depth = (z * scene.camera.c + x * v.spread() * scene.camera.s) * scene.camera.cp -
                              y * scene.camera.sp;
                // Stable ordering at equal depth avoids leaf and fin flicker.
                int j = count++;
                while (j && order[j - 1].depth < depth) {
                    order[j] = order[j - 1];
                    --j;
                }
                order[j] = {depth, uint8_t(group), uint8_t(i)};
            }
        }
        for (int j = 0; j < count; ++j)
            object(order[j].group, order[j].index);
    }
    void immersion() {
        if (scene.camera.eye.y >= v.waterY)
            habitat.surface(sun);
        if (!v.wild)
            Glass{scene, v}.shell(true);
    }
    void particles() {
        Sprite bubbles[96], dust[40];
        int n = 0;
        for (int i = 0; i < a.green; i++) {
            auto &p = a.plants[i];
            const int trails = 1 + int((a.green > 8 ? 2.f : 5.f) * (.35f + .65f * sun) * p.age / 360.f);
            const float tip = v.bed(p.x, p.z) + p.size() * .86f;
            for (int j = 0; j < trails; j++) {
                float phase = i * 3.69f + j * 1.71f;
                float age = std::fmod(t * (.64f + .14f * std::sin(phase)) + phase, 7.5f);
                float y = tip + age;
                if (y > 5.31f)
                    continue;
                auto q = project({p.x + std::sin(3.3f * age + phase) * .087f + age * .036f, y, p.z});
                float d = std::max(2.f, (.072f + .034f * std::cos(phase)) * q.s);
                bubbles[n++] = center(q.x, q.y, d, d, 128, 0, 64, 64);
            }
        }
        // Small oxygen trails detach near the gills, then drift upward with the current.
        for (int i = 0; i < std::min(10, a.school.count); i++) {
            const Fish &b = a.school.fish[i];
            float age = std::fmod(t + i * 2.36f, 5.8f);
            if (b.entryLeft > 0 || age > 2.85f || b.y + age * .83f > 5.27f)
                continue;
            auto q = project({b.x + .83f * std::cos(b.hd) * Shoal::BODY[b.kind] * b.growth() -
                                  b.vx * age * .8f + .045f * std::sin(4 * age + i),
                              b.y + age * .83f, b.z - b.vz * age * .49f});
            float d = q.s * (.039f + .014f * age);
            bubbles[n++] = center(q.x, q.y, d, d, 128, 0, 64, 64);
        }
        // Entrained bubbles separate from the sinking pellets.
        for (int i = 0; i < a.school.crumbs && n < 96; ++i) {
            const auto &p = a.school.food[i];
            float age = p.age;
            if (age > .88f || p.y + .71f * age > v.waterY)
                continue;
            auto q = project({p.x - .065f * std::sin(age * 5 + i), p.y + .71f * age, p.z});
            float d = std::max(2.f, .047f * q.s);
            bubbles[n++] = center(q.x, q.y, d, d, 128, 0, 64, 64);
        }
        float impact = t - v.rippleAt;
        if (!v.wild && impact >= 0 && impact < 1.04f) {
            for (int i = 0; i < 9 && n < 96; i++) {
                float angle = i * 2.4f;
                float r = .06f + impact * (.35f + .14f * std::cos(angle));
                float y = v.waterY - (1 - impact) * impact * (1.9f + .73f * std::cos(i * 3.f));
                auto q = project(
                    {v.rippleX / v.spread() + r * std::cos(angle), y, v.rippleZ + r * std::sin(angle)});
                float d = q.s * (.052f + .022f * std::sin(angle)) * (1 - impact);
                if (d > 1)
                    bubbles[n++] = center(q.x, q.y, d, d, 128, 0, 64, 64);
            }
        }
        f.sprites({15}, {bubbles, size_t(n)}, mask(0xc7ff));
        int grains = f.bytes_used() > 36000 ? 10 : v.fastWater ? 22 : 40;
        for (int i = 0; i < grains; i++) {
            float x = 8.92f * std::fmod(i * .618034f, 1.f) - 4.46f + .18f * std::sin(t * .62f + i);
            float y = .26f + 4.97f * std::fmod(i * .3769f + t * (.012f + .004f * std::sin(i)), 1.f);
            auto q = project({x, y, 1.99f * std::cos(4.1f * i)});
            float d = std::max(1.f, q.s * (i % 7 ? .034f : .069f) * v.scale());
            dust[i] = center(q.x, q.y, d, d, 64, 0, 64, 64);
        }
        f.sprites({15}, {dust, size_t(grains)}, mask(0xbe96));
        if (v.flashUntil > t) {
            float phase = (v.flashUntil - t) / .62f;
            for (int i = 0; i < 7; i++) {
                float r = (1 - phase) * 26 * u, s = phase * 10 * u;
                icon(9, v.fx + std::cos(i * .8976f) * r, v.fy + std::sin(i * .8976f) * r, s, 0xffb0);
            }
        }
    }

    static constexpr uint16_t cream = 0xfffe, mint = 0x9777, orange = 0xfd28, navy = 0x0126;
    void panel(float x, float y, float width, float height, uint16_t c = navy) {
        Hud metrics{u};
        int rank = metrics.style(height);
        auto p = metrics.shape(rank);
        int radius = p.radius, ht = p.height;
        int span = std::max(int(width + .5f), 2 * radius + 1);
        int start = int(x - span * .5f + .5f), top = int(y - ht * .5f + .5f);
        // Flat spans avoid sampling and reading back every pixel of the large
        // dock. Only round ends, strokes and glyphs need A8 coverage.
        int16_t x0 = (start + radius) * 16, x1 = (start + span - radius) * 16, y0 = top * 16,
                y1 = (top + ht) * 16;
        f.quad({x0, y0, x1, y0, x1, y1, x0, y1}, {c});
        for (int n = 0; n < 2; n++) {
            int off = n * (2 * radius + 1);
            int strip = n ? std::min(ht / 2, int(std::ceil(.68f * u)) + 1) : ht;
            Sprite s[] = {rect(start, top, radius, ht, off, 0, radius, ht),
                          rect(start + span - radius, top, radius, ht, off + radius + 1, 0, radius, ht),
                          rect(start + radius, top, span - 2 * radius, strip, off + radius, 0, 1, strip),
                          rect(start + radius, top + ht - strip, span - 2 * radius, strip, off + radius,
                               ht - strip, 1, strip)};
            f.sprites({uint8_t(Hud::panelSlot(rank))}, {s, size_t(n ? 4 : 2)}, mask(n ? 0x7654 : c));
        }
    }
    void icon(int id, float x, float y, float d, uint16_t c = cream) {
        int rank = d < 12.5f * u ? 2 : d < 17.5f * u ? 1 : 0;
        int side = Hud{u}.icon(rank);
        blit(Hud::slots[rank], center(x, y, side, side, (id % 4) * side, (id / 4) * side, side, side),
             mask(c));
    }
    void label(const char32_t *msg, float x, float y, uint16_t c = cream) {
        Hud metrics{u};
        const int cell = metrics.font();
        const int top = int(std::round(y - .5f * cell));
        int pen = int(std::round(x - .5f * metrics.width(msg)));
        int count = 0, page = -1;
        Sprite batch[24];
        auto flush = [&]() {
            if (count)
                f.sprites({uint8_t(page)}, {batch, size_t(count)}, mask(c));
            count = 0;
        };
        for (; *msg; ++msg) {
            int j = 0;
            while (glyphs[j] && glyphs[j] != *msg)
                ++j;
            int advance = metrics.advance(*msg);
            if (glyphs[j]) {
                int next = 17 + j / 56;
                if (page != next || count == 24) {
                    flush();
                    page = next;
                }
                int left = pen - (cell - advance) / 2;
                batch[count++] = rect(left, top, cell, cell, (j % 8) * cell, (j % 56 / 8) * cell, cell, cell);
            }
            pen += advance;
        }
        flush();
    }
    void number(int n, float x, float y, uint16_t col) {
        char32_t digits[] = {char32_t('0' + n / 100 % 10), char32_t('0' + n / 10 % 10),
                             char32_t('0' + n % 10), 0};
        label(digits + (n < 10 ? 2 : n < 100 ? 1 : 0), x, y, col);
    }
    // Center the icon and amount as one run, including one- and three-digit prices.
    void currency(int amount, float x, float y, int rank, uint16_t col) {
        Hud metrics{u};
        int amountWidth = metrics.advance('0') * (amount < 10 ? 1 : amount < 100 ? 2 : 3);
        int diameter = metrics.icon(rank);
        int gap = std::max(2, int((rank == 1 ? 4 : 2) * u + .5f));
        icon(15, x - (amountWidth + gap) * .5f, y, rank == 1 ? 15 * u : 10 * u, 0xff11);
        number(amount, x + (diameter + gap) * .5f, y, col);
    }
    void field() {
        float x = w * .5f, y = v.dock;
        panel(x, v.top, 148 * u, 25 * u);
        icon(14, x - 60 * u, v.top, 16 * u, mint);
        label(U"浅溪野采", x - 21 * u, v.top);
        label(U"收获", x + 30 * u, v.top);
        number(v.caught, x + 56 * u, v.top, 0xff11);
        panel(x, y, 194 * u, 39 * u);
        if (v.casts || v.castEnd > 0) {
            label(U"剩", x - 79 * u, y);
            for (int i = 0; i < 5; i++)
                icon(14, x + (-58 + 15 * i) * u, y, 14 * u, i < v.casts ? mint : 0x53ac);
        } else
            label(U"再试", x - 37 * u, y, 0xff11);
        panel(x + 58 * u, y, 68 * u, 31 * u, 0x14b1);
        label(U"回缸", x + 58 * u, y);
        if (v.castEnd > t) {
            float d = v.netRadius() * (2 + 2.18f * (v.castEnd - t));
            blit(28, center(v.netX, v.netY, d, d, 0, 0, 128, 128), mask(0xffbc));
        }
        if (t < v.messageUntil && v.message) {
            panel(x, v.top + 32 * u, 89 * u, 23 * u);
            label(v.message, x, v.top + 32 * u);
        }
    }
    void ecology(float x, float y) {
        panel(x, y, 86 * u, 25 * u, 0x1450);
        icon(1, x - 25 * u, y, 15 * u, mint);
        label(U"生态", x + 1 * u, y);
        icon(7, x + 27 * u, y, 10 * u, mint);
        float row = y + 33 * u;
        panel(x, row, 212 * u, 32 * u);
        for (int k = 0; k < 3; ++k) {
            float center = x + (k - 1) * 66 * u;
            icon(k, center - 16 * u, row, 16 * u, k == 1 ? mint : cream);
            number(a.count(k), center + 7 * u, row, cream);
        }
        row += 32 * u;
        panel(x, row, 202 * u, 26 * u);
        label(U"分株", x - 75 * u, row, mint);
        if (a.green >= Tank::wildGrowthLimit)
            label(U"已满", x - 36 * u, row);
        else if (a.root() < 0)
            label(U"未成熟", x - 35 * u, row);
        else {
            number(int(std::ceil(Tank::runnerTime - a.runner)), x - 41 * u, row, cream);
            label(U"秒", x - 22 * u, row);
        }
        label(U"繁殖", x + 15 * u, row, mint);
        if (!a.hasPair())
            label(a.school.count == 24 && a.other == 8 ? U"已满" : U"需配对", x + 64 * u, row);
        else if (a.meals < 4)
            label(U"需投喂", x + 64 * u, row);
        else {
            number(int(std::ceil(Tank::nurseryTime - a.incubation)), x + 59 * u, row, cream);
            label(U"秒", x + 78 * u, row);
        }
        int g = v.observedGroup, i = v.observedIndex;
        row = v.dock - 43 * u;
        if (g < 0 || i < 0 || i >= a.count(g)) {
            panel(x, row, 123 * u, 25 * u);
            label(U"点选生物看成长", x, row, mint);
            return;
        }
        auto q = v.location(a, g, i);
        if (q.y > row - 22 * u && h > 270 * u)
            row = y + 100 * u;
        if (g == 2) {
            // Inspect a moving model without moving the tank or changing its hit targets.
            auto &pet = a.pets[i];
            bool tall = h > 270 * u;
            row = tall ? y + 128 * u : v.dock - 60 * u;
            float height = tall ? 86 : 54;
            panel(x, row, 228 * u, height * u);
            float angle = .95f * std::sin(t * .82f + i);
            float pixels = std::min(41.f, height * (pet.kind == 2 ? .265f : pet.kind == 1 ? .51f : .72f)) * u;
            float z = 6, inv = z / scene.focal;
            float mid = pet.kind == 2 ? -.31f : pet.kind == 1 ? .65f : .425f;
            P eye{(-52 * u) * inv, (row - h * .5f + mid * pixels) * inv, z};
            ResidentMesh{scene, eye,   pixels * inv, std::cos(angle), std::sin(angle), t + i * 2.4f,
                         0,     false, true}
                .draw(pet.kind);
            label(Tank::names[g][pet.kind], x + 49 * u, row - 10 * u);
            row += 10 * u;
            label(a.adult(g, i) ? U"成体" : U"幼体", x + 26 * u, row, mint);
            x += 13 * u;
        } else {
            panel(x, row, 195 * u, 32 * u);
            label(Tank::names[g][a.kind(g, i)], x - 59 * u, row);
            label(a.adult(g, i) ? (g == 1 ? U"成熟" : U"成体") : (g == 1 ? U"幼苗" : U"幼体"), x + 1 * u, row,
                  mint);
        }
        float age = g == 0 ? a.school.fish[i].age : g == 1 ? a.plants[i].age : a.pets[i].age;
        int pct = int(age * 100 / (g == 1 ? 360.f : 180.f));
        char32_t text[] = {char32_t('0' + pct / 100), char32_t('0' + pct / 10 % 10), char32_t('0' + pct % 10),
                           '%', 0};
        label(text + (pct < 10 ? 2 : pct < 100 ? 1 : 0), x + 58 * u, row, cream);
    }
    void hud() {
        if (v.hide)
            return;
        if (v.wild) {
            field();
            return;
        }
        float x = w * .5f, y = v.dock;
        int g = v.observedGroup, i = v.observedIndex;
        if (v.ecology && g >= 0 && i >= 0 && i < a.count(g)) {
            auto q = v.location(a, g, i);
            icon(6, q.x, q.y, 30 * u, mint);
        }
        panel(x, y, 258 * u, 44 * u);
        static constexpr auto captions = std::array{U"鱼群", U"水草", U"生灵", U"造景", U"卖出", U"野采"};
        constexpr uint16_t tint[] = {0x86fc, 0x87d2, 0xe55e, 0xfdf1, 0xff33, 0xbefb};
        for (int i = 0; i < 6; i++) {
            float px = x + (i - 2.5f) * v.slot();
            if (v.menu == i)
                panel(px, y, 43 * u, 39 * u, 0x1450);
            icon(i < 3 ? i : 9 + i, px, y - 8 * u, 20 * u, tint[i]);
            label(captions[i], px, y + 10 * u);
        }
        float left = x - v.edge(), right = x + v.edge();
        float cy = v.top;
        panel(left + 35 * u, cy, 70 * u, 25 * u);
        int hr = int(a.time / 30), mn = int(a.time * 2) % 60;
        icon(hr < 6 || hr >= 19 ? 8 : 5, left + 14 * u, cy, 15 * u, 0xfed0);
        char32_t clock[] = {char32_t('0' + hr / 10), char32_t('0' + hr % 10), ':',
                            char32_t('0' + mn / 10), char32_t('0' + mn % 10), 0};
        label(clock, left + 43 * u, cy);
        panel(right - 59 * u, cy, 54 * u, 25 * u);
        currency(a.stars, right - 59 * u, cy, 1, 0xff34);
        if (v.ecology)
            ecology(x, cy);
        else if (!a.taught && v.menu < 0 && t < 7) {
            panel(x, cy, 84 * u, 25 * u);
            label(U"点水面投喂", x, cy);
        } else if (v.menu < 0) {
            panel(x, cy, 93 * u, 25 * u);
            if (a.meals >= 4 && !a.hasPair()) {
                label(a.school.count == 24 && a.other == 8 ? U"鱼缸满了" : U"需配对", x, cy, mint);
            } else if (a.meals >= 4) {
                label(U"繁殖", x - 23 * u, cy, mint);
                number(int(Tank::nurseryTime - a.incubation + .99f), x + 11 * u, cy, cream);
                label(U"秒", x + 29 * u, cy);
            } else {
                label(U"生态", x - 23 * u, cy, mint);
                for (int i = 0; i < 4; i++)
                    icon(9, x + (5 + i * 10) * u, cy, 10 * u, i < a.meals ? orange : 0x53ac);
            }
        }
        panel(right - 13 * u, cy, 26 * u, 25 * u);
        icon(6, right - 13 * u, cy, 14 * u);
        if (v.menu >= 0 && v.menu < 4 && v.pick < 0) {
            int n = Tank::choices[v.menu];
            float bar = y - 54 * u;
            panel(x, bar, v.itemWidth(v.menu) * n + 7 * u, 55 * u);
            for (int i = 0; i < n; i++) {
                float px = x + (i - (n - 1) * .5f) * v.itemWidth(v.menu);
                if (v.menu == 0) {
                    blit(29, center(px, bar - 13 * u, 36 * u, 16 * u, 0, i * 40, 96, 40));
                } else if (v.menu == 1) {
                    blit(13, center(px, bar - 14 * u, 14 * u, 20 * u, i * 64, 0, 64, 128));
                } else {
                    blit(v.menu == 2 ? 13 : 20,
                         center(px, bar - 14 * u, 20 * u, 20 * u, i * 64, v.menu == 2 ? 128 : 0, 64, 64));
                }
                label(Tank::names[v.menu][i], px, bar + 4 * u);
                int price = Tank::price[v.menu][i];
                currency(price, px, bar + 19 * u, 2, a.stars >= price ? 0xff11 : 0xfaea);
            }
        }
        if (v.menu == 4 && v.sellGroup >= 0) {
            int g = v.sellGroup, i = v.sellIndex;
            float bar = y - 49 * u;
            auto target = v.location(a, g, i);
            icon(6, target.x, target.y, 31 * u, 0xff78);
            panel(x, bar, 190 * u, 36 * u);
            icon(7, x - 77 * u, bar, 15 * u);
            label(Tank::names[g][a.kind(g, i)], x - 31 * u, bar - 7.5f * u);
            label(g == 3          ? U"造景"
                  : g == 1        ? (a.adult(g, i) ? U"成熟" : U"幼苗")
                  : a.adult(g, i) ? U"成体"
                                  : U"幼体",
                  x - 31 * u, bar + 7.5f * u, mint);
            panel(x + 52 * u, bar, 77 * u, 29 * u, 0x13ce);
            int pay = a.value(g, i);
            if (pay) {
                label(U"卖出", x + 36 * u, bar);
                currency(pay, x + 69 * u, bar, 2, 0xff11);
            } else
                label(U"移除", x + 52 * u, bar);
        }
        const char32_t *hint = v.message && t < v.messageUntil  ? v.message
                               : v.pick >= 0                    ? U"点选位置"
                               : v.menu == 4 && v.sellGroup < 0 ? U"点选卖出"
                                                                : nullptr;
        if (v.moved() && !hint && !v.ecology && v.menu < 0) {
            float y = cy + 31 * u;
            panel(x, y, 114 * u, 25 * u);
            label(U"回正", x, y, cream);
            label(U"−", x - 40 * u, y, v.zoom <= .851f ? 0x53ac : mint);
            label(U"+", x + 40 * u, y, v.zoom >= 1.599f ? 0x53ac : mint);
        }
        if (hint && !v.ecology) {
            panel(x, cy + 31 * u, 85 * u, 23 * u);
            label(hint, x, cy + 31 * u);
        }
    }
};
} // namespace
void View::draw(Frame &frame, const Tank &a) const {
    const Tank &visible = wild ? creek : a;
    Painter draw(frame, *this, visible);
    draw.water();
    draw.inhabitants();
    draw.immersion();
    if (!ordered())
        harbour3d::smoothForeground(frame, w, h, zoom > 1.12f);
    draw.particles();
    draw.hud();
}
} // namespace bay
