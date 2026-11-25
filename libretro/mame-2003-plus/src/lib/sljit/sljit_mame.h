/***************************************************************************

    sljit_mame.h

    Configuration of the bundled sljit for the recompilers in this core
    (MIPS III in mips3jit.c, PSX CPU in psxjit.c). sljit itself is built
    once, in sljit_mame.c.

    SLJIT_MAME_SUPPORTED is 1 on the hosts the recompilers support:
    little-endian x86 and ARM, 64-bit (x86-64, AArch64) and 32-bit (x86,
    ARMv6/ARMv7/Thumb-2), except on systems that forbid or restrict
    run-time code generation or have no mmap (3DS, PS Vita). Elsewhere it
    is 0 and sljit is not built.

    SLJIT_MAME_BUILD is 1 where sljit itself is built: where the
    recompilers run, and on the Xbox 360 when the core is built with
    SLJIT_MAME_XBOX_JIT or SLJIT_MAME_SELFTEST. There sljit uses its
    PowerPC 64 back end with 32-bit pointers (SLJIT_PPC_64_ILP32): the
    Xenon runs 64-bit code, and the C pointers of the XDK are 32 bits.
    SLJIT_MAME_SUPPORTED stays 0 there: of the recompilers, only the two
    below handle a big-endian host. SLJIT_MAME_SELFTEST adds
    sljit_mame_selftest() (sljit_mame_selftest.c), which the core runs
    once at start.

    SLJIT_MAME_BE_RECOMPILERS is 1 where the recompilers ported to
    big-endian hosts run there: MIPS III (mips3jit.c) and ADSP-2100
    (adsp2100jit.c), for Killer Instinct. On the Xbox 360 with
    SLJIT_MAME_XBOX_JIT; and with SLJIT_MAME_TEST_BE_HOST, in the test
    programs that run them on a big-endian PowerPC 64 Linux (qemu).

***************************************************************************/

#ifndef SLJIT_MAME_H
#define SLJIT_MAME_H

#if defined(__APPLE__)
#include <TargetConditionals.h>
#endif
#if defined(IOS) || defined(__IOS__) || (defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE) || \
	defined(__SWITCH__) || defined(HAVE_LIBNX) || defined(_XBOX) || defined(__WINRT__)
#define SLJIT_MAME_NO_JIT
#endif
/* consoles whose C library has no mmap/pthreads (sljit's executable memory
   allocator needs them): 3DS (devkitARM), PS Vita (VitaSDK) */
#if defined(_3DS) || defined(ARM11) || defined(VITA) || defined(__vita__) || defined(__psp2__)
#define SLJIT_MAME_NO_JIT
#endif
/* ARM before v6 (Miyoo, ARMv5TE): sljit's ARM back end emits ARMv6 code */
#if defined(__arm__) && ( (defined(__ARM_ARCH) && __ARM_ARCH < 6) || \
	defined(__ARM_ARCH_4__) || defined(__ARM_ARCH_4T__) || defined(__ARM_ARCH_5__) || \
	defined(__ARM_ARCH_5T__) || defined(__ARM_ARCH_5E__) || defined(__ARM_ARCH_5TE__) || \
	defined(__ARM_ARCH_5TEJ__) )
#define SLJIT_MAME_NO_JIT
#endif
/* MSVC before 2013 (the 2003-2010 lanes): no recompiler, the interpreter is used */
#if defined(_MSC_VER) && _MSC_VER < 1800
#define SLJIT_MAME_NO_JIT
#endif

#if !defined(SLJIT_MAME_NO_JIT) && \
	(defined(__x86_64__) || defined(_M_X64) || defined(__aarch64__) || defined(_M_ARM64) || \
	 defined(__i386__) || defined(_M_IX86) || defined(__arm__) || defined(_M_ARM)) && \
	!defined(__ARMEB__) && \
	!(defined(__BYTE_ORDER__) && __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__) && \
	!defined(MSB_FIRST)
#define SLJIT_MAME_SUPPORTED	1
#else
#define SLJIT_MAME_SUPPORTED	0
#endif

/* Xbox 360: sljit for the self test, and for the recompilers ported to
   big-endian hosts with SLJIT_MAME_XBOX_JIT */
#if defined(_XBOX) && !defined(_M_IX86) && (defined(SLJIT_MAME_XBOX_JIT) || defined(SLJIT_MAME_SELFTEST))
#define SLJIT_MAME_XBOX360		1
#else
#define SLJIT_MAME_XBOX360		0
#endif

/* test programs on a big-endian PowerPC 64 Linux */
#if defined(SLJIT_MAME_TEST_BE_HOST) && (defined(__powerpc64__) || defined(__ppc64__))
#define SLJIT_MAME_TEST_BE		1
#else
#define SLJIT_MAME_TEST_BE		0
#endif

#if (SLJIT_MAME_XBOX360 && defined(SLJIT_MAME_XBOX_JIT)) || SLJIT_MAME_TEST_BE
#define SLJIT_MAME_BE_RECOMPILERS	1
#else
#define SLJIT_MAME_BE_RECOMPILERS	0
#endif

#if SLJIT_MAME_SUPPORTED || SLJIT_MAME_XBOX360 || SLJIT_MAME_TEST_BE
#define SLJIT_MAME_BUILD		1
#else
#define SLJIT_MAME_BUILD		0
#endif

#if SLJIT_MAME_BUILD

#if SLJIT_MAME_XBOX360
/* PowerPC 64 code, 32-bit C pointers (sljitConfigInternal.h) */
#define SLJIT_CONFIG_PPC_64		1
#define SLJIT_PPC_64_ILP32		1
/* the recompilers run on the emulation thread only */
#define SLJIT_SINGLE_THREADED	1
/* no sljit stacks (mmap/VirtualAlloc based), the recompilers use none */
#define SLJIT_UTIL_STACK		0
#else
#define SLJIT_CONFIG_AUTO		1
#endif

#ifndef SLJIT_DEBUG
#define SLJIT_DEBUG				0
#endif
#define SLJIT_VERBOSE			0
#include "sljitLir.h"
#endif

#endif /* SLJIT_MAME_H */
