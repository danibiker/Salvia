/*
 * yab_perf.c - almacenamiento, reloj y volcado del medidor [PERF].
 * Ver yab_perf.h para el modelo (pila exclusiva en el hilo principal,
 * cubos inclusivos en el hilo SCSP, contadores con lectura por diferencia).
 *
 * FORMATO (medias por frame emulado, en ms, ventana de 60 frames):
 *
 * [PERF] 60fr 1001ms fps=59.9 | run=11.20 gap=5.43 max=14.02 | ovh~0.09 probes=4210 | top: msh2 41% titan 12% v2nbg 9%
 *   run   = tiempo dentro de retro_run (emulacion + video)
 *   gap   = tiempo entre la salida de retro_run y la siguiente entrada
 *           (frontend: presentacion, shaders, audio, vsync)
 *   max   = el retro_run mas lento de la ventana
 *   ovh   = coste estimado de las propias sondas (ya incluido en run)
 *   top   = los tres cubos mas caros en % de run
 * [PERF/CPU] msh2 ssh2 onchip scu dsp smpc cdb cdio scsp hbl vblin vblout input other
 * [PERF/VID] v1 v1spr v1dist v1poly v1line v1erase v2spr v2nbg v2rbg v2misc titan swap vidcb limit
 *   limit = limitador de fotogramas interno del core (dormir + espera activa)
 * [PERF/SND] busy=NN% 68k gen out(cb) pace spins lock   (hilo SCSP/68K)
 *   busy  = (68k+gen+out) / tiempo real de la ventana
 *   pace  = tiempo en el bucle de espera de ritmo; spins = vueltas/frame.
 *           Muchas vueltas = el hilo gira con Sleep(0) y gasta un nucleo.
 * [PERF/CNT] sh2exec v1cmd cdsect samples limwait offthr unbal
 * [PERF/SLOW] frame que supera YPERF_SLOW_MS, con los cubos > 1 ms.
 */
#include "yab_perf.h"

#if YAB_PERF_ENABLED

#if defined(_WIN32) || defined(WIN32) || defined(_XBOX)
#define YPERF_WIN 1
#include <windows.h>
#else
#define YPERF_WIN 0
#include <time.h>
#include <pthread.h>
#endif
#include <stdio.h>
#include <string.h>

#define YPERF_WINDOW    60   /* frames por linea                         */
#define YPERF_STACK     32   /* profundidad maxima de anidamiento        */
#define YPERF_SLOW_MS   33   /* [PERF/SLOW] si retro_run supera esto     */
#define YPERF_SLOW_MAX  3    /* lineas [PERF/SLOW] como mucho por ventana */
#define YPERF_LINE_MAX  118  /* Salvia corta cada mensaje en 127 caracteres  */

volatile u32 yab_perf_thr_t0[YPERF_COUNT_THR];
volatile u32 yab_perf_thr_acc[YPERF_COUNT_THR];
volatile u32 yab_perf_cnt[YPERF_COUNT_CNT];

static const char *const main_names[YPERF_COUNT_MAIN] = {
   "other", "input", "msh2", "ssh2", "onchip", "scu", "dsp", "smpc",
   "cdb", "cdio", "scsp", "hbl", "vblin", "vblout",
   "v1", "v1spr", "v1dist", "v1poly", "v1line", "v1erase",
   "v2spr", "v2nbg", "v2rbg", "v2misc", "titan", "swap", "vidcb", "limit",
   "v2up", "r1", "r2"
};

/* orden de impresion de [PERF/CPU] y [PERF/VID] */
static const int cpu_order[] = {
   YPERF_MSH2, YPERF_SSH2, YPERF_ONCHIP, YPERF_SCU, YPERF_SCUDSP, YPERF_SMPC,
   YPERF_CDB, YPERF_CDIO, YPERF_SCSP, YPERF_HBL, YPERF_VBLIN, YPERF_VBLOUT,
   YPERF_INPUT, YPERF_OTHER
};
static const int vid_order[] = {
   YPERF_V1, YPERF_V1SPR, YPERF_V1DIST, YPERF_V1POLY, YPERF_V1LINE, YPERF_V1ERASE,
   YPERF_V2SPR, YPERF_V2NBG, YPERF_V2RBG, YPERF_V2MISC, YPERF_TITAN, YPERF_SWAP,
   YPERF_VIDCB, YPERF_LIMIT, YPERF_V2UP, YPERF_YR1, YPERF_YR2
};

static void (*log_sink)(const char *line) = NULL;

static int inited = 0;
static int tick_shift = 0;
static u64 tick_freq = 1;          /* ticks por segundo tras el desplazamiento */
static u64 probe_cost_x1000 = 0;   /* coste de una sonda, en milesimas de tick */

/* hilo principal */
static int active = 0;
static unsigned long main_tid = 0;
static int stack_b[YPERF_STACK];
static int depth = 0;
static u64 cur_t = 0;
static u64 frame_t0 = 0;
static u64 frame_acc[YPERF_COUNT_MAIN];
static u32 frame_probes = 0;

/* ventana */
static u64 win_acc[YPERF_COUNT_MAIN];
static u64 win_t0 = 0, win_run = 0, win_gap = 0, win_max = 0, last_end = 0;
static u32 win_frames = 0, win_probes = 0, win_slow = 0;
static u32 offthr = 0, unbalanced = 0;
static u32 thr_prev[YPERF_COUNT_THR];
static u32 cnt_prev[YPERF_COUNT_CNT];
#if YAB_PERF_DEEP
static unsigned int pf_tick0 = 0;   /* [yabause] fast tick at the start of the window (yab_prof.h) */
static u32 pf_tick_ps = 0;          /* cost of one yab_prof_tick(), in picoseconds */
#endif

/* ---------------------------------------------------------------------- */
/* reloj e identificador de hilo                                           */

static u64 raw_ticks(void)
{
#if YPERF_WIN
   LARGE_INTEGER t;
   QueryPerformanceCounter(&t);
   return (u64)t.QuadPart;
#else
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   /* unidades de 100 ns (10 MHz, como QPC en Windows 10) */
   return (u64)ts.tv_sec * 10000000u + (u64)ts.tv_nsec / 100u;
#endif
}

static u64 raw_freq(void)
{
#if YPERF_WIN
   LARGE_INTEGER f;
   QueryPerformanceFrequency(&f);
   return (u64)f.QuadPart;
#else
   return 10000000u;
#endif
}

static u64 now64(void)
{
   return raw_ticks() >> tick_shift;
}

u32 yab_perf_tick32(void)
{
   return (u32)now64();
}

static unsigned long cur_tid(void)
{
#if YPERF_WIN
   return (unsigned long)GetCurrentThreadId();
#else
   return (unsigned long)pthread_self();
#endif
}

static void perf_init(void)
{
   u64 f = raw_freq();
   u64 a, b;
   unsigned long dummy = 0;
   int i;

   /* Los cubos del hilo SCSP son u32 de ticks: con QPC a varios GHz
      (Windows antiguo con TSC) se desbordarian en una ventana. Se baja la
      resolucion hasta <= 50 MHz (85 s de margen). */
   tick_shift = 0;
   while ((f >> tick_shift) > 50000000u)
      tick_shift++;
   tick_freq = f >> tick_shift;
   if (tick_freq == 0)
      tick_freq = 1;

   /* coste de una sonda: lectura de reloj + identificador de hilo */
   a = now64();
   for (i = 0; i < 1000; i++)
   {
      dummy += cur_tid();
      (void)now64();
   }
   b = now64();
   probe_cost_x1000 = (b - a) + (dummy & 0);

   for (i = 0; i < YPERF_COUNT_THR; i++)
      thr_prev[i] = yab_perf_thr_acc[i];
   for (i = 0; i < YPERF_COUNT_CNT; i++)
      cnt_prev[i] = yab_perf_cnt[i];
#if YAB_PERF_DEEP
   /* cost of one fast tick read, shown in [PROF/FRM] (probe=) */
   {
      unsigned int acc = 0;
      a = now64();
      for (i = 0; i < 1000; i++)
         acc += yab_prof_tick();
      b = now64();
      pf_tick_ps = (u32)((b - a) * (u64)1000000000u / tick_freq) + (acc & 0);   /* ps per read */
   }
   pf_tick0 = yab_prof_tick();
#endif
   inited = 1;
}

void yab_perf_set_log(void (*sink)(const char *line))
{
   log_sink = sink;
}

static void emit(const char *line)
{
   if (log_sink)
      log_sink(line);
   else
   {
#if YPERF_WIN
      OutputDebugStringA(line);
      OutputDebugStringA("\n");
#else
      fprintf(stderr, "%s\n", line);
#endif
   }
}

/* ---------------------------------------------------------------------- */
/* pila exclusiva del hilo principal                                       */

#define TOP_INDEX() ((depth < YPERF_STACK ? depth : YPERF_STACK) - 1)

void yab_perf_push(int bucket)
{
   u64 t;
   if (!active)
      return;
   if (cur_tid() != main_tid) { offthr++; return; }
   t = now64();
   frame_acc[stack_b[TOP_INDEX()]] += t - cur_t;
   cur_t = t;
   frame_probes++;
   if (depth < YPERF_STACK)
      stack_b[depth] = bucket;
   depth++;
}

void yab_perf_pop(void)
{
   u64 t;
   if (!active)
      return;
   if (cur_tid() != main_tid)
      return;
   t = now64();
   frame_acc[stack_b[TOP_INDEX()]] += t - cur_t;
   cur_t = t;
   frame_probes++;
   if (depth > 1)
      depth--;
   else
      unbalanced++;
}

void yab_perf_switch(int bucket)
{
   u64 t;
   int top;
   if (!active)
      return;
   if (cur_tid() != main_tid)
      return;
   t = now64();
   top = TOP_INDEX();
   frame_acc[stack_b[top]] += t - cur_t;
   cur_t = t;
   frame_probes++;
   stack_b[top] = bucket;
}

/* ---------------------------------------------------------------------- */
/* [yabause] deep probes (YAB_PERF_DEEP, yab_prof.h)                        */

#if YAB_PERF_DEEP

#if defined(_XBOX)
#include <ppcintrinsics.h>
unsigned int yab_prof_tick(void) { return (unsigned int)__mftb(); }        /* time base, ~50 MHz */
#elif defined(_MSC_VER)
#include <intrin.h>
unsigned int yab_prof_tick(void) { return (unsigned int)(__rdtsc() >> 6); }
#else
unsigned int yab_prof_tick(void)
{
   struct timespec ts;
   clock_gettime(CLOCK_MONOTONIC, &ts);
   return (unsigned int)(((u64)ts.tv_sec * 1000000000u + (u64)ts.tv_nsec) >> 4);
}
#endif

unsigned int yab_prof_c[YP_COUNT];
void (*yab_prof_blk_report)(void (*line)(const char *), unsigned int frames) = NULL;

/* classes of the SH2 accesses that go through the memory handlers */
enum {
   IOC_BIOS = 0, IOC_SMPC, IOC_BUP, IOC_LWRAM, IOC_HWRAM, IOC_MINIT, IOC_CART, IOC_CS2, IOC_SCSP,
   IOC_V1VRAM, IOC_V1FB, IOC_V1REG, IOC_V2VRAM, IOC_V2CRAM, IOC_V2REG, IOC_SCU, IOC_SCUDSP,
   IOC_ONCHIP, IOC_CACHE, IOC_OTHER, IOC_N
};
static const char *const ioc_names[IOC_N] = {
   "bios", "smpc", "bup", "lwram", "hwram", "minit", "cart", "cs2", "scsp",
   "v1vram", "v1fb", "v1reg", "v2vram", "v2cram", "v2reg", "scu", "scudsp",
   "onchip", "cache", "other"
};
static unsigned int io_n[2][IOC_N][2], io_t[2][IOC_N][2];

static int io_class(unsigned int a)
{
   unsigned int p;
   switch (a >> 29)
   {
      case 2: case 3: case 6: return IOC_CACHE;    /* purge, address array, data array */
      case 7: return IOC_ONCHIP;
      case 4: case 5: return IOC_OTHER;
      default: break;
   }
   p = a & 0x1FFFFFFF;
   if (p < 0x00100000) return IOC_BIOS;
   if (p < 0x00180000) return IOC_SMPC;
   if (p < 0x00200000) return IOC_BUP;
   if (p < 0x00300000) return IOC_LWRAM;
   if (p >= 0x01000000 && p < 0x02000000) return IOC_MINIT;
   if (p >= 0x02000000 && p < 0x05800000) return IOC_CART;
   if (p >= 0x05800000 && p < 0x05900000) return IOC_CS2;
   if (p >= 0x05A00000 && p < 0x05C00000) return IOC_SCSP;
   if (p >= 0x05C00000 && p < 0x05C80000) return IOC_V1VRAM;
   if (p >= 0x05C80000 && p < 0x05D00000) return IOC_V1FB;
   if (p >= 0x05D00000 && p < 0x05D80000) return IOC_V1REG;
   if (p >= 0x05E00000 && p < 0x05F00000) return IOC_V2VRAM;
   if (p >= 0x05F00000 && p < 0x05F80000) return IOC_V2CRAM;
   if (p >= 0x05F80000 && p < 0x05FC0000) return IOC_V2REG;
   if (p >= 0x05FE0000 && p < 0x05FF0000) return ((p & 0xF0) == 0x80) ? IOC_SCUDSP : IOC_SCU;
   if (p >= 0x06000000 && p < 0x08000000) return IOC_HWRAM;
   return IOC_OTHER;
}

void yab_prof_io(int cpu, unsigned int addr, int write, unsigned int ticks)
{
   const int c = io_class(addr);
   cpu &= 1; write = write ? 1 : 0;
   io_n[cpu][c][write]++;
   io_t[cpu][c][write] += ticks;
}

/* entries into translated code by start PC: time and count (open addressing, reset per report) */
#define PCT_SIZE 256
#define PCT_PROBE 16
static unsigned int pct_pc[2][PCT_SIZE], pct_n[2][PCT_SIZE], pct_t[2][PCT_SIZE];
static unsigned int pct_lost_t[2];

void yab_prof_slice(int cpu, unsigned int pc, unsigned int ticks)
{
   unsigned int h = (pc >> 1) & (PCT_SIZE - 1);
   int i;
   cpu &= 1;
   for (i = 0; i < PCT_PROBE; i++, h = (h + 1) & (PCT_SIZE - 1))
   {
      if (pct_n[cpu][h] == 0 || pct_pc[cpu][h] == pc)
      {
         pct_pc[cpu][h] = pc;
         pct_n[cpu][h]++;
         pct_t[cpu][h] += ticks;
         return;
      }
   }
   pct_lost_t[cpu] += ticks;
}

/* frame times: retro_run duration and interval between two retro_run, in ms buckets */
#define FH_N 6
static const unsigned int fh_ms10[FH_N - 1] = { 140, 169, 200, 250, 335 };   /* tenths of ms */
static const char *const fh_names[FH_N] = { "<14", "<17", "<20", "<25", "<34", ">34" };
static unsigned int fh_run[FH_N], fh_int[FH_N];
static u64 fh_last_begin = 0;

/* [PROF/BENCH] once per session: cost of single CPU operations on this machine, in tenths of ns per
   iteration of a dependent chain (x = OP(x) ^ i). The Cell/Xenon handbook lists shifts by a register
   amount, algebraic loads (lha) and others as microcoded, and a store followed by a load of the same
   address as a load-hit-store; this measures them in the build that runs, next to the baseline "add".
   swp/swr: an 8-way switch with the same case every time / a pseudo-random case (indirect branch). */
static void cat(char *buf, size_t cap, const char *s);   /* below (formato) */
static volatile u32 yb_in[4] = { 3u, 0x12345678u, 0x9E3779B9u, 5u };
static volatile u32 yb_sink;
static volatile u32 yb_mem32;
static volatile s16 yb_mem16 = -5;
#define YB_N 1000000u

static u32 yb_test(int t)
{
   u32 x = yb_in[1], k = yb_in[2], s = yb_in[0], r = yb_in[3], i;
   u64 X = ((u64)x << 32) | k, K = ((u64)k << 32) | 7u;
   switch (t)
   {
      case 0: for (i = 0; i < YB_N; i++) x = (x + k) ^ i; break;
      case 1: for (i = 0; i < YB_N; i++) x = (x >> 3) ^ i; break;
      case 2: for (i = 0; i < YB_N; i++) x = (x >> s) ^ i; break;
      case 3: for (i = 0; i < YB_N; i++) x = (x << s) ^ i; break;
      case 4: for (i = 0; i < YB_N; i++) x = (u32)((s32)x >> s) ^ i; break;
      case 5: for (i = 0; i < YB_N; i++) X = (X >> s) ^ i; x = (u32)X; break;
      case 6: for (i = 0; i < YB_N; i++) x = (x * k) ^ i; break;
      case 7: for (i = 0; i < YB_N; i++) X = (X * K) ^ i; x = (u32)X; break;
      case 8: for (i = 0; i < YB_N; i++) x = (x + (u32)(s32)yb_mem16) ^ i; break;
      case 9: for (i = 0; i < YB_N; i++) { yb_mem32 = x; x = (yb_mem32 + k) ^ i; } break;
      case 10:
      case 11:
         for (i = 0; i < YB_N; i++)
         {
            /* xorshift (constant shifts) gives the case; t 10 uses r & 7 (always the same) */
            r ^= r << 13; r ^= r >> 17; r ^= r << 5;
            switch ((t == 10 ? s : r >> 9) & 7)
            {
               case 0: x += k; break;
               case 1: x ^= k; break;
               case 2: x -= k; break;
               case 3: x = (x << 1) ^ k; break;
               case 4: x = (x >> 1) + k; break;
               case 5: x = ~x + k; break;
               case 6: x = x + (k >> 3); break;
               default: x = x ^ (k << 2); break;
            }
         }
         x ^= r;
         break;
      default:   /* 12: the xorshift alone (baseline of 10 and 11) */
         for (i = 0; i < YB_N; i++) { r ^= r << 13; r ^= r >> 17; r ^= r << 5; x += r; }
         break;
   }
   return x;
}

static void yb_bench(void)
{
   static const char *const nm[13] = { "add", "srwi", "srw", "slw", "sraw", "srd", "mullw", "mulld", "lha", "lhs",
                                       "swp", "swr", "xsh" };
   char line[320], tmp[48];
   int t;
   strcpy(line, "[PROF/BENCH] 0.1ns/op:");
   for (t = 0; t < 13; t++)
   {
      const u64 a = now64();
      yb_sink = yb_test(t);
      {
         const u64 b = now64();
         const u32 v = (u32)((b - a) * (u64)10000000000ull / tick_freq / YB_N);
         sprintf(tmp, " %s=%u", nm[t], (unsigned)v);
         cat(line, sizeof(line), tmp);
      }
   }
   emit(line);
}

static int fh_bucket(u64 ticks)
{
   int i;
   for (i = 0; i < FH_N - 1; i++)
      if (ticks * 10000u < (u64)fh_ms10[i] * tick_freq)
         return i;
   return FH_N - 1;
}

#endif /* YAB_PERF_DEEP */

/* ---------------------------------------------------------------------- */
/* formato                                                                 */

/* ticks totales -> centesimas de ms por frame */
static u32 ms100(u64 ticks, u32 frames)
{
   if (frames == 0)
      return 0;
   return (u32)((ticks * 100000u / tick_freq) / frames);
}

/* Anade texto a buf sin pasar de cap. Si la linea pasaria de YPERF_LINE_MAX
   se escribe lo que hay y se sigue en otra linea con la misma etiqueta
   ("[PERF/xxx] "): Salvia corta los mensajes del log en 127 caracteres. */
static void cat(char *buf, size_t cap, const char *s)
{
   size_t n = strlen(buf);
   size_t m = strlen(s);
   if (n > 0 && n + m > YPERF_LINE_MAX)
   {
      const char *e = strchr(buf, ']');
      emit(buf);
      n = e ? (size_t)(e - buf) + 2 : 0;
      buf[n] = '\0';
   }
   if (n + m + 1 > cap)
      m = (n + 1 < cap) ? cap - n - 1 : 0;
   memcpy(buf + n, s, m);
   buf[n + m] = '\0';
}

static void cat_ms(char *buf, size_t cap, const char *name, u64 ticks, u32 frames)
{
   char tmp[64];
   u32 v = ms100(ticks, frames);
   sprintf(tmp, "%s=%u.%02u ", name, (unsigned)(v / 100), (unsigned)(v % 100));
   cat(buf, cap, tmp);
}

#if YAB_PERF_DEEP
/* fast ticks -> "m.mm" ms per frame */
static void pf_ms(char *out, unsigned int v, u64 hz, u32 frames)
{
   u32 x = (hz && frames) ? (u32)((u64)v * 100000u / hz / frames) : 0;
   sprintf(out, "%u.%02u", (unsigned)(x / 100), (unsigned)(x % 100));
}

static u32 pf_fr(unsigned int v, u32 frames)
{
   return frames ? (u32)(v / frames) : 0;
}

/* [PROF/...] lines; wall = window length in QPC ticks. Everything per frame unless said otherwise. */
static void prof_dump(u64 wall, u32 fc)
{
   static const char *const kname[32] = {
      "bad", "and", "or", "xor", "add", "sub", "ad2", "anop", "sr", "rr", "sl", "rl", "n12", "n13", "n14", "rl8",
      "mvi", "dma", "jmp", "lps", "btm", "end", "b22", "b23", "b24", "b25", "b26", "b27", "b28", "b29", "b30", "b31" };
   static const char *const dname[8] = { "nix", "imm_md", "imm_reg", "md_md", "md_reg", "sp_md", "sp_reg", "nix7" };
   char line[640], tmp[160], a[16], b[16];
   const unsigned int now = yab_prof_tick();
   const u64 hz = wall ? (u64)(now - pf_tick0) * tick_freq / wall : 0;   /* fast clock frequency */
   unsigned int *c = yab_prof_c;
   int cpu, i, j;
   static int benched = 0;

   if (!benched)
   {
      benched = 1;
      yb_bench();   /* once, in the first report */
   }

   for (cpu = 0; cpu < 2; cpu++)
   {
      const char tag = cpu ? 'S' : 'M';
      unsigned int drc = c[YP_DRC + cpu];
      /* slices and where they went */
      pf_ms(a, c[YP_T_DET + cpu], hz, fc);
      pf_ms(b, c[YP_T_DRC + cpu], hz, fc);
      sprintf(line, "[PROF/%c] sl=%u cache=%u dly=%u idle=%u det=%s ",
         tag, (unsigned)pf_fr(c[YP_SLICE + cpu], fc), (unsigned)pf_fr(c[YP_SKIPC + cpu], fc),
         (unsigned)pf_fr(c[YP_SKIPD + cpu], fc), (unsigned)pf_fr(c[YP_SKIPI + cpu], fc), a);
      sprintf(tmp, "drc=%u jit=%s cyc/drc=%u ", (unsigned)pf_fr(drc, fc), b,
         (unsigned)(drc ? c[YP_DRCCYC + cpu] / drc : 0));
      cat(line, sizeof(line), tmp);
      sprintf(tmp, "hle=%u(%ufr) wwr=%u poll=%u/%u", (unsigned)c[YP_HLE + cpu], (unsigned)fc,
         (unsigned)pf_fr(c[YP_WWR + cpu], fc),
         (unsigned)pf_fr(c[YP_POLL + cpu], fc), (unsigned)pf_fr(c[YP_POLLSK + cpu], fc));
      cat(line, sizeof(line), tmp);
      emit(line);

      /* hottest entry PCs: ms/frame and entries/frame */
      sprintf(line, "[PROF/%cPC] ", tag);
      for (j = 0; j < 8; j++)
      {
         int best = -1;
         for (i = 0; i < PCT_SIZE; i++)
            if (pct_n[cpu][i] && (best < 0 || pct_t[cpu][i] > pct_t[cpu][best]))
               best = i;
         if (best < 0)
            break;
         pf_ms(a, pct_t[cpu][best], hz, fc);
         sprintf(tmp, "%08X:%s/%u ", pct_pc[cpu][best], a, (unsigned)pf_fr(pct_n[cpu][best], fc));
         cat(line, sizeof(line), tmp);
         pct_n[cpu][best] = 0;   /* taken */
      }
      pf_ms(a, pct_lost_t[cpu], hz, fc);
      sprintf(tmp, "lost:%s", a);
      cat(line, sizeof(line), tmp);
      emit(line);
      memset(pct_n[cpu], 0, sizeof(pct_n[cpu]));
      memset(pct_t[cpu], 0, sizeof(pct_t[cpu]));
      pct_lost_t[cpu] = 0;

      /* accesses through the memory handlers: total, then the 8 costliest (class, r/w) */
      {
         unsigned int tn = 0, tt = 0;
         for (i = 0; i < IOC_N; i++)
            for (j = 0; j < 2; j++)
               tn += io_n[cpu][i][j], tt += io_t[cpu][i][j];
         pf_ms(a, tt, hz, fc);
         sprintf(line, "[PROF/%cIO] all %u/%s |", tag, (unsigned)pf_fr(tn, fc), a);
         for (j = 0; j < 8; j++)
         {
            int bi = -1, bw = 0, w;
            for (i = 0; i < IOC_N; i++)
               for (w = 0; w < 2; w++)
                  if (io_n[cpu][i][w] && (bi < 0 || io_t[cpu][i][w] > io_t[cpu][bi][bw]))
                     bi = i, bw = w;
            if (bi < 0)
               break;
            pf_ms(a, io_t[cpu][bi][bw], hz, fc);
            sprintf(tmp, " %c.%s %u/%s", bw ? 'w' : 'r', ioc_names[bi], (unsigned)pf_fr(io_n[cpu][bi][bw], fc), a);
            cat(line, sizeof(line), tmp);
            io_n[cpu][bi][bw] = 0;
         }
         emit(line);
         memset(io_n[cpu], 0, sizeof(io_n[cpu]));
         memset(io_t[cpu], 0, sizeof(io_t[cpu]));
      }
   }

   /* recompiler: totals of the window (rare events) */
   pf_ms(a, c[YP_T_TRANS], hz, 1);
   pf_ms(b, c[YP_T_WCHK], hz, 1);
   sprintf(line, "[PROF/DRC] %ufr: trans=%u/%sms wchk=%u/%sms rmblk=%u flush=%u extwr=%u/%uKB",
      (unsigned)fc, (unsigned)c[YP_TRANS], a, (unsigned)c[YP_WCHK], b, (unsigned)c[YP_RMBLK],
      (unsigned)c[YP_FLUSH], (unsigned)c[YP_EXTWR], (unsigned)(c[YP_EXTWR_B] >> 10));
   emit(line);
#if YAB_PERF_MEMCNT
   sprintf(line, "[PROF/MEM] helper calls/fr (both SH2): rd8=%u rd16=%u rd32=%u wr8=%u wr16=%u wr32=%u",
      (unsigned)pf_fr(c[YP_MRD8], fc), (unsigned)pf_fr(c[YP_MRD16], fc), (unsigned)pf_fr(c[YP_MRD32], fc),
      (unsigned)pf_fr(c[YP_MWR8], fc), (unsigned)pf_fr(c[YP_MWR16], fc), (unsigned)pf_fr(c[YP_MWR32], fc));
   emit(line);
#endif
   if (yab_prof_blk_report)
      yab_prof_blk_report(emit, fc);

   /* SCU DSP */
   {
      u32 cyc = c[YP_DSP_CYC];
      u32 ns10 = (cyc && hz) ? (u32)((u64)c[YP_T_DSP] * 10000000000ull / hz / cyc) : 0;   /* tenths of ns per cycle */
      pf_ms(a, c[YP_T_DSP], hz, fc);
      pf_ms(b, c[YP_T_DSPDMA], hz, fc);
      sprintf(line, "[PROF/DSP] start=%u call=%u cyc=%u t=%s ns/cyc=%u.%u ",
         (unsigned)pf_fr(c[YP_DSP_START], fc), (unsigned)pf_fr(c[YP_DSP_CALL], fc), (unsigned)pf_fr(cyc, fc), a,
         (unsigned)(ns10 / 10), (unsigned)(ns10 % 10));
      sprintf(tmp, "dec=%u slow=%u dma=%u/%s prg=%u dat=%u poll=%u",
         (unsigned)pf_fr(c[YP_DSP_DEC], fc), (unsigned)pf_fr(c[YP_DSP_SLOW], fc), (unsigned)pf_fr(c[YP_DSP_DMA], fc), b,
         (unsigned)pf_fr(c[YP_DSP_PRG], fc), (unsigned)pf_fr(c[YP_DSP_DAT], fc), (unsigned)pf_fr(c[YP_DSP_POLL], fc));
      cat(line, sizeof(line), tmp);
      emit(line);
#if YAB_PERF_DSPK
      strcpy(line, "[PROF/DSPK] ");
      for (i = 0; i < 32; i++)
         if (c[YP_DSP_K0 + i] >= fc && fc)
         {
            sprintf(tmp, "%s=%u ", kname[i], (unsigned)pf_fr(c[YP_DSP_K0 + i], fc));
            cat(line, sizeof(line), tmp);
         }
      cat(line, sizeof(line), "| d1:");
      for (i = 0; i < 8; i++)
         if (c[YP_DSP_D0 + i] >= fc && fc)
         {
            sprintf(tmp, " %s=%u", dname[i], (unsigned)pf_fr(c[YP_DSP_D0 + i], fc));
            cat(line, sizeof(line), tmp);
         }
      emit(line);
#else
      (void)kname; (void)dname;
#endif
   }

   /* SCU DMA, main loop, frames */
   pf_ms(a, c[YP_T_SCUDMA], hz, fc);
   pf_ms(b, c[YP_T_V1RB], hz, fc);
   sprintf(line, "[PROF/FRM] clk=%u.%uMHz probe=%uns scudma=%u/%s v1rb=%u/%s loop=%u fskip=%u/%u run",
      (unsigned)(hz / 1000000u), (unsigned)((hz / 100000u) % 10), (unsigned)((pf_tick_ps + 500u) / 1000u),
      (unsigned)pf_fr(c[YP_SCUDMA], fc), a, (unsigned)c[YP_V1RB], b,
      (unsigned)pf_fr(c[YP_LOOP], fc), (unsigned)c[YP_FSKIP], (unsigned)fc);
   for (i = 0; i < FH_N; i++)
   {
      sprintf(tmp, " %s:%u", fh_names[i], fh_run[i]);
      cat(line, sizeof(line), tmp);
   }
   cat(line, sizeof(line), " | between");
   for (i = 0; i < FH_N; i++)
   {
      sprintf(tmp, " %s:%u", fh_names[i], fh_int[i]);
      cat(line, sizeof(line), tmp);
   }
   emit(line);

   memset(yab_prof_c, 0, sizeof(yab_prof_c));
   memset(fh_run, 0, sizeof(fh_run));
   memset(fh_int, 0, sizeof(fh_int));
   pf_tick0 = yab_prof_tick();   /* the report itself is not part of the next window */
}
#endif /* YAB_PERF_DEEP */

static void dump(u64 t_end)
{
   char line[640];
   char tmp[128];
   u32 fc = win_frames;
   u64 wall = t_end - win_t0;
   u32 fps10 = wall ? (u32)((u64)fc * 10u * tick_freq / wall) : 0;
   u32 wall_ms = (u32)(wall * 1000u / tick_freq);
   u32 run = ms100(win_run, fc), gap = ms100(win_gap, fc), mx = ms100(win_max, 1);
   u32 ovh = ms100((u64)win_probes * probe_cost_x1000 / 1000u, fc);
   u32 thr_d[YPERF_COUNT_THR], cnt_d[YPERF_COUNT_CNT];
   int top3[3] = { -1, -1, -1 };
   int i, j;

   for (i = 0; i < YPERF_COUNT_THR; i++)
   {
      u32 v = yab_perf_thr_acc[i];
      thr_d[i] = v - thr_prev[i];
      thr_prev[i] = v;
   }
   for (i = 0; i < YPERF_COUNT_CNT; i++)
   {
      u32 v = yab_perf_cnt[i];
      cnt_d[i] = v - cnt_prev[i];
      cnt_prev[i] = v;
   }

   /* los tres cubos mas caros */
   for (i = 0; i < YPERF_COUNT_MAIN; i++)
   {
      for (j = 0; j < 3; j++)
      {
         if (top3[j] < 0 || win_acc[i] > win_acc[top3[j]])
         {
            int k;
            for (k = 2; k > j; k--)
               top3[k] = top3[k - 1];
            top3[j] = i;
            break;
         }
      }
   }

   line[0] = '\0';
   sprintf(tmp, "[PERF] %ufr %ums fps=%u.%u | run=%u.%02u gap=%u.%02u max=%u.%02u | ovh~%u.%02u probes=%u | top:",
      (unsigned)fc, (unsigned)wall_ms, (unsigned)(fps10 / 10), (unsigned)(fps10 % 10),
      (unsigned)(run / 100), (unsigned)(run % 100),
      (unsigned)(gap / 100), (unsigned)(gap % 100),
      (unsigned)(mx / 100), (unsigned)(mx % 100),
      (unsigned)(ovh / 100), (unsigned)(ovh % 100),
      (unsigned)(fc ? win_probes / fc : 0));
   cat(line, sizeof(line), tmp);
   for (j = 0; j < 3; j++)
   {
      if (top3[j] < 0 || win_run == 0)
         break;
      sprintf(tmp, " %s %u%%", main_names[top3[j]], (unsigned)(win_acc[top3[j]] * 100u / win_run));
      cat(line, sizeof(line), tmp);
   }
   emit(line);

   strcpy(line, "[PERF/CPU] ");
   for (i = 0; i < (int)(sizeof(cpu_order) / sizeof(cpu_order[0])); i++)
      cat_ms(line, sizeof(line), main_names[cpu_order[i]], win_acc[cpu_order[i]], fc);
   emit(line);

   strcpy(line, "[PERF/VID] ");
   for (i = 0; i < (int)(sizeof(vid_order) / sizeof(vid_order[0])); i++)
      cat_ms(line, sizeof(line), main_names[vid_order[i]], win_acc[vid_order[i]], fc);
   emit(line);

   {
      u64 work = (u64)thr_d[YPERF_T_68K] + thr_d[YPERF_T_GEN] + thr_d[YPERF_T_OUT];
      u32 busy = wall ? (u32)(work * 100u / wall) : 0;
      u32 cb = ms100(thr_d[YPERF_T_CB], fc);
      sprintf(line, "[PERF/SND] busy=%u%% ", (unsigned)busy);
      cat_ms(line, sizeof(line), "68k", thr_d[YPERF_T_68K], fc);
      cat_ms(line, sizeof(line), "gen", thr_d[YPERF_T_GEN], fc);
      cat_ms(line, sizeof(line), "out", thr_d[YPERF_T_OUT], fc);
      sprintf(tmp, "(cb=%u.%02u) ", (unsigned)(cb / 100), (unsigned)(cb % 100));
      cat(line, sizeof(line), tmp);
      cat_ms(line, sizeof(line), "pace", thr_d[YPERF_T_PACE], fc);
      sprintf(tmp, "spins=%u ", (unsigned)(fc ? cnt_d[YPERF_C_SPIN] / fc : 0));
      cat(line, sizeof(line), tmp);
      cat_ms(line, sizeof(line), "lock", thr_d[YPERF_T_LOCK], fc);
      emit(line);
   }

   sprintf(line, "[PERF/CNT] sh2exec=%u idle=%u/%u v1cmd=%u cdsect=%u samples=%u limwait=%u/%u offthr=%u unbal=%u",
      (unsigned)(fc ? cnt_d[YPERF_C_SH2EXEC] / fc : 0),
      (unsigned)(fc ? cnt_d[YPERF_C_IDLEM] / fc : 0),
      (unsigned)(fc ? cnt_d[YPERF_C_IDLES] / fc : 0),
      (unsigned)(fc ? cnt_d[YPERF_C_V1CMD] / fc : 0),
      (unsigned)cnt_d[YPERF_C_CDSECT],
      (unsigned)(fc ? cnt_d[YPERF_C_SAMPLES] / fc : 0),
      (unsigned)cnt_d[YPERF_C_LIMWAIT], (unsigned)fc,
      (unsigned)offthr, (unsigned)unbalanced);
   emit(line);

#if YAB_PERF_DEEP
   prof_dump(wall, fc);
#endif

   memset(win_acc, 0, sizeof(win_acc));
   win_run = win_gap = win_max = 0;
   win_t0 = t_end;
   win_frames = win_probes = win_slow = 0;
   offthr = unbalanced = 0;
}

static void log_slow(u64 run)
{
   char line[640];
   char tmp[64];
   u32 r = ms100(run, 1);
   int i;
   sprintf(line, "[PERF/SLOW] run=%u.%02u:", (unsigned)(r / 100), (unsigned)(r % 100));
   for (i = 0; i < YPERF_COUNT_MAIN; i++)
   {
      u32 v = ms100(frame_acc[i], 1);
      if (v < 100)
         continue;
      sprintf(tmp, " %s=%u.%02u", main_names[i], (unsigned)(v / 100), (unsigned)(v % 100));
      cat(line, sizeof(line), tmp);
   }
   emit(line);
}

/* ---------------------------------------------------------------------- */
/* frame                                                                   */

void yab_perf_frame_begin(void)
{
   u64 t;
   if (!inited)
      perf_init();
   t = now64();
   if (last_end != 0)
      win_gap += t - last_end;
#if YAB_PERF_DEEP
   if (fh_last_begin != 0)
      fh_int[fh_bucket(t - fh_last_begin)]++;
   fh_last_begin = t;
#endif
   if (win_t0 == 0)
      win_t0 = t;   /* despues, cada ventana empieza donde acabo la anterior */
   memset(frame_acc, 0, sizeof(frame_acc));
   frame_probes = 0;
   main_tid = cur_tid();
   depth = 1;
   stack_b[0] = YPERF_OTHER;
   cur_t = t;
   frame_t0 = t;
   active = 1;
}

void yab_perf_frame_end(void)
{
   u64 t, run;
   int i;
   if (!active)
      return;
   t = now64();
   frame_acc[stack_b[TOP_INDEX()]] += t - cur_t;
   active = 0;
   if (depth != 1)
      unbalanced++;

   run = t - frame_t0;
   win_run += run;
#if YAB_PERF_DEEP
   fh_run[fh_bucket(run)]++;
#endif
   if (run > win_max)
      win_max = run;
   for (i = 0; i < YPERF_COUNT_MAIN; i++)
      win_acc[i] += frame_acc[i];
   win_probes += frame_probes;
   win_frames++;

   if (run * 1000u > (u64)YPERF_SLOW_MS * tick_freq && win_slow < YPERF_SLOW_MAX)
   {
      win_slow++;
      log_slow(run);
   }
   if (win_frames >= YPERF_WINDOW)
      dump(t);

   /* el coste del volcado no cuenta como hueco del frontend */
   last_end = now64();
}

#else /* !YAB_PERF_ENABLED */

/* unidad vacia: un typedef para que el compilador no avise */
typedef int yab_perf_disabled_marker;

#endif /* YAB_PERF_ENABLED */
