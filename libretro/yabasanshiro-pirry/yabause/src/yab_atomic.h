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

/*! \file yab_atomic.h
    \brief Atomic operations that also build with Visual Studio 2010 and the
    Xbox 360 XDK.

    GCC and Clang: the __atomic builtins and, in C++, <atomic> are used as is.

    MSVC before 2012 has neither. For it this header provides the subset the
    emulator uses:
      - __atomic_load_n, __atomic_store_n, __atomic_exchange_n,
        __atomic_fetch_add and the __ATOMIC_* orders, on 32-bit objects
        (C and C++);
      - std::atomic<T> for 32-bit and 64-bit integral T, with load, store,
        exchange, fetch_add, fetch_sub and the usual operators, and
        std::memory_order (C++ only).
    The operations are implemented in libretro/vs2010/yab_vs2010_port.c with
    the Interlocked functions and, on the Xbox 360 (PowerPC, weakly ordered),
    explicit lwsync/sync barriers.
*/

#ifndef YAB_ATOMIC_H
#define YAB_ATOMIC_H

#if defined(_MSC_VER) && _MSC_VER < 1700 && !defined(__clang__)

#define YAB_ATOMIC_EMULATED 1

#ifndef __ATOMIC_RELAXED
#define __ATOMIC_RELAXED 0
#define __ATOMIC_CONSUME 1
#define __ATOMIC_ACQUIRE 2
#define __ATOMIC_RELEASE 3
#define __ATOMIC_ACQ_REL 4
#define __ATOMIC_SEQ_CST 5
#endif

#ifdef __cplusplus
extern "C" {
#endif

long yab_atomic_load32(const volatile long *p, int order);
void yab_atomic_store32(volatile long *p, long v, int order);
long yab_atomic_exchange32(volatile long *p, long v, int order);
long yab_atomic_fetch_add32(volatile long *p, long v, int order);

__int64 yab_atomic_load64(const volatile __int64 *p, int order);
void yab_atomic_store64(volatile __int64 *p, __int64 v, int order);
__int64 yab_atomic_exchange64(volatile __int64 *p, __int64 v, int order);
__int64 yab_atomic_fetch_add64(volatile __int64 *p, __int64 v, int order);

#ifdef __cplusplus
}
#endif

/* Only for 4-byte objects (int, unsigned int, long, u32, s32). */
#define __atomic_load_n(p, o)        yab_atomic_load32((const volatile long *)(p), (o))
#define __atomic_store_n(p, v, o)    yab_atomic_store32((volatile long *)(p), (long)(v), (o))
#define __atomic_exchange_n(p, v, o) yab_atomic_exchange32((volatile long *)(p), (long)(v), (o))
#define __atomic_fetch_add(p, v, o)  yab_atomic_fetch_add32((volatile long *)(p), (long)(v), (o))

#ifdef __cplusplus

namespace std {

enum memory_order {
   memory_order_relaxed = __ATOMIC_RELAXED,
   memory_order_consume = __ATOMIC_CONSUME,
   memory_order_acquire = __ATOMIC_ACQUIRE,
   memory_order_release = __ATOMIC_RELEASE,
   memory_order_acq_rel = __ATOMIC_ACQ_REL,
   memory_order_seq_cst = __ATOMIC_SEQ_CST
};

/* The operations for each object size. */
template <int N> struct yab_atomic_ops;

template <> struct yab_atomic_ops<4>
{
   typedef long type;
   static type load(const volatile type *p, int o) { return yab_atomic_load32(p, o); }
   static void store(volatile type *p, type v, int o) { yab_atomic_store32(p, v, o); }
   static type exchange(volatile type *p, type v, int o) { return yab_atomic_exchange32(p, v, o); }
   static type fetch_add(volatile type *p, type v, int o) { return yab_atomic_fetch_add32(p, v, o); }
};

template <> struct yab_atomic_ops<8>
{
   typedef __int64 type;
   static type load(const volatile type *p, int o) { return yab_atomic_load64(p, o); }
   static void store(volatile type *p, type v, int o) { yab_atomic_store64(p, v, o); }
   static type exchange(volatile type *p, type v, int o) { return yab_atomic_exchange64(p, v, o); }
   static type fetch_add(volatile type *p, type v, int o) { return yab_atomic_fetch_add64(p, v, o); }
};

/* Minimal std::atomic for 32-bit and 64-bit integral types. */
template <typename T>
class atomic
{
   typedef yab_atomic_ops<sizeof(T)> ops;
   typedef typename ops::type rep;
   volatile rep v_;

   atomic(const atomic &);
   atomic &operator=(const atomic &);

public:
   atomic() : v_(0) {}
   atomic(T v) : v_((rep)v) {}

   T load(memory_order o = memory_order_seq_cst) const
   { return (T)ops::load(&v_, (int)o); }
   void store(T v, memory_order o = memory_order_seq_cst)
   { ops::store(&v_, (rep)v, (int)o); }
   T exchange(T v, memory_order o = memory_order_seq_cst)
   { return (T)ops::exchange(&v_, (rep)v, (int)o); }
   T fetch_add(T v, memory_order o = memory_order_seq_cst)
   { return (T)ops::fetch_add(&v_, (rep)v, (int)o); }
   T fetch_sub(T v, memory_order o = memory_order_seq_cst)
   { return (T)ops::fetch_add(&v_, -(rep)v, (int)o); }

   operator T() const { return load(); }
   T operator=(T v) { store(v); return v; }
   T operator+=(T v) { return (T)(fetch_add(v) + v); }
   T operator-=(T v) { return (T)(fetch_sub(v) - v); }
   T operator++() { return (T)(fetch_add(1) + 1); }
   T operator--() { return (T)(fetch_sub(1) - 1); }
   T operator++(int) { return fetch_add(1); }
   T operator--(int) { return fetch_sub(1); }
};

} /* namespace std */

#endif /* __cplusplus */

#else /* compilers with the builtins / <atomic> */

#ifdef __cplusplus
#include <atomic>
#endif

#endif

#endif /* YAB_ATOMIC_H */
