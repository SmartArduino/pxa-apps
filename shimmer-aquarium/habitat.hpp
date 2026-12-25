#pragma once
#include "view.hpp"

namespace bay {
struct Habitat {
    using Mesh = harbour3d::MeshPass;
    using Scene = harbour3d::Scene;
    Scene &scene;
    const View &view;
    float time;
    bool dense, packed;
    Mesh material;
    Habitat(Scene &s, const View &v, const Tank &a)
        : scene(s), view(v), time(v.now),
          dense(a.school.count + a.green + 2 * a.other + 3 * a.ornaments + a.school.crumbs / 3 > 30),
          packed(a.school.count + a.green + 2 * a.other + 3 * a.ornaments + a.school.crumbs / 3 > 48),
          material{s, {40}, !v.ordered()} {}

    // The four intervals meet at the two shoulders and the central channel.
    // The outer ring touches the glass or extends into the river bank.
    void bed() const {
        Mesh sand{scene, {39}, false};
        constexpr float xs[] = {-5.84f, -4, -2, 0, 2, 4, 5.84f};
        sand.grid<6>(4, [&](int col, int row) {
            float x = xs[col], z = (2 - row) * view.glassZ * .5f;
            if (view.wild) {
                x *= 3.f;
                z *= 6.f;
            }
            float y = view.bed(std::clamp(x, -5.84f, 5.84f), std::clamp(z, -view.glassZ, view.glassZ));
            float edge = std::max(std::abs(x) * .175f, std::abs(z) * .39f);
            float distance = x * view.spread() * scene.camera.s + z * scene.camera.c;
            float light = 11 - 4 * edge * edge - .45f * distance + 1.4f * std::sin(x + time * .8f + z);
            if (view.wild)
                light = 1 + .5f * std::clamp(light, 4.f, 13.f) + 4 * std::cos(z * .71f + x * .55f + time * .63f);
            int shade = std::clamp(int((light - 2) * 5.7f + .5f), 0, 63);
            return sand.vertex({x * view.spread(), y, z}, 68 * x * view.spread(), -63 * z, shade);
        });
    }
    void surface(float sun) const {
        using namespace pxa::game;
        auto &camera = scene.camera;
        bool below = camera.eye.y < view.waterY;
        float age = time - view.rippleAt;
        bool impact = !view.wild && age >= 0 && age < View::waveLife;
        auto wave = [&](float x, float z) {
            float k = std::sin(3.2f * x + 2.4f * z + time * 1.97f) +
                      .62f * std::cos(4.5f * z - time * 2.48f);
            if (impact) {
                float r = std::hypot(x - view.rippleX, z - view.rippleZ) - age * 1.22f - .055f;
                k += 1.74f * std::cos(13.f * r) * std::max(0.f, 1 - std::abs(r) * 1.45f) *
                     (1 - age / View::waveLife);
            }
            return k;
        };
        // The underside reflects the room. Viewed from above, only the
        // specular lobes are visible through the clear displaced surface.
        bool simple = packed || scene.frame.bytes_used() > 32400;
        if (below) {
            Mesh water{scene, {2}, false};
            auto grid = [&]<int cols, int rows>() {
                water.grid<cols>(rows, [&](int i, int j) {
                    float x = (2.f * i / cols - 1) * view.glassX(), z = (2.f * j / rows - 1) * view.glassZ;
                    float k = wave(x, z);
                    float dy = (i == 0 || i == cols || j == 0 || j == rows) ? 0.f : .032f * k;
                    return water.vertex({x, view.waterY + dy, z},
                                        i * (196.f / cols) + k * 2 + 4 * std::sin(time * .77f),
                                        j * (137.f / rows) + k * 1.93f + std::fmod(time * 5, 128.f),
                                        std::clamp(int(9 + k * 2 + camera.s), 5, 13));
                });
            };
            if (simple)
                grid.template operator()<5, 3>();
            else
                grid.template operator()<7, 5>();
        }
        // Soft glints are attached to moving world-space crests. Evaluate
        // their lighting before projection and batch all visible footprints.
        Sprite reflections[84];
        int n = 0, count = below ? 24 : simple ? 40 : 84;
        float half = view.glassX() * (view.wild ? 1.65f : 1.f);
        float depth = view.glassZ * (view.wild ? 1.7f : 1.f);
        for (int i = 0; i < count; ++i) {
            float x = (2 * std::fmod(.37f + .618034f * i, 1.f) - 1) * half * .88f;
            float z = (2 * std::fmod(.71f + .414214f * i, 1.f) - 1) * depth * .89f;
            float k = wave(x, z);
            x += .052f * k;
            z += .055f * std::sin(time * 1.65f + i);
            float shine = std::clamp(.47f + .34f * k + .17f * std::sin(i * 2.7f + time), 0.f, 1.f);
            if (shine < .09f)
                continue;
            auto p = camera.transform({x, view.waterY + .032f * k, z});
            if (p.z < .16f)
                continue;
            float scale = scene.focal / p.z;
            float cx = view.w * .5f + p.x * scale, cy = view.h * .5f + p.y * scale;
            float extent = std::min(half - std::abs(x), depth - std::abs(z));
            float size = std::min(1.9f * extent, (.21f + .91f * shine) * (.78f + .14f * (i % 4)));
            int w = int(scale * size + .5f), h = std::max(3, int(scale * (.058f + .15f * shine) *
                         std::clamp(std::abs(camera.eye.y - view.waterY) / p.z, .28f, 1.f) + 1));
            if (w < 3 || cx + w <= 0 || cy + h <= 0 || cx - w >= view.w || cy - h >= view.h)
                continue;
            int tone = std::min(3, int(shine * 3.65f));
            reflections[n++] = {int16_t(std::floor(cx - w * .5f + .5f)), int16_t(std::floor(cy - h * .5f + .5f)),
                                uint16_t(w), uint16_t(h), uint16_t(64 * tone), uint16_t(24 * (i % 4)), 64, 24};
        }
        auto tint = uint16_t((10 + int(12 * sun)) << 11 | (32 + int(29 * sun)) << 5 | (25 + int(4 * sun)));
        scene.frame.sprites({41}, {reflections, size_t(n)},
                            {.solid_color = true, .texel_alpha = true, .color = {tint}});
        if (impact && view.waveMask.width)
            scene.frame.sprites(View::waveSlot, {&view.waveMask, 1},
                                {.solid_color = true, .texel_alpha = true, .color = {uint16_t(sun < .25f ? 0x849c : 0xd7ff)}});
    }

    // A tumbling grain has a bright upper facet and a shadowed underside.
    // The opaque geometry shares sorting and Z tests with the residents.
    void food(const Flake &p, int index) const {
        float radius = (.047f + .013f * std::cos(29 * p.sink)) * view.scale();
        float phase = p.age * 2.6f + p.sink * 120;
        float x = p.x * view.spread(), y = std::max(p.y, view.bed(p.x, p.z) + radius);
        if (p.y < y - .016f)
            return;
        Mesh meal{scene, {0}, !view.ordered()};
        int haze = 16 * std::clamp(int((p.z * scene.camera.c + x * scene.camera.s + 1.6f) * .85f), 0, 2);
        auto node = [&](float dx, float dy, float dz, int color, int shine) {
            return meal.vertex({x + dx * radius, y + dy * radius, p.z + dz * radius}, color + .5f, 0,
                               haze + shine);
        };
        float c = std::cos(phase), s = std::sin(phase);
        // After a large handful, resolve the tiny grains as shaded
        // diamonds at their true camera depth. Preserve the swim targets.
        if (packed && index >= 6) {
            float dx = scene.camera.c, dz = -scene.camera.s;
            float vx = scene.camera.s * scene.camera.sp, vy = scene.camera.cp,
                  vz = scene.camera.c * scene.camera.sp;
            auto a = node(dx, 0, dz, 124, 10), b = node(vx, vy, vz, 126, 14), d = node(-dx, 0, -dz, 122, 9),
                 e = node(-vx, -vy, -vz, 118, 6);
            meal.face(a, b, d, e, false);
            return;
        }
        auto a = node(c * 1.18f, .18f, s * 1.18f, 121, 10);
        auto b = node(-.5f * c - .88f * s, -.56f, -.5f * s + .88f * c, 118, 7);
        auto d = node(-.5f * c + .88f * s, -.65f, -.5f * s - .88f * c, 122, 8);
        auto top = node(-.16f * c, 1.05f, .13f * s, 126, 14);
        meal.face(top, b, a, a);
        meal.face(top, d, b, b);
        meal.face(top, a, d, d);
        meal.face(a, b, d, d);
    }
    Scene::Screen project(P point) const { return scene.screen(scene.camera.transform(point), 0); }
    void projectedFace(const Scene::Screen &a, const Scene::Screen &b, const Scene::Screen &c,
                       const Scene::Screen &d, int swatch, int light, bool cull = true) const {
        const int u = (swatch % 4) * 32, v = (swatch / 4) * 64;
        auto uv = [&](int x, int y) -> Scene::Corner {
            return {int16_t((u + x) * 16 + 8), int16_t((v + y) * 16 + 8), uint8_t(light)};
        };
        Mesh::Node p{a, uv(0, 0)}, q{b, uv(31, 0)}, r{c, uv(31, 63)}, s{d, uv(0, 63)};
        material.face(p, q, r, s, cull);
    }
    void face(P a, P b, P c, P d, int swatch, int light, bool cull = true) const {
        projectedFace(project(a), project(b), project(c), project(d), swatch, light, cull);
    }
    // Swept closed rings. A profile can turn back on itself to form the
    // inside lip and cavity of a pot, or taper to a single crystal point.
    struct Ring {
        float y, r;
    };
    template <size_t N>
    void revolve(P o, float width, float height, float depth, float lean, const Ring (&profile)[N], int sides,
                 int swatch, float rotation) const {
        Scene::Screen rings[2][11];
        float dx[10], dz[10];
        for (int k = 0; k < sides; k++) {
            float a = rotation + Shoal::TWO_PI * k / sides;
            dx[k] = std::cos(a);
            dz[k] = std::sin(a);
        }
        for (int j = 0; j < int(N); j++) {
            auto *r = rings[j & 1], *old = rings[(j + 1) & 1];
            auto [y, rad] = profile[j];
            for (int k = 0; k < sides; k++) {
                float irregular = swatch == 0 ? 1 + .17f * dx[(k * 3 + 1) % sides] : 1;
                r[k] = project({o.x + width * rad * dx[k] * irregular + lean * y, o.y + height * y,
                                o.z + depth * rad * dz[k] * irregular});
            }
            r[sides] = r[0];
            if (!j)
                continue;
            for (int k = 0; k < sides; k++) {
                int light =
                    std::clamp(int(8.5f + 3 * y - 2 * dx[k] - 1.3f * dz[k] + (swatch == 2 ? 2 : 0)), 3, 15);
                if (swatch == 1 && j == int(N) - 1)
                    light = 3;
                projectedFace(r[k], r[k + 1], old[k + 1], old[k], swatch, light);
            }
        }
    }
    void branch(P a, P b, float width, float end, int swatch) const {
        if (swatch == 3) {
            // Sweep a pentagon in a plane normal to the driftwood axis.
            float x = b.x - a.x, y = b.y - a.y, z = b.z - a.z, inv = 1 / std::sqrt(x * x + y * y + z * z);
            x *= inv;
            y *= inv;
            z *= inv;
            float k = 1 / std::sqrt(x * x + y * y);
            P u{y * k, -x * k, 0}, v{z * x * k, z * y * k, -(x * x + y * y) * k};
            auto rim = [&](P p, float r, int j) {
                float t = j * Shoal::TWO_PI / 5, c = r * std::cos(t), s = r * std::sin(t);
                return P{p.x + u.x * c + v.x * s, p.y + u.y * c + v.y * s, p.z + v.z * s};
            };
            P lo = rim(a, width, 0), hi = rim(b, end, 0);
            for (int j = 1; j <= 5; ++j) {
                P nextLo = rim(a, width, j % 5), nextHi = rim(b, end, j % 5);
                face(hi, nextHi, nextLo, lo, 3, 7 + j % 4);
                lo = nextLo;
                hi = nextHi;
            }
            return;
        }
        // Two tapered, intersecting strips keep thin stems visible at grazing angles.
        face({b.x - end, b.y, b.z}, {b.x + end, b.y, b.z}, {a.x + width, a.y, a.z}, {a.x - width, a.y, a.z},
             swatch, 9, false);
        face({b.x, b.y, b.z - end}, {b.x, b.y, b.z + end}, {a.x, a.y, a.z + width}, {a.x, a.y, a.z - width},
             swatch, 7, false);
    }
    void shore() const {
        constexpr Ring stone[] = {{-.11f, 1}, {.52f, .85f}, {1, 0}};
        for (int j = 0; j < 14; ++j) {
            float x = (j % 2 ? 1 : -1) * (4.86f + .59f * std::sin(j * 7.4f)), z = (j / 2 - 3) * 1.45f;
            float k = .82f + .25f * std::cos(j * 5.2f);
            P base{x * view.spread(), view.bed(x, z) - .18f, z};
            revolve(base, k * view.scale(), k * .84f, k * .86f, .12f, stone, 5, 0, float(j));
        }
    }
    void bank(int sign) const {
        float x = sign * 3.87f, z = sign * .72f;
        float size = view.scale();
        P o{x * view.spread(), view.bed(x, z) - .04f, z};
        constexpr Ring stone[] = {{-.15f, .93f}, {.68f, .74f}, {1, 0}};
        revolve(o, .68f * size, .81f * size, .63f * size, -sign * .18f, stone, 6, 0, float(sign));
        P low{o.x - sign * .56f * size, o.y - .04f, z + .25f};
        revolve(low, .37f * size, .35f * size, .44f * size, sign * .04f, stone, 5, 0, 1.f);
        // A bank of darker slate shelters the young fish. Keep the opening
        // between both banks clear even in a narrow portrait tank.
        if (!packed && scene.frame.bytes_used() < 27000) {
            P rear{o.x + sign * .53f * size, o.y - .11f, z + .39f * sign};
            revolve(rear, .83f * size, 1.32f * size, .76f * size, -sign * .16f, stone, 6, 0, .81f);
            for (int j = 0; j < 3; ++j) {
                P pebble{o.x + sign * (.62f - .6f * j) * size, o.y - .12f,
                         z - sign * (.6f + .12f * j) * size};
                float r = (.48f - .077f * j) * size;
                revolve(pebble, r, r * .93f, r * .9f, sign * .06f, stone, 5, 0, float(j));
            }
            for (int j = 0; j < (dense ? 2 : 3); ++j) {
                float px = sign * (4.82f - j * .42f), pz = sign * (1.32f - .27f * j);
                Plant fern{px, pz, 360.f, j == 3 ? 2 : 0};
                plant(fern, 11 + j + sign, 1.4f - .20f * j);
            }
        }
        if (sign < 0) {
            P fork{o.x + .56f * size, o.y + .94f * size, z + .39f};
            P tip{o.x + 1.42f * size, o.y + 1.64f * size, z + .58f};
            branch(o, fork, .22f * size, .106f * size, 3);
            branch(fork, tip, .106f * size, .015f, 3);
            branch(fork, {fork.x - .21f, fork.y + .54f * size, fork.z - .43f}, .079f * size, .009f, 3);
        }
    }
    void ornament(const Resident &d) const {
        float r = (d.kind == 1 ? .79f : .5f) * view.scale();
        P o{d.x * view.spread(), view.bed(d.x, d.z) - .025f, d.z};
        if (d.kind == 0) {
            constexpr Ring clay[] = {{0, .64f},     {.63f, .96f},  {1.30f, .64f},
                                     {1.51f, .74f}, {1.53f, .51f}, {.58f, 0}};
            revolve(o, r, r, r, 0, clay, packed ? 5 : dense ? 6 : 10, 1, .2f);
        } else if (d.kind == 2) {
            constexpr Ring prism[] = {{0, .84f}, {.73f, 1}, {1, 0}};
            for (int j = -1; j <= (packed ? 0 : 1); j++) {
                P base{o.x + j * .52f * r, o.y, o.z + (j ? .15f : -.12f) * r};
                revolve(base, r * .35f, r * (j ? 1.13f + .16f * j : 1.95f), r * .36f, j * .24f * r, prism,
                        dense ? 4 : 6, 2, float(j));
            }
        } else {
            // Extrude both sides of the arch. The underside is open all
            // the way through and the keystone rests above the two piers.
            auto stone = [&](int j, float side, bool outer) {
                float x, y;
                if (j == 0 || j == 6) {
                    x = j == 0 ? -1 : 1;
                    y = 0;
                } else {
                    float angle = (j - 1) * .785398f;
                    x = -std::cos(angle);
                    y = std::sin(angle);
                }
                float radius = outer ? 1.f : .56f;
                return P{o.x + r * x * radius,
                         o.y + r * ((j == 0 || j == 6) ? 0.f : .54f + y * radius * .85f),
                         o.z + side * r * .34f};
            };
            for (int j = 0; j < 6; j++) {
                P a = stone(j, -1, true), b = stone(j + 1, -1, true), c = stone(j + 1, -1, false),
                  d = stone(j, -1, false);
                P e = stone(j, 1, true), f = stone(j + 1, 1, true), g = stone(j + 1, 1, false),
                  h = stone(j, 1, false);
                face(a, b, c, d, 0, 8 + (j % 3));
                face(f, e, h, g, 0, 8 + (j % 3));
                face(e, f, b, a, 0, 11 + j % 2);
                face(d, c, g, h, 0, 5);
            }
        }
    }
    void plant(const Plant &p, int index, float stretch = 1) const {
        float length = p.size() * stretch, m = p.age / 360.f;
        P root{p.x * view.spread(), view.bed(p.x, p.z), p.z};
        float drift = .062f * std::sin(time * 1.16f + p.x + .6f * p.z);
        auto stem = [&](float f) {
            return P{root.x + drift * f * f * length, root.y + f * length, root.z + .042f * f * f};
        };
        if (p.kind == 1)
            branch(root, stem(.955f), .012f * length, .006f * length, 6);
        int blades = stretch != 1.f ? 3
                     : packed       ? (p.kind == 0 ? 2 : 3)
                     : p.kind == 0  ? (dense ? 3 : 5)
                     : p.kind == 1  ? (dense ? 6 : 10)
                                    : (dense ? 4 : 6);
        for (int k = 0; k < blades; ++k) {
            float bud = std::clamp((m - .65f * k / blades + .18f) * 4, 0.f, 1.f);
            if (bud < .04f)
                continue;
            float angle = index * 2.13f + 2.39996f * k;
            float x = std::cos(angle), z = std::sin(angle), sway = .045f * std::sin(1.8f * time + angle);
            float scale = length * std::sqrt(bud);
            int shade = std::clamp(int(10 + 2 * x - 1.5f * z + 1.3f * std::sin(time + angle)), 6, 14);
            if (p.kind == 0) {
                float len = scale * (.98f - .075f * k);
                auto blade = [&](float f, float side) {
                    float bend = f * f * len * (.106f + .056f * k) * view.scale();
                    float half = side * len * view.scale() * (.029f + .024f * f) * (f == 1.f ? .09f : 1.f);
                    return P{std::clamp(root.x + x * bend + f * f * len * (drift + sway) +
                                            half * (z + x * f * .8f),
                                        -view.glassX() + .03f, view.glassX() - .03f),
                             root.y + f * len,
                             std::clamp(root.z + z * bend + half * (-x + z * f * .8f), -2.29f, 2.29f)};
                };
                int parts = (dense || stretch != 1.f) ? 2 : 3;
                for (int j = 0; j < parts; ++j) {
                    float a = float(j) / parts, b = float(j + 1) / parts;
                    face(blade(b, -1), blade(b, 1), blade(a, 1), blade(a, -1), 4, std::min(15, shade + j),
                         false);
                }
            } else {
                bool red = p.kind == 1;
                P base = red ? stem(.19f + .69f * (1 - float(k) / blades)) : root;
                float reach = scale * (red ? .204f : .30f + .042f * k);
                float height = scale * (red ? .18f : .91f - .089f * k);
                float width = reach * (red ? .27f : .365f);
                P tip{base.x + x * reach + scale * sway, base.y + height, base.z + z * reach + scale * drift};
                P left{base.x + x * reach * .47f + z * width, base.y + height * .65f,
                       base.z + z * reach * .47f - x * width};
                P right{left.x - 2 * z * width, left.y - height * .11f, left.z + 2 * x * width};
                P ridge{base.x + x * reach * .41f, base.y + height * .73f, base.z + z * reach * .41f};
                if (dense) {
                    face(tip, left, base, right, red ? 5 : 7, shade, false);
                    continue;
                }
                face(tip, left, base, ridge, red ? 5 : 7, shade, false);
                face(tip, ridge, base, right, red ? 5 : 7, std::min(15, shade + 2), false);
            }
        }
    }
};
} // namespace bay
