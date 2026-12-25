#pragma once
#include "view.hpp"

namespace bay {
// Model units are relative to an adult's half-length. The origin of a
// bottom dweller is on the sand, that of a jelly is at its bell rim.
struct ResidentMesh {
    using Scene = harbour3d::Scene;
    using Screen = Scene::Screen;
    using Corner = Scene::Corner;
    using Wire = Scene::Wire;
    static constexpr pxa::game::AtlasBinding skin{38};
    Scene &scene;
    P center; // camera coordinates
    float size, c, s, time;
    int fog;
    bool depth, detailed;
    using Node = harbour3d::MeshPass::Node;
    P local(float x, float y, float z) const {
        float across = size * (c * x - s * z), along = size * (s * x + c * z);
        return {center.x + across, center.y - size * y * scene.camera.cp - along * scene.camera.sp,
                center.z + along * scene.camera.cp - size * y * scene.camera.sp};
    }
    Node node(P p, float u, float v, int light) const {
        return {scene.screen(p, 0), {int16_t(u * 16), int16_t(v * 16), uint8_t(fog + light)}};
    }
    void face(Node &a, Node &b, Node &d, Node &e, bool cull = true, bool soft = false) const {
        harbour3d::MeshPass{scene, skin, depth}.face(a, b, d, e, cull, soft);
    }
    // Join two articulated points in camera space; the narrow cross section
    // stays at least a fraction of a sample thick even when seen end-on.
    void strand(P p, P q, float width, int pigment, float taper = .5f, bool soft = false) const {
        float dx = q.x - p.x, dy = q.y - p.y, len = dx * dx + dy * dy;
        if (len < 1.e-10f)
            return;
        float scale = std::max(width * size, .56f * p.z / scene.focal) / std::sqrt(len);
        float x = -dy * scale, y = dx * scale;
        int u = 8 + 16 * pigment;
        auto a = node({p.x + x, p.y + y, p.z}, u, 200, 12),
             b = node({q.x + x * taper, q.y + y * taper, q.z}, u, 200, 11),
             d = node({q.x - x * taper, q.y - y * taper, q.z}, u, 200, 9),
             e = node({p.x - x, p.y - y, p.z}, u, 200, 10);
        face(a, b, d, e, false, soft);
    }
    struct Section {
        float x, y, height, width, u;
    };
    template <size_t N> void hull(const Section (&shape)[N], int top, int bottom, float wag = 0) const {
        constexpr float py[] = {1, .5f, -.5f, -1, -.5f, .5f, 1},
                        pz[] = {0, -.866f, -.866f, 0, .866f, .866f, 0};
        constexpr float lowY[] = {1, 0, -1, 0, 1}, lowZ[] = {0, -1, 0, 1, 0};
        Node rings[2][7];
        const int sides = detailed ? 6 : 4;
        int row = 0;
        for (size_t i = 0; i < N; i++) {
            if (!detailed && N >= 7 && (i == 1 || i == N - 2))
                continue;
            auto &r = shape[i];
            float bend = wag * std::max(0.f, -r.x);
            auto *cur = rings[row & 1], *prev = rings[(row + 1) & 1];
            for (int j = 0; j < sides; ++j) {
                float y = detailed ? py[j] : lowY[j], z = detailed ? pz[j] : lowZ[j];
                auto pt = local(r.x, r.y + y * r.height, bend + z * r.width);
                int light = std::clamp(int(10.7f + 3.75f * y + 1.05f * z * c), 5, 15);
                cur[j] =
                    node(pt, .28f + 126.9f * r.u, top + .3f + (.5f - .5f * y) * (bottom - top - .65f), light);
            }
            cur[sides] = cur[0];
            if (row++)
                for (int j = 0; j < sides; ++j)
                    face(prev[j], cur[j], cur[j + 1], prev[j + 1]);
        }
    }
    void shrimp() const {
        float beat = std::sin(time * 3.2f), swish = .135f * beat;
        float near = c >= 0 ? -1.f : 1.f;
        auto legs = [&](float side) {
            for (int j = 0; j < (detailed ? 5 : 3); ++j) {
                float k = detailed ? float(j) : float(j * 2);
                float reach = .072f * std::sin(time * 6.2f + k * 2.f + side);
                float x = -.23f + .184f * k;
                auto hip = local(x, .315f, .092f * side);
                auto knee = local(x + (k - 2) * .089f + reach, .19f, .176f * side);
                auto toe = local(x + (k - 2) * .126f + reach * 1.7f,
                                 .014f + .036f * std::max(0.f, reach / .072f), .235f * side);
                if (detailed) {
                    strand(hip, knee, .019f, 0, .73f);
                    strand(knee, toe, .016f, 1);
                } else
                    strand(hip, toe, .017f, 0);
            }
        };
        if (detailed)
            legs(-near);
        // Paired uropods open around the tail joint as the abdomen flexes.
        for (float side : {-1.f, 1.f}) {
            float spread = .18f + .035f * beat;
            auto a = node(local(-1.10f, .285f + .05f * beat, .47f * side * spread + swish), .5f, 209, 12);
            auto b = node(local(-.69f, .42f, .7f * swish), 127, 209, 12);
            auto d = node(local(-.69f, .31f, .7f * swish), 127, 239, 8);
            auto e = node(local(-1.04f, .208f + .05f * beat, side * spread + swish), .5f, 239, 9);
            face(a, b, d, e, false, true);
        }
        constexpr Section shell[] = {{-.76f, .365f, .05f, .055f, 0},    {-.6f, .435f, .086f, .08f, .12f},
                                     {-.38f, .49f, .136f, .117f, .27f}, {-.16f, .49f, .169f, .155f, .415f},
                                     {.11f, .457f, .181f, .18f, .57f},  {.37f, .475f, .201f, .19f, .735f},
                                     {.63f, .51f, .125f, .135f, .88f},  {.80f, .567f, .018f, .023f, 1}};
        hull(shell, 0, 48, swish);
        legs(near);
        for (float side : {-1.f, 1.f}) {
            auto root = local(.68f, .537f, .05f * side);
            float curl = .11f * std::sin(time * 2.f + side);
            auto mid = local(.97f, .61f + curl, .17f * side);
            auto tip = local(1.31f, .52f + .28f * side + curl, .36f * side);
            if (detailed) {
                strand(root, mid, .012f, 1, .71f);
                strand(mid, tip, .009f, 1, .27f, true);
            } else
                strand(root, tip, .012f, 1, .3f, true);
            if (side != near && std::abs(c) > .4f)
                continue;
            auto eye = local(.66f, .59f, .135f * side);
            strand(eye, local(.717f, .59f, .135f * side), .039f, 3, 1.f);
            if (detailed)
                strand(local(.663f, .611f, .141f * side), local(.685f, .611f, .141f * side), .011f, 4, 1.f);
        }
    }
    void snail() const {
        constexpr Section foot[] = {{-.96f, .055f, .02f, .055f, 0},
                                    {-.55f, .127f, .125f, .41f, .27f},
                                    {.46f, .138f, .136f, .44f, .74f},
                                    {.85f, .144f, .087f, .21f, 1}};
        constexpr Section shell[] = {{-.87f, .51f, .09f, .105f, 0},     {-.72f, .61f, .325f, .376f, .082f},
                                     {-.46f, .72f, .495f, .555f, .25f}, {-.107f, .788f, .571f, .665f, .49f},
                                     {.217f, .746f, .53f, .607f, .70f}, {.519f, .597f, .403f, .433f, .90f},
                                     {.68f, .326f, .10f, .131f, 1}};
        hull(foot, 176, 192);
        hull(shell, 48, 112);
        for (float side : {-1.f, 1.f}) {
            float tip = .47f + .16f * side + .06f * std::sin(time * 1.62f + side);
            strand(local(.68f, .181f, side * .08f), local(1.09f, tip, side * .26f), .038f, 5);
        }
    }
    void jelly() const {
        float pulse = std::sin(time * 3.12f);
        int strands = detailed ? 5 : 3;
        for (int j = 0; j < strands; ++j) {
            float k = float(j) / (strands - 1) - .5f;
            auto a = local(k, .23f, k * .39f);
            for (int part = 1; part <= (detailed ? 3 : 2); ++part) {
                float f = part / (detailed ? 3.f : 2.f);
                auto b = local(k * .77f + .19f * f * std::sin(time * 2.26f + 4 * f + 5 * k),
                               .23f - f * (1.61f + .26f * std::cos(k * 9) + .12f * pulse),
                               k * .39f + .20f * f * std::cos(time * 2 + 5 * f));
                strand(a, b, .087f * (1.2f - f * .83f), j & 1 ? 7 : 6, .71f, true);
                a = b;
            }
        }
        // True radial bell with three rings and a contracting scalloped rim.
        constexpr float dx[] = {1, .7071f, 0, -.7071f, -1, -.7071f, 0, .7071f, 1};
        constexpr float dz[] = {0, .7071f, 1, .7071f, 0, -.7071f, -1, -.7071f, 0};
        constexpr float radius[] = {0, .65f, .94f, 1}, height[] = {1, .78f, .39f, 0};
        Node rings[2][9];
        int row = 0;
        for (int i = 0; i < 4; ++i) {
            if (!detailed && i == 2)
                continue;
            auto *cur = rings[row & 1], *prev = rings[(row + 1) & 1];
            ++row;
            for (int j = 0; j < 8; ++j) {
                float r = radius[i] * (1.f + .095f * pulse * radius[i]);
                float y = height[i] * (1.08f - .115f * pulse) + (i == 3 && j % 2 ? .082f : 0.f);
                cur[j] = node(local(dx[j] * r, y, dz[j] * r), 64 + dx[j] * radius[i] * 63.3f,
                              112.25f + 63.2f * (1 - height[i]), 14 - i);
            }
            cur[8] = cur[0];
            if (i)
                for (int j = 0; j < 8; ++j)
                    face(prev[j], prev[j + 1], cur[j + 1], cur[j], true, true);
        }
    }
    void draw(int kind) const {
        if (kind == 0)
            shrimp();
        else if (kind == 1)
            snail();
        else
            jelly();
    }
};
} // namespace bay
