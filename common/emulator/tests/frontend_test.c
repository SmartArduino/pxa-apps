/* Exercise actual PXA event codecs: separate pads, twelve buttons and menu chord. */
#include <stdint.h>
#include <time.h>

static uint64_t test_time_us;
static int frontend_clock_gettime(clockid_t clock, struct timespec *time) {
    if (!test_time_us) return clock_gettime(clock, time);
    time->tv_sec = test_time_us / 1000000;
    time->tv_nsec = (test_time_us % 1000000) * 1000;
    return 0;
}

#define clock_gettime frontend_clock_gettime
#include "../main.c"
#undef clock_gettime
#include <assert.h>
static unsigned control_calls, surface_creates, surface_layer_configs;
static uint64_t last_closed_handle;
int32_t pxa_call(uint32_t route,uint64_t token,const uint8_t *data,uint32_t size) {
    (void)token;
    if (route == (PXA_CORE_SERVICE | PXA_CORE_CLOSE_HANDLE << 16) && size == 8)
        last_closed_handle = pxa_load_u64(data);
    ++control_calls;
    if ((uint16_t)route == PXA_SURFACE_SERVICE && (route >> 16) == PXA_SURFACE_CREATE)
        ++surface_creates;
    if ((uint16_t)route == PXA_SURFACE_SERVICE && route >> 16 == PXA_SURFACE_CONFIGURE_LAYER)
        ++surface_layer_configs;
    return 0;
}
static unsigned surface_ready,surface_present_blocked,surface_presented,surface_registered;
static const uint64_t audio_session = UINT64_C(1) << 32;
static int32_t audio_result;
static bool accept_audio;
static unsigned audio_writes, audio_bytes;
static const uint8_t *audio_data;
static const uint64_t cartridge_handle = UINT64_C(2) << 32;
static unsigned cartridge_capacity, cartridge_reads, cartridge_bytes;
static unsigned cartridge_short_read, cartridge_blocked, cartridge_read_us;
#if EMU_NATIVE_RGB565_SCALE
static pxa_game_render_rgb565_header_wire_t raster_target;
static pxa_game_render_rgb565_command_wire_t raster_source;
static int32_t raster_result;
#endif
int32_t pxa_io(uint64_t handle,uint32_t operation,uint8_t *data,uint32_t size){
 if(handle==cartridge_handle && operation==PXA_FS_IO_READ) {
  ++cartridge_reads;
  test_time_us+=cartridge_read_us;
  if(size>cartridge_capacity)return PXA_STATUS_INVALID_ARGUMENT;
  if(cartridge_blocked)return PXA_STATUS_WOULD_BLOCK;
  if(cartridge_short_read && size>cartridge_short_read)size=cartridge_short_read;
  for(unsigned i=0;i<size;++i)data[i]=(uint8_t)((cartridge_bytes+i)%239u);
  cartridge_bytes+=size;
  return size;
 }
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
  ++audio_writes;audio_bytes=size;audio_data=data;return accept_audio ? (int32_t)size : audio_result;
 }
 if(handle==123 && operation==PXA_SURFACE_IO_REGISTER_BUFFERS){
  assert(size==frame_bytes*2 && ((uintptr_t)data&63)==0);
  ++surface_registered;
  return size;
 }
 if(handle==123 && surface_ready){
  if(operation==PXA_SURFACE_IO_ACQUIRE){assert(size==4);data[0]=0;return 4;}
  if(operation==PXA_SURFACE_IO_PRESENT){
   assert(size==16);
   if(surface_present_blocked)return PXA_STATUS_WOULD_BLOCK;
   ++surface_presented;return 16;
  }
 }
 return PXA_STATUS_WOULD_BLOCK;
}
static void test_cartridge_stream(void) {
    mode = LOADING;
    file = cartridge_handle;
    const unsigned first_slice = ROM_STREAM_MAX_CALLS * ROM_STREAM_READ_BYTES;
    rom_size = first_slice + 2 * ROM_STREAM_READ_BYTES;
    rom_used = rom_paged = rom_stream_calls = 0;
    rom_stream_capacity = cartridge_capacity = ROM_STREAM_READ_BYTES;
    rom_data = malloc(rom_size);
    assert(rom_data);
    test_time_us = 100000;
    io_tick();
    assert(rom_used == first_slice && rom_stream_calls == ROM_STREAM_MAX_CALLS);
    assert(cartridge_reads == ROM_STREAM_MAX_CALLS && cartridge_bytes == rom_used);

    cartridge_blocked = 1;
    io_tick();
    assert(rom_used == first_slice && cartridge_reads == ROM_STREAM_MAX_CALLS + 1);
    cartridge_blocked = 0;
    cartridge_short_read = 137;
    cartridge_read_us = ROM_STREAM_SLICE_US / 8 + 1;
    cartridge_capacity = PXA_ROM_LEGACY_READ_BYTES;
    io_tick();
    /* One rejected large call, then seven successful partial reads at the
     * same cursor. The fallback applies for the remaining cartridge. */
    assert(rom_stream_capacity == PXA_ROM_LEGACY_READ_BYTES);
    assert(rom_used == first_slice + 7 * 137 && cartridge_bytes == rom_used);
    assert(cartridge_reads == ROM_STREAM_MAX_CALLS + 9 && rom_stream_calls == cartridge_reads);
    for(size_t i=0;i<rom_used;++i)assert(rom_data[i]==(uint8_t)(i%239u));
    free(rom_data);
    rom_data = NULL;
    file = 0;
    rom_used = rom_size = 0;
    test_time_us = cartridge_read_us = 0;
    mode = MENU;
}
static int32_t cartridge_event(uint16_t service, uint16_t opcode, uint64_t token,
                               const void *body, uint32_t size) {
    uint8_t packet[96];
    uint32_t written;
    assert(pxa_build_message(packet, sizeof(packet), service, opcode, token, body, size, &written));
    return pxa_app_on_event(packet, written);
}

static void test_cartridge_cancel(void) {
    library_ready = true;
    mode = LOADING;
    rom_load_generation = 1;
    const uint64_t old = rom_load_token(T_ROM);
    file = cartridge_handle;
    rom_data = malloc(512);
    assert(rom_data);
    reading_save = display_game_pending = 1;
    assert(cartridge_event(PXA_WINDOW_SERVICE, PXA_WINDOW_BACK_REQUESTED, 0, NULL, 0) ==
           PXA_EVENT_HANDLED);
    assert(mode == MENU && library_ready && menu_focus == MENU_FOCUS_LIST);
    assert(!file && !rom_data && !reading_save && !display_game_pending);
    assert(last_closed_handle == cartridge_handle);

    mode = LOADING;
    ++rom_load_generation;
    const uint64_t replacement = UINT64_C(3) << 32;
    uint8_t open[32] = {0};
    pxa_store_u64(open + 4, replacement);
    open[12] = 1;
    pxa_store_u64(open + 24, 512 * 1024);
    assert(cartridge_event(PXA_FS_SERVICE, PXA_FS_OPEN_AT, old, open, sizeof(open)) ==
           PXA_EVENT_HANDLED);
    assert(!file && !rom_data && last_closed_handle == replacement);
    pxa_store_u64(open + 4, cartridge_handle);
    assert(cartridge_event(PXA_FS_SERVICE, PXA_FS_OPEN_AT, rom_load_token(T_ROM), open, sizeof(open)) ==
           PXA_EVENT_HANDLED);
    assert(file == cartridge_handle && (rom_data || rom_paged));
    if(rom_data) {
        const size_t capacity = EMU_ROM_CAPACITY(rom_size);
        for(size_t i=rom_size;i<capacity;++i)assert(rom_data[i]==0);
    }
    const uint64_t pending_save = rom_load_token(T_SAVE_READ);
    assert(cartridge_event(PXA_WINDOW_SERVICE, PXA_WINDOW_BACK_REQUESTED, 0, NULL, 0) ==
           PXA_EVENT_HANDLED);
    assert(mode == MENU && !file && !rom_data && last_closed_handle == cartridge_handle);
    pxa_store_u64(open + 4, replacement);
    assert(cartridge_event(PXA_FS_SERVICE, PXA_FS_OPEN, pending_save, open, 12) ==
           PXA_EVENT_HANDLED);
    assert(!file && !reading_save && last_closed_handle == replacement);
    rom_used = rom_size = rom_paged = 0;
    library_ready = false;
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
static uint8_t *load_frontend_rom(const char *path) {
    FILE *file = fopen(path, "rb");
    assert(file && !fseek(file, 0, SEEK_END));
    long size = ftell(file);
    assert(size > 0);
    rewind(file);
    uint8_t *rom = malloc((size_t)size);
    assert(rom && fread(rom, 1, (size_t)size, file) == (size_t)size);
    fclose(file);
    assert(!emu_core_load(rom, (size_t)size));
    return rom;
}

static void test_pending_render(const char *path) {
    uint8_t *rom = load_frontend_rom(path);
    const uint64_t period = (UINT64_C(1000000) * EMU_FRAME_CYCLES + EMU_CLOCK_HZ - 1) / EMU_CLOCK_HZ;
    surface = 123;
    frame_pixels = 320 * 240;
    frame_bytes = frame_pixels * 2;
    surface_stride = 320;
    frames = calloc(2, frame_bytes);
    assert(frames);
    emu_video_init(&video_renderer, 320, 240, (emu_display_rect_t){0, 0, 320, 240});
    controls.controller_hidden = 1;
    audio = audio_session;
    audio_rate = 16000;
    audio_channels = 1;
    accept_audio = true;
    emu_core_set_audio_enabled(true);
    emu_audio_configure(&audio_state, audio_rate, audio_channels);

    test_time_us = metric_at = 100000;
    emu_schedule_reset(&schedule);
    emu_pacer_reset(&pacer);
    pacer.credit_q16 = pacer.interval_q16;
    tick(test_time_us);
    test_time_us += period;
    tick(test_time_us);
    assert(n_frames == 1 && render_pending && !surface_presented);
    const unsigned writes = audio_writes;

    /* A release arriving before the next game frame can still present it. */
    test_time_us += period / 2;
    tick(test_time_us);
    assert(n_frames == 1 && render_pending && audio_writes == writes);
    surface_ready = 1;
    tick(test_time_us);
    assert(n_frames == 1 && !render_pending && surface_presented == 1);

    surface_ready = 0;
    pacer.credit_q16 = pacer.interval_q16;
    test_time_us += period;
    tick(test_time_us);
    assert(n_frames == 2 && render_pending && surface_presented == 1);
    for (unsigned step = 3; step <= 5; ++step) {
        test_time_us += period;
        tick(test_time_us);
        assert(n_frames == step && surface_presented == 1);
        if (step == 3) assert(!render_pending);
    }
    assert(audio_writes >= writes + 4 && !audio_fifo.count);

    /* A completed Surface buffer can also wait for the Host to accept its
     * submission. Simulation keeps moving and the retry does not repaint. */
    surface_ready = surface_present_blocked = 1;
    test_time_us += period;
    tick(test_time_us);
    assert(n_frames == 6 && pending_buffer == 0 && surface_presented == 1);
    const uint64_t painted = paint_frames;
    test_time_us += period;
    tick(test_time_us);
    assert(n_frames == 7 && pending_buffer == 0 && paint_frames == painted);
    surface_present_blocked = 0;
    tick(test_time_us);
    assert(n_frames == 7 && pending_buffer == -1 && surface_presented == 2);

    render_pending = 1;
    pause_game();
    assert(!render_pending);
    accept_audio = false;
    audio = 0;
    test_time_us = 0;
    free(frames);
    frames = NULL;
    emu_video_deinit(&video_renderer);
    emu_core_close();
    free(rom);
    surface = surface_ready = 0;
    mode = PLAYING;
    controls.controller_hidden = 0;
    puts("PASS: display stalls retain a short-lived frame, maintain game and PCM timing, and recover");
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
    video_renderer.cache_valid = 3;
    assert(native_resolve(pixels, 0) && native_frames == before + 1);
    assert(video_renderer.cache_valid == 2);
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

#if EMU_ADAPTIVE_RGB565_SCALE
    const uint64_t previous_differential = differential_frames;
    const uint64_t previous_fallback = native_fallback;
    for (unsigned frame = 1; frame < EMU_SPARSE_FRAME_LIMIT; ++frame)
        assert(native_resolve(pixels, 0));
    assert(!native_resolve(pixels, 0) && raster_context == 456);
    assert(video_renderer.cache_valid == 2);
    assert(differential_frames == previous_differential + 1 && native_fallback == previous_fallback);
    emu_video_set_fit(&video_renderer, video_renderer.area, video_renderer.fit);
#endif

    raster_result = PXA_STATUS_WOULD_BLOCK;
    assert(!native_resolve(pixels, 1) && raster_context == 456);
    raster_result = PXA_STATUS_UNSUPPORTED;
    assert(!native_resolve(pixels, 1) && !raster_context);
    assert(!native_resolve(pixels, 1));
    free(pixels);
    emu_video_deinit(&video_renderer);
}
#endif
static void test_save_baseline(const char *path) {
 uint8_t *rom=load_frontend_rom(path);rom_loaded=1;saved_crc=0;
#if EMU_NATIVE_RGB565_SCALE
 test_native_rgb565();
#endif
 strcpy(save_path,"test.sav");strcpy(save_tmp,"test.sav.tmp");
 size_t size=emu_core_save_size();
 if(size) {
  remember_save_baseline();assert(save_baseline_valid && save_data);uint32_t baseline=saved_crc;
  unsigned before=control_calls;start_save();assert(!save_pending && control_calls==before);
  save_failed=1;start_save();assert(!save_failed && !save_pending && control_calls==before);
  save_baseline_valid=0;start_save();assert(save_pending);save_pending=0;
  remember_save_baseline();before=control_calls;
  uint8_t *changed=malloc(size);assert(changed && emu_core_save_export(changed,size));
  changed[size/2]^=0x5a;assert(emu_core_save_import(changed,size));free(changed);
  start_save();assert(save_pending && control_calls>before && saved_crc==baseline && pending_save_crc!=baseline);
  /* Returning after a snapshot restore must save the modified cartridge,
   * even though the user has not resumed gameplay. */
  save_pending=0;before=control_calls;
  mode=PAUSED;snapshot_restored=true;
  pause_action(1);
  assert(mode==PAUSED && library_return_pending && !snapshot_restored);
  assert(save_pending && control_calls>before && saved_crc==baseline);
  library_return_pending=false;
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
    static char *fixture_names[] = {"Cartridge"};
    char **previous_names = names;
    names = fixture_names;
    selected = 0;
    uint8_t create[24] = {0};
    pxa_store_u64(create + 4, 123);
    pxa_store_u32(create + 12, width * 2);
    pxa_store_u32(create + 16, width * height * 2);
    create[20] = 2;
    const unsigned prior_configs = surface_layer_configs;
    assert(cartridge_event(PXA_SURFACE_SERVICE, PXA_SURFACE_CREATE, T_SURFACE, create, sizeof(create)) ==
           PXA_EVENT_HANDLED);
    assert(mode == PLAYING && surface_visible && !display_game_pending && !display_surface_pending);
    assert(surface_creates == before + 1 && surface_layer_configs == prior_configs + 1);
    mode = MENU;
    rom_loaded = 0;
    names = previous_names;
    assert(!pxa_close_handle(surface));
    surface = 0;
    frontend_reset_video();
    puts("PASS: first game Surface is configured visible once, after deferred library launch");
}

static void tap_menu_box(menu_box_t box, unsigned phase) {
    pxa_ui_pointer_data_t event = {.phase = phase};
    menu_pointer(&event, box.x + box.w / 2, box.y + box.h / 2);
}

static void test_menu_pointer_contract(void) {
    pxa_i18n_init(&i18n, &pxa_app_i18n_bundle);
    char fitted[192];
    assert(menu_fit_text(fitted, "超级马里奥世界", 52, false) == strlen("超级..."));
    assert(!strcmp(fitted, "超级..."));
    assert(menu_fit_text(fitted, "Small", 99, true) == 5 && !strcmp(fitted, "Small"));
    assert(menu_fit_text(fitted, "Game\nBad", 99, true) == 7 && !strcmp(fitted, "Game..."));

    mode = MENU;
    count = 0;
    scan_pending = import_pending = exit_requested = reading_save = 0;
    file = 0;
    menu_pointer_reset();
    const menu_box_t folder = menu_empty_folder_box();
    tap_menu_box(folder, PXA_POINTER_DOWN);
    assert(!import_pending);
    tap_menu_box(menu_footer(2, false), PXA_POINTER_UP);
    assert(!import_pending && !exit_requested);
    const menu_box_t first = menu_footer(0, false);
    assert(menu_action_at(first.x + first.w + 1, first.y + 3) == MENU_ACTION_NONE);
    const menu_box_t import = menu_footer(1, false);
    tap_menu_box(import, PXA_POINTER_DOWN);
    tap_menu_box(import, PXA_POINTER_UP);
    assert(import_pending && !exit_requested);
    import_pending = 0;

    mode = STATES;
    slot_phase = slot_selected = slot_delete_pending = 0;
    slot_top = slot_base = 0;
    slot_total = slot_cached = 0;
    tap_menu_box(menu_slot_footer(1), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_footer(1), PXA_POINTER_UP);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_UP);
    assert(!slot_selection_available() && !slot_phase && !slot_delete_pending);
    slot_focus = 1;
    menu_controller_action(PXA_CONTROLLER_RIGHT);
    assert(slot_focus == 3);
    menu_controller_action(PXA_CONTROLLER_LEFT);
    assert(slot_focus == 1);

    slot_total = slot_cached = 2;
    const menu_box_t second_slot = {menu_margin() + 8, MENU_LIST_TOP + MENU_LIST_PITCH, 100, 20};
    tap_menu_box(second_slot, PXA_POINTER_DOWN);
    tap_menu_box(second_slot, PXA_POINTER_UP);
    assert(slot_selected == 1 && !slot_phase);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_UP);
    assert(slot_delete_pending && !slot_phase && slot_confirm_focus == 1);
    tap_menu_box(menu_slot_footer(1), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_confirmation(1), PXA_POINTER_UP);
    assert(slot_delete_pending && !slot_phase);
    const menu_box_t first_slot = {menu_margin() + 8, MENU_LIST_TOP, 100, 20};
    tap_menu_box(first_slot, PXA_POINTER_DOWN);
    tap_menu_box(first_slot, PXA_POINTER_UP);
    assert(slot_selected == 1 && slot_delete_pending && !slot_phase);
    menu_controller_action(PXA_CONTROLLER_Y);
    assert(slot_delete_pending && !slot_phase);
    menu_controller_action(PXA_CONTROLLER_A);
    assert(slot_selected == 1 && !slot_delete_pending && !slot_phase && mode == STATES);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_UP);
    // Repeating the original tap cannot delete. It lands inside Cancel.
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_UP);
    assert(!slot_delete_pending && !slot_phase && mode == STATES);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_footer(2), PXA_POINTER_UP);
    menu_controller_action(PXA_CONTROLLER_LEFT);
    assert(slot_delete_pending && !slot_phase && !slot_confirm_focus);
    menu_controller_action(PXA_CONTROLLER_B);
    assert(!slot_delete_pending && !slot_phase && mode == STATES);
    tap_menu_box(menu_slot_footer(3), PXA_POINTER_DOWN);
    tap_menu_box(menu_slot_footer(3), PXA_POINTER_UP);
    assert(mode == PAUSED);
    pause_selected = PAUSE_CHOICES - 1;
    menu_controller_action(PXA_CONTROLLER_START);
    assert(mode == PLAYING && !exit_requested);
    pause_game();
    tap_menu_box(menu_resume_box(), PXA_POINTER_DOWN);
    tap_menu_box(menu_resume_box(), PXA_POINTER_UP);
    assert(mode == PLAYING);

    controls.alpha = 0;
    controls.controller_hidden = 0;
    const emu_control_button_t *pause = &controls.buttons[EMU_CONTROL_MENU];
    pxa_ui_pointer_data_t event = {
        .phase = PXA_POINTER_DOWN, .x = pause->x + pause->w / 2, .y = pause->y + pause->h / 2
    };
    pointer(&event);
    assert(mode == PLAYING && pause_pointer);
    event.phase = PXA_POINTER_UP;
    pointer(&event);
    assert(mode == PAUSED && !pause_pointer);
    controls.alpha = 3;
    puts("PASS: bounded UTF-8 text, button release, touch selection and hidden-controls pause");
}

#ifdef EMU_LIBRARY_NOTICE
static void test_library_notice(void) {
    const pxa_i18n_t saved_i18n = i18n;
    const unsigned saved_mode = mode, saved_count = count;
    mode = MENU;
    count = 0;
    const char *locales[] = {"en-US", "zh-CN", "zh"};
    for (unsigned i = 0; i < 3; ++i) {
        const pxa_system_configuration_event_t config = {
            .locale = (const uint8_t *)locales[i], .locale_size = strlen(locales[i])
        };
        assert(pxa_i18n_apply_configuration(&i18n, &config));
        const char *notice = pxa_i18n_cstr(&i18n, EMU_LIBRARY_NOTICE);
        assert(strstr(UI_TITLE, i ? "测试版" : "Beta"));
        assert(!strcmp(notice, i ? "部分游戏可能运行不流畅" : "Some games may stutter."));
        assert(emu_ui_width(UI_TITLE) <= menu_inner_width());
        assert(emu_ui_width(notice) <= menu_inner_width());

        /* The retained menu must send both lines in full before the tabs. */
        uint8_t data[8192];
        pxa_canvas_frame_t frame;
        pxa_canvas_begin(&frame, data, sizeof(data));
        menu_commands = &frame;
        paint_menu(NULL);
        menu_commands = NULL;
        assert(!frame.failed && frame.records > 2);
        const uint8_t *record = data;
        const char *labels[] = {UI_TITLE, notice};
        for (unsigned line = 0; line < 2; ++line) {
            size_t n = strlen(labels[line]);
            assert(record[0] == 12 && pxa_load_u16(record + 2) == 24 + n);
            assert(!memcmp(record + 28, labels[line], n));
            assert(pxa_load_u32(record + 8) + pxa_load_u32(record + 16) <= menu_dp(MENU_TAB_TOP));
            record += 28 + n;
        }
    }
    mode = saved_mode;
    count = saved_count;
    i18n = saved_i18n;
}
#endif

static void test_menu_layout_and_sources(void) {
    const emu_display_rect_t saved_area = menu_area;
    const uint32_t saved_zoom = menu_zoom_q16;
    menu_zoom_q16 = 65536;
    for (unsigned w = 240; w <= 428; w += 188) {
        menu_area = (emu_display_rect_t){0, 0, w, 240};
        const menu_box_t resume = menu_resume_box();
        assert(resume.x * 2 + resume.w == (int)w && resume.y + resume.h <= PAUSE_TOP);
        assert(pause_rows() == PAUSE_CHOICES - 1);
        const menu_box_t import = menu_footer(1, false);
        assert(import.x * 2 + import.w == (int)w && import.w >= 100);
        const menu_box_t remove = menu_slot_footer(2);
        assert(menu_hit(menu_slot_confirmation(1), remove.x + remove.w / 2, remove.y + 5));
    }
    menu_area = (emu_display_rect_t){0, 0, 240, 240};
#ifdef EMU_LIBRARY_NOTICE
    test_library_notice();
#endif
    uint8_t icon_bytes[48];
    pxa_canvas_frame_t icon_frame;
    pxa_canvas_begin(&icon_frame, icon_bytes, sizeof(icon_bytes));
    menu_commands = &icon_frame;
    draw_menu_icon(NULL, 6, 6, MENU_ICON_PLAY, UI_INK);
    menu_commands = NULL;
    assert(icon_frame.records == 1 && icon_frame.length == 31);
    assert(icon_bytes[0] == PXA_CANVAS_DRAW_TEXT_BOX && icon_bytes[24] == PXA_CANVAS_FONT_ICON);
    assert(!memcmp(icon_bytes + 28, PXA_CANVAS_ICON_PLAY, 3));

    source = 0;
    rom_names[0].count = count = 40;
    rom_names[1].count = 20;
    selected = 16;
    page = 14;
    switch_library_source(1);
    selected = 7;
    page = 4;
    switch_library_source(0);
    assert(source == 0 && count == 40 && selected == 16 && page == 14);
    switch_library_source(1);
    assert(source == 1 && count == 20 && selected == 7 && page == 4);
    rom_names[0].count = rom_names[1].count = count = selected = page = 0;
    source_page[0] = source_page[1] = source_selection[0] = source_selection[1] = 0;
    menu_zoom_q16 = saved_zoom;
    menu_area = saved_area;
}

static void test_library_return(void) {
    library_ready = true;
    mode = PAUSED;
    source = 1;
    count = rom_names[1].count = 100;
    page = 59;
    selected = 61;
    media = 81;
    rom_data = malloc(256);
    save_data = malloc(512);
    assert(!video_renderer.previous[0] && !video_renderer.previous[1]);
    video_renderer.previous[0] = malloc(128);
    video_renderer.previous[1] = malloc(128);
    assert(rom_data && save_data && video_renderer.previous[0] && video_renderer.previous[1]);
    rom_loaded = save_pending = 1;
    redraw = reading_save = writing_save = save_replace_pending = save_failed = 0;

    pause_action(1);
    assert(mode == PAUSED && library_return_pending && rom_data && save_data);
    save_pending = 0;
    save_replace_pending = 1;
    library_return_tick();
    assert(mode == PAUSED && library_return_pending);
    save_replace_pending = 0;
    save_failed = 1;
    library_return_tick();
    assert(mode == PAUSED && !library_return_pending && rom_data && save_data);
    save_failed = 0;

    pause_action(1);
    assert(mode == MENU && !library_return_pending && !scan_pending && redraw);
    assert(!rom_loaded && !rom_data && !save_data && media == 81);
    assert(!video_renderer.previous[0] && !video_renderer.previous[1]);
    assert(source == 1 && count == 100 && page == 59 && selected == 61);

    const int x = menu_margin() + 25, y = MENU_LIST_TOP + 5;
    pxa_ui_pointer_data_t p = {.phase = PXA_POINTER_DOWN};
    redraw = 0;
    menu_pointer(&p, x, y);
    p.phase = PXA_POINTER_MOVE;
    menu_pointer(&p, x, y - 9);
    assert(!redraw && page == 59);
    menu_pointer(&p, x, y - MENU_LIST_PITCH);
    assert(redraw && page == 60);
    redraw = 0;
    p.phase = PXA_POINTER_UP;
    menu_pointer(&p, x, y - MENU_LIST_PITCH);
    assert(!redraw && mode == MENU && selected == 61);

    library_ready = false;
    media = 0;
    count = rom_names[1].count = 0;
    puts("PASS: returning preserves the library viewport and waits for a successful save");
}

int main(int argc,char **argv){
 assert(argc==2);test_cartridge_stream();test_cartridge_cancel();test_save_baseline(argv[1]);
 emu_controls_init(&controls,320,240,(emu_display_rect_t){0,0,320,240});mode=PLAYING;background=0;release_input();
 test_audio_fast_write();
 test_display_buffer_registration();
 test_pending_render(argv[1]);
 const uint32_t host[]={PXA_CONTROLLER_UP,PXA_CONTROLLER_DOWN,PXA_CONTROLLER_LEFT,PXA_CONTROLLER_RIGHT,
  PXA_CONTROLLER_A,PXA_CONTROLLER_B,PXA_CONTROLLER_X,PXA_CONTROLLER_Y,PXA_CONTROLLER_L,PXA_CONTROLLER_R,PXA_CONTROLLER_SELECT,PXA_CONTROLLER_START};
 const uint16_t game[]={EMU_PAD_UP,EMU_PAD_DOWN,EMU_PAD_LEFT,EMU_PAD_RIGHT,EMU_PAD_A,EMU_PAD_B,EMU_PAD_X,EMU_PAD_Y,EMU_PAD_L,EMU_PAD_R,EMU_PAD_SELECT,EMU_PAD_START};
 for(unsigned i=0;i<12;++i){controller(0,host[i],1);assert(game_input.pad[0]==game[i] && !game_input.pad[1] && mode==PLAYING);}
 assert(controls.controller_hidden);
 controller(1,PXA_CONTROLLER_B|PXA_CONTROLLER_R,1);assert(game_input.pad[1]==(EMU_PAD_B|EMU_PAD_R) && game_input.pad[0]==EMU_PAD_START);
 controller(0,0,0);assert(!game_input.pad[0] && game_input.pad[1] && controls.controller_hidden);
 controller(1,0,0);assert(!game_input.pad[1] && !controls.controller_hidden);
 controller(0,PXA_CONTROLLER_START|PXA_CONTROLLER_SELECT,1);assert(mode==PAUSED && !game_input.pad[0]);
 controller(0,PXA_CONTROLLER_START|PXA_CONTROLLER_SELECT,1);assert(mode==PAUSED);
 controller(0,PXA_CONTROLLER_START,1);assert(!game_input.pad[0] && mode==PAUSED);
 controller(0,0,1);controller(0,PXA_CONTROLLER_START|PXA_CONTROLLER_SELECT,1);assert(mode==PLAYING && !game_input.pad[0]);
 controller(0,0,0);
 pxa_ui_pointer_data_t p={.phase=PXA_POINTER_DOWN,.x=160,.y=50};pointer(&p);assert(mode==PLAYING && !game_input.touches[0]);
 emu_control_button_t *right=&controls.buttons[EMU_CONTROL_RIGHT],*a=&controls.buttons[EMU_CONTROL_A];
 p.x=right->x+right->w/2;p.y=right->y+right->h/2;pointer(&p);assert(game_input.touches[0]==EMU_PAD_RIGHT);
 p.pointer_id=1;p.x=a->x+a->w/2;p.y=a->y+a->h/2;pointer(&p);assert(game_input.touches[0]==EMU_PAD_RIGHT && game_input.touches[1]==EMU_PAD_A);
 p.phase=PXA_POINTER_UP;pointer(&p);assert(game_input.touches[0]==EMU_PAD_RIGHT && !game_input.touches[1]);
 p.pointer_id=0;pointer(&p);assert(!game_input.touches[0]);
 assert(emu_frame_consume(&game_input).player1 == (EMU_PAD_RIGHT | EMU_PAD_A));
 assert(!emu_frame_consume(&game_input).player1);
 char extension[16];size_t length=strcspn(EMU_EXTENSIONS,"|");assert(length<sizeof(extension));
 memcpy(extension,EMU_EXTENSIONS,length);extension[length]=0;test_library_contract(extension);
    test_folder_contract();
 test_media_path_contract();
 test_theme_contract();
 test_menu_contract();
 puts("PASS: 12 gamepad buttons, independent players, auto hide, menu chord and multi-touch");
 test_menu_pointer_contract();
 test_menu_layout_and_sources();
 test_import_contract();
 test_library_return();
 test_display_resize_contract();
 test_game_surface_on_demand();
}
