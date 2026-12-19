// SPDX-License-Identifier: MIT
#pragma once
#include "catalog.hpp"
#include "sections.hpp"
#include "covers.hpp"
#include "http.hpp"
#include "widgets.hpp"
#include "controller.hpp"
#include "../common/media/canvas.hpp"
#include "pxa_clock.h"
#include "pxa_font.h"
#include "pxa_storage.h"
#include <span>
namespace bili {
enum class Page {home,search,library,detail,section,login};
class Client {
#ifdef BILLY_TESTING
    friend struct ClientTests;
#endif
    enum class Job {none,popular,search,view,nav,spi,section,qr,poll,season,chapters,author_related};
    Http api;
    size_t season_probe_at=0;
    Account account;
    LoginCode login;
    Section section=Section::popular,home_section=Section::popular;
    SectionData section_data,home_data;
    std::vector<std::string> home_cursors{std::string{}};unsigned home_page=1;
    std::vector<Video> parts;
    std::vector<std::string> cursors{std::string{}};
    std::string mixin;
    Video section_context{};
    unsigned section_page=1;uint64_t folder_id=0;
    std::string folder_title;
    CommentSort comment_sort=CommentSort::hot;
    bool author_signature_refreshed=false;
    uint64_t account_get=0;bool account_loaded=false,account_dirty=false,logout_confirm=false;
    uint8_t qr_commands[65536]{};

    Covers covers;
    Job job=Job::none;
    struct ViewCache {
        Video video{};
        std::vector<Video> parts;
        uint64_t expires=0;
    } view_cache;
    std::string request_url;
    uint64_t retry_at=0;
    unsigned retried=0;
    struct Navigation {
        Page page;int scroll;Video selected,context;Section section;unsigned number;uint64_t folder;
        std::vector<std::string> cursors;SectionData data;std::vector<Video> parts;std::string error;
        CommentSort sort=CommentSort::hot;
        std::string folder_title{};
        bool reload=false;
    };
    std::vector<Navigation> trail;
    unsigned thread_index=0;
    const Entry* thread_parent() const {
        if(section!=Section::replies||trail.empty())return nullptr;
        const auto& parent=trail.back();
        if(parent.section!=Section::comments||thread_index>=parent.data.entries.size())return nullptr;
        return &parent.data.entries[thread_index];
    }
    std::vector<Video> popular,results;
    static constexpr std::string_view popular_key="bili.popular.v1";
    uint64_t popular_get=0;
    std::vector<uint8_t> saved_popular,pending_popular;
    Library history,saved;
    SearchHistory searches;
    enum SaveKind {history_save,saved_save,search_save,account_save,popular_cache_save};
    struct SaveRetry {uint64_t until=0;bool retried=false,blocked=false;};
    std::array<SaveRetry,popular_cache_save> save_retries{};
    uint64_t search_get=0;bool searches_requested=false,searches_loaded=false,searches_dirty=false;
    SaveKind save_kind=history_save;
    uint64_t sequence=0xb1000000,permission=0,history_get=0,saved_get=0,save_token=0;
    uint64_t now=0;
    static constexpr int card_margin=12;
    bool history_loaded=false,saved_loaded=false,history_dirty=false,saved_dirty=false;
    bool history_loading=true,saved_loading=true;
    bool history_save_failed=false;
    uint64_t history_retry_at=0;
    unsigned history_read_attempts=0;
    void read_history() {
        history_loading=true;history_retry_at=0;
        ++history_read_attempts;
        history_get=++sequence;
        if(pxa_storage_request_get(history_get,"bili.history.v1",15)){
            history_get=0;
            if(history_read_attempts<3)history_retry_at=now+500*history_read_attempts;
            else history_loading=false;
        }
    }
    bool pointer_down=false,scroll_pointer=false,scrolled=false,update_cover_targets=false;
    bool library_saved=false,initial_fetch=false,deferred_fetch=false;
    // Do not start file or TLS work in the short gap between consecutive
    // swipes. Already decoded covers remain visible throughout the gesture.
    static constexpr uint64_t scroll_settle_ms=220;
    uint64_t scroll_quiet_until=0,cover_network_at=0;
    void settle_scroll() {
        scroll_quiet_until=now+scroll_settle_ms;
        // Local hits can appear first. Opening TLS in the pause between
        // two quick flicks can block the next drag for several frames.
        cover_network_at=now+480;
    }
    // Pointer timestamps and the guest clock have different origins. Estimate
    // velocity with the former, advance the release animation with the latter.
    uint64_t drag_stamp=0,fling_start=0;
    int drag_scroll=0,drag_speed=0,fling_origin=0,fling_distance=0,fling_ms=0;
    uint64_t ready_picture=0,last_scroll_present=0;
    bool refresh_picture_targets=false;
    std::pair<size_t,size_t> visible_home_covers{};
    PictureSize home_cover_size=PictureSize::small;
    // On small displays the Host reads CJK glyphs from storage. Prime the
    // shared caption cache a character at a time, outside the drag path.
    struct CaptionQueue {
        std::array<uint16_t,320> glyphs{};
        size_t card=2,count=0,next=0;
        int width=0;
        unsigned pixels=0;
        uint64_t pending=0;
        bool unsupported=false;
        void reset() {card=2;count=next=0;}
        void append(std::string_view row) {
            // Three-byte UTF-8 covers the common CJK block. Other characters
            // still render normally. Keep only distinct glyphs on this page.
            for(size_t i=0;i+2<row.size()&&count<glyphs.size();++i){
                const uint8_t a=row[i],b=row[i+1],c=row[i+2];
                if((a&0xf0)!=0xe0||(b&0xc0)!=0x80||(c&0xc0)!=0x80)continue;
                const uint16_t cp=((a&15)<<12)|((b&63)<<6)|(c&63);
                i+=2;
                if(cp<0x800||(cp>=0xd800&&cp<=0xdfff))continue;
                if(std::find(glyphs.begin(),glyphs.begin()+count,cp)==glyphs.begin()+count)
                    glyphs[count++]=cp;
            }
        }
    } captions;
    std::array<pxa_canvas_dirty_rect_t,4> picture_damage{};
    uint8_t damage_count=0;
    bool merged_damage=false;
    // Only replay on an incremental home frame. A full render (navigation,
    // new layout, theme, page or focus) records fresh commands and hit boxes.
    // These strips contain only packaged icons, text and shapes, never handles.
    struct StripStart { size_t offset; unsigned hits,records; };
    struct HomeStrip {
        uint8_t bytes[1024];
        media::Hit hits[8];
        unsigned size=0,count=0,records=0;
        static StripStart start(const media::Canvas& c) {
            return {c.frame.length,c.count,c.frame.records};
        }
        void capture(const media::Canvas& c,StripStart first) {
            size=0;
            if(c.frame.failed||c.frame.length-first.offset>sizeof bytes||c.count-first.hits>std::size(hits))return;
            size=c.frame.length-first.offset;count=c.count-first.hits;records=c.frame.records-first.records;
            std::memcpy(bytes,c.frame.data+first.offset,size);
            std::copy_n(c.hits+first.hits,count,hits);
        }
        bool replay(media::Canvas& c) const {
            if(!size||c.frame.failed||c.frame.length+size>c.frame.capacity||c.count+count>std::size(c.hits))return false;
            std::memcpy(c.frame.data+c.frame.length,bytes,size);
            c.frame.length+=size;c.frame.records+=records;
            std::copy_n(hits,count,c.hits+c.count);c.count+=count;
            return true;
        }
    } top_strip,bottom_strip;
    int down_x=0,down_y=0,down_scroll=0,max_scroll=0;
    unsigned down_hit=0;
    bool controller_active=false;
    unsigned controller_focus=0;
    media::Hit focus_before_scroll{};
    int focus_scroll_direction=0;
    uint8_t pointer_id=0;
    unsigned popular_page=1,search_page=1;
    uint8_t packet[4096]{};
    char error[160]{},info[128]{};
    uint64_t info_until=0;
    static inline uint32_t &background=ui::colors.background,&ink=ui::colors.text,&muted=ui::colors.muted,&pink=ui::colors.primary;
    void clear_account(){auto buvid=std::string(account.buvid);account={};std::snprintf(account.buvid,sizeof(account.buvid),"%s",buvid.c_str());
        save_changed(account_save);logout_confirm=false;trail.clear();section_data.clear();home_data.clear();popular.clear();home_cursors={std::string{}};home_page=1;}
    void cancel_api(){api.cancel();api.release_body();job=Job::none;retry_at=0;request_url.clear();}
    bool request_pending() const {return api.active||retry_at;}
    bool submit_api() {
        const bool public_folder=job==Job::section&&public_favorites(section);
        const bool public_works=job==Job::section&&section==Section::author&&!account.logged_in();
        auto cookies=(public_folder||public_works||job==Job::author_related)?std::string{}:account.cookie();
        char referer[96]{};bool author=job==Job::section&&section==Section::author&&!public_works;
        if(author)std::snprintf(referer,sizeof(referer),"https://space.bilibili.com/%llu",(unsigned long long)section_context.mid);
        const bool series=job==Job::season;
        season_probe_at=32*1024;
        return api.begin(++sequence,request_url.c_str(),permission,now,series?4*1024*1024:384*1024,false,0,
                         cookies.c_str(),author?referer:nullptr,series?30000:10000,nullptr,series?season_prefix_bytes:0);
    }
    void report_api_error(const char *message) {
        std::snprintf(error,sizeof(error),"%s",message);
        if(page==Page::home&&!popular.empty()){notice(error);error[0]=0;}
        dirty=true;
    }
    void get(const char *url,Job next) {
        covers.pause_network();cancel_api();error[0]=0;
        if(!permission){want_network=true;deferred_fetch=true;return;}
        job=next;request_url=url;retried=0;
        if(!submit_api()&&!api.done){report_api_error("无法发起网络请求，请重试");cancel_api();}
        dirty=true;
    }
    std::string signed_query(std::vector<std::pair<std::string,std::string>> params) {
        auto epoch=std::time(nullptr);auto query=wbi_query(std::move(params),mixin,epoch>0?uint64_t(epoch):0);
        if(query.empty())report_api_error("签名或系统时间不可用，请刷新重试");
        return query;
    }
    void load_nav(){get("https://api.bilibili.com/x/web-interface/nav",Job::nav);}
    void login_start(){login={};get("https://passport.bilibili.com/x/passport-login/web/qrcode/generate",Job::qr);}
    void fetch_section() {
        char url[1400]{};const auto& v=section_context;
        if(needs_account(section)&&!account.logged_in()){std::snprintf(error,sizeof(error),"登录后可查看%s",section_title(section));dirty=true;return;}
        switch(section){
        case Section::recommend:{if(mixin.empty()){load_nav();return;}auto q=signed_query({{"ps","12"},{"fresh_type","4"},{"feed_version","V8"},{"fresh_idx",std::to_string(popular_page)},
            {"fresh_idx_1h",std::to_string(popular_page)},{"fetch_row",std::to_string(popular_page)},{"brush","0"},{"homepage_ver","1"},{"y_num","5"},{"last_y_num","5"},{"web_location","1430650"}});
            if(q.empty())return;std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/web-interface/wbi/index/top/feed/rcmd?%s",q.c_str());break;}
        case Section::dynamic:std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/polymer/web-dynamic/v1/feed/all?type=video&offset=%s",url_encode(page==Page::home?home_cursors.back():cursors.back()).c_str());break;
        case Section::cloud_history:std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/web-interface/history/cursor?%s",cursors.back().empty()?"max=0&view_at=0&business=":cursors.back().c_str());break;
        case Section::folders:std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/v3/fav/folder/created/list?up_mid=%s&pn=%u&ps=20",account.uid,section_page);break;
        case Section::author_folders:
            if(!v.mid){report_api_error("未能定位 UP 主");return;}
            std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/v3/fav/folder/created/list?up_mid=%llu&pn=%u&ps=20",
                          (unsigned long long)v.mid,section_page);break;
        case Section::favorites:case Section::author_favorites:
            if(!folder_id){report_api_error("未能定位收藏夹");return;}
            std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/v3/fav/resource/list?media_id=%llu&pn=%u&ps=12&order=mtime&type=0&tid=0&platform=web",(unsigned long long)folder_id,section_page);break;
        case Section::watch_later:std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/v2/history/toview");break;
        case Section::author:{
            if(!v.mid){report_api_error("未能定位 UP 主");return;}
            if(!account.logged_in()){
                std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/space/arc/search?mid=%llu&pn=%u&ps=12&order=pubdate",
                    (unsigned long long)v.mid,section_page);
                break;
            }
            if(mixin.empty()){load_nav();return;}
            auto q=signed_query({{"mid",std::to_string(v.mid)},{"pn",std::to_string(section_page)},
                {"ps","12"},{"order","pubdate"},{"platform","web"},{"web_location","333.1387"},{"tid","0"}});
            if(q.empty())return;
            std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/space/wbi/arc/search?%s",q.c_str());
            break;}
        case Section::related:std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/web-interface/archive/related?bvid=%s",v.bvid);break;
        case Section::comments:
            if(!v.aid){report_api_error("缺少视频编号，请返回刷新详情");return;}
            std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/v2/reply?type=1&oid=%llu&pn=%u&ps=20&sort=%u",
                          (unsigned long long)v.aid,section_page,comment_sort==CommentSort::hot?2u:0u);break;
        case Section::replies:{
            const auto* parent=thread_parent();
            if(!v.aid||!parent||!parent->opens_thread()){report_api_error("无法定位原评论");return;}
            std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/v2/reply/reply?type=1&oid=%llu&root=%llu&pn=%u&ps=20",
                          (unsigned long long)v.aid,(unsigned long long)parent->id,section_page);
            break;
        }
        case Section::followings:std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/relation/followings?vmid=%s&pn=%u&ps=20&order=desc",account.uid,section_page);break;
        case Section::parts:
            if(v.ep_id) {
                std::snprintf(url,sizeof(url),"https://api.bilibili.com/pgc/view/web/season?ep_id=%llu",
                              (unsigned long long)v.ep_id);
                get(url,Job::season);
            }else{
                section_data.videos=parts;
                if(!v.cid||!video_id(v.bvid))return;
                std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/player/v2?bvid=%s&cid=%llu",v.bvid,
                              (unsigned long long)v.cid);
                get(url,Job::chapters);
            }
            return;
        default:return;}
        get(url,Job::section);
    }
    bool push_page(){if(trail.size()>=8){notice("请先返回上一层再继续浏览");return false;}
        Navigation state{page,scroll,selected,section_context,section,section_page,folder_id,cursors,{},{},error};
        state.sort=comment_sort;state.folder_title=folder_title;
        state.reload=page==Page::section&&(request_pending()||deferred_fetch);
        if(page==Page::section)state.data=std::move(section_data);
        if(page==Page::detail)state.parts=parts;
        trail.push_back(std::move(state));return true;}
    void enter_section(Section next){if(!push_page())return;cancel_api();
        section_context=selected;section=next;page=Page::section;section_page=1;cursors={std::string{}};section_data.clear();scroll=0;error[0]=0;dirty=true;
        comment_sort=CommentSort::hot;folder_title.clear();author_signature_refreshed=false;
        fetch_section();}
    void fetch_list() {
        if(page==Page::section){fetch_section();return;}if(page==Page::login){login_start();return;}
        char url[1024];
        if(page==Page::home && home_section!=Section::popular){section=home_section;fetch_section();return;}
        if(page==Page::home){std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/web-interface/popular?pn=%u&ps=12",popular_page);get(url,Job::popular);}
        else if(page==Page::search && *query){
            std::string trimmed=query;auto first=trimmed.find_first_not_of(" \t\r\n");
            if(first==std::string::npos){query[0]=0;input_changed=dirty=true;return;}
            trimmed=trimmed.substr(first,trimmed.find_last_not_of(" \t\r\n")-first+1);
            std::snprintf(query,sizeof(query),"%s",trimmed.c_str());
            searches.put(query);save_changed(search_save);
            char id[13]{};if(extract_id(query,id)){Video v{};std::memcpy(v.bvid,id,13);std::snprintf(v.title,sizeof(v.title),"%s",id);open(v);return;}
            char encoded[640]{};if(!media::json::encode(query,encoded,sizeof(encoded))){notice("搜索词过长");return;}
            std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/web-interface/search/type?search_type=video&keyword=%s&page=%u&order=totalrank",encoded,search_page);get(url,Job::search);
        }
    }
    void show_episodes() {
        section_data.more=episode_page(section_data.episodes,section_page,section_data.videos);
        scroll=0;dirty=true;
    }
    // An unavailable profile must not prevent access to the current video
    // or the creator's public folders. Never attribute a recommendation to
    // this creator based on its title, name, or position in the response.
    bool partial_author_page(Job failed,bool offline=false) {
        if(failed!=Job::section || page!=Page::section || section!=Section::author ||
           section_page!=1 || !section_context.mid || !video_id(section_context.bvid))return false;
        if(!section_data.videos.empty()){
            notice("作品更新失败，保留当前列表");api.release_body();dirty=true;return true;
        }
        section_data.clear();section_data.partial_works=true;
        section_data.videos.push_back(section_context);
        for(const auto* list:{&popular,&results}){
            for(const auto& video:*list){
                auto& videos=section_data.videos;
                if(videos.size()==12)break;
                if(video.mid==section_context.mid && video_id(video.bvid) &&
                   std::none_of(videos.begin(),videos.end(),[&](const Video& v){return !std::strcmp(v.bvid,video.bvid);}))
                    videos.push_back(video);
            }
        }
        if(offline || section_data.videos.size()==12){
            api.release_body();dirty=true;return true;
        }
        char url[160];
        std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/web-interface/archive/related?bvid=%s",section_context.bvid);
        get(url,Job::author_related);
        return true;
    }
    void complete() {
        if(job==Job::author_related) {
            JsonValue root{api.data(),api.used};
            auto& videos=section_data.videos;
            if(!api.failed && api_code(root.get("code"))==0) {
                media::json::Array list(root.get("data"));JsonValue item;
                for(unsigned i=0;i<64 && videos.size()<12 && list.next(item);++i){
                    if(item.get("owner").get("mid").number()!=section_context.mid)continue;
                    Video video;
                    if(parse_video(item,video) && std::none_of(videos.begin(),videos.end(),
                        [&](const Video& v){return !std::strcmp(v.bvid,video.bvid);}))videos.push_back(video);
                }
            }
            cancel_api();dirty=true;return;
        }
        if(job==Job::chapters) {
            // Optional chapter metadata must never hide locally available parts.
            JsonValue root{api.data(),api.used};
            if(!api.failed && api_code(root.get("code"))==0)
                add_chapters(section_data.videos,root.get("data"),section_context);
            else notice("章节暂不可用，可刷新重试");
            cancel_api();dirty=true;return;
        }
        if(api.failed&&retried<2&&job!=Job::qr&&job!=Job::poll&&
           (api.transient_failure()||api.status==200)){
            retry_at=now+(retried++?1800:450);api.release_body();return;
        }
        auto old_job=job;job=Job::none;
        if(api.failed){
            if((api.status==403||api.status==412||api.status==429||api.transient_failure()) &&
               partial_author_page(old_job,api.status!=403&&api.status!=412))return;
            const char *message=api.status==429?"请求过于频繁，请稍后重试":
                api.status==403||api.status==412?"站点暂时拒绝访问，请稍后重试":
                old_job==Job::view?"视频详情加载失败，请重试":"网络连接失败，请重试";
            report_api_error(message);api.release_body();return;
        }
        media::json::Value root{api.data(),api.used};
        const int code=api_code(root.get("code"));
        if(old_job==Job::nav){
            auto data=root.get("data"),wbi=data.get("wbi_img");char img[256]{},sub[256]{};wbi.get("img_url").string(img,sizeof(img));wbi.get("sub_url").string(sub,sizeof(sub));mixin=mixin_key(img,sub);
            if(account.logged_in()&&data.get("isLogin").boolean())data.get("uname").string(account.name,sizeof(account.name));
            else if(account.logged_in()&&code==-101){notice("登录已过期，请重新扫码");clear_account();}
            api.release_body();dirty=true;
            if(page==Page::library)return;
            if(mixin.empty()){report_api_error("暂时无法取得签名信息，请重试");return;}
            if(!*account.buvid)get("https://api.bilibili.com/x/frontend/finger/spi",Job::spi);
            else fetch_list();
            return;
        }
        if(old_job==Job::spi){char b[129]{};root.get("data").get("b_3").string(b,sizeof(b));if(Account::token(b,sizeof(account.buvid)))std::snprintf(account.buvid,sizeof(account.buvid),"%s",b);
            api.release_body();fetch_list();dirty=true;return;}
        if(code) {
            char message[100]{};root.get("message").string(message,sizeof(message));
            const bool on_section=old_job==Job::section&&page==Page::section;
            if(on_section && section==Section::author && account.logged_in() && code==-403 && !author_signature_refreshed &&
                (std::strstr(message,"签名")||std::strstr(message,"w_rid")||std::strstr(message,"signature"))){
                author_signature_refreshed=true;mixin.clear();
                api.release_body();load_nav();return;
            }
            if((code==-412 || code==-352 || code==-101 || code==-799 || code==-509) &&
               partial_author_page(old_job,code==-509))return;
            if(on_section && public_favorites(section) &&
                (code==-403||std::strstr(message,"私密")||std::strstr(message,"不公开"))) {
                section_data.clear();section_data.private_content=true;dirty=true;
            }else if(on_section && section==Section::author_favorites && code==-404){
                report_api_error("收藏夹已删除或已取消公开");
            }else if(on_section && section==Section::author && code==-101) {
                report_api_error("站点要求登录后查看作品，可先浏览公开收藏夹");
            }else if(code==-412||code==-352||code==-509||code==-799){
                report_api_error("站点暂时限制请求，请稍后重试");
            }else if(old_job==Job::view&&code==-404){
                report_api_error("视频不存在或已下架");
            }else report_api_error(*message?message:"站点暂未返回结果，请重试");
            api.release_body();return;
        }
        if(old_job==Job::qr){if(!login.generate(root.get("data"),now))std::snprintf(error,sizeof(error),"二维码生成失败，请重试");}
        else if(old_job==Job::poll){auto data=root.get("data");auto code=data.get("code").number(1);
            if(code==0){char url[2048]{};bool cut=false;data.get("url").string(url,sizeof(url),&cut);
                if(!account.accept_cookie_headers(api.response_cookies)&&(cut||!account.accept_url(url))){login.valid=false;std::snprintf(error,sizeof(error),"未能读取登录信息，请重新扫码");}
                else{account_loaded=true;save_changed(account_save);login={};page=Page::library;trail.clear();scroll=0;notice("登录成功");load_nav();return;}}
            else if(code==86090)login.scanned=true;
            else if(code!=86101){login.valid=false;std::snprintf(error,sizeof(error),"二维码已过期，请刷新");}
            login.next_poll=now+2500;
        }
        else if(old_job==Job::season){
            section_data.episodes=parse_episodes(season_episodes(root));
            if(section_data.episodes.empty())report_api_error("未能取得正片列表，请重试");
            else{
                size_t current=0;
                for(size_t i=0;i<section_data.episodes.size();++i)
                    if(section_data.episodes[i].id==section_context.ep_id){current=i;break;}
                section_page=unsigned(current/episodes_per_page+1);
                show_episodes();
                scroll=int(current%episodes_per_page)*66;
            }
        }
        else if(old_job==Job::section){
            const auto data=root.get("data");
            const auto parent_id=data.get("root").get("rpid");
            if(data.is_null())report_api_error("站点返回的列表不完整，请重试");
            else if(page==Page::home){home_data.parse(root,home_section,section_context,home_page);popular=home_data.videos;captions.reset();}
            else if(const auto* parent=thread_parent();parent && parent_id && parent_id.number()!=parent->id){
                report_api_error("回复不属于当前评论，请重试");
            }else{
                section_data.parse(root,section,section_context,section_page);
                if(section==Section::comments&&!account.logged_in()){
                    const auto p=data.get("page");
                    const auto size=p.get("size").number();
                    const auto count=p.get("count").number();
                    const bool empty_window=!p.get("num").number(1)&&!size&&section_data.entries.empty();
                    if(empty_window || (size && count>size && section_data.entries.size()<size)){
                        section_data.more=false;
                        section_data.login_limited=true;
                    }
                }
            }
        }
        else if(old_job==Job::popular){
            auto videos=parse_list(root,false);
            if(!videos.empty()||popular_page!=1){popular=std::move(videos);captions.reset();}
            if(popular_page==1&&!popular.empty()){
                Library first_page;
                for(size_t i=std::min<size_t>(popular.size(),Library::capacity);i>0;--i)first_page.put(popular[i-1]);
                auto bytes=first_page.encode();
                if(bytes!=saved_popular)pending_popular=std::move(bytes);
                else pending_popular.clear();
            }
        }
        else if(old_job==Job::search)results=parse_list(root,true);
        else if(old_job==Job::view){if(!apply_view_data(root))std::snprintf(error,sizeof(error),"视频信息不完整，请重试");}
        api.release_body();dirty=true;
    }
    bool& save_dirty(SaveKind kind) {
        switch(kind){
        case history_save:return history_dirty;
        case saved_save:return saved_dirty;
        case search_save:return searches_dirty;
        default:return account_dirty;
        }
    }
    void save_changed(SaveKind kind) {
        save_dirty(kind)=true;
        if(save_retries[kind].blocked){
            save_retries[kind]={};
            if(kind==history_save)history_save_failed=false;
        }
    }
    void save_failed(SaveKind kind,int32_t status) {
        save_dirty(kind)=true;
        auto& retry=save_retries[kind];
        if(!retry.retried&&(status==PXA_STATUS_BUSY||status==PXA_STATUS_WOULD_BLOCK||
            status==PXA_STATUS_TIMED_OUT||status==PXA_STATUS_IO_ERROR||status==PXA_STATUS_UNAVAILABLE||
            status==PXA_STATUS_RESOURCE_LIMIT)){
            retry.retried=true;
            retry.until=now+800;
            return;
        }
        retry.blocked=true;
        if(kind==history_save)history_save_failed=true;
        notice(kind==account_save?"登录状态保存失败":kind==search_save?"搜索记录保存失败":"本地记录保存失败");
    }
    bool save_ready(SaveKind kind) {
        const auto& retry=save_retries[kind];
        return save_dirty(kind)&&!retry.blocked&&now>=retry.until;
    }
    void submit_save(SaveKind kind,std::string_view key,std::span<const uint8_t> bytes) {
        save_kind=kind;save_token=++sequence;
        const int32_t status=pxa_storage_request_set(packet,sizeof(packet),save_token,key.data(),key.size(),bytes.data(),bytes.size());
        if(status){
            save_token=0;
            if(kind!=popular_cache_save)save_failed(kind,status);
        }else if(kind!=popular_cache_save)save_dirty(kind)=false;
    }
    void save_pump() {
        if(save_token)return;
        if(account_loaded&&save_ready(account_save))submit_save(account_save,"billy.account.v1",account.encode());
        else if(searches_loaded&&save_ready(search_save))submit_save(search_save,"bili.search.v1",searches.encode());
        else if(history_loaded&&save_ready(history_save))submit_save(history_save,"bili.history.v1",history.encode());
        else if(saved_loaded&&save_ready(saved_save))submit_save(saved_save,"bili.saved.v1",saved.encode());
        else if(!pending_popular.empty()&&!popular_get){
            submit_save(popular_cache_save,popular_key,pending_popular);
            if(save_token)saved_popular=std::move(pending_popular);
            pending_popular.clear();
        }
    }
    template<class Row>
    static unsigned wrap_rows(const char *text,int width,unsigned limit,Row emit) {
        const auto *p=reinterpret_cast<const unsigned char*>(text);
        unsigned count=0;
        while(*p&&count<limit){
            const auto *start=p;
            int used=0;
            while(*p){
                const int extent=*p<0x80?7:14;
                if(p!=start&&used+extent>width)break;
                unsigned n=*p<0x80?1:(*p&0xe0)==0xc0?2:(*p&0xf0)==0xe0?3:4;
                for(unsigned i=1;i<n;++i)if(!p[i]||(p[i]&0xc0)!=0x80){n=1;break;}
                p+=n;used+=extent;
            }
            const bool clipped=++count==limit&&*p;
            const auto *end=p;
            if(clipped)while(end>start&&used+14>width){
                do {--end;} while(end>start&&(*end&0xc0)==0x80);
                used-=*end<0x80?7:14;
            }
            emit(std::string_view(reinterpret_cast<const char*>(start),end-start),clipped);
        }
        return count;
    }
    static int text_height(const char *value,int width,unsigned count) {
        return 19*int(wrap_rows(value,width,count,[](std::string_view,bool){}));
    }
    static int measure_body(Entry& entry,int width) {
        entry.line_count=0;
        entry.ellipsis=false;
        wrap_rows(entry.body,width,entry.lines.size(),[&](std::string_view row,bool clipped){
            const size_t start=row.data()-entry.body;
            entry.lines[entry.line_count++]={uint16_t(start),uint16_t(start+row.size())};
            entry.ellipsis=clipped;
        });
        return entry.line_count*19;
    }
    static void draw_body(media::Canvas& c,const Entry& entry,int y,int w,int top,int bottom){
        const int first=std::max(0,(top-y)/19);
        for(int i=first;i<entry.line_count && y+i*19<bottom;++i){
            const auto line=entry.lines[i];
            std::string_view row(entry.body+line.start,line.end-line.start);
            if(entry.ellipsis && i+1==entry.line_count){
                char last[sizeof(entry.body)+3];
                std::memcpy(last,row.data(),row.size());
                std::memcpy(last+row.size(),"…",3);
                ui::label(c,24,y+i*19,w-48,19,{last,row.size()+3},ink);
            }else ui::label(c,24,y+i*19,w-48,19,row,ink);
        }
    }
    static int text(media::Canvas& c,int x,int y,int width,const char *value,unsigned count=2,uint32_t color=ink,
                    unsigned align=0,int line_height=19,int clip_top=INT32_MIN,int clip_bottom=INT32_MAX) {
        return line_height*int(wrap_rows(value,width,count,[&](std::string_view row,bool clipped){
            if(y>=clip_bottom||y+line_height<=clip_top){y+=line_height;return;}
            if(clipped){
                char truncated[sizeof(Entry::body)+3];
                std::memcpy(truncated,row.data(),row.size());
                std::memcpy(truncated+row.size(),"…",3);
                ui::label(c,x,y,width,line_height,{truncated,row.size()+3},color,align);
            }else ui::label(c,x,y,width,line_height,row,color,align);
            y+=line_height;
        }));
    }
    static void count_text(uint32_t count,char *out,size_t size) {
        if(count>=100000000)std::snprintf(out,size,"%.1f亿",double(count)/100000000);
        else if(count>=10000)std::snprintf(out,size,"%.1f万",double(count)/10000);else std::snprintf(out,size,"%u",count);
    }
    void set_scroll(int next) {
        next=std::clamp(next,0,max_scroll);
        if(next!=scroll){scroll=next;scroll_changed=true;if(!reading_comments())update_cover_targets=true;}
    }
    void track_drag(uint64_t stamp) {
        if(stamp<=drag_stamp)return;
        const auto elapsed=stamp-drag_stamp;
        if(elapsed<10000)return;
        // A slow presenter can coalesce several MOVE samples. A substantial
        // displacement over such a gap still measures velocity; resting on
        // the same point before release must never launch a new fling.
        if(elapsed>180000)drag_speed=0;
        else {
            const int speed=std::clamp(int(int64_t(scroll-drag_scroll)*1000000/int64_t(elapsed)),-1800,1800);
            drag_speed=drag_speed*speed>0?(drag_speed+2*speed)/3:speed;
        }
        drag_scroll=scroll;drag_stamp=stamp;
    }
    void coast() {
        if(!fling_ms)return;
        const int t=int(std::min<uint64_t>(now-fling_start,fling_ms));
        // Evaluate the whole curve from its origin. Dropped ticks must not
        // extend a fling or accumulate rounding errors near rest.
        set_scroll(fling_origin+fling_distance*t*(2*fling_ms-t)/(fling_ms*fling_ms));
        if(t==fling_ms||!scroll||scroll==max_scroll){
            fling_ms=0;settle_scroll();
        }
    }
    bool scroll_busy() const {
        return fling_ms||(pointer_down&&scroll_pointer)||now<scroll_quiet_until;
    }
    uint32_t resume_seconds() const {
        const auto* record=history.find(selected.bvid);
        if(!record || (record->video.cid && record->video.cid!=selected.cid))return 0;
        const auto seconds=record->position;
        return seconds>5 && seconds<selected.duration && selected.duration-seconds>5 ? seconds : 0;
    }
    void picture(media::Canvas& c,int x,int y,int w,int h,uint64_t image,int top,int bottom) {
        c.image(x,y,w,h,image);
        if(image!=ready_picture)return;
        const int right=std::min(c.w,x+w),end=std::min(bottom,y+h);
        x=std::max(0,x);y=std::max(top,y);
        if(x>=right||y>=end)return;
        pxa_canvas_dirty_rect_t rect{x+c.viewport.content.x,y+c.viewport.content.y,right-x,end-y};
        if(!merged_damage&&damage_count<picture_damage.size()){
            picture_damage[damage_count++]=rect;
            return;
        }
        // An author can appear in many visible cards. The Canvas accepts four regions.
        for(unsigned i=0;i<damage_count;++i){
            const auto& other=picture_damage[i];
            const int far_x=std::max(rect.x+rect.width,other.x+other.width);
            const int far_y=std::max(rect.y+rect.height,other.y+other.height);
            rect.x=std::min(rect.x,other.x);rect.y=std::min(rect.y,other.y);
            rect.width=far_x-rect.x;rect.height=far_y-rect.y;
        }
        merged_damage=true;damage_count=1;picture_damage[0]=rect;
    }
    void avatar(media::Canvas& c,const char *url,int x,int y,int size,int top,int bottom) {
        if(y>=bottom||y+size<=top)return;
        const auto image=covers.want(url,PictureSize::avatar,!scroll_busy());
        if(image)picture(c,x,y,size,size,image,top,bottom);
        else ui::icon(c,"person",x+size/2,y+size/2,ink,size);
    }
    void author(media::Canvas& c,const Video& v,int x,int y,int w,int size,int top,int bottom,uint32_t color) {
        const int height=std::max(size,20);
        if(!*v.author||y>=bottom||y+height<=top)return;
        avatar(c,v.avatar,x,y+(height-size)/2,size,top,bottom);
        text(c,x+size+5,y,w-size-5,v.author,1,color,0,height);
    }
    static PictureSize cover_size(const media::Canvas& c,int w,int h) {
        return uint64_t(w)*c.density<=160u*65536u&&uint64_t(h)*c.density<=90u*65536u
            ?PictureSize::small:PictureSize::regular;
    }
    bool persist_cover(PictureSize size) const {
        // Keep the startup page on disk. On the compact grid, opening and
        // writing a cache slot for each later page can block the next drag.
        // The 16 image handles still cover a complete 12-item page.
        return size!=PictureSize::compact_card||!permission||
            (home_section==Section::dynamic?home_page:popular_page)==1;
    }
    void cover(media::Canvas& c,const Video& v,int x,int y,int w,int h,PictureSize size,int top,int bottom,bool home=false) {
        if(y>=bottom||y+h<=top)return;
        const auto image=covers.want(v.pic,size,!scroll_busy(),!home||persist_cover(size));
        if(image)picture(c,x,y,w,h,image,top,bottom);
        else {
            c.rect(x,y,w,h,ui::colors.fill,home?0:6);
            if(!home)ui::icon(c,"play",x+w/2,y+h/2,muted,24);
        }
        if(home&&compact_home(c))return;
        const int by=y+h-28;
        if(by>=bottom||by+24<=top)return;
        char time[32];duration_text(v.duration,time,sizeof(time));
        // The box must exceed the font's line height for Host middle alignment.
        int badge_w=std::min(w-8,std::max(48,int(std::strlen(time))*8+12));
        int bx=x+w-badge_w-4;
        c.rect(bx,by,badge_w,24,0x24292f,4);ui::label(c,bx+4,by,badge_w-8,24,time,0xffffff,1);
    }
    void cover(media::Canvas& c,const Video& v,int x,int y,int w,int h) {
        const auto [top,bottom]=scroll_bounds(c);
        cover(c,v,x,y,w,h,cover_size(c,w,h),top,bottom);
    }
    void nav(media::Canvas& c) {
        if(compact_home(c)){
            const int height=40+home_inset(c),y=c.h-height,center=y+height/2;
            c.rect(0,y,c.w,height,ui::colors.surface);
            for(unsigned i=0;i<2;++i){
                const int x=c.w*int(i*2+1)/4;
                const auto color=i?muted:pink;
                ui::icon(c,i?"person":"home",x-20,center,color,20);
                ui::label(c,x-5,y,40,height,i?"我的":"首页",color,1);
                c.hit(i?102:101,int(i)*c.w/2,y,c.w/2,height);
            }
            return;
        }
        int top=c.h-55;c.rect(0,top,c.w,55,ui::colors.surface);c.line(0,top,c.w,top,ui::colors.border,1);
        for(unsigned i=0;i<2;++i){int x=c.w*int(i*2+1)/4;bool on=i==0?page!=Page::library:page==Page::library;
            if(on)c.rect(x-27,top+5,54,25,ui::colors.selection,12);
            ui::icon(c,i?"person":"home",x,top+17,on?pink:muted,22);ui::label(c,x-48,top+31,96,22,i?"我的":"首页",on?pink:muted,1);
            c.hit(i?102:101,int(i)*c.w/2,top,c.w/2,55);}
    }
    // The Host converts both edges independently, truncating toward zero.
    // Choose the far edge in pixels, even if the top is scrolled offscreen.
    static int native_span(int origin,int pixels,uint32_t density) {
        const int64_t end=int64_t(origin)*density/65536+pixels;
        return int((end*65536+(end>0 ? density-1 : 0))/density)-origin;
    }
    void cards(media::Canvas& c,const std::vector<Video>& videos,int top,int bottom,unsigned base) {
        const bool home=page==Page::home;
        const bool small=compact_home(c),compact=c.w>=500&&c.h<380;
        const int columns=c.w>=520?3:c.w>=280?2:1;
        // On 320 px panels leave room for a gutter and fetch the exact
        // rendered dimensions. Fractional DPI otherwise resamples both covers
        // on almost every scroll frame, even with warm image handles.
        const int panel_width=int((int64_t(c.w)*c.density+32768)/65536);
        const bool native=small && columns==2 && panel_width>=319 && panel_width<=320 &&
            int64_t(c.w-2*card_margin-6)*c.density>=288*65536;
        const int nominal_width=native?int(144*65536/c.density):(c.w-2*card_margin-10*(columns-1))/columns;
        const int nominal_height=native?int(80*65536/c.density):nominal_width*9/16;
        const int gap=native?c.w-2*card_margin-2*nominal_width:10;
        const int row_h=nominal_height+(small?70:compact?61:80),card_h=row_h-10;
        const auto size=native?PictureSize::compact_card:cover_size(c,nominal_width,nominal_height);
        if(home)home_cover_size=size;
        if(home){
            const int width=small&&columns==2?nominal_width:0;
            const unsigned pixels=(12ull*c.density+32768)/65536;
            if(width!=captions.width||pixels!=captions.pixels){
                captions.reset();captions.width=width;captions.pixels=pixels;
            }
        }
        max_scroll=std::max(0,int((videos.size()+columns-1)/columns)*row_h-(bottom-top));scroll=std::clamp(scroll,0,max_scroll);
        c.clip(0,top,c.w,bottom-top);
        const unsigned first=unsigned(scroll/row_h)*columns;
        for(unsigned i=first;i<videos.size();++i){
            const int x=card_margin+int(i%columns)*(nominal_width+gap),y=top+int(i/columns)*row_h-scroll;
            const int width=native?native_span(x+c.viewport.content.x,144,c.density):nominal_width;
            const int image_h=native?native_span(y+c.viewport.content.y,80,c.density):nominal_height;
            if(y>=bottom)break;
            if(y+card_h<=top)continue;
            if(!home)c.rect(x,y,width,card_h,ui::colors.surface,6);
            if(y+image_h>top){
                cover(c,videos[i],x,y,width,image_h,size,top,bottom,home);
                if(home){
                    auto& [begin,end]=visible_home_covers;
                    if(begin==end)begin=i;
                    end=i+1;
                }
            }
            // Compact cards share the canvas background. The regular grid
            // only fills the footer, since the cover is opaque.
            if(home&&!small&&y+image_h<bottom)c.rect(x,y+image_h,width,card_h-image_h,ui::colors.surface);
            const int title_y=y+image_h+(small?2:7),author_y=y+image_h+(small?40:compact?27:46);
            if(title_y<bottom&&author_y>top)text(c,x+5,title_y,width-10,videos[i].title,compact&&!small?1:2,ink,0,19,top,bottom);
            if(small){
                if(author_y<bottom&&author_y+20>top){
                    char time[32];duration_text(videos[i].duration,time,sizeof(time));
                    const int tw=int(std::strlen(time))*8+4;
                    text(c,x+5,author_y,width-12-tw,videos[i].author,1,muted,0,20);
                    ui::label(c,x+width-tw-4,author_y,tw,20,time,muted,2);
                }
            }else if(home){
                if(author_y<bottom&&author_y+20>top)text(c,x+5,author_y,width-10,videos[i].author,1,muted,0,20);
            }else author(c,videos[i],x+5,author_y,width-10,16,top,bottom,muted);
            c.hit(base+i,x,std::max(top,y),width,std::min(bottom,y+card_h)-std::max(top,y));}
        c.unclip();
    }
public:
    bool reading_comments() const {return page==Page::section && comment_list(section);}
    Page page=Page::home;
    Video selected{};
    char query[192]{};
    unsigned quality=16;
    uint32_t max_pixels=0;
    bool dirty=true,scroll_changed=false,want_network=true,in_player=false,play_request=false,input_changed=false;
    uint64_t resume_us=0;
    int scroll=0;
    void start() {
        account_get=++sequence;
        if(pxa_storage_request_get(account_get,"billy.account.v1",16))account_get=0;
        popular_get=++sequence;
        if(pxa_storage_request_get(popular_get,popular_key.data(),popular_key.size()))popular_get=0;
        read_history();
        saved_get=++sequence;
        if(pxa_storage_request_get(saved_get,"bili.saved.v1",13)){saved_get=0;saved_loading=false;}
    }
    void notice(const char *message){std::snprintf(info,sizeof(info),"%s",message);info_until=now+3500;dirty=true;}
    void permission_result(bool granted){if(!granted){want_network=false;std::snprintf(error,sizeof(error),"需要网络权限才能浏览视频");dirty=true;}}
    bool event(const pxa_event_t& e) {
        if(captions.pending&&e.token==captions.pending&&e.service==PXA_FONT_SERVICE&&e.opcode==PXA_FONT_GLYPH){
            captions.pending=0;
            return true;
        }
        if(covers.event(e))return true;
        if(popular_get&&e.service==PXA_STORAGE_SERVICE&&e.opcode==PXA_STORAGE_GET&&e.token==popular_get){
            pxa_storage_get_result_t result{};Library cached;
            const bool valid=pxa_storage_parse_get(&e,popular_get,&result)&&!result.status&&
                cached.decode(result.value.data,result.value.size);
            popular_get=0;
            if(valid){
                saved_popular.assign(result.value.data,result.value.data+result.value.size);
                if(page==Page::home&&home_section==Section::popular&&popular_page==1&&popular.empty()){
                    captions.reset();
                    for(const auto& record:cached.records)popular.push_back(record.video);
                    if(!popular.empty()){if(*error){notice(error);error[0]=0;}dirty=true;}
                }
            }
            return true;
        }
        if(account_get && e.service==PXA_STORAGE_SERVICE && e.opcode==PXA_STORAGE_GET && e.token==account_get){pxa_storage_get_result_t r{};
            account_loaded=pxa_storage_parse_get(&e,account_get,&r)&&(r.status==PXA_STATUS_NOT_FOUND||(!r.status&&account.decode(r.value.data,r.value.size)));account_get=0;
            if(page==Page::library || (page==Page::home && home_section==Section::dynamic) ||
               (page==Page::section && needs_account(section)))dirty=true;
            if(!account_loaded)notice("登录状态读取失败，原数据已保留");return true;}
        if(api.token && e.service==PXA_NET_SERVICE && e.opcode==PXA_HTTP_OPEN && e.token==api.token)return api.event(e);
        if(search_get && e.service==PXA_STORAGE_SERVICE && e.opcode==PXA_STORAGE_GET && e.token==search_get){
            pxa_storage_get_result_t r{};bool ok=pxa_storage_parse_get(&e,search_get,&r);
            searches_loaded=ok&&(r.status==PXA_STATUS_NOT_FOUND||(!r.status&&searches.decode(r.value.data,r.value.size)));search_get=0;
            if(page==Page::search)dirty=true;return true;}
        if(e.token && e.service==PXA_STORAGE_SERVICE && e.opcode==PXA_STORAGE_GET && (e.token==history_get||e.token==saved_get)) {
            bool h=e.token==history_get;pxa_storage_get_result_t result{};
            bool valid=pxa_storage_parse_get(&e,e.token,&result);
            Library restored;
            bool loaded=valid && (result.status==PXA_STATUS_NOT_FOUND ||
                (!result.status && restored.decode(result.value.data,result.value.size)));
            if(loaded){
                auto& library=h?history:saved;
                if(h&&history_dirty)
                    for(auto it=history.records.rbegin();it!=history.records.rend();++it)
                        restored.put(it->video,it->position);
                library=std::move(restored);
            }
            if(h){history_loaded=loaded;history_loading=false;history_get=0;}else{saved_loaded=loaded;saved_loading=false;saved_get=0;}
            if(h&&!loaded&&valid&&history_read_attempts<3&&
               (Http::temporary(result.status)||result.status==PXA_STATUS_UNAVAILABLE||
                result.status==PXA_STATUS_IO_ERROR||result.status==PXA_STATUS_TIMED_OUT)){
                history_loading=true;history_retry_at=now+700;return true;
            }
            if(h&&!loaded&&history_dirty)history_save_failed=true;
            if(!loaded)notice("本地记录读取失败，已保留原数据");
            if(page==Page::library || page==Page::detail)dirty=true;return true;
        }
        if(save_token && e.service==PXA_STORAGE_SERVICE && e.token==save_token) {
            int32_t status;
            if(!pxa_storage_parse_status(&e,save_token,PXA_STORAGE_SET,&status))status=PXA_STATUS_PROTOCOL_ERROR;
            if(save_kind==popular_cache_save){if(status)saved_popular.clear();}
            else if(status)save_failed(save_kind,status);
            else{
                save_retries[save_kind]={};
                if(save_kind==history_save)history_save_failed=false;
            }
            save_token=0;return true;
        }
        return false;
    }
    void warm_caption() {
        auto& q=captions;
        if(in_player||page!=Page::home||pointer_down||scroll_busy()||request_pending()||
           !q.width||q.pixels<8||q.pixels>48||q.unsupported||q.pending||popular.empty())return;
        if(q.next==q.count){
            if(q.card>=popular.size()||q.count==q.glyphs.size())return;
            const auto& v=popular[q.card++];
            const auto collect=[&](std::string_view row,bool){q.append(row);};
            wrap_rows(v.title,q.width-10,2,collect);
            char time[32];duration_text(v.duration,time,sizeof(time));
            wrap_rows(v.author,q.width-16-int(std::strlen(time))*8,1,collect);
            if(q.next==q.count)return;
        }
        // One request per idle tick, at most one in flight. Failure only
        // skips the hint and never prevents the normal Canvas text draw.
        const auto token=++sequence;
        const int status=pxa_font_request_glyph(token,q.glyphs[q.next++],q.pixels);
        if(!status)q.pending=token;
        else if(status==PXA_STATUS_UNSUPPORTED||status==PXA_STATUS_DENIED)q.unsupported=true;
    }
    void pump(uint64_t time,uint64_t network,bool foreground) {
        now=time;permission=network;
        if(foreground&&!in_player)coast();
        if(scroll_busy()&&!in_player){api.pump(now,1);return;}
        if(history_retry_at&&now>=history_retry_at)read_history();
        save_pump();
        if(!foreground || in_player)return;
        // The ESP Host accepts four pending KV operations per activation.
        if(!searches_requested&&!account_get&&!popular_get&&!history_get&&!saved_get){
            searches_requested=true;search_get=++sequence;
            if(pxa_storage_request_get(search_get,"bili.search.v1",14))search_get=0;
        }
        if(network&&account_get==0&&(!initial_fetch||deferred_fetch)){
            initial_fetch=true;deferred_fetch=false;
            if(page==Page::detail)open(selected,true);else fetch_list();
        }
        if(retry_at&&now>=retry_at){retry_at=0;if(!submit_api()&&!api.done)api.fail();}
        api.pump(now,job==Job::season?2:8);
        if(job==Job::season&&api.active&&api.used>=season_probe_at){
            season_probe_at=api.used+64*1024;
            if(season_episodes({api.data(),api.used}))api.finish();
        }
        if(api.done){api.done=false;complete();}
        if(page==Page::login&&login.valid){if(now>=login.expires){login.valid=false;std::snprintf(error,sizeof(error),"二维码已过期，请刷新");dirty=true;}
            else if(!api.active&&now>=login.next_poll){char url[180];std::snprintf(url,sizeof(url),"https://passport.bilibili.com/x/passport-login/web/qrcode/poll?qrcode_key=%s",login.key);login.next_poll=now+2500;get(url,Job::poll);}}
        if(update_cover_targets){
            update_cover_targets=false;
            if(page==Page::home){
                // The last scroll frame already collected the visible cover indices.
                if(!scroll_changed&&!dirty){
                    covers.begin();
                    const auto [first,last]=visible_home_covers;
                    for(size_t i=first;i<std::min(last,popular.size());++i)
                        covers.want(popular[i].pic,home_cover_size,true,persist_cover(home_cover_size));
                }
            }else refresh_picture_targets=true;
        }else if(const auto picture=covers.pump(now,network,page!=Page::login,now>=cover_network_at&&!request_pending()))ready_picture=picture;
        if(info_until && now>info_until){info_until=0;dirty=true;}
    }
    void suspend(){if(request_pending())deferred_fetch=true;cancel_api();covers.stop();save_pump();cancel_pointer();dirty=true;}
    bool busy() const{return request_pending();}
    bool search_input() const{return !in_player && page==Page::search;}
    void open(const Video& video,bool refresh=false) {
        if(page!=Page::detail&&!push_page())return;
        if(std::strcmp(selected.bvid,video.bvid))parts.clear();
        selected=video;page=Page::detail;scroll=0;dirty=true;
        if(!refresh&&now<view_cache.expires&&!std::strcmp(view_cache.video.bvid,selected.bvid)){
            cancel_api();error[0]=0;
            parts=view_cache.parts;set_view(view_cache.video);return;
        }
        char url[160];std::snprintf(url,sizeof(url),"https://api.bilibili.com/x/web-interface/view?bvid=%s",selected.bvid);get(url,Job::view);
    }
    void set_view(const Video& video){
        const auto wanted=selected.cid?selected.cid:video.cid;
        const auto avatar=std::to_array(selected.avatar);
        selected=video;
        if(!*selected.avatar)std::memcpy(selected.avatar,avatar.data(),avatar.size());
        for(const auto& part:parts)if(part.cid==wanted&&!std::strcmp(part.bvid,video.bvid)){
            selected.cid=part.cid;selected.duration=part.duration;
            if(parts.size()>1&&!video.ep_id)std::snprintf(selected.title,sizeof(selected.title),"%s",part.title);
            break;
        }
    }
    bool apply_view_data(media::json::Value root){
        Video video;if(!parse_video(root.get("data"),video))return false;
        if(!*video.avatar&&!std::strcmp(video.bvid,selected.bvid))
            std::memcpy(video.avatar,selected.avatar,sizeof(video.avatar));
        apply_access(video,root.get("data"));
        if(selected.ep_id&&!std::strcmp(selected.bvid,video.bvid)&&!video.ep_id)video.ep_id=selected.ep_id;
        parts=video_parts(root.get("data"),video);set_view(video);
        if(parts.size()<=16)view_cache={video,parts,now+120000};
        return true;
    }
    void apply_view(media::json::Value root){apply_view_data(root);}
    bool logged_in() const{return account.logged_in();}
    std::string cookie() const{return account.cookie();}
    void record(uint64_t position_us,bool finished=false) {
        if(!video_id(selected.bvid))return;
        uint32_t seconds=finished?selected.duration:uint32_t(std::min<uint64_t>(UINT32_MAX,position_us/1000000));
        history.put(selected,seconds);save_changed(history_save);
        if(!history_loading&&!history_loaded){
            history_save_failed=true;
            notice("本地记录保存失败，原数据已保留");
        }
    }
    void begin_player(){reset_controller_focus();in_player=true;cancel_api();covers.stop();api.release_body();dirty=true;}
    void leave_player(){reset_controller_focus();in_player=false;play_request=false;page=Page::detail;dirty=true;
        if(history_save_failed&&!history_loading&&!history_loaded)notice("未能读取旧记录，暂存本次进度");}
    bool back() {
        cancel_pointer();reset_controller_focus();
        logout_confirm=false;cancel_api();if(page==Page::login)login={};
        if(!trail.empty()){auto state=std::move(trail.back());trail.pop_back();page=state.page;scroll=state.scroll;selected=state.selected;section_context=state.context;
            section=state.section;section_page=state.number;folder_id=state.folder;cursors=std::move(state.cursors);std::snprintf(error,sizeof(error),"%s",state.error.c_str());
            comment_sort=state.sort;folder_title=std::move(state.folder_title);author_signature_refreshed=false;
            if(page==Page::section){section_data=std::move(state.data);if(state.reload)fetch_section();}
            if(page==Page::detail)parts=std::move(state.parts);dirty=true;return true;}
        if(page!=Page::home){page=Page::home;section=home_section;scroll=0;error[0]=0;dirty=true;return true;}return false;
    }
    void click(unsigned id) {
        if(in_player)return;
        cancel_pointer();
        if(id>=120&&id<=122){home_section=id==120?Section::popular:id==121?Section::recommend:Section::dynamic;section=home_section;popular.clear();home_data.clear();popular_page=home_page=1;home_cursors={std::string{}};scroll=0;fetch_list();dirty=true;}
        else if(id==130){if(page!=Page::login&&!push_page())return;cancel_api();page=Page::login;scroll=0;login_start();dirty=true;}
        else if(id==131){if(!logout_confirm){logout_confirm=true;dirty=true;}else{clear_account();account_loaded=dirty=true;notice("已退出登录");}}
        else if(id>=132&&id<=136){const Section types[]={Section::cloud_history,Section::folders,Section::watch_later,Section::followings,Section::dynamic};enter_section(types[id-132]);}
        else if(id>=140&&id<=143){if(request_pending()&&job==Job::view){notice("正在读取视频信息…");return;}
            if((id==141&&!selected.aid)||(id==142&&!selected.mid)){notice("请先刷新视频详情");return;}const Section types[]={Section::parts,Section::comments,Section::author,Section::related};enter_section(types[id-140]);}
        else if(id==144&&page==Page::section&&section==Section::comments){
            comment_sort=comment_sort==CommentSort::hot?CommentSort::latest:CommentSort::hot;
            section_page=1;scroll=0;section_data.clear();fetch_section();dirty=true;
        }
        else if(id==145&&page==Page::section&&section==Section::author_folders)back();
        else if(id==146&&page==Page::section&&section==Section::author){
            if(!push_page())return;
            section=Section::author_folders;section_page=1;scroll=0;section_data.clear();
            fetch_section();dirty=true;
        }
        else if(id>=400&&id<528&&id-400<section_data.videos.size()){
            auto v=section_data.videos[id-400];
            if(section==Section::parts&&v.chapter){
                if(!back()||page!=Page::detail||selected.cid!=v.cid||std::strcmp(selected.bvid,v.bvid))return;
                resume_us=uint64_t(v.start_sec)*1000000;
                play_request=true;if(!permission)want_network=true;
            }else open(v);
        }
        else if(id>=600&&id<700&&id-600<section_data.entries.size()){
            if(page==Page::section&&section==Section::comments){
                if(request_pending()||!section_data.entries[id-600].opens_thread()||!push_page())return;
                thread_index=id-600;
                section=Section::replies;section_page=1;scroll=0;section_data.clear();
                fetch_section();dirty=true;return;
            }
            if(page!=Page::section||request_pending())return;
            const auto& entry=section_data.entries[id-600];
            if(folder_list(section)){
                const auto id=entry.id;
                std::string title=entry.title;
                if(!push_page())return;
                folder_title=std::move(title);folder_id=id;
                section=section==Section::author_folders?Section::author_favorites:Section::favorites;
                section_page=1;section_data.clear();scroll=0;fetch_section();dirty=true;
            }else if(section==Section::followings){
                Video uploader{};uploader.mid=entry.id;
                std::snprintf(uploader.author,sizeof(uploader.author),"%s",entry.title);
                std::memcpy(uploader.avatar,entry.avatar,sizeof(entry.avatar));
                if(!push_page())return;
                section_context=uploader;section=Section::author;author_signature_refreshed=false;
                section_page=1;section_data.clear();scroll=0;fetch_section();dirty=true;
            }}
        else if(id==100){trail.clear();cancel_api();page=Page::search;scroll=0;error[0]=0;dirty=true;}
        else if(id==101){trail.clear();cancel_api();page=Page::home;section=home_section;scroll=0;error[0]=0;if(popular.empty())fetch_list();dirty=true;}
        else if(id==102){trail.clear();cancel_api();page=Page::library;scroll=0;error[0]=0;dirty=true;
            if(account.logged_in()&&!*account.name)load_nav();}
        else if(id==103)back();
        else if(id==104){if(!permission)want_network=true;else if(page==Page::detail)open(selected,true);
            else{author_signature_refreshed=false;fetch_list();}}
        else if(id==105||id==106){bool cursor=section==Section::dynamic||section==Section::cloud_history;
            if(page==Page::home&&home_section==Section::dynamic){
                if(id==106){if(!home_data.more||home_cursors.size()>=64){notice("没有更多动态，请刷新后重试");return;}home_cursors.push_back(home_data.next);++home_page;}
                else if(home_page>1){--home_page;home_cursors.pop_back();}}
            else if(page==Page::section){
                if(request_pending())return;
                if(id==106){if(!section_data.more){notice("已经是最后一页");return;}if(cursor){if(cursors.size()>=64){notice("请刷新后继续浏览");return;}cursors.push_back(section_data.next);}++section_page;}
                else {if(section_page<=1)return;--section_page;if(cursor&&cursors.size()>1)cursors.pop_back();}}
            else {auto& p=page==Page::search?search_page:popular_page;if(id==106)++p;else if(p>1)--p;}
            if(page==Page::section){
                if(section==Section::parts&&!section_data.episodes.empty()){show_episodes();return;}
                section_data.clear();author_signature_refreshed=false;
            }
            scroll=0;fetch_list();}
        else if(id==107||id==108){library_saved=id==108;scroll=0;dirty=true;}
        else if(id==109){
            if(saved_loading)notice("正在读取稍后再看…");
            else if(!saved_loaded)notice("本地记录保存失败，原数据已保留");
            else {if(saved.erase(selected.bvid))notice("已从稍后再看移除");else{saved.put(selected);notice("已加入稍后再看");}
                save_changed(saved_save);dirty=true;}}
        else if(id==110 || id==111){play_request=true;
            resume_us=id==110?uint64_t(resume_seconds())*1000000:0;
            if(!permission)want_network=true;}
        else if(id>=112 && id<=114){quality=id==112?16:id==113?32:64;dirty=true;}
        else if(id==115){search_page=1;scroll=0;fetch_list();}
        else if(id==170){searches.terms.clear();save_changed(search_save);dirty=true;}
        else if(id>=180&&id<188&&id-180<searches.terms.size()){
            std::snprintf(query,sizeof(query),"%s",searches.terms[id-180].c_str());input_changed=true;search_page=1;scroll=0;fetch_list();}

        else if(id>=200 && id<224){const auto& videos=page==Page::search?results:popular;if(id-200<videos.size())open(videos[id-200]);}
        else if(id>=300 && id<306){const auto& list=library_saved?saved:history;if(id-300<list.records.size())open(list.records[id-300].video);}
    }
    void reset_controller_focus() {
        controller_focus=0;
        focus_scroll_direction=0;
    }
    void leave_controller() {
        if (controller_active) dirty=true;
        controller_active=false;
        reset_controller_focus();
    }
    unsigned focused_action(const media::Canvas& c) const {
        if (visible_hit(c,controller_focus)) return controller_focus;
        if (page==Page::detail && visible_hit(c,110)) return 110;
        if (page==Page::search && visible_hit(c,30)) return 30;
        const auto [top,bottom]=scroll_bounds(c);
        for (unsigned i=0;i<c.count;++i)
            if (c.hits[i].h>0 && in_scroll_region(c.hits[i],top,bottom)) return c.hits[i].id;
        for (unsigned i=0;i<c.count;++i)
            if (c.hits[i].h>0) return c.hits[i].id;
        return 0;
    }
    void controller_click(unsigned id) {
        controller_active=true;
        const auto old_page=page;
        const auto old_section=section;
        click(id);
        if (old_page!=page || old_section!=section || id==105 || id==106)
            reset_controller_focus();
        else controller_focus=id;
        dirty=true;
    }
    void move_controller(const media::Canvas& c,int dx,int dy) {
        if (pointer_down) return;
        fling_ms=0;
        controller_active=true;
        dirty=true;
        const auto* current=visible_hit(c,controller_focus);
        if (!current) { controller_focus=focused_action(c);return; }
        const auto [top,bottom]=scroll_bounds(c);
        const bool in_body=in_scroll_region(*current,top,bottom);
        if (in_body) {
            if (const auto* next=directional_hit(c,*current,dx,dy,top,bottom,true)) {
                controller_focus=next->id;
                return;
            }
            if (dx) return;
        }
        const auto* next=directional_hit(c,*current,dx,dy,top,bottom,false);
        if (dy && (in_body || !next || !in_scroll_region(*next,top,bottom))) {
            const int offset=std::clamp(scroll+dy*std::max(24,(bottom-top)/2),0,max_scroll);
            if (offset!=scroll) {
                if (in_body) {
                    focus_before_scroll=*current;
                    focus_before_scroll.y-=offset-scroll;
                    focus_scroll_direction=dy;
                }
                scroll=offset;
                update_cover_targets=true;
                return;
            }
        }
        if (next) controller_focus=next->id;
    }
    void render_controller_focus(media::Canvas& c) {
        if (!controller_active || in_player) return;
        if (focus_scroll_direction) {
            const auto [top,bottom]=scroll_bounds(c);
            if (const auto* next=directional_hit(c,focus_before_scroll,0,focus_scroll_direction,top,bottom,true))
                controller_focus=next->id;
            focus_scroll_direction=0;
        }
        controller_focus=focused_action(c);
        if (const auto* hit=visible_hit(c,controller_focus)) draw_controller_focus(c,*hit,pink);
    }
    bool compact_home(const media::Canvas& c) const {
        return page==Page::home && c.w>=320 && c.h<=320 && c.w>=c.h;
    }
    // Give spare space to the controls, rather than repainting a narrow
    // sliver of the next two thumbnails at rest. Keep short screens usable.
    static int home_inset(const media::Canvas& c) {
        if(c.w>=520)return 0;
        const int row=(c.w-2*card_margin-10)/2*9/16+60;
        return std::clamp((c.h-86-row)/2,0,15);
    }
    std::pair<int,int> scroll_bounds(const media::Canvas& c) const {
        const int height=c.h;
        if(compact_home(c))return {44+home_inset(c),height-42-home_inset(c)};
        if(page==Page::detail)return {50,height-58};
        if(page==Page::section)return {section_top(),height-12};
        if(page==Page::library)return {52,height-55};
        return {height<380?88:103,height-65};
    }
    int section_top() const {return section==Section::author||section==Section::author_folders?128:92;}
    pxa_canvas_dirty_rect_t scroll_region(const media::Canvas& c) const {
        const auto [top,bottom]=scroll_bounds(c);
        const int margin=page==Page::home||reading_comments()?card_margin:0;
        return {c.viewport.content.x+margin,c.viewport.content.y+top,c.w-2*margin,bottom-top};
    }
    bool incremental_frame_due() const {
        if(scroll_changed)return page==Page::home||reading_comments()||now-last_scroll_present>=PXA_CLOCK_MIN_PERIOD_MS||!scroll_busy();
        return ready_picture||refresh_picture_targets;
    }
    uint8_t picture_regions(const pxa_canvas_dirty_rect_t*& regions) const {
        regions=picture_damage.data();
        return damage_count;
    }
    void cancel_pointer(){pointer_down=false;fling_ms=0;scroll_quiet_until=cover_network_at=0;}
    void pointer(media::Canvas& c,const pxa_ui_pointer_data_t& p,uint64_t received_ms) {
        // pump() runs after dispatch. Its previous timestamp may be a whole
        // render behind; anchoring the fling there skips the release frame.
        now=received_ms;
        int x=p.x-c.viewport.content.x,y=p.y-c.viewport.content.y;
        if(p.phase==PXA_POINTER_DOWN){
            if(pointer_down)return;
            leave_controller();
            pointer_down=true;pointer_id=p.pointer_id;scrolled=false;down_x=x;down_y=y;down_scroll=scroll;down_hit=c.find(x,y);
            const auto [top,bottom]=scroll_bounds(c);
            scroll_pointer=max_scroll>0&&y>=top&&y<bottom;
            if(fling_ms&&scroll_pointer)down_hit=0; // A tap brakes without opening a card.
            fling_ms=0;drag_stamp=p.timestamp_us;drag_scroll=scroll;drag_speed=0;
        }
        else if(pointer_down&&p.pointer_id==pointer_id&&(p.phase==PXA_POINTER_MOVE||p.phase==PXA_POINTER_UP)){
            if(std::abs(y-down_y)>6||std::abs(x-down_x)>6)scrolled=true;
            if(scrolled&&scroll_pointer){
                set_scroll(down_scroll+down_y-y);
                if(p.phase==PXA_POINTER_MOVE || scroll!=drag_scroll)track_drag(p.timestamp_us);
            }
            if(p.phase==PXA_POINTER_UP){
                pointer_down=false;
                if(scrolled&&scroll_pointer&&std::abs(drag_speed)>=360&&
                   p.timestamp_us>=drag_stamp&&p.timestamp_us-drag_stamp<65000&&
                   (drag_speed<0?scroll>0:scroll<max_scroll)){
                    fling_start=now;fling_origin=scroll;
                    fling_ms=std::min(360,120+std::abs(drag_speed)/5);
                    fling_distance=drag_speed*fling_ms/2000;
                }
                if(update_cover_targets)settle_scroll();
                if(!scrolled&&down_hit==c.find(x,y))click(down_hit);
            }
        }
        else if(p.phase==PXA_POINTER_CANCEL&&pointer_down&&p.pointer_id==pointer_id){
            pointer_down=false;
            if(update_cover_targets)settle_scroll();
        }
    }
    void render(media::Canvas& c,bool loading,const char *player_message,bool incremental=false) {
        if(!incremental)top_strip.size=bottom_strip.size=0;
        damage_count=0;merged_damage=false;
        visible_home_covers={};
        if(!scroll_busy())covers.begin();
        max_scroll=0;int w=c.w,h=c.h;
        if(page==Page::login) {
            std::memcpy(qr_commands,c.frame.data,c.frame.length);c.frame.data=qr_commands;c.frame.capacity=sizeof(qr_commands);
            ui::icon(c,"back",23,25,ink);c.hit(103,4,3,42,44);ui::label(c,48,3,w-60,44,"扫码登录",ink,0,1);
            bool wide=w>h*1.25;int area=std::min(wide?w/2-24:w-36,h-(wide?72:154));
            int n=login.valid?qrcodegen_getSize(login.pixels):41;int module=std::clamp(area/(n+8),1,3),size=(n+8)*module;
            int x=wide?std::max(12,(w/2-size)/2):(w-size)/2,y=wide?54:56;
            if(login.valid){
                // One bitmap avoids seams between adjacent rectangles at fractional density.
                auto *pixels=pxa_canvas_bitmap_rgb565_reserve(&c.frame,x+c.viewport.content.x,y+c.viewport.content.y,size,size,size*2);
                if(pixels)for(int row=0;row<size;++row)for(int col=0;col<size;++col){uint8_t value=qrcodegen_getModule(login.pixels,col/module-4,row/module-4)?0:255;
                    size_t at=(size_t(row)*size+col)*2;pixels[at]=pixels[at+1]=value;}}
            else{c.rect(x,y,size,size,ui::colors.surface,8);ui::icon(c,"refresh",x+size/2,y+size/2,muted,36);}
            int tx=wide?w/2:12,tw=wide?w/2-12:w-24,ty=wide?70:y+size+10;
            ty+=text(c,tx,ty,tw,login.scanned?"已扫码，请在手机确认":"使用哔哩哔哩 App 扫码",2,ink,1)+12;
            if(*error){text(c,tx,ty,tw,error,2,ui::colors.danger);ty+=42;}else if(!login.valid){ui::label(c,tx,ty,tw,24,api.active?"正在获取二维码…":"点击刷新重新获取",muted,1);ty+=30;}
            else{ui::label(c,tx,ty,tw,22,"仅在本机保存登录状态",muted,1);ty+=30;}
            ui::pill(c,104,tx+(tw-110)/2,std::min(h-42,ty),110,"刷新二维码",false,pink,muted,ui::colors.surface);
        } else if(page==Page::section) {
            if(!reading_comments() || !incremental || !top_strip.replay(c)){
                const auto header=HomeStrip::start(c);
                ui::icon(c,"back",23,25,ink);c.hit(103,4,3,42,44);
                const bool profile=section==Section::author||section==Section::author_folders;
                const char* name=favorite_list(section)&&!folder_title.empty()?folder_title.c_str():section_title(section);
                text(c,48,3,w-98,name,1,ink,0,44);
                ui::icon(c,"refresh",w-24,25,pink,20);c.hit(104,w-46,3,42,44);
                const bool paged=(section!=Section::parts||section_data.episodes.size()>episodes_per_page)&&
                    section!=Section::related&&section!=Section::watch_later;
                if(paged){
                    char label[240];
                    if(const auto* parent=thread_parent())
                        std::snprintf(label,sizeof(label),"第 %u 页 · 回复 @%s",section_page,parent->title);
                    else if(section_data.partial_works)std::snprintf(label,sizeof(label),"部分作品");
                    else std::snprintf(label,sizeof(label),"第 %u 页",section_page);
                    const int row=profile?89:52;
                    int left=12;
                    if(profile){
                        if(*section_context.author)author(c,section_context,12,50,w-24,27,45,85,ink);
                        else{char account_id[48];std::snprintf(account_id,sizeof(account_id),"UID %llu",(unsigned long long)section_context.mid);
                            text(c,12,49,w-24,account_id,1,ink,0,33);}
                        const bool works=section==Section::author;
                        ui::pill(c,works?146:145,12,row,84,works?"公开收藏夹":"查看作品",false,pink,ink,ui::colors.surface);
                        left=103;
                    }else if(section==Section::comments){
                        ui::pill(c,144,12,row,82,comment_sort==CommentSort::hot?"热度排序":"时间排序",false,pink,ink,ui::colors.surface);
                        left=102;
                    }
                    if(w-left>98)text(c,left,row,w-left-98,label,1,muted,0,30);
                    ui::icon(c,"back",w-76,row+15,section_page>1?ink:muted,20);
                    if(section_page>1)c.hit(105,w-98,row-5,44,40);
                    ui::icon(c,"next",w-28,row+15,section_data.more?pink:muted,20);
                    if(section_data.more)c.hit(106,w-50,row-5,44,40);
                }else ui::label(c,12,52,w-24,30,section==Section::parts?(section_context.ep_id?"正片选集":"分 P、合集与当前视频章节"):section_context.author,muted);
                if(reading_comments())top_strip.capture(c,header);
            }
            int top=section_top(),bottom=h-12;
            if(section_data.login_limited&&!*error&&!request_pending()){
                const int banner=std::min(39,std::max(0,bottom-top-42));
                if(banner>=30){
                    text(c,12,top,w-103,"登录查看更多评论",1,muted,0,30);
                    ui::pill(c,130,w-85,top,73,"登录",true,pink,ink,ui::colors.surface);
                    top+=banner;
                }
            }
            if(*error){text(c,20,top+14,w-40,error,3,muted);ui::pill(c,needs_account(section)&&!account.logged_in()?130:104,w/2-50,std::min(top+84,bottom-34),100,needs_account(section)&&!account.logged_in()?"扫码登录":"重试",true,pink,ink,ui::colors.surface);}
            else if((request_pending()||deferred_fetch)&&section_data.videos.empty()&&section_data.entries.empty())
                ui::label(c,12,top+30,w-24,24,!permission?"等待网络权限…":"正在加载…",muted,1);
            else if(section==Section::parts||!section_data.entries.empty()){
                const bool parts_list=section==Section::parts;
                auto& entries=section_data.entries;
                if(!parts_list && section_data.measured_width!=w){
                    int end=0;
                    for(auto& entry:entries){
                        end+=*entry.body?62+measure_body(entry,w-48):70;
                        entry.row_end=end;
                    }
                    section_data.measured_width=w;
                }
                int content=parts_list?int(section_data.videos.size())*66:entries.back().row_end;
                max_scroll=std::max(0,content-(bottom-top));scroll=std::clamp(scroll,0,max_scroll);
                c.clip(0,top,w,bottom-top);
                if(parts_list){
                    unsigned index=scroll/66;
                    for(int y=top-scroll+int(index)*66;index<section_data.videos.size()&&y<bottom;++index,y+=66){
                        if(y+58<=top)continue;
                        const auto& video=section_data.videos[index];
                        c.rect(12,y,w-24,58,ui::colors.surface,8);
                        const bool current=!video.chapter&&video.cid==section_context.cid;
                        text(c,22,y+7,w-44,video.title,1,current?pink:ink);
                        char time[32],duration[64];
                        duration_text(video.chapter?video.start_sec:video.duration,time,sizeof(time));
                        if(video.chapter)std::snprintf(duration,sizeof(duration),"章节 · 从 %s 播放",time);
                        else if(video.ep_id)std::snprintf(duration,sizeof(duration),"%s · %s",current?"当前正片":"正片",time);
                        else std::snprintf(duration,sizeof(duration),"%sP%u · %s",current?"当前 · ":"",index+1,time);
                        ui::label(c,22,y+39,w-44,18,duration,muted);c.hit(400+index,12,std::max(top,y),w-24,std::min(bottom,y+58)-std::max(top,y));
                    }
                }else{
                    auto first=std::upper_bound(entries.begin(),entries.end(),scroll,[](int offset,const Entry& e){return offset<e.row_end;});
                    unsigned index=unsigned(first-entries.begin());
                    int start=index?entries[index-1].row_end:0;
                    for(;index<entries.size();++index){
                        const auto& entry=entries[index];
                        int y=top+start-scroll,height=entry.row_end-start;
                        if(y>=bottom)break;
                        start=entry.row_end;
                        if(y+height-8<=top)continue;
                        c.rect(12,y,w-24,height-8,ui::colors.surface,8);
                        const bool following=section==Section::followings;
                        if(following)avatar(c,entry.avatar,24,y+13,36,top,bottom);
                        const int left=following?70:24;
                        if(y+29>top && y+5<bottom){
                            text(c,left,y+5,w-left-(entry.pinned?76:24),entry.title,1,ink,0,24);
                            if(entry.pinned)ui::label(c,w-72,y+5,48,24,"置顶",pink,1);
                        }
                        if(*entry.body)draw_body(c,entry,y+33,w,top,bottom);
                        const bool thread=section==Section::comments&&entry.opens_thread();
                        if(y+height-9>top && y+height-29<bottom)
                            ui::label(c,left,y+height-29,w-left-24,20,entry.subtitle,thread?pink:muted);
                        if(thread||folder_list(section)||section==Section::followings)c.hit(600+index,12,std::max(top,y),w-24,std::min(bottom,y+height-8)-std::max(top,y));
                    }
                }
                c.unclip();
            }else if(!section_data.videos.empty())cards(c,section_data.videos,top,bottom,400);
            else {
                const char* empty=section==Section::comments?(section_data.login_limited?"站点未返回此排序的评论":"暂无可展示的评论"):
                    section==Section::replies?"暂无可展示的回复":
                    section==Section::author?"暂无公开作品":
                    section==Section::author_folders?(section_data.private_content?"收藏夹未公开":"暂无公开收藏夹"):
                    section==Section::author_favorites?(section_data.private_content?"此收藏夹未公开":"收藏夹暂时为空"):
                    "暂时没有内容";
                ui::label(c,12,top+30,w-24,24,empty,muted,1);
            }
        } else if(page==Page::detail) {
            c.rect(0,0,w,h,ui::colors.surface);
            auto layout=ui::detail_layout(w,h);int bottom=h-58;
            const int detail_top=*error?92:50;
            layout.cover_y+=detail_top-50;
            layout.info_y+=detail_top-50;
            int title_height=text_height(selected.title,layout.info_w,2);
            int info_height=title_height+41+29+42+80+(*selected.description?66:0);
            int content_end=layout.info_y+info_height;
            max_scroll=std::max(0,content_end-layout.body_bottom);scroll=std::clamp(scroll,0,max_scroll);
            c.clip(0,detail_top,w,std::max(1,bottom-detail_top));
            const int cover_y=layout.cover_y-(layout.split?0:scroll);
            if(cover_y<bottom&&cover_y+layout.cover_h>detail_top)cover(c,selected,layout.cover_x,cover_y,layout.cover_w,layout.cover_h);
            int x=layout.info_x,y=layout.info_y-scroll,iw=layout.info_w;
            c.clip(layout.split?x:0,detail_top,layout.split?iw:w,std::max(1,bottom-detail_top));
            if(y<bottom&&y+title_height>detail_top)text(c,x,y,iw,selected.title,2);
            y+=title_height;
            author(c,selected,x,y+7,selected.mid?iw-18:iw,24,detail_top,bottom,selected.mid?pink:ink);
            if(selected.mid&&y+7<bottom&&y+31>detail_top){
                ui::icon(c,"next",x+iw-9,y+19,pink,16);
                c.hit(142,x,std::max(detail_top,y+7),iw,std::min(bottom,y+31)-std::max(detail_top,y+7));
            }
            y+=41;
            char views[32],dm[32],stats[96];count_text(selected.views,views,sizeof(views));count_text(selected.danmaku,dm,sizeof(dm));
            std::snprintf(stats,sizeof(stats),"%s 播放  ·  %s 弹幕",views,dm);
            ui::label(c,x,y,iw,22,job==Job::view&&request_pending()?"正在读取视频详情…":stats,muted);y+=29;
            const unsigned qualities[]={16,32,64};const char *labels[]={"360p","480p","720p"};
            int chip=std::min(66,(iw-16)/3),qx=x;
            for(unsigned i=0;i<3;++i){if(i==1 && max_pixels<854*480)continue;if(i==2 && max_pixels<1280*720)continue;
                ui::pill(c,112+i,qx,y,chip,labels[i],quality==qualities[i],pink,muted,ui::colors.fill);qx+=chip+8;}y+=42;
            int bw=(iw-8)/2;const char *actions[]={"选集","评论","UP 主主页","相关推荐"};
            for(unsigned i=0;i<4;++i){int ax=x+int(i%2)*(bw+8),ay=y+int(i/2)*36;
                ui::pill(c,140+i,ax,ay,bw,actions[i],false,pink,muted,ui::colors.fill);}y+=80;
            if(*selected.description)text(c,x,y,iw,selected.description,3,muted);
            c.unclip();c.unclip();
            for(unsigned i=0;i<c.count;++i){auto& hit=c.hits[i];int end=std::min(bottom,hit.y+hit.h);hit.y=std::max(detail_top,hit.y);hit.h=std::max(0,end-hit.y);}
            c.rect(0,0,w,50,ui::colors.surface);ui::icon(c,"back",23,25,ink);c.hit(103,4,3,42,44);
            ui::label(c,48,3,w-104,44,"视频详情",ink,0,1);
            ui::icon(c,saved.find(selected.bvid)?"bookmark-filled":"bookmark",w-25,25,saved.find(selected.bvid)?pink:muted);c.hit(109,w-48,3,44,44);
            if(*error){
                c.rect(0,50,w,42,ui::colors.surface);
                text(c,12,52,w-76,error,2,ui::colors.danger,0,38);
                ui::pill(c,104,w-60,56,48,"重试",false,pink,ink,ui::colors.fill);
            }
            c.rect(0,bottom,w,58,ui::colors.surface);c.line(0,bottom,w,bottom,ui::colors.border,1);
            const auto resume=resume_seconds();
            const bool compact=w<270;
            const int restart_width=resume&&!loading?(compact?66:82):0;
            const int play_width=w-24-restart_width;
            c.rect(12,bottom+9,play_width,40,pink,20);
            char play_label[48]="立即播放";
            if(resume){
                char elapsed[24];duration_text(resume,elapsed,sizeof(elapsed));
                std::snprintf(play_label,sizeof(play_label),compact?"继续 %s":"继续播放 %s",elapsed);
            }
            if(!compact)ui::icon(c,"play",34,bottom+29,ui::colors.on_primary,20);
            int label_inset=compact?0:36;
            ui::label(c,12+label_inset,bottom+9,play_width-label_inset,40,loading?"正在准备…":play_label,ui::colors.on_primary,1);
            if(!loading)c.hit(110,12,bottom+6,play_width,46);
            if(restart_width){
                ui::label(c,w-12-restart_width,bottom+6,restart_width,46,"从头播放",pink,1);
                c.hit(111,w-12-restart_width,bottom+6,restart_width,46);
            }
            if(loading){c.rect(0,bottom-25,w,25,ui::colors.surface);ui::label(c,14,bottom-25,w-28,25,player_message,muted,1);}
            if(max_scroll>0){int track=bottom-62,thumb=std::max(16,track*track/(track+max_scroll));
                c.rect(w-4,56+scroll*(track-thumb)/max_scroll,2,thumb,ui::colors.border,1);}

        } else {
            const bool small=compact_home(c);
            const int header=small?44+home_inset(c):0,mid=header/2;
            const auto start=HomeStrip::start(c);
            const bool cached=small&&incremental&&top_strip.replay(c);
            if(small){
                if(!cached){ui::icon(c,"search",22,mid,ink,22);c.hit(100,0,0,43,header-1);}
            }else if(page==Page::home) {
                c.rect(12,10,w-24,36,ui::colors.surface,18);ui::icon(c,"search",32,28,muted,20);
                ui::label(c,48,10,w-72,36,"搜索视频 / BV号",muted);c.hit(100,12,8,w-24,42);
            } else if(page==Page::search) {
                ui::icon(c,"back",20,27,ink,22);c.hit(103,3,5,36,42);c.rect(41,10,w-101,36,ui::colors.surface,16);
                c.hit(30,44,8,w-106,40);
                ui::label(c,w-59,8,56,38,"搜索",pink,1);c.hit(115,w-59,5,56,42);
            } else ui::label(c,14,10,w-28,36,"我的",ink,0,1);
            if(page==Page::library) {
                auto& list=library_saved?saved:history;int top=52,bottom=h-55,columns=w>=440?5:3,rows=(5+columns-1)/columns;
                int content=112+rows*36+(list.records.empty()?56:int(list.records.size())*76);unsigned first_hit=c.count;
                max_scroll=std::max(0,content-(bottom-top));scroll=std::clamp(scroll,0,max_scroll);int y=top-scroll;c.clip(0,top,w,bottom-top);
                c.rect(12,y,w-24,48,ui::colors.surface,8);ui::icon(c,"person",34,y+24,pink,24);
                text(c,56,y,w-156,account.logged_in()?(*account.name?account.name:"已登录"):"登录哔哩哔哩",1,ink,0,48);
                ui::label(c,w-92,y,76,48,account.logged_in()?(logout_confirm?"确认退出":"退出登录"):"扫码登录",pink,1);c.hit(account.logged_in()?131:130,w-96,std::max(top,y),80,std::max(0,std::min(bottom,y+48)-std::max(top,y)));y+=58;
                const char *names2[]={"云端历史","我的收藏","稍后再看","我的关注","关注动态"};
                int bw=(w-24-(columns-1)*6)/columns;
                for(unsigned i=0;i<5;++i){int by=y+int(i/columns)*36;ui::pill(c,132+i,12+int(i%columns)*(bw+6),by,bw,names2[i],false,pink,muted,ui::colors.surface);}y+=rows*36+12;
                ui::pill(c,107,12,y,(w-34)/2,"本地记录",!library_saved,pink,muted,ui::colors.surface);
                ui::pill(c,108,22+(w-34)/2,y,(w-34)/2,"本地稍后看",library_saved,pink,muted,ui::colors.surface);y+=42;
                if(list.records.empty())ui::label(c,12,y+12,w-24,32,library_saved?"还没有稍后再看的视频":"还没有观看记录",muted,1);
                for(unsigned i=0;i<list.records.size();++i){if(y+70>=top&&y<bottom){const auto& v=list.records[i].video;c.rect(12,y,w-24,68,ui::colors.surface,8);cover(c,v,12,y,100,56);
                    text(c,122,y+4,w-146,v.title,2);author(c,v,122,y+44,w-146,16,top,bottom,muted);c.hit(300+i,12,std::max(top,y),w-24,std::min(bottom,y+68)-std::max(top,y));}y+=76;}
                for(unsigned i=first_hit;i<c.count;++i){auto& hit=c.hits[i];int end=std::min(bottom,hit.y+hit.h);hit.y=std::max(top,hit.y);hit.h=std::max(0,end-hit.y);}c.unclip();
            } else {
                const auto [top,bottom]=scroll_bounds(c);
                if(!cached){
                    const int row=small?mid-10:h<380?56:66;
                    if(page==Page::home){
                        const char *tabs[]={"热门","推荐","动态"};
                        const int step=small?std::min(60,(w-44-118)/3):58;
                        for(unsigned i=0;i<3;++i)
                            ui::pill(c,120+i,(small?44:12)+int(i)*step,row-5,step-4,tabs[i],
                                     home_section==(i==0?Section::popular:i==1?Section::recommend:Section::dynamic),
                                     pink,muted,ui::colors.surface);
                    }
                    else ui::label(c,12,row-5,w-136,28,*query?"搜索结果":searches.terms.empty()?"搜索视频":"最近搜索",ink,0,1);
                    unsigned p=page==Page::home?(home_section==Section::dynamic?home_page:popular_page):search_page;char number[24];std::snprintf(number,sizeof(number),"%u",p);
                    if(small){
                        ui::icon(c,"back",w-101,mid,muted,18);c.hit(105,w-118,2,34,header-4);
                        ui::label(c,w-84,mid-14,16,28,number,muted,1);
                        ui::icon(c,"next",w-51,mid,muted,18);c.hit(106,w-68,2,34,header-4);
                        ui::icon(c,"refresh",w-17,mid,pink,18);c.hit(104,w-34,2,34,header-4);
                    }else if(page==Page::home||*query){
                    ui::icon(c,"back",w-90,row+8,muted,18);c.hit(105,w-108,row-10,36,36);ui::label(c,w-76,row-6,22,28,number,muted,1);
                    ui::icon(c,"next",w-38,row+8,muted,18);c.hit(106,w-56,row-10,36,36);ui::icon(c,"refresh",w-15,row+8,pink,18);c.hit(104,w-32,row-10,32,36);
                    }else if(!searches.terms.empty()){ui::label(c,w-64,row-6,52,28,"清空",muted,1);c.hit(170,w-70,row-10,64,36);}
                    if(small)top_strip.capture(c,start);
                }

                const auto& videos=page==Page::home?popular:results;
                if(*error&&!(page==Page::search&&!*query)){text(c,20,top+20,w-40,error,2,muted);ui::pill(c,page==Page::home&&home_section==Section::dynamic&&!account.logged_in()?130:104,w/2-50,top+74,100,page==Page::home&&home_section==Section::dynamic&&!account.logged_in()?"扫码登录":"重试",true,pink,ink,ui::colors.surface);}
                else if(videos.empty()&&(request_pending()||(page==Page::home&&!initial_fetch))&&!(page==Page::search&&!*query)){ui::label(c,20,top+36,w-40,24,"正在加载…",muted,1);}
                else if(page==Page::search&&!*query&&!searches.terms.empty()){
                    int bottom=h-65;max_scroll=std::max(0,int(searches.terms.size())*44-(bottom-top));scroll=std::clamp(scroll,0,max_scroll);
                    c.clip(0,top,w,bottom-top);
                    for(unsigned i=0;i<searches.terms.size();++i){int y=top+int(i)*44-scroll;if(y+40<top||y>=bottom)continue;
                        c.rect(12,y,w-24,38,ui::colors.surface,8);ui::icon(c,"clock",28,y+19,muted,18);
                        text(c,46,y,w-74,searches.terms[i].c_str(),1,ink,0,38);
                        c.hit(180+i,12,std::max(top,y),w-24,std::min(bottom,y+38)-std::max(top,y));}
                    c.unclip();
                }else if(videos.empty()||(page==Page::search&&!*query)){
                    int y=top+std::max(24,(bottom-top)/2-30);ui::icon(c,"search",w/2,y,muted,36);
                    ui::label(c,20,y+28,w-40,24,page==Page::search&&!*query?"输入关键词或 BV 号":"暂时没有视频",muted,1);

                } else cards(c,videos,top,bottom,200);
            }
            if(!small||!incremental||!bottom_strip.replay(c)){
                const auto footer=HomeStrip::start(c);
                nav(c);
                if(small)bottom_strip.capture(c,footer);
            }
        }
        if(info_until>now){
            const int rows=std::max(1,text_height(info,w-48,3)/19);
            const int height=rows*19+12;
            const int y=std::max(2,h-70-height);
            c.rect(16,y,w-32,height,ink,12);
            text(c,24,y+6,w-48,info,3,ui::colors.surface,1);
        }
        ready_picture=0;refresh_picture_targets=false;
        if(scroll_changed)last_scroll_present=now;
        dirty=false;
    }
};
}
