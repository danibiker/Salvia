/*
  libco.win (2008-01-28)
  authors: Nach, byuu
  license: public domain
*/

#define LIBCO_C
#include <libco.h>
#define WINVER 0x0400
#define _WIN32_WINNT 0x0400
#define WIN32_LEAN_AND_MEAN
#ifdef _XBOX
#include <xtl.h>
#else
#include <windows.h>
#endif

#ifdef __cplusplus
extern "C" {
#endif

static thread_local cothread_t co_active_ = 0;
/* Salvia: 1 si fue co_active/co_create quien convirtio el hilo en fibra (ver
 * co_fiber_release_main) */
static int co_converted_ = 0;

static void __stdcall co_thunk(void *coentry)
{
   ((void (*)(void))coentry)();
}

cothread_t co_active(void)
{
   if(!co_active_)
   {
#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_APP)
      ConvertThreadToFiberEx(0, FIBER_FLAG_FLOAT_SWITCH);
#else
      if (ConvertThreadToFiber(0))
         co_converted_ = 1;
#endif
      co_active_ = GetCurrentFiber();
   }
   return co_active_;
}

cothread_t co_create(unsigned int heapsize, void (*coentry)(void))
{
   if(!co_active_)
   {
#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_APP)
      ConvertThreadToFiberEx(0, FIBER_FLAG_FLOAT_SWITCH);
#else
      if (ConvertThreadToFiber(0))
         co_converted_ = 1;
#endif
      co_active_ = GetCurrentFiber();
   }

#if WINAPI_FAMILY_PARTITION(WINAPI_PARTITION_APP)
   return (cothread_t)CreateFiberEx(heapsize, heapsize, FIBER_FLAG_FLOAT_SWITCH, co_thunk, (void*)coentry);
#else
   return (cothread_t)CreateFiber(heapsize, co_thunk, (void*)coentry);
#endif
}

void co_delete(cothread_t cothread)
{
   DeleteFiber(cothread);
}

void co_switch(cothread_t cothread)
{
   co_active_ = cothread;
   SwitchToFiber(cothread);
}

/* Salvia: deshace el ConvertThreadToFiber del hilo del frontend. Hay que
 * llamarla desde ese hilo, ya en su fibra (despues de co_delete de las demas).
 * Con el core en una DLL que se descarga (Release_dynamic de Salvia), la fibra
 * del hilo seguiria apuntando a datos de la DLL anterior: al recargarla,
 * co_active_ vuelve a 0, la conversion se repite sobre un hilo que ya es
 * fibra y el primer SwitchToFiber guardaba el contexto en memoria liberada. */
void co_fiber_release_main(void)
{
   if (co_converted_)
   {
      ConvertFiberToThread();
      co_converted_ = 0;
   }
   co_active_ = 0;
}

#ifdef __cplusplus
}
#endif
