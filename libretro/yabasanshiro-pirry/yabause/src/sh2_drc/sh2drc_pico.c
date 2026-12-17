/*
 * sh2drc_pico.c - [yabause] Saturn side of PicoDrive's SH2 recompiler.
 *
 * Built with the PicoDrive headers (pico/pico_int.h is a small stand-in), so
 * it cannot include yabause's headers (both define u8, u32, ...). It talks
 * to yabause only through the plain C functions declared in sh2drc_glue.h.
 *
 * Memory map, per 1 MB (SH2_READ_SHIFT 20); bit 29 (cache-through) mirrors:
 *   0x000      BIOS, 512 KB mirrored       direct (patched copy, see below)
 *   0x002      LowWRAM 1 MB                direct
 *   0x060-07f  HighWRAM 1 MB, mirrored     direct
 *   0xc00      cache data array 4 KB       direct, one per CPU
 *   rest       yabause's MappedMemory*     handler
 * Writes always go through handlers. Work RAM writes reach yabause's
 * MappedMemoryWrite*, whose WRAM handlers report them back to
 * sh2drc_ram_written() so that translated code over the written bytes is
 * dropped (self-modifying code, DMA, CD transfers, cheats).
 */
#include <stdlib.h>
#include "pico/pico_int.h"
#include "compiler.h"
#include "cmn.h"
#include "sh2drc_glue.h"
#include "../yab_prof.h"   /* [yabause] deep probes (YAB_PERF_DEEP) */

#if defined(_WIN32) || defined(_XBOX)
#include <windows.h>
#else
#include <sys/mman.h>
#endif

SH2 sh2s[2];
struct Pico32x Pico32x;
static struct Pico32xMem drc_mem;
struct Pico32xMem *Pico32xMem = &drc_mem;

static sh2_memmap read8_map[2][SH2_MAP_ENTRIES];
static sh2_memmap read16_map[2][SH2_MAP_ENTRIES];
static sh2_memmap read32_map[2][SH2_MAP_ENTRIES];
static const void *write8_tab[2][SH2_MAP_ENTRIES];
static const void *write16_tab[2][SH2_MAP_ENTRIES];
static const void *write32_tab[2][SH2_MAP_ENTRIES];

/* ---- handlers --------------------------------------------------------- */

/* [yabause] yab_prof.h: every access through the handlers is counted and timed per CPU and area */
#if YAB_PERF_DEEP
#define HPROF_BEGIN  unsigned int hp_t0 = yab_prof_tick();
#define HPROF_END(w) yab_prof_io(sh2->is_slave, a, (w), yab_prof_tick() - hp_t0);
#else
#define HPROF_BEGIN
#define HPROF_END(w)
#endif

static u32 REGPARM(2) h_read8(u32 a, SH2 *sh2)
{
  HPROF_BEGIN
  u32 v = (u32)(s32)(s8)yabdrc_read8(a);
  HPROF_END(0)
  (void)sh2;
  return v;
}

static u32 REGPARM(2) h_read16(u32 a, SH2 *sh2)
{
  HPROF_BEGIN
  u32 v = (u32)(s32)(s16)yabdrc_read16(a);
  HPROF_END(0)
  (void)sh2;
  return v;
}

static u32 REGPARM(2) h_read32(u32 a, SH2 *sh2)
{
  HPROF_BEGIN
  u32 v = yabdrc_read32(a);
  HPROF_END(0)
  (void)sh2;
  return v;
}

/* the cache data array is written here (not through yabause) because the
   DRC reads it directly; the bitmap check drops translated code in it */
static void da_written(u32 a, unsigned len, SH2 *sh2)
{
  if (Pico32xMem->drcblk_da[sh2->is_slave][(a & 0xfff) >> SH2_DRCBLK_DA_SHIFT])
    sh2_drc_wcheck_da(a, len, sh2);
}

static void REGPARM(3) h_write8(u32 a, u32 d, SH2 *sh2)
{
  HPROF_BEGIN
  yabdrc_write8(a, d);
  if ((a & 0xfffff000) == 0xc0000000)
    da_written(a, 1, sh2);
  HPROF_END(1)
}

static void REGPARM(3) h_write16(u32 a, u32 d, SH2 *sh2)
{
  HPROF_BEGIN
  yabdrc_write16(a, d);
  if ((a & 0xfffff000) == 0xc0000000)
    da_written(a, 2, sh2);
  HPROF_END(1)
}

static void REGPARM(3) h_write32(u32 a, u32 d, SH2 *sh2)
{
  HPROF_BEGIN
  yabdrc_write32(a, d);
  if ((a & 0xfffff000) == 0xc0000000)
    da_written(a, 4, sh2);
  HPROF_END(1)
}

/* [yabause] Work RAM writes straight from the recompiled code, without h_write, yabdrc_write,
   MappedMemoryWrite and the area handler: the store of HighWramMemoryWrite* and
   LowWramMemoryWrite* (T2 layout, as the direct reads of map_direct), the wait cycles of
   GET_MEM_CYCLE_W (memory.c) and the check for translated code (WramWriteHook). Only the areas
   of the RAMs in memory.c: 0x00200000 and 0x06000000, 1 MB each, and their cache-through mirrors. */
extern u8 *HighWram, *LowWram;
extern u32 drc_wait_cycles;
void sh2drc_ram_written(unsigned int a, unsigned int len);
#define WRAM_PTR(a) (((a) & 0x06000000) ? HighWram : LowWram)
#define WRAM_CYC(a) (((a) & 0x06000000) ? 2u : 7u)

/* [yabause] the bitmap test of sh2drc_ram_written inline: the call (and the code check in it) only when
   one of the halfwords written holds translated code. n_ and the indices are those of sh2drc_ram_written;
   more than 2 halfwords (misaligned 32-bit) take the call. */
#define WRAM_IDX(a) (((((a) & 0x06000000) ? 0 : 0x100000) | ((a) & 0xfffff)) >> SH2_DRCBLK_RAM_SHIFT)
#define WRAM_CODE_CHECK(a, len) do { \
    const u32 n_ = ((len) + ((a) & 1u) + 1u) >> SH2_DRCBLK_RAM_SHIFT; \
    const unsigned char *b_ = &Pico32xMem->drcblk_ram[WRAM_IDX(a)]; \
    if (n_ > 2 || b_[0] || (n_ == 2 && b_[1])) \
      sh2drc_ram_written((a), (len)); \
  } while (0)
/* YAB_PERF_WWR (yab_prof.h, off): count of these writes in [PROF/M|S] wwr; a load-hit-store per write */
#if YAB_PERF_WWR
#define WWR_COUNT(sh2) YPROF_INC(YP_WWR + (sh2)->is_slave)
#else
#define WWR_COUNT(sh2) do { } while (0)
#endif

/* [yabause] The caches of the two SH2s are not coherent. The BIOS keeps its copy of the SCU interrupt mask
   at 0x06000348 (SYS_SETSCUIM/SYS_CHGSCUIM read and write it through the cached address), and the master,
   which calls them every frame, has that line in its cache. When the slave calls SYS_SETSCUIM, its write
   reaches memory but not the master's cache: the master goes on with its own mask and its next
   SYS_CHGSCUIM writes it back to the SCU. Astal's slave sets 0x0F at its start: without caches the master
   took that value from memory, VBlank-IN/OUT stayed masked and the game waited for them for ever (the HLE
   BIOS of Yabause ignores those calls from the slave for the same reason). A slave write to the cached
   address of that word is left out of memory; the cache-through address (0x26000348) still writes it. */
#define SLAVE_BIOS_IMASK_WRITE(a, sh2) ((sh2)->is_slave && (a) == 0x06000348u)

/* not static: the write helpers of compiler.c jump here directly for work RAM (YAB_DRC_WRAM_FAST) */
/* [yabause] A write that leaves the value as it was changes no code, so the check for translated code
   (WRAM_CODE_CHECK) is skipped then. Burning Rangers patches its own code (06013C80, 0601418E, 06014758,
   06014AAE...) about 325 times a frame, and 82% of those writes put back the value that is already there:
   each one removed the block holding that address and the block was translated again (Xbox 360: 140
   translations and 120 checks a frame, [PROF/DRC] trans and wchk). */
void REGPARM(3) sh2drc_w_wram8(u32 a, u32 d, SH2 *sh2)
{
  u8 *const p = &WRAM_PTR(a)[MEM_BE2(a & 0xfffff)];
  const u8 old = *p;
  *p = (u8)d;
  drc_wait_cycles += WRAM_CYC(a);
  WWR_COUNT(sh2);
  if (old != (u8)d)
    WRAM_CODE_CHECK(a, 1);
  (void)sh2;
}

void REGPARM(3) sh2drc_w_wram16(u32 a, u32 d, SH2 *sh2)
{
  u16 *const p = (u16 *)(WRAM_PTR(a) + (a & 0xfffff));
  const u16 old = *p;
  *p = (u16)d;
  drc_wait_cycles += WRAM_CYC(a);
  WWR_COUNT(sh2);
  if (old != (u16)d)
    WRAM_CODE_CHECK(a, 2);
  (void)sh2;
}

void REGPARM(3) sh2drc_w_wram32(u32 a, u32 d, SH2 *sh2)
{
  u32 *const p = (u32 *)(WRAM_PTR(a) + (a & 0xfffff));
  const u32 old = *p;
  if (SLAVE_BIOS_IMASK_WRITE(a, sh2))
  {
    drc_wait_cycles += WRAM_CYC(a);
    return;
  }
  *p = CPU_BE2(d);
  drc_wait_cycles += WRAM_CYC(a);
  WWR_COUNT(sh2);
  if (old != CPU_BE2(d))
    WRAM_CODE_CHECK(a, 4);
  (void)sh2;
}

/* ---- map setup -------------------------------------------------------- */

static uptr map_mem(void *p)  { return (uptr)p >> 1; }
static uptr map_func(void *f) { return ((uptr)f >> 1) | MAP_FLAG; }

static void map_direct(int cpu, u32 first, u32 last, void *mem, u32 mask)
{
  u32 i;
  for (i = first; i <= last; i++)
  {
    read8_map[cpu][i].addr  = read16_map[cpu][i].addr = read32_map[cpu][i].addr = map_mem(mem);
    read8_map[cpu][i].mask  = read16_map[cpu][i].mask = read32_map[cpu][i].mask = mask;
    /* cache-through mirror */
    read8_map[cpu][i | 0x200] = read8_map[cpu][i];
    read16_map[cpu][i | 0x200] = read16_map[cpu][i];
    read32_map[cpu][i | 0x200] = read32_map[cpu][i];
  }
}

void sh2drc_setup_maps(void *bios, void *low, void *high, void *da_master, void *da_slave)
{
  int cpu;
  u32 i;

  for (cpu = 0; cpu < 2; cpu++)
  {
    for (i = 0; i < SH2_MAP_ENTRIES; i++)
    {
      read8_map[cpu][i].addr  = map_func((void *)h_read8);
      read16_map[cpu][i].addr = map_func((void *)h_read16);
      read32_map[cpu][i].addr = map_func((void *)h_read32);
      read8_map[cpu][i].mask = read16_map[cpu][i].mask = read32_map[cpu][i].mask = 0;
      write8_tab[cpu][i]  = (const void *)h_write8;
      write16_tab[cpu][i] = (const void *)h_write16;
      write32_tab[cpu][i] = (const void *)h_write32;
    }
    map_direct(cpu, 0x000, 0x000, bios, 0x7ffff);
    map_direct(cpu, 0x002, 0x002, low, 0xfffff);
    map_direct(cpu, 0x060, 0x07f, high, 0xfffff);
    /* [yabause] work RAM writes (w_wram*) */
    write8_tab[cpu][0x002] = write8_tab[cpu][0x202] = write8_tab[cpu][0x060] = write8_tab[cpu][0x260] = (const void *)sh2drc_w_wram8;
    write16_tab[cpu][0x002] = write16_tab[cpu][0x202] = write16_tab[cpu][0x060] = write16_tab[cpu][0x260] = (const void *)sh2drc_w_wram16;
    write32_tab[cpu][0x002] = write32_tab[cpu][0x202] = write32_tab[cpu][0x060] = write32_tab[cpu][0x260] = (const void *)sh2drc_w_wram32;
    /* data array: only 0xc0000000-0xc0000fff, no cache-through mirror */
    read8_map[cpu][0xc00].addr = read16_map[cpu][0xc00].addr =
      read32_map[cpu][0xc00].addr = map_mem(cpu ? da_slave : da_master);
    read8_map[cpu][0xc00].mask = read16_map[cpu][0xc00].mask =
      read32_map[cpu][0xc00].mask = 0xfff;

    sh2s[cpu].read8_map = read8_map[cpu];
    sh2s[cpu].read16_map = read16_map[cpu];
    sh2s[cpu].read32_map = read32_map[cpu];
    sh2s[cpu].write8_tab = write8_tab[cpu];
    sh2s[cpu].write16_tab = write16_tab[cpu];
    sh2s[cpu].write32_tab = write32_tab[cpu];
    sh2s[cpu].p_bios = NULL;           /* 32X per-CPU BIOS: not used */
    sh2s[cpu].p_rom = bios;            /* read-only: literals are constants */
    sh2s[cpu].p_sdram = high;
    sh2s[cpu].p_da = cpu ? da_slave : da_master;
  }
}

/* ---- functions used by compiler.c ------------------------------------- */

#define SH2MAP_IDX(a) ((u32)(a) >> SH2_READ_SHIFT)

u32 REGPARM(2) p32x_sh2_read8(u32 a, SH2 *sh2)
{
  const sh2_memmap *m = (const sh2_memmap *)sh2->read8_map + SH2MAP_IDX(a);
  if (!map_flag_set(m->addr))
    return (u32)(s32)*(s8 *)((m->addr << 1) + MEM_BE2(a & m->mask));
  return h_read8(a, sh2);
}

u32 REGPARM(2) p32x_sh2_read16(u32 a, SH2 *sh2)
{
  const sh2_memmap *m = (const sh2_memmap *)sh2->read16_map + SH2MAP_IDX(a);
  if (!map_flag_set(m->addr))
    return (u32)(s32)*(s16 *)((m->addr << 1) + (a & m->mask));
  return h_read16(a, sh2);
}

u32 REGPARM(2) p32x_sh2_read32(u32 a, SH2 *sh2)
{
  const sh2_memmap *m = (const sh2_memmap *)sh2->read32_map + SH2MAP_IDX(a);
  if (!map_flag_set(m->addr))
  {
    u32 *pd = (u32 *)((m->addr << 1) + (a & m->mask));
    return CPU_BE2(*pd);
  }
  return h_read32(a, sh2);
}

void REGPARM(3) p32x_sh2_write8(u32 a, u32 d, SH2 *sh2)  { h_write8(a, d, sh2); }
void REGPARM(3) p32x_sh2_write16(u32 a, u32 d, SH2 *sh2) { h_write16(a, d, sh2); }
void REGPARM(3) p32x_sh2_write32(u32 a, u32 d, SH2 *sh2) { h_write32(a, d, sh2); }

void *p32x_sh2_get_mem_ptr(u32 a, u32 *mask, SH2 *sh2)
{
  const sh2_memmap *m = (const sh2_memmap *)sh2->read8_map + SH2MAP_IDX(a);
  if (map_flag_set(m->addr))
    return (void *)-1;
  *mask = m->mask;
  return (void *)(m->addr << 1);
}

int p32x_sh2_mem_is_rom(u32 a, SH2 *sh2)
{
  (void)sh2;
  return (a & 0xdff00000) == 0;   /* BIOS */
}

/* [yabause] poll loops (LOOP_DETECTION in compiler.c): the recompiler calls these for the reads
   of a loop it recognised as polling (wait for a flag of the other CPU, of the SCU...), with the
   value already read (d) for memory, or read here for I/O. The same address giving the same value
   POLL_SKIP_COUNT times in a row is idle polling: the cycles left of the timeslice are dropped
   (cycle count in SR bits 12+ = 0), so the SH2 returns to the scheduler at the next block and the
   time passes without running the loop. At most one timeslice of delay, as on the interpreter
   when the other CPU writes the flag. */
#define POLL_SKIP_COUNT 4
static u32 poll_last_val[2];

#if defined(YGL_REAL_GL)   /* [yabause] harness only: SH2_PROF=1 prints where the SH2s spend their slices */
#include <stdio.h>
#include <stdlib.h>
static int prof_on = -1;
static unsigned long prof_calls[2], prof_cyc[2], prof_used[2], prof_polls[2], prof_skips[2];
static u32 prof_pc[2][256];
static unsigned long prof_pcn[2][256];
static void prof_dump(void)
{
  int c, i;
  for (c = 0; c < 2; c++) {
    fprintf(stderr, "[sh2prof] cpu%d calls=%lu cyc=%lu used=%lu polls=%lu skips=%lu r8=%08X r0=%08X\n", c, prof_calls[c], prof_cyc[c], prof_used[c], prof_polls[c], prof_skips[c], sh2s[c].r[8], sh2s[c].r[0]);
    for (i = 0; i < 256; i++)
      if (prof_pcn[c][i] > prof_calls[c] / 50)
      { int k; fprintf(stderr, "[sh2prof]   cpu%d pc=%08X n=%lu:", c, prof_pc[c][i], prof_pcn[c][i]); for (k = -24; k < 8; k += 2) fprintf(stderr, " %04X", (unsigned)(p32x_sh2_read16(prof_pc[c][i] + k, &sh2s[c]) & 0xffff)); fprintf(stderr, "\n"); }
  }
}
static void prof_slice(int c, u32 pc, int cyc, int used)
{
  int i, h;
  if (prof_on < 0) prof_on = getenv("SH2_PROF") != NULL;
  if (!prof_on) return;
  prof_calls[c]++; prof_cyc[c] += cyc; prof_used[c] += used;
  if (((prof_calls[0] + prof_calls[1]) % 4000000) == 0) prof_dump();
  h = (pc >> 1) & 255;
  for (i = 0; i < 256; i++, h = (h + 1) & 255)
    if (prof_pcn[c][h] == 0 || prof_pc[c][h] == pc) { prof_pc[c][h] = pc; prof_pcn[c][h]++; break; }
}
#define PROF_POLL(c, skip) do { if (prof_on > 0) { prof_polls[c]++; if (skip) prof_skips[c]++; } } while (0)
#else
#define PROF_POLL(c, skip) do { } while (0)
#endif
static void poll_check(SH2 *sh2, u32 a, u32 d)
{
  const int idx = sh2->is_slave ? 1 : 0;
  DRC_DECLARE_SR;   /* after the declarations: empty with MSVC (C89) */
  DRC_SAVE_SR(sh2);
  YPROF_INC(YP_POLL + idx);
  if (sh2->poll_addr == a && poll_last_val[idx] == d) {
    if (++sh2->poll_cnt >= POLL_SKIP_COUNT) {
      PROF_POLL(idx, (s32)sh2->sr >> 12 > 0);
      if ((s32)sh2->sr >> 12 > 0) {
        sh2->sr &= 0x0fff;
        YPROF_INC(YP_POLLSK + idx);
      }
      sh2->poll_cnt = 0;
    }
  } else {
    sh2->poll_addr = a;
    poll_last_val[idx] = d;
    sh2->poll_cnt = 0;
  }
  DRC_RESTORE_SR(sh2);
}

u32 REGPARM(3) p32x_sh2_poll_memory8(u32 a, u32 d, SH2 *sh2)  { (void)d; d = p32x_sh2_read8(a, sh2);  poll_check(sh2, a, d); return d; }
u32 REGPARM(3) p32x_sh2_poll_memory16(u32 a, u32 d, SH2 *sh2) { (void)d; d = p32x_sh2_read16(a, sh2); poll_check(sh2, a, d); return d; }
u32 REGPARM(3) p32x_sh2_poll_memory32(u32 a, u32 d, SH2 *sh2) { (void)d; d = p32x_sh2_read32(a, sh2); poll_check(sh2, a, d); return d; }

/* ---- HLE hooks of the BIOS ---------------------------------------------
 * Like FetchBios() in sh2int.c: with yabause's extended backup RAM, the
 * instruction at 0x7d600 (BUP_Init) and, once it ran, those at 0x380-0x3a8
 * (the backup functions) are fetched as 0x0000, an undefined opcode that
 * sends the recompiler to the interpreter's handler. Only instruction
 * fetches see it; data reads get the real BIOS. mode = yabsys.extend_backup. */
static int hle_mode = 0;

void sh2drc_set_hle_mode(int mode)
{
  hle_mode = mode;
}

int sh2drc_is_hle_pc(u32 pc)
{
  if (hle_mode == 0)
    return 0;
  if (pc == 0x7d600)
    return 1;
  return hle_mode == 2 && pc >= 0x380 && pc <= 0x3a8;
}

/* ---- work RAM writes from anywhere (memory.c, SH2WriteNotify) ---------- */

#define RAM_IDX(a) (((((a) & 0x06000000) ? 0 : 0x100000) | ((a) & 0xfffff)) >> SH2_DRCBLK_RAM_SHIFT)

void sh2drc_ram_written(unsigned int a, unsigned int len)
{
  u32 i, n;
  if (len == 0)
    return;
  n = (len + (a & 1) + 1) >> SH2_DRCBLK_RAM_SHIFT;
  if (n > (1u << (20 - SH2_DRCBLK_RAM_SHIFT)))
    n = 1u << (20 - SH2_DRCBLK_RAM_SHIFT);
  for (i = 0; i < n; i++)
  {
    if (Pico32xMem->drcblk_ram[RAM_IDX(a + (i << SH2_DRCBLK_RAM_SHIFT))])
    {
      sh2_drc_wcheck_ram(a, len, &sh2s[0]);
      return;
    }
  }
}


/* ---- execution API for sh2drc.c --------------------------------------- */

static int REGPARM(2) irq_callback(SH2 *sh2, int level)
{
  (void)level;
  return (int)yabdrc_irq_ack(sh2->is_slave);
}

int sh2drc_init(void)
{
  int i;
  for (i = 0; i < 2; i++)
  {
    SH2 *sh = &sh2s[i];
    const void *r8 = sh->read8_map, *r16 = sh->read16_map, *r32 = sh->read32_map;
    const void **w8 = sh->write8_tab, **w16 = sh->write16_tab, **w32 = sh->write32_tab;
    void *pb = sh->p_bios, *pr = sh->p_rom, *ps = sh->p_sdram, *pd = sh->p_da;

    memset(sh, 0, sizeof(*sh));
    /* the maps may have been set up already (sh2drc_setup_maps) */
    sh->read8_map = r8; sh->read16_map = r16; sh->read32_map = r32;
    sh->write8_tab = w8; sh->write16_tab = w16; sh->write32_tab = w32;
    sh->p_bios = pb; sh->p_rom = pr; sh->p_sdram = ps; sh->p_da = pd;
    sh->is_slave = i;
    sh->other_sh2 = &sh2s[i ^ 1];
    sh->irq_callback = irq_callback;
    sh->run = sh2_execute_drc;
    if (sh2_drc_init(sh) != 0)
      return -1;
    sh2_drc_mem_setup(sh);
  }
  return 0;
}

void sh2drc_deinit(void)
{
  sh2_drc_finish(&sh2s[0]);
}

void sh2drc_flush(void)
{
  sh2_drc_flush_all();
}

void sh2drc_set_pending(int cpu, int level)
{
  /* NMI is level 16 (0x10); the generated code takes it over I = 15 and
     sets I = 15, like the interpreter (see sh2_drc_test_irq in compiler.c) */
  sh2s[cpu].pending_level = level;
}

int sh2drc_exec(int cpu, struct sh2drc_regs *r, int cycles, int *undef)
{
  SH2 *sh = &sh2s[cpu];
  int left;

  memcpy(sh->r, r->r, sizeof(sh->r));
  sh->pc = r->pc;
  sh->pr = r->pr;
  sh->sr = r->sr & 0x3f3;
  sh->gbr = r->gbr;
  sh->vbr = r->vbr;
  sh->mach = r->mach;
  sh->macl = r->macl;
  sh->state &= ~SH2_STATE_UNDEF;
  sh->cycles_timeslice = cycles;

  left = sh2_execute_drc(sh, cycles);

#if defined(YGL_REAL_GL)
  prof_slice(cpu, sh->pc, cycles, cycles - left);
#endif
  *undef = (sh->state & SH2_STATE_UNDEF) != 0;
  sh->state &= ~SH2_STATE_UNDEF;
  memcpy(r->r, sh->r, sizeof(sh->r));
  r->pc = sh->pc;
  r->pr = sh->pr;
  r->sr = sh->sr & 0x3f3;
  r->gbr = sh->gbr;
  r->vbr = sh->vbr;
  r->mach = sh->mach;
  r->macl = sh->macl;
  return cycles - left;
}
/* ---- platform --------------------------------------------------------- */

void *plat_mem_get_for_drc(size_t size)
{
  (void)size;
  return NULL;   /* use cmn.c's static tcache_default */
}

int plat_mem_set_exec(void *ptr, size_t size)
{
#if defined(_WIN32) || defined(_XBOX)
  DWORD old = 0;
  return VirtualProtect(ptr, size, PAGE_EXECUTE_READWRITE, &old) ? 0 : -1;
#else
  return mprotect(ptr, size, PROT_READ | PROT_WRITE | PROT_EXEC);
#endif
}

void memset32(void *dest, int c, int count)
{
  u32 *d = (u32 *)dest;
  while (count-- > 0)
    *d++ = (u32)c;
}

void lprintf(const char *fmt, ...)
{
  (void)fmt;
}
