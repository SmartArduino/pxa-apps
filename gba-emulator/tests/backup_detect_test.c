/* GPL-2.0-or-later. Unaligned/tail signatures and deterministic precedence. */
#include "core.h"
#include "common.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int read_at(void *context,uint64_t offset,void *out,size_t bytes) {
    memcpy(out,(const u8 *)context+offset,bytes);return 0;
}
int main(void) {
    const char *signatures[]={"SRAM_V","EEPROM_V","FLASH_V","FLASH512_V","FLASH1M_V"};
    const unsigned types[]={BACKUP_SRAM,BACKUP_EEPROM,BACKUP_FLASH,BACKUP_FLASH,BACKUP_FLASH};
    u8 *rom=calloc(1,32768);assert(rom);
    for(unsigned sig=0;sig<5;++sig)for(unsigned tail=0;tail<2;++tail) {
        memset(rom,0,32768);memcpy(rom+0xac,"ZZZZ",4);
        size_t n=strlen(signatures[sig]),offset=tail?32768-n:0x123;
        memcpy(rom+offset,signatures[sig],n);
        assert(!emu_core_load(rom,32768));assert(backup_type==types[sig]);
        if(sig==4)assert(flash_bank_cnt==FLASH_SIZE_128KB);
        emu_core_close();
    }
    memset(rom,0,32768);memcpy(rom+0xac,"ZZZZ",4);
    for(unsigned sig=0;sig<5;++sig)memcpy(rom+0x123+sig*16,signatures[sig],strlen(signatures[sig]));
    assert(!emu_core_load(rom,32768));assert(backup_type==BACKUP_EEPROM);emu_core_close();
    memset(rom+0x123,0,80);memcpy(rom+32763,"FLASH",5);
    assert(!emu_core_load(rom,32768));assert(backup_type==BACKUP_UNKN);emu_core_close();
    free(rom);
    /* A signature can span both a bank and a short final read. Scan the
     * entire verified MiB even when only the first bank fits. */
    const size_t bytes=1024*1024;
    rom=calloc(1,bytes);assert(rom);memcpy(rom+0xac,"ZZZZ",4);
    for (unsigned i=1;i<10;i++) {
        size_t at=EMU_ROM_BANK_BYTES*3-i;
        memcpy(rom+at,"FLASH512_V",10);
        rom_source_t source={rom,read_at,bytes,0};
        assert(!emu_core_load_source(&source,EMU_ROM_BANK_BYTES));
        assert(gamepak_buffer_count==1);
        assert(backup_type==BACKUP_FLASH && flash_bank_cnt==FLASH_SIZE_64KB);
        emu_core_close();memset(rom+at,0,10);
    }
    free(rom);puts("PASS: backup signatures at unaligned/tail positions, precedence and truncated strings");
}
