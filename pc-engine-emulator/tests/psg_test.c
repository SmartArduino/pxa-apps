/* GPL-2.0-or-later. HuCard audio block bounds and channel state. */
#include "pce.h"
#include "psg.h"
#include <assert.h>
#include <string.h>

int main(void) {
    memset(&PCE, 0, sizeof(PCE));
    assert(psg_init(32000, true) == 0);
    PCE.PSG.volume = 0xf2;
    psg_chan_t *voice = &PCE.PSG.chan[0];
    voice->control = PSG_DDA_ENABLE | PSG_CHAN_ENABLE | 31;
    voice->balance = 0xff;
    voice->dda_index = 1;
    voice->dda_count = 1;
    voice->dda_data[0] = 31;
    int16_t samples[] = {1234, 1234, 1234, 1234};
    psg_update(samples + 1, 1, 1);
    assert(samples[0] == 1234 && samples[3] == 1234);
    assert(samples[1] == 13440 && samples[2] == 1792);
    assert(voice->dda_count == 0);

    voice->dda_count = 1;
    psg_update(samples + 1, 1, 0);
    assert(samples[1] == 0 && samples[2] == 0 && voice->dda_count == 0);
    voice->control = 0;
    voice->wave_accum = 1;
    psg_update(samples + 1, 1, 1);
    assert(samples[1] == 0 && samples[2] == 0 && voice->wave_accum == 0);
}
