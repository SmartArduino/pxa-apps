// SPDX-License-Identifier: MIT
#pragma once
#include "catalog.hpp"

namespace bili {
using JsonValue=media::json::Value;

inline bool enabled(JsonValue value) {return value.boolean() || value.number()!=0;}

inline uint64_t redirected_episode(JsonValue view) {
    char redirect[384]{};
    view.get("redirect_url").string(redirect,sizeof(redirect));
    std::string_view url(redirect);
    // Extract the numeric id only. Never send credentials to a redirect target.
    for(auto prefix:{std::string_view("https://www.bilibili.com/bangumi/play/ep"),
                     std::string_view("//www.bilibili.com/bangumi/play/ep"),
                     std::string_view("https://bangumi.bilibili.com/anime/ep")}) {
        if(!url.starts_with(prefix))continue;
        const auto id=url.substr(prefix.size());
        const auto digits=id.substr(0,id.find_first_of("?#/"));
        return JsonValue{reinterpret_cast<const uint8_t*>(digits.data()),digits.size()}.number();
    }
    return 0;
}

inline void apply_access(Video& video,JsonValue view) {
    video.ep_id=redirected_episode(view);
    auto rights=view.get("rights");
    video.paid=enabled(rights.get("pay")) || enabled(rights.get("ugc_pay")) ||
        enabled(rights.get("arc_pay")) || enabled(rights.get("ugc_pay_preview"));
    video.supporters_only=enabled(view.get("is_upower_exclusive")) || enabled(view.get("is_upower_preview"));
}

inline const char *playback_restriction(JsonValue root,const Video& video,bool signed_in) {
    const auto data=root.get(video.ep_id?"result":"data");
    const bool preview=enabled(data.get("is_preview")) || enabled(data.get("is_upower_preview"));
    const bool blocked=root.get("code").number(1)!=0 || data.get("code").number()!=0;
    if(enabled(data.get("is_drm")))return "本片受 DRM 保护，需在哔哩哔哩客户端播放";
    if(enabled(data.get("area_limit")))return "当前地区暂不支持播放本片";
    if(!preview && !blocked)return nullptr;
    char text[192]{};
    root.get("message").string(text,sizeof(text));
    if(std::strstr(text,"地区")||std::strstr(text,"区域")||std::strstr(text,"版权"))return "版权或地区限制，当前无法播放本片";
    if(video.supporters_only)return signed_in?"当前账号没有本片的充电专属权益":"这是充电专属视频，请先登录有权限的账号";
    if(data.get("status").number()==13 || std::strstr(text,"大会员") ||
       (video.ep_id && preview && !data.get("status"))) {
        if(!signed_in)return "本片需大会员，请先到「我的」登录";
        return "当前账号无大会员观看权限，请检查会员状态";
    }
    if(preview || (blocked && (std::strstr(text,"付费") || std::strstr(text,"购买"))))
        return signed_in?"当前账号仅可试看或需要另行购买本片":"本片需要观看权益，请先登录已获授权的账号";
    return nullptr;
}

inline std::vector<Video> video_parts(JsonValue data,const Video& parent) {
    std::vector<Video> out;
    auto add=[&](const Video& v){
        if(!v.cid||!*v.title||!video_id(v.bvid))return;
        for(const auto& old:out)if(old.cid==v.cid && !std::strcmp(old.bvid,v.bvid))return;
        out.push_back(v);
    };
    media::json::Array pages(data.get("pages"));JsonValue part;
    while(out.size()<128&&pages.next(part)){
        Video v=parent;
        v.cid=part.get("cid").number();
        v.duration=part.get("duration").number(parent.duration);
        part.get("part").string(v.title,sizeof(v.title));
        add(v);
    }
    // A multi-part upload can itself belong to a collection. Retain both.
    media::json::Array groups(data.get("ugc_season").get("sections"));JsonValue group;
    while(out.size()<128&&groups.next(group)){
        media::json::Array list(group.get("episodes"));JsonValue ep;
        while(out.size()<128&&list.next(ep)){
            Video v=parent;auto arc=ep.get("arc");
            if(!ep.get("bvid").string(v.bvid,sizeof(v.bvid)))arc.get("bvid").string(v.bvid,sizeof(v.bvid));
            if(!ep.get("title").string(v.title,sizeof(v.title)))arc.get("title").string(v.title,sizeof(v.title));
            v.cid=ep.get("cid").number(arc.get("cid").number());
            v.aid=ep.get("aid").number(arc.get("aid").number());
            v.duration=arc.get("duration").number(ep.get("duration").number());
            v.ep_id=0;v.paid=v.supporters_only=false;
            add(v);
        }
    }
    if(out.empty())add(parent);
    return out;
}

inline void add_chapters(std::vector<Video>& list,JsonValue data,const Video& current) {
    if(!current.cid||data.get("cid").number(current.cid)!=current.cid)return;
    media::json::Array chapters(data.get("view_points"));JsonValue item;
    uint32_t last=0;bool found=false;
    while(list.size()<128&&chapters.next(item)){
        auto start=item.get("from").number(UINT64_MAX);
        if(start>UINT32_MAX||(current.duration && start>=current.duration)||(found && start<=last))continue;
        Video v=current;
        if(!item.get("content").string(v.title,sizeof(v.title))||!*v.title)continue;
        v.chapter=true;v.start_sec=last=uint32_t(start);found=true;
        list.push_back(v);
    }
}

// Series can have hundreds of episodes. Keep only selection metadata, then
// materialize one screenful of ordinary Video rows for the current page.
struct Episode {
    uint64_t id=0,aid=0,cid=0;
    uint32_t duration=0;
    char bvid[13]{},title[144]{},badge[28]{};
};
inline constexpr size_t episodes_per_page=32;
inline constexpr size_t season_prefix_bytes=768*1024;
inline JsonValue season_episodes(JsonValue root) {
    // Large seasons append megabytes of recommendations and bonus clips.
    // Accept only a complete result.episodes array in a successful response.
    if(!root || root.get("code").number(1)!=0)return {};
    media::json::Reader r{root.p,root.p+root.n};
    if(!r.take('{'))return {};
    do {
        char key[64]{};
        if(!r.str(key,sizeof(key))||!r.take(':'))return {};
        if(!std::strcmp(key,"result")){
            r.ws();
            return JsonValue{r.p,size_t(r.end-r.p)}.get("episodes");
        }
        if(!r.skip())return {};
    }while(r.take(','));
    return {};
}
inline std::vector<Episode> parse_episodes(JsonValue array) {
    std::vector<Episode> out;
    media::json::Array items(array);JsonValue item;
    while(out.size()<640&&items.next(item)){
        Episode ep;
        ep.id=item.get("id").number(item.get("ep_id").number());
        ep.cid=item.get("cid").number();ep.aid=item.get("aid").number();
        bool cut=false;
        if(!ep.id||!ep.cid||!item.get("bvid").string(ep.bvid,sizeof(ep.bvid),&cut)||cut||!video_id(ep.bvid))continue;
        ep.duration=item.get("duration").number()/1000;
        char title[48]{},long_title[88]{};
        item.get("title").string(title,sizeof(title));item.get("long_title").string(long_title,sizeof(long_title));
        item.get("badge").string(ep.badge,sizeof(ep.badge));
        std::snprintf(ep.title,sizeof(ep.title),"%s%s%s",*title?title:ep.bvid,*long_title?" · ":"",long_title);
        out.push_back(ep);
    }
    return out;
}
inline bool episode_page(const std::vector<Episode>& episodes,unsigned page,std::vector<Video>& rows) {
    rows.clear();
    if(!page || page>1+episodes.size()/episodes_per_page)return false;
    const size_t start=(page-1)*episodes_per_page;
    for(size_t i=start;i<episodes.size()&&i<start+episodes_per_page;++i){
        auto& ep=episodes[i];Video v;
        v.ep_id=ep.id;v.aid=ep.aid;v.cid=ep.cid;v.duration=ep.duration;
        std::memcpy(v.bvid,ep.bvid,sizeof(ep.bvid));
        std::snprintf(v.title,sizeof(v.title),"%s%s%s",ep.badge,*ep.badge?" · ":"",ep.title);
        rows.push_back(v);
    }
    return start+rows.size()<episodes.size();
}
}
