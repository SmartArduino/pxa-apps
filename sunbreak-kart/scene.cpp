#include "scene.hpp"
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_ZLIB
#define STBI_SUPPORT_ZLIB
#define STBI_NO_FAILURE_STRINGS
#define STBI_NO_THREAD_LOCALS
// This translation unit decodes exclusively into caller-sized buffers.
#define STBI_MALLOC(bytes) nullptr
#define STBI_REALLOC(ptr, bytes) nullptr
#define STBI_FREE(ptr) ((void)0)
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#include "../common/sdl-games/vendor/stb/stb_image.h"
struct CoastSprite {
    int w, h;
    const uint16_t *colors;
    const uint8_t *pixels;
};
#include "kart_art.inc"
#include <algorithm>
#include <cstring>
#include <span>
namespace coast {
void expand_pixels(void *output, int bytes, const uint8_t *packed, int packed_bytes) {
    if (stbi_zlib_decode_noheader_buffer(static_cast<char *>(output), bytes,
                                        reinterpret_cast<const char *>(packed), packed_bytes) != bytes)
        std::memset(output, 0, bytes);
}
namespace {
uint16_t cover[cover_width * cover_height], panorama[640 * 180];
template <size_t N, size_t M>
void unpack(uint16_t (&out)[N], const uint8_t (&packed)[M], const uint16_t *palette) {
    // Use the upper half of the final buffer as scratch. Forward expansion
    // consumes each index before its storage can be overwritten by a texel.
    auto *indices = reinterpret_cast<uint8_t *>(out) + N;
    expand_pixels(indices, N, packed, M);
    for (size_t i = 0; i < N; ++i)
        out[i] = palette[indices[i]];
}
struct P {
    float x, y, z;
};
struct Vertex {
    float x, y, z, u, v;
};
struct Screen {
    float x, y, q, u, v;
};
constexpr int max_scene_pixels = 288 * 224;
constexpr int max_render_width = 480;
uint16_t depth[max_scene_pixels];
struct View {
    int w, h, detail, color_stride;
    float cx, cy;
    uint16_t *zbuf;
    uint16_t *pixels;
    P eye;
    V forward, side;
    float cp, sp, lens, horizontal_slope, top_slope, bottom_slope;
    Vertex camera(P p, float u, float v) const {
        V xz = {p.x - eye.x, p.z - eye.z};
        float f = dot(xz, forward), y = p.y - eye.y;
        return {dot(xz, side), y * cp + f * sp, f * cp - y * sp, u, v};
    }
    bool visible_camera(Vertex a, float radius, float far) const {
        return a.z > -radius && a.z < far + radius &&
               std::abs(a.x) < a.z * horizontal_slope + radius * (1.f + horizontal_slope) &&
               a.y <= a.z * top_slope + radius * (1.f + std::abs(top_slope)) &&
               a.y >= a.z * bottom_slope - radius * (1.f + std::abs(bottom_slope));
    }
    bool visible(P p, float radius, float far = 100) const {
        return visible_camera(camera(p, 0, 0), radius, far);
    }
} view;
constexpr uint16_t rgb(unsigned c) { return ((c >> 8) & 0xf800) | ((c >> 5) & 0x7e0) | ((c >> 3) & 31); }
uint16_t shade(unsigned c, float k) {
    auto ch = [&](int s) { return unsigned(std::min(255.f, float((c >> s) & 255) * k)); };
    return rgb((ch(16) << 16) | (ch(8) << 8) | ch(0));
}
P world(V v, float y) { return {v.x, y, v.z}; }
struct Paint {
    uint16_t color;
    const uint16_t *tile = nullptr;
};
#include "coverage.inc"
void span(int y, int x, int last, float q, float u, float v, float dq, float du, float dv, Paint m) {
    auto *z = view.zbuf + y * view.w + x, *col = view.pixels + y * view.color_stride + x;
    if (!m.tile) {
        for (; x < last; ++x, ++col, ++z, q += dq) {
            auto v = uint16_t(q);
            if (v >= *z) {
                *z = v;
                *col = m.color;
                supersede_edges(int(z - view.zbuf), v);
            }
        }
        return;
    }
    constexpr float inv_intervals[] = {0.f, 1.f, .5f, 1.f/3, .25f, .2f, 1.f/6, 1.f/7};
    while (x < last) {
        const int n = std::min(8, last - x), intervals = n - 1;
        const float reciprocal = 256.f / q;
        int tx = int(u * reciprocal), ty = int(v * reciprocal);
        int dx = 0, dy = 0;
        if (intervals) {
            // Keep both perspective-correct anchors within the covered span.
            const float end = 256.f / (q + dq * intervals);
            dx = int(((u + du * intervals) * end - tx) * inv_intervals[intervals]);
            dy = int(((v + dv * intervals) * end - ty) * inv_intervals[intervals]);
        }
        for (int j = 0; j < n; ++j, ++col, ++z, tx += dx, ty += dy, q += dq) {
            uint16_t zz = uint16_t(q);
            if (zz >= *z) {
                *z = zz;
                *col = m.tile[((ty >> 8) & 31) * 32 + ((tx >> 8) & 31)];
                supersede_edges(int(z - view.zbuf), zz);
            }
        }
        x += n;
        u += du * n;
        v += dv * n;
    }
}
void triangle(Screen a, Screen b, Screen c, Paint m) {
    if (a.y > b.y)
        std::swap(a, b);
    if (b.y > c.y)
        std::swap(b, c);
    if (a.y > b.y)
        std::swap(a, b);
    coverage_triangle(a, b, c, m);
}
constexpr float near_plane = .78f;
constexpr float depth_scale = 46000.f;
Screen projected(Vertex p) {
    float inv = 1 / p.z, q = depth_scale * inv;
    return {view.cx + p.x * inv * view.lens, view.cy - p.y * inv * view.lens, q, p.u * q, p.v * q};
}
unsigned screen_outside(Screen p) {
    return (p.x < 0 ? 1u : 0u) | (p.x >= view.w ? 2u : 0u) |
           (p.y < 0 ? 4u : 0u) | (p.y >= view.h ? 8u : 0u);
}
void clipped_face(const Vertex *v, int count, Paint m) {
    Screen poly[6];
    int n = 0;
    for (int i = 0; i < count; ++i) {
        auto &p = v[i ? i - 1 : count - 1], &e = v[i];
        if ((p.z >= near_plane) != (e.z >= near_plane)) {
            float t = (near_plane - p.z) / (e.z - p.z);
            poly[n++] = projected({p.x + (e.x - p.x) * t, p.y + (e.y - p.y) * t, near_plane, p.u + (e.u - p.u) * t,
                  p.v + (e.v - p.v) * t});
        }
        if (e.z >= near_plane)
            poly[n++] = projected(e);
    }
    for (int i = 2; i < n; ++i)
        triangle(poly[0], poly[i - 1], poly[i], m);
}
void face(P a, P b, P c, P d, Paint m, float u0 = 0, float u1 = 32, float v0 = 0, float v1 = 32) {
    const bool is_triangle = c.x == d.x && c.y == d.y && c.z == d.z;
    const int count = is_triangle ? 3 : 4;
    Vertex v[] = {view.camera(a, u0, v0), view.camera(b, u1, v0), view.camera(c, u1, v1),
                  view.camera(d, u0, v1)};
    unsigned in_front = unsigned(v[0].z >= near_plane) | (unsigned(v[1].z >= near_plane) << 1) |
                        (unsigned(v[2].z >= near_plane) << 2) | (unsigned(v[3].z >= near_plane) << 3);
    if (in_front == 15) {
        Screen poly[4];
        unsigned outside = 15;
        for (int i = 0; i < count; ++i) {
            poly[i] = projected(v[i]);
            outside &= screen_outside(poly[i]);
        }
        if (!outside) {
            triangle(poly[0], poly[1], poly[2], m);
            if (!is_triangle)
                triangle(poly[0], poly[2], poly[3], m);
        }
    } else if (in_front) {
        clipped_face(v, count, m);
    }
}
// These rings are shared by all static scenery and vehicle meshes.
struct Rings {
    V circle[120]{};
    constexpr Rings() {
        V v = {0, 1};
        constexpr float c = .998629535f, s = .052335956f; // Three degrees per sample.
        for (auto &point : circle) {
            point = v;
            v = {v.x * c + v.z * s, v.z * c - v.x * s};
        }
    }
};
constexpr Rings rings;
P difference(P a, P b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
P cross(P a, P b) { return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
float dot(P a, P b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
struct Model {
    P origin;
    V f, r;
    float lean = 0, pitch = 0;
    Model(P center, V heading) : origin(center), f(heading), r(right(heading)) {}
    Model turned_at(P pivot, float turn) const {
        Model result = *this;
        result.origin = pivot;
        if (turn != 0) {
            const float c = std::cos(turn), s = std::sin(turn);
            result.f = f * c + r * s;
            result.r = right(result.f);
            result.pitch = pitch * c + lean * s;
            result.lean = lean * c - pitch * s;
        }
        return result;
    }
    // Shared by the body panels and static scenery; keep one transform in the AOT image.
    [[gnu::noinline]] P p(float x, float y, float z) const {
        V v = r * (x - lean * y) + f * z;
        return {origin.x + v.x, origin.y + y + lean * x + pitch * z, origin.z + v.z};
    }
    void box(float x, float y, float z, float w, float h, float l, unsigned color) const {
        P b[4], t[4];
        for (int i = 0; i < 4; ++i) {
            float xx = x + (i == 1 || i == 2 ? w : -w) * .5f, zz = z + (i >= 2 ? l : -l) * .5f;
            b[i] = p(xx, y, zz);
            t[i] = p(xx, y + h, zz);
        }
        V to_eye = {view.eye.x - origin.x, view.eye.z - origin.z};
        float ex = dot(to_eye, r) - x, ez = dot(to_eye, f) - z;
        for (int i = 0; i < 4; ++i) {
            if ((i == 0 && ez > -l * .5f) || (i == 1 && ex < w * .5f) || (i == 2 && ez < l * .5f) ||
                (i == 3 && ex > -w * .5f))
                continue;
            int j = (i + 1) % 4;
            face(b[i], b[j], t[j], t[i], {shade(color, i == 1 ? .68f : i == 3 ? .90f : .78f)});
        }
        face(t[0], t[1], t[2], t[3], {rgb(color)});
    }
    // Connected elliptical rings for tapered bodywork, helmets and landscape props.
    void shell(float x, float z, float y0, float y1, float rx0, float rz0, float rx1, float rz1,
               unsigned color, int sides = 8, bool cap = false) const {
        P first{}, prevlo{}, prevhi{};
        for (int i = 0; i <= sides; ++i) {
            V point = rings.circle[(i % sides) * (120 / sides)];
            float s = point.x, c = point.z;
            P lo = p(x + s * rx0, y0, z + c * rz0), hi = p(x + s * rx1, y1, z + c * rz1);
            if (i) {
                float sun = .83f + .17f * (-s * .8f + c * .55f);
                if (dot(cross(difference(lo, prevlo), difference(prevhi, prevlo)),
                        difference(view.eye, prevlo)) >= 0.f)
                    face(prevlo, lo, hi, prevhi, {shade(color, sun)});
                if (cap && i > 1 && i < sides)
                    face(first, prevhi, hi, hi, {rgb(color)});
            } else
                first = hi;
            prevlo = lo;
            prevhi = hi;
        }
    }
};
void wheel(const Model &m, float x, float z, float steering, int tread_offset, bool distant = false) {
    const float radius = z < 0 ? .42f : .32f, half = z < 0 ? .23f : .18f;
    Model w = m.turned_at(m.p(x, radius, z), steering);
    const float side = x > 0 ? 1.f : -1.f;
    const V eye_xz{view.eye.x - w.origin.x, view.eye.z - w.origin.z};
    const float eye_y = view.eye.y - w.origin.y, eye_z = dot(eye_xz, w.f);
    const bool outside = side * (dot(eye_xz, w.r) + eye_y * w.lean) > half;
    const bool inside = side * (dot(eye_xz, w.r) + eye_y * w.lean) < -half;
    const P hub = w.p(side * (half + .04f), 0, 0), inner_hub = w.p(-side * half, 0, 0);
    P previous[3]{};
    V last{};
    const int sides = distant ? 6 : 10;
    for (int i = 0; i <= sides; ++i) {
        V point = rings.circle[(i % sides) * (120 / sides)];
        float s = point.x, c = point.z;
        P rim[3] = {w.p(-side * half, radius * c, radius * s), w.p(side * half, radius * c, radius * s),
                    outside && !distant ? w.p(side * (half + .02f), .54f * radius * c, .54f * radius * s) : P{}};
        if (i) {
            if ((last.x + s) * eye_z + (last.z + c) * eye_y > -radius)
                face(previous[0], previous[1], rim[1], rim[0], distant ? Paint{rgb(c > 0 ? 0x343943 : 0x242732)} : Paint{0, tire_rubber}, 0, 32,
                     (i - 1) * 4 + tread_offset, i * 4 + tread_offset);
            if (outside && distant) {
                face(previous[1], hub, rim[1], rim[1], {rgb(0x676668)});
            } else if (outside) {
                face(previous[1], previous[2], rim[2], rim[1], {shade(0x303542, .87f + .16f * c)});
                face(previous[2], hub, rim[2], rim[2], {shade(i % 2 ? 0xf2ba63 : 0x565963, .9f + .09f * c)});
            } else if (inside) {
                face(previous[0], inner_hub, rim[0], rim[0], {rgb(0x232632)});
            }
        }
        last = point;
        std::copy(rim, rim + 3, previous);
    }
}
constexpr unsigned paints[] = {0xffbc2d, 0xf15c4f, 0x50c0dd, 0xa88ae6};
constexpr unsigned helmet_colors[] = {0x138b91, 0xd45445, 0x4799c9, 0x906ab1};

#include "blender_scene.inc"

P normalized(P v) {
    float inv = 1.f / std::sqrt(std::max(1e-8f, dot(v, v)));
    return {v.x * inv, v.y * inv, v.z * inv};
}

struct DriverRing {
    float y, z, rx, rz;
};
// Wrap each panel once across its own side. This keeps the badge centered
// on the back and both eyes together on the front of the helmet opening.
void driver_band(const Model &m, DriverRing lo, DriverRing hi, Paint back, Paint front, float front_cos,
                 float v0, float v1) {
    P lower = m.p(0, lo.y, lo.z + lo.rz), upper = m.p(0, hi.y, hi.z + hi.rz);
    for (int j = 0; j < 12; ++j) {
        V a = rings.circle[j * 10], b = rings.circle[(j + 1) * 10 % 120];
        P next_lower = m.p(b.x * lo.rx, lo.y, lo.z + b.z * lo.rz);
        P next_upper = m.p(b.x * hi.rx, hi.y, hi.z + b.z * hi.rz);
        P normal = cross(difference(next_lower, lower), difference(upper, lower));
        if (dot(normal, difference(view.eye, lower)) > 0) {
            bool forward = (a.z + b.z) * .5f > front_cos;
            Paint surface = forward ? front : back;
            bool skin = surface.tile == pilot_face;
            float scale = forward ? (skin ? -17.8f : -15.f) : 15.f;
            face(lower, next_lower, next_upper, upper, surface, 15.5f + a.x * scale, 15.5f + b.x * scale,
                 skin ? 31.f : v0, skin ? 0.f : v1);
        }
        lower = next_lower;
        upper = next_upper;
    }
}

// A sleeve connects its two joint positions even as the torso and wheel
// move independently. Six softly lit facets suffice at this distance.
void sleeve(P a, P b, V rightward, float ra, float rb, unsigned color) {
    P axis = normalized(difference(b, a));
    P u = normalized(cross(axis, {rightward.x, 0, rightward.z}));
    P v = cross(axis, u);
    auto edge = [](P center, P n, float radius) {
        return P{center.x + n.x * radius, center.y + n.y * radius, center.z + n.z * radius};
    };
    P old_normal = v, lo = edge(a, v, ra), hi = edge(b, v, rb);
    for (int j = 1; j <= 6; ++j) {
        V p = rings.circle[(j % 6) * 20];
        P n = {u.x * p.x + v.x * p.z, u.y * p.x + v.y * p.z, u.z * p.x + v.z * p.z};
        P ln = edge(a, n, ra), hn = edge(b, n, rb);
        P mid = {n.x + old_normal.x, n.y + old_normal.y, n.z + old_normal.z};
        if (dot(mid, difference(view.eye, a)) > -.25f)
            face(lo, ln, hn, hi, {shade(color, .82f + .10f * mid.y - .045f * mid.x)});
        lo = ln;
        hi = hn;
        old_normal = n;
    }
}

void draw_driver(const Model &chassis, const Kart &k, int i, float seconds) {
    // The seat, steering column and boots are attached to the chassis. Only
    // the upper body pivots at the hips, with the head looking into the turn.
    draw_authored_mesh(chassis, baked::RiderBase, 0);
    Model torso = chassis;
    torso.origin = chassis.p(0, .525f, -.215f);
    torso.lean += k.rider_lean;
    if (!i)
        draw_authored_mesh(torso, baked::Scarf, seconds, 0, std::min(1.f, .18f + length(k.velocity) * .05f));
    const DriverRing waist{.055f, -.035f, .235f, .18f}, chest{.47f, .005f, .34f, .218f};
    const DriverRing shoulder{.58f, .014f, .375f, .224f}, collar{.65f, .02f, .174f, .145f};
    const Paint back{0, suit_back}, front{0, suit_front};
    driver_band(torso, waist, chest, back, front, 0, 31, 7);
    driver_band(torso, chest, shoulder, back, front, 0, 7, 0);
    driver_band(torso, shoulder, collar, {rgb(0xb34e3a)}, {rgb(0xde6a48)}, 0, 0, 0);
    torso.shell(0, .02f, .637f, .718f, .166f, .14f, .148f, .13f, 0x25384a, 8);

    // The center spoke and the handholds rotate in the same inclined plane.
    const float turn = k.steer * .57f, c = std::cos(turn), s = std::sin(turn);
    auto rim = [&](float x, float y) { return chassis.p(.288f * x, .864f + .192f * y, .35f + .106f * y); };
    for (int j = 0; j < 10; ++j) {
        V a = rings.circle[j * 12], b = rings.circle[(j + 1) * 12 % 120];
        face(rim(a.x, a.z), rim(b.x, b.z), rim(b.x * .77f, b.z * .77f), rim(a.x * .77f, a.z * .77f),
             {rgb(j == 0 || j == 9 ? 0xf6c15e : 0x243241)});
    }
    face(rim(-.84f * c, .84f * s), rim(.84f * c, -.84f * s), rim(.10f, -.17f), rim(-.10f, -.17f),
         {rgb(0x63717b)});
    for (float side : {-1.f, 1.f}) {
        P shoulder_joint = torso.p(side * .295f, .48f, .027f);
        P elbow = torso.p(side * .390f, .265f, .215f);
        P hand = rim(side * .89f * c + .42f * s, .42f * c - side * .89f * s);
        sleeve(shoulder_joint, elbow, torso.r, .14f, .104f, 0xe26341);
        sleeve(elbow, hand, torso.r, .108f, .075f, 0x283c57);
        Model glove = chassis;
        glove.origin = hand;
        glove.shell(0, 0, -.060f, .047f, .065f, .084f, .083f, .095f, 0xf4dfae, 6, true);
        glove.shell(0, 0, .046f, .074f, .082f, .095f, .056f, .065f, 0xf9b954, 6, true);
    }
    Model head = torso.turned_at(torso.p(0, .666f, .028f), k.steer * .17f);
    const DriverRing jaw{.025f, .012f, .196f, .203f}, cheek{.102f, .018f, .265f, .265f};
    const DriverRing brow{.374f, .010f, .325f, .300f}, rim_top{.425f, .006f, .325f, .287f};
    const DriverRing dome{.545f, -.006f, .248f, .239f}, crown{.60f, -.016f, .104f, .111f};
    const Paint helmet = i ? Paint{rgb(helmet_colors[i])} : Paint{0, pilot_helmet};
    driver_band(head, jaw, cheek, {rgb(0x193b46)}, {rgb(0x33454b)}, .5f, 0, 0);
    driver_band(head, cheek, brow, helmet, i ? Paint{rgb(0x204653)} : Paint{0, pilot_face}, .5f, 31, 11);
    driver_band(head, brow, rim_top, helmet, {rgb(0xffdea0)}, .5f, 11, 8);
    driver_band(head, rim_top, dome, helmet, helmet, 0, 8, 3);
    driver_band(head, dome, crown, helmet, helmet, 0, 3, 0);
    for (float side : {-1.f, 1.f}) {
        // The shell covers the ears and frames the cheeks on either side of the opening.
        face(head.p(side * .283f, .346f, .170f), head.p(side * .301f, .298f, .147f),
             head.p(side * .247f, .104f, .189f), head.p(side * .201f, .086f, .221f), {rgb(0xe9c492)});
        face(head.p(side * .302f, .35f, .133f), head.p(side * .326f, .325f, .103f),
             head.p(side * .311f, .269f, .109f), head.p(side * .295f, .278f, .145f), {rgb(0x3c5159)});
    }
    P apex = head.p(0, .608f, crown.z);
    P edge = head.p(0, crown.y, crown.z + crown.rz);
    for (int j = 1; j <= 12; ++j) {
        V v = rings.circle[(j % 12) * 10];
        P next = head.p(crown.rx * v.x, crown.y, crown.z + crown.rz * v.z);
        unsigned cap_color = i ? helmet_colors[i] : (std::abs(v.x) < .51f ? 0xf6e3b9 : 0x168e91);
        face(edge, next, apex, apex, {rgb(cap_color)});
        edge = next;
    }
}
void kart_body(const Model &m, const Kart &k, unsigned body) {
    draw_authored_mesh(m, baked::Kart, 0, body);
    const unsigned paint = car_specs[int(k.car)].paint;
    if (k.car != Car::sunbreak) {
        // The add-on bodywork fits around the shared cockpit and wheelbase.
        for (float side : {-1.f, 1.f}) {
            if (k.car == Car::tide) {
                face(m.p(side * .67f, .71f, -1.30f), m.p(side * .67f, .38f, -1.23f),
                     m.p(side * .67f, .41f, -.81f), m.p(side * .67f, .58f, -.97f), {rgb(paint)});
                m.box(side * .61f, .26f, .00f, .25f, .20f, .95f, paint);
            } else if (k.car == Car::canyon) {
                m.box(side * .45f, .31f, -1.18f, .54f, .18f, .30f, 0x303441);
                m.box(side * .44f, .43f, .91f, .24f, .14f, .28f, 0xffdd94);
            } else {
                m.box(side * .46f, .55f, -1.00f, .15f, .38f, .16f, 0x5c4b91);
                face(m.p(side * .36f, .38f, 1.46f), m.p(side * .65f, .32f, 1.12f),
                     m.p(side * .49f, .30f, .92f), m.p(side * .32f, .38f, 1.09f), {rgb(paint)});
            }
        }
        if (k.car == Car::gale)
            m.box(0, .88f, -1.05f, 1.49f, .084f, .30f, paint);
        if (k.car == Car::canyon)
            m.box(0, .22f, 1.32f, 1.22f, .18f, .24f, 0x9f4837);
    }
    for (float side : {-1.f, 1.f}) {
        wheel(m, side * .94f, -.72f, 0, int(k.wheel_phase));
        wheel(m, side * .83f, .78f, k.steer * .36f, int(k.wheel_phase));
    }
}

void kart(const Race &race, int i) {
    auto &k = race.k[i];
    const P origin = world(k.p, k.y);
    const auto centre = view.camera(origin, 0, 0);
    if (!view.visible_camera(centre, 2.6f, 67.f))
        return;
    Model m(origin, direction(k.yaw));
    const auto &node = race.course.nodes[k.section];
    const auto &next = race.course.nodes[(k.section + 1) % sections];
    const V road_gradient = (next.p - node.p) * ((next.y - node.y) / (node.len * node.len));
    m.pitch = dot(road_gradient, m.f);
    m.lean = dot(road_gradient, m.r);
    Model shadow(world(k.p, k.surface_y), m.f);
    shadow.pitch = m.pitch + k.ramp_grade * dot(m.f, V{-node.side.z, node.side.x});
    shadow.lean = m.lean + k.ramp_grade * dot(m.r, V{-node.side.z, node.side.x});
    if (k.airborne) {
        m.pitch = std::clamp(k.vy * .085f, -.43f, .43f);
        if (k.trick_pose > 0) {
            const float pose = std::sin(pi * k.trick_pose / .42f);
            m = m.turned_at(m.origin, pose * .72f);
            m.lean -= pose * .48f;
        }
    } else {
        m.pitch = shadow.pitch;
        m.lean = shadow.lean;
    }
    P corners[] = {shadow.p(-.99f, .028f, -1.1f), shadow.p(.99f, .028f, -1.1f),
                   shadow.p(.92f, .028f, 1.15f), shadow.p(-.92f, .028f, 1.15f)};
    face(corners[0], corners[1], corners[2], corners[3], {rgb(0x393242)});
    unsigned body = paints[i];
    float distance = centre.z;
    if (k.boost > 0 || k.drift > .32f) {
        float tail = k.boost > 0 ? 1.05f + .18f * (int(race.time * 18) & 1) : .42f;
        for (float x : {-.72f, .72f})
            face(m.p(x - .16f, .30f, -.97f), m.p(x + .16f, .30f, -.97f), m.p(x, .11f, -1.24f - tail),
                 m.p(x, .11f, -1.24f - tail), {rgb(k.boost > 0 ? 0xffa726 : 0x72efff)});
    }
    if (k.shield > 0) {
        for (int j = 0; j < 12; ++j) {
            V a = rings.circle[j * 10], b = rings.circle[(j * 10 + 7) % 120];
            face(m.p(a.x * 1.42f, .65f, a.z * 1.56f), m.p(b.x * 1.42f, .65f, b.z * 1.56f),
                 m.p(b.x * 1.4f, .78f, b.z * 1.53f), m.p(a.x * 1.4f, .78f, a.z * 1.53f),
                 {rgb(j % 2 ? 0x77f5d3 : 0xb1fafa)});
        }
    }
    if (i > 0 && distance > (view.detail ? 6.f : 24.f)) {
        // Keep the same open-wheel outline at racing distance. A sloping nose
        // and an overhanging wing identify the front and rear from either camera.
        m.shell(0, -.05f, .21f, .30f, .69f, 1.05f, .73f, 1.02f, 0x253949, 8, true);
        face(m.p(-.31f, .38f, 1.46f), m.p(.31f, .38f, 1.46f), m.p(.45f, .59f, .824f),
             m.p(-.45f, .59f, .824f), {rgb(body)});
        face(m.p(-.09f, .39f, 1.45f), m.p(.09f, .39f, 1.45f), m.p(.12f, .60f, .824f),
             m.p(-.12f, .60f, .824f), {rgb(0xffdd94)});
        m.box(0, .60f, -.93f, 1.57f, .12f, .34f, body);
        m.box(0, .26f, -.92f, .79f, .21f, .29f, 0x534951);
        // The seat back and its raised lip stay fixed to the chassis at distance.
        face(m.p(-.34f,.50f,-.38f), m.p(.34f,.50f,-.38f), m.p(.38f,1.04f,-.49f),
             m.p(-.38f,1.04f,-.49f), {rgb(0x245558)});
        face(m.p(-.38f,1.04f,-.49f), m.p(.38f,1.04f,-.49f), m.p(.38f,1.07f,-.44f),
             m.p(-.38f,1.07f,-.44f), {rgb(0xe8b754)});
        Model pilot = m;
        pilot.origin = m.p(0, .525f, -.215f);
        pilot.lean += k.rider_lean;
        pilot.shell(0, .025f, .04f, .58f, .24f, .19f, .35f, .23f, 0x31475a, 6);
        pilot.shell(0, .07f, .48f, .65f, .38f, .22f, .16f, .14f, body, 6);
        constexpr float z = .10f;
        pilot.shell(0, z, .67f, .98f, .24f, .23f, .32f, .30f, helmet_colors[i], 8);
        pilot.shell(0, z, .98f, 1.20f, .32f, .30f, .16f, .16f, helmet_colors[i], 8, true);
        face(pilot.p(-.08f, .70f, -.156f), pilot.p(.08f, .70f, -.156f),
             pilot.p(.08f, .98f, -.205f), pilot.p(-.08f, .98f, -.205f), {rgb(0xffe6ac)});
        face(pilot.p(-.08f, .98f, -.205f), pilot.p(.08f, .98f, -.205f),
             pilot.p(.06f, 1.20f, -.067f), pilot.p(-.06f, 1.20f, -.067f), {rgb(0xffe6ac)});
        face(pilot.p(-.22f, .81f, .36f), pilot.p(.22f, .81f, .36f),
             pilot.p(.25f, .95f, .39f), pilot.p(-.25f, .95f, .39f), {rgb(0x223b48)});
        for (float side : {-1.f, 1.f}) {
            m.box(side * .64f, .30f, -.11f, .37f, .23f, 1.24f, body);
            float x = side * .51f;
            face(m.p(x - .11f, .61f, -1.11f), m.p(x + .11f, .61f, -1.11f),
                 m.p(x + .11f, .70f, -1.11f), m.p(x - .11f, .70f, -1.11f), {rgb(0xf25c49)});
            wheel(m, side * .94f, -.72f, 0, 0, true);
            wheel(m, side * .83f, .78f, 0, 0, true);
        }
        return;
    }
    kart_body(m, k, i ? body : k.car == Car::sunbreak ? 0 : car_specs[int(k.car)].paint);
    draw_driver(m, k, i, race.time);
}
void prop(P foot, const CoastSprite &sprite, float height, bool mirror = false) {
    // Camera-facing textured cutouts preserve the silhouette at a few pixels
    // wide. Depth is interpolated per scanline so the road and karts occlude it.
    auto base = view.camera(foot, 0, 0);
    if (!view.visible_camera(base, height, 85))
        return;
    foot.y += height;
    auto top = view.camera(foot, 0, 0);
    if (std::min(base.z, top.z) < 1.2f)
        return;
    float by = view.cy - base.y * view.lens / base.z, ty = view.cy - top.y * view.lens / top.z;
    if (by <= ty + 1)
        return;
    float x0 = view.cx + base.x * view.lens / base.z, x1 = view.cx + top.x * view.lens / top.z;
    float hw = height * float(sprite.w) / sprite.h * view.lens * .5f;
    struct SpriteRow {
        const uint8_t *texels = nullptr;
        int u = 0, step = 0;
    };
    for (int y = std::max(0, int(std::floor(ty))); y < std::min(view.h, int(std::ceil(by))); ++y) {
        SpriteRow rows[2];
        int left = view.w, end = 0;
        for (int j = 0; j < 2; ++j) {
            float py = y + (j ? .75f : .25f);
            if (py < ty || py >= by)
                continue;
            float t = (py - ty) / (by - ty), q = (1 - t) / top.z + t / base.z;
            float half = hw * q, mid = x1 + (x0 - x1) * t;
            left = std::min(left, std::max(0, int(std::floor(mid - half))));
            end = std::max(end, std::min(view.w, int(std::ceil(mid + half))));
            rows[j].step = int(65536 * sprite.w / (2 * half));
            rows[j].u = int((.25f - mid + half) * rows[j].step);
            rows[j].texels = sprite.pixels + std::min(sprite.h - 1, int(t * sprite.h)) * sprite.w;
        }
        const float t = std::clamp((y + .5f - ty) / (by - ty), 0.f, 1.f);
        const uint16_t z = uint16_t(depth_scale * ((1 - t) / top.z + t / base.z));
        for (auto &r : rows)
            r.u += left * r.step;
        const unsigned all = coverage_samples == 4 ? 15 : 9;
        for (int x = left; x < end; ++x, rows[0].u += rows[0].step, rows[1].u += rows[1].step) {
            int pos = y * view.w + x;
            if (z < view.zbuf[pos])
                continue;
            unsigned covered = 0;
            uint8_t texel[4];
            for (unsigned bits = all; bits; bits &= bits - 1) {
                int lane = __builtin_ctz(bits);
                const auto &row = rows[lane / 2];
                int sx = (row.u + (lane & 1) * (row.step / 2)) >> 16;
                if (!row.texels || unsigned(sx) >= unsigned(sprite.w))
                    continue;
                texel[lane] = row.texels[mirror ? sprite.w - 1 - sx : sx];
                if (texel[lane])
                    covered |= 1u << lane;
            }
            if (covered == all) {
                view.zbuf[pos] = z;
                view.pixels[y * view.color_stride + x] = sprite.colors[texel[0]];
                supersede_edges(pos, z);
            } else if (covered) {
                EdgePixel *edge = acquire_edge(pos);
                if (!edge)
                    return;
                for (; covered; covered &= covered - 1) {
                    int lane = __builtin_ctz(covered);
                    if (z >= edge->z[lane]) {
                        edge->z[lane] = z;
                        edge->color[lane] = sprite.colors[texel[lane]];
                    }
                }
            }
        }
    }
}
void tree(const TrackTree &tree) {
    prop(world(tree.p, tree.y), tree.seed % 3 ? palm : cypress, tree.height, (tree.seed & 1) != 0);
}
void sea_arch(P p, V heading) {
    if (!view.visible(p, 12, 90))
        return;
    Model m(p, heading);
    for (float s : {-1.f, 1.f}) {
        m.shell(s * 4.1f, 0, 0, 5.2f, 2.95f, 3.5f, 2.25f, 2.5f, 0xba7552, 6, true);
        m.shell(s * 3.5f, 0, 5.2f, 7.2f, 2.8f, 2.65f, 2.7f, 2.15f, 0xe0a071, 6, true);
    }
    m.shell(0, 0, 6.8f, 8.8f, 5.2f, 2.15f, 4.4f, 1.63f, 0xe9af78, 8, true);
    m.shell(1, 0, 8.8f, 9.15f, 2.8f, 1.32f, 2.4f, 1.13f, 0x8aa357, 6, true);
}
void tire_tracks(const Race &race) {
    auto edge = [](const TireMark &mark, float offset) {
        return world(mark.axle + mark.across * offset, mark.y + mark.cross_slope * offset);
    };
    int index = (race.next_mark + Race::max_marks - race.mark_count) % Race::max_marks;
    for (int j = 1; j < race.mark_count; ++j) {
        const auto &a = race.marks[index];
        index = (index + 1) % Race::max_marks;
        const auto &b = race.marks[index];
        float age = race.time - b.time;
        if (!b.joined || age > 5.f || !view.visible(world(b.axle, b.y), 2.f, 27.f))
            continue;
        const Paint rubber{rgb(age < 2.f ? 0x32303a : age < 4.f ? 0x3c3a45 : 0x45434e)};
        for (float x : {-.94f, .94f})
            face(edge(a, x - .13f), edge(a, x + .13f), edge(b, x + .13f), edge(b, x - .13f), rubber);
    }
}
void course_items(const Race &race) {
    for (const Ramp &ramp : race.ramps) {
        const auto lip = race.course.at(ramp.s);
        if (!view.visible(world(lip.center + lip.normal * ramp.lane, lip.height), 8.f, 58.f))
            continue;
        const auto edge = [&](float s, float x, float y) {
            const auto c = race.course.at(ramp.s + s);
            return world(c.center + c.normal * (ramp.lane + x), c.height + y);
        };
        const auto top = [&](float s, float x, float extra = 0.f) {
            return edge(s, x, Ramp::rise * (1 + s / Ramp::approach) + .025f + extra);
        };
        constexpr float w = Ramp::half_width;
        for (int j = 0; j < 3; ++j) {
            const float a = -Ramp::approach + 2.f * j, b = a + 2.f;
            face(top(a, -w), top(a, w), top(b, w), top(b, -w), {rgb(0x246e78)});
            for (float side : {-1.f, 1.f}) {
                const float x = side * w;
                face(edge(a, x, 0), edge(b, x, 0), top(b, x), top(a, x), {rgb(0x235061)});
                face(top(a, x, .013f), top(a, x - side * .12f, .013f),
                     top(b, x - side * .12f, .013f), top(b, x, .013f), {rgb(0xffcb5c)});
            }
            const P tip = top(b - .25f, 0, .023f);
            face(top(a + .56f, -.73f, .023f), top(a + .56f, .73f, .023f), tip, tip, {rgb(0xffdf89)});
        }
        face(edge(0, -w, 0), edge(0, w, 0), top(0, w), top(0, -w), {rgb(0x194955)});
    }
    const V spin = rings.circle[int(race.time * 32) % 120];
    if (race.entrants > 1) for (const auto &b : race.pickups) {
        if (b.cooldown > 0 || !view.visible(world(b.p, b.y + 1), 2, 45))
            continue;
        Model m(world(b.p, b.y + .83f + .14f * spin.x), spin);
        for (int j = 0; j < 4; ++j) {
            V a = rings.circle[j * 30], c = rings.circle[((j + 1) * 30) % 120];
            P left = m.p(.87f * a.x, 0, .87f * a.z), r = m.p(.87f * c.x, 0, .87f * c.z);
            P top = m.p(0, .87f, 0), bottom = m.p(0, -.70f, 0);
            face(left, r, top, top, {rgb(j % 2 ? 0xffdf66 : 0xffaf3c)});
            face(r, left, bottom, bottom, {rgb(j % 2 ? 0x24b8bd : 0x93f9dc)});
        }
    }
    for (const auto &coin : race.coins) {
        if (coin.cooldown > 0 || !view.visible(world(coin.p, coin.y + .65f), 1, 32)) continue;
        Model model(world(coin.p, coin.y + .65f + spin.x * .09f), spin);
        for (int side = 0; side < 8; ++side) {
            const V a = rings.circle[side * 15], b = rings.circle[((side + 1) * 15) % 120];
            face(model.p(a.x * .47f, a.z * .50f, 0), model.p(b.x * .47f, b.z * .50f, 0),
                 model.p(0, 0, 0), model.p(0, 0, 0), {rgb(side % 2 ? 0xffdb71 : 0xf3a92c)});
        }
    }
    for (const auto &pad : race.pads) {
        if (!view.visible(world(pad.p, pad.y), 2, 44)) continue;
        const Model model(world(pad.p, pad.y + .085f), pad.forward);
        face(model.p(-1.05f, 0, -1.35f), model.p(1.05f, 0, -1.35f),
             model.p(1.05f, 0, 1.35f), model.p(-1.05f, 0, 1.35f), {rgb(0x168a94)});
        for (float z : {-.74f, -.06f, .62f}) {
            const P tip = model.p(0, .014f, z + .47f);
            face(model.p(-.71f, .014f, z - .04f), model.p(.71f, .014f, z - .04f),
                 tip, tip, {rgb(0xffdc71)});
        }
    }
    for (const auto &o : race.objects) {
        if (o.type == Item::none || !view.visible(world(o.p, o.y), 1.8f, 45))
            continue;
        const auto &n = race.course.at(o.s);
        Model m(world(o.p, o.y), {-n.normal.z, n.normal.x});
        if (o.type == Item::buoy) {
            m.shell(0, 0, .24f, .59f, .25f, .53f, .36f, .74f, 0xe85a47, 6, true);
            m.box(0, .59f, 0, .50f, .12f, .26f, 0xffedc3);
            m.box(0, .22f, -.51f, .85f, .12f, .35f, 0x31ccbe);
        } else {
            for (int j = 0; j < 8; ++j) {
                V a = rings.circle[j * 15], b = rings.circle[((j + 1) * 15) % 120];
                face(m.p(a.x * .80f, .2f, a.z * .80f), m.p(b.x * .80f, .2f, b.z * .80f),
                     m.p(b.x * .34f, .27f, b.z * .34f), m.p(a.x * .34f, .27f, a.z * .34f),
                     {rgb(j % 2 ? 0xffe8ae : 0xff713b)});
            }
        }
    }
}
P course_point(const Node &n, float lateral, float height) {
    return world(n.p + n.side * lateral, n.y + height);
}

void landmarks(const Course &course, int i) {
    const Node &a = course.nodes[i];
    if (i == 0) {
        Model m(world(a.p, a.y), {-a.side.z, a.side.x});
        for (float s : {-1.f, 1.f})
            m.box(s * 8.12f, 0, 0, .42f, 6.15f, .47f, 0xbb824b);
        m.box(0, 5.93f, 0, 16.5f, .3f, .48f, 0xebac51);
        face(m.p(-8.1f, 5.01f, 0), m.p(8.1f, 5.01f, 0), m.p(8.1f, 5.93f, 0), m.p(-8.1f, 5.93f, 0),
             {0, finish_checks}, 0, 256, 0, 32);
        m.pitch = (course.nodes[1].y - a.y) / a.len;
        face(m.p(-pavement, .035f, 0), m.p(pavement, .035f, 0), m.p(pavement, .035f, .80f),
             m.p(-pavement, .035f, .80f), {0, finish_checks}, 0, 256, 0, 32);
    }
    if (course.id == 1 && (i == 10 || i == 87)) {
        auto rock = course_point(a, -19.f, 0);
        rock.y = -4.9f;
        sea_arch(rock, {-a.side.z, a.side.x});
    }
    if (i % 36 == 4 && view.visible(course_point(a, 0, 3.4f), 8, 42)) {
        Model m(world(a.p, a.y), {-a.side.z, a.side.x});
        for (float side : {-1.f, 1.f})
            m.box(side * 7.92f, 0, 0, .14f, 4.9f, .14f, 0x95564a);
        for (int j = 0; j < 10; ++j) {
            float x = -6.8f + j * 1.36f, y = 4.1f + .8f * std::abs(x + .68f) / 6.8f;
            auto tip = m.p(x + .68f, y - .67f, .13f);
            constexpr unsigned colors[] = {0xfd9e35, 0x24a8ac, 0xf9ddab, 0xeb6354};
            face(m.p(x, y, 0), m.p(x + 1.36f, y, 0), tip, tip, {rgb(colors[j % 4])});
        }
    }
    if (course.roadside[i] & 1)
        prop(course_point(a, 10.9f, 0), kiosk, 3.9f);
    if (course.roadside[i] & 2)
        prop(course_point(a, -8.9f, 0), parasol, 2.9f);
    if (i % 16 == 7) {
        Model m(course_point(a, 8.35, 0), {-a.side.z, a.side.x});
        m.box(0, 0, 0, .22f, 1.6f, .23f, 0x86574b);
        m.box(0, 1.2, 0, 1.95f, 1.12f, .14f, 0x20445a);
        float s = dot(course.nodes[(i + 4) % sections].p - a.p, a.side) > 0 ? 1.f : -1.f;
        for (float x : {-.48f, .30f}) {
            face(m.p(x - .26f * s, 1.30f, -.08f), m.p(x + .06f * s, 1.30f, -.08f),
                 m.p(x + .40f * s, 1.76f, -.08f), m.p(x + .08f * s, 1.76f, -.08f), {rgb(0xffc74e)});
            face(m.p(x + .08f * s, 1.76f, -.08f), m.p(x + .4f * s, 1.76f, -.08f),
                 m.p(x + .06f * s, 2.20f, -.08f), m.p(x - .26f * s, 2.20f, -.08f), {rgb(0xffc74e)});
        }
    }
}

void circuit(const Course &course) {
    const float curb_scale = 32.f * std::round(course.meters / 4.f) / course.meters;
    const bool canyon = course.id == 2, ridge = course.id == 3;
    const float pair_distance = view.detail == 0 ? 51.f : view.detail == 1 ? 31.f : 23.f;
    int next_surface_node = 0;
    for (int i = 0; i < sections; ++i) {
        const auto &a = course.nodes[i];
        const auto center = view.camera(world(a.p, a.y), 0, 0);
        const float distance = center.z;
        const float far = view.detail == 2 ? 70.f : 94.f;
        const bool visible = view.visible_camera(center, 20, far);
        if (visible)
            landmarks(course, i);
        if (i < next_surface_node)
            continue;
        // Align simplified strips so their shared endpoints stay connected.
        int stride = 1;
        if (view.detail == 2 && i % 4 == 0 && distance > 42.f)
            stride = 4;
        else if (i % 2 == 0 && distance > pair_distance)
            stride = 2;
        next_surface_node = i + stride;
        if (!visible && (stride < 4 || !view.visible_camera(center, 27, far)))
            continue;
        auto &b = course.nodes[(i + stride) % sections];
        const float end_s = b.s > a.s ? b.s : course.meters;
        auto strip = [&](float l, float r, float rise, Paint mat, float scale) {
            face(course_point(a, l, rise), course_point(a, r, rise), course_point(b, r, rise), course_point(b, l, rise), mat, l * scale, r * scale,
                 a.s * scale,
                 end_s * scale);
        };
        const Paint road = distance > 48.f ? Paint{rgb(0x646371)}
                         : Paint{0, distance > 12.f ? asphalt_far : asphalt};
        strip(-pavement, pavement, 0, road, 7.f);
        if (stride < 4 && (i / 2) % 2 == 0)
            strip(-.07f, .07f, .014f, {rgb(canyon ? 0xffd578 : ridge ? 0xd5ece4 : 0xebcfaa)}, 1);
        for (int sign : {-1, 1}) {
            float s = float(sign), coast = s < 0 ? 9.2f : 16.f;
            // UVs are anchored in circuit metres, independent of mesh detail.
            const float inner = s * pavement, outer = s * (pavement + .46f);
            face(course_point(a, inner, .036f), course_point(a, outer, .036f),
                 course_point(b, outer, .036f), course_point(b, inner, .036f),
                 distance < 34.f ? Paint{0, curb_blocks} : Paint{rgb(0xdeac88)},
                 0, 31, a.s * curb_scale, end_s * curb_scale);
            const Paint verge = canyon ? Paint{rgb(0xb1714d)}
                : distance > 32.f ? Paint{rgb(0x748348)} : Paint{0, distance > 12.f ? grass_far : grass};
            strip(s * (pavement + .46f), s * coast, 0, verge, 6.5f);
            if (canyon) {
                for (int band = 0; band < 3; ++band) {
                    const float top = band * (13.f / 3), bottom = (band + 1) * (13.f / 3);
                    constexpr unsigned shades[] = {0xb06546, 0xd69060, 0x8f5140};
                    face(course_point(a, s * (coast + top / 7), -top),
                         course_point(b, s * (coast + top / 7), -top),
                         course_point(b, s * (coast + bottom / 7), -bottom),
                         course_point(a, s * (coast + bottom / 7), -bottom),
                         {rgb(shades[band])});
                }
            } else {
                face(course_point(a, s * coast, 0), course_point(b, s * coast, 0),
                     course_point(b, s * (coast + 2), -13), course_point(a, s * (coast + 2), -13),
                     distance > 34.f ? Paint{rgb(0xa98767)} : Paint{0, distance > 14.f ? rock_far : rock},
                     a.s * 2.8f, end_s * 2.8f, 0, 32);
            }
            float w = s * wall;
            // A continuous solid parapet matches the two-sided chassis barrier.
            face(course_point(a, w, -.04f), course_point(b, w, -.04f), course_point(b, w, .53f), course_point(a, w, .53f),
                 {rgb(ridge ? 0x8b9c9c : canyon ? 0xb2795c : i % 4 ? 0xc7a789 : 0xb69583)});
            strip(w, w + s * .28f, .53f, {rgb(ridge ? 0xd9ebe4 : 0xf6d6ab)}, 1);
            if (i % 3 == 0 && distance < pair_distance) {
                Model m(course_point(a, w + s * .14f, .45f), {-a.side.z, a.side.x});
                m.box(0, 0, 0, .47f, .43f, .47f, 0xf5d3a4);
            }
        }
    }
}
} // namespace
void load_art() {
    ::load_bank();
    baked::load_meshes();
    unpack(cover, cover_packed, cover_palette);
    unpack(panorama, panorama_packed, panorama_palette);
}
const uint16_t *cover_pixels() { return cover; }
static void setup_camera(const Race &race, Camera mode, float yaw, float tilt, RenderSize size, int detail) {
    view.detail = detail;
    view.zbuf = depth;
    view.color_stride = size.w;
    view.cx = size.w * .5f;
    view.cy = size.h * .5f;
    view.w = size.w;
    view.h = size.h;
    const auto &k = race.k[0];
    bool high = mode == Camera::high, back = mode == Camera::reverse;
    view.forward = direction(yaw + (back ? pi : 0));
    view.side = right(view.forward);
    V eye = k.p - view.forward * (high ? 6.8f : 3.48f);
    auto track = race.course.project(eye, k.section);
    if (std::abs(track.lateral) > wall - .65f) {
        eye = eye + track.normal * (std::clamp(track.lateral, -wall + .65f, wall - .65f) - track.lateral);
        view.forward = unit(k.p + view.forward * 1.4f - eye);
        view.side = right(view.forward);
    }
    view.eye = world(eye, k.y + (high ? 4.1f : 2.10f));
    float pitch = (high ? .305f : .185f) + tilt;
    view.cp = std::cos(pitch);
    view.sp = std::sin(pitch);
    view.lens = 164.f * std::min(view.h / 224.f, view.w / 288.f);
    view.horizontal_slope = .5f * view.w / view.lens;
}
static void draw_world_geometry(const Race &race) {
    // Establish depth for nearby geometry before shading the road and verge.
    for (int i = 0; i < race.entrants; ++i)
        kart(race, i);
    course_items(race);
    for (int i = 0; i < race.course.tree_count; ++i) tree(race.course.trees[i]);
    draw_placements(baked::course_placements[race.course.id], race.time);
    tire_tracks(race);
    circuit(race.course);
}
#include "race_surface.inc"

} // namespace coast
