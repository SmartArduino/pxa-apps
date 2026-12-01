/* GPL-2.0-or-later. NES-compatible layout with RGB565 control caches. */
#pragma once
#include <stdint.h>
#include "core.h"
#include "display.h"
enum {EMU_CONTROL_LEFT,EMU_CONTROL_RIGHT,EMU_CONTROL_UP,EMU_CONTROL_DOWN,
      EMU_CONTROL_SELECT,EMU_CONTROL_START,EMU_CONTROL_MENU,EMU_CONTROL_B,EMU_CONTROL_A,
      EMU_CONTROL_X,EMU_CONTROL_Y,EMU_CONTROL_L,EMU_CONTROL_R,
      EMU_CONTROLS_COUNT,EMU_CONTROL_STYLES=1+EMU_CONTROLS_COUNT*3};
/* Packed span rows, sized for the largest supported display and all buttons. */
#define EMU_CONTROLS_MASK_BYTES 32768u

typedef struct {
    int x,y,w,h;
    uint16_t bit;
    uint16_t tint;
    const char *label;
    unsigned mask_offset;
} emu_control_button_t;
typedef struct { uint32_t inverse_alpha, bias; } emu_control_blend_t;
typedef struct {
    unsigned width,height,stride,alpha,controller_hidden;
    unsigned cached_alpha,cached_pressed,mask_used;
    unsigned scale_q16;
    bool mask_ready;
    emu_control_button_t buttons[EMU_CONTROLS_COUNT];
    uint8_t mask[EMU_CONTROLS_MASK_BYTES];
    emu_control_blend_t blend[EMU_CONTROL_STYLES];
    emu_display_rect_t safe;
} emu_controls_t;
static inline uint32_t emu_controls_pack_rgb565(uint32_t color) {
    return (color|(color<<16))&UINT32_C(0x07e0f81f);
}
static inline uint16_t emu_controls_blend_rgb565(emu_control_blend_t blend,uint16_t background) {
    uint32_t packed=(emu_controls_pack_rgb565(background)*blend.inverse_alpha+blend.bias)>>3;
    return (uint16_t)((packed&0xf81fu)|((packed>>16)&0x07e0u));
}
void emu_controls_init(emu_controls_t *c,unsigned width,unsigned height,emu_display_rect_t safe);
/* Hit testing uses the layout immediately. Drawing builds the masks on demand. */
void emu_controls_set_area(emu_controls_t *c,emu_display_rect_t safe);
unsigned emu_controls_cycle(emu_controls_t *c);
int emu_controls_visible(const emu_controls_t *c);
int emu_controls_use_controller(const emu_controls_t *c);
int emu_controls_use_touch(const emu_controls_t *c);
/* Pad bitmask, -1 for MENU, zero for the D-pad dead zone or empty screen. */
int emu_controls_hit(const emu_controls_t *c,int x,int y);
/* Restore black bars covered by last frame's controls; the game rectangle is
 * repainted separately. No full-canvas clearing or background copy is needed. */
void emu_controls_clear_bars(const emu_controls_t *c,uint16_t *out,const emu_display_rect_t *view);
void emu_controls_draw(emu_controls_t *c,uint16_t *out,unsigned pressed);
void emu_controls_mark_pressed_rows(const emu_controls_t *c,unsigned changed,uint8_t *dirty);
void emu_controls_clear_bars_rows(const emu_controls_t *c,uint16_t *out,const emu_display_rect_t *view,const uint8_t *dirty);
void emu_controls_draw_rows(emu_controls_t *c,uint16_t *out,unsigned pressed,const uint8_t *dirty);
