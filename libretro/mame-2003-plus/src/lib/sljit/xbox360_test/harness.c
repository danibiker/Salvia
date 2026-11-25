/* Freestanding test program for qemu-ppc64 (big-endian, ELFv2, 64-bit mode):
   sljit's PowerPC 64 back end in its Xbox 360 mode (32-bit pointers). The
   image is linked at 0x84000000 like the core's DLL on the console, and the
   executable memory is mapped at 0x90000000 and up. */
#include <stddef.h>


static long sys3(long n, long a, long b, long c)
{
	register long r0 __asm__("r0") = n;
	register long r3 __asm__("r3") = a;
	register long r4 __asm__("r4") = b;
	register long r5 __asm__("r5") = c;
	__asm__ volatile ("sc\n\tbns+ 1f\n\tneg %1,%1\n1:"
		: "+r"(r0), "+r"(r3), "+r"(r4), "+r"(r5)
		: : "cr0", "memory", "r6", "r7", "r8", "r9", "r10", "r11", "r12", "ctr");
	return r3;
}

static long sys6(long n, long a, long b, long c, long d, long e, long f)
{
	register long r0 __asm__("r0") = n;
	register long r3 __asm__("r3") = a;
	register long r4 __asm__("r4") = b;
	register long r5 __asm__("r5") = c;
	register long r6 __asm__("r6") = d;
	register long r7 __asm__("r7") = e;
	register long r8 __asm__("r8") = f;
	__asm__ volatile ("sc\n\tbns+ 1f\n\tneg %1,%1\n1:"
		: "+r"(r0), "+r"(r3), "+r"(r4), "+r"(r5), "+r"(r6), "+r"(r7), "+r"(r8)
		: : "cr0", "memory", "r9", "r10", "r11", "r12", "ctr");
	return r3;
}

void h_exit(int code) { sys3(234, code, 0, 0); for (;;) ; }

size_t strlen(const char *s) { size_t n = 0; while (s[n]) n++; return n; }
void *memcpy(void *d, const void *s, size_t n) { char *dd = d; const char *ss = s; while (n--) *dd++ = *ss++; return d; }
void *memmove(void *d, const void *s, size_t n) { char *dd = d; const char *ss = s; if (dd < ss) while (n--) *dd++ = *ss++; else { dd += n; ss += n; while (n--) *--dd = *--ss; } return d; }
void *memset(void *d, int c, size_t n) { char *dd = d; while (n--) *dd++ = (char)c; return d; }
int memcmp(const void *a, const void *b, size_t n) { const unsigned char *x = a, *y = b; for (; n; n--, x++, y++) if (*x != *y) return *x - *y; return 0; }

void h_puts(const char *s) { sys3(4, 1, (long)s, (long)strlen(s)); sys3(4, 1, (long)"\n", 1); }

/* malloc: bump allocator over an anonymous mapping, free keeps nothing */
static char *heap, *heap_end;
void *malloc(size_t n)
{
	char *p;
	if (!heap) {
		heap = (char *)sys6(90, 0, 64 << 20, 3, 0x22, -1, 0);	/* mmap rw, private|anon */
		heap_end = heap + (64 << 20);
	}
	n = (n + 15) & ~(size_t)15;
	if (heap + n > heap_end) return 0;
	p = heap; heap += n;
	return p;
}
void free(void *p) { (void)p; }

/* executable chunks at 0x90000000 and up (MAP_FIXED_NOREPLACE) */
static unsigned long next_chunk = 0x90000000ul;
void *sljit_xbox_test_alloc_chunk(unsigned long size)
{
	long p = sys6(90, (long)next_chunk, (long)size, 7, 0x22 | 0x100000, -1, 0);
	if (p < 0 && p > -4096) { h_puts("harness: mmap of a chunk failed"); return 0; }
	next_chunk += (size + 0xffff) & ~0xfffful;
	return (void *)p;
}
void sljit_xbox_test_free_chunk(void *chunk, unsigned long size) { sys3(91, (long)chunk, (long)size, 0); }

void h_assert_fail(const char *file, int line)
{
	char num[16]; int i = 15; num[i] = 0;
	do { num[--i] = (char)('0' + line % 10); line /= 10; } while (line);
	sys3(4, 1, (long)"SLJIT ASSERT FAILED: ", 21);
	sys3(4, 1, (long)file, (long)strlen(file));
	sys3(4, 1, (long)":", 1);
	h_puts(num + i);
	h_exit(99);
}

static void h_log(int level, const char *msg) { (void)level; h_puts(msg); }

#include "sljit_mame.h"
#include "sljitLir.c"
#include "sljit_mame_selftest.c"

int h_main(void)
{
	int fails = sljit_mame_selftest(h_log);
	return fails;
}

__asm__(
"	.section \".text\"\n"
"	.globl _start\n"
"	.type _start,@function\n"
"_start:\n"
"	lis 12,h_main@highest\n"
"	ori 12,12,h_main@higher\n"
"	rldicr 12,12,32,31\n"
"	oris 12,12,h_main@h\n"
"	ori 12,12,h_main@l\n"
"	mtctr 12\n"
"	clrrdi 1,1,4\n"
"	stdu 1,-128(1)\n"
"	bctrl\n"
"	lis 12,h_exit@highest\n"
"	ori 12,12,h_exit@higher\n"
"	rldicr 12,12,32,31\n"
"	oris 12,12,h_exit@h\n"
"	ori 12,12,h_exit@l\n"
"	mtctr 12\n"
"	bctrl\n"
);
