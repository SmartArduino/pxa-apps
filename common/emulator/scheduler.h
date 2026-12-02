#pragma once
#include <stdint.h>
#include "core.h"
/* Debt is in clock cycles multiplied by one million. Preserve fractional
 * timing and up to two due frames across callbacks. A long stall resets the
 * wall-time backlog without jumping the guest CPU or audio forward. */
typedef struct {
    uint64_t previous, debt;
#ifdef EMU_SCHEDULE_MIN_GAP_US
    uint64_t next_start;
#endif
} emu_schedule_t;
#ifdef EMU_SCHEDULE_MIN_GAP_US
#define EMU_SCHEDULE_STALL_FRAMES 1u
#else
#define EMU_SCHEDULE_STALL_FRAMES 2u
#endif
static inline void emu_schedule_reset(emu_schedule_t *s) { *s = (emu_schedule_t){0}; }
static inline void emu_schedule_tick(emu_schedule_t *s, uint64_t now) {
    const uint64_t frame = UINT64_C(1000000) * EMU_FRAME_CYCLES;
    if (s->previous && now >= s->previous) {
        const uint64_t elapsed = now - s->previous;
        if (elapsed > UINT32_MAX) s->debt = EMU_SCHEDULE_STALL_FRAMES * frame;
        else {
            const uint64_t added = elapsed * EMU_CLOCK_HZ;
            /* Two due frames can still carry a fractional remainder.
             * Discard it only when dropping an entire overdue frame. */
            if (added < 3 * frame - s->debt) s->debt += added;
            else s->debt = EMU_SCHEDULE_STALL_FRAMES * frame;
        }
    }
    s->previous = now;
}
static inline int emu_schedule_due(const emu_schedule_t *s, uint64_t now) {
#ifdef EMU_SCHEDULE_MIN_GAP_US
    if (now < s->next_start) return 0;
#else
    (void)now;
#endif
    return s->debt >= UINT64_C(1000000) * EMU_FRAME_CYCLES;
}

static inline void emu_schedule_step(emu_schedule_t *s, uint64_t started) {
    s->debt -= UINT64_C(1000000) * EMU_FRAME_CYCLES;
#ifdef EMU_SCHEDULE_MIN_GAP_US
    /* A delayed callback can still earn a second frame. Wait for an input
     * and audio opportunity before running short frames back to back. */
    s->next_start = started + EMU_SCHEDULE_MIN_GAP_US;
#else
    (void)started;
#endif
}
