/* GPL-2.0-or-later. */
#include "../scheduler.h"
#include <assert.h>

emu_core_info_t emu_core_info = {.rate_num=16777216, .rate_den=280896};

static unsigned run_due(emu_schedule_t *schedule, uint64_t now) {
    unsigned frames=0;
    emu_schedule_tick(schedule, now);
    while (emu_schedule_due(schedule)) {
        emu_schedule_step(schedule);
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
    assert(run_due(&schedule, 61000001)==2);
    assert(run_due(&schedule, 61016001)==0);
    assert(run_due(&schedule, 61017001)==1);
    assert(run_due(&schedule, UINT64_MAX)==2);

    emu_schedule_reset(&schedule);
    assert(run_due(&schedule, 100000)==0);
    assert(run_due(&schedule, 110000)==0);
    assert(run_due(&schedule, 120000)==1);
    assert(run_due(&schedule, 135000)==1);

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
}
