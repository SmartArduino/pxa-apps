/* Restore the chip state after the renderer has produced a different phase. */
#include "vendor/picodrive/pico/pico_int.h"
#include "vendor/picodrive/pico/sound/ym2612.h"
#include <assert.h>

int main(void)
{
    s32 samples[128];
    YM2612Init_(7670454, 32000, 0);
    ym2612.OPN.eg_cnt = 13;
    ym2612.OPN.eg_timer = 9;
    const YM2612 silent_snapshot = ym2612;

    /* Render one channel with a different envelope clock before restoring. */
    ym2612.OPN.eg_cnt = 65;
    ym2612.slot_mask = 1;
    YM2612UpdateOne_(samples, 64, 1, 1);
    assert(ym2612.OPN.eg_cnt != silent_snapshot.OPN.eg_cnt);

    ym2612 = silent_snapshot;
    assert(!YM2612UpdateOne_(samples, 64, 1, 1));
    assert(ym2612.OPN.eg_cnt == silent_snapshot.OPN.eg_cnt);
    assert(ym2612.OPN.eg_timer == silent_snapshot.OPN.eg_timer);
    assert(ym2612.OPN.lfo_ampm == silent_snapshot.OPN.lfo_ampm);
    for (unsigned index = 0; index < sizeof(samples) / sizeof(samples[0]); ++index)
        assert(samples[index] == 0);
}
