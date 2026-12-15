/* GPL-2.0-or-later. ROM-library chrome shared by the GB/GBC and NES frontends. */
#pragma once
#include "menu_icons.h"

static void library_icon(int x, int y, enum menu_icon icon, uint16_t color) {
    const int size = 26;
    const int left = menu_origin(menu_area.x) + menu_dp(x) - size / 2;
    const int top = menu_origin(menu_area.y) + menu_dp(y) - size / 2;
    menu_canvas_icon(menu_commands, left, top, size, size, menu_rgba(color), icon);
}

static void library_badge(uint16_t *out) {
    card(out, 24, 9, 25, 19, UI_ACCENT);
    if (menu_commands) {
        library_icon(36, 18, MENU_ICON_CONTROLS, UI_ON_ACCENT);
    } else {
        rect(out, 29, 17, 9, 3, UI_BG);
        rect(out, 32, 14, 3, 9, UI_BG);
        rect(out, 41, 14, 3, 3, UI_BG);
        rect(out, 39, 20, 3, 3, UI_BG);
    }
}

static void library_chevron(uint16_t *out, int x, int y) {
    if (menu_commands) library_icon(x, y, MENU_ICON_CHEVRON, UI_ACCENT);
    else text(out, x - 3, y - 8, ">", UI_ACCENT, 1);
}

static void library_action(uint16_t *out, int x, int y, int w, enum menu_icon icon,
                           const char *label, uint16_t fill) {
    if (menu_commands) {
        card(out, x, y, w, 23, fill);
        library_icon(x + w / 2, y + 11, icon, fill == UI_ACCENT ? UI_ON_ACCENT : UI_INK);
    } else {
        button(out, x, y, w, label, fill);
    }
}
