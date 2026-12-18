/* GPL-2.0-or-later. Force every partial allocation outcome, independently
 * of the size or fragmentation of the native test process's heap. */
#include "core.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned accepted,limit,attempts;
void *__real_aligned_alloc(size_t,size_t);
void *__wrap_aligned_alloc(size_t alignment,size_t bytes) {
    assert(bytes<=32768+128);
    ++attempts;
    if(accepted>=limit)return NULL;
    void *result=__real_aligned_alloc(alignment,bytes);
    assert(result);++accepted;
    return result;
}
static int read_cartridge(void *context,uint64_t offset,void *out,size_t bytes) {
    uint8_t *dst=out;
    while(bytes) {
        size_t pos=offset%32768,n=32768-pos;
        if(n>bytes)n=bytes;
        memcpy(dst,(uint8_t *)context+pos,n);
        offset+=n;dst+=n;bytes-=n;
    }
    return 0;
}
int main(int argc,char **argv) {
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);
    uint8_t data[32768];assert(fread(data,1,sizeof(data),f)==sizeof(data));fclose(f);
    rom_source_t rom={data,read_cartridge,32u*1024*1024,1};
    const size_t budget=EMU_ROM_DISPLAY_BUDGET(320u*240u*2u);
    const unsigned pages=budget/32768;
    for(unsigned pass=0;pass<2;++pass)for(limit=0;limit<=pages;++limit) {
        accepted=attempts=0;
        const char *error=emu_core_load_source(&rom,budget);
        assert((error!=NULL)==(limit<2));
        assert(accepted==limit && attempts==(limit==pages?limit:limit+1));
        if(!error) {
            const rom_cache_t *cache=emu_core_rom_cache();
            assert(cache->count*cache->page_size==(limit/2)*EMU_ROM_BANK_BYTES);
            /* Refuse all extra banks, or fail part-way through expansion.
             * The original allocation must survive either path. */
            unsigned base=limit;
            if(pass)limit+=4;
            emu_core_set_gameplay_cache(true);
            assert(cache->count*cache->page_size==(limit/2)*EMU_ROM_BANK_BYTES);
            for(unsigned j=0;j<24;j++)emu_core_frame_render(0,0,true);
            emu_core_set_gameplay_cache(false);
            limit=base;
            assert(cache->count*cache->page_size==(base/2)*EMU_ROM_BANK_BYTES);
            assert(!cache->error);
            size_t n=emu_state_size();void *state=malloc(n);assert(state);
            assert(!emu_state_save(state,n) && !emu_state_load(state,n));free(state);
        }
        emu_core_close();
    }
    puts("PASS: partial bank allocations, complete exhaustion and clean reopen");
}
