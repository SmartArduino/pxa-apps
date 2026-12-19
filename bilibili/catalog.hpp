// SPDX-License-Identifier: MIT
#pragma once
#include "../common/media/json.hpp"
#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <vector>
namespace bili {
struct Video {
    char bvid[13]{},title[192]{},author[64]{},pic[256]{},description[512]{},avatar[160]{};
    uint64_t cid=0,aid=0,mid=0,ep_id=0;
    uint32_t start_sec=0;
    bool chapter=false,paid=false,supporters_only=false;
    uint32_t duration=0,views=0,danmaku=0;
};
inline bool video_id(std::string_view id) {
    if(id.size()!=12 || !id.starts_with("BV"))return false;
    for(char c:id)if(!((c>='A'&&c<='Z')||(c>='a'&&c<='z')||(c>='0'&&c<='9')))return false;
    return true;
}
inline bool extract_id(const char *text,char (&out)[13]) {
    out[0]=0;if(!text)return false;
    const char *p=std::strstr(text,"BV");if(!p || std::strlen(p)<12 || !video_id({p,12}))return false;
    if(p[12] && ((p[12]>='0'&&p[12]<='9')||(p[12]>='A'&&p[12]<='Z')||(p[12]>='a'&&p[12]<='z')))return false;
    std::memcpy(out,p,12);out[12]=0;return true;
}
inline std::string plain_title(std::string_view s) {
    std::string out;bool tag=false;
    for(size_t i=0;i<s.size();++i) {
        if(s[i]=='<'){tag=true;continue;}if(s[i]=='>'){tag=false;continue;}if(tag)continue;
        bool entity=false;
        for(auto pair:{std::pair{"&amp;","&"},std::pair{"&lt;","<"},std::pair{"&gt;",">"},
                      std::pair{"&quot;","\""},std::pair{"&#39;","'"},std::pair{"&nbsp;"," "}})
            if(s.substr(i).starts_with(pair.first)){out+=pair.second;i+=std::strlen(pair.first)-1;entity=true;break;}
        if(!entity)out+=s[i]=='\n'||s[i]=='\r'?' ':s[i];
    }
    return out;
}
enum class PictureSize { original, small, regular, avatar, compact_card };
inline std::string_view picture_path(std::string_view input) {
    if(input.starts_with("https://"))input.remove_prefix(8);
    else if(input.starts_with("http://"))input.remove_prefix(7);
    else if(input.starts_with("//"))input.remove_prefix(2);
    else return {};
    return input;
}
inline bool picture_url(std::string_view input,char *out,size_t capacity,PictureSize size=PictureSize::regular) {
    input=picture_path(input);
    auto slash=input.find('/');if(slash==std::string_view::npos)return false;
    auto host=input.substr(0,slash);
    if(host!="hdslb.com" && !host.ends_with(".hdslb.com"))return false;
    for(char c:host)if(!((c>='a'&&c<='z')||(c>='0'&&c<='9')||c=='.'||c=='-'))return false;
    if(input.find_first_of("\r\n\t\\?#@")!=std::string_view::npos)return false;
    constexpr std::string_view prefix="https://";
    std::string_view suffix;
    if(size==PictureSize::compact_card)suffix="@144w_80h_1c.jpg";
    else if(size==PictureSize::small)suffix="@160w_90h_1c.jpg";
    else if(size==PictureSize::regular)suffix="@320w_180h_1c.jpg";
    else if(size==PictureSize::avatar)suffix="@64w_64h_1c.jpg";
    const size_t tail=suffix.size();
    if(input.size()+prefix.size()+tail>=capacity)return false;
    std::memcpy(out,prefix.data(),prefix.size());
    std::memcpy(out+prefix.size(),input.data(),input.size());
    if(tail)std::memcpy(out+prefix.size()+input.size(),suffix.data(),tail);
    out[prefix.size()+input.size()+tail]=0;
    return true;
}
inline bool parse_avatar(media::json::Value face,char (&out)[160]) {
    char url[sizeof(out)]{};
    bool truncated=false;
    return face.string(url,sizeof(url),&truncated)&&!truncated&&
        picture_url(url,out,sizeof(out),PictureSize::original);
}
inline uint32_t seconds(std::string_view text) {
    uint64_t value=0,part=0;unsigned colons=0;
    for(char c:text) {
        if(c==' ' && !value && !part)continue;
        if(c==':'){if(++colons>2 || part>UINT32_MAX)return 0;value=value*60+part;part=0;}
        else if(c>='0'&&c<='9'){part=part*10+unsigned(c-'0');if(part>UINT32_MAX)return 0;}
        else return 0;
    }
    value=value*60+part;return value<=UINT32_MAX?uint32_t(value):0;
}
inline void duration_text(uint64_t seconds,char *out,size_t capacity) {
    if(seconds>=3600)std::snprintf(out,capacity,"%llu:%02u:%02u",(unsigned long long)(seconds/3600),unsigned(seconds/60%60),unsigned(seconds%60));
    else std::snprintf(out,capacity,"%02u:%02u",unsigned(seconds/60),unsigned(seconds%60));
}
inline bool parse_video(media::json::Value value,Video& out) {
    out={};bool truncated=false;
    if(!value.get("bvid").string(out.bvid,sizeof(out.bvid),&truncated)||truncated||!video_id(out.bvid))return false;
    char raw[512]{};value.get("title").string(raw,sizeof(raw));auto title=plain_title(raw);
    // Keep complete UTF-8 code points when bounding API text.
    size_t n=std::min(title.size(),sizeof(out.title)-1);
    while(n<title.size() && n && (uint8_t(title[n])&0xc0)==0x80)--n;
    std::memcpy(out.title,title.data(),n);out.title[n]=0;
    if(!*out.title)return false;
    const auto owner=value.get("owner");
    if(!owner.get("name").string(out.author,sizeof(out.author)))value.get("author").string(out.author,sizeof(out.author));
    if(!parse_avatar(owner.get("face"),out.avatar))parse_avatar(value.get("upic"),out.avatar);
    char picture[384]{};value.get("pic").string(picture,sizeof(picture));picture_url(picture,out.pic,sizeof(out.pic),PictureSize::original);
    value.get("desc").string(out.description,sizeof(out.description));out.cid=value.get("cid").number();
    out.aid=value.get("aid").number();out.mid=owner.get("mid").number(value.get("mid").number());
    out.duration=value.get("duration").number();
    if(!out.duration){char duration[32]{};if(value.get("duration").string(duration,sizeof(duration)))out.duration=seconds(duration);}
    out.views=value.get("stat").get("view").number(value.get("play").number());
    out.danmaku=value.get("stat").get("danmaku").number(value.get("video_review").number());return true;
}
inline std::vector<Video> parse_list(media::json::Value root,bool search) {
    std::vector<Video> result;if(root.get("code").number(1))return result;
    media::json::Array list(root.get("data").get(search?"result":"list"));media::json::Value item;
    while(result.size()<24 && list.next(item)){Video video;if(parse_video(item,video))result.push_back(video);}
    return result;
}
struct Record {Video video;uint32_t position=0;};
// The firmware KV backend accepts 960 bytes per value, including framing
// on some older Hosts. Leave room for the wire record and key.
inline constexpr size_t library_budget=920;
struct SearchHistory {
    std::vector<std::string> terms;
    void put(std::string_view term) {
        if(term.empty()||term.size()>191)return;
        terms.erase(std::remove(terms.begin(),terms.end(),term),terms.end());
        terms.insert(terms.begin(),std::string(term));if(terms.size()>8)terms.resize(8);
    }
    std::vector<uint8_t> encode() const {
        std::vector<uint8_t> bytes{'B','S','H','2',0,0,0,0};
        for(const auto& term:terms){
            if(bytes.size()+term.size()+1>library_budget)break;
            bytes.insert(bytes.end(),term.begin(),term.end());
            bytes.push_back(0);++bytes[4];
        }
        return bytes;
    }
    bool decode(const uint8_t *data,size_t size) {
        if(!data||size<8||data[4]>8||data[5]||data[6]||data[7])return false;
        const bool fixed=!std::memcmp(data,"BSH1",4);
        if(fixed?size!=8+data[4]*192u:std::memcmp(data,"BSH2",4)!=0)return false;
        std::vector<std::string> next;
        size_t at=8;
        for(unsigned i=0;i<data[4];++i){
            const char* value=reinterpret_cast<const char*>(data+at);
            auto *end=static_cast<const char*>(std::memchr(value,0,std::min<size_t>(192,size-at)));
            if(!end||end==value)return false;
            std::string term(value,end);
            if(std::find(next.begin(),next.end(),term)!=next.end())return false;
            at+=fixed?192:term.size()+1;
            next.push_back(std::move(term));
        }
        if(at!=size)return false;
        terms=std::move(next);return true;
    }
};

// Archive thumbnails normally consist of one shard digit, a 40-hex-digit
// object id and an extension. Unknown long URLs are expendable cache hints.
inline void encode_cover(uint8_t* out,std::string_view url) {
    if(url.size()<32){std::memcpy(out,url.data(),url.size());return;}
    constexpr std::string_view prefix="https://i",path=".hdslb.com/bfs/archive/";
    if(!url.starts_with(prefix))return;
    url.remove_prefix(prefix.size());
    if(url.empty()||url[0]<'0'||url[0]>'9'||!url.substr(1).starts_with(path))return;
    const auto shard=url[0];
    url.remove_prefix(1+path.size());
    if(url.size()<40)return;
    const auto ext=url.substr(40);
    if(ext!=".jpg"&&ext!=".png"&&ext!=".webp")return;
    uint8_t id[20]{};
    for(size_t i=0;i<40;++i){
        const char c=url[i];
        const int n=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:-1;
        if(n<0)return;
        id[i/2]=uint8_t(id[i/2]*16+n);
    }
    out[0]=255;out[1]=shard;out[2]=ext==".jpg"?1:ext==".png"?2:3;
    std::memcpy(out+3,id,sizeof(id));
}
inline bool decode_cover(const uint8_t* in,Video& video){
    if(*in!=255){
        if(!std::memchr(in,0,32))return false;
        std::memcpy(video.pic,in,32);return true;
    }
    if(in[1]<'0'||in[1]>'9'||!in[2]||in[2]>3)return false;
    constexpr char hex[]="0123456789abcdef";
    char name[41]{};
    for(unsigned i=0;i<20;++i){name[2*i]=hex[in[3+i]>>4];name[2*i+1]=hex[in[3+i]&15];}
    std::snprintf(video.pic,sizeof(video.pic),"https://i%c.hdslb.com/bfs/archive/%s.%s",in[1],name,
        in[2]==1?"jpg":in[2]==2?"png":"webp");
    return true;
}
struct Library {
    static constexpr unsigned capacity=6,record_bytes=152;
    static_assert(8+capacity*record_bytes<=library_budget);
    std::vector<Record> records;
    const Record *find(const char *id) const {for(auto& r:records)if(!std::strcmp(id,r.video.bvid))return &r;return nullptr;}
    bool erase(const char *id) {
        auto it=std::find_if(records.begin(),records.end(),[&](auto& r){return !std::strcmp(id,r.video.bvid);});
        if(it==records.end())return false;records.erase(it);return true;
    }
    void put(const Video& video,uint32_t position=0) {
        if(!video_id(video.bvid))return;erase(video.bvid);records.insert(records.begin(),Record{video,position});
        if(records.size()>capacity)records.resize(capacity);
    }
    std::vector<uint8_t> encode() const {
        std::vector<uint8_t> bytes(8+records.size()*record_bytes);std::memcpy(bytes.data(),"BLY3",4);bytes[4]=uint8_t(records.size());
        auto put32=[](uint8_t *p,uint32_t v){for(unsigned i=0;i<4;++i)p[i]=uint8_t(v>>(8*i));};
        auto text=[](uint8_t *p,const char *s,size_t n){size_t count=std::min(std::strlen(s),n-1);while(count && (uint8_t(s[count])&0xc0)==0x80)--count;std::memcpy(p,s,count);};
        for(unsigned i=0;i<records.size();++i){auto *p=bytes.data()+8+i*record_bytes;auto& r=records[i];
            std::memcpy(p,r.video.bvid,13);put32(p+13,r.video.duration);put32(p+17,r.position);
            text(p+21,r.video.title,64);text(p+85,r.video.author,27);encode_cover(p+112,r.video.pic);
            for(unsigned j=0;j<8;++j)p[144+j]=uint8_t(r.video.cid>>(8*j));}
        return bytes;
    }
    bool decode(const uint8_t *data,size_t size) {
        if(!data||size<8||data[4]>capacity||data[5]||data[6]||data[7])return false;
        const bool compact=!std::memcmp(data,"BLY3",4);
        const bool v2=!std::memcmp(data,"BLY2",4);
        if(!compact&&!v2&&std::memcmp(data,"BLY1",4))return false;
        const size_t stride=compact?record_bytes:v2?301:293;
        if(size!=8+data[4]*stride)return false;
        const auto get32=[](const uint8_t *p){return uint32_t(p[0])|(uint32_t(p[1])<<8)|(uint32_t(p[2])<<16)|(uint32_t(p[3])<<24);};
        std::vector<Record> next;
        for(unsigned i=0;i<data[4];++i){
            const auto *p=data+8+i*stride;
            const size_t title_bytes=compact?64:96,author_bytes=compact?27:48;
            if(p[12]||!video_id({reinterpret_cast<const char*>(p),12})||
               !std::memchr(p+21,0,title_bytes)||!std::memchr(p+21+title_bytes,0,author_bytes))return false;
            Record r{};
            std::memcpy(r.video.bvid,p,13);r.video.duration=get32(p+13);r.position=get32(p+17);
            std::memcpy(r.video.title,p+21,title_bytes);
            std::memcpy(r.video.author,p+21+title_bytes,author_bytes);
            if(compact) {
                if(!decode_cover(p+112,r.video))return false;
            }else{
                if(!std::memchr(p+165,0,128))return false;
                std::memcpy(r.video.pic,p+165,128);
            }
            if(v2||compact)for(unsigned j=0;j<8;++j)r.video.cid|=uint64_t(p[stride-8+j])<<(8*j);
            if(!*r.video.title || std::any_of(next.begin(),next.end(),[&](auto& q){return !std::strcmp(q.video.bvid,r.video.bvid);}))return false;
            next.push_back(r);}
        records=std::move(next);return true;
    }
};
}
