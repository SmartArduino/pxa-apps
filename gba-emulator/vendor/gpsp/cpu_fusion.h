/* GPL-2.0-or-later. Exact instruction fusion, independent of ROM identity.
 * No HLE: preserve registers, flags, fetch cycles and event boundaries. The
 * instruction bytes are checked before reuse; stores and hardware events
 * invalidate cached IWRAM validation. */
#ifndef PXA_GPSP_CPU_FUSION_H
#define PXA_GPSP_CPU_FUSION_H

#ifdef PXA_GBA_IDLE_TEST
extern "C" { bool gba_cpu_fusion_enabled = true; uint64_t gba_cpu_fusion_hits[9]; }
#define FUSION_HIT(i) (++gba_cpu_fusion_hits[i])
#else
#define FUSION_HIT(i) ((void)0)
#endif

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
