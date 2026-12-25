// SPDX-License-Identifier: MIT
// Host-only test. Build with the guest C headers, -ffunction-sections
// -fdata-sections and -Wl,--gc-sections to omit the unrelated UI imports.
#include "../main.cpp"
#include <cassert>

// Admit requests without a transport. Http still serializes real requests
// and allocates the same receive windows as the deployed player.
extern "C" int32_t pxa_call(uint32_t,uint64_t,const uint8_t*,uint32_t) { return 0; }

int main() {
    dash_playback=playing=audio_ready=encoded_audio=true;
    play_started=123;
    scene.viewport.display.width=480;
    scene.viewport.display.height=854;
    qn=16;
    capability.implementation=PXA_VIDEO_SOFTWARE;
    speed_quarters=4;
    net_permission=1ULL<<32;
    dash_video.url="https://video.example/media";
    dash_video.next=1;
    dash_video.segments={{0,0,5000000,400000,false},{400000,5000000,10000000,1301487,false}};
    job=Job::dash_video;
    http.active=true;
    http.token=51;
    displayed_pts=2700000;

    // A lagging window is still needed until the next independent GOP.
    assert(!catch_up_dash(6300000,false));
    assert(http.active && http.token==51 && dash_video.next==1);
    dash_video.segments[1].random_access=true;
    assert(!catch_up_dash(5400000,false));
    assert(http.active && http.token==51);

    // Two audio windows fit alongside one page, but not the whole GOP.
    auto& next_audio=audio_prefetch.response;
    assert(next_audio.begin(66,dash_video.url.c_str(),net_permission,1,246516,true,0));
    next_audio.used=next_audio.limit;
    next_audio.finish();
    assert(audio_http.begin(67,dash_video.url.c_str(),net_permission,1,246768,true,0));
    assert(!catch_up_dash(6300000,false));
    assert(http.active && http.token==51);
    audio_http.cancel();
    assert(catch_up_dash(6300000,false));
    assert(http.active && http.token!=51 && http.start==400000 && http.limit==320*1024);
    assert(next_audio.done && next_audio.used==246516);
    assert(dash_video.next==2 && discard_before_pts==5000000 && paged_video.bytes==1301487);
    assert(!catch_up_dash(13000000,false));
}
