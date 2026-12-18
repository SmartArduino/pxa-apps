/* PXA READ_AT transport. A file stays open for the cartridge's lifetime. */
#pragma once
#include "rom_cache.h"
#include "pxa_fs_roots.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
static inline uint64_t pxa_rom_micros(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+t.tv_nsec/1000u;}
enum {
    PXA_ROM_STREAM_BYTES = 32 * 1024,
    PXA_ROM_STREAM_CALLS = 32,
    PXA_ROM_STREAM_SLICE_US = 12000,
    PXA_ROM_LEGACY_READ_BYTES = 4096,
    PXA_ROM_READ_ALIGNMENT = 128,
    PXA_ROM_PACKET_OFFSET = PXA_ROM_READ_ALIGNMENT - PXA_FS_READ_AT_HEADER_BYTES
};
typedef struct {
    uint64_t handle,cookie,read_calls,read_bytes,read_us,max_read_us;
    uint8_t *large_packet;
    unsigned large_capacity;
    _Alignas(PXA_ROM_READ_ALIGNMENT) uint8_t packet[PXA_ROM_READ_ALIGNMENT+PXA_ROM_LEGACY_READ_BYTES];
} pxa_rom_file_t;

static inline void pxa_rom_allocate_packet(pxa_rom_file_t *file, unsigned capacity) {
    const size_t bytes = PXA_ROM_READ_ALIGNMENT +
        ((capacity + PXA_ROM_READ_ALIGNMENT - 1u) & ~(PXA_ROM_READ_ALIGNMENT - 1u));
    file->large_packet = aligned_alloc(PXA_ROM_READ_ALIGNMENT, bytes);
    if (file->large_packet) file->large_capacity = capacity;
}

static inline uint8_t *pxa_rom_packet(pxa_rom_file_t *file) {
    /* The wire header belongs immediately before the payload. Only the
     * payload is the Host's SD DMA destination. */
    uint8_t *storage = file->large_packet ? file->large_packet : file->packet;
    return storage + PXA_ROM_PACKET_OFFSET;
}

static inline unsigned pxa_rom_capacity(const pxa_rom_file_t *file) {
    return file->large_packet ? file->large_capacity : PXA_ROM_LEGACY_READ_BYTES;
}

static inline int pxa_rom_transfer(void *context,uint64_t offset,void *out,size_t bytes,
                                   bool page_with_header){
    pxa_rom_file_t *f=context;uint8_t *p=out;
    /* Only the first call may borrow the dedicated prefix. A short read
     * must never stamp a second header over bytes already delivered. */
    uint8_t *packet=page_with_header ? p-PXA_FS_READ_AT_HEADER_BYTES : pxa_rom_packet(f);
    unsigned capacity=pxa_rom_capacity(f);
    while(bytes){unsigned n=bytes>capacity?capacity:(unsigned)bytes;
        uint64_t start=pxa_rom_micros();
        int r=pxa_fs_read_at(f->handle,offset,++f->cookie,packet,PXA_FS_READ_AT_HEADER_BYTES+n);
        uint64_t elapsed=pxa_rom_micros()-start;f->read_us+=elapsed;++f->read_calls;
        if(elapsed>f->max_read_us)f->max_read_us=elapsed;
        if ((r == PXA_STATUS_INVALID_ARGUMENT || r == PXA_STATUS_UNSUPPORTED) &&
            n > PXA_ROM_LEGACY_READ_BYTES) {
            capacity = f->large_capacity = PXA_ROM_LEGACY_READ_BYTES;
            continue;
        }
        if(r>0)f->read_bytes+=(unsigned)r;
        if(r<=0 || (unsigned)r>n)return -1;
        if(packet+PXA_FS_READ_AT_HEADER_BYTES!=p)
            memcpy(p,packet+PXA_FS_READ_AT_HEADER_BYTES,(unsigned)r);
        offset+=(unsigned)r;p+=r;bytes-=(unsigned)r;
        packet=pxa_rom_packet(f);
    }return 0;
}
static inline int pxa_rom_read(void *context,uint64_t offset,void *out,size_t bytes){
    return pxa_rom_transfer(context,offset,out,bytes,false);
}
/* Only for a cache page with a private writable transport header. */
static inline int pxa_rom_read_page(void *context,uint64_t offset,void *out,size_t bytes){
    return pxa_rom_transfer(context,offset,out,bytes,true);
}

/* Small images can be mapped directly. A fragmented heap, or an older
 * filesystem with a smaller transfer limit, must not prevent loading. */
static inline uint8_t *pxa_rom_stream_buffer(size_t bytes,unsigned *paged,unsigned *capacity){
    *capacity=PXA_ROM_STREAM_BYTES;
    *paged=0;
    if(bytes<=1024u*1024u){
        uint8_t *image=aligned_alloc(PXA_ROM_READ_ALIGNMENT,
            (bytes+PXA_ROM_READ_ALIGNMENT-1u)&~(PXA_ROM_READ_ALIGNMENT-1u));
        if(image)return image;
    }
    *paged=1;
    uint8_t *scratch=aligned_alloc(PXA_ROM_READ_ALIGNMENT,*capacity);
    if(!scratch){*capacity=PXA_ROM_LEGACY_READ_BYTES;scratch=malloc(*capacity);}
    return scratch;
}
static inline int pxa_rom_stream_read(uint64_t handle,uint8_t *dst,size_t left,unsigned *capacity){
    size_t n=left>*capacity?*capacity:left;
    int r=pxa_fs_read(handle,dst,n);
    if((r==PXA_STATUS_INVALID_ARGUMENT || r==PXA_STATUS_UNSUPPORTED) &&
       n>PXA_ROM_LEGACY_READ_BYTES){
        n=*capacity=PXA_ROM_LEGACY_READ_BYTES;
        r=pxa_fs_read(handle,dst,n);
    }
    return r>0 && (unsigned)r>n ? PXA_STATUS_PROTOCOL_ERROR : r;
}
