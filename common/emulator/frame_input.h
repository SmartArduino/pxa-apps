/* GPL-2.0-or-later. Sample Host controls at the emulated frame boundary. */
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

enum { EMU_TOUCH_CONTACTS = 16 };

typedef struct {
    uint16_t pad[2], unread_pad[2], released_pad[2];
    uint16_t touches[EMU_TOUCH_CONTACTS];
    uint16_t active_touches, unread_touches, released_touches;
} emu_frame_input_t;

typedef struct {
    uint16_t player1, player2;
} emu_frame_controls_t;

static inline void emu_frame_set_touch(emu_frame_input_t *input, unsigned id,
                                       uint16_t buttons, bool released) {
    const uint16_t contact = (uint16_t)(1u << id);
    if (buttons) {
        if (input->touches[id] != buttons) input->unread_touches |= contact;
        input->active_touches |= contact;
    } else {
        if (released && (input->unread_touches & contact))
            input->released_touches |= input->touches[id];
        input->active_touches &= ~contact;
        input->unread_touches &= ~contact;
    }
    input->touches[id] = buttons;
}

static inline uint16_t emu_frame_touch_held(const emu_frame_input_t *input) {
    uint16_t buttons = 0;
    for (unsigned contacts = input->active_touches; contacts; contacts &= contacts - 1)
        buttons |= input->touches[__builtin_ctz(contacts)];
    return buttons;
}

static inline void emu_frame_clear_touch(emu_frame_input_t *input) {
    memset(input->touches, 0, sizeof(input->touches));
    input->active_touches = input->unread_touches = input->released_touches = 0;
}

static inline void emu_frame_set_pad(emu_frame_input_t *input, unsigned player, uint16_t buttons) {
    const uint16_t pressed = buttons & ~input->pad[player];
    input->released_pad[player] |= input->unread_pad[player] & ~buttons;
    input->unread_pad[player] = (input->unread_pad[player] | pressed) & buttons;
    input->pad[player] = buttons;
}

static inline void emu_frame_clear_pad(emu_frame_input_t *input, unsigned player) {
    input->pad[player] = input->unread_pad[player] = input->released_pad[player] = 0;
}

static inline emu_frame_controls_t emu_frame_consume(emu_frame_input_t *input) {
    const emu_frame_controls_t controls = {
        input->pad[0] | input->released_pad[0] | emu_frame_touch_held(input) | input->released_touches,
        input->pad[1] | input->released_pad[1],
    };
    input->unread_pad[0] = input->unread_pad[1] = 0;
    input->released_pad[0] = input->released_pad[1] = 0;
    input->unread_touches = input->released_touches = 0;
    return controls;
}
