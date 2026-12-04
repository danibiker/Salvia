/*
 * pico_int.h - [yabause] minimal stand-in for PicoDrive's pico/pico_int.h.
 *
 * The SH2 recompiler (compiler.c, cmn.c, emit_*.c) comes from PicoDrive
 * (Salvia's Xbox 360 fork) and only needs a small part of the 32X
 * emulator's internals: the SH2 memory map format, the "drcblk" bitmaps that
 * mark RAM holding translated code, the two SH2 contexts and a few memory
 * access functions. They are declared here and implemented for the Saturn
 * in ../sh2drc_pico.c. Nothing of the Mega Drive / 32X is used.
 */
#ifndef PICO_INT_INCLUDED
#define PICO_INT_INCLUDED

#include <stdio.h>
#include <string.h>
#include "pico_types.h"
#include "pico_port.h"
#include "../sh2.h"

#ifndef YAB_SATURN_DRC
#define YAB_SATURN_DRC 1
#endif

/* ---- logging (off) ---------------------------------------------------- */
#define EL_32X     0x00080000
#define EL_STATUS  0x40000000
#define EL_ANOMALY 0x80000000
#if defined(_MSC_VER)
/* VS2010: the arguments become a harmless comma expression */
#define elprintf
#define elprintf_sh2
#else
#define elprintf(w, ...)          do { } while (0)
#define elprintf_sh2(sh2, w, ...) do { } while (0)
#endif
void lprintf(const char *fmt, ...);

/* ---- SH2 memory map ----------------------------------------------------
 * One entry per 1 MB of the address space (the 32X uses 32 MB). addr holds
 * (membase >> 1) for directly mapped memory, or ((handler >> 1) | MAP_FLAG)
 * for a handler; mask is applied to the address before adding membase. */
#define SH2_READ_SHIFT  20
#define SH2_WRITE_SHIFT 20
#define SH2_MAP_ENTRIES (1 << (32 - SH2_READ_SHIFT))

#ifndef ARRAY_SIZE
#define ARRAY_SIZE(x) (sizeof(x) / sizeof((x)[0]))
#endif

#define MAP_FLAG ((uptr)1 << (sizeof(uptr) * 8 - 1))
#define map_flag_set(x) ((x) & MAP_FLAG)
#define MAP_FUNCTION_SHIFT 1
#define map_to_function(x) ((x) << MAP_FUNCTION_SHIFT)

typedef struct {
  uptr addr;
  u32 mask;
} sh2_memmap;

/* ---- translated code bookkeeping --------------------------------------
 * drcblk_*: per 2 bytes, count of blocks covering it; drclit_*: literal
 * pools. "ram" covers both Saturn work RAMs (2 MB index, see DRC_RAM_IDX in
 * compiler.c), "da" the 4 KB cache data array of each CPU. */
#define SH2_DRCBLK_RAM_SHIFT 1
#define SH2_DRCBLK_DA_SHIFT  1

struct Pico32xMem {
  unsigned char drcblk_ram[1 << (21 - SH2_DRCBLK_RAM_SHIFT)];
  unsigned char drclit_ram[1 << (21 - SH2_DRCBLK_RAM_SHIFT)];
  unsigned char drcblk_da[2][1 << (12 - SH2_DRCBLK_DA_SHIFT)];
  unsigned char drclit_da[2][1 << (12 - SH2_DRCBLK_DA_SHIFT)];
};
extern struct Pico32xMem *Pico32xMem;

/* only emu_flags is used (statistics) */
#define P32XF_DRC_ROM_C (1 << 8)
struct Pico32x { unsigned int emu_flags; };
extern struct Pico32x Pico32x;

/* the two SH2 contexts: sh2s[0] master, sh2s[1] slave */
extern SH2 sh2s[2];
#define msh2 sh2s[0]
#define ssh2 sh2s[1]

/* ---- memory access (sh2drc_pico.c) ------------------------------------ */
u32 REGPARM(2) p32x_sh2_read8(u32 a, SH2 *sh2);
u32 REGPARM(2) p32x_sh2_read16(u32 a, SH2 *sh2);
u32 REGPARM(2) p32x_sh2_read32(u32 a, SH2 *sh2);
void REGPARM(3) p32x_sh2_write8(u32 a, u32 d, SH2 *sh2);
void REGPARM(3) p32x_sh2_write16(u32 a, u32 d, SH2 *sh2);
void REGPARM(3) p32x_sh2_write32(u32 a, u32 d, SH2 *sh2);
void *p32x_sh2_get_mem_ptr(u32 a, u32 *mask, SH2 *sh2);
int p32x_sh2_mem_is_rom(u32 a, SH2 *sh2);
/* [yabause] HLE hook addresses (opcode 0 for instruction fetch) */
int sh2drc_is_hle_pc(u32 pc);
u32 REGPARM(3) p32x_sh2_poll_memory8(u32 a, u32 d, SH2 *sh2);
u32 REGPARM(3) p32x_sh2_poll_memory16(u32 a, u32 d, SH2 *sh2);
u32 REGPARM(3) p32x_sh2_poll_memory32(u32 a, u32 d, SH2 *sh2);

/* ---- platform (sh2drc_pico.c) ----------------------------------------- */
void *plat_mem_get_for_drc(size_t size);
int plat_mem_set_exec(void *ptr, size_t size);
void memset32(void *dest, int c, int count);

#endif /* PICO_INT_INCLUDED */
