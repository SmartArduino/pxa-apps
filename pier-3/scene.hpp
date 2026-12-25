#pragma once
#include "../harbour3d/include/harbour3d/memory.hpp"
#include "simulation.hpp"
#include "viewport.hpp"
#include "graphics.hpp"
#include "materials.hpp"
#include "story.hpp"
#include "rehearsal.hpp"
#include "../harbour3d/include/harbour3d/dynamics.hpp"
namespace tide {
inline constexpr int buttonX[] = {148, 125, 147, 124}, buttonY[] = {105, 106, 82, 83};
inline int miniMapY(const World &w) {
    if (w.job == Minibus)
        return 47;
    return w.job || w.getaway > 0 || w.bulletin > 0 ? 43 : 24;
}
inline constexpr int clipCount=rehearsal::count, clipTop=23, clipStep=12;
struct SaveMenu {
    enum State { Browse, Confirm, Writing, Written, Failed };
    struct Summary { int chapter=-1, ending=0; shift::Node node=shift::Free; };
    static constexpr int count=3;
    Summary slots[count]{};
    int selected=-1;
    bool load=false;
    State state=Browse;
    bool open() const { return selected>=0; }
};
struct View {
    harbour3d::Spring sling, surge;
    struct Footfall {
        Vec pos{};
        float age = 1, energy = 0;
        bool wet = false;
    } steps[2];
    harbour3d::WheelSpray spray;
    Film film;
    float cafeReturn = 0;
    bool touch = false, stickVisible = false;
    float stickBaseX = 0, stickBaseY = 0, stickX = 0, stickY = 0, tilt = 0;
    uint32_t touchHeld = 0;
    int scale = 1, entry = -1;
    Viewport viewport;
    int width() const { return viewport.width ? viewport.width : 160 * scale; }
    int height() const { return viewport.height ? viewport.height : 120 * scale; }
    // Keep the same vertical angle on wide screens. On compact or portrait
    // panels reveal a little more ground to preserve steering visibility.
    float verticalFov() const {
        return 1.035f + .29f * std::clamp(4.f / 3.f - float(width()) / height(), 0.f, .78f);
    }
    bool cockpit = false;
    bool driverView(const World &w) const {
        return cockpit && w.driving && transit <= 0 && !w.story.showing && !film.playing();
    }
    void changeCamera() {
        cockpit = !cockpit;
        lag = orbit = tilt = 0;
        shoulderDir = 0;
    }
    int shoulderDir = 0;
    float shoulderTime = 0;
    bool confirmReset = false, preview = false;
    int clip = -1, lastClip=0;
    SaveMenu saves{};
    Graphics graphics{};
    GraphicsMenu graphicsMenu{};
    bool paused = false, largeMap = false, english = false;
    float orbit = 0, elapsed = 0, pitch = 0, crouch = 0, roll = 0, lag = 0, transit = 0;
    Actor curb{}, saddleEdge{};
    float saddle = 0;
    float side = 0, door = 0, carBlend = 0;
    float entryLook = 0;
    bool exiting = false;
    float transitYaw(const World &w) const {
        const float from = curb.yaw + (exiting ? 0.f : entryLook);
        return from + detail::wrapAngle(w.car.yaw - from) * carBlend;
    }
    // Use the same heading for the camera and the radar, including the
    // brief look towards a boarding passenger. A manual orbit takes priority.
    float followYaw(const World &w, float facing) const {
        if (driverView(w))
            return facing + orbit;
        float assist = 0;
        if (w.dwell > 0 && transit <= 0) {
            float t = w.dwell / dwellTime;
            assist = -w.boardingSide * 1.13f * detail::easeRange(0, .28f, t) *
                     (1 - detail::easeRange(.76f, 1, t)) *
                     (1 - detail::easeRange(.04f, .42f, std::abs(orbit)));
        }
        return facing + orbit + lag + assist;
    }
    Actor actor(const World &) const;
    void advance(World &, Input, float);
};
void prepareDistrict(const World &, const View &);
unsigned expandSceneCache(harbour3d::MemoryBudget &memory);
unsigned replayedGroups();
unsigned expandProjectionCache(std::span<std::byte> memory);
void scene(pxa::game::Frame &, const World &, const View &, pxa::game::Renderer *renderer = nullptr);
void hud(pxa::game::Frame &, const World &, const View &, pxa::game::Renderer * = nullptr);
} // namespace tide
