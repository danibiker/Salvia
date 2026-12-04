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

/*! \file yab_pthread.h
    \brief <pthread.h>, or the small part of it the emulator uses where there
    is no pthreads library (Visual Studio 2010, Xbox 360 XDK).

    The replacement covers static mutexes and condition variables
    (PTHREAD_MUTEX_INITIALIZER / PTHREAD_COND_INITIALIZER), lock/unlock,
    wait/signal/broadcast and pthread_self. It is implemented in
    libretro/vs2010/yab_vs2010_port.c with critical sections and events, so it
    also works on Windows XP and on the Xbox 360, which have no native
    condition variables. As with pthreads, a waiter must re-check its
    condition in a loop: a wait can return without a signal.
*/

#ifndef YAB_PTHREAD_H
#define YAB_PTHREAD_H

#if !defined(_MSC_VER)

#include <pthread.h>

#else

#ifdef __cplusplus
extern "C" {
#endif

typedef struct yab_pthread_mutex
{
   volatile long state;   /* 0 = not created yet, 1 = being created, 2 = ready */
   void *cs;              /* CRITICAL_SECTION * */
} pthread_mutex_t;

typedef struct yab_pthread_cond
{
   volatile long state;
   void *ev;              /* event HANDLE */
} pthread_cond_t;

typedef unsigned long pthread_t;

#define PTHREAD_MUTEX_INITIALIZER { 0, 0 }
#define PTHREAD_COND_INITIALIZER  { 0, 0 }

int pthread_mutex_lock(pthread_mutex_t *m);
int pthread_mutex_unlock(pthread_mutex_t *m);
int pthread_cond_wait(pthread_cond_t *c, pthread_mutex_t *m);
int pthread_cond_signal(pthread_cond_t *c);
int pthread_cond_broadcast(pthread_cond_t *c);
pthread_t pthread_self(void);

#ifdef __cplusplus
}
#endif

#endif /* _MSC_VER */

#endif /* YAB_PTHREAD_H */
