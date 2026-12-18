/* GPL-2.0-or-later. Exercise wall-time cadence, not just interval formulas. */
#include "../pacer.h"
#include <assert.h>
#include <stdio.h>

typedef struct { unsigned draws, frames; } cadence_t;

static void test_q16_division(void) {
    static const uint32_t numerators[] = {0, 1, 65534, 65535, 65536, 90000, UINT32_MAX};
    static const uint32_t denominators[] = {1, 3, 16667, 65535, 65536, 65537, UINT32_MAX};
    for (size_t i = 0; i < sizeof(numerators) / sizeof(numerators[0]); ++i) {
        uint64_t scaled = (uint64_t)numerators[i] << 16;
        for (size_t j = 0; j < sizeof(denominators) / sizeof(denominators[0]); ++j) {
            uint32_t step = denominators[j];
            assert(emu_pacer_divide_q16(numerators[i], step, 0) == scaled / step);
            assert(emu_pacer_divide_q16(numerators[i], step, 1) == (scaled + step - 1) / step);
        }
    }
}

static cadence_t simulate(unsigned draw_us,unsigned skip_us,unsigned host_us,
                         unsigned minimum,int slow) {
    emu_pacer_t p;emu_pacer_reset(&p);
    uint64_t now=1,last=0,end=20000001;
    unsigned frames=0;
    cadence_t result={0};
    while(now<end) {
        emu_pacer_tick(&p,now,60,minimum);
        int drawn=emu_pacer_due(&p,now);
        uint64_t started=now;
        if(drawn) {
            assert(!last || frames-last>=minimum);
            last=frames;
            if(now>=5000001)++result.draws;
            emu_pacer_drew(&p,started);
        }
        unsigned cost=drawn?draw_us:skip_us;
        if(now>=5000001)++result.frames;
        emu_pacer_observe(&p,drawn,cost);
        now+=cost+host_us;
        if(!slow && now<1+(uint64_t)(frames+1)*1000000/60)
            now=1+(uint64_t)(frames+1)*1000000/60;
        ++frames;
    }
    printf("draw=%u skip=%u host=%u divisor=%u fps=%.2f sim_hz=%.2f\n",
           draw_us,skip_us,host_us,minimum,result.draws/15.0,result.frames/15.0);
    return result;
}

int main(void) {
    emu_pacer_t resumed;
    emu_pacer_reset(&resumed);
    emu_pacer_tick(&resumed, 1000, 60, 1);
    emu_pacer_observe(&resumed, 1, 12000);
    emu_pacer_resume(&resumed);
    emu_pacer_tick(&resumed, 5001000, 60, 1);
    assert(!resumed.feedback && resumed.window_frames == 1 && resumed.draw_us == 12000);

#ifdef EMU_PACER_IDLE_PICTURE
    emu_pacer_t idle;
    emu_pacer_reset(&idle);
    idle.feedback=4;idle.minimum=1;idle.skip_us=125000;idle.draw_us=160000;
    emu_pacer_drew(&idle,1);
    for(unsigned n=0;n<3;++n)emu_pacer_picture(&idle,0);
    assert(!emu_pacer_due(&idle,160001));
    assert(emu_pacer_due(&idle,285001));
    emu_pacer_drew(&idle,285001);
    emu_pacer_picture(&idle,1);
    assert(emu_pacer_due(&idle,445001));
    for(unsigned n=0;n<3;++n)emu_pacer_picture(&idle,0);
    emu_pacer_resume(&idle);
    assert(!idle.unchanged_pictures);
#endif

#ifdef EMU_PACER_SLOW_FRAME_US
    /* Keep both sides of the tradeoff: painting every step makes input
     * lag worse, while skipping too much causes visible scrolling stalls. */
    cadence_t movement=simulate(31000,19000,1500,1,1);
    assert(movement.draws>=285 && movement.frames>=510);
    emu_pacer_t burst;emu_pacer_reset(&burst);
    burst.feedback=4;burst.draw_us=EMU_PACER_VISIBLE_BUDGET_US-22000;burst.skip_us=19000;
    emu_pacer_tick(&burst,1,60,1);
    assert(burst.interval_q16==2u*65536);
    emu_pacer_drew(&burst,1);
    emu_pacer_observe(&burst,1,62000);
    emu_pacer_tick(&burst,62001,60,1);
    assert(emu_pacer_due(&burst,62001));
    emu_pacer_drew(&burst,62001);
    emu_pacer_observe(&burst,1,65000);
    emu_pacer_tick(&burst,127001,60,2);
    assert(!emu_pacer_due(&burst,127001));
    emu_pacer_resume(&burst);
    assert(!burst.slow_frame);
#endif
    test_q16_division();
    /* A fast core stays at 60 Hz. Different reserves give different
     * fractional cadences for the 20 ms draw / 5 ms simulation case. */
    assert(simulate(7000,4000,1000,1,0).draws>=895);
    unsigned medium=simulate(20000,5000,1000,1,0).draws;
#ifdef EMU_PACER_ADAPTIVE_RESERVE
    assert(medium>=650 && medium<=690);
#else
    assert(medium>=590 && medium<=610);
#endif
    /* Real S31 cost ranges with growing CPU debt and dispatch overhead. */
    assert(simulate(65000,25000,2500,1,1).draws>150);
    assert(simulate(85000,50000,3500,1,1).draws>150);
    assert(simulate(45000,38000,2500,1,1).draws>150);
    /* Exceeding the 90 ms budget alone does not justify halving display
     * cadence when continuous drawing can still sustain more than 10 FPS. */
    assert(simulate(92000,30000,2500,1,1).draws>150);
    /* User divisors remain explicit, even when the wall deadline expires. */
    assert(simulate(85000,50000,3500,3,1).draws<150);
    /* A 165 ms render cannot achieve 10 display FPS. It must not also force
     * every simulated frame to pay that cost; retain useful visible updates
     * while advancing more than 10 complete CPU/APU frames per second. */
    cadence_t heavy=simulate(165000,29000,2500,1,1);
    assert(heavy.frames>=150 && heavy.draws>=70 && heavy.draws<100);
    /* Startup I/O inflates the first skip to 240 ms. The later scene costs
     * 120/25 ms; stale feedback must not hold it below 9 simulated Hz. */
    emu_pacer_t recovering;emu_pacer_reset(&recovering);
    recovering.skip_us=240000;recovering.draw_us=120000;
    unsigned recovered_frames=0,probes=0;uint64_t probe_now=1;
    while(probe_now<15000001) {
        emu_pacer_tick(&recovering,probe_now,60,1);
        int draw=emu_pacer_due(&recovering,probe_now);
        if(draw)emu_pacer_drew(&recovering,probe_now);else ++probes;
        emu_pacer_observe(&recovering,draw,draw?120000:25000);
        probe_now+=(draw?120000:25000)+2500;
        ++recovered_frames;
    }
    assert(probes>20 && recovered_frames>160 && recovering.skip_us<30000);
    emu_pacer_t p;emu_pacer_reset(&p);
    /* A costly initial full repaint must allow a skipped-cost measurement,
     * even if no skipped frame has been observed and the deadline expired. */
    emu_pacer_observe(&p,1,165000);
    emu_pacer_drew(&p,1);
    emu_pacer_tick(&p,165001,60,1);
    assert(!emu_pacer_due(&p,165001));
    emu_pacer_observe(&p,0,29000);
    emu_pacer_tick(&p,194001,60,1);
    assert(emu_pacer_due(&p,194001));
    emu_pacer_reset(&p);
    p.draw_us=30000;p.skip_us=5000;
    emu_pacer_tick(&p,1,60,1);
    for(unsigned n=0;n<100;++n)emu_pacer_due(&p,n+1);
    assert(p.credit_q16<p.interval_q16+65536);
    emu_pacer_drew(&p,101);
    assert(!emu_pacer_due(&p,102));
    /* Recover after a slow scene as recent simulation throughput returns. */
    p.feedback=15;p.draw_us=7000;p.skip_us=4000;
    for(unsigned i=1;i<=16*60;++i)emu_pacer_tick(&p,1+i*UINT64_C(1000000)/60,60,1);
    assert(p.feedback==0 && p.interval_q16==65536);
    return 0;
}
