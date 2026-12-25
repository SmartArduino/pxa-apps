// SPDX-License-Identifier: MIT
#include "../dash.hpp"
#include "../playback.hpp"
#include <cassert>

using Buffer = std::vector<uint8_t>;

static void u32(Buffer& out, uint32_t n) {
    for (unsigned shift : {24, 16, 8, 0}) out.push_back(uint8_t(n >> shift));
}
static Buffer words(std::initializer_list<uint32_t> values) {
    Buffer result;
    for (uint32_t n : values) u32(result, n);
    return result;
}
static void box(Buffer& out, const char* type, const Buffer& content) {
    u32(out, uint32_t(content.size() + 8));
    out.insert(out.end(), type, type + 4);
    out.insert(out.end(), content.begin(), content.end());
}
static Buffer fragment(int32_t relative) {
    Buffer traf, moof, result;
    box(traf, "tfhd", words({0x20038, 1, 640, 3, 0x10000}));
    box(traf, "tfdt", words({0, 16000}));
    box(traf, "trun", words({0x01000805, 2, uint32_t(relative), 0, uint32_t(-320), 0}));
    box(moof, "traf", traf);
    box(result, "moof", moof);
    box(result, "mdat", {1, 2, 3, 4, 5, 6});
    return result;
}
int main() {
    using bili::video_request_bytes;
    constexpr size_t page_bytes=320*1024;
    assert(video_request_bytes(1301487,page_bytes,page_bytes)==page_bytes);
    assert(video_request_bytes(400000,512*1024,page_bytes)==400000);
    assert(video_request_bytes(400000,128*1024,128*1024)==128*1024);
    assert(video_request_bytes(128*1024,256*1024,128*1024)==128*1024);
    using bili::dash_handoff_due;
    assert(dash_handoff_due(49820000,50000000,49000000,4,false,true));
    assert(!dash_handoff_due(49819999,50000000,49000000,4,false,true));
    assert(!dash_handoff_due(49820000,50000000,49220000,4,false,true));
    assert(!dash_handoff_due(49820000,50000000,49000000,4,false,false));
    assert(dash_handoff_due(49820000,50000000,49400000,4,true,false));
    assert(!dash_handoff_due(50000000,50000000,50100000,4,true,true));
    assert(!dash_handoff_due(50500000,50000000,49000000,4,false,false));
    assert(dash_handoff_due(50500001,50000000,49000000,4,false,false));
    using bili::opening_prefetch_delay_ms;
    assert(opening_prefetch_delay_ms(10000000,30000000,2200,500000,500000)==3500);
    assert(opening_prefetch_delay_ms(10000000,30000000,3000,500000,500000)==2500);
    assert(!opening_prefetch_delay_ms(10000000,30000000,4500,500000,500000));
    assert(!opening_prefetch_delay_ms(10000000,30000000,3000,200000,500000));
    assert(!opening_prefetch_delay_ms(5000000,30000000,1000,500000,500000));
    assert(!opening_prefetch_delay_ms(10000000,8000000,1000,500000,500000));
    assert(!opening_prefetch_delay_ms(10000000,30000000,1000,0,500000));
    assert(!opening_prefetch_delay_ms(10000000,30000000,0,500000,500000));
    assert(!opening_prefetch_delay_ms(10000000,30000000,UINT64_MAX,500000,500000));
    bili::Track buffered{};
    buffered.samples={{10,19000000,10,20000},{20,29000000,12,20000}};
    auto urgent=[&](uint64_t video_end,uint64_t audio_end,size_t bytes,size_t received) {
        return bili::urgent_video_range(19000000,video_end,audio_end,bytes,buffered,0,10,received);
    };
    assert(urgent(20000000,29000000,371884,22));
    assert(urgent(18500000,29000000,371884,22));
    assert(!urgent(20000000,28999999,371884,22));
    assert(!urgent(20000000,29000000,371884,21));
    assert(!urgent(22000001,29000000,371884,22));
    assert(!urgent(20000000,29000000,384*1024+1,22));
    assert(!urgent(UINT64_MAX,29000000,371884,22));
    assert(!urgent(20000000,UINT64_MAX,371884,22));
    // One HTTPS slot, 3-5 s of video left and a 30 s opening AAC window.
    assert(urgent(22000000,29000000,371884,22));
    assert(!urgent(23000000,31000000,371884,22)); // index extends beyond downloaded AAC
    buffered.samples.push_back({32,31000000,8,20000});
    assert(urgent(23000000,32000000,371884,30));
    assert(urgent(24000000,31000000,384*1024,30));
    assert(!urgent(24000001,31000000,371884,30));
    assert(!urgent(23000000,30999999,371884,30));
    assert(!urgent(23000000,31000000,371884,29));
    assert(!urgent(23000000,31000000,384*1024+1,30));
    assert(!urgent(23000000,31000000,0,30));
    assert(!bili::urgent_video_range(UINT64_MAX-1000,UINT64_MAX-500,UINT64_MAX-1,
                                    371884,buffered,0,10,30));
    bili::DashStream stream;
    const char manifest[]=R"({"baseUrl":"https://p2p.example.com/media", "backupUrl":[
        "https://edge.bilivideo.com/media", "https://backup.bilivideo.com/media"],
        "SegmentBase":{"indexRange":"10-99"}})";
    assert(bili::dash_stream({reinterpret_cast<const uint8_t*>(manifest),sizeof(manifest)-1},stream));
    assert(stream.url=="https://edge.bilivideo.com/media" && stream.init_bytes==100);
    assert(stream.backup_url=="https://backup.bilivideo.com/media");
    stream.defaults.track = 1;
    auto index = words({0, 1, 16000, 0, 12, 2, 1024, 80000, 0x90000000, 2048, 80000, 0x10000000});
    assert(bili::parse_segment_index(index, 900, stream));
    assert(stream.segments.size() == 2 && stream.segments[0].offset == 912);
    assert(stream.segments[1].offset == 1936 && stream.segments[1].end == 10000000);
    assert(stream.segments[0].random_access && !stream.segments[1].random_access);
    auto tail=stream;
    tail.next=1;
    bili::Track pending;
    pending.samples={{100,3000000,10,33333},{110,4000000,10,33333}};
    auto prefer=[&](uint64_t clock,uint64_t picture,size_t bytes) {
        return bili::prefer_next_gop(tail,clock,picture,pending,0,100,bytes);
    };
    assert(!prefer(4000000,3000000,20)); // No independent successor.
    tail.segments[1].random_access=true;
    assert(prefer(4000000,3000000,20));
    assert(!prefer(4000000,3000000,19)); // Straddling last sample.
    assert(!prefer(4000000,3500000,20));
    assert(!prefer(3400000,2500000,20));
    assert(!bili::obsolete_video_window(tail,5500000,4000000));
    assert(bili::obsolete_video_window(tail,5500001,4000000));
    assert(!bili::obsolete_video_window(tail,5500001,5200000));
    tail.next=tail.segments.size();
    assert(!bili::obsolete_video_window(tail,16000000,4000000));
    assert(!prefer(16000000,4000000,20));
    auto slow=stream;
    // Never skip to an unverified segment, even with several seconds of lag.
    assert(bili::dash_video_request_index(slow,4500000,500000)==0);
    assert(bili::dash_catchup_index(slow,6400000,1)==0);
    slow.segments[1].random_access=true;
    assert(bili::dash_catchup_index(slow,5100000,1)==0);
    assert(bili::dash_catchup_index(slow,6400000,1)==1);
    assert(bili::dash_catchup_index(slow,6400000,2)==0);
    assert(bili::dash_catchup_index(slow,5000000,0)==1);
    assert(bili::dash_video_request_index(slow,2499999,500000)==0);
    assert(bili::dash_video_request_index(slow,2500000,500000)==1);
    assert(bili::dash_video_request_index(slow,4500000,4000000)==0);
    assert(bili::dash_video_request_index(slow,4500000,4600000)==0);
    assert(bili::dash_video_request_index(slow,UINT64_MAX,0)==1);
    slow.next=1;
    assert(bili::dash_video_request_index(slow,4000000,0)==1);
    slow.next=2;
    assert(bili::dash_video_request_index(slow,12000000,0)==2);
    assert(bili::dash_video_request_index({},12000000,0)==0);
    // The failed range covers [0,5s). Audio is now in the second GOP.
    auto retry=slow;
    retry.next=1;
    const size_t bytes=retry.segments[1].bytes;
    assert(bili::dash_retry_index(retry,4999999,0,bytes)==2);
    assert(bili::dash_retry_index(retry,5000000,0,bytes)==1);
    assert(bili::dash_retry_index(retry,7000000,1,bytes)==2);
    assert(bili::dash_retry_index(retry,7000000,0,bytes-1)==2);
    assert(bili::dash_retry_index(retry,UINT64_MAX,0,bytes)==2);
    retry.segments.push_back({5000,10000000,15000000,100,true});
    assert(bili::dash_retry_index(retry,7500000,0,bytes+100)==2);
    retry.segments[2].random_access=false;
    assert(bili::dash_retry_index(retry,7500000,0,bytes)==1);
    retry.segments[1].random_access=false;
    assert(bili::dash_retry_index(retry,7500000,0,bytes)==3);
    retry.next=0;
    assert(bili::dash_retry_index(retry,7500000,0,bytes)==3);
    assert(bili::dash_retry_index({},7500000,0,bytes)==0);
    auto pair=stream;
    pair.segments[0].bytes=274199;
    pair.segments[1].offset=pair.segments[0].offset+274199;
    pair.segments[1].bytes=264199;
    auto opening=[&] {return bili::dash_opening_range(pair,320*1024,576*1024);};
    assert(opening().next==2 && opening().bytes==538398);
    pair.segments[1].bytes=500056;
    assert(opening().next==1);
    pair.segments[1].bytes=264199;
    pair.segments[1].end+=66667;
    assert(opening().next==2);
    pair.segments[1].end=11000001;
    assert(opening().next==1);
    pair.segments[1].end=10000000;
    ++pair.segments[1].offset;
    assert(opening().next==1);
    pair.next=1;
    assert(opening().next==2 && opening().bytes==264199);
    pair.next=0;
    --pair.segments[1].offset;
    pair.segments[0].bytes-=16000;
    pair.segments.insert(pair.segments.begin(),{pair.segments[0].offset,0,200000,16000,true});
    pair.segments[1].offset+=16000;
    assert(opening().next==3 && opening().bytes==538398);
    const auto first_window=bili::dash_range(stream,2048);
    const auto combined=bili::dash_range(stream,3072);
    assert(first_window.offset==912 && first_window.bytes==1024 && first_window.next==1);
    assert(combined.offset==912 && combined.bytes==3072 && combined.next==2);
    assert(bili::dash_segment_at(stream, 4800000) == 0);
    assert(bili::dash_segment_at(stream, 5000000) == 1);

    bili::Track video_cache;
    video_cache.video = true;
    video_cache.samples = {{1000, 0, 10, 1}, {2100, 5020000, 10, 1}, {2200, 5000000, 10, 1}};
    video_cache.sync_samples = {0, 1};
    const auto& second = stream.segments[1];
    assert(bili::dash_contains_segment(second,second.offset,second.bytes));
    assert(!bili::dash_contains_segment(second,second.offset+1,second.bytes));
    assert(!bili::dash_contains_segment(second,second.offset,second.bytes-1));
    assert(!bili::dash_contains_segment({UINT64_MAX-1,0,0,8,false},0,4096));
    assert(bili::dash_cached_seek_sample(video_cache, second, 5000000, 912, 3072) == 1);
    assert(bili::dash_cached_seek_sample(video_cache, second, 5000000, 912, 3071) == 3);
    assert(bili::dash_cached_seek_sample(video_cache, second, 5000000, 2000, 2048) == 3);
    video_cache.sync_samples = {0, 2};
    assert(bili::dash_cached_seek_sample(video_cache, second, 5000000, 912, 3072) == 3);
    bili::DashStream mirror;
    mirror.url="https://example.com/a";
    assert(!mirror.retry_init());
    mirror.backup_url="https://example.com/b";
    assert(mirror.retry_init()&&mirror.url=="https://example.com/b");
    assert(!mirror.retry_init()&&mirror.url=="https://example.com/b");
    bili::Track audio_cache;
    audio_cache.samples = {{1000, 0, 10, 1}, {2100, 5000000, 10, 1}, {2200, 5020000, 10, 1}};
    assert(bili::dash_cached_seek_sample(audio_cache, second, 5000100, 1936, 2048) == 2);
    assert(bili::dash_cached_seek_sample(audio_cache, second, 5040000, 1936, 2048) == 3);

    bili::Track track;
    track.timescale = 16000;
    track.video = true;
    const size_t offset = fragment(0).size() - 6;
    auto media = fragment(int32_t(offset));
    assert(bili::parse_dash_range(media, 912, stream, track));
    assert(track.samples.size() == 2 && track.samples[0].offset == 912 + offset);
    assert(track.samples[0].pts == 980000 && track.samples[1].pts == 1040000);
    assert(track.sync_samples.size() == 1 && track.sync_samples[0] == 0);
    auto probe=media;
    track.nal_bytes=1;
    probe[offset]=2;
    probe[offset+1]=0x65;
    assert(bili::starts_with_idr(probe,stream,track));
    auto prefix_idr=bili::Bytes(probe).first(offset+3);
    assert(bili::starts_with_idr(prefix_idr,stream,track,probe.size()));
    assert(!bili::starts_with_idr(prefix_idr,stream,track,probe.size()-1));
    for (size_t bytes=0;bytes<offset+3;++bytes)
        assert(!bili::starts_with_idr(prefix_idr.first(bytes),stream,track,probe.size()));
    probe[offset+1]=0x41;
    assert(!bili::starts_with_idr(probe,stream,track));
    probe[offset+1]=0x05;
    assert(!bili::starts_with_idr(probe,stream,track));
    probe[offset+1]=0x65;
    probe[offset]=4;
    assert(!bili::starts_with_idr(probe,stream,track));
    probe[offset]=2;
    for (size_t bytes=0; bytes<probe.size(); ++bytes)
        assert(!bili::starts_with_idr(bili::Bytes(probe).first(bytes),stream,track));
    track.nal_bytes=4;
    auto two_fragments=media;
    two_fragments.insert(two_fragments.end(),media.begin(),media.end());
    bili::DashRangeParser incremental;
    track.samples.clear();
    track.sync_samples.clear();
    auto prefix=bili::Bytes(two_fragments);
    assert(incremental.append(prefix.first(offset-1),prefix.size(),912,stream,track));
    assert(track.samples.empty());
    assert(incremental.append(prefix.first(offset),prefix.size(),912,stream,track));
    assert(track.samples.size()==2 && track.samples.front().offset==912+offset);
    assert(incremental.append(prefix.first(offset+4),prefix.size(),912,stream,track));
    assert(track.samples.size()==2);
    assert(incremental.append(prefix.first(media.size()+offset),prefix.size(),912,stream,track));
    assert(track.samples.size()==4 && track.samples[2].offset==912+media.size()+offset);
    assert(incremental.append(prefix,prefix.size(),912,stream,track));
    assert(track.samples.size()==4 && track.sync_samples[1]==2);
    assert(!bili::parse_dash_range(fragment(int32_t(offset - 1)), 912, stream, track));
    // The next moof starts across a window boundary. Index both mdats once.
    bili::DashRangeParser paged;
    track.samples.clear();
    track.sync_samples.clear();
    const bili::DashRange range{912,prefix.size(),1};
    const size_t cut=media.size()+5;
    assert(paged.append(prefix.first(cut),range.bytes,range.offset,stream,track));
    assert(track.samples.size()==2);
    auto page=bili::next_video_page(range,paged,nullptr,128,range.offset,cut);
    assert(page.offset==range.offset+media.size());
    auto ahead=bili::prefetch_video_page(range,paged,track,0,128,range.offset,cut);
    assert(ahead.offset==page.offset && ahead.bytes==page.bytes);
    assert(paged.append(prefix.subspan(media.size()),range.bytes,range.offset,stream,track,media.size()));
    assert(track.samples.size()==4);
    const auto &last=track.samples.back();
    page=bili::next_video_page(range,paged,&last,2,range.offset,cut);
    assert(page.offset==last.offset && page.bytes==last.size);
    ahead=bili::prefetch_video_page(range,paged,track,track.samples.size()-1,2,range.offset,cut);
    assert(ahead.offset==page.offset && ahead.bytes==last.size);
    assert(!bili::prefetch_video_page(range,paged,track,0,128,range.offset,range.bytes).bytes);
    assert(!bili::next_video_page(range,paged,nullptr,32,page.offset,page.bytes).bytes);
    auto large=words({0,1,16000,0,0,1,1226165,80000,0x90000000});
    bili::DashStream large_stream;
    large_stream.defaults.track=1;
    assert(bili::parse_segment_index(large,0,large_stream));
    large[24]|=0x80;
    assert(!bili::parse_segment_index(large,0,large_stream));
    bili::Track audio;
    audio.timescale=16000;
    bili::DashRangeParser audio_parser;
    const auto partial=prefix.first(offset+3);
    assert(audio_parser.append(partial,prefix.size(),912,stream,audio));
    assert(audio.samples.size()==2 && audio.sync_samples.empty());
    assert(bili::window(audio.samples[0],912,partial.data(),partial.size()));
    assert(!bili::window(audio.samples[1],912,partial.data(),partial.size()));
    assert(audio_parser.append(prefix,prefix.size(),912,stream,audio));
    assert(audio.samples.size()==4 && bili::window(audio.samples[1],912,prefix.data(),prefix.size()));
    // The partial body already includes the first moof and its time table.
    // Only complete sample payloads can provide network scheduling headroom.
    assert(bili::buffered_through(audio,0,912,partial.size(),audio.samples.front().pts));
    assert(!bili::buffered_through(audio,0,912,partial.size(),audio.samples[1].pts));
    assert(bili::buffered_through(audio,1,912,prefix.size(),audio.samples[1].pts));
    assert(!bili::buffered_through(audio,audio.samples.size(),912,prefix.size(),0));
    media.pop_back();
    assert(!bili::parse_dash_range(media, 912, stream, track));
}
