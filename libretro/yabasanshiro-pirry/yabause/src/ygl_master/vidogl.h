/*  Copyright 2005-2006 Theo Berkau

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

#ifndef VIDOGL_H
#define VIDOGL_H

#if defined(YAB_YGL_RENDER)   /* [yabause] GPU renderer of Yabause master, see glsub.h */

#include "vdp1.h"

#define VIDCORE_YGL   5

extern VideoInterface_struct VIDYGL;

/* [yabause] glsub: the OpenGL subset used by this renderer (glsub.h). These
   connect it to the frontend:
   YglSubAttach: device = IDirect3DDevice9* (Direct3D 9) or NULL (real OpenGL,
     the current context); 1 when usable.
   YglSubOutputTexture: texture with the last frame for the frontend (NULL with
     real OpenGL, the frame is in the default framebuffer); *changed = 1 when it
     is another texture or another size than in the previous call. */
int YglSubAttach(void *device);
void *YglSubOutputTexture(unsigned *width, unsigned *height, int *changed);
/* YglSubRelease: gives the device back to the frontend (end of retro_run) */
void YglSubRelease(void);
/* YglSubDetach: the end of a game, releases all it made on the device (retro_unload_game) */
void YglSubDetach(void);
#endif

#endif
