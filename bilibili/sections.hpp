// SPDX-License-Identifier: MIT
#pragma once
#include "account.hpp"
#include "episodes.hpp"
#include <charconv>
namespace bili {
enum class Section {popular,recommend,dynamic,cloud_history,folders,favorites,watch_later,author,related,parts,comments,followings,replies,author_folders,author_favorites};
enum class CommentSort {hot,latest};
inline bool comment_list(Section s){return s==Section::comments || s==Section::replies;}
inline bool folder_list(Section s){return s==Section::folders || s==Section::author_folders;}
inline bool favorite_list(Section s){return s==Section::favorites || s==Section::author_favorites;}
inline bool public_favorites(Section s){return s==Section::author_folders || s==Section::author_favorites;}
inline const char *section_title(Section s){switch(s){case Section::popular:return "热门";case Section::recommend:return "推荐";case Section::dynamic:return "关注动态";
    case Section::cloud_history:return "云端历史";case Section::folders:case Section::favorites:return "我的收藏";case Section::watch_later:return "云端稍后再看";
    case Section::author:return "UP 主主页";case Section::author_folders:case Section::author_favorites:return "公开收藏夹";
    case Section::related:return "相关推荐";case Section::parts:return "选集";case Section::comments:return "评论";case Section::replies:return "全部回复";case Section::followings:return "我的关注";}return "";}
inline bool needs_account(Section s){return s==Section::dynamic||s==Section::cloud_history||s==Section::folders||s==Section::favorites||s==Section::watch_later||s==Section::followings;}
inline int api_code(media::json::Value value,int fallback=1) {
    if(!value)return fallback;
    const auto* first=reinterpret_cast<const char*>(value.p);
    const auto* end=first+value.n;
    int code;
    const auto result=std::from_chars(first,end,code);
    return result.ec==std::errc{}&&result.ptr==end?code:fallback;
}
inline bool private_folder(media::json::Value folder) {
    const auto visible=folder.get("is_public");
    return (folder.get("attr").number()&1u) ||
        (visible && !visible.is_null() && !visible.boolean() && !visible.number());
}
struct Entry {
    uint64_t id=0,replies=0;
    int row_end=0;
    char title[192]{},subtitle[160]{},body[768]{},avatar[160]{};
    // Byte offsets survive navigation, vector growth and moves. Only visible
    // lines are submitted while scrolling. Rebuild when the viewport changes.
    struct Line {uint16_t start,end;};
    std::array<Line,12> lines{};
    uint8_t line_count=0;
    bool ellipsis=false,pinned=false;
    bool opens_thread() const {return id && replies;}
};
inline Entry parse_comment(media::json::Value item,bool top_level) {
    Entry e;
    e.id=item.get("rpid").number();
    item.get("member").get("uname").string(e.title,sizeof(e.title));
    item.get("content").get("message").string(e.body,sizeof(e.body));
    if (!*e.title) std::snprintf(e.title,sizeof(e.title),"用户");
    const auto likes=item.get("like").number();
    // Never expand the preview array. Some responses omit rcount.
    if(top_level && e.id) e.replies=item.get("rcount").number(item.get("count").number());
    if(e.opens_thread())
        std::snprintf(e.subtitle,sizeof(e.subtitle),"%llu 赞 · 查看 %llu 条回复 ›",
                      (unsigned long long)likes,(unsigned long long)e.replies);
    else std::snprintf(e.subtitle,sizeof(e.subtitle),"%llu 赞",(unsigned long long)likes);
    return e;
}
struct SectionData {
    std::vector<Episode> episodes;
    std::vector<Video> videos;std::vector<Entry> entries;std::string next;bool more=false,private_content=false,login_limited=false,partial_works=false;
    int measured_width=-1;
    void clear(){measured_width=-1;episodes.clear();videos.clear();entries.clear();next.clear();more=private_content=login_limited=partial_works=false;}
    void parse(media::json::Value root,Section section,const Video& context,unsigned requested_page=1) {
        clear();auto data=root.get("data");media::json::Value array;
        if(section==Section::author_favorites && private_folder(data.get("info"))){
            private_content=true;return;
        }
        switch(section){case Section::recommend:array=data.get("item");break;case Section::dynamic:array=data.get("items");break;
            case Section::favorites:case Section::author_favorites:array=data.get("medias");break;case Section::author:array=data.get("list").get("vlist");break;
            case Section::related:array=data;break;case Section::comments:case Section::replies:array=data.get("replies");break;
            default:array=data.get("list");break;}
        std::array<uint64_t,3> pinned_ids{};
        size_t pinned_count=0;
        if(comment_list(section))entries.reserve(section==Section::comments&&requested_page==1?23:20);
        if(section==Section::comments){
            const auto add_pinned=[&](media::json::Value value) {
                if(pinned_count==pinned_ids.size())return;
                auto entry=parse_comment(value,true);
                if(!entry.id||!*entry.body||std::find(pinned_ids.begin(),pinned_ids.end(),entry.id)!=pinned_ids.end())return;
                pinned_ids[pinned_count++]=entry.id;
                if(requested_page==1){entry.pinned=true;entries.push_back(std::move(entry));}
            };
            const auto top=data.get("top");
            add_pinned(top.get("upper"));add_pinned(top.get("admin"));add_pinned(top.get("vote"));
            add_pinned(top);
            add_pinned(data.get("upper").get("top"));
            media::json::Array top_items(data.get("top_replies"));media::json::Value reply;
            for(unsigned i=0;i<3&&top_items.next(reply);++i)add_pinned(reply);
        }
        const auto pinned_entries=entries.size();
        media::json::Array items(array);media::json::Value item;unsigned seen=0;
        while(seen++<100 && items.next(item)){
            if(folder_list(section)||section==Section::followings){
                if(section==Section::author_folders && private_folder(item)){private_content=true;continue;}
                Entry e;e.id=item.get(folder_list(section)?"id":"mid").number();
                item.get(folder_list(section)?"title":"uname").string(e.title,sizeof(e.title));
                if(folder_list(section))std::snprintf(e.subtitle,sizeof(e.subtitle),"%llu 个视频",(unsigned long long)item.get("media_count").number());
                else {item.get("sign").string(e.subtitle,sizeof(e.subtitle));parse_avatar(item.get("face"),e.avatar);}
                if(e.id)entries.push_back(e);
                if(entries.size()==20)break;
                continue;}
            if(comment_list(section)){
                auto entry=parse_comment(item,section==Section::comments);
                if(entry.id && (std::find(pinned_ids.begin(),pinned_ids.end(),entry.id)!=pinned_ids.end() ||
                    std::any_of(entries.begin(),entries.end(),[&](const Entry& old){return old.id==entry.id;})))continue;
                if(*entry.body)entries.push_back(std::move(entry));
                if(entries.size()-pinned_entries==20)break;
                continue;
            }
            if(videos.size()>=24)continue;
            Video v;auto value=item;if(section==Section::dynamic)value=item.get("modules").get("module_dynamic").get("major").get("archive");
            if(section==Section::cloud_history){v={};item.get("history").get("bvid").string(v.bvid,sizeof(v.bvid));item.get("title").string(v.title,sizeof(v.title));}
            else if(!parse_video(value,v))continue;
            if(!video_id(v.bvid)||!*v.title)continue;
            if(section==Section::cloud_history||favorite_list(section)||section==Section::dynamic){char pic[384]{};value.get("cover").string(pic,sizeof(pic));picture_url(pic,v.pic,sizeof(v.pic),PictureSize::original);
                if(section==Section::cloud_history){item.get("author_name").string(v.author,sizeof(v.author));v.cid=item.get("history").get("cid").number();v.mid=item.get("author_mid").number();
                    parse_avatar(item.get("author_face"),v.avatar);}
                else if(favorite_list(section)){const auto upper=item.get("upper");upper.get("name").string(v.author,sizeof(v.author));v.mid=upper.get("mid").number();
                    parse_avatar(upper.get("face"),v.avatar);}
                else {const auto author=item.get("modules").get("module_author");author.get("name").string(v.author,sizeof(v.author));v.mid=author.get("mid").number();
                    parse_avatar(author.get("face"),v.avatar);char duration[32]{};value.get("duration_text").string(duration,sizeof(duration));v.duration=seconds(duration);}}
            if(section==Section::author){char length[32]{};item.get("length").string(length,sizeof(length));v.duration=seconds(length);v.mid=context.mid;
                if(!*v.author)std::snprintf(v.author,sizeof(v.author),"%s",context.author);
                if(!*v.avatar)std::memcpy(v.avatar,context.avatar,sizeof(v.avatar));}
            if(section==Section::cloud_history)v.duration=item.get("duration").number();videos.push_back(v);
        }
        if(section==Section::dynamic){char offset[192]{};data.get("offset").string(offset,sizeof(offset));next=offset;
            more=(data.get("has_more").boolean()||data.get("has_more").number())&&!next.empty();}
        else if(section==Section::cloud_history){auto cursor=data.get("cursor");char business[64]{};cursor.get("business").string(business,sizeof(business));
            next="max="+std::to_string(cursor.get("max").number())+"&view_at="+std::to_string(cursor.get("view_at").number())+"&business="+url_encode(business);more=!videos.empty()&&(cursor.get("max").number()||cursor.get("view_at").number());}
        else if(comment_list(section)){
            const auto page=data.get("page");
            const auto size=std::max<uint64_t>(1,page.get("size").number(20));
            const auto count=page.get("count").number(page.get("acount").number());
            more=count && page.get("num").number(requested_page)<=(count-1)/size;
        }
        else if(section==Section::author){const auto p=data.get("page");const auto count=p.get("count").number();
            more=count&&p.get("pn").number(requested_page)<=(count-1)/std::max<uint64_t>(1,p.get("ps").number(12));}
        else if(favorite_list(section)||folder_list(section)){
            const auto has_more=data.get("has_more");
            if(has_more&&!has_more.is_null())more=has_more.boolean()||has_more.number();
            else{
                const bool folders=folder_list(section);
                const auto count=folders?data.get("count").number():data.get("info").get("media_count").number();
                more=count&&requested_page<=(count-1)/(folders?20:12);
            }
        }
        else more=videos.size()>=12||entries.size()>=20;
    }
};
}
