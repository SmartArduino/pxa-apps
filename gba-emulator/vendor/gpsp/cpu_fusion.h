/* GPL-2.0-or-later. Exact instruction fusion, independent of ROM identity.
 * No HLE: preserve registers, flags, fetch cycles and event boundaries. The
 * instruction bytes are checked before reuse; stores and hardware events
 * invalidate cached IWRAM validation. */
#ifndef PXA_GPSP_CPU_FUSION_H
#define PXA_GPSP_CPU_FUSION_H

#ifdef PXA_GBA_IDLE_TEST
extern "C" { bool gba_cpu_fusion_enabled = true; uint64_t gba_cpu_fusion_hits[19]; }
#define FUSION_HIT(i) (++gba_cpu_fusion_hits[i])
#else
#define FUSION_HIT(i) ((void)0)
#endif

/* Keep NZCV and the event budget in Wasm locals across ordinary ARM
 * instructions. Only the selected helper needs addressable temporaries. */
template<auto run, typename... Args>
static inline __attribute__((always_inline)) bool arm_try_block(
    s32 &remaining, u32 &n, u32 &z, u32 &c, u32 &v, Args... args)
{
  s32 budget=remaining;
  u32 nn=n,zz=z,cc=c,vv=v;
  if (!run(args...,budget,nn,zz,cc,vv)) return false;
  remaining=budget;n=nn;z=zz;c=cc;v=vv;
  return true;
}

template<auto run>
static inline __attribute__((always_inline)) bool arm_try_block(s32 &remaining,u8 *page)
{
  s32 budget=remaining;
  if (!run(page,budget)) return false;
  remaining=budget;
  return true;
}

/* Only IWRAM code can reuse validation. CPU stores invalidate it; hardware
 * events, DMA, cheats and ARM/Thumb transitions reset it before execution. */
static struct {u32 pc, words;} fusion_code_cache={~0u,0};
static inline void fusion_write_barrier() {fusion_code_cache.pc=~0u;}

/* The stereo mixer follows its first clamp with a biased second sample,
 * another signed clamp, and a register-only pack. Accept any non-PC bias. */
static bool pcm8_stereo_tail(const u8 *page, u32 offset, unsigned &bias)
{
  const u32 rsbs = cpu_readmap32(page, offset + 20);
  bias = (rsbs >> 16) & 15;
  return (rsbs & 0xfff0ffffu) == 0xe0707826u && bias != REG_PC &&
         cpu_readmap32(page, offset + 24) == 0xe1b071c7u &&
         cpu_readmap32(page, offset + 28) == 0xe3770080u &&
         cpu_readmap32(page, offset + 32) == 0xb3e0707fu &&
         cpu_readmap32(page, offset + 36) == 0xe357007fu &&
         cpu_readmap32(page, offset + 40) == 0xc3a0707fu &&
         cpu_readmap32(page, offset + 44) == 0xe20550ffu &&
         cpu_readmap32(page, offset + 48) == 0xe1855407u;
}

/* ASRS; CMN #128; MVNLT #127; CMP #127; MOVGT #127 converts a
 * signed mixer accumulator to signed PCM8. Match all five instructions and
 * leave NZCV from CMP, even when the final conditional MOV clamps the value. */
static __attribute__((noinline)) bool arm_fuse_pcm8(
  u32 opcode, const u8 *page, s32 &remaining, u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  const unsigned dest = (opcode >> 12) & 15, source = opcode & 15;
  const unsigned shift = (opcode >> 7) & 31;
  const u32 pc = reg[REG_PC], offset = pc & 0x7fff;
  if (!shift || dest == REG_PC || source == REG_PC ||
      pc >= 0x10000000 || offset > 0x8000 - 24 ||
      (cheat_master_hook >= pc && cheat_master_hook < pc + 20) ||
      (idle_loop_target_pc >= pc && idle_loop_target_pc < pc + 20)) return false;
  const unsigned fetch = ws_cyc_seq[pc >> 24][1];
  if (remaining < (s32)(5 * fetch) ||
      cpu_readmap32(page, offset + 4) != (0xe3700080u | dest << 16) ||
      cpu_readmap32(page, offset + 8) != (0xb3e0007fu | dest << 12) ||
      cpu_readmap32(page, offset + 12) != (0xe350007fu | dest << 16) ||
      cpu_readmap32(page, offset + 16) != (0xc3a0007fu | dest << 12)) return false;

  s32 lower_clamped = MAX((s32)reg[source] >> shift, -128);
  reg[dest] = (u32)MIN(lower_clamped, 127);
  unsigned words = 5, bias;
  if (dest == 5 && remaining >= (s32)(13 * fetch) && offset <= 0x8000 - 56 &&
      !(cheat_master_hook >= pc + 20 && cheat_master_hook < pc + 52) &&
      !(idle_loop_target_pc >= pc + 20 && idle_loop_target_pc < pc + 52) &&
      pcm8_stereo_tail(page, offset, bias)) {
    const u32 sample = (reg[6] >> 16) - reg[bias];
    lower_clamped = MAX((s32)sample >> 3, -128);
    reg[7] = (u32)MIN(lower_clamped, 127);
    reg[5] = (reg[5] & 255) | (reg[7] << 8);
    words = 13;
    FUSION_HIT(8);
  }
  const s32 difference = lower_clamped - 127;
  n = difference < 0;
  z = difference == 0;
  c = (u32)lower_clamped >= 127;
  v = 0;
  reg[REG_PC] = pc + 4 * words;
  remaining -= (s32)((words - 1) * fetch);  /* Dispatch charges the final fetch. */
  FUSION_HIT(7);
  return true;
#endif
}

/* Continue through sample advancement when every memory access is already
 * mapped ordinary memory and the sample-end branch will not be taken. */
static inline bool fusion_byte_pointer(u32 address, u8 **out)
{
  unsigned region=address>>24;
  if (!(region==2 || region==3 || region==6 || (region>=8 && region<=12))) return false;
  u8 *page=memory_map_read[address>>15];
  if (!page) return false;
  *out=page+(address&0x7fff);return true;
}

/* Do not fuse across a mapped page, a hook, or the end of the 16 KiB BIOS. */
static bool lz_match(const u8 *page, u32 pc, const u32 *code, unsigned words)
{
  const u32 off=pc&0x7fff,after=pc+words*4;
  if (pc>=0x10000000 || off+words*4>=0x8000 ||
      (page==bios_rom && off+words*4>0x4000) ||
      (cheat_master_hook>=pc && cheat_master_hook<after) ||
      (idle_loop_target_pc>=pc && idle_loop_target_pc<after)) return false;
  for (unsigned i=0;i<words;i++)
    if (cpu_readmap32(page,off+i*4)!=code[i]) return false;
  return true;
}

/* The VRAM routine assembles two consecutive bytes before each STRH. */
static inline void lz_emit_byte(u32 value, u8 *out)
{
  reg[3]|=value<<reg[12];
  if (out) {
    address16(out,0)=eswap16((u16)reg[3]);
    reg[1]+=2;reg[3]=reg[4]=reg[12]=0;
  } else {
    reg[12]=8;reg[4]=1;
  }
}

static inline bool lz_destination(u32 dst, bool half, const u8 *code, u8 **out)
{
  const unsigned dr=dst>>24;
  return (dr==2 || dr==3 || (half && dr==6)) && !(half && (dst&1)) &&
         fusion_byte_pointer(dst,out) && memory_map_read[dst>>15]!=code;
}

/* Two LZ77 literal paths: an all-literal flag byte, or individual literals
 * interspersed with matches. Stop before the stream exit or next match. */
static __attribute__((noinline)) bool arm_fuse_lz_literals(
    bool mixed, u8 *page, s32 &remaining, u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(HAVE_DYNAREC) || defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  static const u32 flags_loop[]={
    0xe3170080,0x1a000026,0xe5d62000,0xe1833c12,0xe3540001,0x00c130b2,
    0x03a03000,0x128cc008,0x13a04001,0x01a0c003,0x01a04003,0xe2555001,
    0xe2866001,0x0a000006,0xe1a07087,0xe25bb001,0xe20770ff,0x1affffed
  };
  static const u32 plain_loop[]={
    0xe4d02001,0xe1833c12,0xe3540001,0x00c130b2,0x03a03000,0x128cc008,
    0x13a04001,0x01a0c003,0x01a04003,0xe2555001,0x0afffff0,0xe1500007,0x1afffff2
  };
  const u32 pc=reg[REG_PC];
  const unsigned words=mixed?18:13,src_reg=mixed?6:0;
  if (reg[4]>1 || reg[12]!=reg[4]*8 || (mixed && (reg[7]&128)) ||
      !lz_match(page,pc,mixed?flags_loop:plain_loop,words)) return false;
  const unsigned cr=pc>>24,fetch=ws_cyc_seq[cr][1];
  bool copied=false;
  while (reg[5]!=1 && !(mixed && (reg[7]&128))) {
    const u32 src=reg[src_reg],dst=reg[1];
    u8 *in,*out=NULL;
    if (!fusion_byte_pointer(src,&in) ||
        (reg[4] && !lz_destination(dst,true,page,&out))) break;
    /* SUBS r11,#1 or CMP r0,r7 supplies the final flags. */
    const u32 lhs=mixed?reg[11]:src+1,rhs=mixed?1:reg[7],diff=lhs-rhs;
    unsigned cost=words*fetch+ws_cyc_nseq[src>>24][0];
    if (out) cost+=ws_cyc_nseq[dst>>24][0];
    if (diff) cost+=ws_cyc_nseq[cr][1];
    if (remaining<(s32)cost) break;
    reg[2]=*in;lz_emit_byte(reg[2],out);
    reg[src_reg]++;reg[5]--;
    if (mixed) {reg[7]=(reg[7]<<1)&255;reg[11]=diff;}
    n=diff>>31;z=diff==0;c=lhs>=rhs;v=((lhs^rhs)&(lhs^diff))>>31;
    reg[REG_PC]=diff?pc:pc+words*4;
    remaining-=cost;copied=true;
    if (!diff) break;
  }
  if (copied) {
    fusion_write_barrier();FUSION_HIT(mixed?13:14);
    remaining+=fetch;
  }
  return copied;
#endif
}

/* Two mapped LDRBs and the register-only distance/length calculation.
 * A missing page must still go through the regular cartridge fault path. */
static __attribute__((noinline)) bool arm_fuse_lz_header(u8 *page,s32 &remaining)
{
#if defined(HAVE_DYNAREC) || defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  static const u32 setup[]={
    0xe5d60000,0xe5d62001,0xe1822400,0xe1a02802,0xe241a001,0xe1a09e22,
    0xe08aa004,0xe1a02202,0xe2450001,0xe04aaa22,0xe2899003,0xe1a08000,
    0xe3a02000,0xea000000
  };
  const u32 pc=reg[REG_PC],src=reg[6];
  u8 *first,*second;
  if (!lz_match(page,pc,setup,14) || !fusion_byte_pointer(src,&first) ||
      !fusion_byte_pointer(src+1,&second)) return false;
  const unsigned cr=pc>>24,fetch=ws_cyc_seq[cr][1];
  const unsigned cost=14*fetch+ws_cyc_nseq[cr][1]+ws_cyc_nseq[src>>24][0]+
                      ws_cyc_nseq[(src+1)>>24][0];
  if (remaining<(s32)cost) return false;
  const u32 token=((u32)*first<<8)|*second;
  reg[10]=reg[1]-1+reg[4]-(token&0xfff);
  reg[9]=(token>>12)+3;reg[8]=reg[0]=reg[5]-1;reg[2]=0;
  reg[REG_PC]=pc+60;remaining-=(s32)(cost-fetch);
  FUSION_HIT(15);
  return true;
#endif
}

/* Backreference loops in the open BIOS LZ77 routines. Match the actual
 * instructions, including the decrement at the backward branch target.
 * Read each byte after previous stores (overlapping runs), and let the
 * interpreter handle the separate end-of-stream branch and partial groups. */
static __attribute__((noinline)) bool arm_fuse_lz_run(
    u32 opcode, u8 *page, s32 &remaining, u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(HAVE_DYNAREC) || defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  static const u32 byte_loop[]={
    0xe2400001,0xe7d32006,0xe1530005,0xe4c12001,0xe2833001,
    0xe1a02000,0x0affffde,0xe1570003,0xcafffff6
  };
  static const u32 half_loop[]={
    0xe2400001,0xe7d2500a,0xe1833c15,0xe3540001,0x00c130b2,0x03a03000,
    0x128cc008,0x13a04001,0x01a0c003,0x01a04003,0xe1520008,0xe1a05000,
    0xe2822001,0x0affffcf,0xe1590002,0xcaffffef
  };
  const bool half=opcode==0xe7d2500a;
  const u32 *code=half?half_loop:byte_loop;
  const unsigned count=half?15:8;
  const u32 pc=reg[REG_PC],off=pc&0x7fff,after=pc+4*count;
  if (off<4 || (half && (reg[4]>1 || reg[12]!=reg[4]*8)) ||
      !lz_match(page,pc-4,code,count+1)) return false;
  const unsigned cr=pc>>24,fetch=ws_cyc_seq[cr][1],index=half?2:3;
  const u32 end=reg[half?8:5],limit=reg[half?9:7],base=reg[half?10:6];
  bool copied=false;
  while (reg[index]!=end) {
    const u32 src=base+reg[index],dst=reg[1],next=reg[index]+1;
    const unsigned dr=dst>>24;
    const bool write=!half || reg[4],taken=(s32)limit>(s32)next;
    u8 *in,*out=NULL;
    if (!fusion_byte_pointer(src,&in)) break;
    if (write && !lz_destination(dst,half,page,&out)) break;
    /* First iteration starts at LDRB. Each following one includes SUB. */
    unsigned cost=(count+copied)*fetch+ws_cyc_nseq[src>>24][0];
    if (write) cost+=ws_cyc_nseq[dr][0];
    if (taken) cost+=ws_cyc_nseq[cr][1];
    if (remaining<(s32)cost) break;
    if (copied) --reg[0];
    if (half) {
      lz_emit_byte(*in,out);
      reg[5]=reg[0];
    } else {
      *out=*in;reg[1]++;reg[2]=reg[0];
    }
    reg[index]=next;
    const u32 diff=limit-next;
    n=diff>>31;z=diff==0;c=limit>=next;v=((limit^next)&(limit^diff))>>31;
    reg[REG_PC]=taken?pc-4:after;
    remaining-=cost;copied=true;
    if (!taken) break;
  }
  if (copied) {
    fusion_write_barrier();FUSION_HIT(half?12:11);
    remaining+=fetch; /* Common ARM dispatch charges the final fetch. */
  }
  return copied;
#endif
}

/* STR[H] r2,[r1],#width / CMP r1,r3 / BNE. Bound the run by the
 * current destination page, the end pointer and the next hardware event.
 * Leave MMIO, palette, OAM and possible self-modification to the bus. */
static __attribute__((noinline)) bool arm_fuse_fill(
    unsigned width, u8 *page, s32 &remaining, u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(HAVE_DYNAREC) || defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  const u32 pc=reg[REG_PC],off=pc&0x7fff,dst=reg[1],end=reg[3];
  const unsigned cr=pc>>24,dr=dst>>24;
  if (cr>=16 || off>=0x8000-12 || (dr!=2 && dr!=3 && dr!=6) ||
      dst>=end || ((dst|end)&(width-1)) ||
      (cheat_master_hook>=pc && cheat_master_hook<pc+12) ||
      (idle_loop_target_pc>=pc && idle_loop_target_pc<pc+12) ||
      cpu_readmap32(page,off+4)!=0xe1510003 ||
      cpu_readmap32(page,off+8)!=0x1afffffc) return false;
  const unsigned fetch=ws_cyc_seq[cr][1],branch=ws_cyc_nseq[cr][1];
  const unsigned cost=3*fetch+ws_cyc_nseq[dr][width==4]+branch;
  if (remaining<(s32)(2*cost-branch)) return false;
  unsigned bytes=0x8000-(dst&0x7fff);
  if (bytes>end-dst) bytes=end-dst;
  unsigned count=(unsigned)remaining/cost;
  if (count>bytes/width) count=bytes/width;
  if (count<2) return false;
  u8 *base=memory_map_read[dst>>15];
  if (!base || base==page) return false;
  u8 *target=base+(dst&0x7fff);
  const u32 value=reg[2];
  fusion_write_barrier();
  if (width==4) {
    for (unsigned i=0;i<count;i++) address32(target,4*i)=eswap32(value);
  } else {
    for (unsigned i=0;i<count;i++) address16(target,2*i)=eswap16((u16)value);
  }
  const u32 next=dst+count*width,diff=next-end;
  reg[1]=next;reg[REG_PC]=next==end?pc+12:pc;
  n=diff>>31;z=diff==0;c=next>=end;v=((next^end)&(next^diff))>>31;
  remaining-=(s32)(cost*count-fetch-(next==end?branch:0));
  FUSION_HIT(9);
  return true;
#endif
}

/* Unrolled affine texture span: form a packed UV index, look up a texel
 * and its shade, advance UV and perform a byte store into GBA VRAM.
 * Re-read each instruction group, including after a mirrored VRAM write.
 * Neither the lookup nor the destination can fault or have MMIO effects. */
static __attribute__((noinline)) bool arm_fuse_texels(u8 *page, s32 &remaining)
{
#if defined(HAVE_DYNAREC) || defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  const u32 start=reg[REG_PC];
  if (start>=0x10000000) return false;
  const unsigned fetch=ws_cyc_seq[start>>24][1];
  u32 pc=start,uv=reg[6],dst=reg[1];
  for (;;) {
    const unsigned off=pc&0x7fff;
    if ((dst>>24)!=6 || off>=0x8000-24 ||
        (cheat_master_hook>=pc && cheat_master_hook<pc+24) ||
        (idle_loop_target_pc>=pc && idle_loop_target_pc<pc+24) ||
        (pc!=start && cpu_readmap32(page,off)!=0xe2068cff) ||
        cpu_readmap32(page,off+4)!=0xe1888c26 ||
        cpu_readmap32(page,off+8)!=0xe7db8008 ||
        cpu_readmap32(page,off+12)!=0xe7da8008 ||
        cpu_readmap32(page,off+16)!=0xe0866087 ||
        cpu_readmap32(page,off+20)!=0xe4c18002) break;
    const u32 texture=reg[11]+((uv&0xff00)|(uv>>24));
    u8 *texel,*color;
    if (!fusion_byte_pointer(texture,&texel)) break;
    const u32 shade=reg[10]+*texel;
    if (!fusion_byte_pointer(shade,&color)) break;
    const unsigned cost=6*fetch+ws_cyc_nseq[texture>>24][0]+
                        ws_cyc_nseq[shade>>24][0]+ws_cyc_nseq[6][0];
    if (remaining<(s32)cost) break;
    u32 at=dst&0x1fffe;
    if (at>=0x18000) at-=0x8000;
    const u32 value=*color;
    address16(vram,at)=eswap16(value*0x101u);
    reg[8]=value;uv+=reg[7]<<1;dst+=2;pc+=24;remaining-=cost;
    FUSION_HIT(10);
  }
  if (pc==start) return false;
  fusion_write_barrier();
  reg[6]=uv;reg[1]=dst;reg[REG_PC]=pc;
  remaining+=fetch;
  return true;
#endif
}

/* A Thumb byte-copy back edge with fixed registers. Batch complete iterations
 * within the current pages and hardware-event slice; keep forward overlap. */
static bool thumb_fuse_byte_copy(u8 *page, s32 &remaining, u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(HAVE_DYNAREC) || defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  const u32 pc=reg[REG_PC],off=pc&0x7fff,src=reg[1],dst=reg[0];
  const unsigned dr=dst>>24;
  if (pc>=0x10000000 || off>=0x8000-12 || (dr!=2 && dr!=3) ||
      (cheat_master_hook>=pc && cheat_master_hook<pc+12) ||
      (idle_loop_target_pc>=pc && idle_loop_target_pc<=pc+12)) return false;

  u8 *in;
  if (!fusion_byte_pointer(src,&in)) return false;
  const unsigned fetch=ws_cyc_seq[pc>>24][0];
  const unsigned cost=6*fetch+ws_cyc_nseq[pc>>24][0]+ws_cyc_nseq[src>>24][0]+ws_cyc_nseq[dr][0];
  if (remaining<(s32)(2*cost)) return false;
  if (cpu_readmap16(page,off+2)!=0x3101 || cpu_readmap16(page,off+4)!=0x7003 ||
      cpu_readmap16(page,off+6)!=0x3001 || cpu_readmap16(page,off+8)!=0x3a01 ||
      cpu_readmap16(page,off+10)!=0xd2f9) return false;

  unsigned count=(unsigned)remaining/cost;
  unsigned src_bytes=0x8000-(src&0x7fff),dst_bytes=0x8000-(dst&0x7fff);
  if (count>src_bytes) count=src_bytes;
  if (count>dst_bytes) count=dst_bytes;
  if (count>reg[2]) count=reg[2]+1;
  if (count<2) return false;

  u8 *out=dr==2 ? ewram+(dst&0x3ffff) : iwram+0x8000+(dst&0x7fff);
  const uintptr_t target=(uintptr_t)out,code=(uintptr_t)(page+off);
  if (target<code+12 && code<target+count) return false;
  fusion_write_barrier();FUSION_HIT(6);
  u8 value=0;
  for (unsigned i=0;i<count;++i) { value=in[i];out[i]=value; }
  const u32 old=reg[2]-(count-1),next=old-1;
  reg[0]=dst+count;reg[1]=src+count;reg[2]=next;reg[3]=value;
  n=next>>31;z=next==0;c=old!=0;v=old==0x80000000u;
  reg[REG_PC]=c?pc:pc+12;
  remaining-=(s32)(count*cost-fetch); /* The dispatch epilogue charges one fetch. */
  return true;
#endif
}
/* A packed stereo word covers four samples. The scalar entry has already
 * validated the complete inner loop in this hardware slice. Accumulate in
 * locals and commit only if all four iterations fit. No page faults, final
 * sample handling or event overshoot are allowed on this path. */
static bool mix_sample_word(bool direct, unsigned phase, s32 &remaining)
{
  const u32 source=reg[3],offset=source&0x7fff;
  const unsigned region=source>>24;
  if (region<8 || region>12 || offset>0x8000-17) return false;
  const u8 *page=memory_map_read[source>>15];
  if (!page) return false;
  const u8 *samples=page+offset;
  const unsigned fetch=ws_cyc_seq[3][1],branch=ws_cyc_nseq[3][1];
  const unsigned read=ws_cyc_nseq[region][0];
  unsigned cost=3*branch+4*(direct?9*fetch+read:13*fetch);
  if (remaining<(s32)cost) return false;
  u32 position=reg[phase],advance=reg[4];
  /* At most four source bytes per step, no wrap of the phase. */
  if (!direct && (position>=0x800000 || advance>0x2000000 ||
      (s32)reg[2]<=(s32)((position+4*advance)>>23))) return false;
  u32 left=reg[6],right=reg[7],a=reg[0],b=reg[1],product=0,step=0;
  unsigned used=0;
  for (unsigned i=0;i<4;++i) {
    u32 value;
    if (direct) {
      value=a=(u32)(s32)(s8)samples[used++];
    } else {
      value=a+(u32)((s32)(position*b)>>23);
      position+=advance;
      step=position>>23;
      if (step) {
        position&=0x7fffff;
        used+=step;
        a=step==1?a+b:(u32)(s32)(s8)samples[used-1];
        b=(u32)(s32)(s8)samples[used]-a;
        cost+=8*fetch+(step==1?read:2*read);
      } else cost+=branch;
    }
    product=(reg[11]*value)&~0x00ff0000u;
    left=((left>>8)|(left<<24))+((reg[10]*value)&~0x00ff0000u);
    right=((right>>8)|(right<<24))+product;
  }
  if (remaining<(s32)cost) return false;
  remaining-=cost;
  reg[6]=left;reg[7]=right;reg[3]=source+used;
  reg[0]=a;reg[1]=direct?product:b;
  if (!direct) {
    reg[2]-=used;reg[12]=product;reg[phase]=position;
    reg[phase==14?9:14]=step?step-1:0;
  }
  FUSION_HIT(direct?17:18);
  return true;
}

/* Fold stereo writeback with the accumulator reload. Continue with full
 * words only for a previously verified IWRAM mixer. */
static __attribute__((noinline)) bool arm_fuse_mix_output(
    u8 *page, s32 &remaining, u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(HAVE_DYNAREC) || defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  const u32 pc=reg[REG_PC],off=pc&0x7fff,dst=reg[5],at=dst&0x7fff;
  const unsigned cr=pc>>24,dr=dst>>24;
  if ((cr!=3 && cr!=6) || off<12 || off>=0x8000-16 ||
      (dr!=2 && dr!=3) || (dst&3) || at>0x8000-0x638 ||
      cpu_readmap32(page,off+4)!=0xe4856004 ||
      cpu_readmap32(page,off+8)!=0xe2588004) return false;
  const u32 branch=cpu_readmap32(page,off+12);
  if ((branch&0xffffff00u)!=0xcaffff00u) return false;
  const unsigned back=(256-(branch&255))*4;
  if (back<28 || back-20>off) return false;
  const u32 head=pc-(back-20),start=head&0x7fff;
  if (cpu_readmap32(page,start)!=0xe5956000 ||
      cpu_readmap32(page,start+4)!=0xe5957630 ||
      (cheat_master_hook>=head && cheat_master_hook<pc+16) ||
      (idle_loop_target_pc>=head && idle_loop_target_pc<pc+16)) return false;
  u8 *data=memory_map_read[dst>>15];
  if (!data) return false;
  const unsigned fetch=ws_cyc_seq[cr][1],access=ws_cyc_nseq[dr][1];
  const unsigned words=(off-start-8)/4;
  const bool validated=cr==3 && fusion_code_cache.pc==head+8 &&
      fusion_code_cache.words==words && (words==9 || words==21);
  const unsigned phase=validated && cpu_readmap32(page,start+8)==0xe00e0199?9:14;
  bool wrote=false;
  for (unsigned pos=at;pos<=0x8000-0x638;pos+=4) {
    const u32 before=reg[8],diff=before-4;
    const bool repeat=(s32)before>4;
    const unsigned cost=4*fetch+2*access+(repeat?2*(fetch+access)+ws_cyc_nseq[cr][1]:0);
    if (remaining<(s32)cost) break;
    /* Keep the validated inner loop only when both stores miss the entire
     * code span, including its mirrored IWRAM addresses. */
    if (data==page && ((pos>=start && pos<off+16) ||
        (pos+0x630>=start && pos+0x630<off+16))) break;
    if (dr==3 && !validated) fusion_write_barrier();
    address32(data,pos+0x630)=eswap32(reg[7]);
    address32(data,pos)=eswap32(reg[6]);
    reg[5]+=4;reg[8]=diff;
    n=diff>>31;z=diff==0;c=before>=4;v=((before^4u)&(before^diff))>>31;
    reg[REG_PC]=repeat?head+8:pc+16;
    remaining-=cost;wrote=true;
    FUSION_HIT(16);
    if (!repeat) break;
    reg[6]=cpu_readmap32(data,pos+4);
    reg[7]=cpu_readmap32(data,pos+0x634);
    if (!validated || !mix_sample_word(words==9,phase,remaining)) break;
    /* Four ADDS r5,#0x40000000 return to the same positive WRAM address. */
    n=z=v=0;c=1;reg[REG_PC]=pc;
  }
  if (wrote) remaining+=fetch;
  return wrote;
#endif
}

static void arm_fuse_sample_tail(u32 pc,u8 *page,u32 off,unsigned fetch,
                                unsigned tmp,unsigned phase,s32 &remaining,
                                u32 &n,u32 &z,u32 &c,u32 &v)
{
  if (off>=0x8000-84 ||
      (cheat_master_hook>=pc+40 && cheat_master_hook<pc+84) ||
      (idle_loop_target_pc>=pc+40 && idle_loop_target_pc<pc+84)) return;
  u32 step=reg[tmp];
  if (step && (s32)reg[2]<=(s32)step) return;
  if (!(fusion_code_cache.pc==pc && fusion_code_cache.words==21) &&
     (cpu_readmap32(page,off+40)!=0x0a000007 ||
      cpu_readmap32(page,off+44)!=(0xe3c005feu|phase<<16|phase<<12) ||
      cpu_readmap32(page,off+48)!=(0xe0522000u|tmp) ||
      (cpu_readmap32(page,off+52)&0xff000000)!=0xda000000 ||
      cpu_readmap32(page,off+56)!=(0xe2500001u|tmp<<16|tmp<<12) ||
      cpu_readmap32(page,off+60)!=0x00800001 ||
      cpu_readmap32(page,off+64)!=(0x11b300d0u|tmp) ||
      cpu_readmap32(page,off+68)!=0xe1f310d1 ||
      cpu_readmap32(page,off+72)!=0xe0411000 ||
      cpu_readmap32(page,off+76)!=0xe2955101 ||
      cpu_readmap32(page,off+80)!=0x3affffea)) return;
  if ((pc>>24)==3) {fusion_code_cache.pc=pc;fusion_code_cache.words=21;}
  u32 old=reg[5],next=old+0x40000000u;
  unsigned branch_cost=ws_cyc_nseq[pc>>24][1];
  unsigned cost=(step?11:3)*fetch + (step?0:branch_cost) + (next>=old?branch_cost:0);
  u32 address=reg[3];u8 *first=NULL,*second=NULL;
  if(step) {
    if(step>1) {
      address+=step-1;
      if(!fusion_byte_pointer(address,&first))return;
      cost+=ws_cyc_nseq[address>>24][0];
    }
    ++address;
    if(!fusion_byte_pointer(address,&second))return;
    cost+=ws_cyc_nseq[address>>24][0];
  }
  /* One fetch remains pending in the ordinary dispatch epilogue. */
  if (remaining<(s32)(cost+fetch))return;
  if(step) {
    reg[phase]&=~0x3f800000u;
    reg[2]-=step;reg[tmp]=step-1;
    reg[0]=step==1 ? reg[0]+reg[1] : (u32)(s32)(s8)*first;
    reg[1]=(u32)(s32)(s8)*second-reg[0];reg[3]=address;
  }
  FUSION_HIT(1);
  reg[5]=next;n=next>>31;z=next==0;c=next<old;
  v=((~(old^0x40000000u))&(old^next))>>31;
  reg[REG_PC]=c?pc+84:pc;
  remaining-=cost;
}

static bool arm_fuse_multiply(u32 opcode, u8 *page, s32 &remaining,
                             u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  /* Two register allocations of a common stereo interpolation block.
   * All ten instructions are ALU operations; only the final MOVS sets NZC.
   * Matching the complete sequence avoids any dependency on game addresses. */
  unsigned tmp, phase;
  if (opcode == 0xe009019e) { tmp=9; phase=14; }
  else if (opcode == 0xe00e0199) { tmp=14; phase=9; }
  else return false;
  u32 pc=reg[REG_PC], off=pc & 0x7fff;
  unsigned fetch=ws_cyc_seq[(pc >> 24) & 15][1];
  if (off >= 0x8000-40 || remaining < (s32)(10*fetch) ||
      (cheat_master_hook >= pc && cheat_master_hook < pc+40) ||
      (idle_loop_target_pc >= pc && idle_loop_target_pc < pc+40)) return false;
  if (fusion_code_cache.pc!=pc &&
     (cpu_readmap32(page,off+4) != (0xe0800bc0u | tmp << 12 | tmp) ||
      cpu_readmap32(page,off+8) != (0xe00c009au | tmp << 8) ||
      cpu_readmap32(page,off+12) != 0xe3ccc8ff ||
      cpu_readmap32(page,off+16) != 0xe08c6466 ||
      cpu_readmap32(page,off+20) != (0xe00c009bu | tmp << 8) ||
      cpu_readmap32(page,off+24) != 0xe3ccc8ff ||
      cpu_readmap32(page,off+28) != 0xe08c7467 ||
      cpu_readmap32(page,off+32) != (0xe0800004u | phase << 16 | phase << 12) ||
      cpu_readmap32(page,off+36) != (0xe1b00ba0u | tmp << 12 | phase))) return false;
  if ((pc>>24)==3 && fusion_code_cache.pc!=pc) {fusion_code_cache.pc=pc;fusion_code_cache.words=10;}
again:
  FUSION_HIT(0);
  u32 sample=reg[0]+(u32)((s32)(reg[phase]*reg[1]) >> 23);
  u32 left=(reg[10]*sample) & ~0x00ff0000u;
  u32 right=(reg[11]*sample) & ~0x00ff0000u;
  reg[6]=left+((reg[6] >> 8) | (reg[6] << 24));
  reg[7]=right+((reg[7] >> 8) | (reg[7] << 24));
  reg[12]=right;
  u32 position=reg[phase]+reg[4];
  reg[phase]=position; reg[tmp]=position >> 23;
  n=0; z=(position >> 23)==0; c=(position >> 22) & 1;
  reg[REG_PC]=pc+40;
  /* The ordinary dispatch epilogue charges the final instruction fetch. */
  remaining-=9*fetch;
  arm_fuse_sample_tail(pc,page,off,fetch,tmp,phase,remaining,n,z,c,v);
  if (reg[REG_PC]==pc && remaining>=(s32)(11*fetch)) {
    remaining-=fetch; /* Complete this iteration before starting another. */
    goto again;
  }
  return true;
#endif
}

/* Direct signed-sample stereo mixing. Decode the exact nine instructions,
 * then run complete iterations within the current hardware event slice. */
static bool arm_fuse_direct_sample(u32 opcode, u8 *page, s32 &remaining,
                                   u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  if (opcode!=0xe0d300d1) return false;
  u32 pc=reg[REG_PC],off=pc&0x7fff;
  if (pc>=0x10000000 || off>0x8000-36 ||
      (cheat_master_hook>=pc && cheat_master_hook<pc+36) ||
      (idle_loop_target_pc>=pc && idle_loop_target_pc<pc+36)) return false;
  unsigned fetch=ws_cyc_seq[pc>>24][1];
  if (fusion_code_cache.pc!=pc &&
      (cpu_readmap32(page,off+4)!=0xe001009a ||
       cpu_readmap32(page,off+8)!=0xe3c118ff ||
       cpu_readmap32(page,off+12)!=0xe0816466 ||
       cpu_readmap32(page,off+16)!=0xe001009b ||
       cpu_readmap32(page,off+20)!=0xe3c118ff ||
       cpu_readmap32(page,off+24)!=0xe0817467 ||
       cpu_readmap32(page,off+28)!=0xe2955101 ||
       cpu_readmap32(page,off+32)!=0x3afffff6)) return false;
  if ((pc>>24)==3) {fusion_code_cache.pc=pc;fusion_code_cache.words=9;}
  bool mixed=false;
  for (;;) {
    u8 *sample;
    if (!fusion_byte_pointer(reg[3],&sample)) break;
    u32 old=reg[5],next=old+0x40000000u;
    unsigned cost=9*fetch+ws_cyc_nseq[reg[3]>>24][0];
    if (next>=old) cost+=ws_cyc_nseq[pc>>24][1];
    if (remaining<(s32)cost) break;
    FUSION_HIT(3);
    reg[0]=(u32)(s32)(s8)*sample;reg[3]++;
    u32 left=(reg[10]*reg[0])&~0x00ff0000u;
    reg[1]=(reg[11]*reg[0])&~0x00ff0000u;
    reg[6]=left+((reg[6]>>8)|(reg[6]<<24));
    reg[7]=reg[1]+((reg[7]>>8)|(reg[7]<<24));
    reg[5]=next;n=next>>31;z=next==0;c=next<old;
    v=((~(old^0x40000000u))&(old^next))>>31;
    reg[REG_PC]=c?pc+36:pc;
    remaining-=cost;mixed=true;
    if (c) break;
  }
  if (mixed) remaining+=fetch; /* Dispatch charges the last fetch. */
  return mixed;
#endif
}

/* Exact halfword CpuSet loop. Retain scalar bus order (including overlap),
 * palette/OAM effects and the final partial iteration at hardware events.
 * The out-of-line body leaves ordinary CMP dispatch small. */
static __attribute__((noinline)) u32 arm_fuse_half_copy(u8 *page, s32 remaining)
{
  s32 initial=remaining;
  u32 pc=reg[REG_PC],off=pc&0x7fff;
  if (pc>=0x10000000 || off>0x8000-28 ||
      (cheat_master_hook>=pc && cheat_master_hook<pc+28) ||
      (idle_loop_target_pc>=pc && idle_loop_target_pc<pc+28) ||
      cpu_readmap32(page,off+4)!=0x91d2c0b0 ||
      cpu_readmap32(page,off+8)!=0x859fc0a0 ||
      cpu_readmap32(page,off+12)!=0xe181c0b2 ||
      cpu_readmap32(page,off+16)!=0xe2822002 ||
      cpu_readmap32(page,off+20)!=0xe1520003 ||
      cpu_readmap32(page,off+24)!=0x1afffff8) return 0;
  unsigned cr=pc>>24,fetch=ws_cyc_seq[cr][1];
  bool copied=false;
  for (;;) {
    u32 src=reg[2],dst=reg[1]+src,next=src+2;
    unsigned sr=src>>24,dr=dst>>24;
    if (((src|dst)&1) || src>reg[4] ||
        !(sr==2 || sr==3 || sr==6 || (sr>=8 && sr<=12)) ||
        !(dr==2 || dr==3 || dr==5 || dr==6 || dr==7)) break;
    u8 *source=memory_map_read[src>>15];
    if (!source) break;
    bool repeat=next!=reg[3];
    unsigned cost=7*fetch+ws_cyc_nseq[sr][0]+ws_cyc_nseq[dr][0];
    if (repeat) cost+=ws_cyc_nseq[cr][1];
    if (remaining<(s32)cost) break;
    u8 *target;
    if (dr==2) target=ewram+(dst&0x3ffff);
    else if (dr==3) target=iwram+0x8000+(dst&0x7fff);
    else if (dr==5) target=(u8*)palette_ram+(dst&0x3ff);
    else if (dr==7) target=(u8*)oam_ram+(dst&0x3ff);
    else {u32 at=dst&0x1ffff;if(at>=0x18000)at-=0x8000;target=vram+at;}
    uintptr_t out=(uintptr_t)target,code=(uintptr_t)(page+off);
    if (out>=code && out<code+28) break;
    fusion_write_barrier();FUSION_HIT(5);
    u32 value=cpu_readmap16(source,src&0x7fff);
    address16(target,0)=eswap16(value);
    if (dr==7) reg[OAM_UPDATED]=1;
    if (dr==5) address16(palette_ram_converted,dst&0x3ff)=convert_palette(value);
    reg[12]=value;reg[2]=next;
    reg[REG_PC]=repeat?pc:pc+28;
    remaining-=cost;copied=true;
    if (!repeat) break;
  }
  return copied ? (u32)(initial-remaining-fetch) : 0;
}

/* Checked word-copy iterations, including palette conversion and OAM dirty
 * tracking. Only complete iterations fit before the next hardware event. */
static bool arm_fuse_copy(u32 opcode, u8 *page, s32 &remaining,
                         u32 &n, u32 &z, u32 &c, u32 &v)
{
#if defined(PXA_GBA_PROFILE) || defined(TRACE_INSTRUCTIONS)
  return false;
#else
#ifdef PXA_GBA_IDLE_TEST
  if (!gba_cpu_fusion_enabled) return false;
#endif
  if (opcode==0xe1520004) {
    u32 used=arm_fuse_half_copy(page,remaining);
    if (!used) return false;
    remaining-=used;
    u32 next=reg[2],diff=next-reg[3];
    n=diff>>31;z=diff==0;c=next>=reg[3];v=((next^reg[3])&(next^diff))>>31;
    return true;
  }
  const bool counted=opcode==0xe152000c;
  if (opcode != 0xe153000c && !counted) return false;
  u32 pc=reg[REG_PC],off=pc&0x7fff;
  if (pc>=0x10000000 || off >= 0x8000-28 ||
      (cheat_master_hook>=pc && cheat_master_hook<pc+28) ||
      (idle_loop_target_pc>=pc && idle_loop_target_pc<pc+28)) return false;
  unsigned cr=pc>>24,fetch=ws_cyc_seq[cr][1];
  bool copied=false;
  for (;;) {
    u32 src=reg[counted?2:3],dst=reg[1]+src,next=src+4;
    u32 count=reg[3]-1;
    bool repeat=counted?count!=0:next!=reg[0];
    unsigned sr=src>>24,dr=dst>>24;
    if (((src|dst)&3) || src>reg[12] ||
        !(sr==2 || sr==3 || sr==6 || (sr>=8 && sr<=12)) ||
        !(dr==2 || dr==3 || dr==5 || dr==6 || dr==7)) break;
    u8 *source=memory_map_read[src>>15];
    if (!source) break;
    unsigned cost=7*fetch+ws_cyc_nseq[sr][1]+ws_cyc_nseq[dr][1];
    if (repeat) cost+=ws_cyc_nseq[cr][1];
    if (remaining<(s32)cost) break;
    /* No accepted write can alter these instructions, even through a mirror.
     * Rechecking once per call suffices across its consecutive iterations. */
    if (!copied && (cpu_readmap32(page,off+4)!=(counted?0x95920000u:0x95932000u) ||
        cpu_readmap32(page,off+8)!=(counted?0x859f0060u:0x859f201cu) ||
        cpu_readmap32(page,off+12)!=(counted?0xe2533001u:0xe7812003u) ||
        cpu_readmap32(page,off+16)!=(counted?0xe7810002u:0xe2833004u) ||
        cpu_readmap32(page,off+20)!=(counted?0xe2822004u:0xe1530000u) ||
        cpu_readmap32(page,off+24)!=0x1afffff8)) break;
    u8 *target;
    if (dr==2) target=ewram+(dst&0x3ffff);
    else if (dr==3) target=iwram+0x8000+(dst&0x7fff);
    else if (dr==5) target=(u8*)palette_ram+(dst&0x3ff);
    else if (dr==7) target=(u8*)oam_ram+(dst&0x3ff);
    else {u32 at=dst&0x1ffff;if(at>=0x18000)at-=0x8000;target=vram+at;}
    uintptr_t out=(uintptr_t)target, code=(uintptr_t)(page+off);
    if (out>=code && out<code+28) break;
    fusion_write_barrier();FUSION_HIT(counted?4:2);
    u32 value=cpu_readmap32(source,src&0x7fff);
    address32(target,0)=eswap32(value);
    if (dr==7) reg[OAM_UPDATED]=1;
    if (dr==5) {
      u32 low=value&0xffff,high=value>>16;
      address16(palette_ram_converted,dst&0x3ff)=convert_palette(low);
      address16(palette_ram_converted,(dst&0x3ff)+2)=convert_palette(high);
    }
    if (counted) {
      u32 old=reg[3];reg[0]=value;reg[2]=next;reg[3]=count;
      n=count>>31;z=count==0;c=old>=1;
      v=((old^1u)&(old^count))>>31;
    } else {
      reg[2]=value;reg[3]=next;
      u32 diff=next-reg[0];
      n=diff>>31;z=diff==0;c=next>=reg[0];
      v=((next^reg[0])&(next^diff))>>31;
    }
    reg[REG_PC]=repeat?pc:pc+28;
    remaining-=cost;copied=true;
    if (!repeat) break;
  }
  if (copied) remaining+=fetch; /* Dispatch epilogue charges the last fetch. */
  return copied;
#endif
}
#endif
