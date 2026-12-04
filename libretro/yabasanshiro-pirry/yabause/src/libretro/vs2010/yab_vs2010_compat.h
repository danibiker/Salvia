/*  Copyright 2026 the yabause / YabaSanshiro authors

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.
*/

/*
 * Forced-include header (/FI) for the Visual Studio 2010 builds of the
 * libretro core: Win32 (VS2010) and Xbox 360 (XDK, VS2010-based compiler).
 *
 * VS2010 compiles C as C89 (plus Microsoft extensions) and has no C++11
 * threading library. This header only fills the gaps that every file
 * needs; the thread/atomic/time helpers live in yab_port.h, which the
 * files that need them include explicitly.
 */
#ifndef YAB_VS2010_COMPAT_H
#define YAB_VS2010_COMPAT_H

#if defined(_MSC_VER)

/* Core version string. Defined here and not in the project: a quoted value
   in <PreprocessorDefinitions> does not survive the VS2010 command line. */
#ifndef VERSION
#define VERSION "2.5.1"
#endif

/* snprintf, strcasecmp, roundf, va_copy, PATH_MAX, mkdir, ssize_t ... */
#include <compat/msvc.h>

#ifndef __cplusplus
/* C89 mode: no 'inline' keyword */
#ifndef inline
#define inline __inline
#endif
#endif

#ifndef __func__
#define __func__ __FUNCTION__
#endif

/* old names that are not in every CRT (the XDK has no oldnames.lib) */
#ifndef stricmp
#define stricmp _stricmp
#endif
#ifndef strnicmp
#define strnicmp _strnicmp
#endif
/* same arguments as POSIX strtok_r */
#ifndef strtok_r
#define strtok_r strtok_s
#endif

/* struct timespec and clock_gettime (POSIX; MSVC has timespec from 2015 on).
   clock_gettime is implemented in yab_vs2010_port.c. */
#include <time.h>
#if _MSC_VER < 1900 && !defined(_TIMESPEC_DEFINED)
#define _TIMESPEC_DEFINED
struct timespec
{
   time_t tv_sec;
   long tv_nsec;
};
#endif
#ifndef CLOCK_REALTIME
#define CLOCK_REALTIME  0
#define CLOCK_MONOTONIC 1
typedef int clockid_t;
#ifdef __cplusplus
extern "C"
#endif
int clock_gettime(clockid_t clk_id, struct timespec *tp);
#endif

/* Warnings that the yabause sources trigger everywhere and that do not
   point at real problems on these targets. */
#pragma warning(disable : 4018) /* signed/unsigned mismatch */
#pragma warning(disable : 4047) /* differs in levels of indirection (function pointer casts) */
#pragma warning(disable : 4090) /* different 'const' qualifiers */
#pragma warning(disable : 4113) /* function pointer parameter lists differ */
#pragma warning(disable : 4133) /* incompatible types (YabThreadStart callbacks) */
#pragma warning(disable : 4554) /* check operator precedence */
#pragma warning(disable : 4761) /* integral size mismatch in argument */

#endif /* _MSC_VER */

#endif /* YAB_VS2010_COMPAT_H */
