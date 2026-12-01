/* GPL-2.0-or-later. Shared drawing and hit bounds for the two menu renderers. */
#define EMU_MENU_CHROME 1
enum { MENU_MARGIN = 24, MENU_GAP = 5, MENU_TAB_TOP = 34, MENU_BAR_HEIGHT = 24,
       MENU_LIST_TOP = 64, MENU_LIST_PITCH = 22, MENU_LIBRARY_BOTTOM = 108,
       MENU_SLOTS_BOTTOM = 114, MENU_FOOTER_BOTTOM = 39 };

typedef struct { int x, y, w, h; } menu_box_t;

static menu_box_t menu_column(int x, int y, int width, unsigned count, unsigned index) {
    const int usable = width - (int)(count - 1) * MENU_GAP;
    const int left = usable * (int)index / (int)count;
    const int right = usable * (int)(index + 1) / (int)count;
    return (menu_box_t){x + left + (int)index * MENU_GAP, y, right - left, MENU_BAR_HEIGHT};
}

static int menu_hit(menu_box_t box, int x, int y) {
    return x >= box.x && x < box.x + box.w && y >= box.y && y < box.y + box.h;
}

static menu_box_t menu_footer(unsigned index) {
    return menu_column(MENU_MARGIN, menu_height() - MENU_FOOTER_BOTTOM,
                       menu_width() - 2 * MENU_MARGIN, 3, index);
}

static menu_box_t menu_slot_footer(unsigned index) {
    return menu_column(MENU_MARGIN, menu_height() - MENU_FOOTER_BOTTOM,
                       menu_width() - 2 * MENU_MARGIN, 4, index);
}

static menu_box_t menu_resume_box(void) {
    return (menu_box_t){MENU_MARGIN, 34, 29, MENU_BAR_HEIGHT};
}

static menu_box_t menu_retry_box(void) {
    return (menu_box_t){32, (int)menu_height() - 54, (int)menu_width() - 64, MENU_BAR_HEIGHT};
}

static menu_box_t menu_empty_import_box(void) {
    return (menu_box_t){((int)menu_width() - 120) / 2, 86, 120, MENU_BAR_HEIGHT};
}

static unsigned menu_text_width_unit(uint32_t cp, bool proportional) {
    if (!proportional) return cp < 128 ? 8 : 14;
    if (cp >= 128) return 14;
    if (strchr(" .,:;!|ijtlfIr'[]()", (int)cp)) return 5;
    if (strchr("WMwm@%&", (int)cp)) return 13;
    return cp >= 'A' && cp <= 'Z' ? 9 : 7;
}

/* Keep labels single-line on both renderers. Reserve room for an ellipsis
 * before cutting, and never split a UTF-8 code point. */
static size_t menu_fit_text(char fitted[192], const char *text, unsigned limit,
                            bool proportional) {
    const char *cursor = text, *tail = text;
    unsigned used = 0;
    const unsigned dots = 3 * menu_text_width_unit('.', proportional);
    while (*cursor) {
        const char *start = cursor;
        const uint32_t cp = emu_ui_next(&cursor);
        const unsigned advance = menu_text_width_unit(cp, proportional);
        if (cp < 32 || (cp == '?' && *start != '?') || used + advance > limit || cursor - text > 191)
            break;
        used += advance;
        if (used + dots <= limit && cursor - text <= 188) tail = cursor;
        if (!*cursor) {
            memcpy(fitted, text, (size_t)(cursor - text) + 1);
            return cursor - text;
        }
    }
    const size_t bytes = tail - text;
    memcpy(fitted, text, bytes);
    if (*text && dots <= limit) {
        memcpy(fitted + bytes, "...", 4);
        return bytes + 3;
    }
    fitted[bytes] = '\0';
    return bytes;
}

static void menu_text(uint16_t *out, int x, int y, int w, int h,
                      const char *label, uint16_t color, unsigned align) {
    if (w <= 0 || h < 4) return;
    char fitted[192];
    if (menu_commands) {
        unsigned pixels = menu_font_pixels(h);
        const uint64_t scaled_width = (uint64_t)w * menu_zoom() * 14;
        size_t bytes = menu_fit_text(fitted, label, (scaled_width / pixels) >> 16, true);
        if (strcmp(fitted, label)) {
            const unsigned smaller = menu_font_at_most(pixels * 6 / 7);
            if (smaller < pixels) {
                pixels = smaller;
                bytes = menu_fit_text(fitted, label, (scaled_width / pixels) >> 16, true);
            }
        }
        const int line = ((uint64_t)pixels * 5 * 65536 + 4 * menu_zoom() - 1) /
            (4 * (uint64_t)menu_zoom());
        const int inset = h > line ? (h - line) / 2 : 0;
        if (bytes) menu_label(x, y + inset, w, h - inset, fitted, bytes, color, align, pixels);
    } else if (menu_fit_text(fitted, label, (unsigned)w, false)) {
        const int used = emu_ui_width(fitted);
        if (align == 1) x += (w - used) / 2;
        if (align == 2) x += w - used;
        emu_ui_draw(out, menu_width(), menu_height(), x, y + (h - 16) / 2, fitted, color, w);
    }
}

enum menu_icon {
    MENU_ICON_NONE, MENU_ICON_PLAY, MENU_ICON_CARTRIDGE, MENU_ICON_CHEVRON,
    MENU_ICON_REFRESH, MENU_ICON_IMPORT, MENU_ICON_EXIT, MENU_ICON_BACK,
    MENU_ICON_SAVE, MENU_ICON_DELETE, MENU_ICON_SOUND, MENU_ICON_CONTROLS,
    MENU_ICON_DISPLAY, MENU_ICON_SCALE
};

static void menu_icon_line(uint16_t *out, int x, int y, int end_x, int end_y, uint16_t color) {
    if (menu_commands) {
        const int left = menu_origin(menu_area.x), top = menu_origin(menu_area.y);
        const int stroke = menu_dp(2);
        pxa_canvas_line_rgba(menu_commands, left + menu_dp(x), top + menu_dp(y),
            left + menu_dp(end_x), top + menu_dp(end_y), menu_rgba(color), stroke > 0 ? stroke : 1);
        return;
    }
    const int dx = abs(end_x - x), dy = -abs(end_y - y);
    const int sx = x < end_x ? 1 : -1, sy = y < end_y ? 1 : -1;
    int error = dx + dy;
    for (;;) {
        rect(out, x, y, 2, 2, color);
        if (x == end_x && y == end_y) break;
        const int twice = error * 2;
        if (twice >= dy) { error += dy; x += sx; }
        if (twice <= dx) { error += dx; y += sy; }
    }
}

static void draw_menu_icon(uint16_t *out, int x, int y, enum menu_icon icon, uint16_t color) {
    static const uint8_t lines[][8][4] = {
        [MENU_ICON_PLAY] = {{3,1,11,6}, {11,6,3,11}, {3,11,3,1}},
        [MENU_ICON_CARTRIDGE] = {{1,2,11,2}, {11,2,11,10}, {11,10,1,10}, {1,10,1,2}, {4,8,8,8}},
        [MENU_ICON_CHEVRON] = {{4,2,8,6}, {8,6,4,10}},
        [MENU_ICON_REFRESH] = {{10,3,7,1}, {7,1,3,2}, {3,2,1,5}, {1,5,2,9},
                               {2,9,6,11}, {6,11,10,9}, {10,0,10,4}, {10,4,7,4}},
        [MENU_ICON_IMPORT] = {{6,1,6,7}, {3,4,6,7}, {6,7,9,4}, {1,8,1,11}, {1,11,11,11}, {11,11,11,8}},
        [MENU_ICON_EXIT] = {{6,1,1,1}, {1,1,1,11}, {1,11,6,11}, {5,6,12,6}, {9,3,12,6}, {12,6,9,9}},
        [MENU_ICON_BACK] = {{5,2,1,6}, {1,6,5,10}, {1,6,11,6}},
        [MENU_ICON_SAVE] = {{6,2,6,10}, {2,6,10,6}},
        [MENU_ICON_DELETE] = {{1,3,11,3}, {4,1,8,1}, {3,3,3,11}, {3,11,9,11}, {9,11,9,3}},
        [MENU_ICON_SOUND] = {{1,4,4,4}, {4,4,7,1}, {7,1,7,11}, {7,11,4,8}, {4,8,1,8}, {1,8,1,4}, {10,4,10,8}},
        [MENU_ICON_CONTROLS] = {{1,6,7,6}, {4,3,4,9}, {9,4,10,4}, {10,8,11,8}},
        [MENU_ICON_DISPLAY] = {{1,2,11,2}, {11,2,11,9}, {11,9,1,9}, {1,9,1,2}, {5,11,7,11}},
        [MENU_ICON_SCALE] = {{1,4,1,1}, {1,1,4,1}, {8,1,11,1}, {11,1,11,4},
                             {11,8,11,11}, {11,11,8,11}, {4,11,1,11}, {1,11,1,8}},
    };
    for (unsigned n = 0; n < sizeof(lines[icon]) / sizeof(lines[icon][0]); ++n) {
        const uint8_t *line = lines[icon][n];
        if (!(line[0] | line[1] | line[2] | line[3])) break;
        menu_icon_line(out, x + line[0], y + line[1], x + line[2], y + line[3], color);
    }
}

static void menu_draw_button(uint16_t *out, menu_box_t box, enum menu_icon icon,
                             const char *label, uint16_t fill, uint16_t ink) {
    card(out, box.x, box.y, box.w, box.h, fill);
    if (label && icon == MENU_ICON_NONE) {
        menu_text(out, box.x + 5, box.y, box.w - 10, box.h, label, ink, 1);
    } else if (label && box.w >= 95) {
        draw_menu_icon(out, box.x + 9, box.y + (box.h - 12) / 2, icon, ink);
        menu_text(out, box.x + 27, box.y, box.w - 32, box.h, label, ink, 1);
    } else if (icon != MENU_ICON_NONE) {
        draw_menu_icon(out, box.x + (box.w - 12) / 2, box.y + (box.h - 12) / 2, icon, ink);
    }
}

static void menu_button(uint16_t *out, menu_box_t box, enum menu_icon icon,
                        const char *label, uint16_t fill) {
    menu_draw_button(out, box, icon, label, fill, fill == UI_ACCENT ? UI_ON_ACCENT : UI_INK);
}

static void menu_slot_button(uint16_t *out, unsigned index, enum menu_icon icon,
                             const char *label, bool enabled, bool focused) {
    const menu_box_t box = menu_slot_footer(index);
    if (enabled) menu_button(out, box, icon, label, focused ? UI_ACCENT : UI_CARD);
    else menu_draw_button(out, box, icon, label, UI_CARD, UI_EDGE);
}
