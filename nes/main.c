/* PXA NES frontend. GPL-2.0-or-later. */
#include "core.h"
#include "../common/emulator/frame_input.h"
#ifndef NES_APP_VERSION
#define NES_APP_VERSION "development"
#endif
#include "state_snapshot.h"
#include "audio_fifo.h"
#include "controls.h"
#include "video_renderer.h"
#include "scheduler.h"
#include "pacer.h"
#include "font8x8.h"
#include "ui_font.h"
#include "ui_strings.h"
#include "pxa.h"
#include "pxa_audio.h"
#include "../common/emulator/audio_preferences.h"
#include "pxa_assets.h"

#include "pxa_clock.h"
#include "pxa_fs_roots.h"
#include "../common/emulator/rom_names.h"
#include "../common/rom/pxa_rom_source.h"
#include "pxa_game_render_compute.h"
#include "pxa_permission.h"
#include "pxa_surface.h"
#include "pxa_ui.h"
#include "../common/emulator/menu_focus.h"
#include "../common/emulator/library_folder.h"
#include "pxa_window.h"
#include "../common/pxa_landscape.h"
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ctype.h>

enum { T_MENU_THEME = 190 };
enum { T_SURFACE=1,T_LAYER,T_ROOT,T_DIR,T_ENTRY,T_ROM,T_SAVE_READ,
       T_SAVE_WRITE,T_SAVE_REPLACE,T_AUDIO_PERMISSION,T_AUDIO_OPEN,T_AUDIO_GAIN,
       T_LIMITS,T_CONFIGURE,T_WINDOW,T_MKDIR,T_ASSET,T_STATS,T_RASTER,T_MEDIA_PATH };
enum { MENU, LOADING, PLAYING, PAUSED, ERROR_SCREEN, STATES };
static uint16_t frames[2][NES_DISPLAY_MAX_PIXELS] __attribute__((aligned(64)));
static uint8_t video_history[NES_VIDEO_HISTORY_BYTES] __attribute__((aligned(8)));
static uint16_t colors[256];
static unsigned buffer_mode[2];
static nes_controls_t controls;
static nes_video_renderer_t video_renderer;
static uint64_t surface, media, directory, file, save_file, audio, audio_pending, permission;
static uint64_t raster_context, native_frames, native_fallback;
static uint64_t frame_id, metric_at, cpu_us, scan_us, n_frames, n_present, skipped, audio_dropped;
static uint64_t paint_us,paint_frames,paint_pixels,core_draw_us,core_skip_us;
static uint64_t skip_pacing,skip_buffer,tick_us,tick_count;
static uint64_t save_cookie;
static unsigned width=296,height=240, mode=MENU, source=0, page, count, selected;
static unsigned input_scale=1;
static uint32_t input_density_q16=65536;
static unsigned reading_save, writing_save, save_pending, save_replace_pending, scan_pending;
static unsigned save_failed;
static bool library_ready, library_return_pending, snapshot_restored;
static uint32_t rom_load_generation;
static unsigned rom_loaded, background, redraw=1, pending_index=255;
static unsigned display_divisor=4;
static emu_rom_names_t rom_names[ROM_LIBRARY_SOURCES];
static char **names;
static unsigned scan_errors;
static unsigned preferred_source;
static char message[112];
static unsigned import_pending;
static char import_message[112];
static char media_display_path[256]="/PXA/media/";
static char save_path[40], save_tmp[48];
static uint8_t *rom_data, *save_data;
static size_t rom_size, rom_used, save_size, save_used;
static pxa_rom_file_t rom_file;
enum { T_ROM_REWIND = T_ROM + 102 };
static unsigned rom_stream_capacity,rom_stream_calls;
static uint64_t rom_load_started;
static unsigned rom_paged,rom_crc_start;
static uint8_t rom_crc_header[16];
static uint32_t rom_stream_crc;
static uint32_t saved_crc, pending_save_crc;
static unsigned save_baseline_valid;
static emu_frame_input_t game_input;
static uint8_t controller_previous[2],controller_connected[2];
static uint32_t controller_raw_previous[2];
enum { PAUSE_TOP=68, PAUSE_PITCH=30, PAUSE_CHOICES=7 };
static unsigned pause_selected,pause_top,exit_requested;
static unsigned menu_focus;
static uint32_t menu_repeat_buttons;
static uint64_t menu_repeat_at;
static unsigned menu_repeat_mode,menu_repeat_controller;
static pxa_i18n_t i18n;
static int audio_requested,audio_failed;
static nes_audio_fifo_t audio_fifo;
static nes_schedule_t schedule;
static nes_pacer_t pacer;
#include "../common/emulator/library_folder_events.h"

static uint64_t micros(void) {
    struct timespec t; clock_gettime(CLOCK_MONOTONIC,&t);
    return (uint64_t)t.tv_sec*1000000u+t.tv_nsec/1000u;
}
void nes_port_log(const char *format, ...) {
    char line[384]; va_list ap;va_start(ap,format);vsnprintf(line,sizeof(line),format,ap);va_end(ap);
    size_t n=strlen(line);if(n && line[n-1]=='\n')line[n-1]=0;
    pxa_log_write(2,line);
}
static void fail(const char *s) { snprintf(message,sizeof(message),"%s",s);mode=ERROR_SCREEN;redraw=1;nes_port_log("NES ERROR %s",s); }
static void close_handle(uint64_t *h) { if(*h)pxa_close_handle(*h);*h=0; }
static void release_input(void) { memset(&game_input, 0, sizeof(game_input)); }
/* Surface pixels and Host Canvas share the screen. Hide the last game
 * frame while the Host menu is active; change this only at transitions. */
static unsigned surface_visible;
static int surface_visibility(unsigned visible) {
    if(!surface || surface_visible==visible)return 1;
    uint8_t packet[160];uint32_t n;
    if(!pxa_surface_build_configure_layer(packet,sizeof(packet),T_LAYER,surface,0,0,width,height,0,visible,&n) || pxa_control_packet(packet,n))return 0;
    surface_visible=visible;return 1;
}
#include "system_menu.h"
static uint32_t menu_zoom(void) {return menu_zoom_q16;}
static unsigned menu_width(void) {return ((uint64_t)menu_area.width<<16)/menu_zoom();}
static unsigned menu_height(void) {return ((uint64_t)menu_area.height<<16)/menu_zoom();}
static void rect(uint16_t *out,int x,int y,int w,int h,uint16_t color) {
    if(menu_commands){menu_box(x,y,w,h,0,color);return;}
    unsigned stride=menu_width(),rows=menu_height();
    for(int j=y;j<y+h && j<(int)rows;++j)for(int i=x;i<x+w && i<(int)stride;++i)
        if(j>=0 && i>=0)out[j*stride+i]=color;
}
static void text(uint16_t *out,int x,int y,const char *s,uint16_t color,unsigned max) {
    if(menu_commands){menu_label(x,y,max*8,20,s,color,0);return;}
    nes_ui_draw(out,menu_width(),menu_height(),x,y,s,color,max*8);
}
#include "../common/emulator/menu_theme.h"
static void card(uint16_t *out,int x,int y,int w,int h,uint16_t color) {
    if(menu_commands){menu_box(x,y,w,h,4,color);return;}
    /* Fixed-radius corners, used only when a menu actually needs repainting. */
    rect(out,x+4,y,w-8,h,color);rect(out,x+2,y+1,w-4,h-2,color);
    rect(out,x+1,y+2,w-2,h-4,color);rect(out,x,y+4,w,h-8,color);
}
static void button(uint16_t *out,int x,int y,int w,const char *label,uint16_t color) {
    card(out,x,y,w,23,color);
    if(menu_commands){menu_label(x+5,y+1,w-10,22,label,color==UI_ACCENT?UI_ON_ACCENT:UI_INK,1);return;}
    unsigned label_width=nes_ui_width(label);
    int left=label_width<(unsigned)w-10?x+(w-(int)label_width)/2:x+5;
    nes_ui_draw(out,menu_width(),menu_height(),left,y+3,label,
                color==UI_ACCENT?UI_ON_ACCENT:UI_INK,w-10);
}

#include "../common/emulator/library_chrome.h"
/* Legacy font fallback: scale a transient menu into the safe rectangle.
 * The temporary allocation is released before any game frame is simulated. */
static void expand_menu(uint16_t *out,const uint16_t *source) {
    unsigned w=menu_width(),h=menu_height();
    for(unsigned n=0;n<width*height;++n)out[n]=UI_BG;
    for(unsigned y=0;y<menu_area.height;++y)for(unsigned x=0;x<menu_area.width;++x)
        out[(menu_area.y+y)*width+menu_area.x+x]=
            source[(y*h/menu_area.height)*w+x*w/menu_area.width];
}
static const char *rom_title(const char *name) {
    if(!strcmp(name,"metal-max-cn.nes") || !strcmp(name,"06-metal.nes"))return UI_METAL;
    if(!strcmp(name,"mario.nes") || !strcmp(name,"05-mario.nes"))return UI_MARIO;
    if(!strcmp(name,"00-bomberman.nes"))return UI_BOMBERMAN;
    if(!strcmp(name,"01-contra.nes"))return UI_CONTRA;
    if(!strcmp(name,"02-ninja.nes"))return UI_NINJA;
    if(!strcmp(name,"03-tmnt3.nes"))return UI_TMNT3;
    if(!strcmp(name,"04-toads.nes"))return UI_TOADS;
    if(!strcmp(name,"07-xunqin.nes"))return UI_XUNQIN;
    if(!strcmp(name,"08-1943.nes"))return "1943";
    if(!strcmp(name,"pxa-demo.nes"))return UI_DEMO;
    return name;
}
static void update_locale(void) {
    nes_video_invalidate(&video_renderer,0);nes_video_invalidate(&video_renderer,1);
    redraw=1;nes_port_log("NES LOCALE %s",i18n.locale);
}
static void format_number(pxa_i18n_message_id_t id,const char *name,unsigned value,char *out,size_t bytes) {
    const pxa_i18n_argument_t arg={.name=name,.name_size=(uint8_t)strlen(name),
        .type=PXA_I18N_ARGUMENT_U32,.value.u32=value};
    pxa_i18n_format(&i18n,id,&arg,1,out,bytes);
}
static int acquire(void) {
    if(!surface)return -1;
    if(pending_index!=255) {
        int r=pxa_surface_present_buffer(surface,pending_index,frame_id);
        if(r==PXA_STATUS_WOULD_BLOCK)return -1;
        if(r!=16){fail("Surface present failed");return -1;}
        ++n_present;pending_index=255;
    }
    uint8_t i=255;int r=pxa_surface_acquire_buffer(surface,&i);
    if(r==PXA_STATUS_WOULD_BLOCK)return -1;
    if(r!=4 || i>1){fail("Surface acquire failed");return -1;}
    return i;
}
static void present(unsigned i) {
    ++frame_id;int r=pxa_surface_present_buffer(surface,i,frame_id);
    if(r==PXA_STATUS_WOULD_BLOCK)pending_index=i;
    else if(r==16)++n_present;
    else fail("Surface submission failed");
}
static int native_resolve(uint16_t *target,unsigned pitch,unsigned w,unsigned h,
                          const uint8_t *source,unsigned source_pitch) {
    if(!raster_context)return 0;
    pxa_game_render_blit_wire_t b={
        .source_offset=(uint32_t)(uintptr_t)source,
        .source_bytes=239*source_pitch+256,.source_width=256,.source_height=240,
        .source_pitch=source_pitch,.palette_offset=(uint32_t)(uintptr_t)colors,
        .palette_bytes=sizeof(colors),.target_offset=(uint32_t)(uintptr_t)target,
        .target_bytes=((h-1)*pitch+w)*2,.target_width=w,.target_height=h,
        .target_pitch=pitch*2};
    int result=pxa_game_render_blit_indexed_rect(raster_context,&b);
    if(result==PXA_GAME_RENDER_BLIT_BYTES){++native_frames;return 1;}
    ++native_fallback;
    if(result!=PXA_STATUS_WOULD_BLOCK){
        nes_port_log("NES RASTER fallback status=%d",result);
        close_handle(&raster_context);
    }
    return 0;
}
static void paint_slots(uint16_t *out);
static void slots_tick(void);
static void slots_open(void);
static void request_exit(void);
static void exit_tick(void);
static void menu_controller_repeat(uint64_t now);
static unsigned pause_rows(void) {unsigned n=(menu_height()-PAUSE_TOP-18)/PAUSE_PITCH;return n?n:1;}
static void scroll_bar(uint16_t *out,unsigned top,unsigned rows,unsigned total,unsigned y,unsigned height) {
    if(total<=rows)return;
    rect(out,menu_width()-18,y,2,height,UI_EDGE);
    unsigned thumb=height*rows/total;if(thumb<8)thumb=8;
    rect(out,menu_width()-18,y+(height-thumb)*top/(total-rows),2,thumb,UI_ACCENT);
}
static void path_lines(uint16_t *out,int y,const char *path) {
    unsigned chars=(menu_width()-64)/9;if(chars<12)chars=12;if(chars>80)chars=80;
    char line[81];
    while(*path){unsigned n=strlen(path);if(n>chars)n=chars;memcpy(line,path,n);line[n]=0;
        if(menu_commands)menu_label(32,y,menu_width()-64,16,line,UI_MUTED,0);else text(out,32,y,line,UI_MUTED,chars);
        y+=16;path+=n;}
}
/* Cold menu rendering stays out of the emulation/scanout path. No animation,
 * new framebuffer, timer, or per-game-frame text/layout work is required. */
static __attribute__((noinline,cold)) void paint_menu(uint16_t *out) {
    const unsigned w=menu_width(),h=menu_height();
    rect(out,0,0,w,h,UI_BG);
    library_badge(out);
    text(out,57,11,UI_TITLE,UI_INK,24);
    if(mode==MENU) {
        unsigned visible=(h-108)/22;
        char position[24];snprintf(position,sizeof(position),"%u / %u",count?selected+1:0,count);
        unsigned tw=nes_ui_width(position);
        if(count){if(menu_commands)menu_label(w-100,9,76,20,position,UI_MUTED,2);
        else text(out,w-24-tw,11,position,UI_MUTED,12);}
        unsigned tabs=library_visible_sources(),slot=0,tab=tabs?(w-48-4*(tabs-1))/tabs:0;
        for(unsigned n=0;n<ROM_LIBRARY_SOURCES;++n)if(library_source_visible(n)) {
            button(out,24+slot*(tab+4),34,tab,library_source_label(n),source==n?UI_ACCENT:UI_CARD);
            if(source==n && menu_focus==MENU_FOCUS_SOURCE)rect(out,24+slot*(tab+4),55,tab,2,UI_INK);
            ++slot;
        }
        for(unsigned row=0;row<visible;++row) {
            unsigned n=page+row;if(n>=count)break;
            unsigned y=64+row*22;
            card(out,24,y,w-48,20,n==selected && !menu_focus?UI_FOCUS:UI_CARD);
            if(n==selected && !menu_focus)rect(out,24,y+5,2,10,UI_ACCENT);
            char number[8];snprintf(number,sizeof(number),"%02u",n+1);
            text(out,33,y+2,number,n==selected?UI_ACCENT:UI_MUTED,3);
            if(menu_commands)menu_label(60,y,w-108,20,rom_title(names[n]),UI_INK,0);
            else nes_ui_draw(out,w,h,60,y+2,rom_title(names[n]),UI_INK,w-108);
            if(n==selected && !menu_focus)library_chevron(out,w-36,y+10);
        }
        if (!count && source == ROM_LIBRARY_FOLDER && !scan_pending) {
            text(out, 32, 75, UI_NO_ROMS, UI_MUTED, 36);
        } else if (!count) {
            text(out, 32, 40, scan_pending ? UI_SCANNING : UI_EMPTY_HELP, UI_INK, 36);
            text(out,32,72,UI_FLASH_PATH,UI_ACCENT,32);
            path_lines(out,96,"roms/");
            text(out,32,112,UI_SD_PATH,UI_ACCENT,32);
            path_lines(out,134,media_display_path);
        } else scroll_bar(out,page,visible,count,64,visible*22-2);
        rect(out,24,h-45,w-48,1,UI_EDGE);
        const unsigned action_width = (w - 132) / 2;
        library_action(out, 24, h-39, 36, MENU_ICON_REFRESH, UI_REFRESH,
                       menu_focus == MENU_FOCUS_REFRESH ? UI_ACCENT : UI_CARD);
        button(out, 64, h-39, action_width, UI_IMPORT,
               menu_focus == MENU_FOCUS_IMPORT ? UI_ACCENT : UI_CARD);
        button(out, 68 + action_width, h-39, action_width, UI_FOLDER_CHOOSE,
               menu_focus == MENU_FOCUS_FOLDER || !count ? UI_ACCENT : UI_CARD);
        library_action(out, w-60, h-39, 36, MENU_ICON_CLOSE, UI_EXIT,
                       menu_focus == MENU_FOCUS_EXIT ? UI_ACCENT : UI_CARD);
        if(import_message[0]) {
            if(menu_commands)menu_label(24,h-15,w-48,14,import_message,UI_MUTED,0);
            else text(out,24,h-14,import_message,UI_MUTED,(w-48)/8);
        }
    } else if(mode==PAUSED) {
        const char *status=save_failed?UI_SAVE_ERROR:
            (save_pending||writing_save||save_replace_pending?UI_SAVING:UI_PAUSED);
        text(out,32,36,status,save_failed?UI_DANGER:UI_MUTED,28);
        rect(out,32,58,w-64,1,UI_EDGE);
        char display[112],keys[112];
        format_number(PXA_MSG_UI_DISPLAY,"frames",display_divisor,display,sizeof(display));
        if(controls.controller_hidden)snprintf(keys,sizeof(keys),"%s",UI_KEYS_AUTO);
        else if(controls.alpha)format_number(PXA_MSG_UI_KEYS_ALPHA,"opacity",(controls.alpha*100+4)/8,keys,sizeof(keys));
        else snprintf(keys,sizeof(keys),"%s",UI_KEYS_OFF);
        const char *labels[]={UI_RESUME,UI_LIBRARY,UI_STATES,
            audio?UI_SOUND_ON:(audio_requested?UI_SOUND_STARTING:(audio_failed?UI_SOUND_FAILED:UI_SOUND_OFF)),keys,display,UI_EXIT};
        for(unsigned visible=0;visible<pause_rows() && pause_top+visible<PAUSE_CHOICES;++visible) {
            unsigned row=pause_top+visible,y=PAUSE_TOP+visible*PAUSE_PITCH;
            card(out,32,y,w-64,24,row==pause_selected?UI_FOCUS:UI_CARD);
            if(row==pause_selected)rect(out,32,y+6,2,12,UI_ACCENT);
            if(menu_commands)menu_label(44,y+1,w-108,23,labels[row],UI_INK,0);
            else nes_ui_draw(out,w,h,44,y+4,labels[row],UI_INK,w-108);
            text(out,w-51,y+4,">",row==pause_selected?UI_ACCENT:UI_MUTED,1);
        }
        scroll_bar(out,pause_top,pause_rows(),PAUSE_CHOICES,PAUSE_TOP,pause_rows()*PAUSE_PITCH-6);
    } else if(mode==STATES) {paint_slots(out);
    } else {
        card(out,24,66,w-48,104,UI_CARD);
        text(out,36,80,mode==LOADING?UI_LOADING:UI_LOAD_ERROR,UI_ACCENT,28);
        if(mode==ERROR_SCREEN) {
            text(out,36,111,strstr(message,"SD needs")?UI_HOST_UNSUPPORTED:UI_ERROR_DETAIL,UI_INK,28);
            text(out,36,137,UI_ERROR_RETRY,UI_MUTED,28);
            button(out,32,h-54,w-64,UI_BACK_LIBRARY,UI_FOCUS);
        }
    }
}
static __attribute__((noinline,cold)) int paint_system_menu(void) {
    if(!surface_visibility(0))return 0;
    uint8_t data[8192],packet[1024];pxa_canvas_frame_t frame;
    pxa_canvas_begin(&frame,data,sizeof(data));
    pxa_canvas_rect_rgba(&frame,0,0,menu_origin(width),menu_origin(height),menu_rgba(UI_BG),0,0,0);
    menu_commands=&frame;
    paint_menu(NULL);menu_commands=NULL;
    int ok=pxa_canvas_present_regions(2,&frame,&menu_generation,&menu_initialized,
        /* Canvas owns pointer events; subscribing the parent too duplicates
         * taps when LVGL bubbles the same event to the root. */
        PXA_UI_EVENT_MASK_CONTROLLER_STATE,NULL,0,packet,sizeof(packet),NULL,0);
    if(ok)redraw=0;
    return ok;
}
static __attribute__((noinline)) void paint(unsigned i,int game) {
    uint16_t *out=(uint16_t*)frames+i*width*height;
    if(!game || buffer_mode[i]!=PLAYING)nes_video_invalidate(&video_renderer,i);
    buffer_mode[i]=game?PLAYING:mode;
    if(game) {
        uint64_t began=micros();
        const uint8_t pressed = (uint8_t)(game_input.pad[0] | emu_frame_touch_held(&game_input));
        const uint8_t *v=nes_core_video();
        nes_video_render(&video_renderer,out,i,v,NES_VIDEO_PITCH,&controls,pressed);
        paint_pixels+=video_renderer.painted_pixels;
        paint_us+=micros()-began;++paint_frames;
    } else {
        size_t bytes=(size_t)menu_width()*menu_height()*sizeof(uint16_t);
        uint16_t *menu=malloc(bytes);
        if(!menu){
            fail("Menu allocation failed");
            for(unsigned n=0;n<width*height;++n)out[n]=UI_BG;
            nes_ui_draw(out,width,height,menu_area.x,menu_area.y,UI_LOAD_ERROR,UI_INK,menu_area.width);
            present(i);redraw=0;return;
        }
        paint_menu(menu);expand_menu(out,menu);free(menu);
    }

    present(i);redraw=0;
}
static void library_scan_complete(void) {
    source = library_default_source();
    count = rom_names[source].count;
    names = rom_names[source].items;
    scan_pending = 0;
    library_ready = true;
    page = selected = 0;
    menu_focus = count ? MENU_FOCUS_LIST : MENU_FOCUS_FOLDER;
    redraw = 1;
    nes_port_log("NES LIBRARY flash=%u sd=%u folder=%u", rom_names[0].count, rom_names[1].count,
                 rom_names[ROM_LIBRARY_FOLDER].count);
}

static void library_scan_source(unsigned which) {
    source = which;
    names = rom_names[source].items;
    count = scan_errors = 0;
    int status = source == ROM_LIBRARY_MEDIA
        ? pxa_fs_request_app_media(T_ROOT)
        : pxa_fs_request_open(T_DIR, "roms", 4, PXA_FS_OPEN_READ | PXA_FS_OPEN_DIRECTORY);
    if (status) library_scanned();
}

static void library_scanned(void) {
    if (directory == media || directory == library_folder.root) directory = 0;
    else close_handle(&directory);
    emu_rom_names_sort(&rom_names[source]);
    if (source == ROM_LIBRARY_PRIVATE) { library_scan_source(ROM_LIBRARY_MEDIA); return; }
    if (source == ROM_LIBRARY_MEDIA && library_queue_folder()) return;
    library_scan_complete();
}

static void open_library(void) {
    if(file || reading_save || scan_pending)return;
    if (directory == media || directory == library_folder.root) directory = 0;
    else close_handle(&directory);
    close_handle(&media);
    for (unsigned i = 0; i < ROM_LIBRARY_SOURCES; ++i)emu_rom_names_clear(&rom_names[i]);
    library_ready = false;
    preferred_source = source;count=page=selected=0;menu_focus=0;scan_pending=1;mode=MENU;redraw=1;
    library_scan_source(0);
}
#define ROM_IMPORT_EXTENSIONS "nes"
#include "../common/emulator/rom_import.h"

static void start_save(void) {
    if(!rom_loaded || save_pending || writing_save || save_replace_pending)return;
    snapshot_restored = false;
    size_t size;uint8_t *ram=nes_core_sram(&size);if(!ram || !size)return;
    uint32_t crc=nes_port_crc32(0,ram,size);if (save_baseline_valid && crc == saved_crc) { save_failed = 0; return; }
    uint8_t *copy=realloc(save_data,size);if(!copy){save_failed=1;redraw=1;nes_port_log("NES SRAM snapshot allocation failed");return;}
    save_data=copy;memcpy(save_data,ram,size);save_size=size;save_used=0;pending_save_crc=crc;
    save_failed=0;save_pending=1;
    int r=pxa_fs_request_open(T_SAVE_WRITE,save_tmp,strlen(save_tmp),PXA_FS_OPEN_WRITE|PXA_FS_OPEN_CREATE|PXA_FS_OPEN_TRUNCATE);
    if(r){save_pending=0;save_failed=1;redraw=1;nes_port_log("NES SRAM open rejected %d",r);}
}
/* Take the initial baseline without allocating or touching storage. Keep it
 * across snapshot restores so restored battery progress is saved normally. */
#define legacy_core_close nes_core_close
#define legacy_audio_clear() nes_audio_fifo_clear(&audio_fifo)
#include "../common/emulator/legacy_library_return.h"
#undef legacy_audio_clear
#undef legacy_core_close

static void remember_save_baseline(void) {
    size_t size;
    uint8_t *ram=nes_core_sram(&size);
    save_baseline_valid=ram && size;
    if(save_baseline_valid)saved_crc=nes_port_crc32(0,ram,size);
}
static void game_ready(void) {
    remember_save_baseline();
    nes_video_reset(&video_renderer);
    reading_save=0;rom_loaded=1;
    if(!menu_dismiss()){fail("Cannot dismiss menu");return;}
    mode=PLAYING;release_input();nes_schedule_reset(&schedule);
    metric_at=micros();n_frames=n_present=skipped=cpu_us=scan_us=paint_us=paint_frames=paint_pixels=core_draw_us=core_skip_us=0;save_failed=0;
    skip_pacing=skip_buffer=tick_us=tick_count=0;nes_pacer_reset(&pacer);
    nes_port_log("NES READY name=%s mapper=%u hz=%u bytes=%u crc=%08x load_us=%llu read_calls=%u",names[selected],nes_core_mapper(),nes_core_rate(),(unsigned)rom_size,nes_core_checksum(),(unsigned long long)(micros()-rom_load_started),rom_stream_calls);
}
static void finish_rom(void) {
    const char *error;
    if(rom_paged){
        memset(&rom_file,0,sizeof(rom_file));rom_file.handle=file;file=0;
        rom_source_t source={&rom_file,pxa_rom_read,rom_size,rom_stream_crc};
        error=nes_core_load_source(&source,256u*1024u);free(rom_data);rom_data=NULL;
    }else {close_handle(&file);error=nes_core_load(rom_data,rom_size);}
    if(!error && nes_core_rom_cache()->error)error="Cartridge paging read failed";if(error){fail(error);return;}
    snprintf(save_path,sizeof(save_path),"nes-%08x.sav",nes_core_checksum());
    snprintf(save_tmp,sizeof(save_tmp),"%s.tmp",save_path);
    saved_crc = save_baseline_valid = 0;
    size_t battery_size;
    nes_core_sram(&battery_size);
    if (!battery_size) { game_ready(); return; }
    reading_save = 1;
    int r=pxa_fs_request_open(rom_load_token(T_SAVE_READ),save_path,strlen(save_path),PXA_FS_OPEN_READ);
    if(r)game_ready();
}
static void select_rom(unsigned n) {
    if (mode != MENU || n >= count || save_pending || writing_save || save_replace_pending) return;
    rom_size = rom_used = 0;
    rom_load_started=micros();rom_stream_calls=0;
    selected=n;mode=LOADING;redraw=1;release_input();nes_schedule_reset(&schedule);
    if (!++rom_load_generation) ++rom_load_generation;
    int r=emu_rom_open(rom_load_token(T_ROM), source == ROM_LIBRARY_FOLDER ? library_folder.root : media, source, names[n]);
    if(r)fail("ROM open request failed");
}
static void audio_failure(const char *stage,int status) {
    close_handle(&audio);close_handle(&audio_pending);close_handle(&permission);
    nes_audio_fifo_clear(&audio_fifo);audio_requested=0;audio_failed=1;redraw=1;
    nes_port_log("NES SOUND FAILED stage=%s status=%d",stage,status);
}
static emulator_audio_preferences_t audio_preferences;
static void start_audio(void) {
    if(audio || audio_requested)return;
    audio_requested=1;audio_failed=0;redraw=1;
    uint8_t packet[160];uint32_t size;
    if(!pxa_permission_build(packet,sizeof(packet),PXA_PERMISSION_ACQUIRE,T_AUDIO_PERMISSION,"audio.playback",14,(const uint8_t*)"media",5,&size)) {
        audio_failure("permission-build",-1);return;
    }
    int status=pxa_control_packet(packet,size);
    if(status)audio_failure("permission-request",status);
    else nes_port_log("NES SOUND STARTING");
}
static void apply_audio_preference(bool enabled) {
    if (enabled) { start_audio(); return; }
    close_handle(&audio);
    close_handle(&audio_pending);
    close_handle(&permission);
    nes_audio_fifo_clear(&audio_fifo);
    audio_requested = audio_failed = 0;
    redraw = 1;
    nes_port_log("NES SOUND OFF");
}

static void request_audio(void) {
    if (audio_requested && !audio) return;
    bool enabled = !(audio || audio_requested);
    if (emulator_audio_preferences_set(&audio_preferences, enabled))
        nes_port_log("Sound preference could not be saved: %d", audio_preferences.error);
    apply_audio_preference(enabled);
}

static void drain_audio(void) {
    if(!audio)return;
    for(unsigned attempt=0;attempt<4 && audio_fifo.count;++attempt) {
        unsigned samples;int16_t *pcm=nes_audio_fifo_peek(&audio_fifo,320,&samples);
        int r=pxa_audio_write_pcm(audio,(uint8_t*)pcm,samples*2);
        if(r==PXA_STATUS_WOULD_BLOCK || r==0)break;
        if(r<0 || (unsigned)r>samples*2 || (r&1)) {
            audio_dropped+=audio_fifo.count;nes_audio_fifo_clear(&audio_fifo);
            audio_failure("pcm-write",r);break;
        }
        nes_audio_fifo_consume(&audio_fifo,r/2);
    }
}
static __attribute__((noinline)) void io_tick(void) {
    if(mode!=PLAYING)slots_tick();
    drain_audio();
    uint64_t started=micros();
    if(file && rom_data && !reading_save && mode==LOADING && rom_used<rom_size){
        for(unsigned k=0;k<PXA_ROM_STREAM_CALLS && micros()-started<PXA_ROM_STREAM_SLICE_US;++k){
            ++rom_stream_calls;
            int r=pxa_rom_stream_read(file,rom_data+(rom_paged?0:rom_used),rom_size-rom_used,&rom_stream_capacity);
            if(r==PXA_STATUS_WOULD_BLOCK)break;
            if(r<=0){close_handle(&file);fail("ROM read failed or truncated");break;}
            if(rom_paged){
                if(rom_used<16){
                    unsigned header_bytes=16-rom_used;if(header_bytes>(unsigned)r)header_bytes=(unsigned)r;
                    memcpy(rom_crc_header+rom_used,rom_data,header_bytes);
                    if(rom_used+header_bytes==16)rom_crc_start=16+((rom_crc_header[6]&4)?512:0);
                }
                unsigned start=rom_used<rom_crc_start?rom_crc_start-rom_used:0;
                if(start<(unsigned)r)rom_stream_crc=rom_crc32(rom_stream_crc,rom_data+start,(unsigned)r-start);
            }
            rom_used+=r;
            if(rom_used==rom_size){
                if(!rom_paged)finish_rom();
                else if(pxa_fs_request_seek(rom_load_token(T_ROM_REWIND),file,0,PXA_FS_SEEK_START)){
                    close_handle(&file);fail("Cannot rewind verified ROM");
                }
                break;
            }
        }
    }
    if(file && reading_save) {
        size_t size;uint8_t *ram=nes_core_sram(&size);
        if(save_used<size) {
            unsigned chunk=size-save_used;if(chunk>4096)chunk=4096;
            int r=pxa_fs_read(file,save_data+save_used,chunk);
            if(r>0 && (unsigned)r<=chunk)save_used+=r;
            else if(r!=PXA_STATUS_WOULD_BLOCK){close_handle(&file);game_ready();}
        }
        if(reading_save && save_used==size){memcpy(ram,save_data,size);saved_crc=nes_port_crc32(0,ram,size);close_handle(&file);game_ready();}
    }
    if(writing_save && save_file) {
        unsigned chunk=save_size-save_used;if(chunk>4096)chunk=4096;
        int r=pxa_fs_write(save_file,save_data+save_used,chunk);
        if(r>0 && (unsigned)r<=chunk)save_used+=r;
        else if(r!=PXA_STATUS_WOULD_BLOCK){nes_port_log("NES SRAM write failed %d",r);close_handle(&save_file);writing_save=0;save_failed=1;redraw=1;}
        if(writing_save && save_used==save_size) {
            close_handle(&save_file);writing_save=0;
            uint8_t packet[200];uint32_t size;
            if(pxa_fs_build_replace(packet,sizeof(packet),T_SAVE_REPLACE,save_tmp,strlen(save_tmp),save_path,strlen(save_path),&size) && !pxa_control_packet(packet,size))save_replace_pending=1;
            else { save_failed=1; redraw=1; nes_port_log("NES SRAM replace rejected"); }
        }
    }
}
static void enqueue_audio(const int16_t *pcm, unsigned samples) {
    if(!audio)return;
    /* The host can free space while a frame is emulated/rendered. Retry
     * before discarding samples, only when this push would overflow. */
    if(samples>NES_AUDIO_FIFO_SAMPLES-audio_fifo.count)drain_audio();
    if(!audio)return; /* A failed write closes the session. */
    audio_dropped+=nes_audio_fifo_push(&audio_fifo,pcm,samples);
    drain_audio();
}
static __attribute__((noinline)) void tick(uint64_t now) {
    io_tick();
    if (library_return_pending) library_return_tick();
    exit_tick();if(background)return;
    if(mode!=PLAYING){menu_controller_repeat(now);if(redraw){if(system_menu_supported)paint_system_menu();else {int i=acquire();if(i>=0)paint(i,0);}}return;}
    /* Tick events can wait behind other events. Account actual elapsed time. */
    now=micros();
    nes_schedule_tick(&schedule,now,nes_core_rate());
    nes_pacer_tick(&pacer,now,schedule.debt,nes_core_rate(),display_divisor);
    uint64_t started=micros();
    for(unsigned step=0;step<4 && nes_schedule_due(&schedule);++step) {
        uint64_t frame_started=micros();
        int draw=nes_pacer_due(&pacer,frame_started);
        if(!draw)++skip_pacing;
        int index=draw?acquire():-1;
        if(draw && index<0){++skip_buffer;pacer.buffer_limited=1;}
        draw=index>=0;
        const emu_frame_controls_t sampled = emu_frame_consume(&game_input);
        uint8_t p = (uint8_t)sampled.player1;
        if((p&0x30)==0x30)p&=~0x30;if((p&0xc0)==0xc0)p&=~0xc0;
        uint64_t t=micros();nes_core_frame(draw, p, (uint8_t)sampled.player2);
        if(nes_core_rom_cache()->error){rom_loaded=0;close_handle(&audio);fail("ROM read failed; check storage and reopen game");break;}
        uint64_t core_elapsed=micros()-t;
        cpu_us+=core_elapsed;if(draw)core_draw_us+=core_elapsed;else core_skip_us+=core_elapsed;
        scan_us+=nes_core_scan_time();
        ++n_frames;nes_schedule_step(&schedule);
        if(audio){size_t samples;const int16_t *pcm=nes_core_audio(&samples);enqueue_audio(pcm,samples);}
        if(draw){paint(index,1);nes_pacer_drew(&pacer,frame_started);}else ++skipped;
        nes_pacer_observe(&pacer,draw,micros()-frame_started);
        /* A heavy PAL/NTSC frame can exceed 12ms. Allow a second frame in
           the same callback to amortize host dispatch and catch up. */
        if(micros()-started>=24000)break;
    }
    uint64_t wall_now=micros();
    tick_us+=wall_now-started;++tick_count;
    if(wall_now>=metric_at+5000000) {
        uint64_t elapsed=wall_now-metric_at;
        if(rom_paged){const rom_cache_t *cache=nes_core_rom_cache();
            nes_port_log("NES ROM crc=%08x rate_num=%u rate_den=1 cache_bytes=%u hits=%llu misses=%llu evictions=%llu io_bytes=%llu io_us=%llu max_io_us=%llu",
                nes_core_checksum(),nes_core_rate(),cache->count*cache->page_size,(unsigned long long)cache->hits,(unsigned long long)cache->misses,
                (unsigned long long)cache->evictions,(unsigned long long)rom_file.read_bytes,
                (unsigned long long)rom_file.read_us,(unsigned long long)rom_file.max_read_us);
        }else nes_port_log("NES ROM crc=%08x rate_num=%u rate_den=1",nes_core_checksum(),nes_core_rate());
        nes_port_log("NES PERF version=" NES_APP_VERSION " wall_us=%llu frames=%llu elapsed_us=%llu sim_x100=%llu submit_x100=%llu cpu_avg_us=%llu scan_avg_us=%llu skipped=%llu debt_frames=%llu audio_drop=%llu mapper=%u paint_avg_us=%llu keys_alpha=%u keys_auto=%u paint_px_avg=%llu",
            (unsigned long long)wall_now,(unsigned long long)n_frames,(unsigned long long)elapsed,(unsigned long long)(n_frames*100000000/elapsed),(unsigned long long)(n_present*100000000/elapsed),
            (unsigned long long)(cpu_us/(n_frames?n_frames:1)),(unsigned long long)(scan_us/(n_frames?n_frames:1)),
            (unsigned long long)skipped,(unsigned long long)(schedule.debt/1000000),
            (unsigned long long)audio_dropped,nes_core_mapper(),(unsigned long long)(paint_frames?paint_us/paint_frames:0),nes_controls_visible(&controls)?controls.alpha:0,controls.controller_hidden,(unsigned long long)(paint_frames?paint_pixels/paint_frames:0));
        nes_port_log("NES CORE version=" NES_APP_VERSION " wall_us=%llu drawn_frames=%llu skipped_frames=%llu draw_avg_us=%llu skip_avg_us=%llu",
            (unsigned long long)wall_now,(unsigned long long)paint_frames,
            (unsigned long long)(n_frames-paint_frames),
            (unsigned long long)(paint_frames?core_draw_us/paint_frames:0),
            (unsigned long long)(n_frames>paint_frames?core_skip_us/(n_frames-paint_frames):0));
        nes_port_log("NES SCHED version=" NES_APP_VERSION " wall_us=%llu pacing_skip=%llu buffer_skip=%llu requested=%u every=%u interval_x1000=%u draw_est_us=%u skip_est_us=%u feedback=%u sound=%u ticks=%llu work_us=%llu",
            (unsigned long long)wall_now,(unsigned long long)skip_pacing,
            (unsigned long long)skip_buffer,display_divisor,pacer.every,(unsigned)((uint64_t)pacer.interval_q16*1000/65536),
            pacer.draw_us,pacer.skip_us,pacer.feedback,audio!=0,
            (unsigned long long)tick_count,(unsigned long long)tick_us);
        nes_core_profile_t prof[2];nes_core_profile_take(prof);
        for(unsigned kind=0;kind<2;++kind)if(prof[kind].samples){
            nes_core_profile_t *p=&prof[kind];
            nes_port_log("NES PHASE draw=%u samples=%u cpu_bus_us=%llu ppu_us=%llu apu_us=%llu",
                kind,p->samples,(unsigned long long)(p->cpu_bus_us/p->samples),
                (unsigned long long)(p->ppu_us/p->samples),(unsigned long long)(p->apu_us/p->samples));
        }
        nes_port_log("NES RASTER native=%llu fallback=%llu",
            (unsigned long long)native_frames,(unsigned long long)native_fallback);
        native_frames=native_fallback=0;
        uint8_t packet[64];uint32_t bytes;
        if(pxa_surface_build_query_state(packet,sizeof(packet),T_STATS,surface,&bytes))pxa_control_packet(packet,bytes);
        metric_at=wall_now;n_frames=n_present=skipped=cpu_us=scan_us=audio_dropped=paint_us=paint_frames=paint_pixels=core_draw_us=core_skip_us=0;
        skip_pacing=skip_buffer=tick_us=tick_count=0;
    }
}
static void pause_game(void) {
    mode=PAUSED;pause_selected=pause_top=0;redraw=1;release_input();nes_schedule_reset(&schedule);start_save();
    nes_audio_fifo_clear(&audio_fifo);
    if(audio)pxa_audio_flush(++save_cookie+1000,audio);
}
static void pause_action(unsigned choice) {
    if(choice==0){if(!menu_dismiss())return;library_return_pending=false;mode=PLAYING;nes_schedule_reset(&schedule);}
    else if(choice==1)return_to_library();
    else if(choice==2){library_return_pending=false;slots_open();}
    else if(choice==3)request_audio();
    else if(choice==4){nes_controls_cycle(&controls);release_input();redraw=1;}
    else if(choice==5){display_divisor=display_divisor%4+1;redraw=1;}
    else if(choice==6)request_exit();
}
#include "slots.h"
static void request_exit(void) {
    if(slot_phase)return;
    library_return_pending = false;
    exit_requested=1;release_input();start_save();
    if(mode==PLAYING)pause_game();
    redraw=1;
}
static void exit_tick(void) {
    if(!exit_requested || audio_preferences.saving || save_pending || writing_save || save_replace_pending || slot_phase)return;
    exit_requested=0;
    if(save_failed){redraw=1;return;}
    /* Window 0.4 has a Host-delivered BACK request, then the normal stop path. */
    exit_requested=2;
    if(pxa_control_call(PXA_WINDOW_SERVICE,4,0,NULL,0)) {
        exit_requested=0;pxa_window_show_toast(3000,UI_EXIT_BACK,strlen(UI_EXIT_BACK));
    }
}
#include "../common/emulator/menu_list_pointer.h"

static uint8_t map_buttons(uint32_t b) {
    return ((b&PXA_CONTROLLER_A)?1:0)|((b&PXA_CONTROLLER_B)?2:0)|((b&PXA_CONTROLLER_SELECT)?4:0)|((b&PXA_CONTROLLER_START)?8:0)|
        ((b&PXA_CONTROLLER_UP)?16:0)|((b&PXA_CONTROLLER_DOWN)?32:0)|((b&PXA_CONTROLLER_LEFT)?64:0)|((b&PXA_CONTROLLER_RIGHT)?128:0);
}
static void pointer(const pxa_ui_pointer_data_t *p) {
    if(p->pointer_id>=EMU_TOUCH_CONTACTS || background)return;
    if (p->phase == PXA_POINTER_UP || p->phase == PXA_POINTER_CANCEL || mode != PLAYING)
        emu_frame_set_touch(&game_input, p->pointer_id, 0, mode == PLAYING && p->phase == PXA_POINTER_UP);
    if(p->phase==PXA_POINTER_CANCEL){drag_active=0;return;}
    /* UI pointers are dp, while the Surface and environment extents are pixels.
     * Undo UI density before converting panel pixels to our smaller canvas. */
    int x=(int)((int64_t)p->x*input_density_q16/(65536*(int64_t)input_scale));
    int y=(int)((int64_t)p->y*input_density_q16/(65536*(int64_t)input_scale));
    if(p->phase==PXA_POINTER_DOWN && mode!=PLAYING){menu_repeat_buttons=0;menu_repeat_at=0;}
    if(p->phase==PXA_POINTER_DOWN && y<(int)height-24 && nes_controls_use_touch(&controls)) {
        release_input();nes_port_log("NES CONTROLS source=touch visible=%u",nes_controls_visible(&controls));if(mode==PLAYING)return;
    }
    if(mode==PLAYING) {
        if(p->phase==PXA_POINTER_UP)return;
        int bit=nes_controls_hit(&controls,x,y);
        if (bit < 0) {
            emu_frame_set_touch(&game_input, p->pointer_id, 0, false);
            if (p->phase == PXA_POINTER_DOWN) pause_game();
            return;
        }
        emu_frame_set_touch(&game_input, p->pointer_id, (uint16_t)bit, false);
        return;
    }
    if(x<(int)menu_area.x || y<(int)menu_area.y ||
       x>=(int)(menu_area.x+menu_area.width) || y>=(int)(menu_area.y+menu_area.height))return;
    x-=menu_area.x;y-=menu_area.y;
    x=(int)(((int64_t)x<<16)/menu_zoom());y=(int)(((int64_t)y<<16)/menu_zoom());
    const unsigned height=menu_height();
    if(mode==MENU || mode==PAUSED || mode==STATES) {
        list_pointer(p,x,y);
        if(p->phase!=PXA_POINTER_DOWN)return;
    }
    if(p->phase!=PXA_POINTER_DOWN)return;
    if(mode==ERROR_SCREEN){return_to_library();return;}
    if(mode==PAUSED)return;
    if(mode==STATES) {
        if(!slot_phase && y>=(int)height-39 && y<(int)height-16) {
            if(x<24+(int)(menu_width()-48)/3)slot_new();else if(x<24+2*(int)(menu_width()-48)/3)slot_delete();else{slot_delete_pending=0;mode=PAUSED;redraw=1;}
        }
        return;
    }
    if(mode!=MENU || scan_pending || import_pending)return;
    if(y>=34 && y<57 && x>=24 && x<(int)menu_width()-24) {
        unsigned tabs=library_visible_sources();if(!tabs)return;
        unsigned tab=(menu_width()-48-4*(tabs-1))/tabs,slot=(x-24)/(tab+4);
        unsigned chosen = library_source_at(slot);
        if (chosen == ROM_LIBRARY_SOURCES || (x - 24) % (tab + 4) >= tab) return;
        menu_focus=0;source=chosen;count=rom_names[source].count;names=rom_names[source].items;page=selected=0;redraw=1;return;
    }
    if(y>=(int)height-39 && y<(int)height-16 && x>=24 && x<(int)menu_width()-24) {
        const int action_width = ((int)menu_width() - 132) / 2;
        if (x < 60) open_library();
        else if (x >= 64 && x < 64 + action_width) import_roms();
        else if (x >= 68 + action_width && x < 68 + 2 * action_width) library_choose_folder();
        else if (x >= (int)menu_width() - 60) request_exit();
    }
}
#include "menu_controller.h"
static void frontend_layout_video(void) {
    controls.safe=menu_area;
    nes_controls_set_labels(&controls,"SELECT","START","MENU");
    nes_video_init_in_rect(&video_renderer,width,height,menu_area,video_history,sizeof(video_history),&controls);
    video_renderer.resolve=native_resolve;
}
static void frontend_reset_video(void) {
    unsigned hidden=controls.controller_hidden;
    pending_index=255;
    nes_controls_init(&controls,width,height,colors);
    controls.controller_hidden=hidden;
    frontend_layout_video();
    memset(buffer_mode,255,sizeof(buffer_mode));
}
#define frontend_display_canvas nes_display_canvas
#include "../common/emulator/surface_resize.h"
#undef frontend_display_canvas

int32_t pxa_app_start(const uint8_t *config,uint32_t size) {
    pxa_i18n_init_from_start_config(&i18n,&pxa_app_i18n_bundle,config,size);
    pxa_ui_environment_t env={0};if(pxa_ui_parse_start_environment(config,size,&env)){width=env.width;height=env.height;input_density_q16=env.density_q16;}
    display_environment=env;
    menu_environment(&env);
    input_scale=nes_display_canvas(&width,&height);
    if(!input_scale)return PXA_STATUS_INVALID_ARGUMENT;
    nes_port_log("NES DISPLAY canvas=%ux%u input_scale=%u density_q16=%u",width,height,input_scale,input_density_q16);
    pxa_window_fullscreen();(void)pxa_app_prefer_landscape();pxa_window_request_snapshot(T_WINDOW);
    (void)pxa_ui_theme_get(T_MENU_THEME);
    uint8_t packet[512];uint32_t n;pxa_ui_transaction_t tx={0};
    if(!pxa_ui_transaction_begin(&tx,1,PXA_UI_TRANSACTION_REPLACE_SURFACE,packet,sizeof(packet)) ||
       !pxa_ui_create(&tx,1,0,0,PXA_UI_NODE_ROOT) || !pxa_ui_set_rgba(&tx,1,PXA_UI_PROPERTY_BACKGROUND,0) ||
       !pxa_ui_set_event_mask(&tx,1,PXA_UI_EVENT_MASK_POINTER|PXA_UI_EVENT_MASK_CONTROLLER_STATE) || !pxa_ui_transaction_commit(&tx))return PXA_STATUS_INTERNAL;
    for(unsigned i=0;i<256;++i)colors[i]=nes_core_color(i);
    frontend_reset_video();
    update_locale();
    /* Optional acceleration: an older Host still uses the portable renderer. */
    pxa_game_render_create_raster(T_RASTER,256);
    int r=request_display_surface();if(r)return r;
    r=pxa_clock_set_period(16);if(r)return r;pxa_clock_limits(T_LIMITS);
    pxa_fs_request_app_media_path(T_MEDIA_PATH);
    pxa_fs_request_path(PXA_FS_MAKE_DIRECTORY,T_MKDIR,"roms",4);
    pxa_directory_grant_restore(&library_folder);
    open_library();emulator_audio_preferences_start(&audio_preferences, apply_audio_preference);
    return 0;
}
void pxa_app_stop(uint32_t reason) {
    (void)reason;
    /* Host has already revoked handles. Core imports are forbidden on stop. */
    nes_core_close();close_handle(&rom_file.handle);free(rom_data);free(save_data);free(slot_data);slot_data=NULL;slot_phase=0;slot_dir=slot_file=0;rom_data=save_data=NULL;
}
int32_t pxa_app_on_event(const uint8_t *data,uint32_t size) {
    pxa_event_t e;if(!pxa_parse_event(data,size,&e))return PXA_EVENT_UNHANDLED;
    if (library_folder_event(&e)) return PXA_EVENT_HANDLED;
    if (emulator_audio_preferences_event(&audio_preferences, &e, apply_audio_preference)) {
        if (audio_preferences.error) nes_port_log("Sound preference storage status=%d", audio_preferences.error);
        return PXA_EVENT_HANDLED;
    }
    if(e.service==PXA_GAME_RENDER_SERVICE && e.token==T_RASTER){
        pxa_game_render_raster_result_t r;
        if(pxa_game_render_parse_raster(&e,T_RASTER,&r) && !r.status)
            raster_context=r.handle;
        nes_port_log("NES RASTER context=%u",(unsigned)(raster_context!=0));
        return PXA_EVENT_HANDLED;
    }
    int locale_changed=pxa_i18n_handle_event(&i18n,&e);
    if(locale_changed){if(locale_changed==1)update_locale();return PXA_EVENT_HANDLED;}

    uint64_t now;if(pxa_clock_parse_tick(&e,&now)){tick(now);return PXA_EVENT_HANDLED;}
    if(e.token==T_STATS && e.service==PXA_SURFACE_SERVICE) {
        pxa_surface_state_t state;
        if(pxa_surface_parse_state(&e,T_STATS,&state) && !state.status)
            nes_port_log("NES DISPLAY version=" NES_APP_VERSION " wall_us=%llu submitted=%llu consumed=%llu replaced=%llu free=%u",
                (unsigned long long)micros(),(unsigned long long)state.submitted_frames,
                (unsigned long long)state.presented_frames,(unsigned long long)state.replaced_frames,state.free_buffers);
        return PXA_EVENT_HANDLED;
    }
    pxa_ui_environment_t env;
    if(pxa_ui_parse_environment_event(&e,&env)){
        int resized=display_environment_changed(&env);
        if(resized)return resized<0?resized:PXA_EVENT_HANDLED;
        input_density_q16=env.density_q16;menu_environment(&env);release_input();
        frontend_layout_video();update_locale();return PXA_EVENT_HANDLED;
    }
    if(slots_event(&e))return PXA_EVENT_HANDLED;
    pxa_ui_theme_t theme;
    if(pxa_ui_parse_theme_event(&e,&theme)) {menu_theme_apply(&theme);return PXA_EVENT_HANDLED;}
    pxa_ui_pointer_data_t p;if(pxa_ui_parse_pointer(&e,&p)){if(p.phase!=PXA_POINTER_MOVE)nes_port_log("NES INPUT phase=%u x=%d y=%d mode=%u",p.phase,p.x,p.y,mode);pointer(&p);return PXA_EVENT_HANDLED;}
    pxa_ui_controller_data_t c;if(pxa_ui_parse_controller(&e,&c)) {
        if(c.controller<2){uint32_t buttons=c.connected?c.buttons:0;
            uint8_t b=map_buttons(buttons),previous=controller_previous[c.controller];
            uint32_t pressed=buttons&~controller_raw_previous[c.controller];controller_raw_previous[c.controller]=buttons;
            controller_previous[c.controller]=b;controller_connected[c.controller]=c.connected;
            if(background){emu_frame_clear_pad(&game_input, c.controller);return PXA_EVENT_HANDLED;}
            if(!background && c.connected && c.buttons && nes_controls_use_controller(&controls)) {
                emu_frame_clear_touch(&game_input);nes_port_log("NES CONTROLS source=controller player=%u visible=0",c.controller+1);
            }
            if(!controller_connected[0] && !controller_connected[1] && nes_controls_use_touch(&controls))
                nes_port_log("NES CONTROLS source=disconnect visible=%u",nes_controls_visible(&controls));
            if((pressed&PXA_CONTROLLER_X) && (mode==PLAYING || mode==PAUSED)) {
                if(mode==PLAYING)pause_game();else pause_action(0);return PXA_EVENT_HANDLED;
            }
            if((b&12)==12 && (previous&12)!=12 && mode==PLAYING){pause_game();return PXA_EVENT_HANDLED;}
            if(mode!=PLAYING) {
                menu_controller_event(c.controller,pressed,buttons);
                emu_frame_clear_pad(&game_input, c.controller);return PXA_EVENT_HANDLED;
            }
            if (c.connected) emu_frame_set_pad(&game_input, c.controller, b);
            else emu_frame_clear_pad(&game_input, c.controller);
        }return PXA_EVENT_HANDLED;
    }
    uint8_t life;if(pxa_lifecycle_parse(&e,&life)) {
        background=life==PXA_SYSTEM_LIFECYCLE_BACKGROUND;menu_repeat_buttons=0;menu_repeat_at=0;release_input();nes_schedule_reset(&schedule);
        if(background){start_save();nes_audio_fifo_clear(&audio_fifo);if(audio)pxa_audio_flush(++save_cookie+1000,audio);}else redraw=1;
        return PXA_EVENT_HANDLED;
    }
    if(e.service==PXA_WINDOW_SERVICE && e.opcode==PXA_WINDOW_BACK_REQUESTED){
        if(exit_requested==2){exit_requested=0;return 0;}
        if(slot_phase)return PXA_EVENT_HANDLED;
        if(mode==PLAYING)pause_game();else if(mode==PAUSED)pause_action(0);else if(mode==STATES){mode=PAUSED;redraw=1;}
        else if(mode==MENU){if(audio_preferences.saving || save_pending || writing_save || save_replace_pending)request_exit();else return 0;}
        else return_to_library();return PXA_EVENT_HANDLED;
    }
    if(e.token==T_SURFACE && e.service==PXA_SURFACE_SERVICE) {
        pxa_surface_create_result_t r;if(!pxa_surface_parse_create(&e,T_SURFACE,&r) || r.status)return PXA_STATUS_INTERNAL;
        int resized=display_surface_created(r.handle);if(resized)return resized<0?resized:PXA_EVENT_HANDLED;
        /* Buffers must be packed at the actual negotiated size. */
        int result=pxa_surface_register_buffers(surface,frames,width*height*2,2);if(result!=(int)width*height*4)return PXA_STATUS_INTERNAL;
        unsigned visible=mode==PLAYING || !system_menu_supported;
        surface_visible=!visible;if(!surface_visibility(visible))return PXA_STATUS_INTERNAL;
        return PXA_EVENT_HANDLED;
    }
    if(e.service==PXA_CLOCK_SERVICE && e.token==T_CONFIGURE) {
        pxa_clock_configure_result_t r;
        if(pxa_clock_parse_configure(&e,T_CONFIGURE,8000,&r) && !r.status)display_divisor=1;
        return PXA_EVENT_HANDLED;
    }
    if(e.service==PXA_CLOCK_SERVICE && e.token==T_LIMITS) {
        pxa_clock_limits_result_t r;if(pxa_clock_parse_limits(&e,T_LIMITS,&r) && !r.status && pxa_clock_period_supported(&r.limits,8000))pxa_clock_configure(T_CONFIGURE,8000);
        return PXA_EVENT_HANDLED;
    }
    if(e.service==PXA_FS_SERVICE) {
        if(e.token==T_ROM_IMPORT) {import_completed(&e);return PXA_EVENT_HANDLED;}
        if(e.token==T_MEDIA_PATH) {
            if(pxa_fs_parse_app_media_path(&e,T_MEDIA_PATH,media_display_path,sizeof(media_display_path))) {
                nes_port_log("NES SD media=%s",media_display_path);
                if(mode==MENU)redraw=1;
            }
            return PXA_EVENT_HANDLED;
        }
        if(e.token==T_ROOT) {
            pxa_fs_root_result_t r;if(pxa_fs_parse_root(&e,T_ROOT,&r) && !r.status){media=r.handle;if(source){directory=media;library_read_entry();}}
            else {count=0;library_scanned();}return PXA_EVENT_HANDLED;
        }
        if(e.token==T_DIR) {
            int ok=0;if(e.opcode==PXA_FS_OPEN_AT){pxa_fs_at_result_t r;if(pxa_fs_parse_open_at(&e,T_DIR,&r) && !r.status){directory=r.handle;ok=1;}}
            else {pxa_fs_open_result_t r;if(pxa_fs_parse_open(&e,T_DIR,&r) && !r.status){directory=r.handle;ok=1;}}
            if(ok)library_read_entry();else {count=0;library_scanned();}return PXA_EVENT_HANDLED;
        }
        if (e.token == T_ENTRY) {
            if (!scan_pending) return PXA_EVENT_HANDLED;
            if (!directory) { library_scanned(); return PXA_EVENT_HANDLED; }
            pxa_fs_directory_result_t r;
            int parsed=pxa_fs_parse_directory(&e,T_ENTRY,&r);
            if (!parsed || r.status) {
                nes_port_log("LIBRARY skipped entry status=%d",parsed?r.status:PXA_STATUS_INVALID_ARGUMENT);
                /* Only entry-local failures advance past a bad name/file. A
                 * revoked or unavailable directory ends this scan. Bound retries
                 * for a backend that fails repeatedly without advancing. */
                if (++scan_errors<16 && (!parsed || r.status==PXA_STATUS_IO_ERROR ||
                    r.status==PXA_STATUS_LIMIT_EXCEEDED || r.status==PXA_STATUS_INTERNAL))
                    library_read_entry();
                else library_scanned();
            } else if (r.end) library_scanned();
            else {
                scan_errors=0;
                if (r.kind==PXA_FS_KIND_REGULAR && (r.name_size>4 && r.name[r.name_size-4]=='.' && tolower(r.name[r.name_size-3])=='n' && tolower(r.name[r.name_size-2])=='e' && tolower(r.name[r.name_size-1])=='s')) {
                    if (!emu_rom_names_append(&rom_names[source], r.name, r.name_size)) {
                        scan_pending=0;
                        if (directory == media || directory == library_folder.root) directory = 0;
                        else close_handle(&directory);
                        fail("ROM list allocation failed");
                        return PXA_EVENT_HANDLED;
                    }
                    names=rom_names[source].items;
                    count = rom_names[source].count;
                }
                library_read_entry();
            }
            return PXA_EVENT_HANDLED;
        }
        const unsigned rom_event = rom_load_reply(&e);
        if (rom_event && (mode != LOADING || e.token != rom_load_token(rom_event))) {
            discard_rom_reply(&e, rom_event);
            return PXA_EVENT_HANDLED;
        }
        if(rom_event==T_ROM) {
            if(e.opcode==PXA_FS_OPEN_AT) {
                pxa_fs_at_result_t r;if(!pxa_fs_parse_open_at(&e, e.token, &r) || r.status){fail("Cannot open cartridge file");return PXA_EVENT_HANDLED;}
                file=r.handle;rom_size=r.size;
            }else {
                pxa_fs_open_result_t r;if(!pxa_fs_parse_open(&e, e.token, &r) || r.status){fail("Cannot open flash ROM");return PXA_EVENT_HANDLED;}
                file = r.handle;
                if (pxa_fs_request_seek(rom_load_token(T_ROM + 100), file, 0, PXA_FS_SEEK_END)) {
                    close_handle(&file);
                    fail("Cannot determine ROM size");
                }
                return PXA_EVENT_HANDLED;
            }
        }
        if(rom_event==T_ROM+100) {
            pxa_fs_seek_result_t r;if(!pxa_fs_parse_seek(&e, e.token, &r) || r.status){close_handle(&file);fail("Cannot determine ROM size");return PXA_EVENT_HANDLED;}
            rom_size = r.position;
            if (pxa_fs_request_seek(rom_load_token(T_ROM + 101), file, 0, PXA_FS_SEEK_START)) {
                close_handle(&file);
                fail("Cannot seek ROM");
            }
            return PXA_EVENT_HANDLED;
        }
        if(rom_event==T_ROM+101) {pxa_fs_seek_result_t r;if(!pxa_fs_parse_seek(&e, e.token, &r) || r.status){close_handle(&file);fail("Cannot seek ROM");return PXA_EVENT_HANDLED;}}
        if(rom_event==T_ROM_REWIND){
            pxa_fs_seek_result_t r;
            if(!file || !rom_paged || rom_used!=rom_size)return PXA_EVENT_HANDLED;
            if(!pxa_fs_parse_seek(&e,e.token,&r) || r.status || r.position){
                close_handle(&file);fail("Cannot rewind verified ROM");
            }else finish_rom();
            return PXA_EVENT_HANDLED;
        }
        if(rom_event==T_ROM || rom_event==T_ROM+101) {
            if(rom_size<16 || rom_size>NES_ROM_LIMIT){close_handle(&file);fail("ROM size invalid (max 6 MiB)");return PXA_EVENT_HANDLED;}
            rom_stream_crc=0;
            rom_data=pxa_rom_stream_buffer(rom_size,&rom_paged,&rom_stream_capacity);
            if(!rom_data){close_handle(&file);fail("Not enough memory for ROM");return PXA_EVENT_HANDLED;}
            rom_crc_start=16;
            return PXA_EVENT_HANDLED;
        }
        if(rom_event==T_SAVE_READ) {
            pxa_fs_open_result_t r;save_used=0;
            if(pxa_fs_parse_open(&e, e.token, &r) && !r.status) {
                size_t n;nes_core_sram(&n);
                uint8_t *p=n?realloc(save_data,n):NULL;
                if(!p){pxa_close_handle(r.handle);game_ready();}
                else {save_data=p;file=r.handle;}
            } else game_ready();
            return PXA_EVENT_HANDLED;
        }
        if(e.token==T_SAVE_WRITE) {
            pxa_fs_open_result_t r;save_pending=0;
            if(pxa_fs_parse_open(&e,T_SAVE_WRITE,&r) && !r.status){save_file=r.handle;writing_save=1;save_used=0;}
            else {save_failed=1;redraw=1;nes_port_log("NES SRAM open failed");}return PXA_EVENT_HANDLED;
        }
        if(e.token==T_SAVE_REPLACE) {
            int32_t status;save_replace_pending=0;
            if(pxa_fs_parse_status(&e,T_SAVE_REPLACE,PXA_FS_REPLACE,&status) && !status){saved_crc=pending_save_crc;save_baseline_valid=1;redraw=1;nes_port_log("NES SRAM SAVED bytes=%u crc=%08x",(unsigned)save_size,saved_crc);}
            else {save_failed=1;redraw=1;nes_port_log("NES SRAM atomic replace failed");}return PXA_EVENT_HANDLED;
        }
    }
    pxa_permission_revoked_t revoked;
    if(pxa_permission_parse_revoked(&e,&revoked) && revoked.name_size==14 &&
       !memcmp(revoked.name,"audio.playback",14)) {
        audio_failure("permission-revoked",PXA_STATUS_DENIED);
        return PXA_EVENT_HANDLED;
    }
    if(e.token==T_AUDIO_PERMISSION && e.service==PXA_PERMISSION_SERVICE) {
        pxa_permission_acquire_result_t r;
        if(!pxa_permission_parse_acquire(&e,T_AUDIO_PERMISSION,&r) || r.status)audio_failure("permission",r.status?r.status:-1);
        else if(!audio_requested)pxa_close_handle(r.handle);
        else {permission=r.handle;int status=pxa_audio_open_media(T_AUDIO_OPEN,permission);if(status)audio_failure("open-request",status);}
    }
    if(e.token==T_AUDIO_OPEN && e.service==PXA_AUDIO_SERVICE) {
        pxa_audio_open_result_t r;
        int parsed=pxa_audio_parse_open(&e,T_AUDIO_OPEN,&r);
        if(parsed && !r.status)audio_pending=r.handle;
        if(!parsed || r.status || r.channels!=1 || r.sample_rate!=16000 || !audio_requested)
            audio_failure("open-format",r.status?r.status:-1);
        else {int status=pxa_audio_commit_gain(T_AUDIO_GAIN,audio_pending,-6*256);if(status)audio_failure("gain-request",status);}
    }
    if(e.token==T_AUDIO_GAIN && e.service==PXA_AUDIO_SERVICE) {
        int32_t status=0;
        if(pxa_audio_parse_status(&e,T_AUDIO_GAIN,PXA_AUDIO_COMMIT_GRAPH,&status) && !status && audio_pending && audio_requested) {
            audio=audio_pending;audio_pending=0;redraw=1;
            nes_port_log("NES SOUND ON rate=16000 channels=1 gain_db=-6");
        } else audio_failure("gain",status?status:-1);
    }
    return PXA_EVENT_HANDLED;
}
