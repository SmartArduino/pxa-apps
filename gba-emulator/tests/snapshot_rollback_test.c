/* GPL-2.0-or-later. Preserve pending PCM when gpSP rejects a snapshot
 * after the outer format, CRC and BSON structure checks have passed. */
#include "core.h"
#include "common.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc,char **argv) {
    assert(argc==2);
    FILE *file=fopen(argv[1],"rb");assert(file);
    u8 *rom=malloc(32768);assert(rom && fread(rom,1,32768,file)==32768);fclose(file);
    assert(!emu_core_load(rom,32768));
    const size_t bytes=emu_state_size(),mix_bytes=BUFFER_SIZE*sizeof(s32);
    u8 *state=malloc(bytes),*mix=malloc(mix_bytes);
    assert(state && mix && !emu_state_save(state,bytes));

    /* Simulate a different pending queue at the time of the load. */
    memset(mix,0x37,mix_bytes);sound_load_mix(mix);
    u8 *body=state+32;
    u8 *version=(u8 *)bson_find_key(body,"info-version");assert(version);
    *version^=1;
    u32 crc=emu_port_crc32(0,body,bytes-32);
    for(unsigned i=0;i<4;i++)state[16+i]=(u8)(crc>>(8*i));
    const char *error=emu_state_load(state,bytes);
    assert(error && !strcmp(error,"Unsupported GBA snapshot"));
    memset(mix,0,mix_bytes);sound_save_mix(mix);
    for(size_t i=0;i<mix_bytes;i++)assert(mix[i]==0x37);
    emu_core_close();free(mix);free(state);free(rom);
    puts("PASS: snapshot rollback preserves pending mixer data");
}
