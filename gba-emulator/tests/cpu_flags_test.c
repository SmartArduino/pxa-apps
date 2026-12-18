/* GPL-2.0-or-later. Flag publication at mode, PSR, memory and IRQ boundaries. */
#include "core.h"
#include "common.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void word(unsigned offset,u32 opcode) {memcpy(vram+offset,&opcode,4);}
static void half(unsigned offset,u16 opcode) {memcpy(vram+offset,&opcode,2);}
static u32 add_flags(u32 a,u32 b) {
    u32 result=a+b;
    return (result&0x80000000u) | (!result?0x40000000u:0) |
        ((u64)a+b>UINT32_MAX?0x20000000u:0) |
        ((~(a^b)&(a^result)&0x80000000u)>>3);
}
static void prepare(u32 a,u32 b,bool thumb) {
    init_cpu();memset(vram,0,64);
    reg[0]=a;reg[1]=b;reg[3]=0x1f;reg[4]=0x03000000;reg[12]=0x08000000;
    reg[REG_PC]=0x06000000;reg[REG_CPSR]=thumb?0x3f:0x1f;
    write_ioreg(REG_IE,0);write_ioreg(REG_IF,0);write_ioreg(REG_IME,0);
}
static u32 reference_shift(u32 value,unsigned kind,unsigned amount,bool by_register,u32 *carry) {
    if(by_register){amount&=255;if(!amount)return value;}
    else if(!amount){
        if(!kind)return value;
        if(kind==3){u32 old=*carry;*carry=value&1;return (value>>1)|(old<<31);}
        amount=32;
    }
    switch(kind){
        case 0:*carry=amount<=32?(value>>(32-amount))&1:0;return amount<32?value<<amount:0;
        case 1:*carry=amount<=32?(value>>(amount-1))&1:0;return amount<32?value>>amount:0;
        case 2:
            *carry=amount<32?(value>>(amount-1))&1:value>>31;
            return amount<32?(u32)((s32)value>>amount):value&0x80000000u?UINT32_MAX:0;
        default:
            amount&=31;
            if(amount)value=(value>>amount)|(value<<(32-amount));
            *carry=value>>31;return value;
    }
}
static void shifter_test(void) {
    const u32 values[]={0,1,UINT32_MAX,0x7fffffff,0x80000000,0xdeadbeef};
    const unsigned shifts[]={0,1,7,31,32,33,255,256};
    for(unsigned kind=0;kind<4;++kind)for(unsigned by_register=0;by_register<2;++by_register)
    for(unsigned shift_index=0;shift_index<sizeof(shifts)/sizeof(*shifts);++shift_index)
    for(unsigned input=0;input<sizeof(values)/sizeof(*values)+2;++input)
    for(unsigned carry=0;carry<2;++carry)for(unsigned set_flags=0;set_flags<2;++set_flags){
        unsigned amount=shifts[shift_index];if(!by_register && amount>31)continue;
        prepare(input<6?values[input]:0,amount,false);
        u32 flags=0x9000001fu|(carry<<29);reg[REG_CPSR]=flags;
        unsigned rm=input==6?15:0,rs=input==7?15:1;
        u32 operand=rm==15?0x06000008u+4*by_register:reg[0];
        u32 expected_c=carry;
        u32 expected=reference_shift(operand,kind,by_register&&rs==15?8:amount,by_register,&expected_c);
        if(set_flags)flags=(expected&0x80000000u)|(!expected?0x40000000u:0)|(expected_c<<29)|0x1000001fu;
        word(0,0xe1a02000u|(set_flags<<20)|(kind<<5)|rm|
             (by_register?(rs<<8)|0x10:amount<<7)); /* MOV(S) r2, shifted operand */
        word(4,0xe10f5000);word(8,0xe12fff1c);
        execute_arm_vram(10000);
        assert(reg[2]==expected && reg[5]==flags && reg[REG_CPSR]==flags);
    }
}

static void condition_test(void) {
    for(unsigned flags=0;flags<16;++flags) {
        const bool n=(flags&8)!=0, z=(flags&4)!=0, c=(flags&2)!=0, v=(flags&1)!=0;
        const bool taken[]={z,!z,c,!c,n,!n,v,!v,c&&!z,!c||z,
                            n==v,n!=v,!z&&n==v,z||n!=v,true,false};
        for(unsigned condition=0;condition<16;++condition) {
            prepare(0,0,false);
            reg[REG_CPSR]=(flags<<28)|0x1f;
            word(0,(condition<<28)|0x03a02001); /* MOV<cond> r2,#1 */
            word(4,0xe12fff1c);                 /* BX r12 */
            execute_arm_vram(10000);
            assert(reg[2]==(unsigned)taken[condition]);
            assert(reg[REG_CPSR]==((flags<<28)|0x1f));
        }
    }
}

static void thumb_alu_run_test(void) {
    prepare(0, 5, true);
    reg[2] = 0x06000013;
    half(0, 0x46f8);  /* MOV r8,pc */
    half(2, 0x45c7);  /* CMP pc,r8 */
    half(4, 0x448f);  /* ADD pc,r1, target 0x0600000d */
    half(6, 0x2200);  /* Skipped */
    half(12, 0x4697); /* MOV pc,r2, target 0x06000013 */
    half(14, 0x2200); /* Skipped */
    half(18, 0x467b); /* MOV r3,pc */
    half(20, 0x4760); /* BX r12 */
    execute_arm_vram(960);
    assert(reg[8] == 0x06000004 && reg[2] == 0x06000013);
    assert(reg[3] == 0x06000016 && reg[REG_CPSR] == 0x2000001f);

    const u32 start = 0x06007ffcu;
    prepare(0, 0, true);
    reg[REG_PC] = start;
    half(0x7ffc, 0x2001); /* MOVS r0,#1 */
    half(0x7ffe, 0x3002); /* ADDS r0,#2, then cross a mapped page */
    half(0x8000, 0x3004);
    half(0x8002, 0x3008);
    half(0x8004, 0x6020); /* STR r0,[r4] */
    half(0x8006, 0x4760); /* BX r12 */
    /* A hook changes the next ALU instruction before it is fetched. */
    assert(cheat_parse(0, "86008002 3010") == CheatNoError);
    cheat_master_hook = start + 6;
    execute_arm_vram(960);
    assert(reg[0] == 23 && read_memory32(reg[4]) == 23);
    cheat_clear();

    /* End a frame after each individual ALU instruction, including the
     * page transition. The returned PC and flags belong to that instant. */
    extern s32 video_count;
    const unsigned sums[] = {1, 3, 7, 23};
    for (unsigned count = 1; count <= 4; ++count) {
        prepare(0, 0, true);
        reg[REG_PC] = start;
        write_ioreg(REG_DISPSTAT, 2);
        write_ioreg(REG_VCOUNT, 227);
        execute_cycles = video_count = count;
        assert(completed_frame(execute_arm_vram(count)));
        assert(reg[REG_PC] == start + 2 * count && reg[0] == sums[count - 1]);
        assert(reg[REG_CPSR] == 0x3f);
    }
    prepare(0, 0, true);
    reg[REG_PC] = start;
    idle_loop_target_pc = start + 6;
    write_ioreg(REG_DISPSTAT, 2);
    write_ioreg(REG_VCOUNT, 227);
    execute_cycles = video_count = 8;
    assert(completed_frame(execute_arm_vram(8)));
    assert(reg[REG_PC] == idle_loop_target_pc && reg[0] == 7);
    idle_loop_target_pc = ~0u;
}

static void banked_register_test(void) {
    init_cpu();
    set_cpu_mode(MODE_SYSTEM);
    for(unsigned i=8;i<=14;++i)reg[i]=0x100+i;
    set_cpu_mode(MODE_FIQ);
    for(unsigned i=8;i<=14;++i)reg[i]=0x200+i;
    set_cpu_mode(MODE_IRQ);
    for(unsigned i=8;i<=12;++i)assert(reg[i]==0x100+i);
    for(unsigned i=8;i<=14;++i)reg[i]=0x300+i;
    set_cpu_mode(MODE_SYSTEM);
    for(unsigned i=8;i<=12;++i)assert(reg[i]==0x300+i);
    assert(reg[REG_SP]==0x10d && reg[REG_LR]==0x10e);
    set_cpu_mode(MODE_FIQ);
    for(unsigned i=8;i<=14;++i)assert(reg[i]==0x200+i);
    set_cpu_mode(MODE_IRQ);
    for(unsigned i=8;i<=14;++i)assert(reg[i]==0x300+i);
    set_cpu_mode(MODE_SYSTEM);
}

int main(int argc,char **argv) {
    assert(argc==2);FILE *f=fopen(argv[1],"rb");assert(f);
    u8 *rom=malloc(32768);assert(rom&&fread(rom,1,32768,f)==32768);fclose(f);
    assert(!emu_core_load(rom,32768));
    const u32 values[]={0,1,0xffffffff,0x7fffffff,0x80000000,0x40000000,0xdeadbeef};
    for(unsigned i=0;i<sizeof(values)/sizeof(*values);++i)
    for(unsigned j=0;j<sizeof(values)/sizeof(*values);++j) {
        u32 a=values[i],b=values[j],flags=add_flags(a,b);
        prepare(a,b,false);
        word(0,0xe0902001); /* ADDS r2,r0,r1 */
        word(4,0xe121f003); /* MSR CPSR_c,r3: preserve freshly calculated NZCV */
        word(8,0xe10f5000); /* MRS r5,CPSR */
        word(12,0xe5842000); /* STR r2,[r4] */
        word(16,0xe8a40004); /* STMIA r4!,{r2} */
        word(20,0xe12fff1c); /* BX r12: return from interpreted VRAM */
        execute_arm_vram(10000);
        assert(reg[2]==a+b&&reg[5]==(flags|0x1f));
        assert(reg[REG_CPSR]==(flags|0x1f));
        assert(read_memory32(0x03000000)==a+b);

        prepare(a,b,true);reg[3]=0x06000020;
        half(0,0x1842); /* ADDS r2,r0,r1 */
        half(2,0x6022); /* STR r2,[r4] */
        half(4,0xc404); /* STMIA r4!,{r2} */
        half(6,0x4718); /* BX r3: Thumb -> ARM */
        word(32,0xe10f5000);word(36,0xe12fff1c);
        execute_arm_vram(10000);
        assert(reg[2]==a+b&&reg[5]==(flags|0x1f));
        assert(reg[REG_CPSR]==(flags|0x1f));

        for(unsigned thumb=0;thumb<2;++thumb) {
            prepare(a,b,thumb);
            if(thumb){half(0,0x1842);half(2,0xdf06);}
            else {word(0,0xe0902001);word(4,0xef060000);}
            execute_arm_vram(10000);
            assert(reg[REG_PC]==8);
            assert(REG_SPSR(MODE_SUPERVISOR)==(flags|(thumb?0x3f:0x1f)));
        }

        /* Enabling IRQ via MSR must publish the flags before saving SPSR. */
        prepare(a,b,false);reg[REG_CPSR]=0x9f;
        write_ioreg(REG_IE,1);write_ioreg(REG_IF,1);write_ioreg(REG_IME,1);
        word(0,0xe0902001);word(4,0xe121f003);
        execute_arm_vram(10000);
        assert(reg[REG_PC]==0x18&&REG_SPSR(MODE_IRQ)==(flags|0x1f));
    }
    banked_register_test();shifter_test();condition_test();thumb_alu_run_test();emu_core_close();free(rom);
    puts("PASS: NZCV, PSR control writes, ARM/Thumb changes, scalar/block stores, SWI and IRQ");
}
