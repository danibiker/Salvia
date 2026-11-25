/***************************************************************************

    perflog.c

    Optional time measurements (MAME_PERF_LOG, see perflog.h): once a
    second, three lines in the log:

    [perf] 1.00 s 60 fr: core 812 front 191 | cpu0 610 cpu1 120 gpu 0 | snd 8 draw 30 blit 4 | disk 12 (40 hunks)
        milliseconds of that second: in retro_run ("core"), between two
        calls ("front": the frontend), executing each CPU, the PSX GPU
        drawing (inside a CPU), sound, the driver's video update, the
        blit, the hard disk (inside a CPU)
    [perf] slices 3100 | mips 3/0 blk 2 ms run 9000 int 1500 fl 0/0 | adsp 0 blk 0 ms int 20 fl 0
        timeslices; per recompiler: blocks compiled (MIPS: and of them,
        compiled over the translation of another address, which shares
        its entry of the block table) and the time it took (flushes
        included), MIPS blocks entered from the dispatcher (the others
        are chained), instructions left to the interpreter, flushes
        (MIPS: by a write over code / because the memory was full)
    [perf] gpu: 90000 words written, 3000 status reads, 0 data reads, 2 dma reads
        PSX games: the traffic with the GPU (what a GPU thread would wait for)
    [perf] worst frame 31.2 ms: cpu0 20.1 cpu1 4.0 disk 6.0 comp 1.0/0.0 draw 1.2 front 3.1
        the longest frame of that second (with the frontend time before
        it), when it took more than a 60 Hz frame

    The lines go out at the error level, which frontends show even when
    they drop the other levels while a game runs. Lines are kept under
    128 characters.

***************************************************************************/

#if defined(MAME_PERF_LOG)

#if defined(_XBOX)
#include <xtl.h>
#elif defined(_WIN32)
#include <windows.h>
#else
#include <time.h>
#endif
#include <string.h>
#include <libretro.h>
#include "perflog.h"

extern retro_log_printf_t log_cb;

unsigned long long perf_time[PERF_TIMES];
unsigned long perf_count[PERF_COUNTS];

static double ms_per_tick;
static unsigned long long period_start, frame_start, last_end;
static unsigned long long frame_base[PERF_TIMES];		/* perf_time at the start of this frame */
static unsigned long long outside_this;					/* frontend time before this frame */
static unsigned long long worst, worst_part[PERF_TIMES], worst_outside;
static unsigned frames;

unsigned long long perf_ticks(void)
{
#if defined(_XBOX) || defined(_WIN32)
	LARGE_INTEGER t;
	QueryPerformanceCounter(&t);
	return (unsigned long long)t.QuadPart;
#else
	struct timespec ts;
	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned long long)ts.tv_sec * 1000000000ull + (unsigned long long)ts.tv_nsec;
#endif
}

static void perf_init(void)
{
#if defined(_XBOX) || defined(_WIN32)
	LARGE_INTEGER f;
	QueryPerformanceFrequency(&f);
	ms_per_tick = 1000.0 / (double)f.QuadPart;
#else
	ms_per_tick = 1e-6;
#endif
}

static double ms(unsigned long long ticks)
{
	return (double)ticks * ms_per_tick;
}

void perf_frame_begin(void)
{
	unsigned long long now;
	if (!ms_per_tick)
		perf_init();
	now = perf_ticks();
	outside_this = last_end ? now - last_end : 0;
	perf_time[PERF_OUTSIDE] += outside_this;
	if (!period_start)
		period_start = now;
	frame_start = now;
	memcpy(frame_base, perf_time, sizeof(frame_base));
}

void perf_frame_end(void)
{
	unsigned long long now = perf_ticks(), t = now - frame_start;
	int i;

	perf_time[PERF_FRAME] += t;
	frames++;
	if (t > worst)
	{
		worst = t;
		for (i = 0; i < PERF_TIMES; i++)
			worst_part[i] = perf_time[i] - frame_base[i];
		worst_outside = outside_this;
	}
	last_end = now;

	if (ms(now - period_start) >= 1000.0)
	{
		unsigned long long cpu3 = perf_time[PERF_CPU2] + perf_time[PERF_CPU3];
		if (log_cb)
		{
			log_cb(RETRO_LOG_ERROR, "[perf] %.2f s %u fr: core %.0f front %.0f | cpu0 %.0f cpu1 %.0f%s gpu %.0f | snd %.0f draw %.0f blit %.0f | disk %.0f (%lu)\n",
				ms(now - period_start) / 1000.0, frames, ms(perf_time[PERF_FRAME]), ms(perf_time[PERF_OUTSIDE]),
				ms(perf_time[PERF_CPU0]), ms(perf_time[PERF_CPU1]), cpu3 ? " +" : "", ms(perf_time[PERF_GPU]),
				ms(perf_time[PERF_SOUND]), ms(perf_time[PERF_DRAW]), ms(perf_time[PERF_BLIT]),
				ms(perf_time[PERF_DISK]), perf_count[PERF_N_DISK]);
			log_cb(RETRO_LOG_ERROR, "[perf] slices %lu | mips %lu/%lu blk %.0f ms run %lu int %lu fl %lu/%lu | adsp %lu blk %.0f ms int %lu fl %lu\n",
				perf_count[PERF_N_SLICES],
				perf_count[PERF_N_MIPS_BLOCKS], perf_count[PERF_N_MIPS_EVICT], ms(perf_time[PERF_MIPS_COMPILE]), perf_count[PERF_N_MIPS_RUNS], perf_count[PERF_N_MIPS_INTERP],
				perf_count[PERF_N_MIPS_FLUSH], perf_count[PERF_N_MIPS_FULL],
				perf_count[PERF_N_ADSP_BLOCKS], ms(perf_time[PERF_ADSP_COMPILE]), perf_count[PERF_N_ADSP_INTERP],
				perf_count[PERF_N_ADSP_FLUSH]);
			if (perf_count[PERF_N_GPU_WORDS] || perf_count[PERF_N_GPU_STATUS])
				log_cb(RETRO_LOG_ERROR, "[perf] gpu: %lu words written, %lu status reads, %lu data reads, %lu dma reads\n",
					perf_count[PERF_N_GPU_WORDS], perf_count[PERF_N_GPU_STATUS], perf_count[PERF_N_GPU_READS], perf_count[PERF_N_GPU_DMAREADS]);
			if (ms(worst + worst_outside) > 1000.0 / 60.0 + 1.0)
				log_cb(RETRO_LOG_ERROR, "[perf] worst frame %.1f ms: cpu0 %.1f cpu1 %.1f disk %.1f comp %.1f/%.1f draw %.1f front %.1f\n",
					ms(worst), ms(worst_part[PERF_CPU0]), ms(worst_part[PERF_CPU1]), ms(worst_part[PERF_DISK]),
					ms(worst_part[PERF_MIPS_COMPILE]), ms(worst_part[PERF_ADSP_COMPILE]), ms(worst_part[PERF_DRAW]),
					ms(worst_outside));
		}
		memset(perf_time, 0, sizeof(perf_time));
		memset(perf_count, 0, sizeof(perf_count));
		frames = 0;
		worst = worst_outside = 0;
		period_start = now;
	}
}

#else

/* ISO C forbids an empty translation unit */
typedef int perflog_unused;

#endif
