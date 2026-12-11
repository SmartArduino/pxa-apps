// SPDX-License-Identifier: MIT
#include "../playback.hpp"
#include <cassert>
#include <cstdio>
int main() {
    assert(bili::media_position(100,1000000,1100,6)==2500000);
    bili::PlaybackSync sync;
    sync.mixer_end=1250000;
    assert(sync.clock(100,1000000,200,4)==1100000);
    assert(sync.clock(100,1000000,5100,4)==1250000);
    assert(sync.clock(100,1000000,300,8)==1250000);
    // A short delivery gap is covered by queued audio. After an underrun
    // both tracks must have a reserve before the next packet goes out.
    assert(!sync.should_wait(1250000,4,1250000,1250000));
    sync.empty=true;
    assert(sync.should_wait(1250000,4,1250000,1800000));
    assert(sync.should_wait(1250000,4,1800000,1250000));
    sync.waiting=true;
    assert(sync.should_wait(1250000,4,1500000,1800000));
    assert(!sync.should_wait(1250000,4,1600000,1600000));
    assert(sync.should_wait(1250000,8,1600000,1600000));
    assert(sync.audio_limit(1000000,1040000,4)==1090000);
    assert(sync.audio_limit(1000000,4000000,4)==1500000);
    assert(sync.audio_limit(1000000,4000000,4,sync.encoded_lead_us)==1750000);
    assert(sync.audio_limit(1000000,1040000,4,sync.encoded_lead_us)==1090000);
    assert(sync.independent_audio_limit(24000000,11000000,4,sync.encoded_lead_us)==11750000);
    assert(sync.independent_audio_limit(1000000,1100000,4,sync.encoded_lead_us)==1750000);
    assert(sync.independent_audio_limit(24000000,11000000,8,sync.max_lead_us)==12000000);
    assert(sync.omit_late_picture(150000,4,35,30000));
    assert(!sync.omit_late_picture(150000,4,45,30000));
    assert(!sync.omit_late_picture(90000,4,20,30000));
    assert(!sync.omit_late_picture(150000,8,20,30000));
    assert(!sync.omit_late_picture(150000,4,30,70000));
    // Once the audio clock owns playback, a missing video range has no vote.
    assert(!sync.should_wait(1250000,4,UINT64_MAX,1600000));
    assert(sync.should_wait(1250000,4,UINT64_MAX,1300000));
    auto& observed=sync.mixer_observation;
    observed.observe(10,200);observed.observe(80,200);observed.observe(150,200);
    observed.observe(205,200);observed.observe(270,400);
    assert(observed.holds==1 && observed.held_ms==195 && observed.samples==400);
    bili::Track reordered;
    reordered.samples={{100,0,10,40000},{110,80000,10,40000},{120,40000,10,40000}};
    assert(bili::readable_end(reordered,0,0,200000,[](auto& s){return s.offset!=110;})==40000);
    assert(bili::readable_end(reordered,0,0,200000,[](auto&){return true;})==120000);
    for(unsigned rate:{2,3,4,5,6,8}){bili::PcmSpeed whole,chunks;int16_t source[18],a[36],b[36];for(int i=0;i<18;++i)source[i]=i;
        size_t n=whole.convert(source,18,1,rate,a,36),first=chunks.convert(source,7,1,rate,b,36),second=chunks.convert(source+7,11,1,rate,b+first,36-first);
        assert(n==first+second&&std::equal(a,a+n,b));}

    assert(bili::media_position(50000,85133000,50000)==85133000);
    assert(bili::media_position(50000,85133000,50250)==85383000);
    assert(bili::media_position(50200,85133000,50100)==85133000);
    for(auto [sw,sh]:{std::pair{640u,360u},{480u,360u},{360u,640u},{1u,7u}}) {
        auto f=bili::fit(sw,sh,854,480);
        assert(f.width && f.height && f.x*2+f.width<=854 && f.y*2+f.height<=480);
        assert(f.width==854 || f.height==480);
        assert(uint64_t(f.width)*sh<=uint64_t(f.height)*sw+std::max(sw,sh));
        assert(uint64_t(f.height)*sw<=uint64_t(f.width)*sh+std::max(sw,sh));
    }
    assert(!bili::fit(0,360,854,480).width);
    assert(bili::compact_video_window(852,480,480,480));
    assert(bili::compact_video_window(480,852,480,480));
    assert(!bili::compact_video_window(640,360,480,480));
    assert(!bili::compact_video_window(852,480,320,240));
    assert(!bili::compact_video_window(852,480,854,480));
    assert(!bili::compact_video_window(640,640,480,480));
    assert(bili::pad_360p_scanout(800,450,800,480));
    assert(!bili::pad_360p_scanout(640,360,800,480));
    assert(!bili::pad_360p_scanout(800,450,854,480));
    assert(bili::letterboxed_host_surface(480,270,480,480));
    assert(!bili::letterboxed_host_surface(480,480,480,480));
    assert(!bili::letterboxed_host_surface(360,480,480,480));
    assert(!bili::letterboxed_host_surface(320,180,320,320));
    assert(!bili::letterboxed_host_surface(480,270,854,480));
    auto portrait=bili::fit(480,360,480,854);assert(portrait.width==480 && portrait.height==360 && portrait.y==247);
    uint8_t padded[24]{1,1,2,2,3,3,4,4,5,5,6,6};
    const uint8_t expected[]{0,0,1,1,2,2,3,3,0,0,0,0,0,0,4,4,5,5,6,6,0,0,0,0};
    bili::pad_rgb565_rows(padded,6,3,2,1);
    assert(std::equal(std::begin(padded),std::end(padded),std::begin(expected)));
    bili::Track t;for(unsigned i=0;i<12;++i)t.samples.push_back({i*10,i*1000,10,1000});
    t.sync_samples={0,4,8};assert(bili::keyframe(t,7000)==4 && bili::keyframe(t,0)==0 && bili::keyframe(t,99000)==8);
    assert(bili::duration(t)==12000);t.sync_samples.clear();assert(bili::keyframe(t,7000)==7);
    const uint8_t data[32]{};bili::Sample s{116,0,8,0};
    assert(bili::window(s,100,data,32)==data+16);
    assert(!bili::window(s,100,data,23) && !bili::window(s,UINT64_MAX,data,32));
    assert(bili::requested(s,100,24) && !bili::requested(s,117,32));
    s.offset=UINT64_MAX-2;s.size=8;assert(!bili::requested(s,UINT64_MAX-4,8));
    std::puts("Aspect fit, keyframe seeking, duration and shared range bounds passed");
}
