/* PXA console frontend. GPL-2.0-or-later; derived from the GB/GBC frontend. */
#include "core.h"
#include "frame_input.h"
#include "audio.h"
#include "audio_fifo.h"
#include "emu_profile.h"
#ifndef EMU_APP_VERSION
#define EMU_APP_VERSION "development"
#endif
#include "controls.h"
#include "video_renderer.h"
#include "scheduler.h"
#include "pacer.h"
#include "font8x8.h"
#include "ui_font.h"
#include "ui_strings.h"
#include "pxa.h"
#include "pxa_audio.h"
#include "audio_preferences.h"
#include "pxa_clock.h"
#include "pxa_fs_roots.h"
#include "rom_names.h"
#include "../rom/pxa_rom_source.h"
#include "pxa_permission.h"
#include "pxa_surface.h"
#include "pxa_game_render_compute.h"
#if EMU_NATIVE_RGB565_SCALE
#include "pxa_game_render_rgb565.h"
#endif
#include "pxa_ui.h"
#include "menu_focus.h"
#include "library_folder.h"
#include "pxa_window.h"
#include "../pxa_landscape.h"
#ifdef PXA_EMU_NATIVE_GBA
#include "native_core.h"
#endif

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

enum { T_MENU_THEME = 190 };
enum { T_SURFACE = 1, T_LAYER, T_ROOT, T_DIR, T_ENTRY, T_ROM, T_SAVE_READ,
       T_SAVE_WRITE, T_SAVE_REPLACE, T_AUDIO_PERMISSION, T_AUDIO_OPEN, T_AUDIO_GAIN,
       T_LIMITS, T_CONFIGURE, T_WINDOW, T_MKDIR, T_ASSET, T_STATS, T_MEDIA_PATH, T_RASTER,
       T_MEDIA_LIMITS, T_ROM_REWIND, T_NATIVE_GBA };
enum { MENU, LOADING, PLAYING, PAUSED, ERROR_SCREEN, STATES };
enum { PAUSE_TOP = 85, PAUSE_PITCH = 21, PAUSE_CHOICES = 8 };

static uint16_t *frames;
static void *frames_raw;
static unsigned frame_bytes;
static unsigned frame_pixels;
static unsigned surface_stride;
static int pending_buffer=-1;
static unsigned clear_frames=3;
static char sd_media_path[256];
static int sd_media_path_pending;
static uint64_t sd_media_path_started;
static unsigned import_pending;
static char import_message[112];
static unsigned menu_focus,menu_repeat_mode,menu_repeat_controller;
static uint32_t menu_repeat_buttons;
static uint64_t menu_repeat_at;
static unsigned pause_pointer;
static void menu_pointer_reset(void);
static emu_pacer_t pacer;
static unsigned render_pending;
static uint64_t render_started,render_cost_us;
static emu_controls_t controls;
static emu_video_renderer_t video_renderer;
static emu_audio_t audio_state;
static int16_t pcm_out[EMU_AUDIO_OUT_MAX];
static uint64_t raster_context,native_frames,native_fallback,differential_frames;
#if EMU_NATIVE_RGB565_SCALE && !EMU_HAS_INDEXED_VIDEO
static unsigned raster_requested;
#endif
static uint64_t surface, media, directory, file, save_file, audio, audio_pending, permission;
static uint64_t frame_id, metric_at, cpu_us, n_frames, n_present, skipped;
static uint64_t paint_us, paint_frames, paint_pixels, audio_dropped;
static uint64_t tick_us, tick_count;
static uint64_t core_avg_us;
static uint64_t save_cookie;
static void request_exit(void);
static void exit_tick(void);
static unsigned width = 320, height = 240, mode = MENU, source = 0, page, count, selected;
static unsigned input_scale = 1;
static uint32_t input_density_q16 = 65536;
static unsigned reading_save, writing_save, save_pending, save_replace_pending, scan_pending;
static unsigned save_failed;
static bool library_ready, library_return_pending;
static bool snapshot_restored;
static unsigned rom_loaded, background, redraw = 1;
static unsigned display_divisor = 1;
static unsigned display_game_pending;
static emu_rom_names_t rom_names[ROM_LIBRARY_SOURCES];
static char **names;
static unsigned scan_errors;
static unsigned preferred_source;
static unsigned source_page[ROM_LIBRARY_SOURCES], source_selection[ROM_LIBRARY_SOURCES];
static char message[112];
static char save_path[40], save_tmp[48];
static uint8_t *rom_data, *save_data;
#ifdef EMU_ROM_CACHE_PREFIX_BYTES
static uint8_t *rom_cache_prefix;
#endif
static size_t rom_size, rom_used, save_size, save_used;
enum { ROM_STREAM_READ_BYTES = 32 * 1024, ROM_STREAM_MAX_CALLS = 32, ROM_STREAM_SLICE_US = 4000 };
static unsigned rom_stream_capacity, rom_stream_calls;
static uint32_t rom_load_generation;
static pxa_rom_file_t rom_file;
#ifdef PXA_EMU_NATIVE_GBA
static bool native_available, prefer_native, native_open_pending;
#endif
static unsigned rom_paged;
static unsigned media_read_at_bytes;
static uint64_t rom_load_started;
static uint32_t rom_stream_crc;
static uint32_t saved_crc, pending_save_crc;
static unsigned save_baseline_valid;
static emu_frame_input_t game_input;
static uint16_t controller_previous[2];
static uint8_t controller_connected[2],menu_chord[2];
static uint32_t controller_raw_previous[2];
static unsigned pause_selected, pause_top, exit_requested;
static pxa_i18n_t i18n;
static int audio_requested, audio_failed;
static unsigned audio_channels = 1;
static unsigned audio_rate;
static emu_audio_fifo_t audio_fifo;
static emu_schedule_t schedule;

#include "library_folder_events.h"

static uint64_t micros(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t) t.tv_sec * 1000000u + t.tv_nsec / 1000u;
}

void emu_port_log(const char *format, ...) {
    char line[384];
    va_list ap;
    va_start(ap, format);
    vsnprintf(line, sizeof(line), format, ap);
    va_end(ap);
    size_t n = strlen(line);
    if (n && line[n - 1] == '\n') line[n - 1] = 0;
    pxa_log_write(2, line);
}

static void core_log(const char *line) { emu_port_log("EMU CORE %s", line); }

static void fail(const char *s) {
    snprintf(message, sizeof(message), "%s", s);
    if (mode == LOADING || mode == PLAYING)
        (void)pxa_window_keep_screen_on(0);
    mode = ERROR_SCREEN;
    redraw = 1;
    emu_port_log("EMU ERROR %s", s);
}

static void close_handle(uint64_t *h) {
    if (h == &audio) {emu_core_set_audio_enabled(false);}
    if (*h) pxa_close_handle(*h);
    *h = 0;
}

static uint64_t rom_load_token(unsigned request) {
    return (uint64_t)rom_load_generation << 32 | request;
}

static unsigned rom_load_reply(const pxa_event_t *event) {
    if (!(event->token >> 32)) return 0;
    switch ((unsigned)event->token) {
        case T_ROM:
        case T_ROM + 100:
        case T_ROM + 101:
        case T_ROM_REWIND:
        case T_SAVE_READ:
        case T_NATIVE_GBA:
            return (unsigned)event->token;
        default:
            return 0;
    }
}

static void close_rom_source(void) {
#ifdef PXA_EMU_NATIVE_GBA
    native_open_pending = false;
#endif
#ifdef EMU_ROM_CACHE_PREFIX_BYTES
    free(rom_cache_prefix);
    rom_cache_prefix = NULL;
#endif
    close_handle(&rom_file.handle);
    free(rom_file.large_packet);
    memset(&rom_file, 0, offsetof(pxa_rom_file_t, packet));
}

static void release_input(void) {
    pause_pointer = 0;
    menu_pointer_reset();
    memset(&game_input, 0, sizeof(game_input));
}

/* Surface pixels and the Host Canvas share the screen. Hide the last game
 * frame while the Host menu is active; change this only at transitions. */
static unsigned surface_visible;
static int surface_visibility(unsigned visible) {
    if (!surface || surface_visible == visible) return 1;
    uint8_t packet[160];
    uint32_t n;
    if (!pxa_surface_build_configure_layer(packet, sizeof(packet), T_LAYER, surface, 0, 0,
                                           width, height, 0, visible, &n) ||
        pxa_control_packet(packet, n)) return 0;
    surface_visible = visible;
    return 1;
}

static int register_display_buffers(void) {
    if (!surface || frames) return PXA_STATUS_OK;

    frames_raw = malloc((size_t)frame_bytes * 2 + 64);
    if (!frames_raw) return PXA_STATUS_RESOURCE_LIMIT;
    frames = (uint16_t *)(((uintptr_t)frames_raw + 63) & ~(uintptr_t)63);
    /* Registration only borrows the buffers. Each first paint initializes
     * the entire selected buffer before presenting it. */
    if (pxa_surface_register_buffers(surface, frames, frame_bytes, 2) !=
        (int)frame_bytes * 2) {
        free(frames_raw);
        frames_raw = NULL;
        frames = NULL;
        return PXA_STATUS_INTERNAL;
    }
    return PXA_STATUS_OK;
}

#include "system_menu.h"

static uint32_t menu_zoom(void) { return menu_zoom_q16; }
static unsigned menu_width(void) { return ((uint64_t) menu_area.width << 16) / menu_zoom(); }
static unsigned menu_height(void) { return ((uint64_t) menu_area.height << 16) / menu_zoom(); }

static void rect(uint16_t *out, int x, int y, int w, int h, uint16_t color) {
    if (menu_commands) { menu_box(x, y, w, h, 0, color); return; }
    unsigned stride = menu_width(), rows = menu_height();
    for (int j = y; j < y + h && j < (int) rows; ++j)
        for (int i = x; i < x + w && i < (int) stride; ++i)
            if (j >= 0 && i >= 0) out[j * stride + i] = color;
}

#include "menu_theme.h"

static void card(uint16_t *out, int x, int y, int w, int h, uint16_t color) {
    if (menu_commands) { menu_box(x, y, w, h, 4, color); return; }
    rect(out, x + 4, y, w - 8, h, color);
    rect(out, x + 2, y + 1, w - 4, h - 2, color);
    rect(out, x + 1, y + 2, w - 2, h - 4, color);
    rect(out, x, y + 4, w, h - 8, color);
}

#include "menu_chrome.h"

/* Renders the menu at its logical resolution, then scales it into the canvas
 * when the Host cannot draw the system font for us. */
static void expand_menu(uint16_t *out, const uint16_t *source) {
    unsigned w = menu_width(), h = menu_height();
    for (unsigned n = 0; n < frame_pixels; ++n) out[n] = UI_BG;
    for (unsigned y = 0; y < menu_area.height; ++y)
        for (unsigned x = 0; x < menu_area.width; ++x)
            out[(menu_area.y + y) * surface_stride + menu_area.x + x] =
                source[(y * h / menu_area.height) * w + x * w / menu_area.width];
}

static void format_number(pxa_i18n_message_id_t id, const char *name, unsigned value,
                           char *out, size_t bytes) {
    const pxa_i18n_argument_t arg = {.name = name, .name_size = (uint8_t) strlen(name),
                                     .type = PXA_I18N_ARGUMENT_U32, .value.u32 = value};
    pxa_i18n_format(&i18n, id, &arg, 1, out, bytes);
}

static int acquire(void) {
    if (!surface || pending_buffer>=0) return -1;
    uint8_t i = 255;
    int r = pxa_surface_acquire_buffer(surface, &i);
    if (r == PXA_STATUS_WOULD_BLOCK) return -1;
    if (r != 4 || i > 1) { fail("Surface acquire failed"); return -1; }
    return i;
}

static void present(unsigned i) {
    ++frame_id;
    int r = pxa_surface_present_buffer(surface, i, frame_id);
    if (r == PXA_STATUS_WOULD_BLOCK) {
        pending_buffer=(int)i;
    } else if (r == 16) {
        pending_buffer=-1;
        ++n_present;
    } else {
        fail("Surface submission failed");
    }
}

static void slots_open(void);
static void slots_tick(void);
static void paint_slots(uint16_t *out);
static unsigned list_rows(unsigned top,unsigned bottom,unsigned pitch);

static unsigned pause_rows(void) {
    return list_rows(PAUSE_TOP, 8, PAUSE_PITCH);
}

static unsigned library_rows(void) {
    return list_rows(MENU_LIST_TOP, MENU_LIBRARY_BOTTOM - MENU_LIST_TOP, MENU_LIST_PITCH);
}

static void switch_library_source(unsigned next) {
    if (source == next || !library_source_visible(next)) return;
    source_page[source] = page;
    source_selection[source] = selected;
    source = next;
    names = rom_names[source].items;
    count = rom_names[source].count;
    selected = source_selection[source];
    const unsigned rows = library_rows();
    const unsigned max_top = count > rows ? count - rows : 0;
    page = source_page[source] < max_top ? source_page[source] : max_top;
}

static void scroll_bar(uint16_t *out, unsigned top, unsigned rows, unsigned total,
                       unsigned y, unsigned height) {
    if (total <= rows) return;
    const int x = menu_width() - menu_margin() + 4;
    rect(out, x, y, 2, height, UI_EDGE);
    unsigned thumb = height * rows / total;
    if (thumb < 8) thumb = 8;
    rect(out, x, y + (height - thumb) * (uint64_t)top / (total - rows), 2, thumb, UI_ACCENT);
}

static unsigned library_source_slots(unsigned tabs) {
#ifdef PXA_EMU_NATIVE_GBA
    if (tabs && native_available) return tabs + 1;
#endif
    return tabs;
}

static menu_box_t library_tab(unsigned slots, unsigned index) {
    const int counter = count ? 51 : 0;
    return menu_column(menu_margin(), MENU_TAB_TOP, menu_inner_width() - counter,
                       slots, index);
}

static void paint_library(uint16_t *out) {
    const int w = menu_width(), h = menu_height(), left = menu_margin(), inner = menu_inner_width();
    const unsigned tabs = library_visible_sources();
    const unsigned slots = library_source_slots(tabs);
    unsigned slot = 0;
    for (; slot < tabs; ++slot) {
        const unsigned n = library_source_at(slot);
        const menu_box_t box = library_tab(slots, slot);
        menu_button(out, box, box.w >= 69 ? (n ? MENU_ICON_CARD : MENU_ICON_STORAGE) : MENU_ICON_NONE,
                    library_source_label(n),
                    source == n ? UI_ACCENT : UI_CARD);
        if (source == n && menu_focus == MENU_FOCUS_SOURCE)
            menu_focus_mark(out, box, UI_ON_ACCENT);
    }
#ifdef PXA_EMU_NATIVE_GBA
    if (slots > tabs) {
        const char *core = pxa_i18n_cstr(&i18n, prefer_native ? PXA_MSG_UI_CORE_NATIVE : PXA_MSG_UI_CORE_GPSP);
        menu_button(out, library_tab(slots, slot), MENU_ICON_NONE, core,
                    menu_focus == MENU_FOCUS_CORE ? UI_ACCENT : UI_CARD);
    }
#endif
    if (count) {
        char position[24];
        /* When browsing with touch the viewport may have moved away from the
         * last selection. Indicate its first visible game's position then. */
        const unsigned visible = library_rows();
        const unsigned current = selected >= page && selected - page < visible ? selected : page;
        if (count < 1000) snprintf(position, sizeof(position), "%u/%u", current + 1, count);
        else snprintf(position, sizeof(position), "%u", count);
        menu_text(out, w - left - 47, MENU_TAB_TOP, 47, MENU_BAR_HEIGHT, position, UI_MUTED, 2);
        for (unsigned row = 0; row < visible && page + row < count; ++row) {
            const unsigned n = page + row;
            const int y = MENU_LIST_TOP + (int)row * MENU_LIST_PITCH;
            const bool focused = n == selected && menu_focus == MENU_FOCUS_LIST;
            const menu_box_t box = {left, y, inner, MENU_ROW_HEIGHT};
            const uint16_t accent = focused ? UI_ACCENT : UI_MUTED;
            card(out, box.x, box.y, box.w, box.h, focused ? UI_FOCUS : UI_CARD);
            if (focused) menu_focus_mark(out, box, accent);
            draw_menu_icon(out, left + 9, y + 4, MENU_ICON_CARTRIDGE, accent);
            menu_text_sized(out, left + 30, y, inner - 55, box.h, names[n], UI_INK, 0, false);
            draw_menu_icon(out, w - left - 20, y + 4, MENU_ICON_CHEVRON, accent);
        }
        scroll_bar(out, page, visible, count, MENU_LIST_TOP, visible * MENU_LIST_PITCH - 2);
    } else {
        const int top = (h - 124) / 2;
        const bool busy = scan_pending || import_pending;
        card(out, left, top, inner, 124, UI_CARD);
        draw_menu_icon(out, (w - 12) / 2, top + 13, MENU_ICON_CARTRIDGE, UI_ACCENT);
        menu_text(out, left + 10, top + 30, inner - 20, 25,
                  scan_pending ? UI_SCANNING : (import_pending ? UI_IMPORTING : UI_NO_ROMS), UI_INK, 1);
        if (!busy) {
            const menu_box_t folder = menu_empty_folder_box();
            menu_button(out, folder, MENU_ICON_LIBRARY, UI_FOLDER_CHOOSE, UI_ACCENT);
            if (menu_focus == MENU_FOCUS_FOLDER) menu_focus_mark(out, folder, UI_ON_ACCENT);
            menu_text(out, left + 10, top + 94, inner - 20, 20, UI_EMPTY_HELP, UI_MUTED, 1);
        }
    }
    const enum menu_icon icons[] = {MENU_ICON_REFRESH, MENU_ICON_IMPORT, MENU_ICON_CLOSE, MENU_ICON_NONE};
    const unsigned focus[] = {MENU_FOCUS_REFRESH, MENU_FOCUS_IMPORT, MENU_FOCUS_EXIT, MENU_FOCUS_FOLDER};
    const char *labels[] = {NULL, UI_IMPORT, NULL, UI_FOLDER_CHOOSE};
    for (unsigned n = 0; n < 4; ++n) {
        if (n == 3 && !count) continue;
        const bool focused = menu_focus == focus[n];
        const menu_box_t box = menu_footer(n, count != 0);
        menu_button(out, box, icons[n], labels[n],
                    focused || (n == 3 && menu_focus == MENU_FOCUS_LIST) ? UI_ACCENT : UI_CARD);
        if (focused) menu_focus_mark(out, box, UI_ON_ACCENT);
    }
    if (import_message[0])
        menu_text(out, left, h - 14, inner, 14, import_message, UI_MUTED, 1);
}

static void paint_pause(uint16_t *out) {
    const int left = menu_margin(), inner = menu_inner_width();
    const char *status = save_failed ? UI_SAVE_ERROR :
        (save_pending || writing_save || save_replace_pending ? UI_SAVING : UI_PAUSED);
    const menu_box_t resume = menu_resume_box();
    menu_button(out, resume, MENU_ICON_PLAY, UI_RESUME, UI_ACCENT);
    if (!pause_selected) menu_focus_mark(out, resume, UI_ON_ACCENT);
    menu_text(out, left, 30, inner, 20, status, save_failed ? UI_DANGER : UI_MUTED, 1);
    char display[112], keys[112];
    format_number(PXA_MSG_UI_DISPLAY, "frames", display_divisor, display, sizeof(display));
    if (controls.controller_hidden) snprintf(keys, sizeof(keys), "%s", UI_KEYS_AUTO);
    else if (emu_controls_visible(&controls))
        format_number(PXA_MSG_UI_KEYS_ALPHA, "opacity", controls.alpha * 100 / 8, keys, sizeof(keys));
    else snprintf(keys, sizeof(keys), "%s", UI_KEYS_OFF);
    const char *labels[] = {NULL, UI_LIBRARY, UI_STATES,
                            audio ? UI_SOUND_ON : (audio_requested ? UI_SOUND_STARTING : (audio_failed ? UI_SOUND_FAILED : UI_SOUND_OFF)),
                            keys, display, video_renderer.fit ? UI_SCALE_FIT : UI_SCALE_NATIVE, UI_EXIT};
    const enum menu_icon icons[] = {MENU_ICON_NONE, MENU_ICON_LIBRARY, MENU_ICON_SAVE, MENU_ICON_SOUND,
                                    MENU_ICON_CONTROLS, MENU_ICON_DISPLAY, MENU_ICON_SCALE, MENU_ICON_CLOSE};
    const unsigned rows = pause_rows();
    for (unsigned visible = 0; visible < rows && 1 + pause_top + visible < PAUSE_CHOICES; ++visible) {
        const unsigned row = 1 + pause_top + visible;
        const int y = PAUSE_TOP + (int)visible * PAUSE_PITCH;
        const bool focused = row == pause_selected;
        const menu_box_t box = {left, y, inner, PAUSE_PITCH - 2};
        card(out, box.x, box.y, box.w, box.h, focused ? UI_FOCUS : UI_CARD);
        if (focused) menu_focus_mark(out, box, UI_ACCENT);
        draw_menu_icon(out, left + 9, y + 3, icons[row], focused ? UI_ACCENT : UI_MUTED);
        const bool setting = row >= 3 && row <= 6;
        menu_text(out, left + 30, y, inner - (setting ? 40 : 54), box.h, labels[row], UI_INK, 0);
        if (!setting) draw_menu_icon(out, left + inner - 20, y + 3, MENU_ICON_CHEVRON,
                                     focused ? UI_ACCENT : UI_MUTED);
    }
    scroll_bar(out, pause_top, rows, PAUSE_CHOICES - 1, PAUSE_TOP, rows * PAUSE_PITCH - 2);
}

static __attribute__((noinline, cold)) void paint_menu(uint16_t *out) {
    const int w = menu_width(), h = menu_height(), left = menu_margin(), inner = menu_inner_width();
    if (!menu_commands) rect(out, 0, 0, w, h, UI_BG);
    const char *title = mode != MENU && library_ready && selected < count ? names[selected] : UI_TITLE;
    menu_text_sized(out, left, 7, inner, 21, title, UI_INK, 1, mode == MENU);
    if (mode == MENU) {
        paint_library(out);
    } else if (mode == STATES) {
        paint_slots(out);
    } else if (mode == PAUSED) {
        paint_pause(out);
    } else {
        const int top = (h - 112) / 2;
        card(out, left, top, inner, 112, UI_CARD);
        draw_menu_icon(out, (w - 12) / 2, top + 13, MENU_ICON_CARTRIDGE, UI_ACCENT);
        menu_text(out, left + 10, top + 31, inner - 20, 23,
                  mode == LOADING ? UI_LOADING : UI_LOAD_ERROR, UI_INK, 1);
        if (mode == ERROR_SCREEN) {
            menu_text(out, left + 10, top + 54, inner - 20, 20,
                      strstr(message, "SD needs") ? UI_HOST_UNSUPPORTED : UI_ERROR_DETAIL, UI_MUTED, 1);
            menu_button(out, menu_retry_box(), MENU_ICON_BACK, UI_BACK_LIBRARY, UI_ACCENT);
        }
    }
}

static int paint_system_menu(void) {
    if (!surface_visibility(0)) return 0;
    uint8_t data[8192], packet[1024];
    pxa_canvas_frame_t frame;
    pxa_canvas_begin(&frame, data, sizeof(data));
    pxa_canvas_rect_rgba(&frame, 0, 0, menu_origin(width), menu_origin(height), menu_rgba(UI_BG), 0, 0, 0);
    menu_commands = &frame;
    paint_menu(NULL);
    menu_commands = NULL;
    int ok = pxa_canvas_present_regions(2, &frame, &menu_generation, &menu_initialized,
                                        PXA_UI_EVENT_MASK_POINTER | PXA_UI_EVENT_MASK_CONTROLLER_STATE, NULL, 0, packet, sizeof(packet), NULL, 0);
    if (ok) redraw = 0;
    return ok;
}

#if EMU_HAS_INDEXED_VIDEO || EMU_NATIVE_RGB565_SCALE
static int native_blit_result(int result, int expected, unsigned buffer) {
    if (result == expected) {
        ++native_frames;
        /* The other mapped buffer still matches its software row snapshot. */
        video_renderer.cache_valid &= ~(1u << buffer);
        return 1;
    }
    ++native_fallback;
    if (result != PXA_STATUS_WOULD_BLOCK) {
        emu_port_log("EMU RASTER fallback status=%d", result);
        close_handle(&raster_context);
        emu_core_set_indexed_output(false);
    }
    return 0;
}

/* The host borrows pixels and the mapped destination for this call.
 * The software path still handles small copies and hosts without a raster. */
static int native_resolve(uint16_t *out, unsigned buffer) {
    if (!raster_context) return 0;
    unsigned sw = EMU_VIDEO_WIDTH, sh = EMU_VIDEO_HEIGHT;
    unsigned w = video_renderer.view_width, h = video_renderer.view_height;
    if (!sw || !sh || !w || !h) return 0;
    uint16_t *target = out + (size_t)video_renderer.view_y * surface_stride +
                       video_renderer.view_x;
#if EMU_HAS_INDEXED_VIDEO
#ifdef EMU_INDEXED_BLIT_MAX_UPSCALE
    if (w * h > sw * sh * EMU_INDEXED_BLIT_MAX_UPSCALE)
        return 0;
#endif
    unsigned stride = 0;
    const uint16_t *colors = NULL;
    const uint8_t *indexed = emu_core_indexed_video(&stride, &colors);
    if (indexed && colors) {
        pxa_game_render_blit_wire_t frame = {
            .source_offset = (uint32_t)(uintptr_t)indexed,
            .source_bytes = (sh - 1) * stride + sw,
            .source_width = sw, .source_height = sh, .source_pitch = stride,
            .palette_offset = (uint32_t)(uintptr_t)colors, .palette_bytes = 256 * 2,
            .target_offset = (uint32_t)(uintptr_t)target,
            .target_bytes = ((h - 1) * surface_stride + w) * 2,
            .target_width = w, .target_height = h, .target_pitch = surface_stride * 2,
        };
        return native_blit_result(pxa_game_render_blit_indexed_rect(raster_context, &frame),
                                  PXA_GAME_RENDER_BLIT_BYTES, buffer);
    }
#endif
#if EMU_NATIVE_RGB565_SCALE
    if (sw == w && sh == h) return 0;
    const uint16_t *source = emu_core_video();
    unsigned source_stride = emu_core_info.stride;
    if (!source || source_stride < sw || surface_stride < w) return 0;
#if EMU_ADAPTIVE_RGB565_SCALE
    if (!emu_video_prefer_native(&video_renderer, source)) {
        ++differential_frames;
        return 0;
    }
#endif
    uint8_t packet[PXA_GAME_RENDER_RGB565_HEADER_BYTES + PXA_GAME_RENDER_RGB565_COMMAND_BYTES];
    const pxa_game_render_rgb565_header_wire_t rectangle = {
        .magic = PXA_GAME_RENDER_RGB565_MAGIC, .version = 1, .count = 1,
        .target_offset = (uint32_t)(uintptr_t)target,
        .target_bytes = ((h - 1) * surface_stride + w) * 2,
        .target_width = w, .target_height = h, .target_pitch = surface_stride * 2,
    };
    const pxa_game_render_rgb565_command_wire_t command = {
        .kind = PXA_GAME_RENDER_RGB565_BLIT, .light = 255,
        .width = w, .height = h, .source_offset = (uint32_t)(uintptr_t)source,
        .source_bytes = ((sh - 1) * source_stride + sw) * 2,
        .source_width = sw, .source_height = sh, .source_pitch = source_stride * 2,
    };
    pxa_game_render_rgb565_header_encode(packet, sizeof(packet), &rectangle);
    pxa_game_render_rgb565_command_encode(packet + PXA_GAME_RENDER_RGB565_HEADER_BYTES,
                                        PXA_GAME_RENDER_RGB565_COMMAND_BYTES, &command);
    return native_blit_result(pxa_game_render_execute_rgb565(raster_context, packet,
                                                            sizeof(packet)), sizeof(packet), buffer);
#else
    return 0;
#endif
}
#else
static int native_resolve(uint16_t *out, unsigned buffer) {
    (void)out;
    (void)buffer;
    return 0;
}
#endif

static void paint(unsigned i, int game) {
    static unsigned control_signature[2];
    static uint8_t dirty_rows[EMU_DISPLAY_MAX_HEIGHT];
    uint16_t *out = frames + (size_t) i * frame_pixels;
    if (game) {
        uint64_t began = micros();
        const unsigned pressed = game_input.pad[0] | game_input.pad[1] | emu_frame_touch_held(&game_input);
        unsigned signature=(emu_controls_visible(&controls)?pressed:0)|(controls.alpha<<16)|(controls.controller_hidden<<24);
        unsigned changed=control_signature[i]^signature;
        unsigned force=(clear_frames&(1u<<i)) || (changed>>16);
        if (clear_frames & (1u<<i)) {
            memset(out,0,frame_bytes);clear_frames &= ~(1u<<i);
        }
        unsigned pixels;
        if(!native_resolve(out,i)){
            memset(dirty_rows,0,height);
            if(changed && !force)emu_controls_mark_pressed_rows(&controls,changed,dirty_rows);
            pixels=emu_video_render_cached(&video_renderer,out,emu_core_video(),i,force,dirty_rows);
        }else {
            memset(dirty_rows,1,height);
            pixels=video_renderer.view_width*video_renderer.view_height;
        }
        if(pixels || force || changed){
            emu_display_rect_t view={video_renderer.view_x,video_renderer.view_y,video_renderer.view_width,video_renderer.view_height};
            emu_controls_clear_bars_rows(&controls,out,&view,dirty_rows);
            emu_controls_draw_rows(&controls,out,pressed,dirty_rows);
        }
        paint_pixels+=pixels;
#ifdef EMU_PACER_IDLE_PICTURE
        /* A pending input can be received while waiting for the Surface.
         * Keep it out of the idle-picture budget as well. */
        bool picture_changed = pixels || force || changed || pressed ||
                               pacer.feedback < 3 || video_renderer.cache_valid != 3;
        if (!picture_changed && !pacer.unchanged_pictures) {
            /* Each buffer sees only every other picture. Check both snapshots
             * before calling a zero-damage picture stationary. */
            picture_changed = video_renderer.view_height < video_renderer.source_height ||
                control_signature[i ^ 1u] != signature ||
                memcmp(video_renderer.previous[0], video_renderer.previous[1],
                       video_renderer.previous_pixels * sizeof(uint16_t)) != 0;
        }
        emu_pacer_picture(&pacer, picture_changed);
#endif
        control_signature[i]=signature;
        paint_us += micros() - began;
        ++paint_frames;
    } else {
        size_t bytes = (size_t) menu_width() * menu_height() * sizeof(uint16_t);
        uint16_t *menu = malloc(bytes);
        if (!menu) {
            fail("Menu allocation failed");
            for (unsigned n = 0; n < frame_pixels; ++n) out[n] = UI_BG;
            emu_ui_draw(out, surface_stride, height, menu_area.x, menu_area.y, UI_LOAD_ERROR, UI_INK, menu_area.width);
            present(i);
            redraw = 0;
            return;
        }
        paint_menu(menu);
        expand_menu(out, menu);
        free(menu);
    }
    present(i);
    redraw = 0;
}

/* A briefly busy display can still use the completed image directly from
 * the core, before another emulated frame needs to run. */
static int flush_rendered_frame(void) {
    if(!render_pending)return 1;
    int index=acquire();
    if(index<0)return 0;
    uint64_t began=micros();
    paint((unsigned)index,1);
    emu_pacer_drew(&pacer,render_started);
    emu_pacer_observe(&pacer,1,render_cost_us+micros()-began);
    render_pending=0;
    return 1;
}

static int has_game_extension(const char *name, size_t size) {
    const char *ext=EMU_EXTENSIONS;
    while(*ext){
        const char *end=strchr(ext,'|');size_t length=end?(size_t)(end-ext):strlen(ext);
        if(size>length && name[size-length-1]=='.'){
            unsigned match=1;for(size_t i=0;i<length;++i)
                if(tolower((unsigned char)name[size-length+i])!=(unsigned char)ext[i]){match=0;break;}
            if(match)return 1;
        }
        if(!end)break;ext=end+1;
    }
    return 0;
}

static void library_scan_complete(void) {
    source = library_default_source();
    count = rom_names[source].count;
    names = rom_names[source].items;
    scan_pending = 0;
    library_ready = true;
    page = selected = 0;
    menu_focus = count ? MENU_FOCUS_LIST : MENU_FOCUS_FOLDER;
    redraw = 1;
    emu_port_log("EMU LIBRARY flash=%u sd=%u folder=%u", rom_names[0].count, rom_names[1].count,
                 rom_names[ROM_LIBRARY_FOLDER].count);
}

static void library_scan_source(unsigned which) {
    source = which;
    names = rom_names[source].items;
    count = scan_errors = 0;
    /* The private folder holds the roms/ directory, the SD card holds the
     * media root the Host selected for this app. */
    int r = source ? pxa_fs_request_app_media(T_ROOT)
                   : pxa_fs_request_open(T_DIR, "roms", 4,
                                         PXA_FS_OPEN_READ | PXA_FS_OPEN_DIRECTORY);
    if (r) {
        rom_names[source].count = 0;
        if (!source) {
            library_scan_source(1);
        } else if (!library_queue_folder()) {
            library_scan_complete();
        }
    }
}

static void library_scanned(void) {
    if (directory == media || directory == library_folder.root) directory = 0;
    else close_handle(&directory);
    emu_rom_names_sort(&rom_names[source]);
    if (source == ROM_LIBRARY_PRIVATE) { library_scan_source(ROM_LIBRARY_MEDIA); return; }
    if (source == ROM_LIBRARY_MEDIA && library_queue_folder()) return;
    library_scan_complete();
}

static void open_library(void) {
    if(rom_loaded && (save_pending || writing_save || save_replace_pending || save_failed)){redraw=1;return;}
    if (file || reading_save || scan_pending) return;
    if (directory == media || directory == library_folder.root) directory = 0;
    else close_handle(&directory);
    close_handle(&media);
    for (unsigned i = 0; i < ROM_LIBRARY_SOURCES; ++i) {
        emu_rom_names_clear(&rom_names[i]);
        source_page[i] = source_selection[i] = 0;
    }
    preferred_source = source;
    count = page = selected = 0;
    library_ready = false;
    scan_pending = 1;menu_focus=0;menu_repeat_buttons=0;menu_repeat_at=0;
    mode = MENU;
    display_game_pending = 0;
    render_pending=0;
    redraw = 1;
    library_scan_source(0);
}

#define ROM_IMPORT_EXTENSIONS EMU_EXTENSIONS
#include "rom_import.h"

static void start_save(void) {
    if (!rom_loaded || save_pending || writing_save || save_replace_pending) return;
    size_t size = emu_core_save_size();
    if (!size) { snapshot_restored = false; return; }
    uint8_t *copy = realloc(save_data, size);
    if (!copy) {
        save_failed = 1;
        redraw = 1;
        emu_port_log("EMU SRAM snapshot allocation failed");
        return;
    }
    save_data = copy;
    if(!emu_core_save_export(save_data,size)){save_failed=1;redraw=1;return;}
    snapshot_restored = false;
    uint32_t crc=emu_port_crc32(0,save_data,size);
    if (save_baseline_valid && crc == saved_crc) {
        if (save_failed) {
            save_failed = 0;
            redraw = 1;
        }
        return;
    }
    save_size = size;
    save_used = 0;
    pending_save_crc = crc;
    save_failed = 0;
    save_pending = 1;
    int r = pxa_fs_request_open(T_SAVE_WRITE, save_tmp, strlen(save_tmp),
                                PXA_FS_OPEN_WRITE | PXA_FS_OPEN_CREATE | PXA_FS_OPEN_TRUNCATE);
    if (r) {
        save_pending = 0;
        save_failed = 1;
        redraw = 1;
        emu_port_log("EMU SRAM open rejected %d", r);
    }
}

static void library_return_tick(void) {
    if (!library_return_pending) return;
    const bool cancelled = mode == LOADING;
    if (cancelled || mode == PAUSED || mode == ERROR_SCREEN) {
        if (!cancelled && (save_pending || writing_save || save_replace_pending || reading_save)) return;
        if (cancelled || !save_failed) {
            emu_core_close();
            emu_video_deinit(&video_renderer);
            close_rom_source();
            close_handle(&file);
            free(rom_data);
            free(save_data);
            rom_data = save_data = NULL;
            rom_loaded = save_baseline_valid = 0;
            reading_save = display_game_pending = 0;
            if (cancelled) (void)pxa_window_keep_screen_on(0);
            emu_audio_fifo_clear(&audio_fifo);
            display_game_pending = render_pending = 0;
            release_input();
            if (!library_ready || library_folder_fresh ||
                (source == ROM_LIBRARY_FOLDER && !library_folder.root)) {
                open_library();
            } else {
                mode = MENU;
                menu_focus = MENU_FOCUS_LIST;
                redraw = 1;
            }
        }
    }
    library_return_pending = false;
}

static void return_to_library(void) {
    if (exit_requested) return;
    library_return_pending = true;
    /* Pause already checked the cartridge unless a snapshot has since
     * restored different save memory or that check needs a retry. */
    if (snapshot_restored || save_failed) start_save();
    library_return_tick();
}

/* Opening a cartridge is the baseline, including its erased battery bytes
 * when no save exists yet. Pausing it must not create an unchanged save.
 * Do not use this after loading a snapshot: that progress still needs saving. */
static void remember_save_baseline(void) {
    save_baseline_valid = 0;
    size_t size = emu_core_save_size();
    if (!size) return;
    uint8_t *copy = realloc(save_data, size);
    if (!copy) return; /* Keep the existing retry-on-save behavior. */
    save_data = copy;
    if (emu_core_save_export(save_data, size)) {
        saved_crc = emu_port_crc32(0, save_data, size);
        save_baseline_valid = 1;
    }
}

static int ensure_display_surface(void);

static void game_ready(void) {
    reading_save = 0;
    if (!surface) {
        if (ensure_display_surface()) fail("Cannot create game display");
        else display_game_pending = 1;
        return;
    }
    display_game_pending = 0;
    remember_save_baseline();
    emu_core_set_audio_enabled(audio!=0);
    rom_loaded = 1;
    if (register_display_buffers()) { fail("Cannot allocate game display"); return; }
    if (!menu_dismiss()) { fail("Cannot dismiss menu"); return; }
    mode = PLAYING;
    release_input();
    emu_schedule_reset(&schedule);emu_pacer_reset(&pacer);core_avg_us=0;clear_frames=3;render_pending=0;
    metric_at = micros();
    n_frames = n_present = skipped = cpu_us = paint_us = paint_frames = paint_pixels = audio_dropped = 0;
    tick_us = tick_count = 0;
    emu_audio_reset(&audio_state);
    if(audio)emu_audio_configure(&audio_state,audio_rate,audio_channels);
    emu_audio_fifo_clear(&audio_fifo);
    emu_video_sync(&video_renderer);
    emu_port_log("EMU READY name=%s model=%u hz_x10000=%u bytes=%u crc=%08x sram=%u load_us=%llu read_calls=%u",
                names[selected], emu_core_model(), (unsigned)(UINT64_C(10000)*EMU_CLOCK_HZ/EMU_FRAME_CYCLES), (unsigned) rom_size,
                emu_core_checksum(), (unsigned) emu_core_sram_size(), (unsigned long long)(metric_at-rom_load_started), rom_stream_calls);
}

static void read_cartridge_save(void) {
    const char *tag = EMU_SAVE_TAG;
#ifdef PXA_EMU_NATIVE_GBA
    if (emu_gba_native_active()) tag = "gba-native";
#endif
    snprintf(save_path, sizeof(save_path), "%s-%08x.sav", tag, emu_core_checksum());
    snprintf(save_tmp, sizeof(save_tmp), "%s.tmp", save_path);
    saved_crc = 0; save_baseline_valid = 0;
    if(!emu_core_save_size()){game_ready();return;}
    reading_save = 1;
    int r = pxa_fs_request_open(rom_load_token(T_SAVE_READ), save_path, strlen(save_path), PXA_FS_OPEN_READ);
    if (r) game_ready();
}

#ifdef PXA_EMU_NATIVE_GBA
static void fallback_to_gpsp(int32_t status) {
    emu_port_log("EMU NATIVE GBA fallback status=%d", status);
    prefer_native = false;
    const char *notice = pxa_i18n_cstr(&i18n, PXA_MSG_UI_CORE_FALLBACK);
    pxa_window_show_toast(3000, notice, strlen(notice));
}

static bool try_native_cartridge(void) {
    if (!prefer_native || rom_size < EMU_ROM_MIN_SIZE || rom_size > EMU_ROM_LIMIT) return false;
    const int status = emu_gba_native_open(rom_load_token(T_NATIVE_GBA), file, (uint32_t)rom_size);
    if (status) {
        fallback_to_gpsp(status);
        return false;
    }
    native_open_pending = true;
    rom_file.handle = file;
    file = 0;
    return true;
}
#endif
static void finish_rom(void) {
    const char *error;
    if(rom_paged){
        rom_file.handle=file;file=0;
        rom_source_t source={&rom_file,pxa_rom_read,rom_size,rom_stream_crc};
#ifdef EMU_ROM_CACHE_PREFIX_BYTES
        uint8_t *prefix = rom_cache_prefix;
        rom_cache_prefix = NULL;
        error=emu_core_load_verified_source(&source,EMU_ROM_CACHE_BUDGET,prefix);
#else
        error=emu_core_load_source(&source,EMU_ROM_CACHE_BUDGET);
#endif
    }else {close_handle(&file);error=emu_core_load(rom_data,rom_size);}
    if(!error && emu_core_rom_cache()->error)error="Cartridge paging read failed";
    if (error) { emu_core_close(); close_rom_source(); free(rom_data); rom_data=NULL; fail(error); return; }
    read_cartridge_save();
}

static void select_rom(unsigned n) {
    if (n >= count || save_pending || writing_save || save_replace_pending) return;
    emu_core_close();
    close_rom_source();
    rom_loaded = 0;
    snapshot_restored = false;
    free(rom_data);
    rom_data = NULL;
    rom_size = rom_used = 0;
    rom_stream_capacity = ROM_STREAM_READ_BYTES;
    rom_stream_calls = 0;
    if (++rom_load_generation == 0) ++rom_load_generation;
    rom_paged = 0;
    selected = n;
    mode = LOADING;
    display_game_pending = 0;
    if (ensure_display_surface()) { fail("Cannot create game display"); return; }
    (void)pxa_window_keep_screen_on(1);
    rom_load_started = micros();
#if EMU_NATIVE_RGB565_SCALE && !EMU_HAS_INDEXED_VIDEO
    if (!raster_requested) {
        raster_requested = 1;
        (void)pxa_game_render_create_raster(T_RASTER, 1);
    }
#endif
    redraw = 1;
    release_input();
    emu_schedule_reset(&schedule);
    int r = emu_rom_open(rom_load_token(T_ROM), source == ROM_LIBRARY_FOLDER ? library_folder.root : media,
                         source, names[n]);
    if (r) fail("ROM open request failed");
}

static void audio_failure(const char *stage, int status) {
    close_handle(&audio);
    close_handle(&audio_pending);
    close_handle(&permission);
    emu_audio_fifo_clear(&audio_fifo);
    audio_requested = 0;
    audio_failed = 1;
    redraw = 1;
    emu_port_log("EMU SOUND FAILED stage=%s status=%d", stage, status);
}


static emulator_audio_preferences_t audio_preferences;
static void start_audio(void) {
    if (audio || audio_requested) return;
    audio_requested = 1;
    audio_failed = 0;
    redraw = 1;
    uint8_t packet[160];
    uint32_t size;
    if (!pxa_permission_build(packet, sizeof(packet), PXA_PERMISSION_ACQUIRE, T_AUDIO_PERMISSION,
                              "audio.playback", 14, (const uint8_t *) "media", 5, &size)) {
        audio_failure("permission-build", -1);
        return;
    }
    int status = pxa_control_packet(packet, size);
    if (status) audio_failure("permission-request", status);
    else emu_port_log("EMU SOUND STARTING");
}

static void apply_audio_preference(bool enabled) {
    if (enabled) { start_audio(); return; }
    close_handle(&audio);
    close_handle(&audio_pending);
    close_handle(&permission);
    emu_audio_fifo_clear(&audio_fifo);
    audio_requested = audio_failed = 0;
    redraw = 1;
    emu_port_log("EMU SOUND OFF");
}

static void request_audio(void) {
    if (audio_requested && !audio) return;
    bool enabled = !(audio || audio_requested);
    if (emulator_audio_preferences_set(&audio_preferences, enabled))
        emu_port_log("Sound preference could not be saved: %d", audio_preferences.error);
    apply_audio_preference(enabled);
}

static unsigned pcm_write_limit(void) {
    /* The Host accepts at most 20 ms of PCM per write. */
    unsigned limit = (audio_rate ? audio_rate / 50u : 320u) * audio_channels;
    if (!limit) return 320u;
    return limit < EMU_AUDIO_OUT_MAX ? limit : EMU_AUDIO_OUT_MAX;
}

static unsigned write_audio(int16_t *pcm, unsigned samples, unsigned buffered_samples) {
    int written = pxa_audio_write_pcm(audio, (uint8_t *)pcm, samples * sizeof(*pcm));
    if (written == PXA_STATUS_WOULD_BLOCK || written == 0) return 0;
    if (written < 0 || (unsigned)written > samples * sizeof(*pcm) || (written & 1)) {
        audio_dropped += buffered_samples;
        audio_failure("pcm-write", written);
        return 0;
    }
    return (unsigned)written / sizeof(*pcm);
}

static void drain_audio(void) {
    if (!audio || !audio_fifo.count) return;
    unsigned limit = pcm_write_limit();
    for(unsigned attempt=0;attempt<4 && audio_fifo.count;++attempt) {
        unsigned samples;
        int16_t *pcm = emu_audio_fifo_peek(&audio_fifo, limit, &samples);
        unsigned written = write_audio(pcm, samples, audio_fifo.count);
        if (!written) break;
        emu_audio_fifo_consume(&audio_fifo, written);
    }
}

static void enqueue_audio(int16_t *pcm, unsigned samples) {
    if (!audio || !samples) return;
    /* Send the current conversion directly if nothing is queued. Keep only
     * the unwritten tail after a short write or when the Host is busy. */
    if (!audio_fifo.count && samples <= pcm_write_limit()) {
        unsigned written = write_audio(pcm, samples, samples);
        if (audio && written < samples)
            audio_dropped += emu_audio_fifo_push(&audio_fifo, pcm + written, samples - written);
        return;
    }
    if(samples>EMU_AUDIO_FIFO_SAMPLES-audio_fifo.count)drain_audio();
    if(!audio)return;
    audio_dropped += emu_audio_fifo_push(&audio_fifo, pcm, samples);
    /* LCD/core work may have freed sink capacity since io_tick. Bounded,
     * nonblocking writes also handle ring-wrap fragments and catch-up frames. */
    drain_audio();
}

static __attribute__((noinline)) void io_tick(void) {
    drain_audio();
    if(pending_buffer>=0)present((unsigned)pending_buffer);
    if (file && (rom_data || rom_paged) && mode == LOADING && !reading_save && rom_used < rom_size) {
        uint64_t started = micros();
        const size_t scratch_capacity = pxa_rom_capacity(&rom_file);
        for (unsigned k = 0; k < ROM_STREAM_MAX_CALLS && micros() - started < ROM_STREAM_SLICE_US; ++k) {
            size_t left = rom_size - rom_used;
            size_t capacity = rom_stream_capacity;
            uint8_t *out;
#ifdef EMU_ROM_CACHE_PREFIX_BYTES
            if (rom_cache_prefix && rom_used < EMU_ROM_CACHE_PREFIX_BYTES) {
                const size_t prefix_left = EMU_ROM_CACHE_PREFIX_BYTES - rom_used;
                if (left > prefix_left) left = prefix_left;
                out = rom_cache_prefix + rom_used;
            } else
#endif
            if (rom_paged) {
                if (capacity > scratch_capacity) capacity = scratch_capacity;
                out = pxa_rom_packet(&rom_file) + PXA_FS_READ_AT_HEADER_BYTES;
            } else {
                out = rom_data + rom_used;
            }
            if (left > capacity) left = capacity;
            ++rom_stream_calls;
            int r = pxa_fs_read(file,out,left);
            if (r == PXA_STATUS_WOULD_BLOCK) break;
            if ((r == PXA_STATUS_INVALID_ARGUMENT || r == PXA_STATUS_UNSUPPORTED) &&
                left > PXA_ROM_LEGACY_READ_BYTES) {
                rom_stream_capacity = PXA_ROM_LEGACY_READ_BYTES;
                continue;
            }
            if (r <= 0 || (unsigned) r > left) {
                close_handle(&file); close_rom_source(); free(rom_data); rom_data=NULL;
                fail("ROM read failed or truncated"); break;
            }
            if(rom_paged)rom_stream_crc=rom_crc32(rom_stream_crc,out,(unsigned)r);
            rom_used += r;
            if (rom_used == rom_size) {
                if (!rom_paged) finish_rom();
                else {
                    emu_port_log("EMU ROM verified read_bytes=%u chunk=%u elapsed_us=%llu", (unsigned)rom_used,
                                (unsigned)capacity, (unsigned long long)(micros()-rom_load_started));
                    /* Positional reads restore the original cursor. Keep it
                     * at zero, especially on Hosts that walk the FAT chain. */
                    if (pxa_fs_request_seek(rom_load_token(T_ROM_REWIND),file,0,PXA_FS_SEEK_START)) {
                        close_handle(&file); close_rom_source(); fail("Cannot rewind ROM after verification");
                    }
                }
                break;
            }
        }
    }
    if (file && reading_save) {
        size_t size = emu_core_save_size();
        if (save_used < size) {
            unsigned chunk = size - save_used;
            if (chunk > 4096) chunk = 4096;
            int r = pxa_fs_read(file, save_data + save_used, chunk);
            if (r > 0 && (unsigned) r <= chunk) save_used += r;
            else if (r != PXA_STATUS_WOULD_BLOCK) {
                close_handle(&file);
                if(r==0 && emu_core_save_import(save_data,save_used)) {
                    saved_crc=emu_port_crc32(0,save_data,save_used);game_ready();
                } else {reading_save=0;fail("Cannot read saved progress; original file retained");}
            }
        }
        if (reading_save && save_used == size) {
            if(!emu_core_save_import(save_data,size)){close_handle(&file);reading_save=0;fail("Invalid saved progress");return;}
            saved_crc = emu_port_crc32(0, save_data, size);
            close_handle(&file);
            game_ready();
        }
    }
    if (writing_save && save_file) {
        unsigned chunk = save_size - save_used;
        if (chunk > 4096) chunk = 4096;
        int r = pxa_fs_write(save_file, save_data + save_used, chunk);
        if (r > 0 && (unsigned) r <= chunk) save_used += r;
        else if (r != PXA_STATUS_WOULD_BLOCK) {
            emu_port_log("EMU SRAM write failed %d", r);
            close_handle(&save_file);
            writing_save = 0;
            save_failed = 1;
            redraw = 1;
        }
        if (writing_save && save_used == save_size) {
            close_handle(&save_file);
            writing_save = 0;
            uint8_t packet[200];
            uint32_t size;
            if (pxa_fs_build_replace(packet, sizeof(packet), T_SAVE_REPLACE, save_tmp, strlen(save_tmp),
                                     save_path, strlen(save_path), &size) && !pxa_control_packet(packet, size))
                save_replace_pending = 1;
            else {save_failed=1;redraw=1;emu_port_log("EMU SRAM replace rejected");}
        }
    }
}

static void menu_controller_repeat(uint64_t now);

static __attribute__((noinline)) void tick(uint64_t now) {
    if (sd_media_path_pending) {
        if (!sd_media_path_started) sd_media_path_started = now;
        else if (now - sd_media_path_started >= UINT64_C(3000000)) {
            sd_media_path_pending = 0;
            redraw = 1;
        }
    }
    io_tick();
    exit_tick();
    if (background) return;
    if (mode != PLAYING) {
        library_return_tick();
        slots_tick();
        menu_controller_repeat(now);
        if (redraw) {
            if (system_menu_supported) paint_system_menu();
            else { int i = acquire(); if (i >= 0) paint(i, 0); }
        }
        return;
    }
    const bool display_busy = render_pending && !flush_rendered_frame();
    if (display_busy && mode != PLAYING) return;
    const uint64_t started = micros();
    emu_schedule_tick(&schedule, started);
    if (display_busy && emu_schedule_due(&schedule, started)) {
        /* Retire the old image before advancing the core. Display backpressure
         * must leave the game clock, input sampling and PCM running. */
        emu_pacer_observe(&pacer, 1, render_cost_us);
        render_pending = 0;
    }
    uint64_t frame_started = started;
    while (emu_schedule_due(&schedule, frame_started)) {
        emu_pacer_tick(&pacer,frame_started,emu_core_rate(),display_divisor);
        const emu_frame_controls_t sampled = emu_frame_consume(&game_input);
#ifdef EMU_PACER_IDLE_PICTURE
        if (sampled.player1 || sampled.player2) emu_pacer_picture(&pacer, 1);
#endif
        int draw_due=emu_pacer_due(&pacer,frame_started) && !display_busy && pending_buffer<0;
        /* The drawn frame includes PPU work. Let the pacer measure skipped
         * frames separately before deciding that simulation is too slow. */
        /* Render to the core's native buffer while the prior LCD DMA runs.
         * Dynamic hires/overscan geometry is resolved before Surface painting. */
        uint16_t p = sampled.player1;
        if((p&(EMU_PAD_LEFT|EMU_PAD_RIGHT))==(EMU_PAD_LEFT|EMU_PAD_RIGHT))p&=~EMU_PAD_LEFT;
        if((p&(EMU_PAD_UP|EMU_PAD_DOWN))==(EMU_PAD_UP|EMU_PAD_DOWN))p&=~EMU_PAD_UP;
        uint64_t t=micros();
#if EMU_HAS_INDEXED_VIDEO
        emu_core_set_indexed_output(raster_context != 0);
#endif
        emu_core_frame_render(p, sampled.player2, draw_due);
        if(emu_core_rom_cache()->error){rom_loaded=0;close_handle(&audio);emu_core_close();close_rom_source();fail("ROM read failed; check storage and reopen game");break;}
        if(draw_due) {
            unsigned old_w=video_renderer.view_width,old_h=video_renderer.view_height;
            emu_video_sync(&video_renderer);
            if(old_w!=video_renderer.view_width || old_h!=video_renderer.view_height)clear_frames=3;
        }
        uint64_t frame_us = micros() - t;
        cpu_us += frame_us;
        core_avg_us = core_avg_us ? (core_avg_us * 7u + frame_us) / 8u : frame_us;
        ++n_frames;
        emu_schedule_step(&schedule, frame_started);
        int index=draw_due?acquire():-1;
        if (index >= 0) { paint(index,1);emu_pacer_drew(&pacer,frame_started); }
        else if(!draw_due)++skipped;
        if (audio) {
            EMU_PROFILE_SCOPE(EMU_PROFILE_OUTPUT);
            size_t frames = 0;
            const int16_t *pcm = emu_core_audio(&frames);
            unsigned produced = emu_audio_convert(&audio_state, pcm, frames, pcm_out, EMU_AUDIO_OUT_MAX/audio_channels);
            enqueue_audio(pcm_out, produced * audio_channels);
        }
        const uint64_t finished = micros();
        if(draw_due && index<0){
            render_pending=1;render_started=frame_started;render_cost_us=finished-frame_started;
            break;
        }
        emu_pacer_observe(&pacer,draw_due,finished-frame_started);
        if (finished - started >= 24000) break;
        frame_started = finished;
    }
    uint64_t wall_now = micros();
    tick_us += wall_now - started;
    ++tick_count;
    if (wall_now >= metric_at + 5000000) {
        uint64_t elapsed = wall_now - metric_at;
        if(rom_paged){const rom_cache_t *cache=emu_core_rom_cache();
            emu_port_log("EMU ROM cache_bytes=%u hits=%llu misses=%llu evictions=%llu io_bytes=%llu io_us=%llu max_io_us=%llu",
                cache->count*cache->page_size,(unsigned long long)cache->hits,(unsigned long long)cache->misses,
                (unsigned long long)cache->evictions,(unsigned long long)rom_file.read_bytes,
                (unsigned long long)rom_file.read_us,(unsigned long long)rom_file.max_read_us);
        }
        emu_port_log("EMU PERF system=" EMU_SYSTEM_TAG " version=" EMU_APP_VERSION " rom_crc=%08x wall_us=%llu frames=%llu elapsed_us=%llu sim_x100=%llu submit_x100=%llu cpu_avg_us=%llu core_avg_us=%llu paint_avg_us=%llu debt=%llu sound=%u rate_num=%u rate_den=%u",
                    emu_core_checksum(), (unsigned long long) wall_now, (unsigned long long) n_frames,
                    (unsigned long long) elapsed, (unsigned long long) (n_frames * 100000000 / elapsed),
                    (unsigned long long) (n_present * 100000000 / elapsed),
                    (unsigned long long) (cpu_us / (n_frames ? n_frames : 1)),
                    (unsigned long long) core_avg_us,
                    (unsigned long long) (paint_frames ? paint_us / paint_frames : 0),
                    (unsigned long long)(schedule.debt/(UINT64_C(1000000)*EMU_FRAME_CYCLES)),audio?1u:0u,emu_core_info.rate_num,emu_core_info.rate_den);
        emu_port_log("EMU STATS wall_us=%llu skipped=%llu audio_drop=%llu model=%u keys_auto=%u fit=%u paint_pixels=%llu draw_us=%u skip_us=%u interval_q16=%u feedback=%u native=%llu native_fallback=%llu differential=%llu",
                    (unsigned long long)wall_now, (unsigned long long)skipped,
                    (unsigned long long)audio_dropped, emu_core_model(), controls.controller_hidden,
                    video_renderer.fit,(unsigned long long)paint_pixels,pacer.draw_us,pacer.skip_us,pacer.interval_q16,pacer.feedback,(unsigned long long)native_frames,(unsigned long long)native_fallback,(unsigned long long)differential_frames);
        if(surface) {
            uint8_t packet[80];uint32_t size;
            if(pxa_surface_build_query_state(packet,sizeof(packet),T_STATS,surface,&size))pxa_control_packet(packet,size);
        }
        metric_at = wall_now;
        n_frames = n_present = skipped = cpu_us = paint_us = paint_frames = paint_pixels = audio_dropped = 0;
        tick_us = tick_count = 0;
    }
}

static void pause_game(void) {
    mode = PAUSED;
    (void)pxa_window_keep_screen_on(0);
    render_pending=0;
    pause_selected = pause_top = 0;
    redraw = 1;
    release_input();
    emu_schedule_reset(&schedule);
    start_save();
    emu_audio_fifo_clear(&audio_fifo);
    if (audio) pxa_audio_flush(++save_cookie + 1000, audio);
}

static void pause_action(unsigned choice) {
    if (choice == 0) {
        if (!menu_dismiss()) return;
        library_return_pending = false;
        clear_frames=3;
        mode = PLAYING;
        (void)pxa_window_keep_screen_on(1);
        emu_schedule_reset(&schedule);
        emu_pacer_resume(&pacer);
    } else if (choice == 1) {
        return_to_library();
    } else if (choice == 2) {
        library_return_pending = false;
#ifdef PXA_EMU_NATIVE_GBA
        if (emu_gba_native_active()) {
            const char *notice = pxa_i18n_cstr(&i18n, PXA_MSG_UI_CORE_CARTRIDGE_SAVES);
            pxa_window_show_toast(3000, notice, strlen(notice));
            return;
        }
#endif
        slots_open();
    } else if (choice == 3) {
        request_audio();
    } else if (choice == 4) {
        emu_controls_cycle(&controls);clear_frames=3;
        release_input();
        redraw = 1;
    } else if (choice == 5) {
        display_divisor=display_divisor%4+1;
        redraw=1;
    } else if (choice == 6) {
        emu_video_set_fit(&video_renderer,menu_area,!video_renderer.fit);clear_frames=3;
        redraw=1;
    } else if (choice == 7) {
        request_exit();
    }
}

#include "slots.h"

static void request_exit(void) {
    if(slot_phase)return;
    library_return_pending = false;
    exit_requested = 1;
    release_input();
    start_save();
    if (mode == PLAYING) pause_game();
    redraw = 1;
}

static void exit_tick(void) {
    if (!exit_requested || audio_preferences.saving || save_pending || writing_save || save_replace_pending || slot_phase) return;
    exit_requested = 0;
    if (save_failed) { redraw = 1; return; }
    exit_requested = 2;
    if (pxa_control_call(PXA_WINDOW_SERVICE, 4, 0, NULL, 0)) {
        exit_requested = 0;
        pxa_window_show_toast(3000, UI_EXIT_BACK, strlen(UI_EXIT_BACK));
    }
}

#include "menu_controller.h"

#include "menu_list_pointer.h"

enum menu_action {
    MENU_ACTION_NONE, MENU_ACTION_FIRST, MENU_ACTION_SECOND, MENU_ACTION_THIRD, MENU_ACTION_FOURTH,
    MENU_ACTION_FLASH, MENU_ACTION_MEDIA, MENU_ACTION_FOLDER, MENU_ACTION_CHOOSE_FOLDER, MENU_ACTION_CORE, MENU_ACTION_RESUME, MENU_ACTION_RETRY,
    MENU_ACTION_CONFIRM_DELETE, MENU_ACTION_CANCEL_DELETE
};

static struct {
    enum menu_action action;
    unsigned pointer, mode;
    int x, y;
} menu_press;

static void menu_pointer_reset(void) {
    drag_active = 0;
    menu_press.action = MENU_ACTION_NONE;
}

static enum menu_action menu_action_at(int x, int y) {
    if (mode == PAUSED && menu_hit(menu_resume_box(), x, y)) return MENU_ACTION_RESUME;
    if (mode == ERROR_SCREEN && menu_hit(menu_retry_box(), x, y)) return MENU_ACTION_RETRY;
    if (mode == STATES && !slot_phase) {
        if (slot_delete_pending) {
            if (menu_hit(menu_slot_confirmation(0), x, y)) return MENU_ACTION_CONFIRM_DELETE;
            if (menu_hit(menu_slot_confirmation(1), x, y)) return MENU_ACTION_CANCEL_DELETE;
            return MENU_ACTION_NONE;
        }
        for (unsigned i = 0; i < 4; ++i) {
            if (!menu_hit(menu_slot_footer(i), x, y)) continue;
            if ((i == 1 || i == 2) && !slot_selection_available()) return MENU_ACTION_NONE;
            return MENU_ACTION_FIRST + i;
        }
    }
    if (mode == MENU && !scan_pending && !import_pending) {
        if ((!count && menu_hit(menu_empty_folder_box(), x, y)) ||
            (count && menu_hit(menu_footer(3, true), x, y))) return MENU_ACTION_CHOOSE_FOLDER;
        for (unsigned i = 0; i < 3; ++i)
            if (menu_hit(menu_footer(i, count != 0), x, y)) return MENU_ACTION_FIRST + i;
        const unsigned tabs = library_visible_sources();
        const unsigned slots = library_source_slots(tabs);
        unsigned index = 0;
        for (unsigned n = 0; n < ROM_LIBRARY_SOURCES; ++n) {
            if (!library_source_visible(n)) continue;
            if (menu_hit(library_tab(slots, index++), x, y)) return MENU_ACTION_FLASH + n;
        }
#ifdef PXA_EMU_NATIVE_GBA
        if (slots > tabs && menu_hit(library_tab(slots, tabs), x, y)) return MENU_ACTION_CORE;
#endif
    }
    return MENU_ACTION_NONE;
}

static void menu_run_action(enum menu_action action) {
    if (action == MENU_ACTION_RESUME) {
        pause_action(0);
    } else if (action == MENU_ACTION_RETRY) {
        return_to_library();
    } else if (action >= MENU_ACTION_FLASH && action <= MENU_ACTION_FOLDER) {
        switch_library_source(action - MENU_ACTION_FLASH);
        menu_focus = MENU_FOCUS_SOURCE;
        redraw = 1;
#ifdef PXA_EMU_NATIVE_GBA
    } else if (action == MENU_ACTION_CORE) {
        prefer_native = !prefer_native;
        menu_focus = MENU_FOCUS_CORE;
        redraw = 1;
#endif
    } else if (mode == STATES) {
        if (action == MENU_ACTION_CONFIRM_DELETE) slot_delete();
        else if (action == MENU_ACTION_CANCEL_DELETE) slot_cancel_delete();
        else if (action == MENU_ACTION_FIRST) slot_new();
        else if (action == MENU_ACTION_SECOND) slot_load(slot_selected);
        else if (action == MENU_ACTION_THIRD) slot_delete();
        else { slot_delete_pending = 0; mode = PAUSED; redraw = 1; }
    } else if (mode == MENU) {
        if (action == MENU_ACTION_FIRST) open_library();
        else if (action == MENU_ACTION_SECOND) import_roms();
        else if (action == MENU_ACTION_CHOOSE_FOLDER) library_choose_folder();
        else request_exit();
    }
}

static void menu_pointer(const pxa_ui_pointer_data_t *p, int x, int y) {
    if (menu_press.action != MENU_ACTION_NONE) {
        if (p->pointer_id != menu_press.pointer) return;
        const enum menu_action action = menu_press.action;
        const bool same = mode == menu_press.mode && menu_action_at(x, y) == action &&
                          abs(x - menu_press.x) <= 8 && abs(y - menu_press.y) <= 8;
        if (!same || p->phase == PXA_POINTER_UP) menu_press.action = MENU_ACTION_NONE;
        if (same && p->phase == PXA_POINTER_UP) menu_run_action(action);
        return;
    }
    if (p->phase == PXA_POINTER_DOWN && !drag_active) {
        const enum menu_action action = menu_action_at(x, y);
        if (action != MENU_ACTION_NONE) {
            menu_press.action = action;
            menu_press.pointer = p->pointer_id;
            menu_press.mode = mode;
            menu_press.x = x;
            menu_press.y = y;
            return;
        }
    }
    if (mode == MENU || mode == PAUSED || mode == STATES) list_pointer(p, x, y);
}

static uint16_t map_buttons(uint32_t b) {
    uint16_t pad = 0;
    if (b & PXA_CONTROLLER_RIGHT) pad |= EMU_PAD_RIGHT;
    if (b & PXA_CONTROLLER_LEFT) pad |= EMU_PAD_LEFT;
    if (b & PXA_CONTROLLER_UP) pad |= EMU_PAD_UP;
    if (b & PXA_CONTROLLER_DOWN) pad |= EMU_PAD_DOWN;
    if (b & PXA_CONTROLLER_A) pad |= EMU_PAD_A;
    if (b & PXA_CONTROLLER_B) pad |= EMU_PAD_B;
    if (b & PXA_CONTROLLER_X) pad |= EMU_PAD_X;
    if (b & PXA_CONTROLLER_Y) pad |= EMU_PAD_Y;
    if (b & PXA_CONTROLLER_L) pad |= EMU_PAD_L;
    if (b & PXA_CONTROLLER_R) pad |= EMU_PAD_R;
    if (b & PXA_CONTROLLER_SELECT) pad |= EMU_PAD_SELECT;
    if (b & PXA_CONTROLLER_START) pad |= EMU_PAD_START;
    return pad;
}

static void pointer(const pxa_ui_pointer_data_t *p) {
    if (p->pointer_id >= EMU_TOUCH_CONTACTS || background) return;
    const unsigned id = p->pointer_id + 1;
    if (p->phase == PXA_POINTER_UP || p->phase == PXA_POINTER_CANCEL || mode != PLAYING)
        emu_frame_set_touch(&game_input, p->pointer_id, 0, mode == PLAYING && p->phase == PXA_POINTER_UP);
    menu_repeat_buttons=0;menu_repeat_at=0;
    if (p->phase == PXA_POINTER_CANCEL) {
        if (pause_pointer == id) pause_pointer = 0;
        if (drag_active && drag_id == p->pointer_id) drag_active = 0;
        if (menu_press.pointer == p->pointer_id) menu_press.action = MENU_ACTION_NONE;
        return;
    }
    /* UI pointers are in dp, while the mapped Surface is in panel pixels. */
    int x = (int)((int64_t)p->x * input_density_q16 / (65536 * (int64_t)input_scale));
    int y = (int)((int64_t)p->y * input_density_q16 / (65536 * (int64_t)input_scale));
    if (mode == PLAYING) {
        if (controls.controller_hidden && p->phase == PXA_POINTER_DOWN) {
            controls.controller_hidden = 0;
            clear_frames = 3;
        }
        const int bit = emu_controls_hit(&controls, x, y);
        if (pause_pointer == id) {
            if (p->phase == PXA_POINTER_UP || bit >= 0) pause_pointer = 0;
            if (p->phase == PXA_POINTER_UP && bit < 0) pause_game();
            return;
        }
        if (p->phase == PXA_POINTER_UP) return;
        if (bit < 0) {
            emu_frame_set_touch(&game_input, p->pointer_id, 0, false);
            if (p->phase == PXA_POINTER_DOWN && !pause_pointer) pause_pointer = id;
            return;
        }
        emu_frame_set_touch(&game_input, p->pointer_id, (uint16_t)bit, false);
        return;
    }
    /* An up outside the safe area still has to disarm its captured action. */
    x = (int)((((int64_t)x - menu_area.x) * 65536) / menu_zoom());
    y = (int)((((int64_t)y - menu_area.y) * 65536) / menu_zoom());
    menu_pointer(p, x, y);
}

static void update_locale(void) {
    redraw = 1;
    emu_port_log("EMU LOCALE %s", i18n.locale);
}

static void frontend_reset_video(void) {
    unsigned hidden=controls.controller_hidden;
    unsigned fit=video_renderer.fit;
    pending_buffer=-1;render_pending=0;surface_stride=0;clear_frames=3;
    emu_video_deinit(&video_renderer);
    emu_controls_init(&controls,width,height,menu_area);
    controls.controller_hidden=hidden;
    emu_video_init_display(&video_renderer,width,height,menu_area,display_corner_radii,fit);
}
#define frontend_display_canvas emu_display_canvas
#include "surface_resize.h"
#undef frontend_display_canvas

static int ensure_display_surface(void) {
    if (surface || display_surface_pending) return PXA_STATUS_OK;
    return request_display_surface();
}

int32_t pxa_app_start(const uint8_t *config, uint32_t size) {
    pxa_i18n_init_from_start_config(&i18n, &pxa_app_i18n_bundle, config, size);
    pxa_ui_environment_t env = {0};
    if (pxa_ui_parse_start_environment(config, size, &env)) {
        width = env.width;
        height = env.height;
        input_density_q16 = env.density_q16;
    }
    display_environment=env;
    menu_environment(&env);
    input_scale = emu_display_canvas(&width, &height);
    if (!input_scale) return PXA_STATUS_INVALID_ARGUMENT;
    emu_port_log("EMU DISPLAY canvas=%ux%u input_scale=%u density_q16=%u", width, height, input_scale, input_density_q16);
    pxa_window_fullscreen();(void)pxa_app_prefer_landscape();
    pxa_window_request_snapshot(T_WINDOW);
    (void)pxa_ui_theme_get(T_MENU_THEME);
    uint8_t packet[512];
    uint32_t n;
    pxa_ui_transaction_t tx = {0};
    if (!pxa_ui_transaction_begin(&tx, 1, PXA_UI_TRANSACTION_REPLACE_SURFACE, packet, sizeof(packet)) ||
        !pxa_ui_create(&tx, 1, 0, 0, PXA_UI_NODE_ROOT) ||
        !pxa_ui_set_rgba(&tx, 1, PXA_UI_PROPERTY_BACKGROUND, 0) ||
        !pxa_ui_set_event_mask(&tx, 1, PXA_UI_EVENT_MASK_POINTER | PXA_UI_EVENT_MASK_CONTROLLER_STATE) ||
        !pxa_ui_transaction_commit(&tx)) return PXA_STATUS_INTERNAL;
    emu_controls_init(&controls,width,height,menu_area);
    update_locale();
    emu_video_init_display(&video_renderer,width,height,menu_area,display_corner_radii,1);
#if EMU_HAS_INDEXED_VIDEO
    pxa_game_render_create_raster(T_RASTER,256);
#endif
    /* The retained library can draw while the Host applies landscape. */
    if (!system_menu_supported) {
        int status = ensure_display_surface();
        if (status) return status;
    }
    int r = pxa_clock_set_period(16);
    if (r) return r;
    pxa_clock_limits(T_LIMITS);
    pxa_fs_request_path(PXA_FS_MAKE_DIRECTORY, T_MKDIR, "roms", 4);
    /* The media path query needs FS 0.4. Older Hosts still expose the media
     * root, so the query stays optional. */
    sd_media_path[0] = 0;
    sd_media_path_started = 0;
    sd_media_path_pending = pxa_fs_request_app_media_path(T_MEDIA_PATH) == PXA_STATUS_OK;
    if (!sd_media_path_pending) {
        emu_port_log("EMU SD media path unavailable on this Host");
    }
    emu_core_set_log_sink(core_log);
#ifdef PXA_EMU_NATIVE_GBA
    native_available = emu_gba_native_available();
    prefer_native = false;
#endif
    pxa_directory_grant_restore(&library_folder);
    open_library();
    emulator_audio_preferences_start(&audio_preferences, apply_audio_preference);
    return 0;
}

void pxa_app_stop(uint32_t reason) {
    (void) reason;
    emu_core_set_log_sink(NULL);
    emu_video_deinit(&video_renderer);
    emu_core_close();
    close_rom_source();
    free(rom_data);
    free(save_data);
    free(slot_data);slot_data=NULL;slot_dir=slot_file=0;slot_phase=slot_open_pending=0;
    free(frames_raw);
    frames = NULL;
    frames_raw = NULL;
    rom_data = save_data = NULL;
}

int32_t pxa_app_on_event(const uint8_t *data, uint32_t size) {
    pxa_event_t e;
    if (!pxa_parse_event(data, size, &e)) return PXA_EVENT_UNHANDLED;
    if (library_folder_event(&e)) return PXA_EVENT_HANDLED;
#ifdef PXA_EMU_NATIVE_GBA
    int32_t native_status;
    uint64_t native_handle;
    if ((unsigned)e.token == T_NATIVE_GBA && (e.token >> 32) &&
        emu_gba_native_result(&e, e.token, &native_status, &native_handle)) {
        if (mode != LOADING || e.token != rom_load_token(T_NATIVE_GBA) || !native_open_pending) {
            if (native_handle) (void)pxa_close_handle(native_handle);
        } else if (native_status) {
            fallback_to_gpsp(native_status);
            /* Reopen for gpSP: the native Host may have advanced the file's
             * positional-read cookies before its OPEN failed. */
            select_rom(selected);
        } else {
            native_open_pending = false;
            emu_gba_native_accept(native_handle, &e);
            read_cartridge_save();
        }
        return PXA_EVENT_HANDLED;
    }
#endif
    if (emulator_audio_preferences_event(&audio_preferences, &e, apply_audio_preference)) {
        if (audio_preferences.error) emu_port_log("Sound preference storage status=%d", audio_preferences.error);
        return PXA_EVENT_HANDLED;
    }
    if(e.service==PXA_GAME_RENDER_SERVICE && e.token==T_RASTER){
        pxa_game_render_raster_result_t r;
        if(pxa_game_render_parse_raster(&e,T_RASTER,&r) && !r.status)raster_context=r.handle;
        emu_port_log("EMU RASTER context=%u",(unsigned)(raster_context!=0));return PXA_EVENT_HANDLED;
    }
    int locale_changed = pxa_i18n_handle_event(&i18n, &e);
    if (locale_changed) { if (locale_changed == 1) update_locale(); return PXA_EVENT_HANDLED; }

    uint64_t now;
    if (pxa_clock_parse_tick(&e, &now)) { tick(now); return PXA_EVENT_HANDLED; }
    if (e.token == T_STATS && e.service == PXA_SURFACE_SERVICE) {
        pxa_surface_state_t state;
        if (pxa_surface_parse_state(&e, T_STATS, &state) && !state.status)
            emu_port_log("EMU DISPLAY version=" EMU_APP_VERSION " wall_us=%llu submitted=%llu consumed=%llu replaced=%llu free=%u",
                        (unsigned long long) micros(), (unsigned long long) state.submitted_frames,
                        (unsigned long long) state.presented_frames,
                        (unsigned long long) state.replaced_frames, state.free_buffers);
        return PXA_EVENT_HANDLED;
    }
    pxa_ui_environment_t env;
    if (pxa_ui_parse_environment_event(&e, &env)) {
        int resized=display_environment_changed(&env);
        if (resized < 0) return resized;
        if (!resized) {
            input_density_q16 = env.density_q16 ? env.density_q16 : 65536;
            menu_environment(&env);
            release_input();
            emu_controls_set_area(&controls,menu_area);
            update_locale();
            unsigned fit=video_renderer.fit;
            emu_video_deinit(&video_renderer);
            emu_video_init_display(&video_renderer,width,height,menu_area,display_corner_radii,fit);
            emu_video_set_stride(&video_renderer,surface_stride?surface_stride:width);
            clear_frames=3;
            redraw = 1;
        }
        if (!system_menu_supported && (ensure_display_surface() || register_display_buffers()))
            return PXA_STATUS_INTERNAL;
        return PXA_EVENT_HANDLED;
    }
    pxa_ui_theme_t theme;
    if(pxa_ui_parse_theme_event(&e,&theme)) {menu_theme_apply(&theme);return PXA_EVENT_HANDLED;}
    if(slots_event(&e))return PXA_EVENT_HANDLED;
    pxa_ui_pointer_data_t p;
    if (pxa_ui_parse_pointer(&e, &p)) { pointer(&p); return PXA_EVENT_HANDLED; }
    pxa_ui_controller_data_t c;
    if (pxa_ui_parse_controller(&e, &c)) {
        if (c.controller < 2) {
            uint16_t b = c.connected ? map_buttons(c.buttons) : 0;
            uint32_t pressed = c.connected ? c.buttons & ~controller_raw_previous[c.controller] : 0;
            controller_raw_previous[c.controller] = c.connected ? c.buttons : 0;
            controller_previous[c.controller] = b;
            controller_connected[c.controller] = c.connected;
            if (background) { emu_frame_clear_pad(&game_input, c.controller); return PXA_EVENT_HANDLED; }
            if(c.connected && c.buttons && !controls.controller_hidden) {
                controls.controller_hidden=1;emu_frame_clear_touch(&game_input);clear_frames=3;
            } else if(!controller_connected[0] && !controller_connected[1] && controls.controller_hidden) {
                controls.controller_hidden=0;clear_frames=3;
            }

            unsigned chord=EMU_PAD_SELECT|EMU_PAD_START;
            if((b&chord)==chord && (mode==PLAYING || mode==PAUSED)){
                if(!menu_chord[c.controller]){if(mode==PLAYING)pause_game();else pause_action(0);}
                menu_chord[c.controller]=1;emu_frame_clear_pad(&game_input, c.controller);return PXA_EVENT_HANDLED;
            }
            if(menu_chord[c.controller]){
                if(!(b&chord))menu_chord[c.controller]=0;
                emu_frame_clear_pad(&game_input, c.controller);return PXA_EVENT_HANDLED;
            }
            if(mode!=PLAYING) {
                menu_controller_event(c.controller,pressed,c.connected?c.buttons:0);
                emu_frame_clear_pad(&game_input, c.controller);
                return PXA_EVENT_HANDLED;
            }
            if (c.connected) emu_frame_set_pad(&game_input, c.controller, b);
            else emu_frame_clear_pad(&game_input, c.controller);
        }
        return PXA_EVENT_HANDLED;
    }
    uint8_t life;
    if (pxa_lifecycle_parse(&e, &life)) {
        background = life == PXA_SYSTEM_LIFECYCLE_BACKGROUND;
        release_input();menu_repeat_buttons=0;menu_repeat_at=0;
        emu_schedule_reset(&schedule);
        if (background) {
            start_save();
            emu_audio_fifo_clear(&audio_fifo);
            if (audio) pxa_audio_flush(++save_cookie + 1000, audio);
        } else {
            emu_pacer_resume(&pacer);
            redraw = 1;
        }
        return PXA_EVENT_HANDLED;
    }
    if (e.service == PXA_WINDOW_SERVICE && e.opcode == PXA_WINDOW_BACK_REQUESTED) {
        if (exit_requested == 2) { exit_requested = 0; return 0; }
        if(slot_phase)return PXA_EVENT_HANDLED;
        if (mode == STATES) {
            if (slot_delete_pending) slot_cancel_delete();
            else { mode = PAUSED; redraw = 1; }
            return PXA_EVENT_HANDLED;
        }
        if (mode == PLAYING) pause_game();
        else if (mode == PAUSED) pause_action(0);
        else if (mode == MENU) { if (audio_preferences.saving || save_pending || writing_save || save_replace_pending) request_exit(); else return 0; }
        else if (mode == ERROR_SCREEN || mode == LOADING) return_to_library();
        else open_library();
        return PXA_EVENT_HANDLED;
    }
    if (e.token == T_SURFACE && e.service == PXA_SURFACE_SERVICE) {
        pxa_surface_create_result_t r;
        if (!pxa_surface_parse_create(&e, T_SURFACE, &r) || r.status) return PXA_STATUS_INTERNAL;
        int resized=display_surface_created(r.handle);
        if(resized)return resized<0?resized:PXA_EVENT_HANDLED;
        /* The Host pads the row stride, so the buffers are allocated once the
         * negotiated geometry is known. */
        surface_stride = r.stride_bytes / sizeof(uint16_t);
        if (!surface_stride) surface_stride = width;
        if((r.stride_bytes&1) || surface_stride<width)return PXA_STATUS_PROTOCOL_ERROR;
        frame_pixels = surface_stride * (unsigned) height;
        frame_bytes = frame_pixels * sizeof(uint16_t);
        free(frames_raw);
        frames_raw = NULL;
        frames = NULL;
        clear_frames = 3;
        emu_video_set_stride(&video_renderer, surface_stride);
        controls.stride = surface_stride;
        emu_port_log("EMU SURFACE stride=%u pixels frame_bytes=%u", surface_stride, frame_bytes);
        /* The retained system menu can run without game framebuffers. The
         * software menu still uses the mapped buffers on older Hosts. */
        const bool starting_game = display_game_pending && mode == LOADING;
        /* A Surface created for an already loaded game can go straight to
         * visible. Hiding it here would queue another configure on T_LAYER
         * before the Host has delivered the first reply. */
        const unsigned visible = starting_game || mode == PLAYING || !system_menu_supported;
        if ((visible || mode == PAUSED || mode == STATES) && register_display_buffers())
            return PXA_STATUS_INTERNAL;
        surface_visible = !visible;
        if (!surface_visibility(visible)) return PXA_STATUS_INTERNAL;
        if (starting_game) game_ready();
        return PXA_EVENT_HANDLED;
    }
    if (e.service == PXA_CLOCK_SERVICE && e.token == T_CONFIGURE) {
        pxa_clock_configure_result_t r;
        if (pxa_clock_parse_configure(&e, T_CONFIGURE, 8000, &r) && !r.status) display_divisor = 1;
        return PXA_EVENT_HANDLED;
    }
    if (e.service == PXA_CLOCK_SERVICE && e.token == T_LIMITS) {
        pxa_clock_limits_result_t r;
        if (pxa_clock_parse_limits(&e, T_LIMITS, &r) && !r.status && pxa_clock_period_supported(&r.limits, 8000))
            pxa_clock_configure(T_CONFIGURE, 8000);
        return PXA_EVENT_HANDLED;
    }
    if (e.service == PXA_FS_SERVICE) {
        const unsigned rom_event = rom_load_reply(&e);
        if (rom_event && (mode != LOADING || e.token != rom_load_token(rom_event))) {
            /* A cancelled open can still transfer ownership of a handle.
             * Retire that handle without changing the current cartridge. */
            pxa_fs_at_result_t scoped;
            pxa_fs_open_result_t file_result;
            if (pxa_fs_parse_open_at(&e, e.token, &scoped) && !scoped.status)
                pxa_close_handle(scoped.handle);
            else if (pxa_fs_parse_open(&e, e.token, &file_result) && !file_result.status)
                pxa_close_handle(file_result.handle);
            return PXA_EVENT_HANDLED;
        }
        if(e.token==T_ROM_IMPORT) {import_completed(&e);return PXA_EVENT_HANDLED;}
        if(e.token==T_MEDIA_PATH && e.opcode==PXA_FS_APP_MEDIA_PATH) {
            sd_media_path_pending=0;
            if(pxa_fs_parse_app_media_path(&e,T_MEDIA_PATH,sd_media_path,sizeof(sd_media_path))) {
                emu_port_log("EMU SD media=%s",sd_media_path);
            } else {
                sd_media_path[0]=0;
                emu_port_log("EMU SD media path unavailable; use Import to choose ROMs");
            }
            redraw=1;
            return PXA_EVENT_HANDLED;
        }
        if (e.token == T_ROOT) {
            pxa_fs_root_result_t r;
            media_read_at_bytes = PXA_ROM_LEGACY_READ_BYTES;
            if (pxa_fs_parse_root(&e, T_ROOT, &r) && !r.status) {
                media = r.handle;
                pxa_fs_request_query_root(T_MEDIA_LIMITS, media);
                if (source) { directory = media; library_read_entry(); }
            } else { count = 0; library_scanned(); }
            return PXA_EVENT_HANDLED;
        }
        if (e.token == T_MEDIA_LIMITS) {
            pxa_fs_root_info_result_t r;
            if (pxa_fs_parse_root_info(&e,T_MEDIA_LIMITS,&r) && !r.status &&
                (r.capabilities & PXA_FS_FILE_FEATURE_READ_AT) && r.max_read_at_bytes>PXA_ROM_LEGACY_READ_BYTES) {
                media_read_at_bytes = r.max_read_at_bytes > PXA_FS_READ_AT_MAX_BYTES ? PXA_FS_READ_AT_MAX_BYTES : r.max_read_at_bytes;
            }
            return PXA_EVENT_HANDLED;
        }
        if (e.token == T_DIR) {
            int ok = 0;
            if (e.opcode == PXA_FS_OPEN_AT) {
                pxa_fs_at_result_t r;
                if (pxa_fs_parse_open_at(&e, T_DIR, &r) && !r.status) { directory = r.handle; ok = 1; }
            } else {
                pxa_fs_open_result_t r;
                if (pxa_fs_parse_open(&e, T_DIR, &r) && !r.status) { directory = r.handle; ok = 1; }
            }
            if (ok) library_read_entry();
            else { count = 0; library_scanned(); }
            return PXA_EVENT_HANDLED;
        }
        if (e.token == T_ENTRY) {
            if (!scan_pending) return PXA_EVENT_HANDLED;
            if (!directory) { library_scanned(); return PXA_EVENT_HANDLED; }
            pxa_fs_directory_result_t r;
            int parsed=pxa_fs_parse_directory(&e,T_ENTRY,&r);
            if (!parsed || r.status) {
                emu_port_log("LIBRARY skipped entry status=%d",parsed?r.status:PXA_STATUS_INVALID_ARGUMENT);
                /* Only entry-local failures advance past a bad name/file. A
                 * revoked or unavailable directory ends this scan. Bound retries
                 * for a backend that fails repeatedly without advancing. */
                if (++scan_errors<16 && (!parsed || r.status==PXA_STATUS_IO_ERROR ||
                    r.status==PXA_STATUS_LIMIT_EXCEEDED || r.status==PXA_STATUS_INTERNAL))
                    library_read_entry();
                else library_scanned();
            } else if (r.end) library_scanned();
            else {
                scan_errors=0;
                if (r.kind==PXA_FS_KIND_REGULAR && (has_game_extension((const char *)r.name,r.name_size))) {
                    if (!emu_rom_names_append(&rom_names[source], r.name, r.name_size)) {
                        scan_pending=0;
                        if (directory == media || directory == library_folder.root) directory = 0;
                        else close_handle(&directory);
                        fail("ROM list allocation failed");
                        return PXA_EVENT_HANDLED;
                    }
                    names=rom_names[source].items;
                    count = rom_names[source].count;
                }
                library_read_entry();
            }
            return PXA_EVENT_HANDLED;
        }
        if (rom_event == T_ROM) {
            if (e.opcode == PXA_FS_OPEN_AT) {
                pxa_fs_at_result_t r;
                if (!pxa_fs_parse_open_at(&e, e.token, &r) || r.status) { fail("Cannot open cartridge file"); return PXA_EVENT_HANDLED; }
                file = r.handle;
                rom_size = r.size;
            } else {
                pxa_fs_open_result_t r;
                if (!pxa_fs_parse_open(&e, e.token, &r) || r.status) { fail("Cannot open flash ROM"); return PXA_EVENT_HANDLED; }
                file = r.handle;
                uint8_t packet[80];
                uint32_t n;
                if (pxa_fs_build_seek(packet, sizeof(packet), rom_load_token(T_ROM + 100), file, 0, PXA_FS_SEEK_END, &n)) pxa_control_packet(packet, n);
                return PXA_EVENT_HANDLED;
            }
        }
        if (rom_event == T_ROM + 100) {
            pxa_fs_seek_result_t r;
            if (!pxa_fs_parse_seek(&e, e.token, &r) || r.status) { close_handle(&file); fail("Cannot determine ROM size"); return PXA_EVENT_HANDLED; }
            rom_size = r.position;
#ifdef PXA_EMU_NATIVE_GBA
            if (try_native_cartridge()) return PXA_EVENT_HANDLED;
#endif
            if (pxa_fs_request_seek(rom_load_token(T_ROM + 101), file, 0, PXA_FS_SEEK_START)) {
                close_handle(&file); fail("Cannot seek ROM");
            }
            return PXA_EVENT_HANDLED;
        }
#ifdef PXA_EMU_NATIVE_GBA
        if (rom_event == T_ROM && try_native_cartridge()) return PXA_EVENT_HANDLED;
#endif
        if (rom_event == T_ROM + 101) {
            pxa_fs_seek_result_t r;
            if (!pxa_fs_parse_seek(&e, e.token, &r) || r.status) { close_handle(&file); fail("Cannot seek ROM"); return PXA_EVENT_HANDLED; }
        }
        if (rom_event == T_ROM_REWIND) {
            pxa_fs_seek_result_t r;
            if (mode != LOADING || !file) return PXA_EVENT_HANDLED;
            if (!pxa_fs_parse_seek(&e,e.token,&r) || r.status || r.position) {
                close_handle(&file); close_rom_source(); fail("Cannot rewind ROM after verification");
            } else finish_rom();
            return PXA_EVENT_HANDLED;
        }
        if (rom_event == T_ROM || rom_event == T_ROM + 101) {
            if (rom_size < EMU_ROM_MIN_SIZE || rom_size > EMU_ROM_LIMIT) { close_handle(&file); fail("ROM exceeds this platform limit"); return PXA_EVENT_HANDLED; }
            rom_paged=0;rom_stream_crc=0;
            /* Try the existing direct path while protecting the core's later
             * allocations. Large files fall back without consuming all RAM. */
            void *reserve=rom_size<=EMU_ROM_DIRECT_LIMIT ? malloc(EMU_ROM_WORKSPACE_RESERVE) : NULL;
            if(reserve) {
                const size_t capacity = EMU_ROM_CAPACITY(rom_size);
                rom_data = capacity >= rom_size ? malloc(capacity) : NULL;
                /* Sequential IO overwrites every cartridge byte before the
                 * core starts. Only the writable mapper padding needs zeros. */
                if(rom_data && capacity > rom_size)
                    memset(rom_data + rom_size, 0, capacity - rom_size);
            }
            free(reserve);
            if(!rom_data){
                rom_paged=1;
                if(source == ROM_LIBRARY_MEDIA && media_read_at_bytes>PXA_ROM_LEGACY_READ_BYTES)
                    pxa_rom_allocate_packet(&rom_file,media_read_at_bytes);
#ifdef EMU_ROM_CACHE_PREFIX_BYTES
                /* Verify directly into the core's first bank. If allocation
                 * fails, the core can still allocate it after verification. */
                rom_cache_prefix = aligned_alloc(PXA_ROM_READ_ALIGNMENT, EMU_ROM_CACHE_PREFIX_BYTES);
#endif
            }
            return PXA_EVENT_HANDLED;
        }
        if (rom_event == T_SAVE_READ) {
            pxa_fs_open_result_t r={0};
            save_used = 0;
            if (pxa_fs_parse_open(&e, e.token, &r) && !r.status) {
                size_t n = emu_core_save_size();
                uint8_t *p = n ? realloc(save_data, n) : NULL;
                if (!p) {pxa_close_handle(r.handle);reading_save=0;fail("Cannot allocate saved progress buffer");}
                else { save_data = p; file = r.handle; }
            } else if(r.status==PXA_STATUS_NOT_FOUND)game_ready();
            else {reading_save=0;fail("Cannot open saved progress; original file retained");}
            return PXA_EVENT_HANDLED;
        }
        if (e.token == T_SAVE_WRITE) {
            pxa_fs_open_result_t r;
            save_pending = 0;
            if (pxa_fs_parse_open(&e, T_SAVE_WRITE, &r) && !r.status) { save_file = r.handle; writing_save = 1; save_used = 0; }
            else { save_failed = 1; redraw = 1; emu_port_log("EMU SRAM open failed"); }
            return PXA_EVENT_HANDLED;
        }
        if (e.token == T_SAVE_REPLACE) {
            int32_t status;
            save_replace_pending = 0;
            if (pxa_fs_parse_status(&e, T_SAVE_REPLACE, PXA_FS_REPLACE, &status) && !status) {
                saved_crc = pending_save_crc; save_baseline_valid = 1;
                redraw = 1;
                emu_port_log("EMU SRAM SAVED bytes=%u crc=%08x", (unsigned) save_size, saved_crc);
            } else { save_failed = 1; redraw = 1; emu_port_log("EMU SRAM atomic replace failed"); }
            return PXA_EVENT_HANDLED;
        }
    }
    pxa_permission_revoked_t revoked;
    if (pxa_permission_parse_revoked(&e, &revoked) && revoked.name_size == 14 &&
        !memcmp(revoked.name, "audio.playback", 14)) {
        audio_failure("permission-revoked", PXA_STATUS_DENIED);
        return PXA_EVENT_HANDLED;
    }
    if (e.token == T_AUDIO_PERMISSION && e.service == PXA_PERMISSION_SERVICE) {
        pxa_permission_acquire_result_t r={0};
        if (!pxa_permission_parse_acquire(&e, T_AUDIO_PERMISSION, &r) || r.status)
            audio_failure("permission", r.status ? r.status : -1);
        else if (!audio_requested) pxa_close_handle(r.handle);
        else {
            permission = r.handle;
            /* The media session is the only audio path every Host implements.
             * The device also offers a PCM stream, but the desktop simulator
             * does not, so the app resamples to the media format itself. */
            int status = pxa_audio_open_media(T_AUDIO_OPEN, permission);
            if (status) audio_failure("open-request", status);
        }
    }
    if (e.token == T_AUDIO_OPEN && e.service == PXA_AUDIO_SERVICE) {
        pxa_audio_open_result_t r={0};
        int parsed = pxa_audio_parse_open(&e, T_AUDIO_OPEN, &r);
        if(!audio_requested) {
            if(parsed && !r.status)pxa_close_handle(r.handle);
        } else if (!parsed || r.status || r.channels < 1 || r.channels > 2 ||
                   r.sample_rate < 8000 || r.sample_rate > 48000) {
            if(parsed && !r.status)pxa_close_handle(r.handle);
            audio_failure("open-format", parsed && r.status ? r.status : PXA_STATUS_PROTOCOL_ERROR);
        }
        else {
            /* The media session only accepts PCM once a graph is committed. */
            audio_pending = r.handle;
            audio_channels = r.channels;
            audio_rate = r.sample_rate;
            emu_audio_configure(&audio_state, r.sample_rate, r.channels);
            int status = pxa_audio_commit_gain(T_AUDIO_GAIN, audio_pending, -6 * 256);
            if (status) {
                close_handle(&audio_pending);
                audio_failure("gain-request", status);
            }
        }
    }
    if (e.token == T_AUDIO_GAIN && e.service == PXA_AUDIO_SERVICE) {
        int32_t status = 0;
        if (pxa_audio_parse_status(&e, T_AUDIO_GAIN, PXA_AUDIO_COMMIT_GRAPH, &status) &&
            !status && audio_pending && audio_requested) {
            audio = audio_pending;
            audio_pending = 0;
            emu_core_set_audio_enabled(true);
            emu_audio_start(&audio_state,audio_rate,audio_channels);
            emu_audio_fifo_clear(&audio_fifo);
            redraw = 1;
            emu_port_log("EMU SOUND ON rate=%u channels=%u gain_db=-6", audio_rate, audio_channels);
        } else {
            close_handle(&audio_pending);
            audio_failure("gain", status ? status : -1);
        }
    }
    return PXA_EVENT_HANDLED;
}
