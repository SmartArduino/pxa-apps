#include "../shoal.hpp"
#include <cstdio>
#include <cstring>
#include <cmath>

using namespace bay;

static bool check_shoal(const Shoal &s) {
    if (s.count < 0 || s.count > 24 || s.crumbs < 0 || s.crumbs > 40)
        return false;
    for (int i = 0; i < s.count; ++i) {
        const Fish &f = s.fish[i];
        if (!std::isfinite(f.x) || !std::isfinite(f.y) || !std::isfinite(f.z) || !std::isfinite(f.vx) ||
            !std::isfinite(f.vy) || !std::isfinite(f.vz) || !std::isfinite(f.phase) || !std::isfinite(f.hd))
            return false;
        if (f.x < Shoal::XMIN - 1e-4f || f.x > Shoal::XMAX + 1e-4f || f.y < Shoal::YMIN - 1e-4f ||
            f.y > Shoal::YMAX + 1e-4f || f.z < Shoal::ZMIN - 1e-4f || f.z > Shoal::ZMAX + 1e-4f)
            return false;
        if (f.kind < 0 || f.kind > 4)
            return false;
    }
    for (int k = 0; k < s.crumbs; ++k) {
        const Flake &f = s.food[k];
        if (!std::isfinite(f.x) || !std::isfinite(f.y) || !std::isfinite(f.z))
            return false;
        if (f.y < 0.0f || f.y > 5.31f)
            return false;
    }
    return true;
}

int main() {
    int fails = 0;
    // Heading outwards just before crossing the centre plane must not trap
    // a tetra against either short wall.
    for (float side : {-1.f, 1.f}) {
        Shoal turn{};
        turn.add(1, side * 4.42f, 2.3f, .05f);
        auto &fish = turn.fish[0];
        fish.hd = side > 0 ? 0 : Shoal::PI;
        fish.vx = side * Shoal::CRUISE[1];
        fish.vz = 0;
        bool crossed = false;
        for (int frame = 0; frame < 180; ++frame) {
            turn.step(1.f / 30);
            crossed |= fish.z < 0;
        }
        if (!crossed || fish.x * side > 3.8f) {
            std::printf("FAIL turn x=%.2f z=%.2f\n", fish.x, fish.z);
            ++fails;
        }
    }
    Shoal s{};
    if (s.count != 0 || s.crumbs != 0 || s.eaten != 0) {
        std::puts("FAIL default init");
        ++fails;
    }
    if (s.add(5, 0, 2, 0) || s.add(-1, 0, 2, 0)) {
        std::puts("FAIL invalid add");
        ++fails;
    }
    for (int i = 0; i < 24; ++i) {
        if (!s.add(i % 4, -4.0f + (i % 8), 0.8f + (i % 5) * 0.8f, -1.2f + (i % 7) * 0.4f)) {
            std::puts("FAIL add");
            ++fails;
            break;
        }
    }
    if (s.add(0, 0, 2, 0)) {
        std::puts("FAIL capacity");
        ++fails;
    }

    int fed = s.feed(0.0f, 0.0f);
    if (fed < 4 || fed > 8 || s.crumbs != fed) {
        std::puts("FAIL feed");
        ++fails;
    }
    int totalFed = fed;
    for (int i = 0; i < 20; ++i)
        totalFed += s.feed((i % 5 - 2) * 1.3f, (i % 3 - 1) * 0.6f);
    if (s.crumbs > 40) {
        std::puts("FAIL capacity food");
        ++fails;
    }

    double maxV = 0.0;
    int steps = 30 * 120;
    for (int n = 0; n < steps; ++n) {
        if (n % 900 == 0)
            totalFed += s.feed(0.0f, 0.0f);
        s.step(1.0f / 30.0f);
        if (!check_shoal(s)) {
            std::printf("FAIL bounds at step %d\n", n);
            ++fails;
            break;
        }
        for (int i = 0; i < s.count; ++i) {
            double v = std::sqrt(s.fish[i].vx * s.fish[i].vx + s.fish[i].vy * s.fish[i].vy +
                                 s.fish[i].vz * s.fish[i].vz);
            if (v > maxV)
                maxV = v;
        }
    }
    if (s.eaten <= 0) {
        std::puts("FAIL no food eaten");
        ++fails;
    }
    std::printf("eaten=%d crumbs=%d fed=%d maxV=%.3f\n", s.eaten, s.crumbs, totalFed, maxV);

    // Let remaining crumbs expire.
    for (int n = 0; n < 30 * 25; ++n)
        s.step(1.0f / 30.0f);
    if (s.crumbs != 0) {
        std::printf("FAIL leftovers crumbs=%d\n", s.crumbs);
        ++fails;
    }
    if (!check_shoal(s)) {
        std::puts("FAIL final bounds");
        ++fails;
    }

    // Determinism + binary persistence.
    Shoal a{}, b{};
    for (int i = 0; i < 16; ++i) {
        a.add(i % 4, -3 + i % 6, 1.5f + i % 4, -1 + i % 3);
        b.add(i % 4, -3 + i % 6, 1.5f + i % 4, -1 + i % 3);
    }
    a.feed(0.5f, 0.0f);
    b.feed(0.5f, 0.0f);
    for (int n = 0; n < 300; ++n) {
        a.step(1.0f / 30.0f);
        b.step(1.0f / 30.0f);
    }
    Shoal c{};
    std::memcpy(&c, &a, sizeof(Shoal));
    if (std::memcmp(&a, &b, sizeof(Shoal)) != 0) {
        std::puts("FAIL determinism");
        ++fails;
    }
    for (int n = 0; n < 300; ++n) {
        a.step(1.0f / 30.0f);
        b.step(1.0f / 30.0f);
        c.step(1.0f / 30.0f);
    }
    if (std::memcmp(&a, &b, sizeof(Shoal)) != 0 || std::memcmp(&a, &c, sizeof(Shoal)) != 0) {
        std::puts("FAIL persistence");
        ++fails;
    }

    // dt edge cases: zero, negative, huge, tiny.
    for (int n = 0; n < 100; ++n) {
        a.step(0.0f);
        a.step(-1.0f);
        a.step(1.0f);
        a.step(1e-6f);
    }
    if (!check_shoal(a)) {
        std::puts("FAIL dt edge");
        ++fails;
    }

    // Overlap check after long run on closely packed fish.
    Shoal p{};
    for (int i = 0; i < 24; ++i)
        p.add(i % 4, 0.0f, 2.0f, 0.0f);
    for (int n = 0; n < 30 * 30; ++n)
        p.step(1.0f / 30.0f);
    float worst = 1e9f;
    for (int i = 0; i < p.count; ++i)
        for (int j = i + 1; j < p.count; ++j) {
            float dx = p.fish[i].x - p.fish[j].x, dy = p.fish[i].y - p.fish[j].y,
                  dz = p.fish[i].z - p.fish[j].z;
            float d = std::sqrt(dx * dx + dy * dy + dz * dz);
            float r = Shoal::BODY[p.fish[i].kind] + Shoal::BODY[p.fish[j].kind];
            if (d / r < worst)
                worst = d / r;
        }
    std::printf("packed worst ratio=%.3f\n", worst);
    if (worst < 0.75f) {
        std::puts("FAIL packed overlap");
        ++fails;
    }

    std::printf(fails ? "FAILURES: %d\n" : "ALL OK\n", fails);
    return fails ? 1 : 0;
}
