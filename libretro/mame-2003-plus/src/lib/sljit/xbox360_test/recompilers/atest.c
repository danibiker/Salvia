/*
	Differential test of the ADSP-2100 recompiler (adsp2100jit.c) on an
	ADSP-2105: random program memory run by the interpreter and by the
	recompiler. Data memory: RAM through direct pointers (0000-37ff), the
	rest through the handlers (3800-38ff marked free of side effects).
	Compares every register, the cycles, data and program memory; prints
	a hash per test, to compare little and big-endian hosts.

	atest [tests] [seed]
*/
#include "driver.h"
#include "cpu/adsp2100/adsp2100.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

/* ---------------------------------------------------------------- stubs */

UINT8 *OP_ROM, *OP_RAM;
offs_t OP_MEM_MIN = 0, OP_MEM_MAX = 0xffffffff;
offs_t mem_amask = 0xffffffff;
UINT8 opcode_entry = 0;
static UINT8 lookup_zero[1 << 20];
UINT8 *readmem_lookup = lookup_zero;
int activecpu = 0;
static void log_null(enum retro_log_level level, const char *fmt, ...) { (void)level; (void)fmt; }
retro_log_printf_t log_cb = log_null;
void state_save_register_UINT8(const char *module, int instance, const char *name, UINT8 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_INT8(const char *module, int instance, const char *name, INT8 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_UINT16(const char *module, int instance, const char *name, UINT16 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_INT16(const char *module, int instance, const char *name, INT16 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_UINT32(const char *module, int instance, const char *name, UINT32 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_INT32(const char *module, int instance, const char *name, INT32 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_int(const char *module, int instance, const char *name, int *val) { (void)module; (void)instance; (void)name; (void)val; }
void state_save_register_func_presave(void (*func)(void)) { (void)func; }
void state_save_register_func_postload(void (*func)(void)) { (void)func; }

/* ---------------------------------------------------------------- memory */

/* data words (host order), then program words (32 bits, host order); the */
/* cores index program memory with I as it is (real programs keep it in */
/* range, random ones do not): 4 GB more of address space, mapped afresh */
/* for each run */
#define REGION_MAP	((size_t)0x100000000ull + 0x100000)
static UINT8 *region;
static UINT8 init_region[ADSP2100_SIZE];
static int handler_accesses;
#define DM(a)	(*(UINT16 *)&region[ADSP2100_DATA_OFFSET + ((a) & 0x3fff) * 2])
#define PM(a)	(*(UINT32 *)&region[ADSP2100_PGM_OFFSET + ((a) & 0x3fff) * 4])

UINT8 *memory_region(int num) { (void)num; return region; }
size_t memory_region_length(int num) { (void)num; return ADSP2100_SIZE; }
void *memory_get_read_ptr(int cpunum, offs_t offset) { (void)cpunum; return offset < 0x3800 * 2 ? &region[offset] : NULL; }
void *memory_get_write_ptr(int cpunum, offs_t offset) { (void)cpunum; return offset < 0x3800 * 2 ? &region[offset] : NULL; }
data16_t cpu_readmem17lew_word(offs_t offset) { handler_accesses++; return DM(offset >> 1); }
void cpu_writemem17lew_word(offs_t offset, data16_t data) { handler_accesses++; DM(offset >> 1) = data; }

/* ---------------------------------------------------------------- runs */

static UINT64 rng;
static UINT32 rnd(void)
{
	rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
	return (UINT32)(rng >> 16);
}

#define NREGS	ADSP2100_SR1_SEC
struct result
{
	UINT32 reg[NREGS + 1];
	int cycles, handler;
	UINT16 dm[0x4000];
	UINT32 pm[0x4000];
};

static UINT32 init_reg[NREGS + 1];

/*
	The DAG registers stay in their circular buffers (I, M and L are only
	set before the run, and every L is nonzero): the cores address program
	memory with I as it is, and real programs keep it in range.
*/
static UINT32 sanitize(UINT32 w)
{
	UINT32 cls = w >> 16;
	if (cls >= 0x30 && cls <= 0x3f)			/* load non-data register immediate */
		w = (w & 0x0fffff) | 0x400000;		/* load data register immediate */
	else if (cls >= 0x80 && cls <= 0x9f)	/* data memory read/write, direct address: group 0 */
		w &= ~0x0c0000;
	else if (cls == 0x0d)					/* register moves: to group 0 */
		w &= ~0x000c00;
	return w;
}

static void run(int jit, int cycles, struct result *res)
{
	static UINT64 clean[0x4000];
	static int have_clean;
	int i;

	if (region)
		munmap(region, REGION_MAP);
	region = mmap(NULL, REGION_MAP, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
	if (region == MAP_FAILED) { perror("mmap"); exit(1); }
	memcpy(region, init_region, sizeof(init_region));
	OP_ROM = OP_RAM = region;
	adsp2105_init();
	adsp2105_reset(NULL);
	if (!have_clean)
	{
		if (adsp2105_get_context(NULL) > sizeof(clean)) abort();
		adsp2105_get_context(clean);
		have_clean = 1;
	}
	adsp2105_set_context(clean);
	for (i = 1; i <= NREGS; i++)
		if (i != ADSP2100_PCSP && i != ADSP2100_CNTRSP && i != ADSP2100_STATSP && i != ADSP2100_LOOPSP &&
			i != ADSP2100_IRQSTATE0 && i != ADSP2100_IRQSTATE1 && i != ADSP2100_IRQSTATE2 && i != ADSP2100_IRQSTATE3 &&
			i != ADSP2100_FLAGIN && i != ADSP2100_FLAGOUT && i != ADSP2100_IMASK && i != ADSP2100_ICNTL)
			adsp2105_set_reg(i, init_reg[i]);
	if (jit)
	{
		adsp2100_set_jit(1);
		adsp2100_jit_pure_read(0x3800, 0x38ff);
	}
	handler_accesses = 0;
	res->cycles = adsp2105_execute(cycles);
	res->handler = handler_accesses;
	for (i = 1; i <= NREGS; i++)
		res->reg[i] = adsp2105_get_reg(i);
	for (i = 0; i < 0x4000; i++)
	{
		res->dm[i] = DM(i);
		res->pm[i] = PM(i) & 0xffffff;
	}
	adsp2100_set_jit(0);
}

static UINT32 hashv(UINT32 v, int bytes, UINT32 h)
{
	while (bytes--) { h = (h ^ (UINT8)v) * 16777619u; v >>= 8; }
	return h;
}

static struct result ri, rj;

int main(int argc, char **argv)
{
	int tests = argc > 1 ? atoi(argv[1]) : 200;
	UINT64 seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 1;
	int t, i, fails = 0;

	setvbuf(stdout, NULL, _IOLBF, 0);
	printf("adsp2100 jit test: %s, jit %s, %d tests\n",
#ifdef MSB_FIRST
		"big-endian",
#else
		"little-endian",
#endif
		adsp2100_jit_available() ? "available" : "NOT available", tests);
	for (t = 0; t < tests; t++)
	{
		int cycles, bad = 0;
		UINT32 h;
		rng = seed * 0x9e3779b97f4a7c15ull + (UINT64)t * 0x2545f4914f6cdd1dull + 1;
		for (i = 0; i < 16; i++) rnd();
		if (getenv("ATEST_ONLY") && atoi(getenv("ATEST_ONLY")) != t)
			continue;
		for (i = 0; i < 0x4000; i++)
		{
			*(UINT16 *)&init_region[i * 2] = (UINT16)rnd();
			/* the program: random words, most of them in the classes */
			/* the recompiler does in native code (data moves, ALU/MAC) */
			{
				UINT32 w = rnd() & 0xffffff, k = rnd() % 8;
				if (k < 3) w = (w & 0x0fffff) | (0x60 + (rnd() % 0x20)) << 16;	/* ALU/MAC with data memory */
				else if (k < 4) w = (w & 0x00ffff) | (0x80 + (rnd() % 0x20)) << 16;	/* data memory moves */
				else if (k < 5) w = (w & 0x0fffff) | (0x20 + (rnd() % 0x20)) << 16;	/* ALU/MAC */
				else if (k < 6) w = (w & 0x00ffff) | (0x40 + (rnd() % 0x10)) << 16;	/* loads of registers */
				*(UINT32 *)&init_region[ADSP2100_PGM_OFFSET + i * 4] = getenv("ATEST_SANE") ? sanitize(w) : w;
			}
		}
		for (i = 1; i <= NREGS; i++)
			init_reg[i] = rnd() & 0xffff;
		for (i = 0; i < 8; i++)
		{
			init_reg[ADSP2100_I0 + i] = 0x100 + rnd() % 0x3d00;
			init_reg[ADSP2100_L0 + i] = 8 + rnd() % 0xf8;
			init_reg[ADSP2100_M0 + i] = (rnd() % 9) - 4;
		}
		init_reg[ADSP2100_PC] = rnd() & 0x3fff;
		init_reg[ADSP2100_MSTAT] &= 0x7f;
		cycles = 100 + rnd() % 20000;
		if (getenv("ATEST_CYCLES")) cycles = atoi(getenv("ATEST_CYCLES"));

		run(0, cycles, &ri);
		run(1, cycles, &rj);

		for (i = 1; i <= NREGS; i++)
			if (ri.reg[i] != rj.reg[i]) bad |= 1;
		if (memcmp(ri.dm, rj.dm, sizeof(ri.dm)) || memcmp(ri.pm, rj.pm, sizeof(ri.pm))) bad |= 2;
		if (ri.cycles != rj.cycles) bad |= 4;
		h = 2166136261u;
		for (i = 1; i <= NREGS; i++) h = hashv(ri.reg[i], 4, h);
		h = hashv(ri.cycles, 4, h);
		for (i = 0; i < 0x4000; i++) { h = hashv(ri.dm[i], 2, h); h = hashv(ri.pm[i], 3, h); }
		printf("test %4d: cycles %6d pc %04x handlers %6d/%6d hash %08x%s\n", t, cycles, ri.reg[ADSP2100_PC], ri.handler, rj.handler, h,
			bad ? (bad & 1 ? " REGS DIFFER" : bad & 2 ? " MEMORY DIFFERS" : " CYCLES DIFFER") : "");
		if (getenv("ATEST_DUMP"))
		{
			for (i = 1; i <= NREGS; i++) printf("   reg %2d %08x\n", i, ri.reg[i]);
			for (i = 0; i < 0x4000; i++) printf("   dm %04x %04x\n", i, ri.dm[i]);
			for (i = 0; i < 0x4000; i++) printf("   pm %04x %06x\n", i, ri.pm[i]);
		}
		if (bad)
		{
			fails++;
			if (fails <= 5)
			{
				for (i = 1; i <= NREGS; i++)
					if (ri.reg[i] != rj.reg[i])
						printf("   reg %2d interp %08x jit %08x\n", i, ri.reg[i], rj.reg[i]);
				for (i = 0; i < 0x4000; i++)
					if (ri.dm[i] != rj.dm[i]) { printf("   dm %04x interp %04x jit %04x\n", i, ri.dm[i], rj.dm[i]); break; }
				for (i = 0; i < 0x4000; i++)
					if (ri.pm[i] != rj.pm[i]) { printf("   pm %04x interp %06x jit %06x\n", i, ri.pm[i], rj.pm[i]); break; }
				if (ri.cycles != rj.cycles) printf("   cycles interp %d jit %d\n", ri.cycles, rj.cycles);
			}
		}
	}
	printf("%d of %d tests differ\n", fails, tests);
	return fails != 0;
}
