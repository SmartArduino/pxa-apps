// SPDX-License-Identifier: MIT
#include "../playback.hpp"
#include <cassert>
#include <cstdio>
int main() {
    assert(bili::group_software_ranges(320,240,16));
    assert(bili::group_software_ranges(480,854,16));
    assert(bili::group_software_ranges(854,480,16));
    assert(!bili::group_software_ranges(480,854,32));
    assert(bili::group_software_ranges(320,240,32));
    assert(!bili::group_software_ranges(0,240,16));
    assert(!bili::group_software_ranges(800,480,16));
    assert(!bili::group_software_ranges(720,1280,16));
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
    // With an advancing picture 700 ms late the original cap left just
    // 50 ms, too little to restart a buffered Host after an underrun.
    assert(sync.independent_audio_limit(1700000,1000000,4,sync.encoded_lead_us,true)==2450000);
    assert(sync.independent_audio_limit(1700000,1000000,4,sync.encoded_lead_us,false)==1750000);
    assert(sync.independent_audio_limit(24000000,11000000,4,sync.encoded_lead_us,true)==24750000);
    assert(sync.independent_audio_limit(1700000,1000000,4,sync.max_lead_us,true)==1500000);
    assert(sync.independent_audio_limit(1700000,1000000,8,sync.encoded_lead_us,true)==2500000);
    for (uint64_t lag=0;lag<=2500000;lag+=10000) {
        const uint64_t now=1000000+lag;
        const auto limit=sync.independent_audio_limit(now,1000000,4,sync.encoded_lead_us,true);
        assert(limit==now+sync.encoded_lead_us);
    }
    assert(!sync.replaceable_picture(true,false,1320000,1000000));
    assert(sync.replaceable_picture(true,false,1320001,1000000));
    assert(!sync.replaceable_picture(false,false,2000000,1000000));
    assert(!sync.replaceable_picture(true,true,2000000,1000000));
    assert(!sync.replaceable_picture(true,false,900000,1000000));
    assert(sync.omit_late_picture(150000,4,15,12000));
    assert(!sync.omit_late_picture(150000,4,35,30000));
    assert(!sync.omit_late_picture(150000,4,40,40000));
    assert(!sync.omit_late_picture(150000,4,20,40000));
    assert(!sync.omit_late_picture(150000,4,25,12000));
    assert(!sync.disposable_late(1040000,1000000,40000));
    assert(sync.disposable_late(1040001,1000000,40000));
    assert(!sync.disposable_late(999999,1000000,33333));
    assert(!sync.disposable_late(1002000,1000000,33333));
    assert(!sync.disposable_late(1100000,1000000,0));
    assert(sync.disposable_late(1100001,1000000,0));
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
    observed.observe(400,500,true);observed.observe(500,500,true);
    observed.observe(600,501,false);observed.observe(720,550,true);
    assert(observed.underruns==2);
    assert(!sync.omit_late_picture(150000,4,32,10000));
    assert(!sync.omit_late_picture(150000,4,10,54000));
    assert(!sync.omit_late_picture(250000,4,40,40000));
    assert(!sync.omit_late_picture(450000,4,40,40000));
    assert(!sync.omit_late_picture(450000,4,45,40000));
    assert(!sync.omit_late_picture(450000,4,40,50000));
    assert(sync.omit_late_picture(350000,4,15,15999));
    assert(!sync.omit_late_picture(350000,4,16,15999));
    assert(!sync.omit_late_picture(350000,4,0,16000));
    assert(!sync.omit_late_picture(350000,4,0,52000));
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
    assert(bili::pad_360p_scanout(840,472,854,480));
    assert(bili::pad_360p_scanout(852,480,854,480));
    assert(bili::pad_360p_scanout(472,840,480,854));
    assert(!bili::pad_360p_scanout(853,472,854,480));
    assert(bili::triple_360p_scanout(360,640,472,840,480,854));
    assert(bili::triple_360p_scanout(640,360,840,472,854,480));
    assert(!bili::triple_360p_scanout(640,360,800,450,800,480));
    assert(!bili::triple_360p_scanout(852,480,840,472,854,480));
    assert(!bili::triple_360p_scanout(360,640,472,840,854,480));
    assert(!bili::triple_360p_scanout(640,360,852,480,854,480));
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
    uint8_t owned[32]{};
    uint8_t *packet=bili::window(s,100,owned,32);
    assert(packet==owned+16 && !bili::window(s,100,owned,23));
    assert(!bili::window(s,100,data,23) && !bili::window(s,UINT64_MAX,data,32));
    assert(bili::requested(s,100,24) && !bili::requested(s,117,32));
    s.offset=UINT64_MAX-2;s.size=8;assert(!bili::requested(s,UINT64_MAX-4,8));
    std::puts("Aspect fit, keyframe seeking, duration and shared range bounds passed");
}
