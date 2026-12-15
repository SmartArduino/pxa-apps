/* PXA console profile. GPL-2.0-or-later. */
#pragma once
#define EMU_NATIVE_RGB565_SCALE 1
#define EMU_ADAPTIVE_RGB565_SCALE 1
#define EMU_APP_ID "pxa-snes"
#define EMU_SYSTEM_TAG "SNES"
#define EMU_PACER_ADAPTIVE_RESERVE 1
#define EMU_SAVE_TAG "snes"
#define EMU_EXTENSIONS "sfc|smc|fig"
#define EMU_ROM_LIMIT (8u*1024u*1024u+512u)
#define EMU_LINEAR_MEMORY 7340032
#define EMU_MAX_SOURCE_WIDTH 512u
#define EMU_MAX_SOURCE_HEIGHT 512u
#define EMU_CONTROLLER_STYLE 4
#define EMU_ROM_PADDING 66048u
#define EMU_ROM_CAPACITY(size) ((size)+EMU_ROM_PADDING)

/* Keep the direct cart small enough for two screens, tile cache and
 * save-state buffers. A larger cart uses the existing bank pager. */
#define EMU_ROM_DIRECT_LIMIT (2u*1024u*1024u+512u)
#define EMU_ROM_WORKSPACE_RESERVE (3584u*1024u)
#define EMU_PACER_VISIBLE_BUDGET_US 60000u
