#pragma once
#include <cstdint>

namespace tide {
enum class ShadowMode : uint8_t { Full, Simple, Off };

struct Graphics {
    ShadowMode shadows = ShadowMode::Full;
    bool lighting = true, edgeAA = true, reflections = true, particles = true;
    // Native uses the high-detail assets at the physical panel resolution.
    bool native = false;
    int resolution(int scale) const { return native ? 3 : scale; }
    bool lowerResolution(int &scale) {
        if (native) native = false;
        else if (scale == 2) scale = 1;
        else return false;
        return true;
    }
    bool operator==(const Graphics &) const = default;

    // Old tide-quality-v1 values were the scale itself (1 or 2). Keep one
    // atomic byte. Native has its own tag (01), separate from the original
    // two profiles (1x). Both formats reserve shadow code 3.
    uint8_t pack(int scale) const {
        const int flags = !lighting | (!edgeAA << 1) | (!reflections << 2) | (!particles << 3);
        if (native) return 0x40 | (int(shadows) << 4) | flags;
        return 0x80 | (scale - 1) | (int(shadows) << 1) | (flags << 3);
    }
    bool restore(uint8_t value, int &scale) {
        if (value == 1 || value == 2) {
            *this = {};
            scale = value;
            return true;
        }
        if (value < 0x40) return false;
        const bool fullSize = value < 0x80;
        const int mode = (value >> (fullSize ? 4 : 1)) & 3;
        if (mode == 3) return false;
        native = fullSize;
        scale = native ? 2 : 1 + (value & 1);
        shadows = ShadowMode(mode);
        const int flags = native ? value : value >> 3;
        lighting = !(flags & 1);
        edgeAA = !(flags & 2);
        reflections = !(flags & 4);
        particles = !(flags & 8);
        return true;
    }
};

struct GraphicsMenu {
    enum Row { Resolution, Lighting, Shadows, EdgeAA, Reflections, Particles, Count };
    static constexpr int top = 22, step = 12;
    int row = -1;
    bool open() const { return row >= 0; }
    void adjust(Graphics &g, int &scale, int direction, bool nativeChoice) const {
        switch (row) {
        case Resolution: {
            const int count = nativeChoice ? 3 : 2;
            const int next = 1 + (g.resolution(scale) - 1 + count + direction) % count;
            g.native = next == 3;
            scale = g.native ? 2 : next;
            break;
        }
        case Lighting: g.lighting = !g.lighting; break;
        case Shadows: g.shadows = ShadowMode((int(g.shadows) + 3 + direction) % 3); break;
        case EdgeAA: g.edgeAA = !g.edgeAA; break;
        case Reflections: g.reflections = !g.reflections; break;
        case Particles: g.particles = !g.particles; break;
        }
    }
};
} // namespace tide
