/* GPL-2.0-or-later. */
#include "../scheduler.h"
#include <assert.h>

emu_core_info_t emu_core_info = {.rate_num=16777216, .rate_den=280896};

static unsigned run_due(emu_schedule_t *schedule, uint64_t now) {
    unsigned frames=0;
    emu_schedule_tick(schedule, now);
    while (emu_schedule_due(schedule, now)) {
        emu_schedule_step(schedule, now);
        ++frames;
    }
    return frames;
}

int main(void) {
    emu_schedule_t schedule;
    emu_schedule_reset(&schedule);
    unsigned frames=0;
    for (uint64_t i=1;i<=60000001;i+=1000) frames+=run_due(&schedule, i);
    assert(frames==3583);
    assert(run_due(&schedule, 61000001)==EMU_SCHEDULE_STALL_FRAMES);
    assert(run_due(&schedule, 61016001)==0);
    assert(run_due(&schedule, 61017001)==1);
    assert(run_due(&schedule, UINT64_MAX)==EMU_SCHEDULE_STALL_FRAMES);

    emu_schedule_reset(&schedule);
    assert(run_due(&schedule, 100000)==0);
    assert(run_due(&schedule, 110000)==0);
    assert(run_due(&schedule, 120000)==1);
    assert(run_due(&schedule, 135000)==1);

#ifdef EMU_SCHEDULE_MIN_GAP_US
    /* Nominal 8 ms and 16 ms callbacks produce the same fractional speed.
     * A late callback empties one frame; the next start respects spacing. */
    for (unsigned period = 8000; period <= 16000; period += 8000) {
        emu_schedule_reset(&schedule);
        unsigned count = 0;
        for (uint64_t now = 1; now <= 60000001; now += period)
            count += run_due(&schedule, now);
        assert(count == 3583);
    }
    emu_schedule_reset(&schedule);
    assert(run_due(&schedule, 100000) == 0);
    assert(run_due(&schedule, 135000) == 1);
    assert(!emu_schedule_due(&schedule, 135000 + EMU_SCHEDULE_MIN_GAP_US - 1));
    assert(emu_schedule_due(&schedule, 135000 + EMU_SCHEDULE_MIN_GAP_US));
    assert(run_due(&schedule, 135000 + EMU_SCHEDULE_MIN_GAP_US) == 1);
    assert(run_due(&schedule, 500000) == 1);
    assert(!emu_schedule_due(&schedule, 500000 + EMU_SCHEDULE_MIN_GAP_US));
#else
    /* A drawn frame can defer the next tick for over two frame periods.
     * Regular recovery ticks must still produce all 60 frames per second. */
    emu_core_info.rate_num=60;
    emu_core_info.rate_den=1;
    emu_schedule_reset(&schedule);
    assert(run_due(&schedule,1)==0);
    for(uint64_t start=1;start<=1000000;start+=50000) {
        assert(run_due(&schedule,start+35000)==2);
        assert(run_due(&schedule,start+50000)==1);
    }
    assert(run_due(&schedule,1050001)==2);
    assert(run_due(&schedule,1065001)==0);
#endif
}
