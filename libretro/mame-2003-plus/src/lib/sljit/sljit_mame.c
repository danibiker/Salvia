/***************************************************************************

    sljit_mame.c

    Builds the bundled sljit once for the recompilers in this core, on
    the hosts they support (see sljit_mame.h); empty elsewhere.

    With SLJIT_MAME_SELFTEST it also holds sljit_mame_selftest()
    (sljit_mame_selftest.c), a check of sljit on the running host.

***************************************************************************/

/* the core builds with _XOPEN_SOURCE=500, which on macOS hides MAP_ANON and
   MAP_JIT (sljit's executable memory allocator needs them): ask for the
   Darwin extensions too, before any system header */
#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE 1
#endif

#include "sljit_mame.h"

#if SLJIT_MAME_BUILD
#include "sljitLir.c"
#if defined(SLJIT_MAME_SELFTEST)
#include "sljit_mame_selftest.c"
#endif
#else
/* ISO C forbids an empty translation unit */
typedef int sljit_mame_unused;
#endif

#if defined(SLJIT_MAME_SELFTEST) && !SLJIT_MAME_BUILD
/* sljit is not built on this host: the core still links */
int sljit_mame_selftest(void (*log)(int level, const char *msg))
{
	if (log)
		log(1, "sljit selftest: sljit is not built on this host");
	return -1;
}
#endif
