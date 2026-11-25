/*
	Differential test of the MIPS III recompiler (mips3jit.c): random
	programs run by the interpreter and by the recompiler, same memory map
	as Killer Instinct (fast RAM in host-order words, a mirror, a read only
	region with wait states, a region through the memory handlers).
	Compares the registers, HI/LO, PC, the FPU registers and the memory.
	Prints a hash per test, to compare little and big-endian hosts.

	mtest [tests] [seed] [-v]
*/
#include "driver.h"
#ifdef MTEST_COV
/* one program: mips3.c here, counting the instructions the interpreter fetches */
static UINT32 interp_fetches;
static UINT64 stat_bytes, stat_insns, stat_blocks;
#define cpu_readop32(a)	(interp_fetches++, cpu_readop32_unsafe(a))
#include "cpu/mips/mips3.c"
#endif
#include "cpu/mips/mips3.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- stubs */

UINT8 *OP_ROM, *OP_RAM;
offs_t OP_MEM_MIN = 0, OP_MEM_MAX = 0xffffffff;
offs_t mem_amask = 0xffffffff;
UINT8 opcode_entry = 0;
static UINT8 lookup_zero[1 << 20];
UINT8 *readmem_lookup = lookup_zero;
int activecpu = 0;
double cycles_to_sec[MAX_CPU];
static void log_null(enum retro_log_level level, const char *fmt, ...) { (void)level; (void)fmt; }
retro_log_printf_t log_cb = log_null;

void cpu_setopbase32ledw(offs_t pc) { (void)pc; }
void cpu_setopbase32bedw(offs_t pc) { (void)pc; }
UINT64 activecpu_gettotalcycles64(void) { return 0; }
UINT64 cpunum_gettotalcycles64(int cpunum) { (void)cpunum; return 0; }
void cpu_set_irq_line(int cpunum, int irqline, int state) { (void)cpunum; (void)irqline; (void)state; }
static int dummy_timer;
mame_timer *timer_alloc(void (*callback)(int)) { (void)callback; return (mame_timer *)&dummy_timer; }
void timer_adjust(mame_timer *which, double duration, int param, double period) { (void)which; (void)duration; (void)param; (void)period; }
double timer_timeleft(mame_timer *which) { (void)which; return 1e9; }
void state_save_register_UINT8(const char *module, int instance, const char *name, UINT8 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_UINT32(const char *module, int instance, const char *name, UINT32 *val, unsigned size) { (void)module; (void)instance; (void)name; (void)val; (void)size; }
void state_save_register_int(const char *module, int instance, const char *name, int *val) { (void)module; (void)instance; (void)name; (void)val; }
void state_save_register_func_presave(void (*func)(void)) { (void)func; }
void state_save_register_func_postload(void (*func)(void)) { (void)func; }

/* ---------------------------------------------------------------- memory */

#define RAM_BASE	0x80000000
#define RAM_SIZE	0x40000
#define MIRROR_BASE	0xa0000000
#define ROM_BASE	0x9fc00000
#define ROM_SIZE	0x10000
#define SLOW_BASE	0xa0100000
#define SLOW_SIZE	0x10000
#define DATA_START	0x10000		/* in RAM: the program is below */

static data32_t ram[RAM_SIZE / 4], rom[ROM_SIZE / 4];
static UINT8 slow[SLOW_SIZE];		/* little-endian bytes */
static int slow_accesses;

/* a byte of a fast RAM word (words in host order, as the 32-bit LE bus of the core) */
#ifdef MSB_FIRST
#define HBYTE(a)	((a) ^ 3)
#else
#define HBYTE(a)	(a)
#endif

static UINT8 *slow_ptr(offs_t a)
{
	if (a - SLOW_BASE < SLOW_SIZE)
		return &slow[a - SLOW_BASE];
	return NULL;
}

static UINT8 fast_byte(offs_t a)
{
	if (a - RAM_BASE < RAM_SIZE) return ((UINT8 *)ram)[HBYTE(a - RAM_BASE)];
	if (a - MIRROR_BASE < RAM_SIZE) return ((UINT8 *)ram)[HBYTE(a - MIRROR_BASE)];
	if (a - ROM_BASE < ROM_SIZE) return ((UINT8 *)rom)[HBYTE(a - ROM_BASE)];
	return 0;
}

static UINT8 rd8(offs_t a)
{
	UINT8 *p = slow_ptr(a);
	slow_accesses++;
	return p ? *p : fast_byte(a);
}

static void wr8(offs_t a, UINT8 d)
{
	UINT8 *p = slow_ptr(a);
	slow_accesses++;
	if (p) *p = d;
	else if (a - RAM_BASE < RAM_SIZE) ((UINT8 *)ram)[HBYTE(a - RAM_BASE)] = d;
	else if (a - MIRROR_BASE < RAM_SIZE) ((UINT8 *)ram)[HBYTE(a - MIRROR_BASE)] = d;
}

data8_t cpu_readmem32ledw(offs_t a) { return rd8(a); }
data16_t cpu_readmem32ledw_word(offs_t a) { return rd8(a) | (rd8(a + 1) << 8); }
data32_t cpu_readmem32ledw_dword(offs_t a) { return rd8(a) | (rd8(a + 1) << 8) | (rd8(a + 2) << 16) | ((UINT32)rd8(a + 3) << 24); }
void cpu_writemem32ledw(offs_t a, data8_t d) { wr8(a, d); }
void cpu_writemem32ledw_word(offs_t a, data16_t d) { wr8(a, d); wr8(a + 1, d >> 8); }
void cpu_writemem32ledw_dword(offs_t a, data32_t d) { wr8(a, d); wr8(a + 1, d >> 8); wr8(a + 2, d >> 16); wr8(a + 3, d >> 24); }
data8_t cpu_readmem32bedw(offs_t a) { (void)a; abort(); return 0; }
data16_t cpu_readmem32bedw_word(offs_t a) { (void)a; abort(); return 0; }
data32_t cpu_readmem32bedw_dword(offs_t a) { (void)a; abort(); return 0; }
void cpu_writemem32bedw(offs_t a, data8_t d) { (void)a; (void)d; abort(); }
void cpu_writemem32bedw_word(offs_t a, data16_t d) { (void)a; (void)d; abort(); }
void cpu_writemem32bedw_dword(offs_t a, data32_t d) { (void)a; (void)d; abort(); }

/* ---------------------------------------------------------------- generator */

static UINT64 rng;
static UINT32 rnd(void)
{
	rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17;
	return (UINT32)(rng >> 16);
}
static int rndn(int n) { return (int)(rnd() % (UINT32)n); }

#define MAXPROG		1024
static UINT32 prog[MAXPROG];
static UINT8 target_ok[MAXPROG];
static int plen;

/* r20-r23: base pointers; r25: loop counter; r26: jump register */
static const int dests[] = { 1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,24,27,28,31 };
#define NDESTS	(int)(sizeof(dests) / sizeof(dests[0]))
static int rdest(void) { return rndn(8) ? dests[rndn(NDESTS)] : 0; }
static int rsrc(void) { return rndn(32); }

#define R(rs,rt,rd,sa,fn)	(((rs) << 21) | ((rt) << 16) | ((rd) << 11) | ((sa) << 6) | (fn))
#define I(op,rs,rt,imm)		(((UINT32)(op) << 26) | ((rs) << 21) | ((rt) << 16) | ((imm) & 0xffff))

static void emit(UINT32 op, int target) { target_ok[plen] = (UINT8)target; prog[plen++] = op; }

static UINT32 gen_mem(void)
{
	static const int loads[] = { 0x20, 0x21, 0x23, 0x24, 0x25, 0x27, 0x37, 0x22, 0x26, 0x1a, 0x1b, 0x31 };
	static const int stores[] = { 0x28, 0x29, 0x2b, 0x3f, 0x2a, 0x2e, 0x2c, 0x2d, 0x39 };
	int base = 20 + rndn(4), store = (base != 23) && rndn(2);
	int op = store ? stores[rndn(sizeof(stores) / sizeof(stores[0]))] : loads[rndn(sizeof(loads) / sizeof(loads[0]))];
	int size, off;
	switch (op)
	{
		case 0x20: case 0x24: case 0x28: case 0x22: case 0x26: case 0x2a: case 0x2e:
		case 0x1a: case 0x1b: case 0x2c: case 0x2d: size = 1; break;
		case 0x21: case 0x25: case 0x29: size = 2; break;
		case 0x37: case 0x3f: size = 8; break;
		default: size = 4; break;
	}
	off = (rndn(0x800) - 0x400) & ~(size - 1);
	if (op == 0x31 || op == 0x39)
		return I(op, base, rndn(8), off);
	return I(op, base, store ? rsrc() : rdest(), off);
}

static UINT32 gen_alu(void)
{
	static const int rfn[] = { 0x00, 0x02, 0x03, 0x04, 0x06, 0x07, 0x10, 0x11, 0x12, 0x13, 0x14, 0x16, 0x17,
		0x18, 0x19, 0x1a, 0x1b, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x2a, 0x2b,
		0x2c, 0x2d, 0x2e, 0x2f, 0x38, 0x3a, 0x3b, 0x3c, 0x3e, 0x3f };
	static const int iop[] = { 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x19 };
	int k = rndn(10);
	if (k < 6)
	{
		int fn = rfn[rndn(sizeof(rfn) / sizeof(rfn[0]))];
		int sa = (fn == 0x00 || fn == 0x02 || fn == 0x03 || fn >= 0x38) ? rndn(32) : 0;
		int rs = (fn <= 0x07 && fn != 0x04 && fn != 0x06 && fn != 0x07) ? 0 : rsrc();
		int rd = rdest();
		if (fn == 0x11 || fn == 0x13 || (fn >= 0x18 && fn <= 0x1b))
			rd = 0;
		/* ADD SUB DADD DSUB write even r0 in the interpreter (and the */
		/* recompiler): no program does it, and r0 is then not 0 */
		if (rd == 0 && (fn == 0x20 || fn == 0x22 || fn == 0x2c || fn == 0x2e))
			rd = 1;
		return R(rs, rsrc(), rd, sa, fn);
	}
	if (k < 9)
	{
		int op = iop[rndn(sizeof(iop) / sizeof(iop[0]))];
		int imm = rndn(4) ? rndn(0x10000) : (rndn(64) - 32);
		return I(op, op == 0x0f ? 0 : rsrc(), rdest(), imm);
	}
	/* FPU, single precision: MTC1 of small integers' floats is done in the */
	/* preamble; here arithmetic, compares, MTC1/MFC1 */
	switch (rndn(5))
	{
		case 0: return (0x11u << 26) | (0x10 << 21) | (rndn(8) << 16) | (rndn(8) << 11) | (rndn(8) << 6) | rndn(3);	/* ADD/SUB/MUL.S */
		case 1: return (0x11u << 26) | (0x10 << 21) | (rndn(8) << 16) | (rndn(8) << 11) | (rndn(8) << 6) | 0x07;		/* NEG.S */
		case 2: return (0x11u << 26) | (0x10 << 21) | (rndn(8) << 16) | (rndn(8) << 11) | (0x30 | (2 + rndn(14)));	/* C.cond.S */
		case 3: return (0x11u << 26) | (0x00 << 21) | (rdest() << 16) | (rndn(8) << 11);	/* MFC1 */
		default: return (0x11u << 26) | (0x10 << 21) | (rndn(8) << 16) | (rndn(8) << 11) | (rndn(8) << 6) | 0x06;	/* MOV.S */
	}
}

static UINT32 gen_simple(void)
{
	static int mode = -1;
	if (mode < 0) mode = getenv("MTEST_MIX") ? atoi(getenv("MTEST_MIX")) : 0;
	if (mode == 1) return gen_alu();
	if (mode == 2) return gen_mem();
	return rndn(3) ? gen_alu() : gen_mem();
}

static void gen_branch(int end_hint)
{
	int k = rndn(9), off = 1 + rndn(8);
	UINT32 op;
	(void)end_hint;
	switch (k)
	{
		case 0: op = I(0x04, rsrc(), rsrc(), off); break;		/* BEQ */
		case 1: op = I(0x05, rsrc(), rsrc(), off); break;		/* BNE */
		case 2: op = I(0x06 + rndn(2), rsrc(), 0, off); break;		/* BLEZ BGTZ */
		case 3: op = I(0x14 + rndn(4), rsrc(), (rndn(2) ? rsrc() : 0), off); break;	/* likely */
		case 4: op = I(0x01, rsrc(), (UINT32)(rndn(2) | (rndn(2) << 1) | (rndn(4) == 0 ? 0x10 : 0)), off); break;	/* REGIMM */
		case 5: op = (0x11u << 26) | (8 << 21) | (rndn(4) << 16) | (off & 0xffff); break;	/* BC1F/T(L) */
		case 6: op = (0x02u << 26) | (((RAM_BASE + 4 * (plen + 1 + off)) >> 2) & 0x03ffffff); break;	/* J */
		case 7: op = (0x03u << 26) | (((RAM_BASE + 4 * (plen + 1 + off)) >> 2) & 0x03ffffff); break;	/* JAL */
		default:
		{
			/* JR / JALR through r26 */
			UINT32 t = RAM_BASE + 4 * (plen + 3 + off);
			emit(I(0x0f, 0, 26, t >> 16), 1);
			emit(I(0x0d, 26, 26, t & 0xffff), 0);
			op = rndn(2) ? R(26, 0, 0, 0, 0x08) : R(26, 0, rndn(2) ? 31 : rdest(), 0, 0x09);
			emit(op, 0);		/* not a target: r26 must come from the two above */
			emit(gen_simple(), 0);
			return;
		}
	}
	emit(op, 1);
	emit(gen_simple(), 0);		/* the delay slot */
}

static void gen_loop(void)
{
	int i, n = 2 + rndn(6), start;
	emit(I(0x09, 0, 25, 1 + rndn(5)), 1);		/* ADDIU r25, r0, count */
	start = plen;
	for (i = 0; i < n; i++)
		emit(gen_simple(), i == 0);
	emit(I(0x09, 25, 25, -1), 0);
	emit(I(0x05, 25, 0, start - (plen + 1)), 0);	/* BNE r25, r0, start */
	emit(rndn(2) ? gen_simple() : 0, 0);
}

static void gen_program(int n)
{
	int i;
	plen = 0;
	/* FPU registers 0-7: floats of small integers and halves */
	for (i = 0; i < 8; i++)
	{
		static const UINT32 vals[] = { 0x3f800000, 0x40000000, 0x3f000000, 0xc0400000, 0x41200000, 0x00000000, 0x42c80000, 0xbe800000 };
		UINT32 v = vals[(i + rndn(8)) & 7];
		emit(I(0x0f, 0, 1, v >> 16), 1);
		emit((0x11u << 26) | (0x04 << 21) | (1 << 16) | (i << 11), 1);	/* MTC1 r1, fi */
	}
	while (plen < n)
	{
		int k = rndn(20);
		if (k < 2) gen_branch(n);
		else if (k < 3) gen_loop();
		else emit(gen_simple(), 1);
	}
	/* the end: the FPU registers to memory, then B . */
	for (i = 0; i < 8; i++)
		emit(I(0x39, 20, i, 0x7c0 + 4 * i), i == 0);
	emit(I(0x04, 0, 0, -1), 0);
	emit(0, 0);
	/* branch targets: out of range ones, or in a loop, go to the end */
	for (i = 0; i < plen; i++)
	{
		UINT32 op = prog[i];
		int t = -1;
		switch (op >> 26)
		{
			case 0x01: case 0x04: case 0x05: case 0x06: case 0x07:
			case 0x14: case 0x15: case 0x16: case 0x17:
				if (i >= plen - 10) break;
				if ((INT16)op < 0) break;		/* the loops */
				t = i + 1 + (INT16)op; break;
			case 0x11: if (((op >> 21) & 31) == 8) t = i + 1 + (INT16)op; break;
			case 0x02: case 0x03: t = ((op & 0x03ffffff) << 2) / 4 - (RAM_BASE & 0x0fffffff) / 4; break;
		}
		if (t >= 0 && (t >= plen || !target_ok[t]))
		{
			int end = plen - 10;
			if ((op >> 26) == 0x02 || (op >> 26) == 0x03)
				prog[i] = (op & 0xfc000000) | (((RAM_BASE + 4 * end) >> 2) & 0x03ffffff);
			else
				prog[i] = (op & 0xffff0000) | ((end - (i + 1)) & 0xffff);
		}
	}
	/* the JR targets: lui/ori pairs */
	for (i = 0; i + 1 < plen; i++)
		if ((prog[i] >> 16) == ((0x0fu << 10) | 26) && (prog[i + 1] >> 16) == ((0x0du << 10) | (26 << 5) | 26))
		{
			UINT32 t = ((prog[i] & 0xffff) << 16) | (prog[i + 1] & 0xffff);
			int ti = (int)((t - RAM_BASE) / 4);
			if (ti >= plen || !target_ok[ti])
			{
				t = RAM_BASE + 4 * (plen - 10);
				prog[i] = (prog[i] & 0xffff0000) | (t >> 16);
				prog[i + 1] = (prog[i + 1] & 0xffff0000) | (t & 0xffff);
			}
		}
}

/* ---------------------------------------------------------------- runs */

struct result
{
	UINT64 r[32], hi, lo;
	UINT32 pc, cycles, slow, sr, cause, epc, fetches;
	UINT32 ram[(RAM_SIZE - DATA_START) / 4];
	UINT8 slowmem[SLOW_SIZE];
};

static UINT64 init_regs[32];
static data32_t init_ram[RAM_SIZE / 4], init_rom[ROM_SIZE / 4];
static UINT8 init_slow[SLOW_SIZE];

static UINT64 get64(int lo, int hi) { return ((UINT64)mips3_get_reg(hi) << 32) | (UINT32)mips3_get_reg(lo); }

static void run(int jit, int cycles, struct result *res)
{
	static struct mips3_config config = { 16384, 8192 };
	int i;

	memcpy(ram, init_ram, sizeof(ram));
	memcpy(rom, init_rom, sizeof(rom));
	memcpy(slow, init_slow, sizeof(slow));
	OP_ROM = OP_RAM = (UINT8 *)ram - RAM_BASE;

	static UINT64 clean[0x2000];
	static int have_clean;

	mips3_init();
	r4600le_reset(&config);
	/* the whole state as after the first reset (the reset leaves HI, LO, */
	/* the FPU and its condition flags as they were) */
	if (!have_clean)
	{
		if (mips3_get_context(NULL) > sizeof(clean)) abort();
		mips3_get_context(clean);
		have_clean = 1;
	}
	mips3_set_context(clean);
	mips3_add_fastram(RAM_BASE, RAM_BASE + RAM_SIZE - 1, 0, ram);
	mips3_add_fastram(MIRROR_BASE, MIRROR_BASE + RAM_SIZE - 1, 0, ram);
	mips3_add_fastram_wait(ROM_BASE, ROM_BASE + ROM_SIZE - 1, 1, rom, 4);
	if (jit)
		mips3_set_jit(1);
	mips3_set_reg(MIPS3_PC, RAM_BASE);
	mips3_set_reg(MIPS3_SR, 0x20000000 | 0x00400000 | 0x04);	/* CU1, BEV, ERL */
	for (i = 1; i < 32; i++)
	{
		mips3_set_reg(MIPS3_R0LO + 3 * i, (UINT32)init_regs[i]);
		mips3_set_reg(MIPS3_R0HI + 3 * i, (UINT32)(init_regs[i] >> 32));
	}
	slow_accesses = 0;
#ifdef MTEST_COV
	interp_fetches = 0;
#endif
	if (getenv("MTEST_TRACE") && !jit)
	{
		int n = 0, left = cycles;
		while (left > 0 && n++ < atoi(getenv("MTEST_TRACE")))
		{
			UINT32 pc = mips3_get_reg(MIPS3_PC);
			printf("  %08x %08x r26 %08x r31 %08x\n", pc, (pc - RAM_BASE < RAM_SIZE) ? ram[(pc - RAM_BASE) / 4] : 0, mips3_get_reg(MIPS3_R26LO), mips3_get_reg(MIPS3_R31LO));
			if (pc - RAM_BASE >= RAM_SIZE) break;
			left -= mips3_execute(1);
		}
		res->cycles = cycles - left;
	}
	else
	res->cycles = mips3_execute(cycles);
	for (i = 0; i < 32; i++)
		res->r[i] = get64(MIPS3_R0LO + 3 * i, MIPS3_R0HI + 3 * i);
	res->hi = get64(MIPS3_HILO, MIPS3_HIHI);
	res->lo = get64(MIPS3_LOLO, MIPS3_LOHI);
	res->pc = mips3_get_reg(MIPS3_PC);
	res->slow = slow_accesses;
#ifdef MTEST_COV
	res->fetches = interp_fetches;
	if (jit) { stat_bytes += jit_stat_bytes; stat_insns += jit_stat_insns; stat_blocks += jit_stat_blocks; }
#endif
	res->sr = mips3_get_reg(MIPS3_SR);
	res->cause = mips3_get_reg(MIPS3_CAUSE);
	res->epc = mips3_get_reg(MIPS3_EPC);
	/* the memory, in MIPS byte order */
	for (i = 0; i < (RAM_SIZE - DATA_START) / 4; i++)
	{
		UINT32 a = DATA_START + 4 * i;
		res->ram[i] = fast_byte(RAM_BASE + a) | (fast_byte(RAM_BASE + a + 1) << 8) | (fast_byte(RAM_BASE + a + 2) << 16) | ((UINT32)fast_byte(RAM_BASE + a + 3) << 24);
	}
	memcpy(res->slowmem, slow, sizeof(slow));
	mips3_set_jit(0);
}

static UINT32 hash(const void *p, size_t n, UINT32 h)
{
	const UINT8 *b = p;
	while (n--) h = (h ^ *b++) * 16777619u;
	return h;
}

/* values, not their bytes in memory: the same on every host */
static UINT32 hashv(UINT64 v, int bytes, UINT32 h)
{
	while (bytes--) { h = (h ^ (UINT8)v) * 16777619u; v >>= 8; }
	return h;
}

static struct result ri, rj;

int main(int argc, char **argv)
{
	int tests = argc > 1 ? atoi(argv[1]) : 200;
	UINT64 seed = argc > 2 ? strtoull(argv[2], NULL, 0) : 1;
	int verbose = argc > 3, t, fails = 0, i;
#ifdef MTEST_COV
	UINT64 tot_i = 0, tot_j = 0;
#endif

	setvbuf(stdout, NULL, _IOLBF, 0);

	printf("mips3 jit test: %s, jit %s, %d tests\n",
#ifdef MSB_FIRST
		"big-endian",
#else
		"little-endian",
#endif
		mips3_jit_available() ? "available" : "NOT available", tests);
	for (t = 0; t < tests; t++)
	{
		int cycles, bad = 0;
		UINT32 h;
		rng = seed * 0x9e3779b97f4a7c15ull + (UINT64)t * 0x2545f4914f6cdd1dull + 1;
		for (i = 0; i < 16; i++) rnd();
		gen_program(40 + rndn(300));
		/* registers: random, half of them sign-extended 32-bit values */
		for (i = 0; i < 32; i++)
		{
			UINT64 v = ((UINT64)rnd() << 32) | rnd();
			if (rndn(2)) v = (UINT64)(INT64)(INT32)v;
			if (rndn(4) == 0) v = (UINT64)(INT64)(rndn(16) - 8);
			init_regs[i] = i ? v : 0;
		}
		init_regs[20] = RAM_BASE + 0x11000;
		init_regs[21] = MIRROR_BASE + 0x12000;
		init_regs[22] = SLOW_BASE + 0x8000;
		init_regs[23] = ROM_BASE + 0x8000;
		for (i = 20; i < 24; i++) init_regs[i] = (UINT64)(INT64)(INT32)init_regs[i];
		for (i = 0; i < RAM_SIZE / 4; i++) init_ram[i] = rnd();
		for (i = 0; i < ROM_SIZE / 4; i++) init_rom[i] = rnd();
		for (i = 0; i < SLOW_SIZE; i++) init_slow[i] = (UINT8)rnd();
		for (i = 0; i < plen; i++) init_ram[i] = prog[i];
		cycles = 200 + rndn(20000);

		if (getenv("MTEST_ONLY") && atoi(getenv("MTEST_ONLY")) != t)
			continue;
		if (getenv("MTEST_ONLY"))
		{
			for (i = 0; i < plen; i++)
				printf("%08x: %08x\n", RAM_BASE + 4 * i, prog[i]);
		}
		if (getenv("MTEST_ONLY") && !getenv("MTEST_NOBISECT"))
		{
			/* the first cycle count where they differ */
			int lo = 0, hi = cycles, c;
			while (hi - lo > 1)
			{
				c = (lo + hi) / 2;
				run(0, c, &ri);
				run(1, c, &rj);
				if (memcmp(ri.r, rj.r, sizeof(ri.r)) || ri.hi != rj.hi || ri.lo != rj.lo || ri.pc != rj.pc || memcmp(ri.ram, rj.ram, sizeof(ri.ram)))
					hi = c;
				else
					lo = c;
			}
			run(0, lo, &ri);
			printf("same up to %d cycles: interp pc %08x; at %d:\n", lo, ri.pc, hi);
			cycles = hi;
		}
		run(0, cycles, &ri);
		run(1, cycles, &rj);
#ifdef MTEST_COV
		tot_i += ri.fetches;
		tot_j += rj.fetches;
#endif

		if (memcmp(ri.r, rj.r, sizeof(ri.r)) || ri.hi != rj.hi || ri.lo != rj.lo || ri.pc != rj.pc)
			bad |= 1;
		if (memcmp(ri.ram, rj.ram, sizeof(ri.ram)) || memcmp(ri.slowmem, rj.slowmem, sizeof(ri.slowmem)))
			bad |= 2;
		if (ri.cycles != rj.cycles)
			bad |= 4;
		h = 2166136261u;
		for (i = 0; i < 32; i++) h = hashv(ri.r[i], 8, h);
		h = hashv(ri.hi, 8, h); h = hashv(ri.lo, 8, h); h = hashv(ri.pc, 4, h); h = hashv(ri.cycles, 4, h);
		for (i = 0; i < (RAM_SIZE - DATA_START) / 4; i++) h = hashv(ri.ram[i], 4, h);
		h = hash(ri.slowmem, sizeof(ri.slowmem), h);
		if ((ri.sr | rj.sr) & 2)
			printf("   exception: interp sr %08x cause %08x epc %08x, jit sr %08x cause %08x epc %08x\n", ri.sr, ri.cause, ri.epc, rj.sr, rj.cause, rj.epc);
		printf("test %4d: len %4d cycles %6d pc %08x slow %5u/%5u hash %08x%s\n", t, plen, cycles, ri.pc, ri.slow, rj.slow, h,
			bad ? (bad & 1 ? " REGS DIFFER" : bad & 2 ? " MEMORY DIFFERS" : " CYCLES DIFFER") : "");
		if (bad)
		{
			fails++;
			if (verbose || fails <= 3)
			{
				for (i = 0; i < 32; i++)
					if (ri.r[i] != rj.r[i])
						printf("   r%-2d interp %016llx jit %016llx\n", i, (unsigned long long)ri.r[i], (unsigned long long)rj.r[i]);
				if (ri.hi != rj.hi) printf("   hi interp %016llx jit %016llx\n", (unsigned long long)ri.hi, (unsigned long long)rj.hi);
				if (ri.lo != rj.lo) printf("   lo interp %016llx jit %016llx\n", (unsigned long long)ri.lo, (unsigned long long)rj.lo);
				if (ri.pc != rj.pc) printf("   pc interp %08x jit %08x\n", ri.pc, rj.pc);
				for (i = 0; i < (RAM_SIZE - DATA_START) / 4; i++)
					if (ri.ram[i] != rj.ram[i])
					{
						printf("   ram %08x interp %08x jit %08x\n", RAM_BASE + DATA_START + 4 * i, ri.ram[i], rj.ram[i]);
						break;
					}
				for (i = 0; i < SLOW_SIZE; i++)
					if (ri.slowmem[i] != rj.slowmem[i])
					{
						printf("   slow %08x interp %02x jit %02x\n", SLOW_BASE + i, ri.slowmem[i], rj.slowmem[i]);
						break;
					}
			}
		}
	}
#ifdef MTEST_COV
	printf("instructions the interpreter ran: %llu without the recompiler, %llu with it\n", (unsigned long long)tot_i, (unsigned long long)tot_j);
	printf("translated: %llu blocks, %llu instructions, %llu bytes (%.1f bytes per instruction)\n", (unsigned long long)stat_blocks, (unsigned long long)stat_insns, (unsigned long long)stat_bytes, stat_insns ? (double)stat_bytes / stat_insns : 0.0);
#endif
	printf("%d of %d tests differ\n", fails, tests);
	return fails != 0;
}
