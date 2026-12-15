/* GPL-2.0-or-later. Run under a fixed-size WASI memory as well as native.
 * Include the frontend so its static data is part of the measured budget. */
#include "../../common/emulator/main.c"
#include <assert.h>

int32_t pxa_call(uint32_t route,uint64_t token,const uint8_t *data,uint32_t size) {
    (void)route;(void)token;(void)data;(void)size;return 0;
}
int32_t pxa_io(uint64_t handle,uint32_t op,uint8_t *data,uint32_t size) {
    (void)handle;(void)op;(void)data;(void)size;return PXA_STATUS_WOULD_BLOCK;
}
static int read_cartridge(void *context,uint64_t offset,void *out,size_t size) {
    uint8_t *rom=context,*dest=out;
    while(size) {
        size_t at=offset%32768,n=32768-at;if(n>size)n=size;
        memcpy(dest,rom+at,n);offset+=n;dest+=n;size-=n;
    }
    return 0;
}
/* Escape the reservations so an optimized Wasm build cannot elide
 * otherwise unused calloc/free pairs from the measured peak. */
static void *volatile reservations[3];
int main(int argc,char **argv) {
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);
    uint8_t *rom=malloc(32768);assert(rom && fread(rom,1,32768,f)==32768);fclose(f);
    /* Two surfaces, a scaled menu, and room for library names. */
    void *display=calloc(1,TEST_WIDTH*TEST_HEIGHT*2u*2u+64);
    void *menu=calloc(1,(TEST_WIDTH>400?400:TEST_WIDTH)*240u*2u);
    void *names_reserve=calloc(1,128u*1024u);
    reservations[0]=display;reservations[1]=menu;reservations[2]=names_reserve;
    assert(display && menu && names_reserve);
    uint8_t *read_payload=pxa_rom_packet(&rom_file)+PXA_FS_READ_AT_HEADER_BYTES;
    assert((uintptr_t)read_payload%PXA_ROM_READ_ALIGNMENT==0);
    assert(pxa_rom_capacity(&rom_file)==PXA_ROM_LEGACY_READ_BYTES);
    memset(read_payload,0xa5,pxa_rom_capacity(&rom_file));
    pxa_rom_allocate_packet(&rom_file,PXA_FS_READ_AT_MAX_BYTES);
    read_payload=pxa_rom_packet(&rom_file)+PXA_FS_READ_AT_HEADER_BYTES;
    assert((uintptr_t)read_payload%PXA_ROM_READ_ALIGNMENT==0);
    assert(pxa_rom_capacity(&rom_file)==PXA_FS_READ_AT_MAX_BYTES);
    memset(read_payload,0xa5,pxa_rom_capacity(&rom_file));
    rom_source_t source={rom,read_cartridge,32u*1024u*1024u,0x12345678};
    uint8_t *prefix=aligned_alloc(PXA_ROM_READ_ALIGNMENT,EMU_ROM_CACHE_PREFIX_BYTES);
    assert(prefix && !read_cartridge(rom,0,prefix,EMU_ROM_CACHE_PREFIX_BYTES));
    const size_t budget=EMU_ROM_DISPLAY_BUDGET(TEST_WIDTH*TEST_HEIGHT*2u);
    assert(!emu_core_load_verified_source(&source,budget,prefix));
    const rom_cache_t *cache=emu_core_rom_cache();
    assert((size_t)cache->count*cache->page_size==TEST_CACHE_MB*1024u*1024u && !cache->bytes);
    size_t battery_bytes=emu_core_save_size(),state_bytes=emu_state_size();
    uint8_t *battery=malloc(battery_bytes),*state=malloc(state_bytes);
    assert(battery && state && emu_core_save_export(battery,battery_bytes));
    for(unsigned i=0;i<8;++i) {
        emu_core_frame_render(0,0,true);
        assert(!emu_state_save(state,state_bytes));
        /* Loading allocates another temporary rollback image at the peak. */
        assert(!emu_state_load(state,state_bytes));
    }
    assert(!cache->error);
    free(battery);free(state);emu_core_close();close_rom_source();
    free(names_reserve);free(menu);free(display);free(rom);
    printf("PASS: 32-MiB ROM, %d-MiB cache, %dx%d buffers, battery and snapshot rollback fit\n",
           TEST_CACHE_MB, TEST_WIDTH, TEST_HEIGHT);
}
