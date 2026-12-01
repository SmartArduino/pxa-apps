#pragma once
#include <stdint.h>
#include "core.h"
/* Debt is in clock cycles multiplied by one million. Preserve fractional
 * timing and up to two due frames across callbacks. A long stall resets the
 * wall-time backlog without jumping the guest CPU or audio forward. */
typedef struct { uint64_t previous, debt; } emu_schedule_t;
static inline void emu_schedule_reset(emu_schedule_t *s) { s->previous = s->debt = 0; }
static inline void emu_schedule_tick(emu_schedule_t *s, uint64_t now) {
    const uint64_t frame = UINT64_C(1000000) * EMU_FRAME_CYCLES;
    if (s->previous && now >= s->previous) {
        const uint64_t elapsed = now - s->previous;
        if (elapsed > UINT32_MAX) s->debt = 2 * frame;
        else {
            const uint64_t added = elapsed * EMU_CLOCK_HZ;
            /* Two due frames can still carry a fractional remainder.
             * Discard it only when dropping an entire overdue frame. */
            if (added < 3 * frame - s->debt) s->debt += added;
            else s->debt = 2 * frame;
        }
    }
    s->previous = now;
}
static inline int emu_schedule_due(const emu_schedule_t *s) { return s->debt >= UINT64_C(1000000)*EMU_FRAME_CYCLES; }
static inline void emu_schedule_step(emu_schedule_t *s) { s->debt -= UINT64_C(1000000)*EMU_FRAME_CYCLES; }
