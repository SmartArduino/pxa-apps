#include "../rom_cache.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdint.h>
typedef struct {unsigned calls;int fail;} source_t;
static uint8_t byte_at(uint64_t offset){return (uint8_t)((offset>>12)^(offset*17));}
static int read_source(void *ctx,uint64_t offset,void *out,size_t bytes){
    source_t *s=ctx;++s->calls;if(s->fail)return -1;
    for(size_t i=0;i<bytes;++i)((uint8_t*)out)[i]=byte_at(offset+i);
    return 0;
}
static uint32_t crc_reference(uint32_t seed,const uint8_t *data,size_t bytes){
    uint32_t crc=~seed;
    while(bytes--){
        crc^=*data++;
        for(unsigned bit=0;bit<8;++bit)
            crc=(crc>>1)^((0u-(crc&1))&UINT32_C(0xedb88320));
    }
    return ~crc;
}
static void test_crc_slices(void){
    uint8_t bytes[259];
    for(size_t i=0;i<sizeof(bytes);++i)bytes[i]=byte_at(i*47u);
    for(unsigned offset=0;offset<4;++offset){
        for(size_t length=0;length<256;++length){
            uint32_t seed=(uint32_t)length*UINT32_C(0x9e3779b9);
            uint32_t expected=crc_reference(seed,bytes+offset,length);
            assert(rom_crc32(seed,bytes+offset,length)==expected);
            size_t first=length/3;
            uint32_t partial=rom_crc32(seed,bytes+offset,first);
            assert(rom_crc32(partial,bytes+offset+first,length-first)==expected);
        }
    }
}
#ifdef ROM_CACHE_TEST_ALLOCATION
/* Link with --wrap=malloc to simulate fragmented heaps. */
static int bank_limit=-1;
void *__real_malloc(size_t);
void *__wrap_malloc(size_t size){
    if(size==65536 && bank_limit>=0){
        if(!bank_limit)return NULL;
        --bank_limit;
    }
    return __real_malloc(size);
}
static void allocation_failures(void){
    source_t reader={0};
    rom_source_t source={&reader,read_source,1024*1024,0};
    rom_cache_t cache={0};
    for(int banks=0;banks<=4;++banks){
        bank_limit=banks;
        bool ok=rom_cache_init(&cache,&source,2048,256*1024,48);
        assert(ok==(banks>=2));
        if(ok){
            assert(cache.count==(unsigned)banks*32);
            for(unsigned i=0;i<48;++i)rom_cache_get(&cache,i*2048,i);
            for(unsigned i=48;i<512;++i){
                uint8_t *p=rom_cache_get(&cache,i*2048,UINT32_MAX);
                assert(p[11]==byte_at(i*2048+11));
            }
            assert(!cache.error);
        }else assert(!cache.slots && !cache.lookup && !cache.count);
        rom_cache_close(&cache);
    }
    bank_limit=-1;
}
#endif
int main(void){
#ifdef ROM_CACHE_TEST_ALLOCATION
    allocation_failures();
#endif
    source_t reader={0};rom_source_t source={&reader,read_source,64u*1024u*1024u+17u,0};
    rom_cache_t c={0};assert(!rom_cache_init(&c,&source,3000,65536,8));
    assert(rom_cache_init(&c,&source,4096,6*4096,8));
    uint8_t *a=rom_cache_get(&c,0,0);assert(a[123]==byte_at(123));
    assert(rom_cache_get(&c,0,1)==a && c.slots[c.owners[0]].refs==2);
    rom_cache_unpin(&c,0);assert(c.slots[c.owners[1]].refs==1);
    for(unsigned owner=2;owner<6;++owner)rom_cache_get(&c,owner*4096u,owner);
    for(unsigned page=100;page<1000;++page){
        uint8_t *p=rom_cache_get(&c,page*4096u,UINT32_MAX);assert(p[123]==byte_at(page*4096u+123));
        assert(a[123]==byte_at(123));
    }
    assert(!c.error && c.evictions>800 && c.count==6);
    /* Replacing the last free transient page with a pinned one exhausts the
     * cache without invalidating any of the previous five live windows. */
    rom_cache_get(&c,999*4096u,6);unsigned calls=reader.calls;
    assert(rom_cache_get(&c,1001*4096u,7)[20]==255 && c.error==2);
    assert(reader.calls==calls && a[123]==byte_at(123));rom_cache_close(&c);
    assert(rom_cache_init(&c,&source,4096,65536,2));
    uint64_t last=source.size&~UINT64_C(4095);uint8_t *p=rom_cache_get(&c,last,0);
    assert(p[16]==byte_at(last+16) && p[17]==255 && p[4095]==255);
    reader.fail=1;assert(rom_cache_get(&c,0,1)[100]==255 && c.error==3);rom_cache_close(&c);
    /* Cross two 64 KiB allocations, including a short final bank and
     * fragmented input. Never expose a partly filled or skipped page. */
    source.size=39*4096+17;reader.fail=0;
    assert(rom_cache_init(&c,&source,4096,40*4096,8));
    uint8_t fragment[3073];
    rom_cache_prime(&c,100,fragment,sizeof(fragment),1);
    assert(!c.filled);
    for(size_t at=0;at<source.size;){
        size_t n=source.size-at;
        if(n>sizeof(fragment))n=sizeof(fragment);
        assert(!read_source(&reader,at,fragment,n));
        rom_cache_prime(&c,at,fragment,n,1);at+=n;
        assert(c.filled==(at==source.size ? 40 : at/4096));
    }
    calls=reader.calls;
    for(unsigned k=0;k<40;k++){
        uint32_t off=0;
        p=rom_cache_get(&c,k*4096+11,UINT32_MAX);
        assert(*p==byte_at(k*4096+11));
        assert(rom_cache_locate(&c,p,&off) && off==k*4096+11);
    }
    assert(reader.calls==calls && !rom_cache_locate(&c,c.fault_page,NULL));
    assert(p[6]==255 && !rom_cache_locate(&c,p+6,&calls));
    rom_cache_close(&c);
    /* A very large requested budget must clamp before narrowing to u32. */
    source.size=4096;reader.fail=0;assert(rom_cache_init(&c,&source,4096,SIZE_MAX,1));assert(c.count==1);
    rom_cache_close(&c);
    assert(rom_crc32(rom_crc32(0,"1234",4),"56789",5)==UINT32_C(0xcbf43926));
    test_crc_slices();
    puts("64 MiB source / 24 KiB cache: aliases, pin exhaustion, eviction, partial page, I/O failure, bounds and CRC passed");
}
