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

/*! \file libretro_stubs.c
    \brief Symbols the core references but that live in parts left out of a
    reduced libretro build: the OpenGL renderer (YAB_SOFT_RENDER builds), the
    devMiyax SH2 dynarec (builds without DYNAREC_DEVMIYAX) and the input
    recorder (PlayRecorder.cpp). The values are those of "feature off".
*/

#include "core.h"
#include "sh2core.h"
#include "yabause.h"

#if defined(YAB_SOFT_RENDER)

/* yglcache.c: texture cache persistence of the OpenGL renderer */
int g_texcache_persist = 0;

/* yglshaderes.c: no shaders, so never an error */
char * getLastShaderError(void)
{
   return NULL;
}

#endif /* YAB_SOFT_RENDER */

#if !defined(DYNAREC_DEVMIYAX)

/* sh2_dynarec_devmiyax/DynarecSh2.cpp: statistics and tuning of the dynarec,
   read by vdp2.cpp and yabause.c. */
unsigned int g_ls46_m = 0;
volatile int g_firstslice_adapt_on = 0;

/* sh2_dynarec_devmiyax/DynarecSh2CInterface.cpp */
int SH2DynRemoveInterruptHit(SH2_struct *context, u8 vector)
{
   (void)context;
   (void)vector;
   return 0;
}

unsigned int SH2DynGetLoopskip(SH2_struct *context)
{
   (void)context;
   return 0;
}

#endif /* !DYNAREC_DEVMIYAX */

/* PlayRecorder.cpp: input recording/playback (not part of the libretro core) */
void PlayRecorder_proc(u32 framecount)
{
   (void)framecount;
}

void PlayRecorder_setPlayMode(const char * dir, yabauseinit_struct *init)
{
   (void)dir;
   (void)init;
}
