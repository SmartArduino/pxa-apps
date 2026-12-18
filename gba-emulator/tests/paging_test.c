/* Cartridge larger than the cache, aliases and sticky I/O failure. */
#include "core.h"
#include "common.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct {uint8_t *data;size_t size,bytes;bool fail;} source_t;
static int read_at(void *ctx,uint64_t offset,void *out,size_t size) {
    source_t *s=ctx;
    if(s->fail || offset>s->size || size>s->size-offset)return -1;
    s->bytes+=size;
    memcpy(out,s->data+(size_t)offset,size);return 0;
}
static void load_verified(const rom_source_t *source, size_t budget) {
    assert(emu_core_prepare_rom(source->size,budget));
    const source_t *image=source->context;
    size_t size=image->size<1024*1024?image->size:1024*1024;
    for (size_t at=0;at<size;) {
        size_t n=size-at;
        if(n>30001)n=30001;
        uint8_t *dst=emu_core_rom_destination(at,&n);
        if (dst) {
            assert((at%EMU_ROM_BANK_BYTES)+n<=EMU_ROM_BANK_BYTES);
            memcpy(dst,image->data+at,n);
        }
        emu_core_scan_rom(image->data+at,n);at+=n;
    }
    assert(!emu_core_load_verified_source(source));
}
int main(int argc,char **argv) {
    assert(argc==2);source_t image={.size=8*1024*1024};image.data=malloc(image.size);assert(image.data);
    for(unsigned i=0;i<image.size/32768;++i)memset(image.data+i*32768,(uint8_t)i,32768);
    FILE *f=fopen(argv[1],"rb");assert(f);size_t n=fread(image.data,1,32768,f);assert(n==32768);fclose(f);
    rom_source_t source={&image,read_at,image.size,rom_crc32(0,image.data,image.size)};
    assert(emu_core_load_source(&source,EMU_ROM_BANK_BYTES-1));
    assert(!emu_core_load_source(&source,1024*1024));
    assert(emu_core_rom_cache()->count==32);
    assert(image.bytes==(1024*1024));
    /* A full frontend CRC pass must retain more than the first MiB.
     * Split at non-page boundaries and verify the final warm page. */
    assert(emu_core_prepare_rom(source.size,EMU_ROM_CACHE_BUDGET));
    for(size_t at=0;at<source.size;){
        size_t n=source.size-at;if(n>20123)n=20123;
        uint8_t *dst=emu_core_rom_destination(at,&n);
        if(dst)memcpy(dst,image.data+at,n);
        emu_core_scan_rom(dst?dst:image.data+at,n);at+=n;
    }
    assert(!emu_core_load_verified_source(&source));
    assert(read_memory32(0x081f8100)==0x3f3f3f3f && !emu_core_rom_cache()->bytes);
    load_verified(&source,EMU_ROM_CACHE_BUDGET);
    assert(image.bytes==(1024*1024) && !emu_core_rom_cache()->bytes);
    assert(emu_core_checksum()==source.checksum && !memcmp(emu_core_title(),image.data+0xa0,12));
    /* The initial CRC scan is not an access history. Fill empty slots,
     * then replace its last page without faulting early code back in. */
    for (unsigned i=32;i<64;++i)
        assert(read_memory32(0x08000100+i*32768)==i*0x01010101u);
    assert(memory_map_read[(0x08000000>>15)+31]);
    assert(read_memory32(0x08200100)==0x40404040);
    assert(!memory_map_read[(0x08000000>>15)+31]);
    size_t after_replacement=image.bytes;
    for (unsigned i=1;i<8;++i)
        assert(read_memory32(0x0a000100+i*32768)==i*0x01010101u);
    assert(image.bytes==after_replacement);
    for(unsigned pass=0;pass<3;++pass)for(unsigned i=1;i<image.size/32768;++i) {
        unsigned address=0x08000000+i*32768+256;
        unsigned expected=(uint8_t)i*0x01010101u;
        assert(read_memory32(address)==expected);
        assert(read_memory32(address+0x02000000)==expected);
    }
    assert(emu_core_rom_cache()->count*emu_core_rom_cache()->page_size==EMU_ROM_CACHE_BUDGET);
    assert(emu_core_rom_cache()->bytes>image.size && !emu_core_rom_cache()->error);
    /* The reset PC pins page zero. Trigger the failing read on a cold page. */
    assert(!memory_map_read[0x08008000>>15]);
    image.fail=true;(void)read_memory32(0x08008200);assert(emu_core_rom_cache()->error);
    emu_core_close();image.fail=false;
    /* Grow and shrink after wrap-around. No old alias may refer to a freed
     * bank, and resuming must use the newly appended empty slots. */
    load_verified(&source,4*EMU_ROM_BANK_BYTES);
    for(unsigned pass=0;pass<6;pass++) {
        emu_core_set_gameplay_cache(true);
        assert(emu_core_rom_cache()->count==40);
        for(unsigned i=2;i<150;i++) {
            unsigned page=(i*17+pass)%255+1;
            assert(read_memory32(0x08000100+page*32768)==page*0x01010101u);
        }
        emu_core_set_gameplay_cache(false);
        assert(emu_core_rom_cache()->count==8);
        for(unsigned i=1;i<256;i++) {
            assert(read_memory32(0x0a000100+i*32768)==i*0x01010101u);
            assert(read_memory32(0x0c000100+i*32768)==i*0x01010101u);
        }
    }
    /* One-MiB cartridges use the same bounded cache for four-MiB mirrors. */
    source.size=image.size=1024*1024;
    load_verified(&source,EMU_ROM_CACHE_BUDGET);
    assert(emu_core_rom_cache()->count==32);
    for(unsigned i=0;i<128;++i) {
        unsigned offset=(i%32)*32768+256,word;
        memcpy(&word,image.data+offset,4);
        assert(read_memory32(0x08000000+i*32768+256)==word);
    }
    /* Physical aliases reuse the exact same pages, with no extra I/O. */
    assert(!emu_core_rom_cache()->bytes);
    assert(memory_map_read[0x08000000>>15]==memory_map_read[0x08300000>>15]);
    /* The last partial page has the same open-bus padding as a cold read. */
    source.size=image.size=32769;
    size_t bytes_before=image.bytes;
    load_verified(&source,EMU_ROM_CACHE_BUDGET);
    assert(image.bytes==bytes_before);
    assert(read_memory32(0x08008000)==(0xffffff00u|image.data[32768]));
    assert(read_memory32(0x0800fffc)==0xffffffffu);
    /* With both slots sticky a fault must not spin or evict the PC page. */
    source.size=image.size=8*1024*1024;
    load_verified(&source,EMU_ROM_BANK_BYTES);
    assert(emu_core_rom_cache()->count==2);
    reg[REG_PC]=0x08000100;
    u8 *pc=memory_map_read[0x08000000>>15];
    memset(gamepak_sticky_bit,0xff,sizeof(gamepak_sticky_bit));
    for(unsigned i=2;i<100;++i) {
        assert(read_memory32(0x08000100+i*32768)==i*0x01010101u);
        assert(memory_map_read[0x08000000>>15]==pc);
    }
    /* The final mirror of a non-power-of-two cartridge must not cross
     * from C into D or from A into C. */
    source.size=image.size=129*32768;
    load_verified(&source,4*EMU_ROM_BANK_BYTES);
    assert(read_memory32(0x08000100+128*32768)==0x80808080);
    assert(!memory_map_read[0x0D000000/32768+3]);
    assert(emu_core_prepare_rom(source.size,EMU_ROM_BANK_BYTES));
    assert(emu_core_load_verified_source(&source)); /* incomplete verification */
    assert(!gamepak_buffer_count);

    emu_core_close();free(image.data);
    puts("PASS: 8 MiB ROM with bounded 64 KiB to 2 MiB caches, mirror windows, eviction, Mini ROM and read failure");
}
