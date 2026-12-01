/* GPL-2.0-or-later. Shared drawing and hit bounds for the two menu renderers. */
#define EMU_MENU_CHROME 1
enum { MENU_GAP = 5, MENU_TAB_TOP = 34, MENU_BAR_HEIGHT = 24,
       MENU_LIST_TOP = 64, MENU_LIST_PITCH = 22, MENU_LIBRARY_BOTTOM = 108,
       MENU_SLOTS_BOTTOM = 114, MENU_FOOTER_BOTTOM = 39, MENU_ROW_HEIGHT = 20 };

typedef struct { int x, y, w, h; } menu_box_t;

static int menu_margin(void) {
    const int gutter = ((int)menu_width() - 340) / 2;
    return gutter > 18 ? gutter : 18;
}

static int menu_inner_width(void) { return (int)menu_width() - 2 * menu_margin(); }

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
    const int x = menu_margin(), y = menu_height() - MENU_FOOTER_BOTTOM;
    const int side = 36, inset = side + MENU_GAP, width = menu_inner_width();
    if (index == 0) return (menu_box_t){x, y, side, MENU_BAR_HEIGHT};
    if (index == 2) return (menu_box_t){x + width - side, y, side, MENU_BAR_HEIGHT};
    return (menu_box_t){x + inset, y, width - 2 * inset, MENU_BAR_HEIGHT};
}

static menu_box_t menu_slot_footer(unsigned index) {
    return menu_column(menu_margin(), menu_height() - MENU_FOOTER_BOTTOM,
                       menu_inner_width(), 4, index);
}

static menu_box_t menu_slot_confirmation(unsigned index) {
    return menu_column(menu_margin(), menu_height() - MENU_FOOTER_BOTTOM,
                       menu_inner_width(), 2, index);
}

static menu_box_t menu_resume_box(void) {
    return (menu_box_t){menu_margin(), 53, menu_inner_width(), 26};
}

static menu_box_t menu_retry_box(void) {
    return (menu_box_t){menu_margin() + 14, (int)menu_height() / 2 + 22,
                        menu_inner_width() - 28, MENU_BAR_HEIGHT};
}

static menu_box_t menu_empty_import_box(void) {
    return (menu_box_t){((int)menu_width() - 138) / 2, (int)menu_height() / 2 + 2, 138, 26};
}

static unsigned menu_text_width_unit(uint32_t cp, bool proportional) {
    if (!proportional) return cp < 128 ? 8 : 14;
    if (cp >= 128) return 14;
    if (strchr(" .,:;!|ijl'[]()", (int)cp)) return 5;
    if (strchr("ftIr", (int)cp)) return 6;
    if (strchr("WMwm@%&", (int)cp)) return 14;
    if (cp >= 'A' && cp <= 'Z') return 10;
    return 8;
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
    while (tail > text && tail[-1] == ' ') --tail;
    const size_t bytes = tail - text;
    memcpy(fitted, text, bytes);
    if (*text && dots <= limit) {
        memcpy(fitted + bytes, "...", 4);
        return bytes + 3;
    }
    fitted[bytes] = '\0';
    return bytes;
}

static void menu_text_sized(uint16_t *out, int x, int y, int w, int h,
                            const char *label, uint16_t color, unsigned align, bool shrink) {
    if (w <= 0 || h < 4) return;
    char fitted[192];
    if (menu_commands) {
        unsigned pixels = menu_font_pixels(h);
        const uint64_t scaled_width = (uint64_t)w * menu_zoom() * 14;
        size_t bytes = menu_fit_text(fitted, label, (scaled_width / pixels) >> 16, true);
        if (shrink && strcmp(fitted, label)) {
            const unsigned smaller = menu_font_at_most(pixels * 6 / 7);
            if (smaller < pixels) {
                pixels = smaller;
                bytes = menu_fit_text(fitted, label, (scaled_width / pixels) >> 16, true);
            }
        }
        const int line = ((uint64_t)pixels * 5 * 65536 + 4 * menu_zoom() - 1) /
            (4 * (uint64_t)menu_zoom());
        /* Balance the system font's larger space above the visible glyphs. */
        const int inset = (h > line ? (h - line) / 2 : 0) - 2;
        if (bytes) menu_label(x, y + inset, w, h - inset, fitted, bytes, color, align, pixels);
    } else if (menu_fit_text(fitted, label, (unsigned)w, false)) {
        const int used = emu_ui_width(fitted);
        if (align == 1) x += (w - used) / 2;
        if (align == 2) x += w - used;
        emu_ui_draw(out, menu_width(), menu_height(), x, y + (h - 16) / 2, fitted, color, w);
    }
}

static void menu_text(uint16_t *out, int x, int y, int w, int h,
                      const char *label, uint16_t color, unsigned align) {
    menu_text_sized(out, x, y, w, h, label, color, align, true);
}

enum menu_icon {
    MENU_ICON_NONE, MENU_ICON_PLAY, MENU_ICON_CARTRIDGE, MENU_ICON_CHEVRON,
    MENU_ICON_REFRESH, MENU_ICON_IMPORT, MENU_ICON_BACK, MENU_ICON_SAVE,
    MENU_ICON_DELETE, MENU_ICON_SOUND, MENU_ICON_CONTROLS, MENU_ICON_DISPLAY,
    MENU_ICON_SCALE, MENU_ICON_STORAGE, MENU_ICON_CARD, MENU_ICON_CLOSE, MENU_ICON_LIBRARY
};

enum { MENU_ICON_SIZE = 12 };

/* Modern Hosts use their antialiased ICON font at the active density. The
 * built-in masks keep the same actions recognizable on bitmap-only Hosts. */
static const struct {
    char symbol[4];
    uint16_t mask[MENU_ICON_SIZE];
} menu_icons[] = {
    [MENU_ICON_PLAY] = {"\xEF\x81\x8B",
        {0x000, 0x018, 0x038, 0x078, 0x1f8, 0x3f8, 0x3f8, 0x1f8, 0x078, 0x038, 0x018, 0x000}},
    [MENU_ICON_CARTRIDGE] = {"\xEF\x85\x9B",
        {0x000, 0x0fc, 0x1bc, 0x33c, 0x3fc, 0x30c, 0x3fc, 0x30c, 0x3fc, 0x3fc, 0x1f8, 0x000}},
    [MENU_ICON_CHEVRON] = {"\xEF\x81\x94",
        {0x000, 0x018, 0x038, 0x070, 0x0e0, 0x1c0, 0x1c0, 0x0e0, 0x070, 0x038, 0x018, 0x000}},
    [MENU_ICON_REFRESH] = {"\xEF\x80\xA1",
        {0x000, 0x2f0, 0x398, 0x30c, 0x3c4, 0x200, 0x004, 0x23c, 0x30c, 0x19c, 0x0f4, 0x000}},
    [MENU_ICON_IMPORT] = {"\xEF\x80\x99",
        {0x000, 0x060, 0x060, 0x060, 0x168, 0x1f8, 0x0f0, 0x060, 0x204, 0x3fc, 0x1f8, 0x000}},
    [MENU_ICON_BACK] = {"\xEF\x81\x93",
        {0x000, 0x180, 0x1c0, 0x0e0, 0x070, 0x038, 0x038, 0x070, 0x0e0, 0x1c0, 0x180, 0x000}},
    [MENU_ICON_SAVE] = {"\xEF\x81\xA7",
        {0x000, 0x000, 0x060, 0x060, 0x060, 0x3fc, 0x3fc, 0x060, 0x060, 0x060, 0x000, 0x000}},
    [MENU_ICON_DELETE] = {"\xEF\x8B\xAD",
        {0x000, 0x0f0, 0x3fc, 0x000, 0x1f8, 0x1d8, 0x1d8, 0x1d8, 0x1d8, 0x1f8, 0x0f0, 0x000}},
    [MENU_ICON_SOUND] = {"\xEF\x80\xA8",
        {0x000, 0x040, 0x260, 0x470, 0x57c, 0xd7c, 0xd7c, 0x57c, 0x470, 0x260, 0x040, 0x000}},
    [MENU_ICON_CONTROLS] = {"\xEF\x84\x9C",
        {0x000, 0x000, 0x3fc, 0x7fe, 0x6aa, 0x7fe, 0x6aa, 0x7fe, 0x606, 0x3fc, 0x000, 0x000}},
    [MENU_ICON_DISPLAY] = {"\xEF\x80\x88",
        {0x000, 0x3fc, 0x7fe, 0x50a, 0x7fe, 0x50a, 0x50a, 0x7fe, 0x50a, 0x7fe, 0x3fc, 0x000}},
    [MENU_ICON_SCALE] = {"\xEF\x80\xBE",
        {0x000, 0x000, 0x3fc, 0x7fe, 0x606, 0x626, 0x686, 0x3e6, 0x7fe, 0x3fc, 0x000, 0x000}},
    [MENU_ICON_STORAGE] = {"\xEF\x80\x9C",
        {0x000, 0x000, 0x000, 0x1f8, 0x3fc, 0x7fe, 0x7fe, 0x000, 0x7b6, 0x3fc, 0x000, 0x000}},
    [MENU_ICON_CARD] = {"\xEF\x9F\x82",
        {0x000, 0x1f0, 0x3f8, 0x2ac, 0x2ac, 0x3fc, 0x3fc, 0x3fc, 0x3fc, 0x3fc, 0x1f8, 0x000}},
    [MENU_ICON_CLOSE] = {"\xEF\x80\x8D",
        {0x000, 0x000, 0x30c, 0x39c, 0x1f8, 0x0f0, 0x0f0, 0x1f8, 0x39c, 0x30c, 0x000, 0x000}},
    [MENU_ICON_LIBRARY] = {"\xEF\x81\xBB",
        {0x000, 0x000, 0x03c, 0x3fc, 0x7fe, 0x7fe, 0x7fe, 0x7fe, 0x7fe, 0x3fc, 0x000, 0x000}},
};

static void draw_menu_icon(uint16_t *out, int x, int y, enum menu_icon icon, uint16_t color) {
    if (menu_commands) {
        const int center_x = menu_origin(menu_area.x) + menu_dp(x + MENU_ICON_SIZE / 2);
        const int center_y = menu_origin(menu_area.y) + menu_dp(y + MENU_ICON_SIZE / 2);
        const int size = 26;
        pxa_canvas_text_box_role(menu_commands, center_x - size / 2, center_y - size / 2,
            size, size, menu_rgba(color), PXA_CANVAS_FONT_ICON, PXA_CANVAS_ALIGN_CENTER,
            PXA_CANVAS_TEXT_ALIGN_MIDDLE, menu_icons[icon].symbol, 3);
        return;
    }
    const int stride = menu_width(), height = menu_height();
    for (int row = 0; row < MENU_ICON_SIZE; ++row) {
        if (y + row < 0 || y + row >= height) continue;
        uint16_t mask = menu_icons[icon].mask[row];
        while (mask) {
            const int col = __builtin_ctz(mask);
            if (x + col >= 0 && x + col < stride) out[(y + row) * stride + x + col] = color;
            mask &= mask - 1;
        }
    }
}

static void menu_draw_button(uint16_t *out, menu_box_t box, enum menu_icon icon,
                             const char *label, uint16_t fill, uint16_t ink) {
    card(out, box.x, box.y, box.w, box.h, fill);
    if (label && icon == MENU_ICON_NONE) {
        menu_text(out, box.x + 5, box.y, box.w - 10, box.h, label, ink, 1);
    } else if (label) {
        const char *cursor = label;
        unsigned units = 0;
        while (*cursor) units += menu_text_width_unit(emu_ui_next(&cursor), menu_commands != NULL);
        const int text_width = menu_commands
            ? ((uint64_t)units * menu_font_pixels(box.h) * 65536 + 14 * menu_zoom() - 1)
                / (14 * (uint64_t)menu_zoom())
            : units;
        const int available = box.w - 30;
        const int span = text_width < available ? text_width : available;
        const int left = box.x + (box.w - (span + 15)) / 2;
        const int label_x = left + 15;
        const int room = box.x + box.w - 6 - label_x;
        const int padded_span = span + 12;
        draw_menu_icon(out, left, box.y + (box.h - MENU_ICON_SIZE) / 2, icon, ink);
        /* Anchor the label beside the icon and budget for Host font metrics. */
        menu_text(out, label_x, box.y, padded_span < room ? padded_span : room, box.h, label, ink, 0);
    } else if (icon != MENU_ICON_NONE) {
        draw_menu_icon(out, box.x + (box.w - MENU_ICON_SIZE) / 2,
                       box.y + (box.h - MENU_ICON_SIZE) / 2, icon, ink);
    }
}

static void menu_focus_mark(uint16_t *out, menu_box_t box, uint16_t color) {
    rect(out, box.x + 2, box.y + 4, 2, box.h - 8, color);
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
