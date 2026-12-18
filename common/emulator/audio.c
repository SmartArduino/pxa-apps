/* Streaming console PCM conversion. GPL-2.0-or-later. */
#include "audio.h"
#include <string.h>
void emu_audio_configure(emu_audio_t *a,unsigned rate,unsigned channels) {
    a->rate=rate?rate:16000;a->channels=channels==2?2:1;
    a->step=(uint32_t)(((uint64_t)EMU_AUDIO_STAGE_RATE<<16)/a->rate);
    if(!a->step)a->step=1;
}
void emu_audio_reset(emu_audio_t *a){memset(a,0,sizeof(*a));emu_audio_configure(a,16000,1);}
void emu_audio_start(emu_audio_t *a,unsigned rate,unsigned channels) {
    memset(a,0,sizeof(*a));emu_audio_configure(a,rate,channels);
    a->fade_total=a->fade_remaining=a->rate/200u;
}

static int16_t mix_mono(const int16_t *stereo) {
    return (int16_t)(((int32_t)stereo[0] + stereo[1]) / 2);
}

static unsigned convert_mono_half_rate(emu_audio_t *a, const int16_t *src, size_t frames,
                                       int16_t *dst, unsigned capacity) {
    /* At 2:1 the phase alternates between selecting the preceding sample
     * exactly and skipping it. Preserve that alignment across chunks. */
    const size_t count = frames / 2 + ((frames & 1u) && a->phase == 0);
    const unsigned stored = count < capacity ? (unsigned)count : capacity;
    unsigned output = 0;
    size_t input = 0;
    if (stored && a->phase == 0) {
        dst[output++] = mix_mono(a->previous);
        input = 1;
    }
    for (; output < stored; ++output, input += 2)
        dst[output] = mix_mono(src + input * 2);
    if (frames) {
        a->phase ^= (frames & 1u) ? 65536u : 0u;
        a->previous[0] = src[(frames - 1) * 2];
        a->previous[1] = src[(frames - 1) * 2 + 1];
    }
    return stored;
}

/* For mono downsampling, visit only interpolation points. Keep the two
 * channel roundings before downmixing, including at a chunk boundary. */
static unsigned convert_mono_down(emu_audio_t *a, const int16_t *src, size_t frames,
                                  int16_t *dst, unsigned capacity) {
    uint32_t phase=a->phase,end=(uint32_t)frames<<16;
    unsigned written=0;
    while(phase<end) {
        if(written<capacity) {
            unsigned i=phase>>16;
            const int16_t *cur=src+2*i,*prev=i?cur-2:a->previous;
            int32_t t=phase&65535u,s=65536-t;
            int32_t left=(prev[0]*s+cur[0]*t)>>16;
            int32_t right=(prev[1]*s+cur[1]*t)>>16;
            dst[written++]=(int16_t)((left+right)/2);
        }
        phase+=a->step;
    }
    a->phase=phase-end;
    if(frames) {
        a->previous[0]=src[2*frames-2];
        a->previous[1]=src[2*frames-1];
    }
    return written;
}

unsigned emu_audio_convert(emu_audio_t *a,const int16_t *src,size_t frames,int16_t *dst,unsigned capacity) {
    if (a->channels == 1 && a->step == 2u * 65536 && a->have_previous &&
        !a->fade_remaining && (a->phase == 0 || a->phase == 65536u))
        return convert_mono_half_rate(a, src, frames, dst, capacity);

    /* Limit both terms so the final Q16 addition cannot wrap. */
    if (a->channels==1 && a->have_previous && !a->fade_remaining &&
        a->step>=65536u && a->step<=0x7fffffffu && frames<=32768)
        return convert_mono_down(a,src,frames,dst,capacity);

    unsigned produced=0;
    for(size_t i=0;i<frames;++i){
        const int16_t *sample=src+i*2;
        if(!a->have_previous){a->previous[0]=sample[0];a->previous[1]=sample[1];a->have_previous=1;continue;}
        while(a->phase<65536u){
            int32_t value[2];
            for(unsigned ch=0;ch<2;++ch) {
                value[ch]=((int32_t)a->previous[ch]*(int32_t)(65536u-a->phase)+(int32_t)sample[ch]*(int32_t)a->phase)>>16;
                if(a->fade_remaining)value[ch]=value[ch]*(int32_t)(a->fade_total-a->fade_remaining)/(int32_t)a->fade_total;
            }
            if(a->fade_remaining)--a->fade_remaining;
            if(produced<capacity){
                if(a->channels==1)dst[produced]=(int16_t)((value[0]+value[1])/2);
                else {dst[produced*2]=(int16_t)value[0];dst[produced*2+1]=(int16_t)value[1];}
                ++produced;
            }
            a->phase+=a->step;
        }
        a->phase-=65536u;a->previous[0]=sample[0];a->previous[1]=sample[1];
    }
    return produced;
}
