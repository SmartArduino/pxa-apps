/* Exercise actual PXA event codecs: separate pads, twelve buttons and menu chord. */
#include "../main.c"
#include <assert.h>
static unsigned control_calls, surface_creates;
int32_t pxa_call(uint32_t route,uint64_t token,const uint8_t *data,uint32_t size) {
    (void)token;
    (void)data;
    (void)size;
    ++control_calls;
    if ((uint16_t)route == PXA_SURFACE_SERVICE && (route >> 16) == PXA_SURFACE_CREATE)
        ++surface_creates;
    return 0;
}
static unsigned surface_ready,surface_presented,surface_registered;
static const uint64_t audio_session = UINT64_C(1) << 32;
static int32_t audio_result;
static unsigned audio_writes, audio_bytes;
static const uint8_t *audio_data;
#if EMU_NATIVE_RGB565_SCALE
static pxa_game_render_rgb565_header_wire_t raster_target;
static pxa_game_render_rgb565_command_wire_t raster_source;
static int32_t raster_result;
#endif
int32_t pxa_io(uint64_t handle,uint32_t operation,uint8_t *data,uint32_t size){
#if EMU_NATIVE_RGB565_SCALE
 if (handle == 456 && operation == PXA_GAME_RENDER_IO_EXECUTE_RGB565) {
  assert(size == PXA_GAME_RENDER_RGB565_HEADER_BYTES + PXA_GAME_RENDER_RGB565_COMMAND_BYTES);
  assert(pxa_game_render_rgb565_header_decode(data, size, &raster_target));
  assert(pxa_game_render_rgb565_command_decode(data + PXA_GAME_RENDER_RGB565_HEADER_BYTES,
                                              PXA_GAME_RENDER_RGB565_COMMAND_BYTES, &raster_source));
  return raster_result;
 }
#endif
 if(handle==audio_session && operation==PXA_AUDIO_IO_WRITE){
  ++audio_writes;audio_bytes=size;audio_data=data;return audio_result;
 }
 if(handle==123 && operation==PXA_SURFACE_IO_REGISTER_BUFFERS){
  assert(size==frame_bytes*2 && ((uintptr_t)data&63)==0);
  ++surface_registered;
  return size;
 }
 if(handle==123 && surface_ready){
  if(operation==PXA_SURFACE_IO_ACQUIRE){assert(size==4);data[0]=0;return 4;}
  if(operation==PXA_SURFACE_IO_PRESENT){assert(size==16);++surface_presented;return 16;}
 }
 return PXA_STATUS_WOULD_BLOCK;
}
static void test_audio_fast_write(void) {
 int16_t pcm[] = {10,20,30,40};
 audio=audio_session;audio_rate=16000;audio_channels=1;
 audio_result=sizeof(pcm);
 enqueue_audio(pcm,4);
 assert(audio_writes==1 && audio_data==(const uint8_t *)pcm && audio_bytes==sizeof(pcm));
 assert(audio_fifo.count==0);

 audio_result=2*sizeof(*pcm);
 enqueue_audio(pcm,4);
 assert(audio_writes==2 && audio_fifo.count==2);
 unsigned count;
 const int16_t *tail=emu_audio_fifo_peek(&audio_fifo,4,&count);
 assert(count==2 && tail[0]==30 && tail[1]==40);
 audio_result=PXA_STATUS_WOULD_BLOCK;
 drain_audio();
 assert(audio_writes==3 && audio_fifo.count==2);
 audio_result=2*sizeof(*pcm);
 drain_audio();
 assert(audio_writes==4 && audio_fifo.count==0);

 audio_result=PXA_STATUS_WOULD_BLOCK;
 enqueue_audio(pcm,4);
 assert(audio_writes==5 && audio_fifo.count==4);
 audio_result=1;
 uint64_t dropped=audio_dropped;
 drain_audio();
 assert(audio_writes==6 && audio_fifo.count==0 && audio==0 && audio_dropped==dropped+4);
 audio_failed=0;
}
static void test_pending_render(void){
 surface=123;pending_buffer=-1;render_pending=1;render_started=1;render_cost_us=80000;
 uint64_t old_frames=n_frames;
 for(unsigned n=0;n<3;++n){tick(1);assert(render_pending && n_frames==old_frames && !surface_presented);}
 frame_pixels=320*240;frame_bytes=frame_pixels*2;surface_stride=320;frames=calloc(2,frame_bytes);assert(frames);
 emu_core_defaults();emu_video_init(&video_renderer,320,240,(emu_display_rect_t){0,0,320,240});
 controls.controller_hidden=1;surface_ready=1;tick(1);
 assert(!render_pending && n_frames==old_frames && surface_presented==1);
 assert(flush_rendered_frame() && surface_presented==1);
 render_pending=1;pause_game();assert(!render_pending);
 free(frames);frames=NULL;emu_video_deinit(&video_renderer);surface=surface_ready=0;
 mode=PLAYING;controls.controller_hidden=0;
}
static void test_display_buffer_registration(void) {
 surface=0;frame_bytes=320*240*2;
 assert(!register_display_buffers() && !surface_registered && !frames);
 surface=123;
 assert(!register_display_buffers() && surface_registered==1 && frames);
 assert(!register_display_buffers() && surface_registered==1);
 free(frames_raw);frames_raw=NULL;frames=NULL;surface=0;
}
static void controller(unsigned player,uint32_t buttons,unsigned connected){
 uint8_t data[32]={0},bytes[256];uint32_t length;
 pxa_store_u32(data,1);pxa_store_u32(data+4,1);pxa_store_u32(data+8,1);
 pxa_store_u16(data+12,PXA_UI_EVENT_CONTROLLER_STATE_KIND);
 data[24]=player;data[25]=connected;pxa_store_u32(data+28,buttons);
 assert(pxa_build_message(bytes,sizeof(bytes),PXA_SERVICE_UI,PXA_UI_EVENT,0,data,sizeof(data),&length));
 assert(pxa_app_on_event(bytes,length)==PXA_EVENT_HANDLED);
}
static void menu_test_reset(void) {
 release_input();memset(controller_previous,0,sizeof(controller_previous));
 memset(controller_raw_previous,0,sizeof(controller_raw_previous));
 memset(controller_connected,0,sizeof(controller_connected));memset(menu_chord,0,sizeof(menu_chord));
 menu_repeat_buttons=0;menu_repeat_at=0;menu_repeat_controller=0;
 pxa_ui_environment_t env={0};menu_environment(&env);
}
#define menu_test_controller controller
#include "menu_contract.h"
#include "theme_contract.h"
#include "library_contract.h"
#if EMU_NATIVE_RGB565_SCALE
static void test_native_rgb565(void) {
    uint16_t *pixels = calloc(854 * 480, sizeof(*pixels));
    assert(pixels && emu_core_video());
    surface_stride = 854;
    emu_video_init(&video_renderer, 854, 480, (emu_display_rect_t){0, 0, 854, 480});
    raster_context = 456;
    raster_result = 64;
    const unsigned before = native_frames;
    assert(native_resolve(pixels) && native_frames == before + 1);
    assert(raster_target.count == 1 && raster_target.target_pitch == 1708);
    assert(raster_target.target_offset == (uint32_t)(uintptr_t)(pixels +
        video_renderer.view_y * 854 + video_renderer.view_x));
    assert(raster_target.target_width == video_renderer.view_width &&
           raster_target.target_height == video_renderer.view_height);
    assert(raster_source.source_offset == (uint32_t)(uintptr_t)emu_core_video() &&
           raster_source.source_pitch == emu_core_info.stride * 2 &&
           raster_source.source_width == EMU_VIDEO_WIDTH &&
           raster_source.source_height == EMU_VIDEO_HEIGHT);
    assert(raster_source.kind == PXA_GAME_RENDER_RGB565_BLIT &&
           raster_source.flags == 0 && raster_source.light == 255);

    raster_result = PXA_STATUS_WOULD_BLOCK;
    assert(!native_resolve(pixels) && raster_context == 456);
    raster_result = PXA_STATUS_UNSUPPORTED;
    assert(!native_resolve(pixels) && !raster_context);
    assert(!native_resolve(pixels));
    free(pixels);
    emu_video_deinit(&video_renderer);
}
#endif
static void test_save_baseline(const char *path) {
 FILE *f=fopen(path,"rb");assert(f);fseek(f,0,SEEK_END);long bytes=ftell(f);assert(bytes>0);rewind(f);
 uint8_t *rom=malloc((size_t)bytes);assert(rom && fread(rom,1,(size_t)bytes,f)==(size_t)bytes);fclose(f);
 assert(!emu_core_load(rom,(size_t)bytes));rom_loaded=1;saved_crc=0;
#if EMU_NATIVE_RGB565_SCALE
 test_native_rgb565();
#endif
 strcpy(save_path,"test.sav");strcpy(save_tmp,"test.sav.tmp");
 size_t size=emu_core_save_size();
 if(size) {
  remember_save_baseline();assert(save_baseline_valid && save_data);uint32_t baseline=saved_crc;
  unsigned before=control_calls;start_save();assert(!save_pending && control_calls==before);
  save_baseline_valid=0;start_save();assert(save_pending);save_pending=0;
  remember_save_baseline();before=control_calls;
  uint8_t *changed=malloc(size);assert(changed && emu_core_save_export(changed,size));
  changed[size/2]^=0x5a;assert(emu_core_save_import(changed,size));free(changed);
  start_save();assert(save_pending && control_calls>before && saved_crc==baseline && pending_save_crc!=baseline);
  /* A failed/incomplete write must not acknowledge the modified progress. */
  save_pending=0;before=control_calls;start_save();assert(save_pending && control_calls>before && saved_crc==baseline);
 }
 save_pending=rom_loaded=0;free(save_data);save_data=NULL;emu_core_close();free(rom);
}
#include "import_contract.h"
#include "display_resize_contract.h"
static void test_game_surface_on_demand(void) {
    pxa_ui_environment_t env = {
        .width = 480, .height = 854, .density_q16 = 65536, .features = EMU_UI_SIZED_TEXT,
    };
    surface = 0;
    display_environment = env;
    menu_environment(&env);
    const unsigned before = surface_creates;
    env.width = 854;
    env.height = 480;
    assert(display_environment_changed(&env) == 1);
    assert(width == 854 && height == 480 && !surface && !display_surface_pending);
    assert(surface_creates == before);

    mode = LOADING;
    reading_save = 1;
    assert(!ensure_display_surface() && display_surface_pending);
    assert(surface_creates == before + 1);
    game_ready();
    assert(mode == LOADING && display_game_pending && !reading_save && !rom_loaded);
    assert(surface_creates == before + 1);
    mode = MENU;
    display_game_pending = 0;
    assert(!display_surface_created(123) && !display_surface_pending);
    assert(surface_creates == before + 1);
    assert(!pxa_close_handle(surface));
    surface = 0;
    puts("PASS: rotated retained library needs no surface and cartridge waits for a pending display");
}

int main(int argc,char **argv){
 assert(argc==2);test_save_baseline(argv[1]);
 emu_controls_init(&controls,320,240,(emu_display_rect_t){0,0,320,240});mode=PLAYING;background=0;release_input();
 test_audio_fast_write();
 test_display_buffer_registration();
 test_pending_render();
 const uint32_t host[]={PXA_CONTROLLER_UP,PXA_CONTROLLER_DOWN,PXA_CONTROLLER_LEFT,PXA_CONTROLLER_RIGHT,
  PXA_CONTROLLER_A,PXA_CONTROLLER_B,PXA_CONTROLLER_X,PXA_CONTROLLER_Y,PXA_CONTROLLER_L,PXA_CONTROLLER_R,PXA_CONTROLLER_SELECT,PXA_CONTROLLER_START};
 const uint16_t game[]={EMU_PAD_UP,EMU_PAD_DOWN,EMU_PAD_LEFT,EMU_PAD_RIGHT,EMU_PAD_A,EMU_PAD_B,EMU_PAD_X,EMU_PAD_Y,EMU_PAD_L,EMU_PAD_R,EMU_PAD_SELECT,EMU_PAD_START};
 for(unsigned i=0;i<12;++i){controller(0,host[i],1);assert(pad[0]==game[i] && !pad[1] && mode==PLAYING);}
 assert(controls.controller_hidden);
 controller(1,PXA_CONTROLLER_B|PXA_CONTROLLER_R,1);assert(pad[1]==(EMU_PAD_B|EMU_PAD_R) && pad[0]==EMU_PAD_START);
 controller(0,0,0);assert(!pad[0] && pad[1] && controls.controller_hidden);
 controller(1,0,0);assert(!pad[1] && !controls.controller_hidden);
 controller(0,PXA_CONTROLLER_START|PXA_CONTROLLER_SELECT,1);assert(mode==PAUSED && !pad[0]);
 controller(0,PXA_CONTROLLER_START|PXA_CONTROLLER_SELECT,1);assert(mode==PAUSED);
 controller(0,PXA_CONTROLLER_START,1);assert(!pad[0] && mode==PAUSED);
 controller(0,0,1);controller(0,PXA_CONTROLLER_START|PXA_CONTROLLER_SELECT,1);assert(mode==PLAYING && !pad[0]);
 controller(0,0,0);
 pxa_ui_pointer_data_t p={.phase=PXA_POINTER_DOWN,.x=160,.y=50};pointer(&p);assert(mode==PLAYING && !touches[0]);
 emu_control_button_t *right=&controls.buttons[EMU_CONTROL_RIGHT],*a=&controls.buttons[EMU_CONTROL_A];
 p.x=right->x+right->w/2;p.y=right->y+right->h/2;pointer(&p);assert(touches[0]==EMU_PAD_RIGHT);
 p.pointer_id=1;p.x=a->x+a->w/2;p.y=a->y+a->h/2;pointer(&p);assert(touches[0]==EMU_PAD_RIGHT && touches[1]==EMU_PAD_A);
 p.phase=PXA_POINTER_UP;pointer(&p);assert(touches[0]==EMU_PAD_RIGHT && !touches[1]);
 p.pointer_id=0;pointer(&p);assert(!touches[0]);
 char extension[16];size_t length=strcspn(EMU_EXTENSIONS,"|");assert(length<sizeof(extension));
 memcpy(extension,EMU_EXTENSIONS,length);extension[length]=0;test_library_contract(extension);
 test_media_path_contract();
 test_theme_contract();
 test_menu_contract();
 puts("PASS: 12 gamepad buttons, independent players, auto hide, menu chord and multi-touch");
 test_import_contract();
 test_display_resize_contract();
 test_game_surface_on_demand();
}
