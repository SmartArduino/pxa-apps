/* GPL-2.0-or-later. */
#pragma once
#define EMU_NATIVE_RGB565_SCALE 1
#define EMU_ADAPTIVE_RGB565_SCALE 1
/* CPU-heavy scenes gain little from excessive skipping. Retain a 47 ms
 * render budget instead of the shared 90 ms budget under sustained load. */
#define EMU_PACER_VISIBLE_BUDGET_US 47000u
#define EMU_PACER_ADAPTIVE_RESERVE 1
#define EMU_APP_ID "pxa-gba"
#define EMU_SYSTEM_TAG "GBA"
#define EMU_LIBRARY_NOTICE PXA_MSG_UI_PERFORMANCE_NOTICE
#define EMU_SAVE_TAG "gba"
#define EMU_EXTENSIONS "gba|agb"
#define EMU_ROM_LIMIT (32u*1024u*1024u)
#define EMU_ROM_MIN_SIZE 0xc0u
#ifndef EMU_LINEAR_MEMORY
#define EMU_LINEAR_MEMORY 7340032
#endif
/* Keep room for both Surface slots and the largest snapshot + rollback.
 * Each bank is independently allocated and contains two 32 KiB ROM pages. */
#define EMU_ROM_BANK_BYTES (64u*1024u)
#define EMU_ROM_DISPLAY_BUDGET(frame_bytes) \
    (EMU_LINEAR_MEMORY > 5u*1024u*1024u ? EMU_ROM_CACHE_BUDGET : \
     (frame_bytes) <= 192000u ? 1792u*1024u : (frame_bytes) <= 400000u ? 1280u*1024u : 512u*1024u)
#define EMU_MAX_SOURCE_WIDTH 240u
#define EMU_MAX_SOURCE_HEIGHT 160u
#define EMU_CONTROLLER_STYLE 3
#define EMU_ROM_PADDING 0u
#define EMU_ROM_CAPACITY(size) (size)
#define EMU_ROM_WORKSPACE_RESERVE (1536u*1024u)
/* Let gpSP own one cache instead of holding a second complete cartridge. */
#define EMU_ROM_DIRECT_LIMIT 0u
#define EMU_ROM_CACHE_BUDGET (2u*1024u*1024u)
