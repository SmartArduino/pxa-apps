// SPDX-License-Identifier: MIT
#define BILLY_TESTING
#include "../client.hpp"
#include <cassert>
#include <fstream>
static uint64_t image_http_token,decode_token;
static unsigned file_opens;
static bool compact_decode;
static uint64_t glyph_token;
static unsigned glyph_calls,glyph_code,glyph_pixels;
static int glyph_status;
static bool api_sent_cookies;
static unsigned storage_writes;
static int32_t storage_submit_status;
static std::vector<uint8_t> last_storage_value;
static constexpr uint64_t image_stream=uint64_t(1)<<32;
extern "C" int32_t pxa_call(uint32_t route,uint64_t token,const uint8_t* data,uint32_t size){
    if(route==(PXA_FONT_SERVICE|(PXA_FONT_GLYPH<<16))){
        assert(token&&size==8);
        glyph_token=token;glyph_code=pxa_load_u32(data);glyph_pixels=pxa_load_u16(data+4);
        ++glyph_calls;return glyph_status;
    }
    if(route==(PXA_NET_SERVICE|(PXA_HTTP_OPEN<<16))){
        image_http_token=token;
        api_sent_cookies=std::string_view(reinterpret_cast<const char*>(data),size).find("Cookie")!=std::string_view::npos;
    }
    if(route==(PXA_STORAGE_SERVICE|(PXA_STORAGE_SET<<16))){
        ++storage_writes;
        pxa_wire_record_view_t key{},value{};
        size_t used,key_size;
        assert(pxa_wire_record_decode(data,size,&key,&key_size)&&key.raw_tag==1);
        assert(pxa_wire_record_decode(data+key_size,size-key_size,&value,&used)&&value.raw_tag==2);
        last_storage_value.assign(value.payload,value.payload+value.payload_size);
        return storage_submit_status;
    }
    if(route==(PXA_FS_SERVICE|(PXA_FS_OPEN<<16)))++file_opens;
    if(route==(PXA_ASSETS_SERVICE|(PXA_ASSETS_DECODE_IMAGE<<16))){
        assert(size==24&&pxa_load_u16(data+8)==PXA_IMAGE_SOURCE_STREAM);
        if(compact_decode)assert(pxa_load_u16(data+12)==320&&pxa_load_u16(data+14)==180&&pxa_load_u32(data+16)==57600);
        else assert(pxa_load_u16(data+12)==64&&pxa_load_u16(data+14)==64&&pxa_load_u32(data+16)==4096);
        decode_token=token;
    }
    return 0;
}
static std::string_view response_body;
extern "C" int32_t pxa_io(uint64_t handle,uint32_t op,uint8_t* out,uint32_t size){
    if(handle==image_stream&&op==PXA_HTTP_IO_RESPONSE){
        assert(size>=16);
        pxa_store_u16(out,200);pxa_store_u16(out+2,1);
        pxa_store_u32(out+4,0);pxa_store_u64(out+8,1024);
        return 16;
    }
    if (handle!=42 || op!=1) return PXA_STATUS_WOULD_BLOCK;
    size=std::min<size_t>(size,response_body.size());
    if (size) std::memcpy(out,response_body.data(),size);
    response_body.remove_prefix(size);
    return size;
}
namespace bili {
struct ClientTests {
    static void reply(Client& c,Client::Job job,const std::string& json){
        c.job=job;
        assert(c.api.begin(1,"https://api.bilibili.com/test",c.permission,0,json.size()));
        c.api.token=0;c.api.handle=42;c.api.have_headers=true;c.api.status=200;
        response_body=json;
        c.api.pump(1);
        assert(c.api.done && !c.api.failed && c.api.used==json.size());
        c.complete();
    }
    static void draw(Client& c){for(auto [w,h]:{std::pair{320,520},std::pair{569,280},std::pair{320,280}}){media::Canvas canvas;canvas.viewport.width=w;canvas.viewport.height=h;canvas.viewport.content={0,0,w,h};canvas.begin(w,h,0xffffff);c.render(canvas,false,"");assert(!canvas.frame.failed&&canvas.frame.records>0&&canvas.count<=64);}}
    static void network(){
        Client c;
        const uint64_t permission=uint64_t(1)<<32;
        c.pump(100,permission,true);
        assert(c.job==Client::Job::popular&&c.api.active);
        c.api.fail();
        c.pump(101,permission,true);
        assert(c.busy()&&c.retry_at==551&&!c.api.active);
        c.pump(551,permission,true);
        assert(c.api.active&&c.retried);
        c.api.status=429;c.api.fail();
        c.pump(600,permission,true);
        assert(!c.busy()&&std::strstr(c.error,"请求过于频繁"));
        c.click(121);
        assert(c.job==Client::Job::nav&&c.api.active);
    }
    static void cached_home_and_scroll(){
        Client c;
        c.permission=uint64_t(1)<<32;
        reply(c,Client::Job::popular,R"({"code":0,"data":{"list":[{"bvid":"BV1J4411v7g6","title":"Cached first","duration":45,"pic":"//i0.hdslb.com/cover.jpg"},{"bvid":"BV1oEy5zaE8y","title":"Cached second","duration":50}]}})");
        assert(c.popular.size()==2&&!c.pending_popular.empty());
        std::array<uint8_t,PXA_STORAGE_MAX_VALUE+8> packet{};
        size_t bytes=0;
        assert(pxa_wire_record_encode(packet.data()+4,packet.size()-4,2,
                                      c.pending_popular.data(),c.pending_popular.size(),&bytes));
        Client restarted;
        restarted.start();
        restarted.pump(1,0,true);
        assert(restarted.account_get&&restarted.history_get&&restarted.saved_get&&
               restarted.popular_get&&!restarted.search_get);
        pxa_event_t cached{};
        cached.service=PXA_STORAGE_SERVICE;cached.opcode=PXA_STORAGE_GET;cached.token=restarted.popular_get;
        cached.payload=packet.data();cached.payload_size=bytes+4;
        assert(restarted.event(cached)&&restarted.popular.size()==2&&
               !std::strcmp(restarted.popular.front().title,"Cached first"));

        restarted.popular.resize(8);
        media::Canvas canvas;
        canvas.viewport.content={0,0,320,240};
        canvas.begin(320,240,0xffffff);
        restarted.render(canvas,false,"");
        pxa_ui_pointer_data_t pointer{};
        pointer.x=65;pointer.y=154;pointer.phase=PXA_POINTER_DOWN;
        restarted.pointer(canvas,pointer,restarted.now);
        assert(restarted.scroll_busy());
        pointer.pointer_id=1;pointer.phase=PXA_POINTER_UP;pointer.y=110;
        restarted.pointer(canvas,pointer,restarted.now);
        assert(restarted.scroll_busy()&&restarted.scroll==0);
        pointer.pointer_id=0;
        pointer.y=110;pointer.phase=PXA_POINTER_UP;
        restarted.pointer(canvas,pointer,restarted.now);
        assert(restarted.page==Page::home&&restarted.scroll>0&&restarted.scroll_changed);
        assert(restarted.incremental_frame_due());
        canvas.begin(320,240,0xffffff);
        restarted.render(canvas,false,"");
        restarted.scroll_changed=false;
        restarted.pump(Client::scroll_settle_ms,0,true);
        assert(restarted.scroll_busy()&&restarted.update_cover_targets);
        restarted.pump(Client::scroll_settle_ms+1,0,true);
        assert(!restarted.scroll_busy()&&!restarted.update_cover_targets&&!restarted.refresh_picture_targets);
        const auto region=restarted.scroll_region(canvas);
        assert(region.x==12&&region.y==51&&region.width==296&&region.height==140);
        const pxa_canvas_dirty_rect_t* damage=nullptr;
        assert(!restarted.picture_regions(damage)&&!restarted.incremental_frame_due());
        file_opens=0;
        restarted.pump(Client::scroll_settle_ms+2,0,true);
        assert(file_opens==1);
    }
    static void avatar_repaints_only_its_region(){
        Client c;
        c.initial_fetch=true;c.permission=image_stream;
        const std::string body=R"({"code":0,"data":{"list":[{"bvid":"BV1J4411v7g6","title":"测试","owner":{"mid":42,"name":"UP 主","face":"//i0.hdslb.com/avatar.png"}}]}})";
        reply(c,Client::Job::popular,body);
        assert(!std::strcmp(c.popular[0].avatar,"https://i0.hdslb.com/avatar.png"));
        media::Canvas canvas;
        canvas.viewport.width=330;canvas.viewport.height=540;canvas.viewport.content={4,8,320,520};
        canvas.begin(320,520,0xffffff);c.render(canvas,false,"");
        const std::string_view commands(reinterpret_cast<const char*>(canvas.frame.data),canvas.frame.length);
        assert(commands.find("UP 主")!=std::string_view::npos);
        assert(commands.find("billy")==std::string_view::npos&&canvas.find(20,28)==100);
        image_http_token=0;
        c.pump(99,image_stream,true);
        assert(!image_http_token);

        c.page=Page::search;c.results=c.popular;
        std::strcpy(c.query,"测试");
        canvas.begin(320,520,0xffffff);c.render(canvas,false,"");
        file_opens=0;
        c.pump(100,image_stream,true);
        assert(image_http_token>0xb1200000&&!file_opens);
        uint8_t opened[12]{};
        pxa_store_u64(opened+4,image_stream);
        pxa_event_t event{};
        event.service=PXA_NET_SERVICE;event.opcode=PXA_HTTP_OPEN;event.token=image_http_token;
        event.payload=opened;event.payload_size=sizeof(opened);
        assert(c.event(event));
        c.pump(101,image_stream,true);
        assert(decode_token>image_http_token&&!file_opens);
        uint8_t decoded[40]{};
        pxa_store_u64(decoded+4,image_stream+1);decoded[12]=PXA_ASSET_IMAGE;
        pxa_store_u16(decoded+16,64);pxa_store_u16(decoded+18,64);
        pxa_store_u16(decoded+32,64);pxa_store_u16(decoded+34,64);pxa_store_u32(decoded+36,1024);
        event.service=PXA_ASSETS_SERVICE;event.opcode=PXA_ASSETS_DECODE_IMAGE;event.token=decode_token;
        event.payload=decoded;event.payload_size=sizeof(decoded);
        assert(c.event(event));
        c.pump(102,image_stream,true);
        assert(c.incremental_frame_due()&&!c.scroll_changed);
        canvas.begin(320,520,0xffffff);c.render(canvas,false,"");
        const pxa_canvas_dirty_rect_t* damage=nullptr;
        assert(c.picture_regions(damage)==1&&!c.incremental_frame_due());
        assert(damage[0].x==21&&damage[0].y==239&&damage[0].width==16&&damage[0].height==16);
        assert(!canvas.frame.failed);

        c.results.resize(12,c.popular.front());
        c.ready_picture=image_stream+1;
        canvas.viewport.height=670;canvas.viewport.content.h=650;
        canvas.begin(320,650,0xffffff);c.render(canvas,false,"");
        assert(c.picture_regions(damage)==1&&damage[0].x==21&&damage[0].width==169&&damage[0].height>16);

        c.selected=c.popular.front();
        const std::string view=R"({"data":{"bvid":"BV1J4411v7g6","title":"详情","owner":{"mid":42,"name":"UP 主"}}})";
        assert(c.apply_view_data({reinterpret_cast<const uint8_t*>(view.data()),view.size()}));
        assert(!std::strcmp(c.selected.avatar,"https://i0.hdslb.com/avatar.png"));
    }
    static void check_resume_footer(Client& c,bool visible){
        for(int width:{192,320,569}){
            media::Canvas canvas;
            canvas.viewport.width=width;canvas.viewport.content={0,0,width,320};canvas.begin(width,320,0);
            c.render(canvas,false,"");
            const std::string_view commands(reinterpret_cast<const char*>(canvas.frame.data),canvas.frame.length);
            assert((commands.find("从头播放")!=std::string_view::npos)==visible);
            assert((commands.find("00:33")!=std::string_view::npos)==visible);
            assert(canvas.find(30,290)==110&&canvas.find(width-30,290)==(visible?111:110));
        }
    }
    static void comment_threads(){
        Client c;c.permission=uint64_t(1)<<32;c.page=Page::detail;c.selected.aid=11323891;
        c.click(141);
        assert(c.section==Section::comments&&c.request_url.find("/reply?")!=std::string::npos);
        reply(c,Client::Job::section,R"({"code":0,"data":{"replies":[{"rpid":12,"rcount":0,"content":{"message":"独立评论"}},{"rpid":98765432101,"rcount":25,"member":{"uname":"楼主"},"content":{"message":"主题内容"},"replies":[{"content":{"message":"不应显示预览"}}]}],"page":{"num":1,"count":25}}})");
        assert(c.section_data.entries.size()==2);
        for(int i=0;i<10;++i)c.section_data.entries.emplace_back(c.section_data.entries.front());
        media::Canvas canvas;canvas.viewport.content={0,0,320,400};
        auto render=[&](bool incremental){
            canvas.begin(320,400,0);c.render(canvas,false,"",incremental);
            assert(!canvas.frame.failed);
            return std::string(reinterpret_cast<const char*>(canvas.frame.data),canvas.frame.length);
        };
        auto frame=render(false);
        assert(frame.find("不应显示预览")==std::string::npos && canvas.find(50,110)!=600);
        assert(canvas.find(50,190)==601);
        c.click(600);assert(!c.api.active && c.section==Section::comments);
        c.set_scroll(45);render(true);assert(!c.update_cover_targets);
        const auto* rows=c.section_data.entries.data();
        c.click(601);
        assert(c.section==Section::replies&&c.scroll==0&&c.api.active);
        assert(c.request_url.find("/reply/reply?type=1&oid=11323891&root=98765432101&pn=1&ps=20")!=std::string::npos);
        assert(render(false).find("正在加载")!=std::string::npos);
        reply(c,Client::Job::section,R"({"code":0,"data":{"root":{"rpid":98765432101},"replies":[{"rpid":14,"member":{"uname":"作者"},"content":{"message":"二级消息"}}],"page":{"num":1,"size":20,"count":21}}})");
        assert(render(false).find("二级消息")!=std::string::npos && c.section_data.more);
        c.click(106);assert(c.request_url.find("&pn=2&")!=std::string::npos && c.section_data.entries.empty());
        reply(c,Client::Job::section,R"({"code":0,"data":{"root":{"rpid":41},"replies":[]}})");
        assert(*c.error);c.click(104);assert(c.api.active&&!*c.error);
        assert(c.back()&&c.scroll==45&&c.section==Section::comments&&!c.api.active);
        assert(c.section_data.entries.data()==rows&&c.section_page==1&&c.section_data.more);
        assert(render(false).find("主题内容")!=std::string::npos);
        c.click(601);reply(c,Client::Job::section,R"({"code":0,"data":{"replies":null}})");
        assert(render(false).find("暂无可展示的回复")!=std::string::npos);
        assert(c.back()&&c.back()&&c.page==Page::detail);
    }
    static void comment_sorting(){
        Client c;c.permission=uint64_t(1)<<32;c.page=Page::detail;c.selected.aid=50;
        c.click(141);assert(c.request_url.ends_with("sort=2"));
        reply(c,Client::Job::section,R"({"code":0,"data":{"replies":[],"page":{"count":40}}})");
        c.click(106);assert(c.section_page==2);
        c.click(144);assert(c.section_page==1&&c.request_url.ends_with("sort=0"));
        reply(c,Client::Job::section,R"({"code":0,"data":{"top":{"upper":{"rpid":42,"rcount":1,"content":{"message":"置顶内容"}}},"replies":[]}})");
        media::Canvas canvas;canvas.viewport.content={0,0,192,240};canvas.begin(192,240,0);
        c.render(canvas,false,"");
        std::string_view frame(reinterpret_cast<const char*>(canvas.frame.data),canvas.frame.length);
        assert(!canvas.frame.failed&&frame.find("置顶")!=std::string_view::npos&&frame.find("时间排序")!=std::string_view::npos);
        c.scroll=37;c.click(600);
        assert(c.section==Section::replies&&c.request_url.find("root=42")!=std::string::npos);
        assert(c.back()&&c.comment_sort==CommentSort::latest&&c.scroll==37);
        c.click(104);assert(c.request_url.ends_with("sort=0"));
    }
    static void series_and_chapters(){
        Client c;c.permission=uint64_t(1)<<32;c.page=Page::detail;
        std::strcpy(c.selected.bvid,"BV1J4411v7g6");c.selected.cid=93;c.selected.mid=42;
        c.selected.duration=40;std::strcpy(c.selected.title,"正片");c.parts.push_back(c.selected);
        c.click(142);assert(c.request_url.find("/x/space/arc/search?mid=42")!=std::string::npos&&!api_sent_cookies);
        c.api.cancel();c.api.failed=true;c.api.status=412;c.complete();
        assert(c.job==Client::Job::author_related&&!api_sent_cookies&&c.section_data.partial_works);
        reply(c,Client::Job::author_related,R"({"code":0,"data":[
            {"owner":{"mid":8},"bvid":"BV1aFUizfEWC","title":"无关"},
            {"owner":{"mid":42},"bvid":"BV15eUezZEN6","title":"同作者"},
            {"owner":{"mid":42},"bvid":"BV1J4411v7g6","title":"重复"}]})");
        assert(c.section_data.videos.size()==2&&c.section_data.videos.back().mid==42&&!c.section_data.more);
        draw(c);c.click(104);
        reply(c,Client::Job::section,R"({"code":0,"data":{"list":{"vlist":[]}}})");
        assert(!c.section_data.partial_works);
        c.click(104);reply(c,Client::Job::section,R"({"code":-799})");
        assert(c.section_data.partial_works&&c.job==Client::Job::author_related);
        reply(c,Client::Job::author_related,R"({"code":-799})");
        assert(c.section_data.videos.size()==1&&!c.busy());
        assert(c.back());
        Video cached=c.selected;std::strcpy(cached.bvid,"BV15eUezZEN6");
        c.popular={cached};c.results={cached};c.click(142);
        c.api.cancel();c.api.failed=true;c.api.status=429;c.complete();
        assert(c.section_data.partial_works&&c.section_data.videos.size()==2&&!c.busy());
        assert(c.back());
        c.click(140);assert(c.job==Client::Job::chapters&&c.section_data.videos.size()==1);
        reply(c,Client::Job::chapters,R"({"code":0,"data":{"cid":93,"view_points":[{"from":15,"content":"章节一"}]}})");
        assert(c.section_data.videos.size()==2);c.click(401);
        assert(c.play_request&&c.page==Page::detail&&c.resume_us==15000000);
        c.play_request=false;c.selected.ep_id=40;c.click(140);
        assert(c.job==Client::Job::season&&c.request_url.ends_with("ep_id=40"));
        reply(c,Client::Job::season,R"({"code":0,"result":{"episodes":[{"id":40,"cid":93,"bvid":"BV1J4411v7g6","title":"1","badge":"会员"}]}})");
        assert(!c.section_data.more&&c.section_data.videos.size()==1);
        assert(c.section_data.videos.front().ep_id==40);draw(c);
        c.back();c.selected.aid=22;c.click(141);
        reply(c,Client::Job::section,R"({"code":0,"data":{"page":{"num":1,"size":20,"count":21},"replies":[{"rpid":1,"content":{"message":"预览"}}]}})");
        assert(!c.section_data.more&&c.section_data.login_limited);
        c.click(144);
        reply(c,Client::Job::section,R"({"code":0,"data":{"page":{"num":0,"size":0,"count":0},"replies":[]}})");
        assert(c.section_data.login_limited);draw(c);
    }
    static void author_home(){
        Client c;c.permission=uint64_t(1)<<32;c.page=Page::detail;
        c.selected.mid=42;std::strcpy(c.selected.author,"创作者");
        assert(c.account.accept_url("https://passport.biligame.com/crossDomain?SESSDATA=fake&bili_jct=fake&DedeUserID=14"));
        std::strcpy(c.account.buvid,"fixture");
        constexpr auto nav=R"({"code":0,"data":{"isLogin":true,"wbi_img":{"img_url":"https://i0.hdslb.com/bfs/wbi/7cd084941338484aae1ad9425b84077c.png","sub_url":"https://i0.hdslb.com/bfs/wbi/4932caff0ff746eab6f01bf08b70ac45.png"}}})";
        c.click(142);assert(c.section==Section::author&&c.job==Client::Job::nav);
        reply(c,Client::Job::nav,nav);
        assert(c.job==Client::Job::section&&c.request_url.find("/x/space/wbi/arc/search?")!=std::string::npos&&c.request_url.find("mid=42")!=std::string::npos);
        reply(c,Client::Job::section,R"({"code":-403,"message":"签名过期"})");
        assert(c.author_signature_refreshed&&c.job==Client::Job::nav);
        reply(c,Client::Job::nav,nav);
        reply(c,Client::Job::section,R"({"code":-403,"message":"签名过期"})");
        assert(!c.busy()&&*c.error);
        c.click(104);assert(!c.author_signature_refreshed&&c.busy());
        reply(c,Client::Job::section,R"({"code":0,"data":{"list":{"vlist":[{"bvid":"BV1J4411v7g6","title":"公开作品","length":"1:10"}]},"page":{"pn":1,"ps":12,"count":13}}})");
        assert(c.section_data.more&&c.section_data.videos.size()==1&&c.section_data.videos.front().duration==70);
        draw(c);
        c.scroll=37;c.click(146);
        assert(c.section==Section::author_folders&&c.request_url.find("up_mid=42")!=std::string::npos&&!api_sent_cookies);
        reply(c,Client::Job::section,R"({"code":0,"data":{"list":[{"id":8,"attr":1,"title":"私密"},{"id":123,"attr":0,"title":"公开收藏"}]}})");
        assert(c.section_data.entries.size()==1&&c.section_data.entries.front().id==123);
        c.scroll=14;c.click(600);
        assert(c.section==Section::author_favorites&&c.folder_title=="公开收藏"&&c.request_url.find("media_id=123")!=std::string::npos&&!api_sent_cookies);
        reply(c,Client::Job::section,R"({"code":0,"data":{"info":{"attr":0},"medias":[{"bvid":"BV1J4411v7g6","title":"收藏内作品"}]}})");
        assert(c.section_data.videos.size()==1);draw(c);
        c.click(104);reply(c,Client::Job::section,R"({"code":-403,"message":"没有访问权限"})");
        assert(c.section_data.videos.empty()&&c.section_data.private_content&&!*c.error);
        assert(c.back()&&c.section==Section::author_folders&&c.scroll==14);
        c.click(145);assert(c.section==Section::author&&c.scroll==37&&c.section_data.videos.size()==1);
        assert(c.back()&&c.page==Page::detail);
        c.click(142);
        assert(c.section==Section::author&&c.busy());
        c.click(146);
        assert(c.section==Section::author_folders&&c.busy());
        c.click(145);
        assert(c.section==Section::author&&c.busy()&&c.request_url.find("/space/wbi/arc/search")!=std::string::npos);
    }
    static void history_storage(){
        Client c;c.history_get=42;
        std::strcpy(c.selected.bvid,"BV1J4411v7g6");std::strcpy(c.selected.title,"新记录");
        c.selected.cid=19;c.record(12000000);
        assert(c.history_dirty&&!c.history_loaded);
        Library stored;Video old{};
        std::strcpy(old.bvid,"BV1xx411c7mD");std::strcpy(old.title,"已有记录");
        stored.put(old,44);
        const auto bytes=stored.encode();
        std::vector<uint8_t> payload(8+bytes.size());
        pxa_store_u16(payload.data()+4,2);pxa_store_u16(payload.data()+6,bytes.size());
        std::copy(bytes.begin(),bytes.end(),payload.begin()+8);
        assert(c.event({PXA_STORAGE_SERVICE,PXA_STORAGE_GET,42,payload.data(),uint32_t(payload.size())}));
        assert(c.history_loaded&&c.history.records.size()==2&&c.history.records.front().position==12);
        const unsigned before=storage_writes;
        storage_submit_status=PXA_STATUS_BUSY;
        c.save_pump();assert(storage_writes==before+1&&c.history_dirty&&!c.save_token);
        c.now=799;c.save_pump();assert(storage_writes==before+1);
        storage_submit_status=PXA_STATUS_OK;c.record(15000000);
        c.now=800;c.save_pump();assert(storage_writes==before+2&&c.save_token&&!c.history_dirty);
        Library latest;
        assert(latest.decode(last_storage_value.data(),last_storage_value.size()));
        assert(latest.records.size()==2&&latest.records.front().position==15);
        uint8_t failed[4];pxa_store_u32(failed,uint32_t(PXA_STATUS_IO_ERROR));
        assert(c.event({PXA_STORAGE_SERVICE,PXA_STORAGE_SET,c.save_token,failed,4}));
        c.now=2800;c.save_pump();assert(storage_writes==before+2&&c.history_save_failed&&c.history_loaded);
        c.leave_player();assert(std::strstr(c.info,"本地记录保存失败"));
        c.record(18000000);c.save_pump();
        uint8_t ok[4]{};
        assert(c.event({PXA_STORAGE_SERVICE,PXA_STORAGE_SET,c.save_token,ok,4}));
        assert(!c.history_dirty&&!c.history_save_failed);
    }
    static void comment_layout(){
        Client c;c.page=Page::section;c.section=Section::comments;
        Entry entry;std::memset(entry.body,'a',250);
        c.section_data.entries.assign(24,entry);
        auto render=[&](int width){
            media::Canvas canvas;canvas.viewport.width=width;canvas.viewport.content={0,0,width,320};
            canvas.begin(width,320,0);c.render(canvas,false,"");assert(!canvas.frame.failed);
            assert(c.max_scroll==24*(62+c.text_height(entry.body,width-48,12))-(320-12-92));
        };
        render(320);c.scroll=c.max_scroll;render(320);render(480);
        c.section_data.clear();
        std::strcpy(entry.body,"short");
        c.section_data.entries.assign(24,entry);render(480);
        assert(c.scroll==c.max_scroll);
    }
    static void compact_covers(){
        Client c;
        c.initial_fetch=true;c.permission=image_stream;
        c.popular.resize(4);
        std::strcpy(c.popular.front().pic,"https://i0.hdslb.com/test.jpg");
        media::Canvas canvas;
        canvas.viewport.content={0,0,409,281};
        canvas.density=51200;
        assert(c.persist_cover(PictureSize::compact_card));
        c.popular_page=2;
        assert(!c.persist_cover(PictureSize::compact_card)&&c.persist_cover(PictureSize::regular));
        canvas.begin(409,281,0);c.render(canvas,false,"");
        image_http_token=decode_token=0;file_opens=0;
        c.pump(100,image_stream,true);
        assert(image_http_token&&!file_opens);
        uint8_t opened[12]{};
        pxa_store_u64(opened+4,image_stream);
        pxa_event_t event{};
        event.service=PXA_NET_SERVICE;event.opcode=PXA_HTTP_OPEN;event.token=image_http_token;
        event.payload=opened;event.payload_size=sizeof(opened);
        assert(c.event(event));
        compact_decode=true;c.pump(101,image_stream,true);compact_decode=false;
        assert(decode_token>image_http_token&&!file_opens);
        c.home_section=Section::dynamic;
        assert(c.persist_cover(PictureSize::compact_card));
        c.home_page=2;assert(!c.persist_cover(PictureSize::compact_card));
        c.permission=0;assert(c.persist_cover(PictureSize::compact_card));
    }
    static void captions(){
        Client c;
        c.popular.resize(4);
        std::strcpy(c.popular[2].title,"新新 A 字");
        std::strcpy(c.popular[2].author,"林");
        media::Canvas canvas;
        canvas.viewport.content={0,0,409,281};
        canvas.density=51200;
        canvas.begin(409,281,0);
        c.render(canvas,false,"");
        c.pointer_down=true;c.warm_caption();c.pointer_down=false;
        c.fling_ms=240;c.warm_caption();c.fling_ms=0;
        c.in_player=true;c.warm_caption();c.in_player=false;
        c.page=Page::detail;c.warm_caption();c.page=Page::home;
        c.settle_scroll();c.warm_caption();
        assert(!glyph_calls);
        c.now=c.scroll_quiet_until;
        c.warm_caption();c.warm_caption();
        assert(glyph_calls==1&&glyph_code==U'新'&&glyph_pixels==9);
        pxa_event_t e{};
        e.service=PXA_FONT_SERVICE;e.opcode=PXA_FONT_GLYPH;e.token=glyph_token+1;
        assert(!c.event(e));c.warm_caption();assert(glyph_calls==1);
        e.token=glyph_token;assert(c.event(e));c.warm_caption();
        assert(glyph_calls==2&&glyph_code==U'字');
        e.token=glyph_token;assert(c.event(e));c.warm_caption();
        assert(glyph_calls==3&&glyph_code==U'林');
        c.captions.reset();
        std::strcpy(c.popular[2].title,"更新");
        c.warm_caption();assert(glyph_calls==3);
        e.token=glyph_token;assert(c.event(e));
        glyph_status=PXA_STATUS_UNSUPPORTED;
        c.warm_caption();c.warm_caption();glyph_status=0;
        assert(glyph_calls==4&&glyph_code==U'更'&&!c.captions.pending);
        c.scroll=172;canvas.begin(409,281,0);c.render(canvas,false,"");
        assert(std::string_view(reinterpret_cast<const char*>(canvas.frame.data),canvas.frame.length).find("更新")!=std::string_view::npos);
    }
    static void momentum(){
        Client c;
        c.popular.resize(20);
        media::Canvas canvas;
        for(unsigned density:{51200u,52428u,52429u})for(int y=-100;y<300;++y){
            const auto pixels=[&](int v){return int64_t(v)*density/65536;};
            const int h=Client::native_span(y,80,density);
            assert(pixels(y+h)-pixels(y)==80);
        }
        canvas.viewport.content={0,0,409,281};
        canvas.density=51200;
        auto render=[&]{
            canvas.begin(409,281,0);
            c.render(canvas,false,"");
            c.scroll_changed=false;
            assert(!canvas.frame.failed);
        };
        render();
        assert(c.home_cover_size==PictureSize::compact_card);
        assert(c.top_strip.size&&c.bottom_strip.size);
        const std::vector<uint8_t> first(canvas.frame.data,canvas.frame.data+canvas.frame.length);
        const unsigned hit_count=canvas.count,records=canvas.frame.records;
        canvas.begin(409,281,0);
        c.render(canvas,false,"",true);
        assert(!canvas.frame.failed&&canvas.frame.records==records&&canvas.count==hit_count);
        assert(canvas.frame.length==first.size()&&!std::memcmp(first.data(),canvas.frame.data,first.size()));
        c.popular_page=2;render();
        assert(canvas.frame.length!=first.size()||std::memcmp(first.data(),canvas.frame.data,first.size()));
        c.popular_page=1;render();
        const auto [top,bottom]=c.scroll_bounds(canvas);
        assert(bottom-top>=163&&bottom-top<=172);
        assert(canvas.find(65,bottom-5)==200&&canvas.find(65,bottom+4)==101);
        assert(canvas.find(20,20)==100&&canvas.find(70,20)==120);
        assert(canvas.find(298,20)==105&&canvas.find(350,20)==106&&canvas.find(383,20)==104);
        assert(canvas.find(100,120)==200&&canvas.find(300,252)==102);
        auto touch=[&](unsigned phase,int y,unsigned ms){
            pxa_ui_pointer_data_t p{};
            p.x=70;p.y=y;p.timestamp_us=ms*1000;p.phase=phase;
            c.pointer(canvas,p,ms);
        };
        auto flick=[&](unsigned ms){
            touch(PXA_POINTER_DOWN,190,ms);
            touch(PXA_POINTER_MOVE,140,ms+40);
            touch(PXA_POINTER_UP,110,ms+65);
            assert(c.fling_ms&&c.scroll_busy());
        };
        flick(10);assert(c.scroll==80);
        c.pump(120,0,true);
        assert(c.scroll>80&&c.scroll_changed);
        render();
        touch(PXA_POINTER_DOWN,122,130);
        touch(PXA_POINTER_UP,122,150);
        assert(!c.fling_ms&&c.page==Page::home);
        flick(165);c.pump(700,0,true);
        assert(!c.fling_ms&&c.scroll_busy());
        c.pump(790,0,true);assert(c.scroll_busy());
        c.pump(700+Client::scroll_settle_ms,0,true);assert(!c.scroll_busy());
        touch(PXA_POINTER_DOWN,162,1000);touch(PXA_POINTER_MOVE,108,1034);touch(PXA_POINTER_UP,108,1140);
        assert(!c.fling_ms);
        flick(1200);c.move_controller(canvas,0,1);assert(!c.fling_ms);
        c.scroll=c.max_scroll-100;
        flick(1400);c.pump(1550,0,true);
        assert(c.scroll==c.max_scroll&&!c.fling_ms);
        c.scroll=0;
        flick(1600);c.suspend();assert(!c.scroll_busy()&&!c.cover_network_at);
        c.scroll=0;
        touch(PXA_POINTER_DOWN,190,2000);
        touch(PXA_POINTER_MOVE,170,2040);
        touch(PXA_POINTER_UP,72,2175); // merged motion, last paint was 135 ms ago
        assert(c.fling_ms&&c.fling_start==2175&&c.scroll==118);
        c.pump(2175,0,true);
        assert(c.scroll==118);
        c.pump(2200,0,true);assert(c.scroll>118);
        c.pump(2650,0,true);
        assert(!c.fling_ms&&c.cover_network_at>c.scroll_quiet_until);
        c.pump(c.scroll_quiet_until,0,true);
        assert(!c.scroll_busy()&&c.now<c.cover_network_at);
        touch(PXA_POINTER_DOWN,190,3100);
        touch(PXA_POINTER_MOVE,125,3140);
        touch(PXA_POINTER_UP,124,3390); // held before releasing
        assert(!c.fling_ms);
    }
    static void controller_navigation(int height) {
        Client c;
        Video video{};
        std::strcpy(video.bvid,"BV1J4411v7g6");
        std::strcpy(video.title,"Test video");
        c.popular.assign(12,video);
        media::Canvas canvas;
        canvas.viewport.width=320;canvas.viewport.height=height;
        canvas.viewport.content={0,0,320,height};
        const auto render=[&] {
            canvas.begin(320,height,0);
            c.render(canvas,false,"");
            c.render_controller_focus(canvas);
            assert(!canvas.frame.failed);
        };
        render();
        c.move_controller(canvas,0,1);render();
        assert(c.focused_action(canvas)==200);
        c.move_controller(canvas,1,0);render();
        assert(c.focused_action(canvas)==201);
        c.move_controller(canvas,1,0);render();
        assert(c.focused_action(canvas)==201);
        c.move_controller(canvas,-1,0);render();
        assert(c.focused_action(canvas)==200);
        c.move_controller(canvas,1,0);render();
        for (unsigned i=0;i<32 && c.focused_action(canvas)!=211;++i) {
            c.move_controller(canvas,0,1);
            render();
        }
        assert(c.scroll>0 && c.focused_action(canvas)==211);
        c.controller_click(c.focused_action(canvas));render();
        assert(c.page==Page::detail && c.focused_action(canvas)==110);
        c.controller_click(c.focused_action(canvas));
        assert(c.play_request);
        assert(c.back() && c.page==Page::home);
        c.controller_click(100);render();
        assert(c.page==Page::search && c.focused_action(canvas)==30);
        pxa_ui_pointer_data_t touch{};
        touch.phase=PXA_POINTER_DOWN;
        c.pointer(canvas,touch,c.now);
        assert(!c.controller_active);
    }
    static void run(){Client c;c.permission=uint64_t(1)<<32;c.account_loaded=c.history_loaded=c.saved_loaded=c.searches_loaded=true;
        std::string view=R"({"code":0,"data":{"bvid":"BV1J4411v7g6","title":"多 P 视频","cid":1,"aid":10,"owner":{"mid":20,"name":"UP"},"duration":90,"pages":[{"cid":1,"part":"第一 P","duration":90},{"cid":2,"part":"第二 P","duration":120}]}})";
        Video v;std::snprintf(v.bvid,sizeof(v.bvid),"BV1J4411v7g6");std::snprintf(v.title,sizeof(v.title),"加载中");c.open(v);c.click(140);assert(c.page==Page::detail); // A pending view must not expose stale parts.
        reply(c,Client::Job::view,view);assert(c.parts.size()==2);draw(c);c.click(140);assert(c.page==Page::section&&c.section_data.videos.size()==2);draw(c);
        c.click(401);assert(!c.api.active&&c.selected.cid==2&&c.selected.duration==120);
        c.open(c.selected,true);assert(c.api.active);reply(c,Client::Job::view,view);
        c.record(33000000);check_resume_footer(c,true);
        c.click(111);assert(c.play_request&&!c.resume_us&&c.resume_seconds()==33);
        c.click(110);assert(c.resume_us==33000000);c.play_request=false;
        c.selected.duration=37;check_resume_footer(c,false);c.selected.duration=120;
        c.selected.cid=1;check_resume_footer(c,false);c.click(110);assert(c.resume_us==0);c.play_request=false;c.back();assert(c.page==Page::section);c.back();assert(c.page==Page::detail);c.back();assert(c.page==Page::home);
        c.click(122);assert(*c.error&&!c.api.active);draw(c);c.click(102);c.click(132);assert(c.page==Page::section&&*c.error);draw(c);c.back();assert(c.page==Page::library);
        assert(c.account.accept_url("https://passport.biligame.com/crossDomain?SESSDATA=fake&bili_jct=fake&DedeUserID=1"));std::snprintf(c.account.name,sizeof(c.account.name),"账号昵称测试");draw(c);
        c.click(133);reply(c,Client::Job::section,R"({"code":0,"data":{"list":[{"id":123,"title":"收藏夹","media_count":7}],"has_more":false}})");assert(c.section==Section::folders&&c.section_data.entries.size()==1);draw(c);
        c.click(600);assert(c.section==Section::favorites&&c.folder_id==123);reply(c,Client::Job::section,R"({"code":0,"data":{"medias":[{"bvid":"BV1J4411v7g6","title":"收藏的视频","cover":"https://i0.hdslb.com/a.jpg","upper":{"name":"UP"},"duration":24977}],"has_more":false}})");assert(c.section_data.videos.size()==1);draw(c);c.back();assert(c.section==Section::folders);
        c.page=Page::home;c.click(122);reply(c,Client::Job::section,R"({"code":0,"data":{"items":[],"offset":"next","has_more":true}})");c.click(106);assert(c.home_page==2&&c.home_cursors.back()=="next");c.click(102);c.click(133);c.back();c.click(101);assert(c.home_page==2&&c.home_cursors.back()=="next");
        c.click(130);reply(c,Client::Job::qr,R"({"code":0,"data":{"url":"https://account.bilibili.com/h5/account-h5/auth/scan-web?navhide=1&qrcode_key=0123456789abcdef0123456789abcdef","qrcode_key":"0123456789abcdef0123456789abcdef"}})");assert(c.login.valid);draw(c);
        reply(c,Client::Job::poll,R"({"code":0,"data":{"code":86090}})");assert(c.login.scanned);c.back();assert(!c.login.valid&&c.page==Page::home);c.click(102);
        c.click(130);reply(c,Client::Job::poll,R"({"code":0,"data":{"code":0,"url":"https://passport.biligame.com/crossDomain?DedeUserID=42&SESSDATA=newfake&bili_jct=newcsrf"}})");
        assert(c.account.logged_in()&&!std::strcmp(c.account.uid,"42")&&c.account_dirty&&c.page==Page::library&&c.trail.empty());
        reply(c,Client::Job::nav,R"({"code":0,"data":{"isLogin":true,"uname":"已登录昵称"}})");assert(!std::strcmp(c.account.name,"已登录昵称"));
        c.click(131);assert(c.account.logged_in());c.click(131);assert(!c.account.logged_in()&&c.account_dirty);draw(c);
    }
};
}
int main(){bili::ClientTests::series_and_chapters();bili::ClientTests::compact_covers();bili::ClientTests::captions();bili::ClientTests::momentum();bili::ClientTests::comment_layout();bili::ClientTests::comment_threads();bili::ClientTests::comment_sorting();bili::ClientTests::author_home();bili::ClientTests::history_storage();bili::ClientTests::controller_navigation(240);bili::ClientTests::controller_navigation(320);bili::ClientTests::network();bili::ClientTests::cached_home_and_scroll();bili::ClientTests::avatar_repaints_only_its_region();bili::ClientTests::run();std::puts("Client startup, retry, cached home and details, navigation, comments, creator collections, history storage, login and UI frames passed");}
