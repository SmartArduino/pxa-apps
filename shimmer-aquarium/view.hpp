#pragma once
#include "tank.hpp"
#include <harbour3d/orbit.hpp>
#include <harbour3d/mesh_pass.hpp>
#include <pxa/game_upload.hpp>
namespace bay {
using P = harbour3d::P;
constexpr int tailSlot = 37;
struct View {
    int w = 320, h = 240;
    float unit = 1, top = 21, dock = 212;
    static constexpr float homePitch = .154f;
    float yaw = 0, pitch = homePitch, zoom = 1;
    float tankYaw = 0, tankPitch = homePitch, tankZoom = 1;
    bool moved() const { return std::abs(yaw) > .001f || std::abs(pitch - homePitch) > .001f || zoom != 1; }
    void resetCamera() {
        yaw = 0;
        pitch = homePitch;
        zoom = 1;
    }
    void setZoom(float value) { zoom = std::clamp(value, .85f, 1.6f); }
    void orbit(float fromYaw, float fromPitch, float dx, float dy) {
        yaw = std::remainder(fromYaw + dx * Shoal::PI / w, Shoal::TWO_PI);
        pitch = std::clamp(fromPitch + dy * 1.48f / h, .045f, 1.24f);
    }
    static constexpr float glassZ = 2.36f, waterY = 5.38f, rimY = 5.65f, baseY = -.68f;
    float glassX() const { return 5.84f * spread(); }
    float orbitDistance(float sine) const {
        if (wild)
            return 10.7f;
        // Keep the near corners inside the frame through a complete orbit.
        float x = glassX(), s = std::abs(sine), c = std::sqrt(std::max(0.f, 1.f - s * s));
        float depth = x * s + glassZ * c;
        float cp = std::cos(pitch), sp = std::sin(pitch), f = h / (.364f * w);
        float fitX = std::max((x * c + glassZ * s) * f + std::abs(x * s - glassZ * c) * cp,
                              std::abs(x * c - glassZ * s) * f + depth * cp) +
                     3.25f * sp;
        float fitY = (3.12f * std::cos(pitch) + depth * std::sin(pitch)) * (portrait() ? 3.13f : 3.56f);
        return std::max(fitX, fitY + depth * cp * .82f);
    }
    int menu = -1, pick = -1, sellGroup = -1, sellIndex = -1;
    bool wild = false;
    bool portrait() const { return h > w * 1.21f; }
    bool fastWater = false;
    // Large screens are memory-bandwidth bound. Order separated objects by
    // depth instead of clearing and sampling a screen-sized Z buffer.
    bool ordered() const { return w * h >= 320000; }
    float bed(float x, float z) const {
        // Raised shoulders leave a central sand channel. Mesh break points
        // at x=+-2 and z=0 give the same surface for touch and rendering.
        return -.21f + .115f * std::max(0.f, std::abs(x) - 2.f) + .05f * std::abs(z);
    }
    Tank creek{};
    float castEnd = 0, netX = 0, netY = 0;
    int casts = 0, caught = 0;
    float netRadius() const { return std::max(unit * 22, h * .073f); }
    void explore(Tank &a);
    bool settle(Tank &a);

    bool hide = false, ecology = false;
    int observedGroup = -1, observedIndex = -1;
    float now = 0, messageUntil = 0, flashUntil = 0;
    const char32_t *message = nullptr;
    static constexpr float waveLife = 1.68f;
    static constexpr int waveSize = 208;
    static constexpr pxa::game::AtlasBinding waveSlot{7};
    pxa::game::Sprite waveMask{};
    bool waveReady = false;
    void prepareWave(pxa::game::Renderer &r, std::span<std::byte> scratch);
    float rippleX = 0, rippleZ = 0, rippleAt = -10;
    float fx = 0, fy = 0;
    void layout(int width, int height, int safe, int corner, bool circle) {
        w = width;
        h = height;
        unit = std::min(w / 304.f, h / 217.f);
        if (circle)
            unit *= .74f;
        float inset = std::max(float(safe), std::max(6 * unit, corner * .24f));
        if (circle)
            inset = h * .155f;
        dock = h - inset - 21 * unit;
        top = inset + 13 * unit;
    }
    float spread() const { return std::min(1.42f, (portrait() ? .69f : .78f) * w / h); }
    float scale() const { return .36f + .64f * spread(); }
    float edge() const { return std::min(147 * unit, w * .45f); }
    float slot() const { return unit * 42; }
    float itemWidth(int group) const { return unit * (group == 2 ? 68 : 51); }
    float fov() const { return 2 * std::atan(.384f / zoom); }
    harbour3d::Camera camera() const {
        return harbour3d::orbitCamera({0,
                                       wild         ? 1.94f
                                       : portrait() ? 2.44f
                                                    : 2.04f,
                                       0},
                                      orbitDistance(std::sin(yaw)), yaw, wild ? .82f : pitch);
    }
    struct XY {
        float x, y, s;
    };
    XY at(P p) const {
        p.x *= spread();
        auto v = camera().transform(p);
        float s = .5f * h * zoom / (.384f * v.z);
        return {w * .5f + v.x * s, h * .5f + v.y * s, s};
    }
    P point(float x, float y, bool ground) const {
        const auto c = camera();
        float a = (2 * x - w) * .384f / (h * zoom), b = (2 * y - h) * .384f / (h * zoom);
        auto ray = harbour3d::pickRay(c, a, b);
        float stretch = spread(), d = orbitDistance(c.s);
        auto hit = ray.at(d);
        if (ground) {
            // Bound the outside plateau so a ray exiting the glass cannot
            // collide with an extrapolated mountain behind the aquarium.
            auto surface = [&](float x, float z) {
                return bed(std::clamp(x / stretch, -5.f, 5.f), std::clamp(z, -2.f, 2.f));
            };
            hit = ray.ground(0, 2 * d, surface).value_or(hit);
            hit.y = surface(hit.x, hit.z);
        }
        return {hit.x / stretch, hit.y, hit.z};
    }
    float animalSize(const Resident &p) const {
        float half = p.kind == 0 ? .565f : p.kind == 1 ? .32f : .488f;
        return half * scale() * (.41f + .59f * std::sqrt(p.age / 180.f));
    }
    float motion(const Resident &p, int i) const {
        return now * (p.kind == 0 ? .52f : p.kind == 1 ? .113f : .39f) + i * 2.4f;
    }
    static float entryY(float target, float remaining) {
        if (remaining <= 0)
            return target;
        if (remaining > settleTime) {
            float t = (entryTime - remaining) / fallTime;
            return waterY + 1.04f * (1 - t * t);
        }
        float r = remaining / settleTime;
        return target + (waterY - target) * r * r;
    }
    P creature(const Resident &p, int i) const {
        float t = motion(p, i);
        float glide = std::clamp(1 - p.entryLeft / settleTime, 0.f, 1.f);
        float z = p.z + glide * .11f * std::cos(t);
        float x = p.x + glide * .39f * std::sin(t);
        float y = p.kind == 2 ? p.y + .28f * std::sin(t * 2) : bed(x, z);
        return {x, entryY(y, p.entryLeft), z};
    }
    void say(const char32_t *msg) {
        message = msg;
        messageUntil = now + 1.55f;
    }
    void flash(float x, float y) {
        fx = x;
        fy = y;
        flashUntil = now + .62f;
    }
    XY location(const Tank &a, int group, int i) const {
        if (group == 0) {
            auto &b = a.school.fish[i];
            return at({b.x, entryY(b.y, b.entryLeft), b.z});
        }
        if (group == 1) {
            auto &p = a.plants[i];
            return at({p.x, bed(p.x, p.z) + p.size() * .52f, p.z});
        }
        if (group == 2) {
            const auto &pet = a.pets[i];
            auto center = creature(pet, i);
            center.y += animalSize(pet) * (pet.kind == 0 ? .42f : pet.kind == 1 ? .62f : .12f);
            return at(center);
        }
        auto &p = a.decor[i];
        return at({p.x, bed(p.x, p.z) + (p.kind == 1 ? .66f : .41f) * scale(), p.z});
    }
    bool tap(Tank &a, float x, float y);
    void draw(pxa::game::Frame &frame, const Tank &a) const;
};
struct Materials {
    static constexpr uint8_t waterRow = 64, plinthRow = 66, soilRow = 67, floorRow = 68, rows = 69;
    alignas(4) std::array<uint8_t, 768> rgb{};
    int sun = -1;
    static bool patterns(pxa::game::Renderer &r, std::span<std::byte> scratch);
    bool light(pxa::game::Renderer &r, std::span<std::byte> scratch, float seconds);
};
} // namespace bay
