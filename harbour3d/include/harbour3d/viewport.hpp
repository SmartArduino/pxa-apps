#pragma once
#include <algorithm>
#include <cmath>
namespace harbour3d {
// HUD elements share a 160 x 120 design grid. Dock pins a whole group,
// preserving icon proportions, text baselines and hit areas across ratios.
struct HudSpace {
    float unit = 1, x = 0, y = 0, slackX = 0, slackY = 0;
    float left() const { return x - slackX; }
    float top() const { return y - slackY; }
    float right() const { return x + slackX; }
    float bottom() const { return y + slackY; }
};
struct Viewport {
    int width = 0, height = 0;
    bool round = false;
    bool nativeChoice = false; // High already renders 1:1 on small panels.
    HudSpace hud{};
    static int preferred(int w, int h, bool circle) {
        const int small = std::min(w, h), large = std::max(w, h);
        // The P4-A panel has an exact full-bleed 427 x 240 scanout.
        return (circle ? small >= 400 : small == 480 && large == 854) ? 2 : 1;
    }
    static Viewport fit(int w, int h, int quality, bool circle = false, int left = 0, int top = 0,
                        int right = 0, int bottom = 0, int radius = 0) {
        // PXA uses exact 1x, 2x or 4x scanout. Choose the smaller working
        // surface on fill-limited devices. Do not stretch either axis.
        const int shortSide = std::min(w, h);
        const int fast = shortSide >= 400 ? 4 : shortSide >= 192 ? 2 : 1;
        int high = std::max(1, fast / 2);
        if (w / high > 512 || h / high > 512 || (w / high) * (h / high) > 128000)
            high *= 2;
        Viewport v;
        // Native opts out of the high preset's fill budget. Q4 projected
        // coordinates must still fit in the SDK's signed 16-bit vertices.
        v.nativeChoice = high > 1 && w <= 2047 && h <= 2047;
        int factor = quality == 3 && v.nativeChoice ? 1 : quality >= 2 ? high : fast;
        v.width = std::max(1, w / factor);
        v.height = std::max(1, h / factor);
        v.round = circle;
        // Full-bleed scenery, with only the control plane inset. On circles
        // fit the 4:3 menu by its diagonal, not by the safe square's width.
        const int cropX = (w - v.width * factor) / 2, cropY = (h - v.height * factor) / 2;
        const int corner = std::min(radius, shortSide / 2);
        int margin = int(std::ceil(corner * .293f));
        if (circle) {
            int d = shortSide;
            left = right = (w - d) / 2 + (d + 9) / 10;
            top = bottom = (h - d) / 2 + (d + 9) / 10;
            margin = 0;
        }
        auto inset = [&](int n, int crop) {
            return float(std::max(0, std::max(n, margin) - crop)) / factor;
        };
        float x0 = inset(left, cropX), y0 = inset(top, cropY);
        float aw = v.width - x0 - inset(right, cropX), ah = v.height - y0 - inset(bottom, cropY);
        if (aw < 1 || ah < 1) {
            x0 = y0 = 0;
            aw = v.width;
            ah = v.height;
        }
        float unit = std::min(aw / 160.f, ah / 120.f);
        float dx = std::max(0.f, (aw - 160 * unit) * .5f);
        float dy = std::max(0.f, (ah - 120 * unit) * .5f);
        v.hud = {unit, x0 + dx, y0 + dy, circle ? 0 : dx, circle ? 0 : dy};
        return v;
    }
    HudSpace ui(int quality) const { return width ? hud : HudSpace{float(quality)}; }
};
} // namespace harbour3d
