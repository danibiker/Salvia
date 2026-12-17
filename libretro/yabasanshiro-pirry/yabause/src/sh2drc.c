/*
 * sh2drc.c - SH2 core that runs both SH2s on PicoDrive's recompiler.
 *
 * yabause keeps the registers in SH2_struct between calls; Exec copies them
 * into the recompiler's context, runs, and copies them back, so everything
 * else (GetRegisters, the debugger, save states, BIOS HLE) keeps working on
 * SH2_struct. Interrupts stay in yabause's queue (the interpreter's
 * functions); the recompiler only sees the level of the top one
 * (pending_level) and takes it through yabdrc_irq_ack().
 *
 * Undefined opcodes are yabause's HLE hooks (functions of the BIOS for the
 * extended backup RAM, HLE BIOS): the recompiler stops on them and
 * SH2InterpreterUndecoded() runs the hook, as with the interpreter. For the
 * extended backup RAM the interpreter fetches 0x0000 at some BIOS addresses
 * (FetchBios in sh2int.c); the recompiler sees the same, for instruction
 * fetches only (sh2drc_is_hle_pc in sh2_drc/sh2drc_pico.c).
 *
 * Work RAM writes drop translated code over them: memory.c calls
 * WramWriteHook, SCU DMA and others call SH2WriteNotify.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core.h"
#include "sh2core.h"
#include "sh2int.h"
#include "sh2drc.h"
#include "memory.h"
#include "yabause.h"
#include "yab_perf.h"

void YuiMsg(const char *format, ...);   /* libretro.c */

#ifdef SH2_PICODRC

#include "sh2_drc/sh2drc_glue.h"

static int drc_bios_patch = -1;  /* yabsys.extend_backup passed to the recompiler */
static int drc_maps_ready = 0;
static int drc_flush_pending = 0; /* flush the translation cache at the next Exec */

/* ---- memory callbacks of the recompiler -------------------------------- */

/* Wait states. The interpreter adds the access time of each memory area
   (GET_MEM_CYCLE_R/W in memory.c: CD block 24, BIOS 16, ...). Without them
   a polling loop runs many more turns per emulated time, and the BIOS gives
   up waiting for the CD block before it answers (no game boots). Accesses
   through these handlers add their wait states here; Exec charges them to
   the slice, and the excess shortens the next ones (pre_cycle). Work RAM
   and BIOS reads are direct in the recompiled code and add none. */
u32 drc_wait_cycles = 0;   /* [yabause] also sh2_drc/sh2drc_pico.c (w_wram*) */

unsigned int yabdrc_read8(unsigned int a)
{
   u32 c = 0;
   u8 v = MappedMemoryReadByte(a, &c);
   drc_wait_cycles += c;
   return v;
}

unsigned int yabdrc_read16(unsigned int a)
{
   u32 c = 0;
   u16 v = MappedMemoryReadWord(a, &c);
   drc_wait_cycles += c;
   return v;
}

unsigned int yabdrc_read32(unsigned int a)
{
   u32 c = 0;
   u32 v = MappedMemoryReadLong(a, &c);
   drc_wait_cycles += c;
   return v;
}

void yabdrc_write8(unsigned int a, unsigned int d)
{
   u32 c = 0;
   MappedMemoryWriteByte(a, (u8)d, &c);
   drc_wait_cycles += c;
}

void yabdrc_write16(unsigned int a, unsigned int d)
{
   u32 c = 0;
   MappedMemoryWriteWord(a, (u16)d, &c);
   drc_wait_cycles += c;
}

void yabdrc_write32(unsigned int a, unsigned int d)
{
   u32 c = 0;
   MappedMemoryWriteLong(a, d, &c);
   drc_wait_cycles += c;
}

static void SH2DrcWramWritten(u32 addr, u32 len)
{
   YPROF_INC(YP_EXTWR);
   YPROF_ADD(YP_EXTWR_B, len);
   sh2drc_ram_written(addr, len);
}

/* [yabause] SH2WriteNotify comes after every SCU or SH2 DMA, whatever its destination (VDP1/VDP2 VRAM,
   sound RAM...). Only work RAM holds translated code, and sh2drc_ram_written maps any address onto it:
   a DMA into VDP2 VRAM invalidated the code at the same offset of high work RAM (Resident Evil: its
   title screen DMAs every frame and the code was translated again and again, 6 fps on the Xbox 360). */
static void SH2DrcWriteNotify(u32 start, u32 length)
{
   const u32 d = start & 0x1FFFFFFF;
   if ((d & 0x1FF00000) == 0x00200000 || (d & 0x1E000000) == 0x06000000)
   {
      YPROF_INC(YP_EXTWR);
      YPROF_ADD(YP_EXTWR_B, length);
      sh2drc_ram_written(start, length);
   }
}

/* ---- interrupts --------------------------------------------------------- */

static int TopLevel(SH2_struct *context)
{
   if (context->NumberOfInterrupts == 0)
      return 0;
   return context->interrupts[context->NumberOfInterrupts - 1].level;
}

static void UpdatePending(SH2_struct *context)
{
   sh2drc_set_pending(context->isslave ? 1 : 0, TopLevel(context));
}

/* the recompiler takes the top interrupt (it already pushed SR and PC and
   raised I); returns its vector */
unsigned int yabdrc_irq_ack(int cpu)
{
   SH2_struct *context = cpu ? SSH2 : MSH2;
   u8 vector = 0;

   if (context->NumberOfInterrupts != 0)
   {
      vector = context->interrupts[context->NumberOfInterrupts - 1].vector;
      context->NumberOfInterrupts--;
      context->isIdle = 0;
      context->isSleeping = 0;
   }
   UpdatePending(context);
   return vector;
}

static void SH2DrcSendInterrupt(SH2_struct *context, u8 vector, u8 level)
{
   SH2InterpreterSendInterrupt(context, vector, level);
   UpdatePending(context);
}

static void SH2DrcRemoveInterrupt(SH2_struct *context, u8 vector, u8 level)
{
   SH2InterpreterRemoveInterrupt(context, vector, level);
   UpdatePending(context);
}

static void SH2DrcSetInterrupts(SH2_struct *context, int num_interrupts,
                                const interrupt_struct interrupts[MAX_INTERRUPTS])
{
   SH2InterpreterSetInterrupts(context, num_interrupts, interrupts);
   UpdatePending(context);
}

/* ---- BIOS copy and memory map ------------------------------------------- */

/* Flush the translation cache and pass the HLE hook state (extended backup
   RAM, see sh2drc_is_hle_pc) to the recompiler. Only between slices, never
   while translated code runs. */
static void UpdateBiosCopy(void)
{
   sh2drc_set_hle_mode(yabsys.extend_backup);
   drc_bios_patch = yabsys.extend_backup;
   sh2drc_flush();
}

static void SetupMaps(void)
{
   if (BiosRom == NULL || LowWram == NULL || HighWram == NULL || MSH2 == NULL || SSH2 == NULL)
      return;
   sh2drc_setup_maps(BiosRom, LowWram, HighWram, MSH2->DataArray, SSH2->DataArray);
   UpdateBiosCopy();
   drc_maps_ready = 1;
}

/* ---- core interface ----------------------------------------------------- */

#if YAB_DIAG_ENABLED
static void IdleDiagReset(void);   /* [yabause] below */
#endif

static int SH2DrcInit(void)
{
   if (SH2InterpreterInit() != 0)
      return -1;
   if (sh2drc_init() != 0)
      return -1;
   drc_maps_ready = 0;
   drc_bios_patch = -1;
   WramWriteHook = SH2DrcWramWritten;
#if YAB_DIAG_ENABLED
   IdleDiagReset();   /* [yabause] the diagnostics of each game start empty */
#endif
   return 0;
}

static void SH2DrcDeInit(void)
{
   WramWriteHook = NULL;
   sh2drc_deinit();
   drc_maps_ready = 0;
   SH2InterpreterDeInit();
}

static void SH2DrcReset(SH2_struct *context)
{
   SH2InterpreterReset(context);
   /* The BIOS and the RAMs are allocated after SH2Init, so they are mapped at
      the first Exec. A reset can come while the other CPU runs translated
      code (the master starts the slave through the SMPC): flushing the
      translation cache then would pull the running code from under it, so
      the flush waits for the start of the next Exec. */
   drc_flush_pending = 1;
   UpdatePending(context);
}

static void RegsIn(const SH2_struct *context, struct sh2drc_regs *r)
{
   memcpy(r->r, context->regs.R, sizeof(r->r));
   r->pc = context->regs.PC;
   r->pr = context->regs.PR;
   r->sr = context->regs.SR.all & 0x3f3;
   r->gbr = context->regs.GBR;
   r->vbr = context->regs.VBR;
   r->mach = context->regs.MACH;
   r->macl = context->regs.MACL;
}

static void RegsOut(SH2_struct *context, const struct sh2drc_regs *r)
{
   memcpy(context->regs.R, r->r, sizeof(r->r));
   context->regs.PC = r->pc;
   context->regs.PR = r->pr;
   context->regs.SR.all = (context->regs.SR.all & ~0x3f3) | (r->sr & 0x3f3);
   context->regs.GBR = r->gbr;
   context->regs.VBR = r->vbr;
   context->regs.MACH = r->mach;
   context->regs.MACL = r->macl;
}

/* ---- idle loops ----------------------------------------------------------- */
/* [yabause] A slice that starts on a loop that only reads memory and tests it (the slave SH2
   waiting on FTCSR for the master's command, a CPU polling a flag in work RAM) is skipped: the
   loop is evaluated here twice on copies of the registers; if both turns branch back to the
   start and the second leaves the registers as the first, nothing changes until another device
   writes that memory, which happens outside this slice. The registers take the values of a
   turn and the whole slice is charged. Only side-effect-free reads (work RAM, on-chip
   registers, SCU registers); no skip with an interrupt above the mask pending. */
int g_sh2_idle_skip = 1;
#if defined(YGL_REAL_GL)
static unsigned long idle_stat[2][2];
#endif

static int IdleReadable(u32 a)
{
   if ((a & 0xFFFFFE00) == 0xFFFFFE00)
      return 1;   /* on-chip peripherals */
   if ((a >> 29) > 1)
      return 0;   /* purge, address/data array, I/O */
   a &= 0x07FFFFFF;
   if (a >= 0x06000000)
      return 1;   /* high work RAM */
   if (a >= 0x00200000 && a < 0x00300000)
      return 1;   /* low work RAM */
   if (a >= 0x05FE0000 && a < 0x05FE0100)
      return 1;   /* SCU registers */
   return 0;
}

/* reads of the last evaluated turn: a CPU found idle is checked again by re-reading only these */
#define IDLE_MAX_READS 4
static int idle_rec_n;
static u32 idle_rec_addr[IDLE_MAX_READS], idle_rec_val[IDLE_MAX_READS];
static int idle_rec_size[IDLE_MAX_READS];
static struct {
   int valid, n;
   u32 pc, sr, r[16];
   u32 addr[IDLE_MAX_READS], val[IDLE_MAX_READS];
   int size[IDLE_MAX_READS];
   int k, tc;   /* [yabause] counter register (-1 none) and cycles of a turn */
   u32 d;       /* added to the counter by each turn */
} idle_cache[2];
/* [yabause] ADD #imm,Rn found in the delay slot of the closing branch (-1 none), opcodes of a turn */
static int idle_add_reg = -1, idle_turn_ops;

/* [yabause] Slices that start where no idle or delay loop can start. Every slice not skipped runs both
   detectors first (DelayLoop, IdleLoop), and they read the code through the memory handlers: about 0.75 us
   a slice on the Xbox 360, 1.6 ms a frame in Burning Rangers ([PROF/M|S] det), whose doorbells give it 10
   slices per line and CPU. When the first turn of IdleTurn fails for its opcodes alone (an opcode it does
   not take, a delay slot, more than 12 opcodes) and no conditional branch or register-built address was on
   the way, it fails again at that PC as long as the same opcodes are there, whatever the registers; if
   neither pattern of DelayLoop is at the PC either, the PC goes into this table with the opcodes walked.
   A hit compares those opcodes with work RAM directly (code written since, Burning Rangers patches its own
   code, gives a miss and the full check). */
#define NOTIDLE_SLOTS 1024
#define NOTIDLE_OPS 16
static struct { u32 pc; int n; u32 addr[NOTIDLE_OPS]; u16 op[NOTIDLE_OPS]; } notidle[NOTIDLE_SLOTS];
static int walk_on = 0, walk_dyn = 0, walk_n = 0;   /* opcodes read by the first turn of IdleLoop */
static u32 walk_addr[NOTIDLE_OPS];
static u16 walk_op[NOTIDLE_OPS];

static int NotIdleWram(u32 a)
{
   const u32 p = a & 0x07FFFFFF;
   return (a >> 29) <= 1 && (p >= 0x06000000 || (p >= 0x00200000 && p < 0x00300000));
}

/* a word of work RAM as MappedMemoryReadWord gives it (HighWramMemoryReadWord, LowWramMemoryReadWord) */
static u16 NotIdleWord(u32 a)
{
   return T2ReadWord(((a & 0x07FFFFFF) >= 0x06000000) ? HighWram : LowWram, a & 0xFFFFF);
}

/* an opcode of the turn, noted while the first turn runs */
static u32 IdleOp(u32 a)
{
   u32 c = 0;
   const u32 op = MappedMemoryReadWord(a, &c);
   if (walk_on)
   {
      if (walk_n < NOTIDLE_OPS)
      {
         walk_addr[walk_n] = a;
         walk_op[walk_n] = (u16)op;
      }
      walk_n++;
   }
   return op;
}

static void NotIdleAdd(u32 pc)
{
   const unsigned s = (pc >> 1) & (NOTIDLE_SLOTS - 1);
   u32 op0, op1;
   int i, have1 = 0;
   if (walk_dyn || walk_n < 1 || walk_n >= NOTIDLE_OPS || walk_addr[0] != pc)
      return;
   for (i = 0; i < walk_n; i++)
   {
      if (!NotIdleWram(walk_addr[i]))
         return;
      if (walk_addr[i] == pc + 2)
         have1 = 1;
   }
   if (!have1)
   {
      /* DelayLoop reads the next opcode too */
      u32 c = 0;
      if (!NotIdleWram(pc + 2))
         return;
      walk_addr[walk_n] = pc + 2;
      walk_op[walk_n] = (u16)MappedMemoryReadWord(pc + 2, &c);
      walk_n++;
   }
   op0 = walk_op[0];
   op1 = 0;
   for (i = 0; i < walk_n; i++)
      if (walk_addr[i] == pc + 2)
         op1 = walk_op[i];
   if (((op0 & 0xF0FF) == 0x4010 && op1 == 0x8BFD) || ((op0 & 0xF000) == 0x3000 && op1 == 0x8FFD))
      return;   /* a pattern of DelayLoop: its answer depends on the registers */
   notidle[s].pc = pc;
   notidle[s].n = walk_n;
   for (i = 0; i < walk_n; i++)
   {
      notidle[s].addr[i] = walk_addr[i];
      notidle[s].op[i] = walk_op[i];
   }
}

static int NotIdleHit(u32 pc)
{
   const unsigned s = (pc >> 1) & (NOTIDLE_SLOTS - 1);
   int i;
   if (notidle[s].n == 0 || notidle[s].pc != pc)
      return 0;
   for (i = 0; i < notidle[s].n; i++)
      if (NotIdleWord(notidle[s].addr[i]) != notidle[s].op[i])
      {
         notidle[s].n = 0;
         return 0;
      }
   return 1;
}

/* [yabause] the counter of a skipped slice advances by the turns that would have run */
static void IdleCount(int cpu, u32 *R, int budget)
{
   int turns;
   if (idle_cache[cpu].k < 0)
      return;
   turns = budget / idle_cache[cpu].tc;
   if (turns < 1)
      turns = 1;
   R[idle_cache[cpu].k] += idle_cache[cpu].d * (u32)turns;
   idle_cache[cpu].r[idle_cache[cpu].k] = R[idle_cache[cpu].k];
}

static u32 IdleReadRaw(int size, u32 a)
{
   u32 c = 0;
   if (size == 0)
      return (u32)(s32)(s8)MappedMemoryReadByte(a, &c);
   if (size == 1)
      return (u32)(s32)(s16)MappedMemoryReadWord(a & ~1u, &c);
   return MappedMemoryReadLong(a & ~3u, &c);
}

static int IdleRead(int size, u32 a, u32 *v)
{
   if (!IdleReadable(a))
   {
      if (walk_on) walk_dyn = 1;   /* [yabause] the address comes from the registers */
      return 0;
   }
   *v = IdleReadRaw(size, a);
   if (idle_rec_n < IDLE_MAX_READS)
   {
      idle_rec_addr[idle_rec_n] = a;
      idle_rec_size[idle_rec_n] = size;
      idle_rec_val[idle_rec_n] = *v;
   }
   idle_rec_n++;
   return 1;
}

/* [yabause] delay slot of a branch of the turn: NOP, or ADD #imm,Rn when the branch closes the turn
   (an iteration counter, checked by IdleLoop) */
static int IdleDelaySlot(u32 pc, u32 *R, int closing)
{
   u32 ds = IdleOp(pc + 2);
   if (ds == 0x0009)
      return 1;
   if (closing && (ds >> 12) == 0x7)
   {
      idle_add_reg = (int)((ds >> 8) & 15);
      R[idle_add_reg] += (u32)(s32)(s8)(ds & 0xFF);
      return 1;
   }
   /* [yabause] a register operation in the delay slot (Crusader - No Remorse: AND #0x7F,R0 after its FTCSR
      poll); nothing is written to memory, the turn comparison of IdleLoop covers the registers */
   {
      const int rn = (int)((ds >> 8) & 15), rm = (int)((ds >> 4) & 15);
      switch (ds >> 12)
      {
      case 0x6:
         switch (ds & 0xF)
         {
         case 0x3: R[rn] = R[rm]; return 1;
         case 0xC: R[rn] = R[rm] & 0xFF; return 1;
         case 0xD: R[rn] = R[rm] & 0xFFFF; return 1;
         case 0xE: R[rn] = (u32)(s32)(s8)R[rm]; return 1;
         case 0xF: R[rn] = (u32)(s32)(s16)R[rm]; return 1;
         default: break;
         }
         break;
      case 0xC:
         if (rn == 0x9) { R[0] &= ds & 0xFF; return 1; }
         if (rn == 0xA) { R[0] ^= ds & 0xFF; return 1; }
         if (rn == 0xB) { R[0] |= ds & 0xFF; return 1; }
         break;
      case 0xE:
         R[rn] = (u32)(s32)(s8)(ds & 0xFF);
         return 1;
      default:
         break;
      }
   }
   return 0;
}

/* one turn from pc0; 1 if it ends branching back to pc0. [yabause] It may branch inside the turn
   (12 opcodes at most). */
static int IdleTurn(u32 pc0, u32 *R, u32 *sr, u32 gbr)
{
   u32 pc = pc0;
   int n;
   for (n = 0; n < 12; n++, pc += 2)
   {
      u32 c = 0;
      u32 op = IdleOp(pc);
      int rn = (op >> 8) & 15, rm = (op >> 4) & 15;
      u32 t = *sr & 1;
      switch (op >> 12)
      {
      case 0x0:
         if (op == 0x0009) continue;
         if ((op & 0xF) >= 0xC && (op & 0xF) <= 0xE)
         {
            if (!IdleRead(op & 3, R[0] + R[rm], &R[rn])) return 0;
            continue;
         }
         return 0;
      case 0x2:
         if ((op & 0xF) == 8) t = (R[rn] & R[rm]) == 0;
         else if ((op & 0xF) == 9) R[rn] &= R[rm];
         else if ((op & 0xF) == 0xA) R[rn] ^= R[rm];   /* [yabause] XOR, OR (Crusader: the FRT wait builds FRC with OR) */
         else if ((op & 0xF) == 0xB) R[rn] |= R[rm];
         else return 0;
         break;
      case 0x3:
         switch (op & 0xF)
         {
         case 0: t = R[rn] == R[rm]; break;
         case 2: t = R[rn] >= R[rm]; break;
         case 3: t = (s32)R[rn] >= (s32)R[rm]; break;
         case 6: t = R[rn] > R[rm]; break;
         case 7: t = (s32)R[rn] > (s32)R[rm]; break;
         case 8: R[rn] -= R[rm]; continue;   /* [yabause] SUB, ADD (Crusader: elapsed FRT ticks) */
         case 0xC: R[rn] += R[rm]; continue;
         default: return 0;
         }
         break;
      case 0x4:
         if ((op & 0xFF) == 0x11) t = (s32)R[rn] >= 0;
         else if ((op & 0xFF) == 0x15) t = (s32)R[rn] > 0;
         else if ((op & 0xFF) == 0x00) { t = R[rn] >> 31; R[rn] <<= 1; }   /* [yabause] SHLL, SHLR */
         else if ((op & 0xFF) == 0x01) { t = R[rn] & 1; R[rn] >>= 1; }
         else if ((op & 0xFF) == 0x08) { R[rn] <<= 2; continue; }    /* [yabause] SHLL2/8/16, SHLR2/8/16 */
         else if ((op & 0xFF) == 0x18) { R[rn] <<= 8; continue; }
         else if ((op & 0xFF) == 0x28) { R[rn] <<= 16; continue; }
         else if ((op & 0xFF) == 0x09) { R[rn] >>= 2; continue; }
         else if ((op & 0xFF) == 0x19) { R[rn] >>= 8; continue; }
         else if ((op & 0xFF) == 0x29) { R[rn] >>= 16; continue; }
         else return 0;
         break;
      case 0x5:
         if (!IdleRead(2, R[rm] + (op & 0xF) * 4, &R[rn])) return 0;
         continue;
      case 0x6:
         switch (op & 0xF)
         {
         case 0: case 1: case 2:
            if (!IdleRead(op & 3, R[rm], &R[rn])) return 0;
            break;
         case 3: R[rn] = R[rm]; break;
         case 0xC: R[rn] = R[rm] & 0xFF; break;
         case 0xD: R[rn] = R[rm] & 0xFFFF; break;
         case 0xE: R[rn] = (u32)(s32)(s8)R[rm]; break;
         case 0xF: R[rn] = (u32)(s32)(s16)R[rm]; break;
         default: return 0;
         }
         continue;
      case 0x8:
         switch (rn)
         {
         case 0x4:
            if (!IdleRead(0, R[rm] + (op & 0xF), &R[0])) return 0;
            continue;
         case 0x5:
            if (!IdleRead(1, R[rm] + (op & 0xF) * 2, &R[0])) return 0;
            continue;
         case 0x8:
            t = R[0] == (u32)(s32)(s8)(op & 0xFF);
            break;
         case 0x9: case 0xB: case 0xD: case 0xF:
         {
            u32 target = pc + 4 + ((u32)(s32)(s8)(op & 0xFF) << 1);
            int taken = (rn == 0x9 || rn == 0xD) ? (t != 0) : (t == 0);
            if (walk_on) walk_dyn = 1;   /* [yabause] the turn goes on by T: it depends on the registers */
            if (rn == 0xD || rn == 0xF)
            {
               if (!taken || !IdleDelaySlot(pc, R, target == pc0))
                  return 0;
               n++;
            }
            else if (!taken)
               continue;   /* [yabause] BT/BF not taken: the turn goes on after it */
            if (target == pc0)
            {
               idle_turn_ops = n + 2;
               return 1;
            }
            pc = target - 2;   /* [yabause] branch inside the turn (Panzer Dragoon: BF forward, BRA back) */
            continue;
         }
         default:
            return 0;
         }
         break;
      case 0xA:
      {
         /* [yabause] BRA: closes the turn or jumps inside it */
         u32 target = pc + 4 + (u32)((s32)(op << 20) >> 19);
         if (!IdleDelaySlot(pc, R, target == pc0))
            return 0;
         n++;
         if (target == pc0)
         {
            idle_turn_ops = n + 2;
            return 1;
         }
         pc = target - 2;
         continue;
      }
      case 0xC:
         switch (rn)
         {
         case 0x4: if (!IdleRead(0, gbr + (op & 0xFF), &R[0])) return 0; continue;
         case 0x5: if (!IdleRead(1, gbr + (op & 0xFF) * 2, &R[0])) return 0; continue;
         case 0x6: if (!IdleRead(2, gbr + (op & 0xFF) * 4, &R[0])) return 0; continue;
         case 0x7: R[0] = (pc & ~3u) + 4 + (op & 0xFF) * 4; continue;   /* [yabause] MOVA @(disp,PC),R0 */
         case 0x8: t = (R[0] & (op & 0xFF)) == 0; break;
         case 0x9: R[0] &= op & 0xFF; continue;
         case 0xA: R[0] ^= op & 0xFF; continue;   /* [yabause] XOR, OR #imm,R0 */
         case 0xB: R[0] |= op & 0xFF; continue;
         default: return 0;
         }
         break;
      case 0x9:
         /* [yabause] MOV.W @(disp,PC),Rn: a constant of the code (Panzer Dragoon: the address polled) */
         R[rn] = (u32)(s32)(s16)MappedMemoryReadWord(pc + 4 + (op & 0xFF) * 2, &c);
         continue;
      case 0xD:
         /* [yabause] MOV.L @(disp,PC),Rn */
         R[rn] = MappedMemoryReadLong((pc & ~3u) + 4 + (op & 0xFF) * 4, &c);
         continue;
      case 0xE:
         R[rn] = (u32)(s32)(s8)(op & 0xFF);
         continue;
      default:
         return 0;
      }
      *sr = (*sr & ~1u) | t;
   }
   return 0;
}

static int IdleLoop(SH2_struct *context, struct sh2drc_regs *r, int budget)
{
   u32 R1[16], R2[16], R3[16], sr1, sr2, sr3, d = 0, save;
   u32 rec_addr[IDLE_MAX_READS], rec_val[IDLE_MAX_READS];
   u32 pc = r->pc;
   const int cpu = context->isslave ? 1 : 0;
   int i, k, n2, turns;
#if defined(YGL_REAL_GL)
   { static int on = -1; if (on < 0) on = getenv("SH2_NOIDLE") == NULL; if (!on) return 0; }
#endif
   if (!g_sh2_idle_skip)
      return 0;
   if (TopLevel(context) > (int)((r->sr >> 4) & 0xF))
      return 0;
   /* still in the loop found idle in the previous slice: same registers, same memory values */
   if (idle_cache[cpu].valid && idle_cache[cpu].pc == pc && ((idle_cache[cpu].sr ^ r->sr) & 1) == 0 &&
       memcmp(idle_cache[cpu].r, r->r, sizeof(R1)) == 0)
   {
      for (i = 0; i < idle_cache[cpu].n; i++)
         if (IdleReadRaw(idle_cache[cpu].size[i], idle_cache[cpu].addr[i]) != idle_cache[cpu].val[i])
            break;
      if (i == idle_cache[cpu].n)
      {
         IdleCount(cpu, r->r, budget);
         return 1;
      }
   }
   idle_cache[cpu].valid = 0;
   if ((pc >> 29) > 1 || ((pc & 0x07FFFFFF) < 0x06000000 &&
       ((pc & 0x07FFFFFF) < 0x00200000 || (pc & 0x07FFFFFF) >= 0x00300000)))
      return 0;   /* code in work RAM only */
   memcpy(R1, r->r, sizeof(R1));
   sr1 = r->sr;
   idle_add_reg = -1;
   walk_on = 1;
   walk_dyn = 0;
   walk_n = 0;
   if (!IdleTurn(pc, R1, &sr1, r->gbr))
   {
      walk_on = 0;
      NotIdleAdd(pc);
      return 0;
   }
   walk_on = 0;
   memcpy(R2, R1, sizeof(R2));
   sr2 = sr1;
   idle_rec_n = 0;
   if (!IdleTurn(pc, R2, &sr2, r->gbr))
      return 0;
   k = idle_add_reg;
   if (k >= 0)
   {
      /* [yabause] counter in the delay slot (Nights: the slave counts its turns while it waits). It
         must not take part in the loop: a turn with another counter value has to give the same
         registers, T and reads. Then the registers are compared without it. */
      d = R2[k] - R1[k];
      if (d != R1[k] - r->r[k] || idle_rec_n > IDLE_MAX_READS)
         return 0;
      n2 = idle_rec_n;
      for (i = 0; i < n2; i++)
      {
         rec_addr[i] = idle_rec_addr[i];
         rec_val[i] = idle_rec_val[i];
      }
      {
         /* [yabause] The counter must not decide the loop: every turn is repeated with counter
            values that a test against zero, a small constant or a limit tells apart, and must
            behave the same (T, reads, other registers). Night Warriors waits in a countdown
            (TST R4,R4 / BF/S / ADD #-1,R4 at 060E4390): with one test value it passed as idle,
            the skip ran the counter past zero and the master never left the loop. */
         static const u32 tv[5] = { 0x55AA55AAu, 0u, 1u, 0xFFFFFFFFu, 0x80000000u };
         int v;
         for (v = 0; v < 5; v++)
         {
            const u32 in = (v == 0) ? (R1[k] ^ tv[0]) : tv[v];
            memcpy(R3, R1, sizeof(R3));
            R3[k] = in;
            sr3 = sr1;
            idle_rec_n = 0;
            if (!IdleTurn(pc, R3, &sr3, r->gbr) || idle_rec_n != n2 || ((sr3 ^ sr2) & 1) ||
                R3[k] != in + d)
               return 0;
            for (i = 0; i < n2; i++)
               if (idle_rec_addr[i] != rec_addr[i] || idle_rec_val[i] != rec_val[i])
                  return 0;
            R3[k] = R2[k];
            if (memcmp(R2, R3, sizeof(R2)) != 0)
               return 0;
         }
      }
      save = R1[k];
      R1[k] = R2[k];
      i = memcmp(R1, R2, sizeof(R1));
      R1[k] = save;
      if (i != 0 || ((sr1 ^ sr2) & 1))
         return 0;
      turns = budget / (idle_turn_ops + 1);
      if (turns < 1)
         turns = 1;
      R1[k] = r->r[k] + d * (u32)turns;
   }
   else if (memcmp(R1, R2, sizeof(R1)) != 0 || ((sr1 ^ sr2) & 1))
      return 0;
   memcpy(r->r, R1, sizeof(R1));
   r->sr = sr1;
   if (idle_rec_n <= IDLE_MAX_READS)
   {
      idle_cache[cpu].valid = 1;
      idle_cache[cpu].k = k;
      idle_cache[cpu].d = d;
      idle_cache[cpu].tc = idle_turn_ops + 1;
      idle_cache[cpu].pc = pc;
      idle_cache[cpu].sr = sr1;
      memcpy(idle_cache[cpu].r, R1, sizeof(R1));
      idle_cache[cpu].n = idle_rec_n;
      for (i = 0; i < idle_rec_n; i++)
      {
         idle_cache[cpu].addr[i] = idle_rec_addr[i];
         idle_cache[cpu].size[i] = idle_rec_size[i];
         idle_cache[cpu].val[i] = idle_rec_val[i];
      }
   }
   return 1;
}

#if YAB_DIAG_ENABLED   /* yab_prof.h: diagnostics with their counting, off with the [PERF] meter */
/* [yabause] Diagnostics of the idle-loop detector: when most of the slices that are not skipped start
   at a few addresses, the CPU is probably in a wait loop that IdleLoop does not recognise (it may span
   a subroutine: Panzer Dragoon's master). Such a loop is written once to the log (YuiMsg) with its
   addresses, PR and the first opcodes at the most frequent one, so that new cases show up in the log.
   The start addresses of a window of IDLE_DIAG_WINDOW slices are counted with IDLE_DIAG_SLOTS
   frequent-item counters (Misra-Gries: lower bounds); a window is reported when the counters hold at
   least a third of it and the first one at least an eighth. */
#define IDLE_DIAG_WINDOW 4096
#define IDLE_DIAG_SLOTS 8
#define IDLE_DIAG_MAX 32
static struct { u32 pc[IDLE_DIAG_SLOTS]; int cnt[IDLE_DIAG_SLOTS], n; } idle_diag[2];
static u32 idle_diag_seen[IDLE_DIAG_MAX];
static int idle_diag_nseen;

static void IdleDiagReset(void)
{
   memset(idle_diag, 0, sizeof(idle_diag));
   idle_diag_nseen = 0;
}

static void IdleDiagReport(SH2_struct *context, int cpu)
{
   u32 pc[4] = { 0, 0, 0, 0 }, w[12], c = 0;
   int cnt[4] = { 0, 0, 0, 0 }, sum = 0, i, j, k;
   for (i = 0; i < IDLE_DIAG_SLOTS; i++)
   {
      int v = idle_diag[cpu].cnt[i];
      sum += v;
      for (j = 0; j < 4; j++)
         if (v > cnt[j])
         {
            for (k = 3; k > j; k--)
            {
               cnt[k] = cnt[k - 1];
               pc[k] = pc[k - 1];
            }
            cnt[j] = v;
            pc[j] = idle_diag[cpu].pc[i];
            break;
         }
   }
   if (sum < IDLE_DIAG_WINDOW / 3 || cnt[0] < IDLE_DIAG_WINDOW / 8)
      return;
   if ((pc[0] & 0x1FFFFFFF) < 0x00100000)
      return;   /* [yabause] BIOS loops (boot): known, they would fill the log */
   for (i = 0; i < idle_diag_nseen; i++)
      if (idle_diag_seen[i] == pc[0])
         return;
   idle_diag_seen[idle_diag_nseen++] = pc[0];
   for (i = 0; i < 12; i++)
      w[i] = MappedMemoryReadWord(pc[0] + i * 2, &c);
   YuiMsg("[SH2DRC] %s: wait loop not skipped? pc %08X(%d) %08X(%d) %08X(%d) %08X(%d) of %d slices, "
          "pr=%08X, at %08X: %04X %04X %04X %04X %04X %04X %04X %04X %04X %04X %04X %04X\n",
          cpu ? "slave" : "master", pc[0], cnt[0], pc[1], cnt[1], pc[2], cnt[2], pc[3], cnt[3],
          IDLE_DIAG_WINDOW, context->regs.PR, pc[0],
          w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7], w[8], w[9], w[10], w[11]);
}

static void IdleDiag(SH2_struct *context, int cpu, u32 pc)
{
   int i, free_slot = -1;
   if (idle_diag_nseen >= IDLE_DIAG_MAX)
      return;
   for (i = 0; i < IDLE_DIAG_SLOTS; i++)
   {
      if (idle_diag[cpu].cnt[i] > 0 && idle_diag[cpu].pc[i] == pc)
         break;
      if (idle_diag[cpu].cnt[i] == 0 && free_slot < 0)
         free_slot = i;
   }
   if (i < IDLE_DIAG_SLOTS)
      idle_diag[cpu].cnt[i]++;
   else if (free_slot >= 0)
   {
      idle_diag[cpu].pc[free_slot] = pc;
      idle_diag[cpu].cnt[free_slot] = 1;
   }
   else
      for (i = 0; i < IDLE_DIAG_SLOTS; i++)
         idle_diag[cpu].cnt[i]--;
   if (++idle_diag[cpu].n < IDLE_DIAG_WINDOW)
      return;
   IdleDiagReport(context, cpu);
   memset(&idle_diag[cpu], 0, sizeof(idle_diag[cpu]));
}
#endif /* YAB_DIAG_ENABLED */

/* [yabause] A delay loop "DT Rn; BF $" (Daytona USA, Panzer Dragoon, the BIOS) changes nothing but Rn
   and spends 4 cycles per turn (DT 1, BF taken 3). The turns that fit in the slice are done here at
   once: Rn goes down by them and the cycles are charged; the last turn, which leaves the loop, is
   left to the recompiler. Returns the cycles charged (0: not such a loop). */
/* [yabause] Also "CMP/xx Rm,Rn; BF/S $; ADD #1,Rn" (Virtua Racing, both CPUs): Rn counts up until the
   compare is true, 4 cycles per turn (CMP 1, BF/S taken 2, ADD 1). The turns that stay in the loop and fit
   in the slice are done at once (Rn goes up by them, T stays false); the turn that leaves is left to the
   recompiler. */
static s32 DelayLoop(SH2_struct *context, struct sh2drc_regs *r, s32 budget)
{
   u32 c = 0, op, op2, n, m, k, left;
   const u32 *R = r->r;
   if (!g_sh2_idle_skip || budget < 8)
      return 0;
   op = MappedMemoryReadWord(r->pc, &c);
   op2 = MappedMemoryReadWord(r->pc + 2, &c);
   n = (op >> 8) & 15;
   m = (op >> 4) & 15;
   if ((op & 0xF0FF) == 0x4010 && op2 == 0x8BFD)
   {
      left = R[n] - 1;   /* DT: turns before the one that leaves (Rn = 0: 2^32 - 1) */
   }
   else if ((op & 0xF000) == 0x3000 && op2 == 0x8FFD && n != m &&
            MappedMemoryReadWord(r->pc + 4, &c) == (0x7001u | (n << 8)))
   {
      /* turns that stay in the loop (the compare is false): Rn = R[n] .. last value below the bound */
      switch (op & 0xF)
      {
      case 0x6:   /* CMP/HI: stays while Rn <= Rm (unsigned) */
         if (R[n] > R[m]) return 0;
         left = R[m] - R[n] + 1;
         break;
      case 0x2:   /* CMP/HS: stays while Rn < Rm (unsigned) */
         if (R[n] >= R[m]) return 0;
         left = R[m] - R[n];
         break;
      case 0x7:   /* CMP/GT: stays while Rn <= Rm (signed) */
         if ((s32)R[n] > (s32)R[m]) return 0;
         left = R[m] - R[n] + 1;
         break;
      case 0x3:   /* CMP/GE: stays while Rn < Rm (signed) */
         if ((s32)R[n] >= (s32)R[m]) return 0;
         left = R[m] - R[n];
         break;
      default:
         return 0;
      }
      if (left == 0)
         left = 0xFFFFFFFFu;   /* the bound is the largest value: Rn never gets above it */
   }
   else
      return 0;
   if (TopLevel(context) > (int)((r->sr >> 4) & 0xF))
      return 0;   /* an interrupt is taken inside the loop */
   if (left == 0)
      return 0;
   k = (u32)budget / 4;
   if (k > left)
      k = left;
   if ((op & 0xF000) == 0x4000)
      r->r[n] -= k;
   else
      r->r[n] += k;
   r->sr &= ~1u;   /* T: DT found a nonzero result / the compare was false */
   return (s32)(k * 4);
}

/* IdleLoop; a slice that is not skipped goes to the diagnostics */
static int IdleLoopDiag(SH2_struct *context, struct sh2drc_regs *r, int budget, int cpu)
{
   if (IdleLoop(context, r, budget))
      return 1;
#if YAB_DIAG_ENABLED
   if (g_sh2_idle_skip)
      IdleDiag(context, cpu, r->pc);
#else
   (void)context; (void)cpu;
#endif
   return 0;
}

static void FASTCALL SH2DrcExec(SH2_struct *context, u32 cycles)
{
   const int cpu = context->isslave ? 1 : 0;
   s32 budget = (s32)cycles - (s32)context->pre_cycle;
   s32 done = 0;
   struct sh2drc_regs r;
   int idle_hit;
   YPROF_DECL(prof_t)

   if (budget <= 0)
   {
      /* still paying back the overshoot of the previous slice */
      context->pre_cycle = (u32)(-budget);
      return;
   }
   YPROF_INC(YP_SLICE + cpu);
   if (!drc_maps_ready)
      SetupMaps();
   if (!drc_maps_ready)
   {
      SH2InterpreterExec(context, cycles);
      return;
   }
   if (drc_flush_pending || drc_bios_patch != yabsys.extend_backup)
   {
      /* outside translated code here: safe to flush (UpdateBiosCopy does) */
      drc_flush_pending = 0;
      UpdateBiosCopy();
   }

   if (idle_cache[cpu].valid && g_sh2_idle_skip && idle_cache[cpu].pc == context->regs.PC &&
       ((idle_cache[cpu].sr ^ context->regs.SR.all) & 1) == 0 &&
       TopLevel(context) <= (int)((context->regs.SR.all >> 4) & 0xF) &&
       memcmp(idle_cache[cpu].r, context->regs.R, sizeof(idle_cache[cpu].r)) == 0)
   {
      /* [yabause] still idle in the loop of the previous slice: skip without entering the recompiler */
      int i;
      for (i = 0; i < idle_cache[cpu].n; i++)
         if (IdleReadRaw(idle_cache[cpu].size[i], idle_cache[cpu].addr[i]) != idle_cache[cpu].val[i])
            break;
      if (i == idle_cache[cpu].n)
      {
         YPERF_COUNT(cpu ? YPERF_C_IDLES : YPERF_C_IDLEM, 1);
         YPROF_INC(YP_SKIPC + cpu);
#if defined(YGL_REAL_GL)
         idle_stat[cpu][0]++;
         idle_stat[cpu][1]++;
#endif
         IdleCount(cpu, context->regs.R, budget);
         context->cycles += budget;
         context->pre_cycle = 0;
         return;
      }
   }
   UpdatePending(context);
   RegsIn(context, &r);
#ifdef SH2DRC_DEBUG
   {
      static const char *tr = (const char *)-1;
      if (tr == (const char *)-1) tr = getenv("SH2DRC_TRACE");
      if (tr && yabsys.frame_count >= (u32)atoi(tr) && yabsys.frame_count < (u32)atoi(tr) + 3)
         fprintf(stderr, "[SH2DRC] f%u l%u %c pc=%08X pr=%08X sr=%03X r0=%08X r1=%08X\n", yabsys.frame_count, yabsys.LineCount,
                 cpu ? 'S' : 'M', r.pc, r.pr, r.sr, r.r[0], r.r[1]);
   }
#endif
   YPROF_T0(prof_t);
   if (g_sh2_idle_skip && NotIdleHit(r.pc))
   {
      /* [yabause] no idle or delay loop can start here (NotIdleHit): as when both detectors said no */
      if (TopLevel(context) <= (int)((r.sr >> 4) & 0xF))   /* IdleLoop stops before this with an interrupt to take */
         idle_cache[cpu].valid = 0;
      done = 0;
      idle_hit = 0;
#if YAB_DIAG_ENABLED
      IdleDiag(context, cpu, r.pc);
#endif
   }
   else
   {
      done = DelayLoop(context, &r, budget);
      idle_hit = (done == 0 && IdleLoopDiag(context, &r, budget, cpu));
   }
   YPROF_T1(YP_T_DET + cpu, prof_t);
   if (done != 0)
      YPROF_INC(YP_SKIPD + cpu);
   if (idle_hit)
   {
      YPROF_INC(YP_SKIPI + cpu);
      done = budget;   /* [yabause] idle loop: the rest of the slice changes nothing */
      YPERF_COUNT(cpu ? YPERF_C_IDLES : YPERF_C_IDLEM, 1);
#if defined(YGL_REAL_GL)
      idle_stat[cpu][0]++;
#endif
   }
   else
   while (done < budget)
   {
      int undef = 0;
      drc_wait_cycles = 0;
#ifdef SH2DRC_DEBUG
      {
         static int scale = -1;
         if (scale < 0) scale = getenv("SH2DRC_SCALE") ? atoi(getenv("SH2DRC_SCALE")) : 1;
         if (scale < 1) scale = 1;
         done += scale * sh2drc_exec(cpu, &r, (budget - done + scale - 1) / scale, &undef);
      }
#elif YAB_PERF_DEEP
      {
         /* [yabause] yab_prof.h: time and start PC of each entry into translated code */
         const unsigned int pc0 = r.pc, t0 = yab_prof_tick();
         const s32 n = sh2drc_exec(cpu, &r, budget - done, &undef);
         const unsigned int dt = yab_prof_tick() - t0;
         done += n;
         yab_prof_c[YP_T_DRC + cpu] += dt;
         yab_prof_c[YP_DRC + cpu]++;
         yab_prof_c[YP_DRCCYC + cpu] += (unsigned int)n;
         yab_prof_slice(cpu, pc0, dt);
      }
#else
      done += sh2drc_exec(cpu, &r, budget - done, &undef);
#endif
      done += (s32)drc_wait_cycles;
      if (!undef)
         break;
      YPROF_INC(YP_HLE + cpu);
      /* HLE hook: let the interpreter's handler run it */
#ifdef SH2DRC_DEBUG
      fprintf(stderr, "[SH2DRC] cpu %d: undefined opcode %04X at %08X (PR %08X)\n", cpu,
              MappedMemoryReadWord(r.pc, NULL), r.pc, r.pr);
#endif
      RegsOut(context, &r);
      SH2InterpreterUndecoded(context);
      if (drc_bios_patch != yabsys.extend_backup)
         UpdateBiosCopy();
      RegsIn(context, &r);
   }
   RegsOut(context, &r);

   context->cycles += done;
#if defined(YGL_REAL_GL)
   idle_stat[cpu][1]++;
   if (((idle_stat[0][1] + idle_stat[1][1]) % 2000000) == 0 && getenv("SH2_PROF"))
      fprintf(stderr, "[sh2idle] skipped/slices master %lu/%lu slave %lu/%lu\n", idle_stat[0][0], idle_stat[0][1], idle_stat[1][0], idle_stat[1][1]);
#endif
   context->pre_cycle = (done > budget) ? (u32)(done - budget) : 0;
}

static void SH2DrcOnFrame(SH2_struct *context)
{
   (void)context;
}

static void SH2DrcAddCycle(SH2_struct *context, u32 value)
{
   /* extra cycles (wait states) are paid at the start of the next slice */
   context->pre_cycle += value;
}

SH2Interface_struct SH2PicoDrc = {
   SH2CORE_PICODRC,
   "SH2 Recompiler (PicoDrive)",

   SH2DrcInit,
   SH2DrcDeInit,
   SH2DrcReset,
   SH2DrcExec,

   SH2InterpreterGetRegisters,
   SH2InterpreterGetGPR,
   SH2InterpreterGetSR,
   SH2InterpreterGetGBR,
   SH2InterpreterGetVBR,
   SH2InterpreterGetMACH,
   SH2InterpreterGetMACL,
   SH2InterpreterGetPR,
   SH2InterpreterGetPC,

   SH2InterpreterSetRegisters,
   SH2InterpreterSetGPR,
   SH2InterpreterSetSR,
   SH2InterpreterSetGBR,
   SH2InterpreterSetVBR,
   SH2InterpreterSetMACH,
   SH2InterpreterSetMACL,
   SH2InterpreterSetPR,
   SH2InterpreterSetPC,
   SH2DrcOnFrame,

   SH2DrcSendInterrupt,
   SH2DrcRemoveInterrupt,
   SH2InterpreterGetInterrupts,
   SH2DrcSetInterrupts,

   SH2DrcWriteNotify,

   SH2DrcAddCycle
};

#endif /* SH2_PICODRC */
