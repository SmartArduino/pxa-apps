#include "core.h"
#include "nes/nes.h"
#include "mappers/mappers.h"
#include "palettes.h"
#include <time.h>
static uint64_t scan_us;
static nes_core_profile_t profile[2];
void nes_port_phase_time(unsigned draw,uint64_t cpu,uint64_t ppu,uint64_t apu) {
    nes_core_profile_t *p=&profile[!!draw];
    p->cpu_bus_us+=cpu;p->ppu_us+=ppu;p->apu_us+=apu;++p->samples;
}
void nes_core_profile_take(nes_core_profile_t out[2]) {
    memcpy(out,profile,sizeof(profile));memset(profile,0,sizeof(profile));
}
uint64_t nes_port_time(void) { struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000+t.tv_nsec/1000; }
void nes_port_scan_time(uint64_t us) { scan_us=us; }
uint64_t nes_core_scan_time(void) { return scan_us; }
static uint8_t video[NES_SCREEN_PITCH * NES_SCREEN_HEIGHT] __attribute__((aligned(8)));
static bool loaded, initialized;
static rom_cache_t cartridge_cache;
static rom_slice_t cartridge_slice;
static uint8_t cartridge_header[528];
static size_t cartridge_prg;
const rom_cache_t *nes_core_rom_cache(void){return &cartridge_cache;}
uint32_t nes_port_rom_checksum(void){return cartridge_cache.source.checksum;}
bool nes_port_rom_cached_address(const uint8_t *p){
    uintptr_t a=(uintptr_t)p,f=(uintptr_t)cartridge_cache.fault_page;
    return rom_cache_locate(&cartridge_cache,p,NULL) ||
        (cartridge_cache.fault_page && a>=f && a-f<cartridge_cache.page_size+16u);
}
bool nes_port_rom_paged(void){return cartridge_cache.source.read!=NULL;}
uint8_t *nes_port_rom_page(unsigned chr,size_t offset,unsigned owner){
    return rom_cache_get(&cartridge_cache,(chr?cartridge_prg:0)+offset,owner);
}
bool nes_port_rom_offset(const uint8_t *p,unsigned *chr,uint32_t *offset){
    uint32_t at;
    if(!rom_cache_locate(&cartridge_cache,p,&at))return false;
    *chr=at>=cartridge_prg;*offset=(uint32_t)(at-(*chr?cartridge_prg:0));return true;
}

uint32_t nes_port_crc32(uint32_t seed, const void *data, size_t size) {
    return rom_crc32(seed,data,size);
}

const char *nes_core_validate(const uint8_t *b, size_t size) {
    if (!b || size < 16 || size > NES_ROM_LIMIT) return "ROM size invalid (max 6 MiB)";
    if (memcmp(b, "NES\032", 4)) return "Expected an iNES .nes file";
    if ((b[7] & 12) == 8) return "NES 2.0 is not supported by this core";
    if (b[7] & 3) return "VS/PlayChoice console is not supported";
    if (!b[4]) return "ROM has no PRG banks";
    size_t required = 16u + ((b[6] & 4) ? 512u : 0u) + b[4] * 16384u + b[5] * 8192u;
    if (required > size) return "ROM is truncated";
    unsigned mapper = (b[6] >> 4) | (b[7] & 0xf0);
    if (b[12] || b[13] || b[14] || b[15]) mapper &= 15;
    for (unsigned i = 0; mappers[i]; ++i)
        if (mappers[i]->number == mapper) return NULL;
    return "Mapper is not supported by Nofrendo";
}
static const char *load_cartridge(uint8_t *bytes,size_t size,const rom_source_t *source,size_t budget) {
    const char *error = nes_core_validate(bytes, size);
    if (error) return error;
    nes_core_close();
    if(source){
        unsigned skip=16+((bytes[6]&4)?512:0);
        cartridge_prg=(size_t)bytes[4]*16384;
        cartridge_slice=(rom_slice_t){*source,skip};
        rom_source_t logical={&cartridge_slice,rom_slice_read,size-skip,source->checksum};
        if(!rom_cache_init(&cartridge_cache,&logical,2048,budget,48))return "Cannot allocate cartridge cache";
    }
    if (!nes_init(SYS_DETECT, 16000, false, NULL)) return "NES initialization failed";
    initialized = true;
    rom_t *cart = rom_loadmem(bytes, size);
    if (!cart) { nes_core_close(); return "ROM load/database size check failed"; }
    if (cart->system == SYS_UNKNOWN) cart->system = (bytes[9] & 1) ? SYS_NES_PAL : SYS_NES_NTSC;
    if (nes_insertcart(cart) < 0) {
        /* nes_insertcart already shuts down on failure. */
        initialized = false;
        return "Mapper initialization failed";
    }
    if (cart->trainer) memcpy(cart->prg_ram + 0x1000, cart->trainer, 512);
    loaded = true;
    nes_setvidbuf(video);
    input_connect(0, NES_JOYPAD);
    input_connect(1, NES_JOYPAD);
    memset(video, 0, sizeof(video));
    return NULL;
}
const char *nes_core_load(uint8_t *bytes,size_t size){return load_cartridge(bytes,size,NULL,0);}
const char *nes_core_load_source(const rom_source_t *source,size_t budget){
    if(!source || !rom_source_read(source,0,cartridge_header,sizeof(cartridge_header)))return "Cannot read iNES header";
    return load_cartridge(cartridge_header,(size_t)source->size,source,budget);
}

void nes_core_close(void) {
    if (initialized) nes_shutdown();
    loaded = initialized = false;rom_cache_close(&cartridge_cache);
}
__attribute__((noinline)) void nes_core_frame(bool draw, uint8_t pad1, uint8_t pad2) {
    if (!loaded) return;
    input_update(0, pad1); input_update(1, pad2);
    if (nes_getptr()->cpu_idle_next || nes6502_idle_hint()) nes_emulate_idle(draw);
    else nes_emulate(draw);
}
const uint8_t *nes_core_video(void) { return video + 8; }
const int16_t *nes_core_audio(size_t *samples) {
    *samples = loaded ? nes_getptr()->apu->samples_per_frame : 0;
    return loaded ? nes_getptr()->apu->buffer : NULL;
}
uint8_t *nes_core_sram(size_t *bytes) {
    rom_t *cart = loaded ? nes_getptr()->cart : NULL;
    *bytes = cart && cart->battery ? cart->prg_ram_banks * 8192u : 0;
    return *bytes ? cart->prg_ram : NULL;
}
uint32_t nes_core_checksum(void) { return loaded ? nes_getptr()->cart->checksum : 0; }
unsigned nes_core_rate(void) { return loaded ? nes_getptr()->refresh_rate : 60; }
unsigned nes_core_mapper(void) { return loaded ? nes_getptr()->cart->mapper_number : 0; }
uint16_t nes_core_color(unsigned i) {
    const uint8_t *rgb = nes_palettes[1] + (i & 63u) * 3u;
    return ((rgb[0] >> 3) << 11) | ((rgb[1] >> 2) << 5) | (rgb[2] >> 3);
}

#ifdef __wasm__
_Noreturn void abort(void) { __builtin_trap(); }
#endif
