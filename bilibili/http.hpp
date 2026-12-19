// SPDX-License-Identifier: MIT
#pragma once
#include "pxa_http.h"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <string_view>
#include <string>
namespace bili {
struct Http {
    uint64_t token=0,handle=0,deadline=0;
    std::string response_cookies;bool capture_cookies=false;
    size_t used=0,limit=0,transport_limit=0;
    uint64_t start=0,range_total=0;
    unsigned status=0;
    bool active=false,done=false,failed=false,have_headers=false,ranged=false;
    // A media sample at the start of a paged range still has room for its
    // synchronous Host I/O header. The padding is outside HTTP byte offsets.
    static constexpr size_t headroom=16;
    uint8_t* data() { return body ? body.get()+headroom : nullptr; }
    const uint8_t* data() const { return body ? body.get()+headroom : nullptr; }
    size_t body_capacity() const { return capacity; }
    void release_body() { body.reset(); capacity=used=0; }
    void discard_cached_prefix(size_t bytes) {
        if (active || done || failed || bytes>=used) return;
        const size_t remaining=used-bytes;
        if (bytes) std::memmove(data(),data()+bytes,remaining);
        used=limit=remaining;start+=bytes;
        if (auto* resized=static_cast<uint8_t*>(std::realloc(body.get(),remaining+headroom))) {
            body.release();body.reset(resized);capacity=remaining;
        }
    }
    void accept_body(Http& source) {
        cancel();
        body=std::move(source.body);
        capacity=source.capacity; used=source.used; limit=source.limit; transport_limit=source.transport_limit; start=source.start;
        range_total=source.range_total;
        token=source.token; handle=source.handle; deadline=source.deadline;
        status=source.status; have_headers=source.have_headers; ranged=source.ranged;
        active=source.active; done=source.done; failed=source.failed;
        capture_cookies=source.capture_cookies; response_cookies=std::move(source.response_cookies);
        source.token=source.handle=0;
        source.capacity=source.used=0;
        source.active=source.done=false;
    }
    void cancel() {
        retry_at=0;
        if (token) pxa_cancel(token); if (handle) pxa_close_handle(handle);
        token=handle=0; active=done=failed=false;
    }
    bool begin(uint64_t id,const char *url,uint64_t permission,uint64_t now,
        size_t bytes=65536,bool range=false,uint64_t offset=0,const char *cookie=nullptr,const char *referer=nullptr,
        uint32_t timeout_ms=60000,int32_t *submit_status=nullptr,size_t prefix_limit=0) {
        if (submit_status) *submit_status=PXA_STATUS_INVALID_ARGUMENT;
        if (!url || !*url || std::strlen(url)>2048 || bytes>4*1024*1024 || !bytes || bytes-1>UINT64_MAX-offset) return false;
        cancel();
        if (range && bytes>capacity) {
            // The request is replacing the old window. Release it before
            // allocating the exact new size in bounded guest memory.
            release_body();
            body.reset(static_cast<uint8_t*>(std::malloc(bytes+headroom)));
            if (!body) {
                if (submit_status) *submit_status=PXA_STATUS_RESOURCE_LIMIT;
                return false;
            }
            capacity=bytes;
        }
        // Some metadata endpoints append large unrelated arrays. The caller
        // may finish a complete JSON subtree before downloading the suffix.
        transport_limit=bytes;
        used=0; limit=prefix_limit&&!range ? std::min(bytes,prefix_limit) : bytes; start=offset; ranged=range;range_total=0;
        have_headers=false; status=0;response_cookies.clear();
        capture_cookies=std::string_view(url).starts_with("https://passport.bilibili.com/x/passport-login/web/qrcode/poll?");
        char range_value[80]; std::snprintf(range_value,sizeof(range_value),"bytes=%llu-%llu",
            (unsigned long long)offset,(unsigned long long)(offset+bytes-1));
        auto field=[](const char *k,const char *v){return pxa_net_header_t{k,uint16_t(std::strlen(k)),
            reinterpret_cast<const uint8_t*>(v),uint16_t(std::strlen(v))};};
        // Account cookies belong only on the API origin, never media/cover URLs.
        bool authenticated=cookie && *cookie && std::string_view(url).starts_with("https://api.bilibili.com/");
        if(authenticated && (std::strlen(cookie)>1536 || std::strpbrk(cookie,"\r\n")))return false;
        pxa_net_header_t fields[]={field("User-Agent","Mozilla/5.0 (X11; Linux x86_64) AppleWebKit/537.36 Chrome/130.0.0.0 Safari/537.36"),
            field("Referer",referer?referer:"https://www.bilibili.com/"),field("Accept","*/*"),field("Range",range_value),field("Cookie",authenticated?cookie:""),field("Origin","https://space.bilibili.com")};
        const char *wanted[]={"Content-Range","Set-Cookie"}; const uint16_t wanted_sizes[]={13,10};
        auto r=pxa_http_request_defaults(); r.url=url; r.url_size=std::strlen(url); r.permission_handle=permission;
        if(authenticated && !range)fields[3]=fields[4];
        unsigned count=(range?4:3)+(authenticated?1:0);if(referer)fields[count++]=fields[5];
        r.headers=fields; r.header_count=count; r.wanted_headers=wanted; r.wanted_header_sizes=wanted_sizes;
        r.wanted_header_count=capture_cookies?2:1; r.buffer_bytes=32768; r.max_body_bytes=bytes; r.header_bytes=2048; r.timeout_ms=timeout_ms;
        token=id; deadline=now+timeout_ms+5000;
        const int32_t result=pxa_http_open(token,&r,header_packet,sizeof(header_packet));
        if (submit_status) *submit_status=result;
        if (result) { token=0; failed=done=true; return false; }
        active=true; return true;
    }
    bool shorten_received_range(size_t bytes) {
        if (active || !ranged || !have_headers || status!=206 || !bytes || bytes>=limit)
            return false;
        limit=bytes;
        used=std::min(used,limit);
        if (used==limit) failed=false;
        return true;
    }
    static bool temporary(int32_t result) {
        return result==PXA_STATUS_BUSY || result==PXA_STATUS_WOULD_BLOCK || result==PXA_STATUS_RESOURCE_LIMIT;
    }
    bool transient_failure() const {
        return !status || status==408 || status==502 || status==503 || status==504 || status==500;
    }
    const char *failure_message() const {
        if(status==403||status==410)return "播放地址已失效，请返回详情重新播放";
        if(status==429||status==412)return "站点暂时限制请求，请稍后再试";
        if(status==404)return "视频资源暂时不可用";
        if(status==200||status==206)return "媒体数据不完整，请检查网络后重试";
        return "网络连接中断，请检查 Wi-Fi 后重试";
    }
    static constexpr unsigned max_range_retries=4;
    bool has_range_prefix() const {
        return ranged && range_total && used && used<limit && have_headers && status==206;
    }
    bool can_retry_empty_prefetch() const {
        return done && ranged && !used &&
            (!status || status==206 || status==408 || status>=500);
    }
    bool can_resume_range() const {
        return !active && ranged && used<limit && capacity>=limit &&
            (!status || status==408 || status>=500 || (status==206 && have_headers));
    }
    // A transport error can arrive before Wi-Fi has an IP again. Keep done
    // set so playback can consume the prefix without replacing this window.
    bool defer_retry(uint64_t now,unsigned attempts) {
        if (!attempts || attempts>=max_range_retries || !can_resume_range()) return false;
        if (!retry_at) retry_at=now+(1500u << (attempts-1));
        return now<retry_at;
    }
    bool resume_range(uint64_t id,const char *url,uint64_t permission,uint64_t now,uint32_t timeout_ms) {
        if (!can_resume_range()) return false;
        const auto offset=start,total=range_total;
        const size_t prefix=used,bytes=limit;
        int32_t result;
        const bool started=begin(id,url,permission,now,bytes-prefix,true,offset+prefix,nullptr,nullptr,timeout_ms,&result);
        // Indexed samples still point into this window if Host admission fails.
        start=offset; used=prefix; limit=bytes; range_total=total;
        if (started) return true;
        fail();
        // done schedules the same bounded retry/backoff as a delayed open error.
        return temporary(result);
    }
    bool event(const pxa_event_t& e) {
        if (e.service!=PXA_NET_SERVICE || e.opcode!=PXA_HTTP_OPEN) return false;
        pxa_http_open_result_t r{}; if (!pxa_http_parse_open(&e,e.token,&r)) return false;
        if (e.token!=token) { if (r.handle) pxa_close_handle(r.handle); return true; }
        token=0; if (r.status) fail(); else handle=r.handle; return true;
    }
    void fail() { cancel(); failed=done=true; }
    void finish() { if (handle) pxa_close_handle(handle); handle=0; active=false; done=true; }
    void pump_with_idle(uint64_t now,uint64_t idle_ms) {
        const size_t previous=used;
        const bool had_headers=have_headers;
        pump(now);
        if (idle_ms && active && (used>previous || (!had_headers && have_headers)))
            deadline=now+idle_ms;
    }
    void pump(uint64_t now,unsigned read_steps=8) {
        if (!active) return;
        if (now>deadline) { fail(); return; } if (!handle) return;
        if (!have_headers) {
            int n=pxa_http_read_response(handle,header_packet,sizeof(header_packet)); if (n==PXA_STATUS_WOULD_BLOCK) return;
            pxa_http_response_t r{}; if (n<0 || !pxa_http_parse_response(header_packet,n,&r)) { fail(); return; }
            status=r.status_code;
            if ((!ranged && status!=200) || (ranged && status!=206)) { fail(); return; }
            if (r.body_length_known && r.body_length>(ranged?limit-used:transport_limit)) { fail(); return; }
            if (!ranged && r.body_length_known && !reserve_body(std::min(limit,size_t(r.body_length)))) {
                fail(); return;
            }
            if (ranged) {
                bool valid=false; size_t at=0; pxa_net_header_t h{};
                while (pxa_http_header_next(&r,&at,&h)) {
                    if (!pxa_http_header_equal(h.name,h.name_size,"Content-Range",13)) continue;
                    const uint8_t *p=h.value,*end=p+h.value_size;
                    if (end-p<6 || std::memcmp(p,"bytes ",6)) break;
                    p+=6;
                    auto number=[&](uint64_t& value) {
                        value=0; const uint8_t *begin=p;
                        while (p<end && *p>='0' && *p<='9') {
                            unsigned digit=*p++-'0'; if (value>(UINT64_MAX-digit)/10) return false;
                            value=value*10+digit;
                        } return p!=begin;
                    };
                    uint64_t first=0,last=0,total=0;
                    if (!number(first) || p==end || *p++!='-' || !number(last) || p==end || *p++!='/' ||
                        !number(total) || p!=end || first!=start+used || last<first || last-first>=limit-used || total<=last ||
                        (range_total && total!=range_total) ||
                        (r.body_length_known && r.body_length!=last-first+1)) break;
                    range_total=total; valid=true; break;
                }
                if (!valid) { fail(); return; }
            }
            if(capture_cookies){size_t at=0;pxa_net_header_t h{};while(pxa_http_header_next(&r,&at,&h)){
                if(!pxa_http_header_equal(h.name,h.name_size,"Set-Cookie",10))continue;
                std::string_view value(reinterpret_cast<const char*>(h.value),h.value_size);value=value.substr(0,value.find(';'));
                if(!(value.starts_with("SESSDATA=")||value.starts_with("bili_jct=")||value.starts_with("DedeUserID=")))continue;
                if(response_cookies.size()+value.size()+2>1024){fail();return;}response_cookies+=value;response_cookies+=';';}}
            have_headers=true;
        }
        for (unsigned work=0;work<read_steps;++work) {
            if ((ranged || limit<transport_limit) && used==limit) { finish(); return; }
            const size_t room=limit-used;
            const size_t count=std::min({size_t(16384),room,capacity-used});
            // A chunked response can end exactly at capacity. Read ahead in
            // scratch before reserving more, including the EOF/overflow probe.
            const size_t request=count ? count : std::max<size_t>(1,std::min(room,sizeof(header_packet)));
            int n=pxa_http_read(handle,count ? data()+used : header_packet,request);
            if (n==PXA_STATUS_WOULD_BLOCK) return;
            if (n<0 || size_t(n)>request || size_t(n)>room) { fail(); return; }
            if (!n) { finish(); return; }
            if (!count) {
                const size_t next=std::min(limit,std::max(used+size_t(n),2*capacity));
                if (!reserve_body(next)) { fail(); return; }
                std::memcpy(data()+used,header_packet,size_t(n));
            }
            used+=size_t(n);
        }
    }
private:
    // Billy processes one guest callback at a time. Request serialization and
    // response header parsing both finish before control leaves that callback.
    static inline uint8_t header_packet[4096];
    bool reserve_body(size_t bytes) {
        if (bytes<=capacity) return true;
        auto* resized=static_cast<uint8_t*>(std::realloc(body.get(),bytes+headroom));
        if (!resized) return false;
        body.release(); body.reset(resized); capacity=bytes;
        return true;
    }
    uint64_t retry_at=0;
    std::unique_ptr<uint8_t,decltype(&std::free)> body{nullptr,&std::free};
    size_t capacity=0;
};
}
