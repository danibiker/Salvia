/***************************************************************************

    sljit_mame_selftest.c

    A self test of the bundled sljit on the host that runs the core: it
    compiles small functions, runs them and checks what they do. It was
    written for the Xbox 360 back end (PowerPC 64 code, 32-bit pointers:
    SLJIT_PPC_64_ILP32), and it runs anywhere sljit is built.

    Included by sljit_mame.c when SLJIT_MAME_SELFTEST is defined; the core
    runs it once from retro_init (mame2003.c).

        int sljit_mame_selftest(sljit_mame_selftest_log log);

    returns the number of failed checks, and reports every check through
    log (level 0 information, 1 failure). It uses no C library function,
    so the same file runs in a test program without one.

    What it covers:
    - executable memory and instruction cache flush (a function runs)
    - arguments and return values of the three kinds (32-bit, word,
      pointer), between C and the compiled code, both ways
    - saved registers, and the C code's registers around the compiled code
    - C globals and functions above 0x80000000 (the core's image is
      there), reached through absolute addresses, SLJIT_IMM, SLJIT_MOV_P
      and function pointers loaded from memory
    - tables of C pointers indexed with SLJIT_POINTER_SHIFT
    - a stack frame larger than 32 KiB
    - an entry point in the middle of the code (sljit_get_label_addr)
    - 64-bit and 32-bit arithmetic and flags; it also tells whether the
      CPU runs in 32-bit mode (the 64-bit zero flag then only sees the
      low 32 bits)

***************************************************************************/

typedef void (*sljit_mame_selftest_log)(int level, const char *msg);

/* An address as the recompilers write it: a plain cast (sign extended by
   MSVC for a 32-bit pointer). A test program on a 64-bit host defines it
   to sign extend the low 32 bits the same way. */
#ifndef ST_PTR
#define ST_PTR(p) ((sljit_sw)(p))
#endif

static sljit_mame_selftest_log st_log;
static int st_failures;
static int st_checks;

/* a tiny formatter: no sprintf in the test program */
static char st_buf[160];
static int st_len;

static void st_reset(void) { st_len = 0; st_buf[0] = 0; }

static void st_str(const char *s)
{
	while (*s && st_len < (int)sizeof(st_buf) - 1)
		st_buf[st_len++] = *s++;
	st_buf[st_len] = 0;
}

static void st_hex(sljit_uw v, int digits)
{
	static const char hex[] = "0123456789abcdef";
	char tmp[17];
	int i;

	for (i = digits - 1; i >= 0; i--) {
		tmp[i] = hex[v & 0xf];
		v >>= 4;
	}
	tmp[digits] = 0;
	st_str("0x");
	st_str(tmp);
}

static void st_word(sljit_uw v)
{
	st_hex(v, (int)sizeof(sljit_uw) * 2);
}

static void st_flush(int level)
{
	if (st_log)
		st_log(level, st_buf);
	st_reset();
}

static void st_check(const char *name, sljit_uw got, sljit_uw expected)
{
	st_checks++;
	st_reset();
	if (got == expected) {
		st_str("sljit selftest ok:   ");
		st_str(name);
		st_flush(0);
		return;
	}
	st_failures++;
	st_str("sljit selftest FAIL: ");
	st_str(name);
	st_str(" got ");
	st_word(got);
	st_str(" expected ");
	st_word(expected);
	st_flush(1);
}

static void st_info(const char *name, sljit_uw value)
{
	st_reset();
	st_str("sljit selftest info: ");
	st_str(name);
	st_str(" ");
	st_word(value);
	st_flush(0);
}

static void st_fail(const char *name)
{
	st_checks++;
	st_failures++;
	st_reset();
	st_str("sljit selftest FAIL: ");
	st_str(name);
	st_flush(1);
}

/* ----------------------------------------------------------------------
   C side: globals and helpers (in the core's image, above 0x80000000 on
   the Xbox 360)
---------------------------------------------------------------------- */

static sljit_u32 st_u32_a = 0x11111111;
static sljit_u32 st_u32_b = 0x22222222;
static sljit_u32 st_u32_c = 0x33333333;
static sljit_sw st_word_var;
static sljit_u32 st_u32_var;
typedef sljit_u32 (SLJIT_FUNC *st_fn_u32_2)(sljit_u32, sljit_u32);

/* C pointers in memory, as the compiled code sees them: pointer sized
   (4 bytes on the Xbox 360). Kept as integers so that a test program on a
   64-bit host can lay them out as the console does. */
#if (defined SLJIT_PPC_64_ILP32 && SLJIT_PPC_64_ILP32)
typedef sljit_u32 st_cptr;
#else
typedef sljit_uw st_cptr;
#endif
#define ST_CPTR(p) ((st_cptr)(size_t)(p))

static st_cptr st_ptr_table[3];

struct st_ops
{
	sljit_u32 pad;
	st_cptr fn;		/* a C function pointer in memory */
	st_cptr ptr;	/* a C data pointer in memory */
};

static struct st_ops st_ops_var;
static sljit_s32 st_c_calls;

static sljit_u32 SLJIT_FUNC st_c_mix(sljit_u32 a, sljit_u32 b)
{
	st_c_calls++;
	return a * 3 + b;
}

static sljit_sw SLJIT_FUNC st_c_word(sljit_sw a, sljit_sw b)
{
	st_c_calls++;
	return a - b;
}

static sljit_u32 SLJIT_FUNC st_c_ptr(sljit_u32 *p, sljit_u32 add)
{
	st_c_calls++;
	return *p + add;
}

/* called from the compiled code, calls compiled code again */
static void *st_reenter_code;

static sljit_u32 SLJIT_FUNC st_c_reenter(sljit_u32 a, sljit_u32 b)
{
	st_c_calls++;
	return ((st_fn_u32_2)st_reenter_code)(a + 1, b + 1);
}

/* ----------------------------------------------------------------------
   compile helpers
---------------------------------------------------------------------- */

static void *st_finish(struct sljit_compiler *C, const char *name)
{
	void *code;

	if (sljit_get_compiler_error(C) != SLJIT_SUCCESS) {
		st_reset();
		st_str("sljit selftest FAIL: ");
		st_str(name);
		st_str(" compile error ");
		st_word((sljit_uw)sljit_get_compiler_error(C));
		st_checks++;
		st_failures++;
		st_flush(1);
		sljit_free_compiler(C);
		return NULL;
	}

	code = sljit_generate_code(C, 0, NULL);
	sljit_free_compiler(C);
	if (!code) {
		st_reset();
		st_str("sljit selftest FAIL: ");
		st_str(name);
		st_str(" no executable memory");
		st_checks++;
		st_failures++;
		st_flush(1);
	}
	return code;
}

/* ----------------------------------------------------------------------
   the tests
---------------------------------------------------------------------- */

/* 1. return a constant: executable memory and cache flush */
static void st_test_const(void)
{
	typedef sljit_u32 (SLJIT_FUNC *fn_t)(void);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;

	if (!C) { st_fail("create compiler"); return; }
	sljit_emit_enter(C, 0, SLJIT_ARGS0(32), 1, 0, 0);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, 0x12345678);
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
	code = st_finish(C, "constant");
	if (!code) return;

	st_info("code address", SLJIT_PTR_UW(code));
	st_check("constant", ((fn_t)code)(), 0x12345678);
	sljit_free_code(code, NULL);
}

/* 2. word arguments and result (sljit_sw, 64 bits on the Xbox 360) */
static void st_test_word_args(void)
{
	typedef sljit_sw (SLJIT_FUNC *fn_t)(sljit_sw, sljit_sw, sljit_sw);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;
	sljit_sw r;

	if (!C) { st_fail("create compiler"); return; }
	/* (a + b) - c, then 64-bit shifts */
	sljit_emit_enter(C, 0, SLJIT_ARGS3(W, W, W, W), 3, 3, 0);
	sljit_emit_op2(C, SLJIT_ADD, SLJIT_R0, 0, SLJIT_S0, 0, SLJIT_S1, 0);
	sljit_emit_op2(C, SLJIT_SUB, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_S2, 0);
	sljit_emit_return(C, SLJIT_MOV, SLJIT_R0, 0);
	code = st_finish(C, "word args");
	if (!code) return;

	r = ((fn_t)code)(SLJIT_W(0x100000000), SLJIT_W(0x2345), 0x45);
	st_check("word args (64-bit values)", (sljit_uw)r, (sljit_uw)SLJIT_W(0x100002300));
	r = ((fn_t)code)(-5, 2, 1);
	st_check("word args (negative)", (sljit_uw)r, (sljit_uw)(sljit_sw)-4);
	sljit_free_code(code, NULL);
}

/* 3. the saved registers of the compiled code, and the C code's registers
      around it: the compiled function fills every saved register, calls C,
      and checks they kept their values */
static void st_test_saved_regs(void)
{
	typedef sljit_sw (SLJIT_FUNC *fn_t)(sljit_sw);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	struct sljit_jump *bad[SLJIT_NUMBER_OF_SAVED_REGISTERS];
	struct sljit_jump *done;
	struct sljit_label *fail;
	void *code;
	sljit_s32 i, n = SLJIT_NUMBER_OF_SAVED_REGISTERS;
	sljit_sw r;
	volatile sljit_sw keep1 = SLJIT_W(0x1122334455667788), keep2 = SLJIT_W(0x0123456789abcdef);
	sljit_sw k1, k2, k3;

	if (!C) { st_fail("create compiler"); return; }
	if (n > 10) n = 10;	/* enough for the check, and every back end has 10 */
	sljit_emit_enter(C, 0, SLJIT_ARGS1(W, W), 3, n, 0);

	/* S0 holds the argument; fill the others with 64-bit patterns */
	for (i = 1; i < n; i++)
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_S(i), 0, SLJIT_IMM, (sljit_sw)(SLJIT_W(0x5a5a000000000000) + (i << 8) + i));

	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, 7);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, 5);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(32, 32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(st_c_mix));

	for (i = 1; i < n; i++)
		bad[i] = sljit_emit_cmp(C, SLJIT_NOT_EQUAL, SLJIT_S(i), 0, SLJIT_IMM, (sljit_sw)(SLJIT_W(0x5a5a000000000000) + (i << 8) + i));

	/* result: argument + C result (26) */
	sljit_emit_op2(C, SLJIT_ADD, SLJIT_R0, 0, SLJIT_S0, 0, SLJIT_R0, 0);
	done = sljit_emit_jump(C, SLJIT_JUMP);
	fail = sljit_emit_label(C);
	for (i = 1; i < n; i++)
		sljit_set_label(bad[i], fail);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, -1);
	sljit_set_label(done, sljit_emit_label(C));
	sljit_emit_return(C, SLJIT_MOV, SLJIT_R0, 0);
	code = st_finish(C, "saved registers");
	if (!code) return;

	k1 = keep1;
	k2 = keep2;
	k3 = k1 ^ k2;
	r = ((fn_t)code)(SLJIT_W(0x7000000000));
	st_check("saved registers of the compiled code", (sljit_uw)r, (sljit_uw)(SLJIT_W(0x7000000000) + 26));
	/* k1..k3 likely sit in the caller's non-volatile registers */
	st_check("caller registers kept (1)", (sljit_uw)k1, (sljit_uw)SLJIT_W(0x1122334455667788));
	st_check("caller registers kept (2)", (sljit_uw)k2, (sljit_uw)SLJIT_W(0x0123456789abcdef));
	st_check("caller registers kept (3)", (sljit_uw)k3, (sljit_uw)(SLJIT_W(0x1122334455667788) ^ SLJIT_W(0x0123456789abcdef)));
	sljit_free_code(code, NULL);
}

/* 4. globals above 0x80000000: absolute addresses and SLJIT_IMM addresses
      written with plain casts, as the recompilers write them (MSVC sign
      extends them) */
static void st_test_globals(void)
{
	typedef void (SLJIT_FUNC *fn_t)(void);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;

	if (!C) { st_fail("create compiler"); return; }
	st_info("global address", SLJIT_PTR_UW(&st_word_var));
	st_info("function address", SLJIT_FUNC_UADDR(st_c_mix));

	sljit_emit_enter(C, 0, SLJIT_ARGS0V(), 2, 0, 0);
	/* MEM0: absolute address */
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_MEM0(), ST_PTR(&st_word_var), SLJIT_IMM, (sljit_sw)SLJIT_W(0x0102030405060708));
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM0(), ST_PTR(&st_u32_b));
	/* SLJIT_MOV_P of an address, then MEM1 */
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R1, 0, SLJIT_IMM, ST_PTR(&st_u32_var));
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_R1), 0, SLJIT_R0, 0);
	sljit_emit_return_void(C);
	code = st_finish(C, "globals");
	if (!code) return;

	st_word_var = 0;
	st_u32_var = 0;
	((fn_t)code)();
	st_check("global through absolute address (MEM0)", (sljit_uw)st_word_var, (sljit_uw)SLJIT_W(0x0102030405060708));
	st_check("global through SLJIT_MOV_P address", st_u32_var, 0x22222223);
	sljit_free_code(code, NULL);
}

/* 5. C pointers in memory: a table indexed with SLJIT_POINTER_SHIFT, a
      data pointer and a function pointer in a struct */
static void st_test_pointers(void)
{
	typedef sljit_u32 (SLJIT_FUNC *fn_t)(sljit_u32);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;

	if (!C) { st_fail("create compiler"); return; }
	st_ptr_table[0] = ST_CPTR(&st_u32_a);
	st_ptr_table[1] = ST_CPTR(&st_u32_b);
	st_ptr_table[2] = ST_CPTR(&st_u32_c);
	st_ops_var.pad = 0xdeadbeef;
	st_ops_var.fn = ST_CPTR(st_c_mix);
	st_ops_var.ptr = ST_CPTR(&st_u32_c);

	sljit_emit_enter(C, 0, SLJIT_ARGS1(32, 32), 3, 2, 0);
	/* S1 = st_ptr_table[index][0] */
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R1, 0, SLJIT_IMM, ST_PTR(st_ptr_table));
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R2, 0, SLJIT_MEM2(SLJIT_R1, SLJIT_S0), SLJIT_POINTER_SHIFT);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_S1, 0, SLJIT_MEM1(SLJIT_R2), 0);
	/* R0 = *st_ops_var.ptr */
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R2, 0, SLJIT_MEM0(), ST_PTR(&st_ops_var.ptr));
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_R2), 0);
	/* st_ops_var.fn(R0, S1) through the pointer in memory */
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_S1, 0);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R2, 0, SLJIT_IMM, ST_PTR(&st_ops_var));
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(32, 32, 32), SLJIT_MEM1(SLJIT_R2), SLJIT_OFFSETOF(struct st_ops, fn));
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
	code = st_finish(C, "pointers");
	if (!code) return;

	/* 0x33333333 * 3 + st_ptr_table[i][0] */
	st_check("pointer table [1] and function pointer in memory", ((fn_t)code)(1), (sljit_u32)(0x33333333u * 3 + 0x22222222u));
	st_check("pointer table [2]", ((fn_t)code)(2), (sljit_u32)(0x33333333u * 3 + 0x33333333u));
	sljit_free_code(code, NULL);
}

/* 6. pointer and word arguments to C, and C calling back into compiled
      code from a call made by compiled code */
static void st_test_calls(void)
{
	typedef sljit_u32 (SLJIT_FUNC *fn_t)(sljit_u32, sljit_u32);
	struct sljit_compiler *C;
	void *inner, *outer;
	sljit_s32 calls;

	/* inner: a * 2 + b */
	C = sljit_create_compiler(NULL);
	if (!C) { st_fail("create compiler"); return; }
	sljit_emit_enter(C, 0, SLJIT_ARGS2(32, 32_R, 32_R), 2, 0, 0);
	sljit_emit_op2(C, SLJIT_SHL32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
	inner = st_finish(C, "inner");
	if (!inner) return;
	st_reenter_code = inner;

	/* outer: st_c_reenter(a, b) + st_c_ptr(&st_u32_a, 1) + (sljit_u32)st_c_word(100, 1) */
	C = sljit_create_compiler(NULL);
	if (!C) { st_fail("create compiler"); sljit_free_code(inner, NULL); return; }
	sljit_emit_enter(C, 0, SLJIT_ARGS2(32, 32_R, 32_R), 2, 1, 0);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(32, 32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(st_c_reenter));
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_S0, 0, SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV_P, SLJIT_R0, 0, SLJIT_IMM, ST_PTR(&st_u32_a));
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(32, P, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(st_c_ptr));
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_S0, 0, SLJIT_S0, 0, SLJIT_R0, 0);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, 100);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(W, W, W), SLJIT_IMM, SLJIT_FUNC_ADDR(st_c_word));
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_S0, 0, SLJIT_R0, 0);
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
	outer = st_finish(C, "outer");
	if (!outer) { sljit_free_code(inner, NULL); return; }

	calls = st_c_calls;
	/* (4 * 2 + 6) + (0x11111111 + 1) + 99 */
	st_check("calls between C and compiled code", ((fn_t)outer)(3, 5), (sljit_u32)(14 + 0x11111112u + 99));
	st_check("number of C calls", (sljit_uw)(st_c_calls - calls), 3);
	sljit_free_code(outer, NULL);
	sljit_free_code(inner, NULL);
}

/* 7. a frame larger than 32 KiB (the other prologue and epilogue) */
static void st_test_big_frame(void)
{
	typedef sljit_u32 (SLJIT_FUNC *fn_t)(sljit_u32);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;

	if (!C) { st_fail("create compiler"); return; }
	sljit_emit_enter(C, 0, SLJIT_ARGS1(32, 32), 2, 3, 0x9000);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_S1, 0, SLJIT_IMM, (sljit_sw)SLJIT_W(0x1234567800000000));
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_SP), 0, SLJIT_S0, 0);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_MEM1(SLJIT_SP), 0x8ff0, SLJIT_IMM, 0x55);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, 2);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_icall(C, SLJIT_CALL, SLJIT_ARGS2(32, 32, 32), SLJIT_IMM, SLJIT_FUNC_ADDR(st_c_mix));
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_SP), 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_MEM1(SLJIT_SP), 0x8ff0);
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
	code = st_finish(C, "big frame");
	if (!code) return;

	/* 7 + 1000 + 0x55 */
	st_check("frame larger than 32 KiB", ((fn_t)code)(1000), 7 + 1000 + 0x55);
	sljit_free_code(code, NULL);
}

/* 8. a second entry point in the code, called through its label address */
static void st_test_entry_label(void)
{
	typedef sljit_u32 (SLJIT_FUNC *fn_t)(sljit_u32);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	struct sljit_label *entry;
	void *code;
	sljit_uw entry_addr;

	if (!C) { st_fail("create compiler"); return; }
	sljit_emit_enter(C, 0, SLJIT_ARGS1(32, 32_R), 1, 0, 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 1);
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
	entry = sljit_emit_label(C);
	sljit_emit_enter(C, 0, SLJIT_ARGS1(32, 32_R), 1, 0, 0);
	sljit_emit_op2(C, SLJIT_ADD32, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_IMM, 100);
	sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
	code = st_finish(C, "entry label");
	if (!code) return;

	entry_addr = sljit_get_label_addr(entry);
	st_check("first entry", ((fn_t)code)(1), 2);
	st_check("label entry", ((fn_t)(size_t)entry_addr)(1), 101);
#if (defined SLJIT_PPC_64_ILP32 && SLJIT_PPC_64_ILP32)
	st_check("label address is zero extended", entry_addr >> 32, 0);
#endif
	sljit_free_code(code, NULL);
}

/* 9. arithmetic and flags, 64 and 32 bits */
static void st_test_flags(void)
{
	typedef sljit_sw (SLJIT_FUNC *fn_t)(sljit_sw);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;
	sljit_sw r;

	if (!C) { st_fail("create compiler"); return; }
	/* bit 0: 64-bit AND is zero, bit 1: 32-bit AND is zero, bit 2: 64-bit compare less (signed),
	   bits 8..: (sljit_s32)arg sign extended + 1 */
	sljit_emit_enter(C, 0, SLJIT_ARGS1(W, W), 3, 1, 0);
	sljit_emit_op2u(C, SLJIT_AND | SLJIT_SET_Z, SLJIT_S0, 0, SLJIT_S0, 0);
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_ZERO);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R2, 0, SLJIT_S0, 0);
	sljit_emit_op2u(C, SLJIT_AND32 | SLJIT_SET_Z, SLJIT_R2, 0, SLJIT_R2, 0);
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_ZERO);
	sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_OR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_SIG_LESS, SLJIT_S0, 0, SLJIT_IMM, 0);
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_SIG_LESS);
	sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 2);
	sljit_emit_op2(C, SLJIT_OR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_op1(C, SLJIT_MOV_S32, SLJIT_R1, 0, SLJIT_S0, 0);
	sljit_emit_op2(C, SLJIT_ADD, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 8);
	sljit_emit_op2(C, SLJIT_OR, SLJIT_R0, 0, SLJIT_R0, 0, SLJIT_R1, 0);
	sljit_emit_return(C, SLJIT_MOV, SLJIT_R0, 0);
	code = st_finish(C, "flags");
	if (!code) return;

	r = ((fn_t)code)(SLJIT_W(0x100000000));
	st_check("64-bit zero flag of 0x100000000", (sljit_uw)(r & 1), 0);
	st_check("32-bit zero flag of 0x100000000", (sljit_uw)((r >> 1) & 1), 1);
	st_check("64-bit signed less of 0x100000000", (sljit_uw)((r >> 2) & 1), 0);
	st_check("SLJIT_MOV_S32 of 0x100000000", (sljit_uw)(r >> 8), 1);

	r = ((fn_t)code)(SLJIT_W(0xffffffff));
	st_check("flags of 0xffffffff", (sljit_uw)(r & 7), 0);
	st_check("SLJIT_MOV_S32 of 0xffffffff", (sljit_uw)(r >> 8), 0);

	r = ((fn_t)code)(-2);
	st_check("flags of -2", (sljit_uw)(r & 7), 4);
	sljit_free_code(code, NULL);
}

/* 10. many functions, freed and compiled again (the allocator) */
static void st_test_allocator(void)
{
	typedef sljit_u32 (SLJIT_FUNC *fn_t)(void);
	void *codes[64];
	struct sljit_compiler *C;
	sljit_s32 round, i, bad = 0;

	for (round = 0; round < 4; round++) {
		for (i = 0; i < 64; i++) {
			C = sljit_create_compiler(NULL);
			if (!C) { st_fail("create compiler"); return; }
			sljit_emit_enter(C, 0, SLJIT_ARGS0(32), 1, 0, 0x100);
			sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_IMM, round * 1000 + i);
			sljit_emit_return(C, SLJIT_MOV32, SLJIT_R0, 0);
			codes[i] = sljit_generate_code(C, 0, NULL);
			sljit_free_compiler(C);
		}
		for (i = 0; i < 64; i++) {
			if (!codes[i] || ((fn_t)codes[i])() != (sljit_u32)(round * 1000 + i))
				bad++;
			if (codes[i])
				sljit_free_code(codes[i], NULL);
		}
	}
	st_check("256 functions compiled, run and freed", (sljit_uw)bad, 0);
}

/* 11. 64-bit constants (the instruction sequences that load them) */
static void st_test_constants(void)
{
	typedef sljit_sw (SLJIT_FUNC *fn_t)(void);
	static const sljit_uw values[] = {
		0, 1, 0x7fff, 0x8000, 0xffff, 0x10000, 0x7fffffff, 0x80000000, 0xffffffff,
		SLJIT_W(0x100000000), SLJIT_W(0x12345678), SLJIT_W(0x84000000), SLJIT_W(0x0000800000000000),
		SLJIT_W(0x0000ffff00000000), SLJIT_W(0x00007fffffff0000), SLJIT_W(0x123456789abcdef0),
		SLJIT_W(0x8000000000000000), SLJIT_W(0xffffffff00000000), SLJIT_W(0xffff000000000000),
		SLJIT_W(0xfffffffffffffffe), SLJIT_W(0xffffffff80000000), SLJIT_W(0xffffffff7fffffff),
		SLJIT_W(0x0001000000000001), SLJIT_W(0x00ff00ff00ff00ff), SLJIT_W(0x7fffffffffffffff),
		SLJIT_W(0x0000000100008000), SLJIT_W(0xfedcba9876543210), SLJIT_W(0x0000123400005678)
	};
	struct sljit_compiler *C;
	void *code;
	sljit_s32 i, bad = 0, n = (sljit_s32)(sizeof(values) / sizeof(values[0]));

	for (i = 0; i < n; i++) {
		C = sljit_create_compiler(NULL);
		if (!C) { st_fail("create compiler"); return; }
		sljit_emit_enter(C, 0, SLJIT_ARGS0(W), 1, 0, 0);
		sljit_emit_op1(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_IMM, (sljit_sw)values[i]);
		sljit_emit_return(C, SLJIT_MOV, SLJIT_R0, 0);
		code = sljit_generate_code(C, 0, NULL);
		sljit_free_compiler(C);
		if (!code || (sljit_uw)((fn_t)code)() != values[i]) {
			bad++;
			st_reset();
			st_str("sljit selftest FAIL: constant ");
			st_word(values[i]);
			st_flush(1);
		}
		if (code)
			sljit_free_code(code, NULL);
	}
	st_check("64-bit constants", (sljit_uw)bad, 0);
}

#if (defined SLJIT_CONFIG_PPC_64 && SLJIT_CONFIG_PPC_64)
/* 12. the mode of the CPU: a raw "and." of 0x100000000 sets CR0[EQ] only in
       32-bit mode (MSR[SF]=0), where the record forms see the low 32 bits */
static void st_test_cpu_mode(void)
{
	typedef sljit_sw (SLJIT_FUNC *fn_t)(void);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;
	sljit_u32 ins;
	sljit_s32 r0, r1;

	if (!C) { st_fail("create compiler"); return; }
	sljit_emit_enter(C, 0, SLJIT_ARGS0(W), 2, 0, 0);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R1, 0, SLJIT_IMM, (sljit_sw)SLJIT_W(0x100000000));
	r0 = sljit_get_register_index(SLJIT_GP_REGISTER, SLJIT_R0);
	r1 = sljit_get_register_index(SLJIT_GP_REGISTER, SLJIT_R1);
	/* and. r0, r1, r1 */
	ins = 0x7c000039u | ((sljit_u32)r1 << 21) | ((sljit_u32)r0 << 16) | ((sljit_u32)r1 << 11);
	sljit_emit_op_custom(C, &ins, sizeof(ins));
	sljit_set_current_flags(C, SLJIT_SET_Z);
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R0, 0, SLJIT_ZERO);
	sljit_emit_return(C, SLJIT_MOV, SLJIT_R0, 0);
	code = st_finish(C, "cpu mode");
	if (!code) return;

	st_reset();
	if (((fn_t)code)())
		st_str("sljit selftest info: the CPU runs in 32-bit mode (MSR[SF]=0)");
	else
		st_str("sljit selftest info: the CPU runs in 64-bit mode (MSR[SF]=1)");
#if (defined SLJIT_PPC_64_32BIT_MODE && SLJIT_PPC_64_32BIT_MODE)
	st_str(", code generated for the 32-bit mode");
#else
	st_str(", code generated for the 64-bit mode");
#endif
	st_flush(0);
	sljit_free_code(code, NULL);
}
#endif

/* 13. flags: overflow and carry of 32-bit operations, zero of 64-bit ones.
       f(a, b) returns bit 0: ADD32 overflow, 1: SUB32 overflow, 2: ADD32 carry,
       3: SUB32 carry (borrow), 4: ADDC32 of the ADD32 carry, 5: 64-bit SUB
       zero, 6: 64-bit SHL by 0 zero, 7: 64-bit XOR with 0 zero, 8: 64-bit
       LSHR by 0 zero */
static void st_test_flags2(void)
{
	typedef sljit_sw (SLJIT_FUNC *fn_t)(sljit_sw, sljit_sw);
	struct sljit_compiler *C = sljit_create_compiler(NULL);
	void *code;
	sljit_sw bit;

	if (!C) { st_fail("create compiler"); return; }
	sljit_emit_enter(C, 0, SLJIT_ARGS2(W, W, W), 4, 2, 0);
	sljit_emit_op1(C, SLJIT_MOV, SLJIT_R3, 0, SLJIT_IMM, 0);

#define ST_FLAG_TO_BIT(type, bitno) \
	sljit_emit_op_flags(C, SLJIT_MOV, SLJIT_R1, 0, (type)); \
	sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, (bitno)); \
	sljit_emit_op2(C, SLJIT_OR, SLJIT_R3, 0, SLJIT_R3, 0, SLJIT_R1, 0)

	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R0, 0, SLJIT_S0, 0);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R2, 0, SLJIT_S1, 0);
	sljit_emit_op2u(C, SLJIT_ADD32 | SLJIT_SET_OVERFLOW, SLJIT_R0, 0, SLJIT_R2, 0);
	ST_FLAG_TO_BIT(SLJIT_OVERFLOW, 0);
	sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_OVERFLOW, SLJIT_R0, 0, SLJIT_R2, 0);
	ST_FLAG_TO_BIT(SLJIT_OVERFLOW, 1);
	sljit_emit_op2u(C, SLJIT_ADD32 | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R2, 0);
	ST_FLAG_TO_BIT(SLJIT_CARRY, 2);
	sljit_emit_op2u(C, SLJIT_SUB32 | SLJIT_SET_CARRY, SLJIT_R0, 0, SLJIT_R2, 0);
	ST_FLAG_TO_BIT(SLJIT_CARRY, 3);
	sljit_emit_op2(C, SLJIT_ADD32 | SLJIT_SET_CARRY, SLJIT_R1, 0, SLJIT_R0, 0, SLJIT_R2, 0);
	sljit_emit_op1(C, SLJIT_MOV32, SLJIT_R1, 0, SLJIT_IMM, 0);
	sljit_emit_op2(C, SLJIT_ADDC32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_R1, 0);
	sljit_emit_op2(C, SLJIT_AND32, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 1);
	sljit_emit_op1(C, SLJIT_MOV_U32, SLJIT_R1, 0, SLJIT_R1, 0);
	sljit_emit_op2(C, SLJIT_SHL, SLJIT_R1, 0, SLJIT_R1, 0, SLJIT_IMM, 4);
	sljit_emit_op2(C, SLJIT_OR, SLJIT_R3, 0, SLJIT_R3, 0, SLJIT_R1, 0);

	sljit_emit_op2u(C, SLJIT_SUB | SLJIT_SET_Z, SLJIT_S0, 0, SLJIT_S1, 0);
	ST_FLAG_TO_BIT(SLJIT_ZERO, 5);
	sljit_emit_op2(C, SLJIT_SHL | SLJIT_SET_Z, SLJIT_R2, 0, SLJIT_S0, 0, SLJIT_IMM, 0);
	ST_FLAG_TO_BIT(SLJIT_ZERO, 6);
	sljit_emit_op2(C, SLJIT_XOR | SLJIT_SET_Z, SLJIT_R2, 0, SLJIT_S0, 0, SLJIT_IMM, 0);
	ST_FLAG_TO_BIT(SLJIT_ZERO, 7);
	sljit_emit_op2(C, SLJIT_LSHR | SLJIT_SET_Z, SLJIT_R2, 0, SLJIT_S0, 0, SLJIT_IMM, 0);
	ST_FLAG_TO_BIT(SLJIT_ZERO, 8);
#undef ST_FLAG_TO_BIT

	sljit_emit_return(C, SLJIT_MOV, SLJIT_R3, 0);
	code = st_finish(C, "flags 2");
	if (!code) return;

	/* 0x7fffffff + 1: ADD32 overflow; 0x7fffffff - 1: nothing */
	bit = ((fn_t)code)(0x7fffffff, 1);
	st_check("ADD32 overflow of 0x7fffffff + 1", (sljit_uw)(bit & 1), 1);
	st_check("SUB32 overflow of 0x7fffffff - 1", (sljit_uw)((bit >> 1) & 1), 0);
	/* 0x80000000 - 1: SUB32 overflow */
	bit = ((fn_t)code)((sljit_sw)SLJIT_W(0x80000000), 1);
	st_check("SUB32 overflow of 0x80000000 - 1", (sljit_uw)((bit >> 1) & 1), 1);
	st_check("ADD32 overflow of 0x80000000 + 1", (sljit_uw)(bit & 1), 0);
	/* 0xffffffff + 1: carry; 0 - 1: borrow */
	bit = ((fn_t)code)((sljit_sw)SLJIT_W(0xffffffff), 1);
	st_check("ADD32 carry of 0xffffffff + 1", (sljit_uw)((bit >> 2) & 1), 1);
	st_check("ADDC32 of that carry", (sljit_uw)((bit >> 4) & 1), 1);
	st_check("SUB32 carry of 0xffffffff - 1", (sljit_uw)((bit >> 3) & 1), 0);
	bit = ((fn_t)code)(0, 1);
	st_check("SUB32 carry (borrow) of 0 - 1", (sljit_uw)((bit >> 3) & 1), 1);
	st_check("ADD32 carry of 0 + 1", (sljit_uw)((bit >> 2) & 1), 0);
	st_check("ADDC32 without carry", (sljit_uw)((bit >> 4) & 1), 0);
	/* 64 bits: 0x100000000 is not zero, 0x100000000 - 0x100000000 is */
	bit = ((fn_t)code)((sljit_sw)SLJIT_W(0x100000000), 0);
	st_check("64-bit zero flags of 0x100000000 (SUB, SHL, XOR, LSHR)", (sljit_uw)((bit >> 5) & 0xf), 0);
	bit = ((fn_t)code)((sljit_sw)SLJIT_W(0x100000000), (sljit_sw)SLJIT_W(0x100000000));
	st_check("64-bit SUB zero of equal values", (sljit_uw)((bit >> 5) & 1), 1);
	sljit_free_code(code, NULL);
}

int sljit_mame_selftest(sljit_mame_selftest_log log)
{
	st_log = log;
	st_failures = 0;
	st_checks = 0;

	st_reset();
	st_str("sljit selftest: ");
	st_str(sljit_get_platform_name());
#if (defined SLJIT_PPC_64_ILP32 && SLJIT_PPC_64_ILP32)
	st_str(", 32-bit pointers");
#endif
	st_flush(0);

#if !defined(SLJIT_MAME_SELFTEST_HOST)
	/* on the console, the pointers of the C code are what the test lays out */
	st_check("size of a C pointer", (sljit_uw)sizeof(void *), (sljit_uw)sizeof(st_cptr));
#endif

	st_test_const();
	if (st_failures) {
		st_reset();
		st_str("sljit selftest: the first function failed, the rest is skipped");
		st_flush(1);
		return st_failures;
	}
	st_test_word_args();
	st_test_saved_regs();
	st_test_globals();
	st_test_pointers();
	st_test_calls();
	st_test_big_frame();
	st_test_entry_label();
#if (defined SLJIT_CONFIG_PPC_64 && SLJIT_CONFIG_PPC_64)
	st_test_cpu_mode();
#endif
	st_test_flags();
	st_test_flags2();
	st_test_allocator();
	st_test_constants();

	st_reset();
	st_str("sljit selftest: ");
	st_word((sljit_uw)(st_checks - st_failures));
	st_str(" ok, ");
	st_word((sljit_uw)st_failures);
	st_str(" failed");
	st_flush(st_failures ? 1 : 0);
	return st_failures;
}
