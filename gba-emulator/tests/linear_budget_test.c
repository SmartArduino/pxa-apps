/* GPL-2.0-or-later. Run under a fixed-size WASI memory as well as native.
 * Include the frontend so its static data is part of the measured budget. */
#include "../../common/emulator/main.c"
#include <assert.h>

int32_t pxa_call(uint32_t route,uint64_t token,const uint8_t *data,uint32_t size) {
    (void)route;(void)token;(void)data;(void)size;return 0;
}
static uint8_t *expected_page;
static unsigned split_read;
int32_t pxa_io(uint64_t handle,uint32_t op,uint8_t *data,uint32_t size) {
    if(op!=PXA_FS_IO_READ_AT)return PXA_STATUS_WOULD_BLOCK;
    assert(handle==rom_file.handle && pxa_load_u64(data+8)==rom_file.cookie);
    size-=PXA_FS_READ_AT_HEADER_BYTES;
    if(expected_page){
        assert(data+PXA_FS_READ_AT_HEADER_BYTES==expected_page);
        expected_page=NULL;
        if(split_read)size=137;
    }else if(!split_read && size>PXA_ROM_LEGACY_READ_BYTES)return PXA_STATUS_INVALID_ARGUMENT;
    uint64_t at=pxa_load_u64(data);
    for(unsigned i=0;i<size;i++)
        data[PXA_FS_READ_AT_HEADER_BYTES+i]=(uint8_t)((at+i)>>8);
    return size;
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
    const size_t budget=EMU_ROM_DISPLAY_BUDGET(TEST_WIDTH*TEST_HEIGHT*2u);
    assert(emu_core_prepare_rom(source.size,budget));
    for (size_t at=0;at<1024*1024;) {
        size_t bytes=32768;
        uint8_t *dst=emu_core_rom_destination(at,&bytes);
        if (!dst) dst=read_payload;
        assert((uintptr_t)dst%PXA_ROM_READ_ALIGNMENT==0);
        assert(!read_cartridge(rom,at,dst,bytes));
        emu_core_scan_rom(dst,bytes);
        at+=bytes;
    }
    assert(!emu_core_load_verified_source(&source));
    const rom_cache_t *cache=emu_core_rom_cache();
    assert((size_t)cache->count*cache->page_size==TEST_CACHE_KIB*1024u && !cache->bytes);
    size_t battery_bytes=emu_core_save_size(),state_bytes=emu_state_size();
    uint8_t *battery=malloc(battery_bytes);
    assert(battery && emu_core_save_export(battery,battery_bytes));
    for(unsigned i=0;i<8;++i) {
        emu_core_set_gameplay_cache(true);
        assert(cache->count*cache->page_size==(TEST_CACHE_KIB+1024u)*1024u);
        emu_core_frame_render(0,0,true);
        /* Rendering may allocate two source-frame histories, released
         * before the snapshot dialog is entered. */
        void *history[2];
        for(unsigned k=0;k<2;k++) {
            history[k]=malloc(240u*160u*2u);assert(history[k]);
            reservations[k]=history[k];
        }
        emu_core_set_gameplay_cache(false);
        assert(cache->count*cache->page_size==TEST_CACHE_KIB*1024u);
        free(history[1]);free(history[0]);
        uint8_t *state=malloc(state_bytes);assert(state);
        assert(!emu_state_save(state,state_bytes));
        /* Loading allocates another temporary rollback image at the peak. */
        assert(!emu_state_load(state,state_bytes));free(state);
    }
    assert(!cache->error);
    /* A legacy Host rejects the first large request. Retry the original
     * offset, advance on success only and remember the smaller limit. */
    uint8_t *state=malloc(8193);assert(state);
    rom_file.handle=UINT64_C(1)<<32;
    assert(!pxa_rom_read(&rom_file,1234,state,8193));
    assert(rom_file.read_calls==4 && rom_file.cookie==4 && rom_file.read_bytes==8193);
    for(unsigned i=0;i<8193;i++)assert(state[i]==(uint8_t)((1234+i)>>8));
    assert(!pxa_rom_read(&rom_file,0,state,8192) && rom_file.read_calls==6);
    /* Exact and short DMA reads may use the private prefix once. The
     * next transfer must use the bounce buffer, not the preceding pixels. */
    uint8_t *region=aligned_alloc(128,32768+256);assert(region);
    memset(region,0x5a,32768+256);
    for(split_read=0;split_read<2;++split_read){
        expected_page=region+128;
        rom_file.large_capacity=PXA_FS_READ_AT_MAX_BYTES;
        unsigned calls=rom_file.read_calls;
        assert(!pxa_rom_read_page(&rom_file,4321,region+128,32768));
        assert(!expected_page && rom_file.read_calls==calls+1+split_read);
        for(unsigned i=0;i<32768;i++)assert(region[128+i]==(uint8_t)((4321+i)>>8));
        assert(region[103]==0x5a && region[128+32768]==0x5a);
    }
    split_read=0;
    assert(!pxa_rom_read_page(&rom_file,67,region+128,32768));
    for(unsigned i=0;i<32768;i++)assert(region[128+i]==(uint8_t)((67+i)>>8));
    free(region);
    rom_file.handle=0;
    free(battery);free(state);emu_core_close();close_rom_source();
    free(names_reserve);free(menu);free(display);free(rom);
    printf("PASS: 32-MiB ROM, %d/%d-KiB cache, %dx%d buffers, battery and snapshot rollback fit\n",
           TEST_CACHE_KIB, TEST_CACHE_KIB+1024, TEST_WIDTH, TEST_HEIGHT);
}
