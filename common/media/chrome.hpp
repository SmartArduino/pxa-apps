// SPDX-License-Identifier: MIT
#pragma once
#include <pxa_window.h>
#include <initializer_list>

namespace media {
inline void tint_system_bars(uint32_t rgba, bool light_icons) {
    pxa_window_config_t bars{};
    bars.edge_to_edge = 1;
    bars.status_bar_color = bars.navigation_bar_color = rgba;
    bars.status_bar_icons = bars.navigation_bar_icons = light_icons ? 1 : 2;
    pxa_window_configure(&bars);
}

enum class ToolbarIcon { back, previous, next, folder, transfer, landscape, expand, contain };

template <class Canvas> void draw_toolbar_icon(Canvas &canvas, ToolbarIcon icon, int x, int y, uint32_t color) {
    auto line = [&](int x1, int y1, int x2, int y2) { canvas.line(x + x1, y + y1, x + x2, y + y2, color, 2); };
    switch (icon) {
    case ToolbarIcon::back:
        line(-8, 0, 8, 0);
        line(-8, 0, -1, -7);
        line(-8, 0, -1, 7);
        break;
    case ToolbarIcon::previous:
    case ToolbarIcon::next: {
        int d = icon == ToolbarIcon::next ? 1 : -1;
        line(-3 * d, -7, 4 * d, 0);
        line(4 * d, 0, -3 * d, 7);
        break;
    }
    case ToolbarIcon::folder:
        line(-10, 7, -10, -7);
        line(-10, -7, -4, -7);
        line(-4, -7, -1, -4);
        line(-1, -4, 10, -4);
        line(10, -4, 10, 7);
        line(10, 7, -10, 7);
        break;
    case ToolbarIcon::transfer:
        line(0, 3, 0, -8);
        line(-5, -3, 0, -8);
        line(0, -8, 5, -3);
        line(-9, 2, -9, 8);
        line(-9, 8, 9, 8);
        line(9, 8, 9, 2);
        break;
    case ToolbarIcon::landscape:
        line(-9, -7, 9, -7);
        line(9, -7, 9, 7);
        line(9, 7, -9, 7);
        line(-9, 7, -9, -7);
        line(-8, 5, -2, -1);
        line(-2, -1, 1, 2);
        line(1, 2, 4, -2);
        line(4, -2, 8, 3);
        break;
    case ToolbarIcon::expand:
    case ToolbarIcon::contain:
        for (int dx : {-1, 1})
            for (int dy : {-1, 1}) {
                int k = icon == ToolbarIcon::expand ? 8 : 3;
                int end = 11 - k;
                line(dx * k, dy * k, dx * end, dy * k);
                line(dx * k, dy * k, dx * k, dy * end);
            }
        break;
    }
}
} // namespace media
