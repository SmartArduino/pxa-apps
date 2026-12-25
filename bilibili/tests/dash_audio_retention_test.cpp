// SPDX-License-Identifier: MIT
// Host only. Build with guest C headers, -O0 -ffunction-sections -fdata-sections
// and -Wl,--gc-sections,--wrap=malloc to inject receive-window allocation misses.
#include "../main.cpp"
#include <cassert>

static unsigned misses, opens;
extern "C" void* __real_malloc(size_t);
extern "C" void* __wrap_malloc(size_t bytes) {
    if (misses && (bytes==320*1024+bili::Http::headroom || bytes==128*1024+bili::Http::headroom)) {
        --misses;
        return nullptr;
    }
    return __real_malloc(bytes);
}
extern "C" int32_t pxa_call(uint32_t route,uint64_t,const uint8_t*,uint32_t) {
    if ((route&65535)==PXA_NET_SERVICE && (route>>16)==PXA_HTTP_OPEN) ++opens;
    return 0;
}

int main() {
    dash_playback=playing=audio_ready=encoded_audio=true;
    scene.viewport.display.width=480;
    scene.viewport.display.height=854;
    qn=16;
    capability.implementation=PXA_VIDEO_SOFTWARE;
    net_permission=1ULL<<32;
    dash_video.url=dash_audio.url="https://video.example/media";
    dash_video.segments={{400000,45000000,50000000,1301487,true}};
    dash_audio.segments={{500000,60000000,90000000,246516,true}};
    struct Case { unsigned fail_count; bool stale, partial; };
    constexpr Case cases[]={{0,false,false},{1,false,false},{2,false,false},
                            {1,true,false},{1,false,true}};
    for (auto [fail_count,stale,partial] : cases) {
        http.cancel(); http.release_body();
        audio_http.cancel(); audio_http.release_body();
        discard_prefetch();
        limit_video_pages=false;
        dash_audio.next=dash_video.next=0;
        auto& audio=audio_prefetch.response;
        audio_prefetch.first=stale ? 1 : 0;
        audio_prefetch.end=audio_prefetch.first+1;
        assert(audio.begin(66,dash_audio.url.c_str(),net_permission,1,246516,true,500000));
        audio.used=audio.limit-(partial ? 1 : 0);
        audio.data()[0]=0xad;
        audio.finish();
        opens=0;
        misses=fail_count;
        assert(fetch_dash(false) && !misses && opens==1);
        assert(http.start==400000 && http.limit==(fail_count ? 128 : 320)*1024);
        assert(paged_video.bytes==1301487 && dash_video.next==1 && !dash_audio.next);
        if (fail_count==2 || stale || partial) {
            // Evict an unusable range or make space for the last small-page retry.
            assert(!audio_prefetch.pending() && !audio.body_capacity());
        } else {
            // Even with the video transfer active, consume AAC without a second GET.
            assert(fetch_dash(true) && opens==1 && dash_audio.next==1);
            assert(audio_http.used==246516 && audio_http.start==500000 && audio_http.data()[0]==0xad);
        }
    }
}
