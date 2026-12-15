/* PXA READ_AT transport. A file stays open for the cartridge's lifetime. */
#pragma once
#include "rom_cache.h"
#include "pxa_fs_roots.h"
#include <stdlib.h>
#include <string.h>
#include <time.h>
static inline uint64_t pxa_rom_micros(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+t.tv_nsec/1000u;}
enum {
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

static inline int pxa_rom_read(void *context,uint64_t offset,void *out,size_t bytes){
    pxa_rom_file_t *f=context;uint8_t *p=out;
    uint8_t *packet=pxa_rom_packet(f);
    unsigned capacity=pxa_rom_capacity(f);
    while(bytes){unsigned n=bytes>capacity?capacity:(unsigned)bytes;
        uint64_t start=pxa_rom_micros();
        int r=pxa_fs_read_at(f->handle,offset,++f->cookie,packet,PXA_FS_READ_AT_HEADER_BYTES+n);
        uint64_t elapsed=pxa_rom_micros()-start;f->read_us+=elapsed;++f->read_calls;
        if(elapsed>f->max_read_us)f->max_read_us=elapsed;
        if(r>0)f->read_bytes+=(unsigned)r;
        if(r<=0 || (unsigned)r>n)return -1;
        memcpy(p,packet+PXA_FS_READ_AT_HEADER_BYTES,(unsigned)r);offset+=(unsigned)r;p+=r;bytes-=(unsigned)r;
    }return 0;
}
