/*
 * yab_prof.h - [yabause] deep probes of the [PERF] meter (lines [PROF/...]).
 *
 * Switch: YAB_PERF_DEEP (1 by default, only with YAB_PERF_ENABLED=1).
 *   Put YAB_PERF_DEEP=0 in the preprocessor definitions (or change the 1
 *   below) to build the [PERF] meter alone; YAB_PERF_ENABLED=0 removes
 *   everything. With 0 every YPROF_* macro is empty: no code, no cost.
 *
 * Plain C types only: sh2_drc/compiler.c and sh2drc_pico.c are built with
 * the PicoDrive headers and cannot include core.h.
 *
 * Every probe runs on the emulation thread (the one calling retro_run):
 * plain counters, no locks. Times are in ticks of yab_prof_tick(), a fast
 * clock (mftb on the Xbox 360, rdtsc/64 on x86 MSVC, ns/16 elsewhere);
 * yab_perf.c measures its frequency against QueryPerformanceCounter at each
 * report. Lines (every 60 frames, after [PERF/CNT]; values per frame, times in ms):
 *   [PROF/M|S]  sl slices, cache/dly/idle skipped (idle cache, DelayLoop, IdleLoop), det time of the
 *               detector, drc entries into translated code, jit time inside them (includes the I/O
 *               handlers and anything they trigger), cyc/drc, hle (window total), wwr work RAM
 *               writes from translated code, poll reads recognised / that ended the slice
 *   [PROF/MPC]  entry PCs with most jit time: pc:ms/entries; lost = table full
 *   [PROF/MIO]  accesses through the memory handlers: all n/ms, then r|w.area n/ms (8 costliest)
 *   [PROF/DRC]  window totals: translations n/ms, writes over pages with code n/ms, blocks
 *               removed, full flushes, work RAM writes from outside the SH2s n/KB
 *   [PROF/BLK]  hottest block entries: pc+insns:hits per frame
 *   [PROF/DSP]  SCU DSP: program starts, calls, cycles, time, ns per cycle, re-decodes, slow
 *               steps, DMA n/ms, program/data port accesses, control port reads (polling)
 *   [PROF/DSPK] executed DSP instructions per kind and per D1 bus code
 *   [PROF/FRM]  fast clock, cost of one probe, SCU DMA n/ms, loop iterations, frameskips
 *               (window), histograms of retro_run time and of the time between two retro_run
 */
#ifndef YAB_PROF_H
#define YAB_PROF_H

#ifndef YAB_PERF_ENABLED
#define YAB_PERF_ENABLED 0
#endif
/* YAB_DIAG_ENABLED: the diagnostic messages of the core (YuiMsg) together with the counting and timing
   behind them: [SH2DRC] wait loops not skipped, [SCU] slow / DSP / indirect DMA, [CDREAD] slow sectors,
   [glsub] [diag] frame counters, [ygl] NBG CPU reasons. Follows YAB_PERF_ENABLED unless defined. */
#ifndef YAB_DIAG_ENABLED
#define YAB_DIAG_ENABLED YAB_PERF_ENABLED
#endif
/* YAB_V1DUMP: L3+R3 on pad 1 dumps the VDP1 drawing of the next 2 frames (vidogl.c): yabdump_N.txt with
   every VDP1 command (raw words, vertices) and every quad sent to the renderer (positions, texture
   coordinates s,t,q, atlas place, GPU decode or cache), the VDP1 RAM, registers and colour RAM in
   binary, and the CPU texture atlas as a BMP, in game:\ (or devkit:\, cache:\; .\ on PC). Costs one
   test per VDP1 command and quad when not dumping. 0 removes it. */
#ifndef YAB_V1DUMP
#define YAB_V1DUMP 1
#endif
#ifndef YAB_PERF_DEEP
#define YAB_PERF_DEEP 1
#endif
#if !YAB_PERF_ENABLED
#undef YAB_PERF_DEEP
#define YAB_PERF_DEEP 0
#endif
/* YAB_PERF_DSPK=1: also count every SCU DSP instruction per kind ([PROF/DSPK]). Off by default: two
   counter updates per instruction cost more than the instruction on the Xbox 360 (load-hit-store) and
   inflate the DSP time of [PERF] and [PROF/DSP]. */
#ifndef YAB_PERF_DSPK
#define YAB_PERF_DSPK 0
#endif
#if !YAB_PERF_DEEP
#undef YAB_PERF_DSPK
#define YAB_PERF_DSPK 0
#endif
/* YAB_PERF_MEMCNT=1: count the SH2 reads and writes that go through the recompiler's memory helpers
   ([PROF/MEM]). Each count is a load and a store of a counter in the generated code: on the Xbox 360 a
   load-hit-store when two accesses of the same size follow closely, so the jit times grow somewhat. */
#ifndef YAB_PERF_MEMCNT
#define YAB_PERF_MEMCNT 0
#endif
#if !YAB_PERF_DEEP
#undef YAB_PERF_MEMCNT
#define YAB_PERF_MEMCNT 0
#endif
/* YAB_PERF_WWR=1: count the work RAM writes of translated code (sh2drc_pico.c sh2drc_w_wram*, wwr= in
   [PROF/M] and [PROF/S]). Off by default: one counter update per write, a load-hit-store in write loops. */
#ifndef YAB_PERF_WWR
#define YAB_PERF_WWR 0
#endif
#if !YAB_PERF_DEEP
#undef YAB_PERF_WWR
#define YAB_PERF_WWR 0
#endif
/* YAB_PERF_BLKCNT=1: hit counter at every entry of translated code ([PROF/BLK]) and the dump of the
   hottest host code ([PROF/HEX]). Off by default: the counter is a load and a store in the translated
   code, a load-hit-store on the Xbox 360 in every short loop, which slows down the code it measures. */
#ifndef YAB_PERF_BLKCNT
#define YAB_PERF_BLKCNT 0
#endif
#if !YAB_PERF_DEEP
#undef YAB_PERF_BLKCNT
#define YAB_PERF_BLKCNT 0
#endif

#ifdef __cplusplus
extern "C" {
#endif

#if YAB_V1DUMP
extern volatile int g_v1dump_arm;   /* libretro.c sets it on L3+R3 */
extern int g_v1dump_on;             /* a dumped frame is being drawn */
void yab_v1dump(const char *fmt, ...);
/* [yabause] CRAM write log (vdp2.cpp), armed with the dump by L3+R3: runs of consecutive colour RAM writes
   by one writer during 4 frames, in yabdump_cramw.txt. g_cram_src: 0 CPU, 1-3 SCU DMA level 0-2,
   4-6 SCU DMA level 0-2 (immediate DoDMA), 7 DSP DMA; g_cram_src_mode: ReadAdd << 8 | WriteAdd,
   + 0x10000 indirect. */
extern int g_cramlog_left;
extern int g_cram_src;
extern unsigned int g_cram_src_ra, g_cram_src_mode;
void yab_cramlog_mark(const char *what);
const char *yab_v1dump_dir(void);
#define YAB_CRAMSRC(s, ra, m) do { g_cram_src = (s); g_cram_src_ra = (unsigned int)(ra); g_cram_src_mode = (unsigned int)(m); } while (0)
#define YAB_CRAMSRC_END() do { g_cram_src = 0; } while (0)
#else
#define YAB_CRAMSRC(s, ra, m) do { } while (0)
#define YAB_CRAMSRC_END() do { } while (0)
#endif

/* counters and time accumulators (fast ticks), index = YP_* */
enum {
   /* per CPU: add the CPU (0 master, 1 slave) to the master's index */
   YP_SLICE = 0,      /* SH2DrcExec calls with cycles to run             */
   YP_SLICE_S,
   YP_SKIPC,          /* skipped by the idle cache (same loop as before) */
   YP_SKIPC_S,
   YP_SKIPD,          /* skipped by DelayLoop                            */
   YP_SKIPD_S,
   YP_SKIPI,          /* skipped by IdleLoop                             */
   YP_SKIPI_S,
   YP_DRC,            /* sh2drc_exec calls (entries into translated code) */
   YP_DRC_S,
   YP_DRCCYC,         /* cycles run by translated code                   */
   YP_DRCCYC_S,
   YP_HLE,            /* undefined opcodes (BIOS HLE)                    */
   YP_HLE_S,
   YP_WWR,            /* work RAM writes from translated code (w_wram*)  */
   YP_WWR_S,
   YP_POLL,           /* poll reads recognised by the recompiler         */
   YP_POLL_S,
   YP_POLLSK,         /* ... that ended the slice                        */
   YP_POLLSK_S,
   YP_T_DET,          /* time: DelayLoop + IdleLoop detector             */
   YP_T_DET_S,
   YP_T_DRC,          /* time: inside sh2drc_exec (inclusive)            */
   YP_T_DRC_S,
   /* recompiler */
   YP_TRANS,          /* blocks translated                               */
   YP_T_TRANS,        /* time translating                                */
   YP_WCHK,           /* sh2_drc_wcheck_ram: write hit a page with code  */
   YP_T_WCHK,         /* time in it (block removal)                      */
   YP_RMBLK,          /* blocks removed by those writes                  */
   YP_FLUSH,          /* full flushes of the translation cache           */
   YP_EXTWR,          /* sh2drc_ram_written from outside the SH2s (DMA)  */
   YP_EXTWR_B,        /* ... bytes                                       */
   /* SCU DSP */
   YP_DSP_START,      /* writes of the control port with EX set          */
   YP_DSP_CALL,       /* calls of the DSP interpreter                    */
   YP_DSP_CYC,        /* cycles given to it                              */
   YP_T_DSP,          /* time in the interpreter (inclusive)             */
   YP_DSP_DEC,        /* instructions decoded again (new_val)            */
   YP_DSP_SLOW,       /* single steps of the slow path (dv_langsam)      */
   YP_DSP_DMA,        /* DSP DMA steps                                   */
   YP_T_DSPDMA,       /* time in them                                    */
   YP_DSP_PRG,        /* words written to the program RAM port (0x84)    */
   YP_DSP_DAT,        /* accesses of the data RAM port (0x8C)            */
   YP_DSP_POLL,       /* reads of the control port (0x80)                */
   YP_DSP_K0,         /* 32 counters: executed instructions per kind     */
   YP_DSP_D0 = YP_DSP_K0 + 32,   /* 8 counters: per D1 bus code          */
   /* SCU */
   YP_SCUDMA = YP_DSP_D0 + 8,    /* SCU DMA starts                       */
   YP_T_SCUDMA,       /* time in SucDmaExec                              */
   /* main loop and frames */
   YP_LOOP,           /* iterations of the YabauseEmulate loop           */
   YP_FSKIP,          /* frames skipped by the frameskip                 */
   YP_V1RB,           /* GPU read backs of the VDP1 frame buffer (ygles.c) */
   YP_T_V1RB,         /* time in them (blit, glReadPixels, map)          */
   /* SH2 memory accesses through the recompiler's helpers (both CPUs; YAB_PERF_MEMCNT) */
   YP_MRD8, YP_MRD16, YP_MRD32, YP_MWR8, YP_MWR16, YP_MWR32,
   YP_COUNT
};

#if YAB_PERF_DEEP

extern unsigned int yab_prof_c[YP_COUNT];
unsigned int yab_prof_tick(void);
/* an SH2 access through the memory handlers (not direct RAM/BIOS) */
void yab_prof_io(int cpu, unsigned int addr, int write, unsigned int ticks);
/* one entry into translated code: start PC and the time it took */
void yab_prof_slice(int cpu, unsigned int pc, unsigned int ticks);
/* compiler.c: hottest block entries (set by the recompiler at init); called once per report with the
   line writer and the frames of the window; clears the hit counters */
extern void (*yab_prof_blk_report)(void (*line)(const char *), unsigned int frames);

#define YPROF_ADD(i, n)       (yab_prof_c[(i)] += (unsigned int)(n))
#define YPROF_INC(i)          (yab_prof_c[(i)]++)
#define YPROF_T0(v)           ((v) = yab_prof_tick())
#define YPROF_T1(i, v)        (yab_prof_c[(i)] += yab_prof_tick() - (v))
#define YPROF_DECL(v)         unsigned int v = 0;

#else

#define YPROF_ADD(i, n)       ((void)0)
#define YPROF_INC(i)          ((void)0)
#define YPROF_T0(v)           ((void)0)
#define YPROF_T1(i, v)        ((void)0)
#define YPROF_DECL(v)

#endif /* YAB_PERF_DEEP */

#ifdef __cplusplus
}
#endif

#endif /* YAB_PROF_H */
