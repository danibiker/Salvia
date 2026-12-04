/*  Copyright 2026 the yabause / YabaSanshiro authors

    This file is part of Yabause.

    Yabause is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    Yabause is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with Yabause; if not, write to the Free Software
    Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301  USA
*/

/*! \file yab_vs2010_port.c
    \brief Runtime support for the Visual Studio 2010 / Xbox 360 XDK builds:
    the atomics of yab_atomic.h and the pthread subset of yab_pthread.h.
    Only compiled with MSVC (empty elsewhere).
*/

#if defined(_MSC_VER)

#include <stdlib.h>

#if defined(_XBOX)
#include <xtl.h>
#include <ppcintrinsics.h>
/* The Xbox 360 CPU is weakly ordered and its Interlocked functions do not
   contain memory barriers: add them explicitly. */
#define YAB_BARRIER_ACQ()   __lwsync()
#define YAB_BARRIER_REL()   __lwsync()
#define YAB_BARRIER_FULL()  __sync()
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <intrin.h>
/* x86: loads are acquire and stores release; only the compiler must not
   move them. The Interlocked functions are full barriers. */
#define YAB_BARRIER_ACQ()   _ReadWriteBarrier()
#define YAB_BARRIER_REL()   _ReadWriteBarrier()
#define YAB_BARRIER_FULL()  MemoryBarrier()
#endif

#include "yab_atomic.h"
#include "yab_pthread.h"

/* ------------------------------------------------------------------------ */
/* Atomics                                                                  */
/* ------------------------------------------------------------------------ */

long yab_atomic_load32(const volatile long *p, int order)
{
   long v;
   if (order == __ATOMIC_SEQ_CST)
      YAB_BARRIER_FULL();
   v = *p;
   if (order != __ATOMIC_RELAXED)
      YAB_BARRIER_ACQ();
   return v;
}

void yab_atomic_store32(volatile long *p, long v, int order)
{
   if (order == __ATOMIC_SEQ_CST)
   {
      YAB_BARRIER_REL();
      InterlockedExchange((LONG volatile *)p, v);
      YAB_BARRIER_FULL();
      return;
   }
   if (order != __ATOMIC_RELAXED)
      YAB_BARRIER_REL();
   *p = v;
}

long yab_atomic_exchange32(volatile long *p, long v, int order)
{
   long old;
   YAB_BARRIER_REL();
   old = InterlockedExchange((LONG volatile *)p, v);
   if (order == __ATOMIC_SEQ_CST)
      YAB_BARRIER_FULL();
   else
      YAB_BARRIER_ACQ();
   return old;
}

long yab_atomic_fetch_add32(volatile long *p, long v, int order)
{
   long old;
   if (order != __ATOMIC_RELAXED)
      YAB_BARRIER_REL();
   old = InterlockedExchangeAdd((LONG volatile *)p, v);
   if (order == __ATOMIC_SEQ_CST)
      YAB_BARRIER_FULL();
   else if (order != __ATOMIC_RELAXED)
      YAB_BARRIER_ACQ();
   return old;
}

/* 64-bit: compare-and-swap loops (a plain 64-bit access is not atomic on
   32-bit x86). */
#if defined(_XBOX)
#define YAB_CAS64(p, v, cmp) InterlockedCompareExchange64((p), (v), (cmp))
#else
#define YAB_CAS64(p, v, cmp) _InterlockedCompareExchange64((p), (v), (cmp))
#endif

__int64 yab_atomic_load64(const volatile __int64 *p, int order)
{
   __int64 v;
   (void)order;
   YAB_BARRIER_REL();
   v = YAB_CAS64((volatile __int64 *)p, 0, 0);
   YAB_BARRIER_ACQ();
   return v;
}

__int64 yab_atomic_exchange64(volatile __int64 *p, __int64 v, int order)
{
   __int64 old;
   YAB_BARRIER_REL();
   do {
      old = *p;
   } while (YAB_CAS64(p, v, old) != old);
   if (order == __ATOMIC_SEQ_CST)
      YAB_BARRIER_FULL();
   else
      YAB_BARRIER_ACQ();
   return old;
}

void yab_atomic_store64(volatile __int64 *p, __int64 v, int order)
{
   yab_atomic_exchange64(p, v, order);
}

__int64 yab_atomic_fetch_add64(volatile __int64 *p, __int64 v, int order)
{
   __int64 old;
   YAB_BARRIER_REL();
   do {
      old = *p;
   } while (YAB_CAS64(p, old + v, old) != old);
   if (order == __ATOMIC_SEQ_CST)
      YAB_BARRIER_FULL();
   else
      YAB_BARRIER_ACQ();
   return old;
}

/* ------------------------------------------------------------------------ */
/* pthread subset                                                           */
/* ------------------------------------------------------------------------ */

/* Objects are created on first use, so that the static initializers work.
   state: 0 = not created, 1 = being created by another thread, 2 = ready. */
static void *lazy_get(volatile long *state, void **obj, int is_mutex)
{
   if (yab_atomic_load32(state, __ATOMIC_ACQUIRE) == 2)
      return *obj;

   if (InterlockedCompareExchange((LONG volatile *)state, 1, 0) == 0)
   {
      void *o;
      if (is_mutex)
      {
         CRITICAL_SECTION *cs = (CRITICAL_SECTION *)malloc(sizeof(CRITICAL_SECTION));
         InitializeCriticalSection(cs);
         o = cs;
      }
      else
         o = (void *)CreateEvent(NULL, FALSE, FALSE, NULL); /* auto-reset */
      *obj = o;
      yab_atomic_store32(state, 2, __ATOMIC_SEQ_CST);
      return o;
   }

   while (yab_atomic_load32(state, __ATOMIC_ACQUIRE) != 2)
      Sleep(0);
   return *obj;
}

int pthread_mutex_lock(pthread_mutex_t *m)
{
   EnterCriticalSection((CRITICAL_SECTION *)lazy_get(&m->state, &m->cs, 1));
   return 0;
}

int pthread_mutex_unlock(pthread_mutex_t *m)
{
   LeaveCriticalSection((CRITICAL_SECTION *)m->cs);
   return 0;
}

/* The waiter re-checks its condition (pthread rules), so a bounded wait on an
   auto-reset event is enough: a missed or shared wake-up costs at most 1 ms. */
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m)
{
   HANDLE ev = (HANDLE)lazy_get(&c->state, &c->ev, 0);
   pthread_mutex_unlock(m);
   WaitForSingleObject(ev, 1);
   pthread_mutex_lock(m);
   return 0;
}

int pthread_cond_signal(pthread_cond_t *c)
{
   SetEvent((HANDLE)lazy_get(&c->state, &c->ev, 0));
   return 0;
}

int pthread_cond_broadcast(pthread_cond_t *c)
{
   return pthread_cond_signal(c);
}

pthread_t pthread_self(void)
{
   return (pthread_t)GetCurrentThreadId();
}

/* ------------------------------------------------------------------------ */
/* clock_gettime                                                            */
/* ------------------------------------------------------------------------ */

int clock_gettime(clockid_t clk_id, struct timespec *tp)
{
   static LARGE_INTEGER freq;
   static LARGE_INTEGER start_count;
   static time_t start_time;
   LARGE_INTEGER now;
   LONGLONG ticks, secs;

   if (tp == NULL)
      return -1;

   if (freq.QuadPart == 0)
   {
      QueryPerformanceCounter(&start_count);
      start_time = time(NULL);
      QueryPerformanceFrequency(&freq);
   }

   QueryPerformanceCounter(&now);
   ticks = now.QuadPart;
   if (clk_id == CLOCK_REALTIME)
      ticks -= start_count.QuadPart;

   secs = ticks / freq.QuadPart;
   tp->tv_sec = (time_t)secs;
   tp->tv_nsec = (long)(((ticks % freq.QuadPart) * 1000000000) / freq.QuadPart);
   if (clk_id == CLOCK_REALTIME)
      tp->tv_sec += start_time;
   return 0;
}

/* ------------------------------------------------------------------------ */
/* libretro-common VFS (Xbox 360)                                           */
/* ------------------------------------------------------------------------ */

/* vfs_implementation.c does not build for _XBOX (fseeko, open, lseek...), so
   it is left out of the Xbox 360 configurations. file/file_path.c only needs
   these two functions from it; same code as its LEGACY_WIN32 path. */
#if defined(_XBOX)

#include <stdint.h>
#include <errno.h>
#include <direct.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <libretro.h>

#ifndef INVALID_FILE_ATTRIBUTES
#define INVALID_FILE_ATTRIBUTES ((DWORD)-1)
#endif

int retro_vfs_stat_impl(const char *path, int32_t *size)
{
   DWORD file_info;
   struct _stat buf;

   if (!path || !*path)
      return 0;

   file_info = GetFileAttributes(path);
   if (file_info == INVALID_FILE_ATTRIBUTES)
      return 0;

   if (size)
   {
      *size = 0;
      if (_stat(path, &buf) == 0)
         *size = (int32_t)buf.st_size;
   }

   return RETRO_VFS_STAT_IS_VALID |
      ((file_info & FILE_ATTRIBUTE_DIRECTORY) ? RETRO_VFS_STAT_IS_DIRECTORY : 0);
}

int retro_vfs_mkdir_impl(const char *dir)
{
   int ret = _mkdir(dir);
   if (ret < 0 && errno == EEXIST)
      return -2;
   return ret < 0 ? -1 : 0;
}

#endif /* _XBOX */

#else

/* ISO C forbids an empty translation unit */
typedef int yab_vs2010_port_unused;

#endif /* _MSC_VER */
