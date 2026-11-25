/***************************************************************************

    perflog.h

    Optional time measurements (build with MAME_PERF_LOG): where the time
    of each second goes, written to the log once a second at the error
    level (frontends that drop the other levels while a game runs still
    show it). Without MAME_PERF_LOG the macros are empty.

    Times are inclusive: a CPU's time holds what its memory handlers do
    (the disk reads of the IDE controller, the recompiler compiling).

***************************************************************************/

#ifndef PERFLOG_H
#define PERFLOG_H

#if defined(MAME_PERF_LOG)

enum
{
	PERF_FRAME,			/* in retro_run */
	PERF_OUTSIDE,		/* between two retro_run: the frontend */
	PERF_CPU0, PERF_CPU1, PERF_CPU2, PERF_CPU3,	/* executing each CPU (the 4th and up together) */
	PERF_SOUND,			/* sound_update */
	PERF_DRAW,			/* draw_screen: the driver's video update */
	PERF_BLIT,			/* update_video_and_audio */
	PERF_DISK,			/* hard disk hunks read and decompressed */
	PERF_GPU,			/* PSX GPU commands (drawing), inside a CPU's time */
	PERF_MIPS_COMPILE,	/* MIPS III recompiler compiling, flushing */
	PERF_ADSP_COMPILE,	/* ADSP-2100 recompiler compiling, flushing */
	PERF_TIMES
};

enum
{
	PERF_N_SLICES,		/* timeslices (CPU executions) */
	PERF_N_DISK,		/* hunks read */
	PERF_N_MIPS_BLOCKS,	/* MIPS blocks compiled */
	PERF_N_MIPS_INTERP,	/* MIPS instructions run by the interpreter */
	PERF_N_MIPS_RUNS,	/* MIPS blocks entered from the dispatcher (not chained) */
	PERF_N_MIPS_EVICT,	/* MIPS blocks compiled over the translation of another address */
	PERF_N_MIPS_FLUSH,	/* all MIPS translations dropped: by a write over code */
	PERF_N_MIPS_FULL,	/* ... because the executable memory was full */
	PERF_N_ADSP_BLOCKS,	/* ADSP blocks compiled */
	PERF_N_ADSP_INTERP,	/* ADSP instructions run by the interpreter (with the recompiler on) */
	PERF_N_ADSP_FLUSH,	/* all ADSP translations dropped */
	PERF_N_GPU_WORDS,	/* PSX GPU: command words written (port and DMA) */
	PERF_N_GPU_STATUS,	/* status register reads */
	PERF_N_GPU_READS,	/* data port reads (VRAM to the CPU) */
	PERF_N_GPU_DMAREADS,	/* DMA reads from the GPU (VRAM to RAM), in calls */
	PERF_COUNTS
};

extern unsigned long long perf_time[PERF_TIMES];
extern unsigned long perf_count[PERF_COUNTS];
unsigned long long perf_ticks(void);
void perf_frame_begin(void);
void perf_frame_end(void);

#define PERF_DECL(var)			unsigned long long var;
#define PERF_START(var)			((var) = perf_ticks())
#define PERF_STOP(slot, var)	(perf_time[slot] += perf_ticks() - (var))
#define PERF_COUNT(n, k)		(perf_count[n] += (k))

#else

#define PERF_DECL(var)
#define PERF_START(var)			((void)0)
#define PERF_STOP(slot, var)	((void)0)
#define PERF_COUNT(n, k)		((void)0)

#endif

#endif /* PERFLOG_H */
