/* PXA console profile. GPL-2.0-or-later. */
#pragma once
#define EMU_NATIVE_RGB565_SCALE 1
#define EMU_ADAPTIVE_RGB565_SCALE 1
#define EMU_APP_ID "pxa-snes"
#define EMU_SYSTEM_TAG "SNES"
#define EMU_LIBRARY_NOTICE PXA_MSG_UI_PERFORMANCE_NOTICE
#define EMU_PACER_ADAPTIVE_RESERVE 1
#define EMU_SAVE_TAG "snes"
#define EMU_EXTENSIONS "sfc|smc|fig"
#define EMU_ROM_LIMIT (8u*1024u*1024u+512u)
#ifndef EMU_LINEAR_MEMORY
#define EMU_LINEAR_MEMORY 7340032
#endif
#define EMU_MAX_SOURCE_WIDTH 512u
#define EMU_MAX_SOURCE_HEIGHT 512u
#define EMU_CONTROLLER_STYLE 4
#define EMU_ROM_PADDING 66048u
#define EMU_ROM_CAPACITY(size) ((size)+EMU_ROM_PADDING)

/* Keep the direct cart small enough for two screens, tile cache and
 * save-state buffers. A larger cart uses the existing bank pager. */
#define EMU_ROM_DIRECT_LIMIT (2u*1024u*1024u+512u)
/* On a 6 MiB guest leave room for the display, chip state, frame histories
 * and the 536 KiB save buffer without a temporary 3.5 MiB heap reservation. */
#define EMU_ROM_DIRECT_BUDGET(frame_bytes) \
    ((frame_bytes)>192000u ? 512u*1024u+512u : \
     EMU_LINEAR_MEMORY<=6291456 ? 1024u*1024u+512u : EMU_ROM_DIRECT_LIMIT)
#define EMU_PACER_VISIBLE_BUDGET_US 60000u
