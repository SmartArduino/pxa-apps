// SPDX-License-Identifier: MIT
#pragma once
#include "catalog.hpp"
#include "cover_policy.hpp"
#include "pxa_http.h"
#include "pxa_image_decode.h"
#include "pxa_fs.h"
#include "pxa_log.h"
#include <utility>
namespace bili {
// Private direct-mapped disk cache: 32 slots, <= 4 MiB. The committed header
// binds each slot to its URL; interrupted writes never become cache hits.
class Covers {
    struct Entry {
        char url[320]{};
        uint64_t image=0,touched=0,retry=0,cache_key=0,legacy_key=0;
        unsigned priority=0;
        uint16_t path_size=0;
        PictureSize size=PictureSize::original;
        bool disk_miss=false,stream_only=false;
    };
    // Leave Assets handles available for the rest of the UI.
    static constexpr unsigned cover_slots=16,avatar_slots=12;
    std::array<Entry,cover_slots+avatar_slots> entries{};
    enum class Phase {idle,cache_open,cache_header,headers,write_open,write_header,copy,seek_commit,commit,decode,ready};
    Phase phase=Phase::idle;
    uint64_t sequence=0xb1200000,open_token=0,decode_token=0,file_token=0,source=0,file=0,deadline=0,key=0;
    uint64_t now=0,used_clock=0,ready_image=0;CoverPolicy policy;
    int active=-1;bool from_disk=false,cache_write_disabled=false,fetched=false;
    unsigned next_priority=0;
    uint8_t packet[2048]{},headers[2048]{},chunk[8192]{},stamp[16]{};
    size_t pending=0,offset=0,total=0;
    char path[48]{};
    static constexpr pxa_image_decode_options_t options{320,180,57600,131072,3};
    static constexpr pxa_image_decode_options_t avatar_options{64,64,4096,32768,3};
    const pxa_image_decode_options_t& decode_options() const {
        return active>=0&&entries[active].size==PictureSize::avatar?avatar_options:options;
    }
    static uint64_t hash(const char *s){uint64_t h=14695981039346656037ull;while(*s)h=(h^uint8_t(*s++))*1099511628211ull;return h;}
    void cancel_active() {
        for(auto token:{open_token,decode_token,file_token})if(token)pxa_cancel(token);
        if(source)pxa_close_handle(source);if(file)pxa_close_handle(file);
        if(ready_image)pxa_close_handle(ready_image);
        ready_image=0;
        open_token=decode_token=file_token=source=file=0;active=-1;phase=Phase::idle;pending=offset=total=0;fetched=false;
    }
    void fail(bool network=true) {
        char line[96];std::snprintf(line,sizeof(line),"BILLY_COVER failed phase=%u network=%u",unsigned(phase),unsigned(network));pxa_log_write(PXA_LOG_LEVEL_INFO,line);
        uint64_t retry=policy.fail(now,network);
        if(active>=0)entries[active].retry=retry;
        cancel_active();
    }
    void decode(bool cached) {
        from_disk=cached;phase=Phase::decode;decode_token=++sequence;
        uint64_t input=cached?file:source;
        if(pxa_image_decode(decode_token,input,cached?PXA_IMAGE_SOURCE_FILE:PXA_IMAGE_SOURCE_STREAM,decode_options(),nullptr)){decode_token=0;fail(!cached);}
    }
    void cache_path(uint64_t hash) {
        key=hash;
        std::snprintf(path,sizeof(path),"billy-cover-%02u.bin",unsigned(key%32));
    }
    void disk_miss() {
        if(file){pxa_close_handle(file);file=0;}
        const auto& entry=entries[active];
        if(entry.legacy_key&&key==entry.cache_key&&entry.legacy_key!=entry.cache_key){
            cache_path(entry.legacy_key);
            try_disk();
        }else phase=Phase::idle;
    }
    void try_disk() {
        file_token=++sequence;phase=Phase::cache_open;
        if(pxa_fs_request_open(file_token,path,std::strlen(path),PXA_FS_OPEN_READ)){
            file_token=0;
            if(fetched)fail(false);else disk_miss();
        }
    }
    void mark_header(uint32_t bytes) {std::memcpy(stamp,"BIC1",4);pxa_store_u64(stamp+4,key);pxa_store_u32(stamp+12,bytes);}
    void network(uint64_t permission) {
        if(!policy.admit(now))return;
        cache_path(entries[active].cache_key);
        pxa_net_header_t h[]={{"Referer",7,reinterpret_cast<const uint8_t*>("https://www.bilibili.com/"),25},
            {"User-Agent",10,reinterpret_cast<const uint8_t*>("Mozilla/5.0"),11}};
        const char *wanted[]={"Content-Type","Retry-After"};const uint16_t sizes[]={12,11};
        auto r=pxa_http_request_defaults();r.url=entries[active].url;r.url_size=std::strlen(r.url);r.permission_handle=permission;
        r.headers=h;r.header_count=2;r.wanted_headers=wanted;r.wanted_header_sizes=sizes;r.wanted_header_count=2;
        r.buffer_bytes=entries[active].size==PictureSize::avatar?4096:sizeof(chunk);r.header_bytes=2048;r.max_body_bytes=decode_options().max_encoded_bytes;r.timeout_ms=15000;
        fetched=true;open_token=++sequence;phase=Phase::headers;deadline=now+25000;
        pxa_log_write(PXA_LOG_LEVEL_DEBUG,"BILLY_COVER network fetch");
        if(pxa_http_open(open_token,&r,packet,sizeof(packet))){open_token=0;fail();}
    }
public:
    void begin(){next_priority=0;for(auto& e:entries)e.priority=0;}
    uint64_t want(const char *picture,PictureSize size,bool enqueue,bool persist=true) {
        const auto path=picture_path(picture);
        if(path.empty())return 0;
        const bool avatar=size==PictureSize::avatar;
        const unsigned first=avatar?cover_slots:0,last=avatar?entries.size():cover_slots;
        for(unsigned i=first;i<last;++i)if(auto& e=entries[i];e.size==size&&std::string_view(e.url+8,e.path_size)==path){
            if(enqueue&&!e.priority)e.priority=++next_priority;
            if(enqueue||e.image)e.touched=++used_clock;
            return e.image;
        }
        if(!enqueue)return 0;
        char url[320];
        if(!picture_url(picture,url,sizeof(url),size))return 0;
        int chosen=-1;
        for(unsigned i=first;i<last;++i){auto& e=entries[i];if(!*e.url){chosen=i;break;}
            if(!e.priority&&int(i)!=active&&(chosen<0||e.touched<entries[chosen].touched))chosen=i;}
        if(chosen>=0){
            auto& e=entries[chosen];
            if(e.image)pxa_close_handle(e.image);
            e={};std::memcpy(e.url,url,std::strlen(url)+1);
            e.stream_only=avatar||!persist;e.disk_miss=e.stream_only;e.size=size;e.path_size=path.size();
            e.priority=++next_priority;e.touched=++used_clock;e.cache_key=hash(url);
            // Reuse one valid larger cache entry after upgrading; new downloads are small.
            if(size==PictureSize::small&&picture_url(picture,url,sizeof(url),PictureSize::regular))e.legacy_key=hash(url);
        }
        return 0;
    }
    void pause_network(){if(source||open_token)cancel_active();}
    void stop(){cancel_active();for(auto& e:entries){if(e.image)pxa_close_handle(e.image);e={};}}
    bool event(const pxa_event_t& event) {
        const bool own=event.token>0xb1200000&&event.token<=sequence;
        if(event.service==PXA_FS_SERVICE&&event.opcode==PXA_FS_OPEN&&own){
            pxa_fs_open_result_t r{};bool valid=pxa_fs_parse_open(&event,event.token,&r);
            if(event.token!=file_token){if(r.handle)pxa_close_handle(r.handle);return true;}
            file_token=0;
            if(!valid||r.status){if(r.handle)pxa_close_handle(r.handle);
                if(phase==Phase::write_open){cache_write_disabled=true;decode(false);}
                else if(fetched)fail(false);
                else disk_miss();}
            else{file=r.handle;phase=phase==Phase::write_open?Phase::write_header:Phase::cache_header;}return true;
        }
        if(event.service==PXA_FS_SERVICE&&event.opcode==PXA_FS_SEEK&&event.token==file_token&&file_token){
            pxa_fs_seek_result_t r{};bool ok=pxa_fs_parse_seek(&event,file_token,&r);file_token=0;
            if(!ok||r.status){fail(false);return true;}mark_header(total);phase=Phase::commit;return true;
        }
        if(own&&event.service==PXA_NET_SERVICE&&event.opcode==PXA_HTTP_OPEN){
            pxa_http_open_result_t r{};bool ok=pxa_http_parse_open(&event,event.token,&r);
            if(event.token!=open_token){if(r.handle)pxa_close_handle(r.handle);return true;}
            open_token=0;
            if(!ok||r.status){if(r.handle)pxa_close_handle(r.handle);fail();}else source=r.handle;return true;
        }
        if(event.service==PXA_ASSETS_SERVICE&&event.opcode==PXA_ASSETS_DECODE_IMAGE&&own){
            pxa_image_decode_result_t r{};bool ok=pxa_image_decode_parse(&event,event.token,PXA_ASSETS_DECODE_IMAGE,0,decode_options(),&r);
            if(event.token!=decode_token){if(r.handle)pxa_close_handle(r.handle);return true;}decode_token=0;
            if(!ok||r.status){if(r.handle)pxa_close_handle(r.handle);
                if(from_disk&&!fetched)disk_miss();
                else fail(!from_disk);}
            else{ready_image=r.handle;phase=Phase::ready;}
            return true;
        }
        return false;
    }
    uint64_t pump(uint64_t time,uint64_t permission,bool enabled,bool network_allowed) {
        advance(time,permission,enabled,network_allowed);
        return std::exchange(published_image,0);
    }
private:
    uint64_t published_image=0;
    void advance(uint64_t time,uint64_t permission,bool enabled,bool network_allowed) {
        now=time;if(!enabled){cancel_active();return;}
        if(active>=0&&!entries[active].priority)cancel_active();
        if(phase==Phase::ready){
            entries[active].image=published_image=ready_image;
            ready_image=0;
            if(fetched)policy.failures=0;
            cancel_active();
            return;
        }
        if(active>=0&&phase!=Phase::idle&&now>deadline){fail(fetched&&!from_disk);return;}
        const bool can_fetch=network_allowed&&permission&&policy.ready(now);
        if(active<0){
            for(unsigned i=0;i<entries.size();++i){
                const auto& e=entries[i];
                if(!e.priority||e.image||e.retry>now||(e.disk_miss&&!can_fetch))continue;
                if(active<0||e.priority<entries[active].priority)active=i;
            }
            if(active<0)return;
            auto& e=entries[active];cache_path(e.cache_key);
            deadline=now+25000;from_disk=false;
            if(!e.disk_miss)try_disk();
        }
        if(active<0)return;
        if(phase==Phase::idle){
            entries[active].disk_miss=true;
            if(can_fetch)network(permission);
            else cancel_active();
            return;
        }
        if(phase==Phase::cache_header){
            int n=pxa_io(file,PXA_FS_IO_READ,stamp,sizeof(stamp));if(n==PXA_STATUS_WOULD_BLOCK)return;
            bool valid=n==16&&!std::memcmp(stamp,"BIC1",4)&&pxa_load_u64(stamp+4)==key&&pxa_load_u32(stamp+12)>0&&pxa_load_u32(stamp+12)<=options.max_encoded_bytes;
            if(valid){if(!fetched)pxa_log_write(PXA_LOG_LEVEL_DEBUG,"BILLY_COVER disk hit");decode(true);}
            else disk_miss();
            return;
        }
        if(phase==Phase::headers&&source){
            int n=pxa_http_read_response(source,headers,sizeof(headers));if(n==PXA_STATUS_WOULD_BLOCK)return;
            pxa_http_response_t r{};if(n<0||!pxa_http_parse_response(headers,n,&r)){fail();return;}
            if(r.status_code!=200){
                if(entries[active].size==PictureSize::avatar&&(r.status_code==404||r.status_code==410)){
                    entries[active].retry=now+300000;
                    cancel_active();
                    return;
                }
                uint64_t retry=r.status_code==429||r.status_code==403?60000:15000;
                size_t at=0;pxa_net_header_t h{};while(pxa_http_header_next(&r,&at,&h))if(pxa_http_header_equal(h.name,h.name_size,"Retry-After",11)){
                    retry=CoverPolicy::retry_after({reinterpret_cast<const char*>(h.value),h.value_size},retry);}

                policy.defer(now+retry);fail();return;}
            const bool avatar=entries[active].size==PictureSize::avatar;
            if(r.body_length_known&&r.body_length>decode_options().max_encoded_bytes){fail(!avatar);return;}
            if(cache_write_disabled||entries[active].stream_only){decode(false);return;}
            file_token=++sequence;phase=Phase::write_open;mark_header(0);
            if(pxa_fs_request_open(file_token,path,std::strlen(path),
                                   PXA_FS_OPEN_READ|PXA_FS_OPEN_WRITE|PXA_FS_OPEN_CREATE|PXA_FS_OPEN_TRUNCATE)){
                file_token=0;cache_write_disabled=true;decode(false);
            }
            return;
        }
        if(phase==Phase::write_header||phase==Phase::commit){
            int n=pxa_io(file,PXA_FS_IO_WRITE,stamp,sizeof(stamp));if(n==PXA_STATUS_WOULD_BLOCK)return;
            if(n!=16){cache_write_disabled=true;fail(false);return;}
            // The committed header leaves the read/write handle at the image.
            if(phase==Phase::commit){entries[active].disk_miss=false;decode(true);}
            else phase=Phase::copy;return;
        }
        if(phase==Phase::copy){
            if(pending){
                int n=pxa_io(file,PXA_FS_IO_WRITE,chunk+offset,pending-offset);
                if(n==PXA_STATUS_WOULD_BLOCK)return;
                if(n<=0||size_t(n)>pending-offset){cache_write_disabled=true;fail(false);return;}
                offset+=n;if(offset<pending)return;pending=offset=0;
            }
            int n=pxa_http_read(source,chunk,sizeof(chunk));
            if(n==PXA_STATUS_WOULD_BLOCK)return;
            if(n<0||total+std::max(n,0)>options.max_encoded_bytes){fail();return;}
            if(n){total+=n;pending=n;return;}
            pxa_close_handle(source);source=0;if(!total){fail();return;}
            file_token=++sequence;phase=Phase::seek_commit;
            if(pxa_fs_request_seek(file_token,file,0,PXA_FS_SEEK_START)){file_token=0;fail(false);}
        }
    }
};
}
