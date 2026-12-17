/*  src/thr-rthreads.c: Thread functions for Libretro
    Copyright 2019 barbudreadmon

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

/*! \file thr-rthreads.c
    \brief Thread functions on top of libretro-common's rthreads.

    Works on POSIX systems, Windows (XP and later, Visual Studio 2010) and the
    Xbox 360 (XDK). YabThreadSleep/YabThreadWake form a binary semaphore per
    thread: a wake-up sent before the thread sleeps is not lost.
*/

#if defined(_WIN32) || defined(_XBOX)
#define YAB_THR_WIN32 1
#if defined(_XBOX)
#include <xtl.h>
#else
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#else
#include <sched.h>
#include <unistd.h>
#include <time.h>
#include <sys/syscall.h>
#include <errno.h>
#endif

#include <stdio.h>
#include <stdlib.h>

#include "core.h"
#include "threads.h"
#include "rthreads/rthreads.h"

struct thd_s {
   int running;
   sthread_t *thd;
   void * (*func)(void *);
   void *arg;
   slock_t *lock;      /* protects 'started' and 'wake' */
   scond_t *cond;
   int started;        /* YabThreadStart has stored 'thd' */
   int wake;           /* pending YabThreadWake */
};

typedef struct YabEventQueue_rthreads
{
   int *buffer;
   int capacity;
   int size;
   int in;
   int out;
   slock_t *mutex;
   scond_t *cond_full;
   scond_t *cond_empty;
} YabEventQueue_rthreads;

typedef struct YabMutex_rthreads
{
   slock_t *mutex;
} YabMutex_rthreads;

static struct thd_s thread_handle[YAB_NUM_THREADS];

//////////////////////////////////////////////////////////////////////////////

static void thread_wrapper(void *data)
{
   struct thd_s *t = (struct thd_s *)data;

   /* Wait until YabThreadStart has stored the thread handle, so that
      YabThreadSleep can find this thread from the very first instruction. */
   slock_lock(t->lock);
   while (!t->started)
      scond_wait(t->cond, t->lock);
   slock_unlock(t->lock);

   t->func(t->arg);
}

static struct thd_s *current_thread(void)
{
   int i;
   for (i = 0; i < YAB_NUM_THREADS; i++)
   {
      if (thread_handle[i].running && sthread_isself(thread_handle[i].thd))
         return &thread_handle[i];
   }
   return NULL;
}

int YabThreadStart(unsigned int id, void * (*func)(void *), void *arg)
{
   struct thd_s *t;

   if (id >= YAB_NUM_THREADS)
      return -1;
   t = &thread_handle[id];

   if (t->running)
   {
      fprintf(stderr, "YabThreadStart: thread %u is already started!\n", id);
      return -1;
   }

   if (t->lock == NULL && (t->lock = slock_new()) == NULL)
      return -1;
   if (t->cond == NULL && (t->cond = scond_new()) == NULL)
      return -1;

   t->func = func;
   t->arg = arg;
   t->started = 0;
   t->wake = 0;

   slock_lock(t->lock);
   if ((t->thd = sthread_create(thread_wrapper, t)) == NULL)
   {
      slock_unlock(t->lock);
      perror("YabThreadStart");
      return -1;
   }
   t->running = 1;
   t->started = 1;
   scond_broadcast(t->cond);
   slock_unlock(t->lock);

   return 0;
}

void YabThreadWait(unsigned int id)
{
   struct thd_s *t;

   if (id >= YAB_NUM_THREADS)
      return;
   t = &thread_handle[id];
   if (!t->thd)
      return;  // Thread wasn't running in the first place

   sthread_join(t->thd);
   t->thd = NULL;
   t->running = 0;
   t->started = 0;
   /* [yabause] its lock and condition too (YabThreadStart makes them again): Salvia loads the core again
      for every game, and each thread used left two of them behind */
   if (t->lock)
      slock_free(t->lock);
   t->lock = NULL;
   if (t->cond)
      scond_free(t->cond);
   t->cond = NULL;
}

void YabThreadYield(void)
{
#ifdef YAB_THR_WIN32
   Sleep(0);
#else
   sched_yield();
#endif
}

void YabThreadSleep(void)
{
   struct thd_s *t = current_thread();

   if (t == NULL)
   {
      /* Not one of our threads: there is nothing to wait on. */
      YabThreadYield();
      return;
   }

   slock_lock(t->lock);
   while (!t->wake)
      scond_wait(t->cond, t->lock);
   t->wake = 0;
   slock_unlock(t->lock);
}

/* Like YabThreadSleep, but gives up after 'us' microseconds. Returns 1 if
   YabThreadWake woke the thread (or a wake was already pending), 0 on
   timeout. The scsp sound thread uses it to pace itself without spinning. */
int YabThreadSleepTimeout(unsigned int us)
{
   struct thd_s *t = current_thread();
   int woken;

   if (t == NULL)
   {
      YabThreadUSleep(us);
      return 0;
   }

   slock_lock(t->lock);
   if (!t->wake)
      scond_wait_timeout(t->cond, t->lock, (int64_t)us);
   woken = t->wake;
   t->wake = 0;
   slock_unlock(t->lock);
   return woken;
}

void YabThreadRemoteSleep(unsigned int id)
{
   /* A thread cannot be suspended from outside portably; the only user is the
      GDB stub, which is not part of the libretro builds. */
   (void)id;
}

void YabThreadWake(unsigned int id)
{
   struct thd_s *t;

   if (id >= YAB_NUM_THREADS)
      return;
   t = &thread_handle[id];
   if (!t->thd)
      return;  // Thread wasn't running in the first place

   slock_lock(t->lock);
   t->wake = 1;
   scond_signal(t->cond);
   slock_unlock(t->lock);
}

//////////////////////////////////////////////////////////////////////////////

YabEventQueue * YabThreadCreateQueue( int qsize )
{
   YabEventQueue_rthreads * p = (YabEventQueue_rthreads*)malloc(sizeof(YabEventQueue_rthreads));
   p->buffer = (int*)malloc(sizeof(int)* qsize);
   p->capacity = qsize;
   p->size = 0;
   p->in = 0;
   p->out = 0;
   p->mutex = slock_new();
   p->cond_full = scond_new();
   p->cond_empty = scond_new();
   return (YabEventQueue *)p;
}

void YabThreadDestoryQueue( YabEventQueue * queue_t )
{
   YabEventQueue_rthreads * queue = (YabEventQueue_rthreads*)queue_t;
   if (queue == NULL)
      return;
   slock_lock(queue->mutex);
   while (queue->size == queue->capacity)
      scond_wait(queue->cond_full, queue->mutex);
   slock_unlock(queue->mutex);
   scond_free(queue->cond_full);
   scond_free(queue->cond_empty);
   slock_free(queue->mutex);
   free(queue->buffer);
   free(queue);
}

/* [yabause] Frees a queue no thread uses any more, whatever it still holds: YabThreadDestoryQueue first waits
   for room in it, which never comes when nobody takes from it (the queues of the sound thread after
   ScspDeInit) */
void YabThreadFreeQueue( YabEventQueue * queue_t )
{
   YabEventQueue_rthreads * queue = (YabEventQueue_rthreads*)queue_t;
   if (queue == NULL)
      return;
   scond_free(queue->cond_full);
   scond_free(queue->cond_empty);
   slock_free(queue->mutex);
   free(queue->buffer);
   free(queue);
}

void YabAddEventQueue( YabEventQueue * queue_t, int evcode )
{
   YabEventQueue_rthreads * queue = (YabEventQueue_rthreads*)queue_t;
   slock_lock(queue->mutex);
   while (queue->size == queue->capacity)
      scond_wait(queue->cond_full, queue->mutex);
   queue->buffer[queue->in] = evcode;
   ++ queue->size;
   ++ queue->in;
   queue->in %= queue->capacity;
   scond_broadcast(queue->cond_empty);
   slock_unlock(queue->mutex);
}

int YabAddEventQueueNonBlocking( YabEventQueue * queue_t, int evcode )
{
   int queued = 0;
   YabEventQueue_rthreads * queue = (YabEventQueue_rthreads*)queue_t;
   slock_lock(queue->mutex);
   if (queue->size < queue->capacity)
   {
      queue->buffer[queue->in] = evcode;
      ++ queue->size;
      ++ queue->in;
      queue->in %= queue->capacity;
      queued = 1;
      scond_broadcast(queue->cond_empty);
   }
   slock_unlock(queue->mutex);
   return queued;
}

int YabWaitEventQueue( YabEventQueue * queue_t )
{
   int value;
   YabEventQueue_rthreads * queue = (YabEventQueue_rthreads*)queue_t;
   slock_lock(queue->mutex);
   while (queue->size == 0)
      scond_wait(queue->cond_empty, queue->mutex);
   value = queue->buffer[queue->out];
   -- queue->size;
   ++ queue->out;
   queue->out %= queue->capacity;
   scond_broadcast(queue->cond_full);
   slock_unlock(queue->mutex);
   return value;
}

int YaGetQueueSize(YabEventQueue * queue_t)
{
   int size = 0;
   YabEventQueue_rthreads * queue = (YabEventQueue_rthreads*)queue_t;
   slock_lock(queue->mutex);
   size = queue->size;
   slock_unlock(queue->mutex);
   return size;
}

int YabClearEventQueue(YabEventQueue * queue_t)
{
   YabEventQueue_rthreads * queue = (YabEventQueue_rthreads*)queue_t;
   slock_lock(queue->mutex);
   while (queue->size > 0)
   {
      --queue->size;
      ++queue->out;
      queue->out %= queue->capacity;
   }
   scond_broadcast(queue->cond_full);
   slock_unlock(queue->mutex);
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void YabThreadLock( YabMutex * mtx )
{
   if (mtx == NULL)
      return;
   slock_lock(((YabMutex_rthreads *)mtx)->mutex);
}

void YabThreadUnLock( YabMutex * mtx )
{
   if (mtx == NULL)
      return;
   slock_unlock(((YabMutex_rthreads *)mtx)->mutex);
}

void YabThreadFreeMutex( YabMutex * mtx )
{
   if( mtx != NULL ){
      YabMutex_rthreads * pmtx;
      pmtx = (YabMutex_rthreads *)mtx;
      slock_free(pmtx->mutex);
      free(pmtx);
   }
}

YabMutex * YabThreadCreateMutex()
{
   YabMutex_rthreads * mtx = (YabMutex_rthreads *)malloc(sizeof(YabMutex_rthreads));
   mtx->mutex = slock_new();
   return (YabMutex *)mtx;
}

//////////////////////////////////////////////////////////////////////////////

void YabThreadUSleep( unsigned int stime )
{
#ifdef YAB_THR_WIN32
   Sleep(stime / 1000);
#else
   usleep(stime);
#endif
}

int YabNanosleep(u64 ns)
{
#ifdef YAB_THR_WIN32
   Sleep((DWORD)(ns / 1000000));
   return 0;
#else
   struct timespec ts;
   ts.tv_sec = (time_t)(ns / 1000000000ULL);
   ts.tv_nsec = (long)(ns % 1000000000ULL);
   return nanosleep(&ts, NULL);
#endif
}

/* 'mask' is a CPU number (as in the other ports), not a bit mask. */
void YabThreadSetCurrentThreadAffinityMask(int mask)
{
#if defined(_XBOX)
   /* six hardware threads: 0-1 core 0, 2-3 core 1, 4-5 core 2 */
   XSetThreadProcessor(GetCurrentThread(), (DWORD)(mask % 6));
#elif defined(YAB_THR_WIN32)
   SetThreadIdealProcessor(GetCurrentThread(), (DWORD)mask);
#elif !defined(ANDROID) && defined(__NR_sched_setaffinity) // it needs more than android-21
   int syscallres;
   pid_t pid = syscall(SYS_gettid);
   mask = 1 << mask;
   syscallres = syscall(__NR_sched_setaffinity, pid, sizeof(mask), &mask);
   (void)syscallres;
#else
   (void)mask;
#endif
}

void YabThreadSetAffinityRaw(unsigned int mask_val)
{
#if defined(_XBOX)
   DWORD cpu = 0;
   while (cpu < 5 && !(mask_val & (1u << cpu)))
      cpu++;
   XSetThreadProcessor(GetCurrentThread(), cpu);
#elif defined(YAB_THR_WIN32)
   SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)mask_val);
#elif !defined(ANDROID) && defined(__NR_sched_setaffinity)
   int syscallres;
   pid_t pid = syscall(SYS_gettid);
   syscallres = syscall(__NR_sched_setaffinity, pid, sizeof(mask_val), &mask_val);
   (void)syscallres;
#else
   (void)mask_val;
#endif
}

int YabThreadGetCurrentThreadAffinityMask()
{
   /* Only used for profiling output. GetCurrentProcessorNumber does not exist
      on Windows XP nor on the Xbox 360. */
   return 0;
}

int YabCopyFile(const char * src, const char * dst)
{
   char buf[4096];
   size_t n;
   int ret = 0;
   FILE *in, *out;

   if ((in = fopen(src, "rb")) == NULL)
      return -1;
   if ((out = fopen(dst, "wb")) == NULL)
   {
      fclose(in);
      return -1;
   }
   while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
   {
      if (fwrite(buf, 1, n, out) != n)
      {
         ret = -1;
         break;
      }
   }
   fclose(in);
   fclose(out);
   return ret;
}
