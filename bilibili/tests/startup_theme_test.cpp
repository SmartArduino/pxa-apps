// SPDX-License-Identifier: MIT
// Link against the app's main.cpp, nal_zbb.cpp and qrcodegen.c.
#include "pxa_canvas.h"
#include "pxa_window.h"
#include <array>
#include <cassert>
#include <cstring>
#include <vector>

extern "C" int32_t pxa_app_start(const uint8_t*,uint32_t);
extern "C" int32_t pxa_app_on_event(const uint8_t*,uint32_t);

static unsigned frames,transactions,windows,keyboard_opens;
static uint64_t request;
static uint32_t stream_request,stream_writes,stream_closes;
static constexpr uint64_t stream_handle=UINT64_C(0x1122334455667788);
static uint32_t frame_background,bar_background;
static bool reject_request,accent_visible;
static std::vector<uint8_t> commands;
constexpr uint32_t custom_accent=0x4d91cdff;
extern "C" int32_t pxa_call(uint32_t route,uint64_t token,const uint8_t* data,uint32_t size){
    const auto service=route&0xffffu,op=route>>16;
    if(service==PXA_WINDOW_SERVICE && op==PXA_WINDOW_CONFIGURE && size==41){
        ++windows;
        bar_background=pxa_load_u32(data+29);
        assert(bar_background==pxa_load_u32(data+37));
    }
    if(service==PXA_CORE_SERVICE && op==PXA_CORE_CLOSE_HANDLE && size==8 &&
       pxa_load_u64(data)==stream_handle)++stream_closes;
    if(service!=PXA_UI_SERVICE)return 0;
    if(op==PXA_UI_CANVAS_STREAM_OPEN){
        assert(size==12&&pxa_load_u32(data+8)==2);
        stream_request=pxa_load_u32(data);
    }
    if(op==12){
        assert(size==12&&pxa_load_u32(data)==PXA_UI_PRIMARY_SURFACE&&pxa_load_u32(data+4)==30&&data[8]==1);
        ++keyboard_opens;
    }
    if(op==PXA_UI_THEME_GET){request=token;return reject_request?PXA_STATUS_UNSUPPORTED:0;}
    if(op==PXA_UI_TX_BEGIN)++transactions;
    if(op==PXA_UI_CANVAS_BEGIN)commands.clear();
    if(op==PXA_UI_CANVAS_WRITE){
        assert(size>=12);
        commands.insert(commands.end(),data+12,data+size);
    }
    if(op==PXA_UI_CANVAS_PRESENT){
        assert(commands.size()>=32 && commands[0]==PXA_CANVAS_DRAW_RECT);
        frame_background=pxa_load_u32(commands.data()+20);accent_visible=false;
        for(size_t at=0;at<commands.size();){
            assert(commands.size()-at>=4);
            size_t length=pxa_load_u16(commands.data()+at+2);
            assert(length<=commands.size()-at-4);
            if(commands[at]==PXA_CANVAS_DRAW_RECT && length==28 &&
               pxa_load_u32(commands.data()+at+20)==custom_accent)accent_visible=true;
            at+=4+length;
        }
        ++frames;
    }
    return 0;
}
extern "C" int32_t pxa_io(uint64_t h,uint32_t op,uint8_t* data,uint32_t size){
    if(h!=stream_handle)return PXA_STATUS_WOULD_BLOCK;
    assert(op==2&&size);
    if(++stream_writes>1)return PXA_STATUS_WOULD_BLOCK;
    commands.assign(data,data+size);
    return int32_t(size);
}

static void event(uint16_t service,uint16_t op,uint64_t token,const uint8_t* payload,size_t length){
    std::array<uint8_t,128> packet{};
    uint32_t bytes=0;
    assert(pxa_build_message(packet.data(),packet.size(),service,op,token,payload,length,&bytes));
    pxa_app_on_event(packet.data(),bytes);
}
static void theme(uint32_t generation,bool dark,bool notification,uint32_t background){
    std::array<uint8_t,4+PXA_UI_THEME_WIRE_BYTES> value{};
    auto *theme=value.data()+4;
    pxa_store_u32(theme,generation);
    theme[4]=dark?PXA_UI_COLOR_SCHEME_DARK:PXA_UI_COLOR_SCHEME_LIGHT;
    for(unsigned i=0;i<PXA_UI_THEME_COLOR_COUNT;++i)pxa_store_u32(theme+8+4*i,0x837261ff);
    pxa_store_u32(theme+8+4*PXA_UI_THEME_BACKGROUND,background);
    pxa_store_u32(theme+8+4*PXA_UI_THEME_PRIMARY,custom_accent);
    for(unsigned i=0;i<PXA_UI_THEME_FONT_COUNT;++i)pxa_store_u16(theme+48+2*i,16);
    if(notification)event(PXA_UI_SERVICE,PXA_UI_THEME_CHANGED,0,theme,PXA_UI_THEME_WIRE_BYTES);
    else event(PXA_UI_SERVICE,PXA_UI_THEME_GET,request,value.data(),value.size());
}
static void controller(uint32_t buttons) {
    std::array<uint8_t,32> payload{};
    pxa_store_u32(payload.data(),PXA_UI_PRIMARY_SURFACE);
    pxa_store_u32(payload.data()+4,1);
    pxa_store_u32(payload.data()+8,1);
    pxa_store_u16(payload.data()+12,PXA_UI_EVENT_CONTROLLER_STATE_KIND);
    payload[25]=1;
    pxa_store_u32(payload.data()+28,buttons);
    event(PXA_UI_SERVICE,PXA_UI_EVENT,0,payload.data(),payload.size());
}
int main(int argc,char** argv){
    const char *mode=argc>1?argv[1]:"dark";
    reject_request=!std::strcmp(mode,"unsupported");
    // Supply the same start-environment records as the Host, including dark mode
    // for the compatibility paths where a palette cannot be obtained.
    std::array<uint8_t,128> config{};
    size_t at=4;
    for(uint16_t tag=1;tag<=11;++tag){
        uint16_t length=tag==6?16:tag==7||tag==8?1:tag==9||tag==10?8:4;
        pxa_store_u16(config.data()+at,tag);pxa_store_u16(config.data()+at+2,length);
        auto *value=config.data()+at+4;
        if(tag==7)value[0]=PXA_UI_COLOR_SCHEME_DARK;
        else if(tag<=5)pxa_store_u32(value,tag==1?1:tag==2?320:tag==3?480:65536);
        at+=4+length;
    }
    pxa_store_u16(config.data(),PXA_UI_CONFIG_ENVIRONMENT);pxa_store_u16(config.data()+2,at-4);
    pxa_app_start(config.data(),at);
    assert(request);
    if(reject_request){assert(frames==1&&windows==1&&bar_background==frame_background&&frame_background==0x14181dff);return 0;}
    event(PXA_UI_SERVICE,PXA_UI_SURFACE_READY,0,nullptr,0);
    assert(!frames&&!transactions&&!windows);
    if(!std::strcmp(mode,"error")){
        uint8_t status[4];pxa_store_u32(status,PXA_STATUS_UNSUPPORTED);
        event(PXA_UI_SERVICE,PXA_UI_THEME_GET,request,status,sizeof(status));
        assert(frames==1&&windows==1&&bar_background==frame_background&&frame_background==0x14181dff);
        theme(1,true,true,0x30323aff);
        assert(frames==2&&windows==2&&bar_background==0x30323aff&&frame_background==bar_background);
        return 0;
    }
    const bool dark=std::strcmp(mode,"light")!=0;
    const bool changed_first=!std::strcmp(mode,"notification-first");
    const auto first=dark?0x121b22ffu:0xf3ecd9ffu;
    theme(2,dark,changed_first,first);
    assert(frames==1&&windows==1&&frame_background==first&&bar_background==first&&accent_visible);
    assert(stream_request);
    const auto stale=stream_request;
    if(changed_first)theme(1,!dark,false,0xfe00feff);
    theme(2,dark,true,first);
    assert(frames==1&&windows==1);
    theme(3,!dark,true,0x748291ff);
    assert(frames==2&&windows==2&&frame_background==0x748291ff&&bar_background==frame_background);
    if(!std::strcmp(mode,"stream")){
        auto ready=[](uint32_t id){
            uint8_t payload[16]{};
            pxa_store_u32(payload,id);pxa_store_u64(payload+4,stream_handle);
            event(PXA_UI_SERVICE,PXA_UI_CANVAS_STREAM_READY,0,payload,sizeof(payload));
        };
        assert(stale!=stream_request);
        ready(stale);assert(stream_closes==1);
        ready(stream_request);
        controller(PXA_CONTROLLER_RIGHT);
        assert(frames==3&&stream_writes==1&&stream_closes==1);
        controller(0);controller(PXA_CONTROLLER_LEFT);
        assert(frames==4&&stream_writes==2&&stream_closes==2);
        controller(0);controller(PXA_CONTROLLER_RIGHT);
        assert(frames==5&&stream_writes==2);
    }
    if (!std::strcmp(mode,"controller")) {
        controller(PXA_CONTROLLER_A); // Open Search from the empty Home page.
        controller(PXA_CONTROLLER_A);
        assert(!keyboard_opens);
        controller(0);
        controller(PXA_CONTROLLER_A); // Open the mounted search input.
        assert(keyboard_opens==1);
        controller(PXA_CONTROLLER_A);
        assert(keyboard_opens==1);
        controller(0);
        controller(PXA_CONTROLLER_B);
    }
}
