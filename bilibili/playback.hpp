// SPDX-License-Identifier: MIT
#pragma once
#include "mp4.hpp"
namespace bili {
// A seek position can exceed system uptime; never subtract media PTS from it.
inline uint64_t media_position(uint64_t anchor_ms,uint64_t offset_us,uint64_t now_ms,unsigned speed_quarters=4) {
    return offset_us+(now_ms>anchor_ms ? (now_ms-anchor_ms)*250*speed_quarters : 0);
}
// The renderer counts source samples. Wall time may interpolate between
// snapshots, but cannot represent sound the mixer has never received.
struct PlaybackSync {
    static constexpr uint64_t max_lead_us=500000, encoded_lead_us=750000, video_grace_us=50000;
    static constexpr uint64_t low_water_us=90000, resume_us=320000;
    // The Host buffers both compressed packets and PCM. Submit in batches,
    // leaving enough room for the mixer to restart after an underrun.
    static constexpr uint64_t refill_us=600000;
    // With fused submission the next decode overlaps the current present.
    // Only coalesce bursts if both the decode and the actual display interval
    // are short. A near-zero display interval alone need not mean fast decode.
    static bool omit_late_picture(uint64_t lag_us,unsigned speed,uint64_t since_present_ms,
                                  uint64_t decode_us) {
        return lag_us>120000ULL*speed/4 && since_present_ms<16 && decode_us<16000;
    }
    // Interleaved B-pictures are usually cheaper to decode than reference
    // frames. Only reject a disposable picture after its interval has ended.
    static bool disposable_late(uint64_t media,uint64_t pts,uint64_t duration) {
        return media>pts && media-pts>(duration ? duration : 100000);
    }
    // Count repeated renderer samples across snapshots. Sub-query gaps are
    // invisible to this diagnostic. Reset when the output session changes.
    struct {
        uint64_t samples=0,last_progress_ms=0,counted_ms=0,held_ms=0,queued_ms=0;
        unsigned holds=0,underruns=0;
        bool dry=false;
        void observe(uint64_t now,uint64_t consumed,bool empty_queue=false) {
            if (!consumed) return;
            if (empty_queue && !dry) ++underruns;
            dry=empty_queue;
            if (consumed!=samples) {
                samples=consumed;
                last_progress_ms=now;
                counted_ms=0;
                return;
            }
            const uint64_t elapsed=now-last_progress_ms;
            if (elapsed<120) return;
            if (!counted_ms) ++holds;
            held_ms+=elapsed-counted_ms;
            counted_ms=elapsed;
        }
    } mixer_observation;
    uint64_t mixer_end=UINT64_MAX, audio_sent=0, video_sent=0, video_cached=0;
    bool empty=false, waiting=false, silent_intro=false;

    uint64_t clock(uint64_t anchor,uint64_t offset,uint64_t now,unsigned speed) const {
        return std::min(mixer_end,media_position(anchor,offset,now,speed));
    }
    // Once playback has started a DASH AAC stream has its own cache and
    // consumption clock. Throttling it to a late picture repeatedly empties
    // the mixer. Keep the lead bounded by actual audio progress instead.
    static uint64_t independent_audio_limit(uint64_t media,uint64_t picture,unsigned speed,
                                             uint64_t lead,bool dash_aac=false) {
        if (dash_aac && speed==4 && lead==encoded_lead_us) return media+lead;
        return std::min(media,picture)+lead*speed/4;
    }
    // A fused submission can otherwise consume the entire expired GOP
    // before the player ever checks the next random access point.
    static bool replaceable_picture(bool fused,bool prepared,uint64_t media,uint64_t picture) {
        return fused && !prepared && media>picture && media-picture>320000;
    }
    static uint64_t audio_limit(uint64_t picture,uint64_t available,unsigned speed,uint64_t lead=max_lead_us) {
        // Leave room for the Host's 400 ms mixer pre-roll. At a missing
        // video packet only a short grace interval can run past the picture.
        return std::min(picture+lead*speed/4,available+video_grace_us*speed/4);
    }
    bool should_wait(uint64_t time,unsigned speed,uint64_t video_limit,uint64_t audio_end) const {
        if (!empty && !waiting) return false;
        const uint64_t target=time+(waiting ? resume_us : low_water_us)*speed/4;
        return video_limit<=target || audio_end<=target;
    }
};
template<class Readable>
inline uint64_t readable_end(const Track& track,size_t next,uint64_t end,uint64_t target,Readable readable) {
    for (;next<track.samples.size() && end<target;++next) {
        const auto& s=track.samples[next];
        if (!readable(s)) break;
        end=std::max(end,s.pts+s.duration);
    }
    return end;
}
// Bounded PCM rate conversion; changing speed also changes pitch.
struct PcmSpeed {
    unsigned phase=0;
    void reset(){phase=0;}
    size_t convert(const int16_t *input,size_t frames,unsigned channels,unsigned quarters,int16_t *out,size_t capacity) {
        if(!input||!out||(channels!=1&&channels!=2)||quarters<2||quarters>8)return 0;
        size_t n=0;uint64_t at=phase,end=uint64_t(frames)*4;
        while(at<end&&n<capacity){size_t index=at/4;for(unsigned c=0;c<channels;++c)out[n*channels+c]=input[index*channels+c];at+=quarters;++n;}
        if(at<end)return 0;phase=unsigned(at-end);return n;
    }
};
struct Fit {unsigned x=0,y=0,width=0,height=0;};
inline Fit fit(unsigned sw,unsigned sh,unsigned dw,unsigned dh) {
    if(!sw || !sh || !dw || !dh)return {};
    unsigned w=dw,h=std::max<uint64_t>(1,uint64_t(sh)*dw/sw);
    if(h>dh){h=dh;w=std::max<uint64_t>(1,uint64_t(sw)*dh/sh);}
    return {(dw-w)/2,(dh-h)/2,w,h};
}
// Both orientations of the S31 RGB panel use the same page budget.
inline bool rgb_480_854(unsigned w,unsigned h) {
    return (w==480 && h==854) || (w==854 && h==480);
}
inline bool group_software_ranges(unsigned w,unsigned h,unsigned quality) {
    return (w && h && w<=320 && h<=320) || (quality==16 && rgb_480_854(w,h));
}
inline bool compact_video_window(unsigned sw,unsigned sh,unsigned dw,unsigned dh) {
    // Small square panels normally pad both RGB565 buffers for scanout.
    // Preserve keyframe working memory when their bars alone cost a DASH page.
    if (dw!=dh || !dw || dw>480 || uint64_t(sw)*sh<=256u*1024u) return false;
    const auto content=fit(sw,sh,dw,dh);
    return (size_t(dw)*dh-size_t(content.width)*content.height)*4>=256u*1024u;
}
// Pad the nearly full-panel 360p layouts used by the S31 native presenters.
inline bool pad_360p_scanout(unsigned width,unsigned height,unsigned dw,unsigned dh) {
    if (dw == 800 && dh == 480) return width == 800 && height == 450;
    if (dw == 480 && dh == 854) {
        std::swap(dw, dh);
        std::swap(width, height);
    }
    return dw == 854 && dh == 480 &&
        ((width == 840 && height == 472) || (width >= 852 && width <= dw && height == dh));
}
// Restrict the extra Host slot to the native 360p source and PPA geometry.
// Larger DPBs and other padded panels need the space for reference images.
inline bool triple_360p_scanout(unsigned sw,unsigned sh,unsigned w,unsigned h,unsigned dw,unsigned dh) {
    return (sw==360 && sh==640 && w==472 && h==840 && dw==480 && dh==854) ||
           (sw==640 && sh==360 && w==840 && h==472 && dw==854 && dh==480);
}
inline bool letterboxed_host_surface(unsigned width,unsigned height,unsigned dw,unsigned dh) {
    // Retain the video rows on small square panels. The UI owns the two bars.
    return dw==dh && dw>320 && dw<=480 && width==dw && height && height<=dh*3u/4u;
}
// Input occupies the start of the same buffer. Expand from the last row so
// writing the matte never overwrites a row that still needs to be copied.
inline void pad_rgb565_rows(uint8_t* pixels,unsigned width,unsigned video_width,
                            unsigned height,unsigned left) {
    const size_t stride=size_t(width)*2, video_stride=size_t(video_width)*2;
    for (unsigned y=height;y--;) {
        auto* row=pixels+y*stride;
        std::memmove(row+left*2,pixels+y*video_stride,video_stride);
        std::memset(row,0,left*2);
        std::memset(row+left*2+video_stride,0,stride-left*2-video_stride);
    }
}
inline uint64_t duration(const Track& t) {
    uint64_t end=0;for(const auto& s:t.samples)end=std::max(end,s.pts+s.duration);return end;
}
inline size_t keyframe(const Track& t,uint64_t pts) {
    size_t chosen=0;
    if(t.sync_samples.empty()) {
        for(size_t i=0;i<t.samples.size();++i)if(t.samples[i].pts<=pts)chosen=i;
    } else for(auto i:t.sync_samples) {
        if(i<t.samples.size() && t.samples[i].pts<=pts)chosen=i;
    }
    return chosen;
}
template<class Byte>
inline Byte *window(const Sample& sample,uint64_t start,Byte *data,size_t used) {
    if(!data || start==UINT64_MAX || sample.offset<start)return nullptr;
    uint64_t delta=sample.offset-start;
    return delta<=used && sample.size<=used-size_t(delta)?data+size_t(delta):nullptr;
}
inline bool requested(const Sample& sample,uint64_t start,size_t limit) {
    return start!=UINT64_MAX && sample.offset>=start && sample.offset-start<=limit &&
        sample.size<=limit-size_t(sample.offset-start);
}
}
