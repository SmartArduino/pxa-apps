#pragma once
#include <harbour3d/coverage.hpp>
#include "glyphs.hpp"
#include <pxa/game_upload.hpp>

namespace bay {
// Final sizes are shared by the upload path, draw list and touch layout.
struct Hud {
    float unit;
    int font() const { return std::clamp(int(13.6f * unit + .5f), unit < .9f ? 12 : 14, emCell); }
    // Use integral advances at the final size so the same pair never changes
    // spacing when its label is centered at a different fractional position.
    int advance(char32_t ch) const {
        int design = (ch == ':') ? colonAdvance : (ch >= '0' && ch <= '9') ? digitAdvance : hanAdvance;
        int step = (design * font() + emCell / 2) / emCell;
        // Leave optical space around the dot pair without stretching the ink.
        return ch == ':' ? step + (font() >= 20 ? 2 : 1) : step;
    }
    int width(const char32_t *text) const {
        int pixels = 0;
        while (*text)
            pixels += advance(*text++);
        return pixels;
    }
    int icon(int rank) const {
        int base[] = {20, 15, 10};
        return std::clamp(int(base[rank] * unit + .5f), 10, 48);
    }
    static constexpr int slots[] = {16, 30, 31};
    static constexpr int heights[] = {26, 32, 39, 47, 58, 86};
    static constexpr int panelSlot(int rank) { return rank == 5 ? 42 : 32 + rank; }
    int style(float h) const {
        auto d = h / unit;
        return d < 28 ? 0 : d < 34 ? 1 : d < 42 ? 2 : d < 51 ? 3 : d < 72 ? 4 : 5;
    }
    harbour3d::PanelCoverage shape(int rank) const {
        int ht = std::clamp(int(heights[rank] * unit + .5f), 12, 240);
        return {std::min({int(15 * unit + .5f), ht / 2, 38}), ht};
    }
    // Stage one atlas at a time in the draw-list allocation. No frame-time resampling.
    bool prepare(pxa::game::Renderer &r, std::span<std::byte> scratch, int asset) const {
        using U = pxa::game::Upload;
        U uploader(r, scratch);
        auto raw = scratch.subspan(U::header_bytes);
        std::span<uint8_t> a{reinterpret_cast<uint8_t *>(raw.data()), raw.size()};
        auto upload = [&](int page, int w, int h) {
            return bool(uploader.texture({uint8_t(page)}, w, h, raw.first(w * h)));
        };
        if (asset == 16) {
            int src = 48;
            for (int j = 0; j < 3; j++) {
                int side = icon(j);
                if (!harbour3d::CoverageAtlas::reduce(a, 4, 4, src, side) ||
                    !upload(slots[j], side * 4, side * 4))
                    return false;
                src = side;
            }
            for (int j = 0; j < int(std::size(heights)); j++) {
                auto panel = shape(j);
                if (!panel.bake(a, std::max(1.f, .68f * unit), 255) || !upload(panelSlot(j), panel.width(), panel.height))
                    return false;
            }
            return true;
        }
        int side = font();
        if (!harbour3d::CoverageAtlas::reduce(a, 8, 7, 28, side))
            return false;
        // Preserve fine horizontal strokes on small RGB565 screens.
        if (side < 20)
            for (int i = 0; i < 56 * side * side; i++) {
                int m = a[i];
                a[i] = uint8_t(m + ((255 - m) * m + 384) / 768);
            }
        return upload(asset, side * 8, side * 7);
    }
};
} // namespace bay
