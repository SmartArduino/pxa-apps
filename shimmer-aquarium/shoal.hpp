#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>

namespace bay {

// Entry is a transient animation. Save files store the settled position.
inline constexpr float fallTime=.48f, settleTime=1.46f, entryTime=fallTime+settleTime;
struct Fish {
    float entryLeft=0;
    float x = 0.0f, y = 1.5f, z = 0.0f, vx = 0.0f, vy = 0.0f, vz = 0.0f, phase = 0.0f;
    int kind = 0;
    float age = 180.f;
    float growth() const { return age >= 180.f ? 1.f : .38f + .62f * std::sqrt(age / 180.f); }
    float hd = 0.0f, t = 0.0f, off = 0.0f;
};
struct Flake {
    float x = 0.0f, y = 0.0f, z = 0.0f, vx = 0.0f, vy = 0.0f, vz = 0.0f, sink = 0.28f, age = 0.0f;
};

struct Shoal {
    Fish fish[24];
    Flake food[40];
    int count = 0, crumbs = 0, eaten = 0;
    std::uint32_t rng = 0x2545F491u;

    static constexpr float XMIN = -4.6f, XMAX = 4.6f, YMIN = 0.55f, YMAX = 4.95f, ZMIN = -1.55f, ZMAX = 1.55f;
    static constexpr float PI = 3.14159265358979323846f, TWO_PI = 6.28318530717958647692f, SENSE = 4.5f;
    static constexpr float BODY[5] = {0.40f, 0.18f, 0.30f, 0.30f, 0.31f},
                           CRUISE[5] = {0.48f, 0.58f, 0.40f, 0.45f, 0.54f};
    static constexpr float BOB[5] = {0.07f, 0.06f, 0.10f, 0.07f, 0.088f},
                           BEAT[5] = {5.0f, 8.5f, 4.6f, 4.2f, 5.1f};

    static float clampf(float v, float a, float b) { return v < a ? a : (v > b ? b : v); }
    static float wrapPi(float a) {
        while (a > PI)
            a -= TWO_PI;
        while (a < -PI)
            a += TWO_PI;
        return a;
    }
    float rnd() {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return static_cast<float>(rng >> 8) * (1.0f / 16777216.0f);
    }
    float rnd(float a, float b) { return a + (b - a) * rnd(); }

    bool add(int kind, float x, float y, float z) {
        if (count >= 24 || kind < 0 || kind > 4)
            return false;
        Fish &f = fish[count++];
        f.entryLeft=0;
        f.age = 180.f;
        f.kind = kind;
        f.x = clampf(x, XMIN, XMAX);
        f.y = clampf(y, YMIN, YMAX);
        f.z = clampf(z, ZMIN, ZMAX);
        f.hd = wrapPi((rnd() < 0.5f ? 0.0f : PI) + rnd(-0.45f, 0.45f));
        float sp = CRUISE[kind] * rnd(0.88f, 1.06f);
        f.vx = std::cos(f.hd) * sp;
        f.vz = std::sin(f.hd) * sp;
        f.vy = 0.0f;
        f.phase = rnd(0.0f, TWO_PI);
        f.t = rnd(0.0f, 30.0f);
        f.off = rnd(0.0f, TWO_PI);
        return true;
    }

    int feed(float x, float z) {
        int room = 40 - crumbs;
        if (room <= 0)
            return 0;
        int n = 4 + static_cast<int>(rnd() * 5.0f);
        if (n > room)
            n = room;
        float bx = clampf(x, XMIN + 0.35f, XMAX - 0.35f), bz = clampf(z, ZMIN + 0.25f, ZMAX - 0.25f);
        for (int i = 0; i < n; ++i) {
            Flake &f = food[crumbs++];
            float a = rnd(0.0f, TWO_PI), r = rnd(0.08f, 0.46f);
            f.x = clampf(bx + std::cos(a) * r, XMIN, XMAX);
            f.z = clampf(bz + std::sin(a) * r, ZMIN, ZMAX);
            f.y = rnd(5.21f,5.305f);
            f.vx = std::cos(a) * rnd(0.12f, 0.38f);
            f.vz = std::sin(a) * rnd(0.12f, 0.38f);
            f.vy = rnd(-.87f,-.53f);
            f.sink = rnd(0.24f, 0.36f);
            f.age = 0.0f;
        }
        return n;
    }

    void step(float dt) {
        if (!(dt > 0.0f))
            return;
        if (dt > 0.05f)
            dt = 0.05f;

        for (int k = 0; k < crumbs;) {
            Flake &fl = food[k];
            fl.age += dt;
            fl.vy += (-fl.sink - fl.vy) * std::min(1.0f, dt * 1.5f);
            float damp = std::max(0.0f, 1.0f - dt * 1.2f);
            fl.vx *= damp;
            fl.vz *= damp;
            // Currents affect the actual food target. The fish follow that
            // same path instead of chasing an independent visual offset.
            float drift=.088f*std::sin(1.7f*fl.age+fl.z*3.2f+fl.sink*23);
            fl.x = clampf(fl.x + (fl.vx+drift)*dt, XMIN, XMAX);
            fl.y += fl.vy * dt;
            fl.z = clampf(fl.z + (fl.vz-.53f*drift)*dt, ZMIN, ZMAX);
            if (fl.y <= 0.05f || fl.age >= 18.0f)
                food[k] = food[--crumbs];
            else
                ++k;
        }

        float radius[24];
        for (int i = 0; i < count; ++i)
            radius[i] = BODY[fish[i].kind] * fish[i].growth();
        for (int i = 0; i < count; ++i) {
            Fish &f = fish[i];
            if (f.entryLeft>0) {
                f.entryLeft=std::max(0.f,f.entryLeft-dt);
                f.phase+=dt*BEAT[f.kind];
                continue;
            }
            f.t += dt;
            if (f.t > 4096.0f)
                f.t -= 4096.0f;
            float hx = std::cos(f.hd), hz = std::sin(f.hd),
                  cruise = CRUISE[f.kind] * (.70f + .30f * f.growth());
            float turn = 0.26f * std::sin(f.t * 0.37f + f.off) + 0.13f * std::sin(f.t * 0.59f + f.off * 2.3f);
            float speed = cruise * (1.0f + 0.08f * std::sin(f.t * 0.47f + f.off * 1.4f));
            float vyTarget =
                BOB[f.kind] * (std::sin(f.t * 0.43f + f.off * 1.7f) + 0.45f * std::sin(f.t * 0.21f + f.off));

            if (crumbs > 0) {
                float best = SENSE * SENSE;
                int bi = -1;
                for (int k = 0; k < crumbs; ++k) {
                    float dx = food[k].x - f.x, dy = food[k].y - f.y, dz = food[k].z - f.z;
                    float d2 = dx * dx + dy * dy + dz * dz;
                    if (d2 < best) {
                        best = d2;
                        bi = k;
                    }
                }
                if (bi >= 0) {
                    const Flake &fl = food[bi];
                    float want = std::atan2(fl.z - f.z, fl.x - f.x);
                    float drive = clampf(1.0f - std::sqrt(best) / SENSE, 0.25f, 1.0f);
                    turn += clampf(wrapPi(want - f.hd) * (0.8f + 2.2f * drive), -2.3f, 2.3f);
                    speed += 0.62f * drive;
                    vyTarget = clampf((fl.y - f.y) * 1.5f, -0.75f, 0.85f) * (0.55f + 0.45f * drive);
                }
            }

            float sx = 0.0f, sz = 0.0f, avx = 0.0f, avz = 0.0f, ax = 0.0f, ay = 0.0f, az = 0.0f;
            int nSchool = 0;
            for (int j = 0; j < count; ++j) {
                if (j == i)
                    continue;
                const Fish &o = fish[j];
                float dx = f.x - o.x, dy = f.y - o.y, dz = f.z - o.z, d2 = dx * dx + dy * dy + dz * dz;
                float avoid = (radius[i] + radius[j]) * 1.6f;
                if (d2 < avoid * avoid && d2 > 1e-8f) {
                    float d = std::sqrt(d2), w = (avoid - d) / (avoid * d);
                    ax += dx * w;
                    ay += dy * w;
                    az += dz * w;
                }
                if (f.kind == 1 && o.kind == 1) {
                    float ddx = o.x - f.x, ddz = o.z - f.z;
                    if (ddx * ddx + ddz * ddz < 1.7f * 1.7f) {
                        sx += o.x;
                        sz += o.z;
                        avx += o.vx;
                        avz += o.vz;
                        ++nSchool;
                    }
                }
            }
            turn += clampf(hx * az - hz * ax, -1.0f, 1.0f) * 1.1f;
            vyTarget += clampf(ay, -1.0f, 1.0f) * 0.15f;
            if (nSchool > 0) {
                float inv = 1.0f / static_cast<float>(nSchool);
                if (avx * avx + avz * avz > 1e-5f)
                    turn += wrapPi(std::atan2(avz, avx) - f.hd) * 0.42f;
                float cdx = sx * inv - f.x, cdz = sz * inv - f.z;
                if (cdx * cdx + cdz * cdz > 0.8f * 0.8f)
                    turn += wrapPi(std::atan2(cdz, cdx) - f.hd) * 0.22f;
            }

            float tgt = hx >= 0.0f ? 0.0f : PI;
            // Complete a U-turn even after crossing the tank's z centre. Reversing
            // the steering sign there used to strand schooling fish at the glass.
            float edge = std::abs(f.x);
            if (edge > 3.23f && hx * f.x > -.55f) {
                float inward = f.x > 0 ? PI : 0.f;
                float angle = wrapPi(inward - f.hd);
                if (std::abs(angle) > 2.96f)
                    angle = std::copysign(PI, f.x * f.z > 0 ? -1.f : 1.f);
                float pull = clampf((edge - 3.23f) * 2.1f, 0.f, 1.f);
                turn += (clampf(2.35f * angle, -2.7f, 2.7f) - turn) * pull;
            } else {
                if (edge < 3.55f && std::fabs(hz) > .60f)
                    turn += wrapPi(tgt - f.hd) * 1.3f;
                if (f.z * hz > 0 && std::abs(f.z) > 1.12f)
                    turn += wrapPi(tgt - f.hd) * clampf((std::abs(f.z) - 1.12f) / .43f, 0.f, 1.f) * 2.2f;
            }

            float ylo = YMIN + 0.45f, yhi = YMAX - 0.45f;
            if (f.y < ylo)
                vyTarget += (ylo - f.y) * 1.4f;
            else if (f.y > yhi)
                vyTarget -= (f.y - yhi) * 1.4f;
            vyTarget = clampf(vyTarget, -0.9f, 0.9f);

            f.hd = wrapPi(f.hd + clampf(turn, -3.0f, 3.0f) * dt);
            hx = std::cos(f.hd);
            hz = std::sin(f.hd);
            float hs = std::sqrt(f.vx * f.vx + f.vz * f.vz);
            hs += (speed - hs) * std::min(1.0f, dt * 2.4f);
            f.vx = hx * hs;
            f.vz = hz * hs;
            f.vy += (vyTarget - f.vy) * std::min(1.0f, dt * 2.0f);
            f.x = clampf(f.x + f.vx * dt, XMIN, XMAX);
            f.y = clampf(f.y + f.vy * dt, YMIN, YMAX);
            f.z = clampf(f.z + f.vz * dt, ZMIN, ZMAX);
            f.phase += BEAT[f.kind] * (1.f + .35f * (1.f - f.growth())) * (0.55f + 0.45f * hs / cruise) * dt;
            if (f.phase >= TWO_PI)
                f.phase -= TWO_PI;
        }

        for (int i = 0; i < count; ++i) {
            Fish &a = fish[i];
            for (int j = i + 1; j < count; ++j) {
                Fish &b = fish[j];
                if(a.entryLeft>0 || b.entryLeft>0) continue;
                float dx = b.x - a.x, dy = b.y - a.y, dz = b.z - a.z, d2 = dx * dx + dy * dy + dz * dz;
                float r = radius[i] + radius[j];
                if (d2 >= r * r)
                    continue;
                float d = std::sqrt(d2), nx = 0.0f, ny = 0.0f, nz = 1.0f;
                if (d > 1e-4f) {
                    nx = dx / d;
                    ny = dy / d;
                    nz = dz / d;
                }
                float push = (r - d) * 0.275f;
                a.x -= nx * push;
                a.y -= ny * push;
                a.z -= nz * push;
                b.x += nx * push;
                b.y += ny * push;
                b.z += nz * push;
            }
        }
        for (int i = 0; i < count; ++i) {
            Fish &f = fish[i];
            f.x = clampf(f.x, XMIN, XMAX);
            f.y = clampf(f.y, YMIN, YMAX);
            f.z = clampf(f.z, ZMIN, ZMAX);
        }
        for (int i = 0; i < count && crumbs > 0; ++i) {
            Fish &f = fish[i];
            if(f.entryLeft>0) continue;
            float mouth = 0.14f + radius[i] * 0.55f, er = 0.15f + radius[i] * 0.40f;
            float mx = f.x + std::cos(f.hd) * mouth, my = f.y, mz = f.z + std::sin(f.hd) * mouth;
            for (int k = 0; k < crumbs; ++k) {
                float dx = food[k].x - mx, dy = food[k].y - my, dz = food[k].z - mz;
                if (dx * dx + dy * dy + dz * dz <= er * er) {
                    ++eaten;
                    food[k] = food[--crumbs];
                    break;
                }
            }
        }
    }
};

} // namespace bay
