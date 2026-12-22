/*  Copyright 2005-2006 Guillaume Duhamel
    Copyright 2005-2006 Theo Berkau
    Copyright 2011-2015 Shinya Miyamoto(devmiyax)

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

#if defined(YAB_YGL_RENDER)   /* [yabause] GPU renderer of Yabause master, see glsub.h */

#include <stdlib.h>
#include <math.h>
#include "ygl.h"

/* [yabause] the fork's Vdp1ProcessSpritePixel reports the normal shadow apart
   (master folds it into shadow); not used here */
static int yglm_normalshadow;
#include "yui.h"
#include "vidshared.h"
#include "debug.h"
#include "../yab_prof.h"   /* [yabause] YAB_V1DUMP */
#if YAB_V1DUMP
/* [yabause] one quad sent to the renderer, for the L3+R3 dump (vidogl.c): kind, flags, atlas place, the 6
   vertices of its two triangles and their texture coordinates (s, t premultiplied by q, and q) */
static void yglm_v1dump_quad(const char *kind, const YglSprite *in, const float *pos,
                             const float *tc, unsigned x, unsigned y)
{
   extern int yglm_v1p_on;
   const float *t0 = tc, *t1 = tc + 4, *t2 = tc + 8, *t3 = tc + 12, *t4 = tc + 16, *t5 = tc + 20;   /* s t r q */
   yab_v1dump("   %s gpu=%d dst=%d flip=%d bl=%02X uclip=%d w=%d h=%d atlas=%u,%u\n", kind, yglm_v1p_on, in->dst,
              in->flip, in->blendmode, in->uclipmode, in->w, in->h, x, y);
   yab_v1dump("     pos %.2f,%.2f %.2f,%.2f %.2f,%.2f | %.2f,%.2f %.2f,%.2f %.2f,%.2f\n", pos[0], pos[1], pos[2], pos[3],
              pos[4], pos[5], pos[6], pos[7], pos[8], pos[9], pos[10], pos[11]);
   yab_v1dump("     stq %.2f,%.2f,%.4f %.2f,%.2f,%.4f %.2f,%.2f,%.4f | %.2f,%.2f,%.4f %.2f,%.2f,%.4f %.2f,%.2f,%.4f\n",
              t0[0], t0[1], t0[3], t1[0], t1[1], t1[3], t2[0], t2[1], t2[3],
              t3[0], t3[1], t3[3], t4[0], t4[1], t4[3], t5[0], t5[1], t5[3]);
}
#endif

static int YglCalcTextureQ( float   *pnts,float *q);

#define PI 3.1415926535897932384626433832795f

#define ATLAS_BIAS (0.025f)

void YglScalef(YglMatrix *result, GLfloat sx, GLfloat sy, GLfloat sz)
{
    result->m[0][0] *= sx;
    result->m[0][1] *= sx;
    result->m[0][2] *= sx;
    result->m[0][3] *= sx;

    result->m[1][0] *= sy;
    result->m[1][1] *= sy;
    result->m[1][2] *= sy;
    result->m[1][3] *= sy;

    result->m[2][0] *= sz;
    result->m[2][1] *= sz;
    result->m[2][2] *= sz;
    result->m[2][3] *= sz;
}

void YglTranslatef(YglMatrix *result, GLfloat tx, GLfloat ty, GLfloat tz)
{
    result->m[0][3] += (result->m[0][0] * tx + result->m[0][1] * ty + result->m[0][2] * tz);
    result->m[1][3] += (result->m[1][0] * tx + result->m[1][1] * ty + result->m[1][2] * tz);
    result->m[2][3] += (result->m[2][0] * tx + result->m[2][1] * ty + result->m[2][2] * tz);
    result->m[3][3] += (result->m[3][0] * tx + result->m[3][1] * ty + result->m[3][2] * tz);
}

void YglRotatef(YglMatrix *result, GLfloat angle, GLfloat x, GLfloat y, GLfloat z)
{
   GLfloat sinAngle, cosAngle;
   GLfloat mag = sqrtf(x * x + y * y + z * z);

   sinAngle = sinf ( angle * PI / 180.0f );
   cosAngle = cosf ( angle * PI / 180.0f );
   if ( mag > 0.0f )
   {
      GLfloat xx, yy, zz, xy, yz, zx, xs, ys, zs;
      GLfloat oneMinusCos;
      YglMatrix rotMat;

      x /= mag;
      y /= mag;
      z /= mag;

      xx = x * x;
      yy = y * y;
      zz = z * z;
      xy = x * y;
      yz = y * z;
      zx = z * x;
      xs = x * sinAngle;
      ys = y * sinAngle;
      zs = z * sinAngle;
      oneMinusCos = 1.0f - cosAngle;

      rotMat.m[0][0] = (oneMinusCos * xx) + cosAngle;
      rotMat.m[0][1] = (oneMinusCos * xy) - zs;
      rotMat.m[0][2] = (oneMinusCos * zx) + ys;
      rotMat.m[0][3] = 0.0F;

      rotMat.m[1][0] = (oneMinusCos * xy) + zs;
      rotMat.m[1][1] = (oneMinusCos * yy) + cosAngle;
      rotMat.m[1][2] = (oneMinusCos * yz) - xs;
      rotMat.m[1][3] = 0.0F;

      rotMat.m[2][0] = (oneMinusCos * zx) - ys;
      rotMat.m[2][1] = (oneMinusCos * yz) + xs;
      rotMat.m[2][2] = (oneMinusCos * zz) + cosAngle;
      rotMat.m[2][3] = 0.0F;

      rotMat.m[3][0] = 0.0F;
      rotMat.m[3][1] = 0.0F;
      rotMat.m[3][2] = 0.0F;
      rotMat.m[3][3] = 1.0F;

      YglMatrixMultiply( result, &rotMat, result );
   }
}

void YglFrustum(YglMatrix *result, float left, float right, float bottom, float top, float nearZ, float farZ)
{
    float       deltaX = right - left;
    float       deltaY = top - bottom;
    float       deltaZ = farZ - nearZ;
    YglMatrix    frust;

    if ( (nearZ <= 0.0f) || (farZ <= 0.0f) ||
         (deltaX <= 0.0f) || (deltaY <= 0.0f) || (deltaZ <= 0.0f) )
         return;

    frust.m[0][0] = 2.0f * nearZ / deltaX;
    frust.m[0][1] = frust.m[0][2] = frust.m[0][3] = 0.0f;

    frust.m[1][1] = 2.0f * nearZ / deltaY;
    frust.m[1][0] = frust.m[1][2] = frust.m[1][3] = 0.0f;

    frust.m[2][0] = (right + left) / deltaX;
    frust.m[2][1] = (top + bottom) / deltaY;
    frust.m[2][2] = -(nearZ + farZ) / deltaZ;
    frust.m[2][3] = -1.0f;

    frust.m[3][2] = -2.0f * nearZ * farZ / deltaZ;
    frust.m[3][0] = frust.m[3][1] = frust.m[3][3] = 0.0f;

    YglMatrixMultiply(result, &frust, result);
}


void YglPerspective(YglMatrix *result, float fovy, float aspect, float nearZ, float farZ)
{
   GLfloat frustumW, frustumH;

   frustumH = tanf( fovy / 360.0f * PI ) * nearZ;
   frustumW = frustumH * aspect;

   YglFrustum( result, -frustumW, frustumW, -frustumH, frustumH, nearZ, farZ );
}

void YglOrtho(YglMatrix *result, float left, float right, float bottom, float top, float nearZ, float farZ)
{
    float       deltaX = right - left;
    float       deltaY = top - bottom;
    float       deltaZ = farZ - nearZ;
    YglMatrix    ortho;

    if ( (deltaX == 0.0f) || (deltaY == 0.0f) || (deltaZ == 0.0f) )
        return;

    YglLoadIdentity(&ortho);
    ortho.m[0][0] = 2.0f / deltaX;
    ortho.m[0][3] = -(right + left) / deltaX;
    ortho.m[1][1] = 2.0f / deltaY;
    ortho.m[1][3] = -(top + bottom) / deltaY;
    ortho.m[2][2] = -2.0f / deltaZ;
    ortho.m[2][3] = -(nearZ + farZ) / deltaZ;

    YglMatrixMultiply(result, &ortho, result);
}

void YglTransform(YglMatrix *mtx, float * inXyz, float * outXyz )
{
    outXyz[0] = inXyz[0] * mtx->m[0][0] + inXyz[0] * mtx->m[0][1]  + inXyz[0] * mtx->m[0][2] + mtx->m[0][3];
    outXyz[1] = inXyz[0] * mtx->m[1][0] + inXyz[0] * mtx->m[1][1]  + inXyz[0] * mtx->m[1][2] + mtx->m[1][3];
    outXyz[2] = inXyz[0] * mtx->m[2][0] + inXyz[0] * mtx->m[2][1]  + inXyz[0] * mtx->m[2][2] + mtx->m[2][3];
}

void YglMatrixMultiply(YglMatrix *result, YglMatrix *srcA, YglMatrix *srcB)
{
    YglMatrix    tmp;
    int         i;

    for (i=0; i<4; i++)
    {
        tmp.m[i][0] =   (srcA->m[i][0] * srcB->m[0][0]) +
                        (srcA->m[i][1] * srcB->m[1][0]) +
                        (srcA->m[i][2] * srcB->m[2][0]) +
                        (srcA->m[i][3] * srcB->m[3][0]) ;

        tmp.m[i][1] =   (srcA->m[i][0] * srcB->m[0][1]) +
                        (srcA->m[i][1] * srcB->m[1][1]) +
                        (srcA->m[i][2] * srcB->m[2][1]) +
                        (srcA->m[i][3] * srcB->m[3][1]) ;

        tmp.m[i][2] =   (srcA->m[i][0] * srcB->m[0][2]) +
                        (srcA->m[i][1] * srcB->m[1][2]) +
                        (srcA->m[i][2] * srcB->m[2][2]) +
                        (srcA->m[i][3] * srcB->m[3][2]) ;

        tmp.m[i][3] =   (srcA->m[i][0] * srcB->m[0][3]) +
                        (srcA->m[i][1] * srcB->m[1][3]) +
                        (srcA->m[i][2] * srcB->m[2][3]) +
                        (srcA->m[i][3] * srcB->m[3][3]) ;
    }
    memcpy(result, &tmp, sizeof(YglMatrix));
}


void YglLoadIdentity(YglMatrix *result)
{
    memset(result, 0x0, sizeof(YglMatrix));
    result->m[0][0] = 1.0f;
    result->m[1][1] = 1.0f;
    result->m[2][2] = 1.0f;
    result->m[3][3] = 1.0f;
}


YglTextureManager * YglTM;
Ygl * _Ygl;

/* [yabause] consistency checks of the layers: a wrong value is reported (a few times) and the
   quad dropped instead of writing through a wild pointer */
void YuiMsg(const char *format, ...);   /* libretro.c */
static YglLevel *yglm_levels_at_init = NULL;
static int yglm_bad_reports = 0;
static void yglm_bad(const char *what, int a, int b)
{
   if (yglm_bad_reports < 8)
   {
      yglm_bad_reports++;
      YuiMsg("[ygl] inconsistent %s (%d %d)\n", what, a, b);
   }
}

typedef struct
{
   float s, t, r, q;
} texturecoordinate_struct;


extern int GlHeight;
extern int GlWidth;
extern int vdp1cor;
extern int vdp1cog;
extern int vdp1cob;
extern int yglm_v1shadow_ok;   /* [yabause] yglshaderes.c: the VDP1 shadow program compiled */
void YglV1CpuWriteFlush(void);   /* [yabause] vidogl.c */
void YglV1RecolorForget(void);   /* [yabause] below */
int YglV1EraseWindow(u16 color, u16 alpha);   /* [yabause] vidogl.c */
void YglV1CpuWriteReset(void);   /* [yabause] vidogl.c */
void YglBlitResetPrograms(void);   /* [yabause] yglshaderes.c */
extern u16 Vdp1EraseEWLR, Vdp1EraseEWRR, Vdp1EraseEWDR;   /* [yabause] vdp2.cpp: erase window and colour of the field */


#define STD_Q2 (1.0f)
#define EPS (1e-10)
#define EQ(a,b) (abs((a)-(b)) < EPS)
#define IS_ZERO(a) ( (a) < EPS && (a) > -EPS)

// AXB = |A||B|sin
static INLINE float cross2d( float veca[2], float vecb[2] )
{
   return (veca[0]*vecb[1])-(vecb[0]*veca[1]);
}

/*-----------------------------------------
    b1+--+ a1
     /  / \
    /  /   \
  a2+-+-----+b2
      ans

  get intersection point for opssite edge.
--------------------------------------------*/
int FASTCALL YglIntersectionOppsiteEdge(float * a1, float * a2, float * b1, float * b2, float * out )
{
  float veca[2];
  float vecb[2];
  float vecc[2];
  float d1;
  float d2;

  veca[0]=a2[0]-a1[0];
  veca[1]=a2[1]-a1[1];
  vecb[0]=b1[0]-a1[0];
  vecb[1]=b1[1]-a1[1];
  vecc[0]=b2[0]-a1[0];
  vecc[1]=b2[1]-a1[1];
  d1 = cross2d(vecb,vecc);
  if( IS_ZERO(d1) ) return -1;
  d2 = cross2d(vecb,veca);

  out[0] = a1[0]+vecc[0]*d2/d1;
  out[1] = a1[1]+vecc[1]*d2/d1;

  return 0;
}





int YglCalcTextureQ(
   float   *pnts,
   float *q
)
{
   float p1[2],p2[2],p3[2],p4[2],o[2];
   float   q1, q3, q4, qw;
   float   dx, w;
   float   ww;

   // fast calculation for triangle
   if (( pnts[2*0+0] == pnts[2*1+0] ) && ( pnts[2*0+1] == pnts[2*1+1] )) {
      q[0] = 1.0f;
      q[1] = 1.0f;
      q[2] = 1.0f;
      q[3] = 1.0f;
      return 0;

   } else if (( pnts[2*1+0] == pnts[2*2+0] ) && ( pnts[2*1+1] == pnts[2*2+1] ))  {
      q[0] = 1.0f;
      q[1] = 1.0f;
      q[2] = 1.0f;
      q[3] = 1.0f;
      return 0;
   } else if (( pnts[2*2+0] == pnts[2*3+0] ) && ( pnts[2*2+1] == pnts[2*3+1] ))  {
      q[0] = 1.0f;
      q[1] = 1.0f;
      q[2] = 1.0f;
      q[3] = 1.0f;
      return 0;
   } else if (( pnts[2*3+0] == pnts[2*0+0] ) && ( pnts[2*3+1] == pnts[2*0+1] )) {
      q[0] = 1.0f;
      q[1] = 1.0f;
      q[2] = 1.0f;
      q[3] = 1.0f;
      return 0;
   }

   p1[0]=pnts[0];
   p1[1]=pnts[1];
   p2[0]=pnts[2];
   p2[1]=pnts[3];
   p3[0]=pnts[4];
   p3[1]=pnts[5];
   p4[0]=pnts[6];
   p4[1]=pnts[7];

   // calcurate Q1
   if( YglIntersectionOppsiteEdge( p3, p1, p2, p4,  o ) == 0 )
   {
      dx = o[0]-p1[0];
      if( !IS_ZERO(dx) )
      {
         w = p3[0]-p2[0];
         if( !IS_ZERO(w) )
          q1 = fabs(dx/w);
         else
          /* [yabause] the two segments are parallel: with no extent in x, their ratio in y. A vertical
             edge gave q = 0 here when dx was not exactly 0 (rounding of the intersection; PowerPC
             fused multiply-add on the Xbox 360): the texture of the vertex collapsed (Tomb Raider) */
          q1 = !IS_ZERO(p3[1] - p2[1]) ? (float)fabs((o[1] - p1[1]) / (p3[1] - p2[1])) : 0.0f;
      }else{
         w = p3[1] - p2[1];
         if ( !IS_ZERO(w) )
         {
            ww = ( o[1] - p1[1] );
            if ( !IS_ZERO(ww) )
               q1 = fabs(ww / w);
            else
               q1 = 0.0f;
         } else {
            q1 = 0.0f;
         }
      }
   }else{
      q1 = 1.0f;
   }

   /* q2 = 1.0f; */

   // calcurate Q3
   if( YglIntersectionOppsiteEdge( p1, p3, p2,p4,  o ) == 0 )
   {
      dx = o[0]-p3[0];
      if( !IS_ZERO(dx) )
      {
         w = p1[0]-p2[0];
         if( !IS_ZERO(w) )
          q3 = fabs(dx/w);
         else
          q3 = !IS_ZERO(p1[1] - p2[1]) ? (float)fabs((o[1] - p3[1]) / (p1[1] - p2[1])) : 0.0f;   /* [yabause] see q1 */
      }else{
         w = p1[1] - p2[1];
         if ( !IS_ZERO(w) )
         {
            ww = ( o[1] - p3[1] );
            if ( !IS_ZERO(ww) )
               q3 = fabs(ww / w);
            else
               q3 = 0.0f;
         } else {
            q3 = 0.0f;
         }
      }
   }else{
      q3 = 1.0f;
   }


   // calcurate Q4
   if( YglIntersectionOppsiteEdge( p3, p1, p4, p2,  o ) == 0 )
   {
      dx = o[0]-p1[0];
      if( !IS_ZERO(dx) )
      {
         w = p3[0]-p4[0];
         if( !IS_ZERO(w) )
          qw = fabs(dx/w);
         else
          qw = !IS_ZERO(p3[1] - p4[1]) ? (float)fabs((o[1] - p1[1]) / (p3[1] - p4[1])) : 0.0f;   /* [yabause] see q1 */
      }else{
         w = p3[1] - p4[1];
         if ( !IS_ZERO(w) )
         {
            ww = ( o[1] - p1[1] );
            if ( !IS_ZERO(ww) )
               qw = fabs(ww / w);
            else
               qw = 0.0f;
         } else {
            qw = 0.0f;
         }
      }
      if ( !IS_ZERO(qw) )
      {
         w   = qw / q1;
      }
      else
      {
         w   = 0.0f;
      }
      if ( IS_ZERO(w) ) {
         q4 = 1.0f;
      } else {
         q4 = 1.0f / w;
      }
   }else{
      q4 = 1.0f;
   }

   qw = q1;
   if ( qw < 1.0f )   /* q2 = 1.0f */
      qw = 1.0f;
   if ( qw < q3 )
      qw = q3;
   if ( qw < q4 )
      qw = q4;

   if ( 1.0f != qw )
   {
      qw      = 1.0f / qw;

      q[0]   = q1 * qw;
      q[1]   = 1.0f * qw;
      q[2]   = q3 * qw;
      q[3]   = q4 * qw;
   }
   else
   {
      q[0]   = q1;
      q[1]   = 1.0f;
      q[2]   = q3;
      q[3]   = q4;
   }
   return 0;
}



//////////////////////////////////////////////////////////////////////////////

/* [yabause] The atlas is the mapped pixel buffer of YglGLInit, which YglInit calls right after: the 8 MB
   (2048x1024) block this took for it was overwritten by the mapping and lost at every game. */
void YglTMInit(unsigned int w, unsigned int h) {
   YglTM = (YglTextureManager *) malloc(sizeof(YglTextureManager));
   YglTM->texture = NULL;
   YglTM->width = w;
   YglTM->height = h;

   YglTMReset();
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] texture atlas: allocations so far and at the last upload (YglRenderVDP1/YglRender) */
static unsigned int yglm_tm_allocs = 0, yglm_tm_uploaded = 0;

void YglTMDeInit(void) {
   if (YglTM == NULL)
      return;
   /* [yabause] the mapping belongs to the pixel buffer: unmap it bound (the buffer bound then was
      another one, or none) */
   YglTMUnmap();
   free(YglTM);
   YglTM = NULL;
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] unmaps the texture buffer of the texture manager; the users map
   it again when they find YglTM->texture == NULL */
void YglTMUnmap(void) {
   if (YglTM->texture != NULL) {
      glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
      glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
      glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
      YglTM->texture = NULL;
   }
}

void YglTMReset(void) {
   YglTM->currentX = 0;
   YglTM->currentY = 0;
   YglTM->yMax = 0;
}

//////////////////////////////////////////////////////////////////////////////

void YglTMAllocate(YglTexture * output, unsigned int w, unsigned int h, unsigned int * x, unsigned int * y) {
   yglm_tm_allocs++;
   if ((YglTM->height - YglTM->currentY) < h) {
      fprintf(stderr, "can't allocate texture: %dx%d\n", w, h);
      *x = *y = 0;
      output->w = 0;
      output->textdata = YglTM->texture;
      return;
   }

   if ((YglTM->width - YglTM->currentX) >= w) {
      *x = YglTM->currentX;
      *y = YglTM->currentY;
      output->w = YglTM->width - w;
      output->textdata = YglTM->texture + YglTM->currentY * YglTM->width + YglTM->currentX;
      YglTM->currentX += w;
      //YglTM->currentX += 0x0F;
      //YglTM->currentX &= ~(0x0F);

      if ((YglTM->currentY + h) > YglTM->yMax)
      {
         YglTM->yMax = YglTM->currentY + h;
         //YglTM->yMax += 0x0F;
         //YglTM->yMax &= ~(0x0F);
      }
   }
   else {
      YglTM->currentX = 0;
      YglTM->currentY = YglTM->yMax;
      YglTMAllocate(output, w, h, x, y);
   }
}



u32 Vdp1FrameBufferCpuRead(u32 type, u32 addr);   /* [yabause] vdp1.cpp */

#if YAB_PERF_DEEP
static unsigned int v1rb_t0;   /* [yabause] start of the frame buffer read back (YP_T_V1RB) */
#endif
void VIDOGLVdp1ReadFrameBuffer(u32 type, u32 addr, void * out) {
  /* [yabause] a word VDP1 cannot have drawn comes from the CPU copy without turning the shadow on (see
     VIDSoftShadowOutside, vidsoft.c: Castlevania SOTN item graphics, stalls and invisible items) */
  if (VIDSoftShadowOutside(addr))
  {
    if (type == 1)
      *(u16 *)out = (u16)Vdp1FrameBufferCpuRead(1, addr);
    else if (type == 2)
      *(u32 *)out = Vdp1FrameBufferCpuRead(2, addr);
    return;
  }
  /* [yabause] reads come from the VDP1 shadow frame buffer (exact words, see VIDSoftShadowEnable) */
  if (!g_v1shadow) VIDSoftShadowEnable();   /* drawn in software up to this read (vidsoft.c): no GPU read back */
  if (g_v1shadow) { VIDSoftShadowRead(type, addr, out); return; }
  /* [yabause] Words past the drawn picture (rows below rheight, columns past rwidth) are not in the read
     back of the GPU frame buffer, and their index went outside it. Games keep data there: Night Warriors
     stores its palettes in the rows below the screen (0x25CBA820, row 234) and copies them back to work
     RAM, so the characters came out in one colour. They come from the CPU copy of the draw buffer, where
     every CPU write lands (vdp1.cpp). */
  {
    const int ln = (int)(addr >> 10);
    const int px = (int)((addr & 0x3FF) >> 1) + (type == 2 ? 1 : 0);
    if (ln >= _Ygl->rheight || px >= _Ygl->rwidth)
    {
      if (type == 1)
        *(u16 *)out = (u16)Vdp1FrameBufferCpuRead(1, addr);
      else if (type == 2)
        *(u32 *)out = Vdp1FrameBufferCpuRead(2, addr);
      return;
    }
  }
  if (_Ygl->smallfbo == 0) {

    glGenFramebuffers(1, &_Ygl->smallfbo);
    YGLLOG("glGenFramebuffers %d\n", _Ygl->smallfbo );
    glGenTextures(1, &_Ygl->smallfbotex);
    YGLLOG("glGenTextures %d\n",_Ygl->smallfbotex );
    glBindTexture(GL_TEXTURE_2D, _Ygl->smallfbotex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, _Ygl->rwidth, _Ygl->rheight, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    YGLLOG("glTexImage2D %d\n",_Ygl->smallfbotex );

    glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->smallfbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->smallfbotex, 0);

    glGenBuffers(1, &_Ygl->vdp1pixelBufferID);
     YGLLOG("glGenBuffers %d\n",_Ygl->vdp1pixelBufferID);
     if( _Ygl->vdp1pixelBufferID == 0 ){
        YGLLOG("Fail to glGenBuffers %X",glGetError());
     }
    glBindBuffer(GL_PIXEL_PACK_BUFFER, _Ygl->vdp1pixelBufferID);
    glBufferData(GL_PIXEL_PACK_BUFFER, _Ygl->rwidth*_Ygl->rheight * 4, NULL, GL_DYNAMIC_READ);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
  }

  if (_Ygl->pFrameBuffer == NULL){
#if 0
    glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[((_Ygl->drawframe ^ 0x01) & 0x01)], 0);
    glBindFramebuffer(GL_READ_FRAMEBUFFER, _Ygl->vdp1fbo);
    glBindFramebuffer(GL_DRAW_FRAMEBUFFER, _Ygl->smallfbo);
    glBlitFramebuffer(0, 0, GlWidth, GlHeight, 0, 0, _Ygl->rwidth, _Ygl->rheight, GL_COLOR_BUFFER_BIT, GL_LINEAR);
#else
	/* [yabause] the CPU reads the frame buffer VDP1 draws into (VDP1 manual; vidsoft reads its back buffer
	   too), not the one on display. Burning Rangers draws a half size pass (system clip 176x112), reads it
	   back for its transparent effects and then draws the scene into the same buffer: with the displayed
	   buffer it got the previous scene, shown enlarged over the walls (black or flickering walls). */
    YPROF_T0(v1rb_t0);
	YglBlitFramebuffer(_Ygl->vdp1FrameBuff[_Ygl->drawframe], _Ygl->smallfbo, (float)_Ygl->rwidth / (float)GlWidth, (float)_Ygl->rheight / (float)GlHeight);
#endif
    glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->smallfbo);
    glBindBuffer(GL_PIXEL_PACK_BUFFER, _Ygl->vdp1pixelBufferID);
    YGLLOG("glReadPixels %d\n",_Ygl->vdp1pixelBufferID);
    glReadPixels(0, 0, _Ygl->rwidth, _Ygl->rheight, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    YGLLOG("VIDOGLVdp1ReadFrameBuffer %d\n", _Ygl->drawframe);
    _Ygl->pFrameBuffer = (unsigned int *)glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, _Ygl->rwidth *  _Ygl->rheight * 4, GL_MAP_READ_BIT);
    YPROF_T1(YP_T_V1RB, v1rb_t0);   /* [yabause] [PROF/FRM] v1rb: the read back waits for the GPU */
    YPROF_INC(YP_V1RB);
    glBindFramebuffer(GL_FRAMEBUFFER,0);

    if (_Ygl->pFrameBuffer==NULL)
    {
      switch (type)
      {
      case 1:
        *(u16*)out = 0x0000;
        break;
      case 2:
        *(u32*)out = 0x00000000;
        break;
      }
      return;
    }

  }

  {
  const int Line = (addr >> 10); // *((float)(GlHeight) / (float)_Ygl->rheight);
  const int Pix = ((addr & 0x3FF) >> 1); // *((float)(GlWidth) / (float)_Ygl->rwidth);
  const int index = (_Ygl->rheight - 1 - Line)*(_Ygl->rwidth* 4) + Pix * 4;

  switch (type)
  {
  case 1:
    {
      u8 r = *((u8*)(_Ygl->pFrameBuffer) + index);
      u8 g = *((u8*)(_Ygl->pFrameBuffer) + index + 1);
      u8 b = *((u8*)(_Ygl->pFrameBuffer) + index + 2);
      //*(u16*)out = ((val & 0x1f) << 10) | ((val >> 1) & 0x3e0) | ((val >> 11) & 0x1F) | 0x8000;
      if (*((u8*)(_Ygl->pFrameBuffer) + index + 3) == 0)   /* [yabause] not drawn: 0x0000 (see case 2) */
        *(u16*)out = 0x0000;
      else
      *(u16*)out = ((r >> 3) & 0x1f) | (((g >> 3) & 0x1f) << 5) | (((b >> 3) & 0x1F)<<10) | 0x8000;
    }
    break;
  case 2:
    {

      u32 r = *((u8*)(_Ygl->pFrameBuffer) + index);
      u32 g = *((u8*)(_Ygl->pFrameBuffer) + index + 1);
      u32 b = *((u8*)(_Ygl->pFrameBuffer) + index + 2);
      u32 r2 = *((u8*)(_Ygl->pFrameBuffer) + index+4);
      u32 g2 = *((u8*)(_Ygl->pFrameBuffer) + index + 5);
      u32 b2 = *((u8*)(_Ygl->pFrameBuffer) + index + 6);

      if (r != 0)
      {
        int a=0;
      }

      /*  BBBBBGGGGGRRRRR */
      //*(u16*)out = ((val & 0x1f) << 10) | ((val >> 1) & 0x3e0) | ((val >> 11) & 0x1F) | 0x8000;
      /* [yabause] a pixel VDP1 did not draw (alpha 0: erased with colour 0) reads as 0x0000 like on the
         hardware, not as 0x8000. Sega Ages OutRun reads back empty frame buffer areas and copies them into
         VDP2 VRAM as NBG2/NBG3 characters: 0x8000 there became black stripes over the whole screen. */
      {
        const u32 a  = *((u8*)(_Ygl->pFrameBuffer) + index + 3);
        const u32 a2 = *((u8*)(_Ygl->pFrameBuffer) + index + 7);
        const u32 lo = a2 ? ((((r2 >> 3) & 0x1f) | (((g2 >> 3) & 0x1f) << 5) | (((b2 >> 3) & 0x1F)<<10) | 0x8000)) : 0;
        const u32 hi = a  ? ((((r  >> 3) & 0x1f) | (((g  >> 3) & 0x1f) << 5) | (((b  >> 3) & 0x1F)<<10) | 0x8000)) : 0;
        *(u32*)out = lo | (hi << 16);
      }

    }
    break;
  }
  }

}


//////////////////////////////////////////////////////////////////////////////

int YglGLInit(int width, int height) {
   int status;
   GLuint error;
   const char* extensions;

   YglV1RecolorForget();   /* [yabause] the frame buffers are made again */
   glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT);

   YglLoadIdentity(&_Ygl->mtxModelView);
   YglOrtho(&_Ygl->mtxModelView,0.0f, 320.0f, 224.0f, 0.0f, 10.0f, 0.0f);

   YglLoadIdentity(&_Ygl->mtxTexture);
   YglOrtho(&_Ygl->mtxTexture,-width, width, -height, height, 1.0f, 0.0f );


   glEnable(GL_BLEND);
   glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

   glDisable(GL_DEPTH_TEST);
   glDepthFunc(GL_GEQUAL);
   glClearDepthf(0.0f);
   
   glCullFace(GL_FRONT_AND_BACK);
   glDisable(GL_CULL_FACE);
   glDisable(GL_DITHER);

   glGetError();

   glPixelStorei(GL_PACK_ALIGNMENT, 1);
   glPixelStorei(GL_UNPACK_ALIGNMENT, 1);

   YGLLOG("YglGLInit(%d,%d)\n",GlWidth,GlHeight );

   if( _Ygl->texture == 0 )
      glGenTextures(1, &_Ygl->texture);

  glGenBuffers(1, &_Ygl->pixelBufferID);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
  glBufferData(GL_PIXEL_UNPACK_BUFFER, width * height * 4, NULL, GL_STREAM_DRAW);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
   glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
   if( (error = glGetError()) != GL_NO_ERROR )
   {
      YGLLOG("Fail to init YglTM->texture %04X", error);
      return -1;
   }
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);

   YglTM->texture = (unsigned int *)glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, width * height * 4, GL_MAP_WRITE_BIT|GL_MAP_INVALIDATE_BUFFER_BIT);
   if( (error = glGetError()) != GL_NO_ERROR )
   {
      YGLLOG("Fail to init YglTM->texture %04X", error);
      return -1;
   }
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

   glDeleteTextures(2,_Ygl->vdp1FrameBuff);
   glGenTextures(2,_Ygl->vdp1FrameBuff);
   glBindTexture(GL_TEXTURE_2D,_Ygl->vdp1FrameBuff[0]);
   glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, GlWidth, GlHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,NULL);
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

   glBindTexture(GL_TEXTURE_2D,_Ygl->vdp1FrameBuff[1]);
   glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, GlWidth, GlHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,NULL);
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);


   _Ygl->pFrameBuffer = NULL;

   extensions = (const char*)glGetString(GL_EXTENSIONS);
   if( extensions != NULL && strstr(extensions, "packed_depth_stencil") != NULL )
   {
      if( _Ygl->rboid_depth != 0 ) glDeleteRenderbuffers(1,&_Ygl->rboid_depth);
      glGenRenderbuffers(1, &_Ygl->rboid_depth);
      glBindRenderbuffer(GL_RENDERBUFFER,_Ygl->rboid_depth);
      glRenderbufferStorage(GL_RENDERBUFFER,  GL_DEPTH24_STENCIL8, GlWidth, GlHeight);
      _Ygl->rboid_stencil = _Ygl->rboid_depth;

   }else{
      if( _Ygl->rboid_depth != 0 ) glDeleteRenderbuffers(1,&_Ygl->rboid_depth);
      glGenRenderbuffers(1, &_Ygl->rboid_depth);
      glBindRenderbuffer(GL_RENDERBUFFER,_Ygl->rboid_depth);
      glRenderbufferStorage(GL_RENDERBUFFER,  GL_DEPTH_COMPONENT16, GlWidth, GlHeight);

      if( _Ygl->rboid_stencil != 0 ) glDeleteRenderbuffers(1,&_Ygl->rboid_stencil);
      glGenRenderbuffers(1, &_Ygl->rboid_stencil);
      glBindRenderbuffer(GL_RENDERBUFFER,_Ygl->rboid_stencil);
      glRenderbufferStorage(GL_RENDERBUFFER,  GL_STENCIL_INDEX8, GlWidth, GlHeight);
   }


   glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[0], 0);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_depth);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_stencil);
   status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
   if( status != GL_FRAMEBUFFER_COMPLETE )
   {
      YGLLOG("YglGLInit:Framebuffer status = %08X\n", status );
   }
   glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
   glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

   glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[1], 0);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_depth);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_stencil);
   glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
   glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);

   glBindFramebuffer(GL_FRAMEBUFFER, 0 );
   glBindTexture(GL_TEXTURE_2D,_Ygl->texture);



   return 0;
}

//////////////////////////////////////////////////////////////////////////////

int YglScreenInit(int r, int g, int b, int d) {

   return 0;
/*
   YuiSetVideoAttribute(RED_SIZE, r);
   YuiSetVideoAttribute(GREEN_SIZE, g);
   YuiSetVideoAttribute(BLUE_SIZE, b);
   YuiSetVideoAttribute(DEPTH_SIZE, d);
   return (YuiSetVideoMode(320, 224, 32, 0) == 0);
*/
}

void YuiSetVideoAttribute(int type, int val){return;}


//////////////////////////////////////////////////////////////////////////////


int YglInit(int width, int height, unsigned int depth) {
   unsigned int i,j;
   GLuint status;
   void * dataPointer=NULL;
   const char* extensions;

   YGLLOG("YglInit(%d,%d,%d);",width,height,depth );

   /* [yabause] the GL objects of the previous context (a game launched again) are gone: forget their names */
   YglV1CpuWriteReset();
   YglBlitResetPrograms();

   YglTMInit(width, height);

   if ((_Ygl = (Ygl *) malloc(sizeof(Ygl))) == NULL)
      return -1;

   memset(_Ygl,0,sizeof(Ygl));

   _Ygl->depth = depth;
   _Ygl->rwidth = 320;
   _Ygl->rheight = 240;

   if ((_Ygl->levels = (YglLevel *) malloc(sizeof(YglLevel) * (depth+1))) == NULL)
      return -1;
   yglm_levels_at_init = _Ygl->levels;

   memset(_Ygl->levels,0,sizeof(YglLevel) * (depth+1) );
   for(i = 0;i < (depth+1) ;i++) {
     _Ygl->levels[i].prgcurrent = 0;
     _Ygl->levels[i].uclipcurrent = 0;
     _Ygl->levels[i].prgcount = 1;
     _Ygl->levels[i].prg = (YglProgram*)malloc(sizeof(YglProgram)*_Ygl->levels[i].prgcount);
     memset(  _Ygl->levels[i].prg,0,sizeof(YglProgram)*_Ygl->levels[i].prgcount);
     if( _Ygl->levels[i].prg == NULL ) return -1;

     for(j = 0;j < _Ygl->levels[i].prgcount; j++) {
        _Ygl->levels[i].prg[j].prg=0;
        _Ygl->levels[i].prg[j].currentQuad = 0;
        _Ygl->levels[i].prg[j].maxQuad = 12 * 2000;
        if ((_Ygl->levels[i].prg[j].quads = (float *) malloc(_Ygl->levels[i].prg[j].maxQuad * sizeof(float))) == NULL)
            return -1;

        if ((_Ygl->levels[i].prg[j].textcoords = (float *) malloc(_Ygl->levels[i].prg[j].maxQuad * sizeof(float) * 2)) == NULL)
            return -1;

        if ((_Ygl->levels[i].prg[j].vertexAttribute2 = (float *) calloc(_Ygl->levels[i].prg[j].maxQuad * 2, sizeof(float))) == NULL)
            return -1;
        if ((_Ygl->levels[i].prg[j].vertexAttribute = (float *) malloc(_Ygl->levels[i].prg[j].maxQuad * sizeof(float)*2)) == NULL)
            return -1;
      }
   }

#if defined(_USEGLEW_)
   glewInit();
#endif
   YglGLInit(width, height);

   if( YglProgramInit() != 0 )
   {
      YuiErrorMsg("Fail to YglProgramInit\n");
      return -1;
   }

   _Ygl->drawframe = 0;
   _Ygl->readframe = 1;

   glDeleteTextures(2,_Ygl->vdp1FrameBuff);   /* [yabause] YglGLInit has just made two: they were left behind */
   glGenTextures(2,_Ygl->vdp1FrameBuff);
   glBindTexture(GL_TEXTURE_2D,_Ygl->vdp1FrameBuff[0]);
   glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, GlWidth, GlHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,NULL);
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

   glBindTexture(GL_TEXTURE_2D,_Ygl->vdp1FrameBuff[1]);
   glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, GlWidth, GlHeight, 0, GL_RGBA, GL_UNSIGNED_BYTE,NULL);
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST );
   glTexParameteri( GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST );
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
   glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

   extensions = (const char*)glGetString(GL_EXTENSIONS);
   if( extensions != NULL && strstr(extensions, "packed_depth_stencil") != NULL )
   {
      if( _Ygl->rboid_depth != 0 ) glDeleteRenderbuffers(1,&_Ygl->rboid_depth);
      glGenRenderbuffers(1, &_Ygl->rboid_depth);
      glBindRenderbuffer(GL_RENDERBUFFER,_Ygl->rboid_depth);
      glRenderbufferStorage(GL_RENDERBUFFER,  GL_DEPTH24_STENCIL8, GlWidth, GlHeight);
      _Ygl->rboid_stencil = _Ygl->rboid_depth;

   }else{
      if( _Ygl->rboid_depth != 0 ) glDeleteRenderbuffers(1,&_Ygl->rboid_depth);
      glGenRenderbuffers(1, &_Ygl->rboid_depth);
      glBindRenderbuffer(GL_RENDERBUFFER,_Ygl->rboid_depth);
      glRenderbufferStorage(GL_RENDERBUFFER,  GL_DEPTH_COMPONENT16, GlWidth, GlHeight);

      if( _Ygl->rboid_stencil != 0 ) glDeleteRenderbuffers(1,&_Ygl->rboid_stencil);
      glGenRenderbuffers(1, &_Ygl->rboid_stencil);
      glBindRenderbuffer(GL_RENDERBUFFER,_Ygl->rboid_stencil);
      glRenderbufferStorage(GL_RENDERBUFFER,  GL_STENCIL_INDEX8, GlWidth, GlHeight);
   }

   glGenFramebuffers(1,&_Ygl->vdp1fbo);
   glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[0], 0);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_depth);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_stencil);
   status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
   if( status != GL_FRAMEBUFFER_COMPLETE )
   {
      YGLLOG("YglInit: Framebuffer status = %08X\n", status );
      return -1;
   }

   _Ygl->smallfbo = 0;
   _Ygl->smallfbotex = 0;

   glBindFramebuffer(GL_FRAMEBUFFER, 0 );

   _Ygl->st = 0;
   _Ygl->msglength = 0;

   return 0;
}


//////////////////////////////////////////////////////////////////////////////

void YglDeInit(void) {
   unsigned int i,j;

   YglTMDeInit();
   YglV1CpuWriteReset();   /* [yabause] CPU write buffers of the VDP1 frame buffer (vidogl.c) */

   if (_Ygl)
   {
      if (_Ygl->levels)
      {
         for (i = 0; i < (_Ygl->depth+1); i++)
         {
         for (j = 0; j < _Ygl->levels[i].prgcount; j++)
         {
            if (_Ygl->levels[i].prg[j].quads)
            free(_Ygl->levels[i].prg[j].quads);
            if (_Ygl->levels[i].prg[j].textcoords)
            free(_Ygl->levels[i].prg[j].textcoords);
            if (_Ygl->levels[i].prg[j].vertexAttribute2)
            free(_Ygl->levels[i].prg[j].vertexAttribute2);
            if (_Ygl->levels[i].prg[j].vertexAttribute)
            free(_Ygl->levels[i].prg[j].vertexAttribute);
         }
         free(_Ygl->levels[i].prg);
         }
         free(_Ygl->levels);
      }

      free(_Ygl);
      _Ygl = NULL;
   }

}

void YglStartWindow( vdp2draw_struct * info, int win0, int logwin0, int win1, int logwin1, int mode )
{
   YglLevel   *level;
   YglProgram *program;
   level = &_Ygl->levels[info->priority];
   YglProgramChange(level,PG_VDP2_STARTWINDOW);
   program = &level->prg[level->prgcurrent];
   program->bwin0 = win0;
   program->logwin0 = logwin0;
   program->bwin1 = win1;
   program->logwin1 = logwin1;
   program->winmode = mode;

}

void YglEndWindow( vdp2draw_struct * info )
{
   YglLevel   *level;
   level = &_Ygl->levels[info->priority];
   YglProgramChange(level,PG_VDP2_ENDWINDOW);
}


//////////////////////////////////////////////////////////////////////////////

YglProgram * YglGetProgram( YglSprite * input, int prg )
{
   YglLevel   *level;
   YglProgram *program;
   float checkval;

   if (input->priority > 8 || input->priority < 0) {   /* [yabause] also negative */
      VDP1LOG("sprite with priority %d\n", input->priority);
      return NULL;
   }

   level = &_Ygl->levels[input->priority];
   /* [yabause] consistency checks (crash in YglCachedQuadOffset with MSVC) */
   if (_Ygl->levels != yglm_levels_at_init)
   {
      yglm_bad("levels pointer", (int)(size_t)_Ygl->levels, (int)(size_t)yglm_levels_at_init);
      return NULL;
   }
   if (level->prg == NULL || level->prgcurrent < 0 || level->prgcurrent >= level->prgcount)
   {
      yglm_bad("layer", level->prgcurrent, level->prgcount);
      return NULL;
   }

   level->blendmode |= (input->blendmode&0x03);

   /* [yabause] a new user clipping rectangle with the same mode needs its own stencil too: Duke Nukem 3D
      sets one per group of floor polygons, and the floor vanished outside the first rectangle */
   if( input->uclipmode != level->uclipcurrent ||
       ((input->uclipmode == 0x02 || input->uclipmode == 0x03) &&
        (level->ux1 != Vdp1Regs->userclipX1 || level->uy1 != Vdp1Regs->userclipY1 ||
         level->ux2 != Vdp1Regs->userclipX2 || level->uy2 != Vdp1Regs->userclipY2)) )
   {
      if( input->uclipmode == 0x02 || input->uclipmode == 0x03 )
      {
         YglProgramChange(level,PG_VFP1_STARTUSERCLIP);
         program = &level->prg[level->prgcurrent];
         program->uClipMode = input->uclipmode;
         if( level->ux1 != Vdp1Regs->userclipX1 || level->uy1 != Vdp1Regs->userclipY1 ||
            level->ux2 != Vdp1Regs->userclipX2 || level->uy2 != Vdp1Regs->userclipY2 )
         {
            program->ux1=Vdp1Regs->userclipX1;
            program->uy1=Vdp1Regs->userclipY1;
            program->ux2=Vdp1Regs->userclipX2;
            program->uy2=Vdp1Regs->userclipY2;
            level->ux1=Vdp1Regs->userclipX1;
            level->uy1=Vdp1Regs->userclipY1;
            level->ux2=Vdp1Regs->userclipX2;
            level->uy2=Vdp1Regs->userclipY2;
         }else{
            program->ux1=-1;
            program->uy1=-1;
            program->ux2=-1;
            program->uy2=-1;
         }
      }else{
         YglProgramChange(level,PG_VFP1_ENDUSERCLIP);
         program = &level->prg[level->prgcurrent];
         program->uClipMode = input->uclipmode;
      }
      level->uclipcurrent = input->uclipmode;

   }

   checkval = (float)(input->cor) / 255.0f;
   if (checkval != level->prg[level->prgcurrent].color_offset_val[0])
   {
	   YglProgramChange(level, prg);
   } else if( level->prg[level->prgcurrent].prgid != prg ) {
      YglProgramChange(level,prg);
   }
// for polygon debug
//   else if (prg == PG_VFP1_GOURAUDSAHDING ){
//	   YglProgramChange(level, prg);
//   }
   program = &level->prg[level->prgcurrent];
   if (program->quads == NULL || program->textcoords == NULL || program->vertexAttribute == NULL || program->vertexAttribute2 == NULL ||
       program->currentQuad < 0 || program->currentQuad > program->maxQuad)
   {
      yglm_bad("program", program->currentQuad, program->maxQuad);
      return NULL;
   }

   if (program->currentQuad == program->maxQuad) {
      program->maxQuad += 12*128;
	  program->quads = (float *)realloc(program->quads, program->maxQuad * sizeof(float));
      program->textcoords = (float *) realloc(program->textcoords, program->maxQuad * sizeof(float) * 2);
      program->vertexAttribute = (float *) realloc(program->vertexAttribute, program->maxQuad * sizeof(float)*2);
      program->vertexAttribute2 = (float *) realloc(program->vertexAttribute2, program->maxQuad * sizeof(float)*2);
      YglCacheReset();
   }

   return program;
}

void YglQuadOffset(YglSprite * input, YglTexture * output, YglCache * c, int cx, int cy, float sx, float sy ) {
	unsigned int x, y;
	YglProgram *program;
	texturecoordinate_struct *tmp;
	int prg = PG_NORMAL;
	float * pos;
	//float * vtxa;

	int vHeight;

	if ((input->blendmode & 0x03) == 2)
	{
		prg = PG_VDP2_ADDBLEND;
	}

  if (input->linescreen){
    prg = PG_LINECOLOR_INSERT;
  }

  
	program = YglGetProgram(input, prg);
	if (program == NULL) return;


	program->color_offset_val[0] = (float)(input->cor) / 255.0f;
	program->color_offset_val[1] = (float)(input->cog) / 255.0f;
	program->color_offset_val[2] = (float)(input->cob) / 255.0f;
	program->color_offset_val[3] = 0;
	//info->cor

	vHeight = input->vertices[5] - input->vertices[1];

	pos = program->quads + program->currentQuad;
	pos[0] = (input->vertices[0] - cx) * sx;
	pos[1] = input->vertices[1] * sy;
	pos[2] = (input->vertices[2] - cx) * sx;
	pos[3] = input->vertices[3] * sy;
	pos[4] = (input->vertices[4] - cx) * sx;
	pos[5] = input->vertices[5] * sy;
	pos[6] = (input->vertices[0] - cx) * sx;
	pos[7] = (input->vertices[1]) * sy;
	pos[8] = (input->vertices[4] - cx)*sx;
	pos[9] = input->vertices[5] * sy;
	pos[10] = (input->vertices[6] - cx) * sx;
	pos[11] = input->vertices[7] * sy;

	// vtxa = (program->vertexAttribute + (program->currentQuad * 2));
	// memset(vtxa,0,sizeof(float)*24);

	tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));

	program->currentQuad += 12;
	YglTMAllocate(output, input->w, input->h, &x, &y);
	if (output->textdata == NULL){
		abort();
	}


	tmp[0].r = tmp[1].r = tmp[2].r = tmp[3].r = tmp[4].r = tmp[5].r = 0; // these can stay at 0

	/*
	0 +---+ 1
	  |   |
	  +---+ 2
	3 +---+
	  |   |
	5 +---+ 4
	*/

	if (input->flip & 0x1) {
		tmp[0].s = tmp[3].s = tmp[5].s = (float)(x + input->w) - ATLAS_BIAS;
		tmp[1].s = tmp[2].s = tmp[4].s = (float)(x)+ATLAS_BIAS;
	}
	else {
		tmp[0].s = tmp[3].s = tmp[5].s = (float)(x)+ATLAS_BIAS;
		tmp[1].s = tmp[2].s = tmp[4].s = (float)(x + input->w) - ATLAS_BIAS;
	}
	if (input->flip & 0x2) {
		tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + input->h - cy) - ATLAS_BIAS;
		tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + input->h - (cy+vHeight) ) + ATLAS_BIAS;
	}
	else {
		tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + cy ) + ATLAS_BIAS;
		tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + (cy + vHeight)) - ATLAS_BIAS;
	}

	c->x = x; 
	c->y = y; 

	tmp[0].q = 1.0f;
	tmp[1].q = 1.0f;
	tmp[2].q = 1.0f;
	tmp[3].q = 1.0f;
	tmp[4].q = 1.0f;
	tmp[5].q = 1.0f;
}



float * YglQuad(YglSprite * input, YglTexture * output, YglCache * c) {
   unsigned int x, y;
   YglProgram *program;
   texturecoordinate_struct *tmp;
   float q[4];
   int prg = PG_NORMAL;
   float * pos;
   //float * vtxa;


   if( (input->blendmode&0x03) == 2 )
   {
      prg = PG_VDP2_ADDBLEND;
   }else if( input->blendmode == 0x80 )
   {
      prg = PG_VFP1_HALFTRANS;
   }else if( input->priority == 8 )
   {
      prg = PG_VDP1_NORMAL;
   }

   if (input->linescreen){
     prg = PG_LINECOLOR_INSERT;
   }

   program = YglGetProgram(input,prg);
   if( program == NULL ) return NULL;


   program->color_offset_val[0] = (float)(input->cor)/255.0f;
   program->color_offset_val[1] = (float)(input->cog)/255.0f;
   program->color_offset_val[2] = (float)(input->cob)/255.0f;
   program->color_offset_val[3] = 0;
   //info->cor

   pos = program->quads + program->currentQuad;
   pos[0] = input->vertices[0];
   pos[1] = input->vertices[1];
   pos[2] = input->vertices[2];
   pos[3] = input->vertices[3];
   pos[4] = input->vertices[4];
   pos[5] = input->vertices[5];
   pos[6] = input->vertices[0];
   pos[7] = input->vertices[1];
   pos[8] = input->vertices[4];
   pos[9] = input->vertices[5];
   pos[10] = input->vertices[6];
   pos[11] = input->vertices[7];

  // vtxa = (program->vertexAttribute + (program->currentQuad * 2));
  // memset(vtxa,0,sizeof(float)*24);

   tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));

   program->currentQuad += 12;
   YglTMAllocate(output, input->w, input->h, &x, &y);
   if (output->textdata == NULL){
	   abort();
   }


   tmp[0].r = tmp[1].r = tmp[2].r = tmp[3].r = tmp[4].r = tmp[5].r = 0; // these can stay at 0

   /*
     0 +---+ 1
       |   |
       +---+ 2
     3 +---+
       |   |
     5 +---+ 4
   */

   if (input->flip & 0x1) {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x + input->w) - ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x)+ ATLAS_BIAS;
   } else {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x) + ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x + input->w)-ATLAS_BIAS;
   }
   if (input->flip & 0x2) {
      tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + input->h)-ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y)+ATLAS_BIAS;
   } else {
	   tmp[0].t = tmp[1].t = tmp[3].t = (float)(y) + ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + input->h)-ATLAS_BIAS;
   }

   if( c != NULL )
   {
      switch(input->flip) {
        case 0:
			c->x = *(program->textcoords + ((program->currentQuad - 12) * 2));   // upper left coordinates(0)
			c->y = *(program->textcoords + ((program->currentQuad - 12) * 2) + 1); // upper left coordinates(0)
          break;
        case 1:
			c->x = *(program->textcoords + ((program->currentQuad - 10) * 2));   // upper left coordinates(0)
			c->y = *(program->textcoords + ((program->currentQuad - 10) * 2) + 1); // upper left coordinates(0)
          break;
       case 2:
		   c->x = *(program->textcoords + ((program->currentQuad - 2) * 2));   // upper left coordinates(0)
		   c->y = *(program->textcoords + ((program->currentQuad - 2) * 2) + 1); // upper left coordinates(0)
          break;
       case 3:
		   c->x = *(program->textcoords + ((program->currentQuad - 4) * 2));   // upper left coordinates(0)
		   c->y = *(program->textcoords + ((program->currentQuad - 4) * 2) + 1); // upper left coordinates(0)
          break;
      }
   }


   if( input->dst == 1 )
   {
      YglCalcTextureQ(input->vertices,q);
      tmp[0].s *= q[0];
      tmp[0].t *= q[0];
      tmp[1].s *= q[1];
      tmp[1].t *= q[1];
      tmp[2].s *= q[2];
      tmp[2].t *= q[2];
      tmp[3].s *= q[0];
      tmp[3].t *= q[0];
      tmp[4].s *= q[2];
      tmp[4].t *= q[2];
      tmp[5].s *= q[3];
      tmp[5].t *= q[3];
      tmp[0].q = q[0];
      tmp[1].q = q[1];
      tmp[2].q = q[2];
      tmp[3].q = q[0];
      tmp[4].q = q[2];
      tmp[5].q = q[3];
   }else{
      tmp[0].q = 1.0f;
      tmp[1].q = 1.0f;
      tmp[2].q = 1.0f;
      tmp[3].q = 1.0f;
      tmp[4].q = 1.0f;
      tmp[5].q = 1.0f;
   }


   return 0;
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] VDP1 textures decoded on the GPU: a sprite command (Vdp1GpuTex in vidogl.c) sets these
   around its YglQuadGrowShading call; the quad then gets no atlas space, texture coordinates in
   texels of the sprite and the parameters in attribute 3 (yglshaderes_hlsl.h). */
float yglm_v1p[4];
float yglm_v1shadow = 0.0f;
int yglm_v1p_on = 0;
int yglm_v1gpu_used = 0;

static void YglV1ParamWrite(float * v)
{
   int i;
   if (v == NULL)
      return;
   if (yglm_v1p_on)
   {
      for (i = 0; i < 6; i++)
      {
         v[i * 4 + 0] = yglm_v1p[0];
         v[i * 4 + 1] = yglm_v1p[1];
         v[i * 4 + 2] = yglm_v1p[2];
         v[i * 4 + 3] = yglm_v1p[3];
      }
      yglm_v1gpu_used = 1;
   }
   else
      memset(v, 0, sizeof(float) * 24);
}

/* [yabause] The VDP1 draws a distorted sprite by stepping its edges A-D and B-C together and filling
   the lines between them (Mednafen vdp1_sprite.cpp): the texture follows the bilinear mapping of the
   four corners. The q coordinates (YglCalcTextureQ) draw the perspective mapping instead; both are close
   while the quad is near a parallelogram, but when one edge is much shorter than the opposite one the
   perspective mapping gives most of the quad to the first texels, stretched into stripes (Duke Nukem 3D:
   the top of a wall at a grazing angle, an edge of 1 pixel against 29, q ratio 18). Such quads are split
   into affine cells whose corners move from the perspective position (q ratio up to YGLM_BIL_R0) to the
   bilinear one (YGLM_BIL_R1 and beyond), so the picture changes continuously when the camera moves.
   Large quads with two equal corners (triangles) take the bilinear mapping too: their q are all 1 and
   the two triangles split them at an arbitrary diagonal. Sizes: YGLM_BIL_EMIN, YGLM_BIL_CELL. */
#define YGLM_BIL_R0 4.0f
#define YGLM_BIL_R1 8.0f
#define YGLM_BIL_N  4      /* most cells a side */
#define YGLM_BIL_EMIN 8.0f /* least |A - B + C - D| in pixels */
#define YGLM_BIL_CELL 12.0f /* least cell side in pixels */

/* homography of the unit square onto the quad A (0,0), B (1,0), C (1,1), D (0,1) (Heckbert): the
   perspective mapping the q coordinates draw. 0 if the quad is not convex */
static int YglQuadHomography(const float *v, float *hm)
{
   const float sx = v[0] - v[2] + v[4] - v[6], sy = v[1] - v[3] + v[5] - v[7];
   float dx1, dx2, dy1, dy2, den, g, h;
   if (IS_ZERO(sx) && IS_ZERO(sy))
   {
      g = h = 0.0f;
   }
   else
   {
      dx1 = v[2] - v[4]; dx2 = v[6] - v[4];
      dy1 = v[3] - v[5]; dy2 = v[7] - v[5];
      den = dx1 * dy2 - dx2 * dy1;
      if (IS_ZERO(den))
         return 0;
      g = (sx * dy2 - dx2 * sy) / den;
      h = (dx1 * sy - sx * dy1) / den;
   }
   if (1.0f + g <= 0.001f || 1.0f + h <= 0.001f || 1.0f + g + h <= 0.001f)
      return 0;
   hm[0] = v[2] - v[0] + g * v[2]; hm[1] = v[6] - v[0] + h * v[6]; hm[2] = v[0];
   hm[3] = v[3] - v[1] + g * v[3]; hm[4] = v[7] - v[1] + h * v[7]; hm[5] = v[1];
   hm[6] = g; hm[7] = h;
   return 1;
}

static float YglLen(float x1, float y1, float x2, float y2)
{
   return (float)sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
}

/* Splits the quad just written (the last 6 vertices of the program, q not applied yet) when its
   mapping must be bilinear. 0: written as cells with q = 1; -1: nothing done, apply q as before */
static int YglQuadBilinear(YglProgram *program, const float *v, const float *q)
{
   const int base = program->currentQuad - 12;
   texturecoordinate_struct tc[4], *tp;
   float col[4][4], a2[4], hm[8], w, mn, mx, ex, ey, *pos, *va, *vb;
   float lu, lv;
   int Nu, Nv, need, i, j, k, c, tri, has_a2;
   static const int corner[4] = { 0, 1, 2, 5 };    /* vertices A, B, C, D of the two triangles */
   static const int cellv[6] = { 0, 1, 2, 0, 2, 3 };

   if (base < 0)
      return -1;
   tri = 0;
   for (i = 0; i < 4; i++)
   {
      j = (i + 1) & 3;
      if (v[i * 2] == v[j * 2] && v[i * 2 + 1] == v[j * 2 + 1])
         tri = 1;
   }
   if (tri)
      w = 1.0f;
   else
   {
      mn = mx = q[0];
      for (i = 1; i < 4; i++)
      {
         if (q[i] < mn) mn = q[i];
         if (q[i] > mx) mx = q[i];
      }
      if (mn <= 0.0f)
         w = 1.0f;
      else if (mx <= YGLM_BIL_R0 * mn)
         return -1;
      else if (mx >= YGLM_BIL_R1 * mn)
         w = 1.0f;
      else
         w = (mx / mn - YGLM_BIL_R0) / (YGLM_BIL_R1 - YGLM_BIL_R0);
   }
   if (w < 1.0f && !YglQuadHomography(v, hm))
      w = 1.0f;

   /* cells: the bilinear mapping differs from an affine one by |A - B + C - D| / 4 at the centre at
      most, so quads under YGLM_BIL_EMIN keep the two triangles. Cells of at least YGLM_BIL_CELL pixels a
      side: the Xbox 360 GPU shades pixels in groups (2x2 quads, vectors of 64) and small triangles waste
      most of the work (cells of 2-3 pixels made Fighters Megamix drop below 60 fps). The two directions
      are split apart, so a wedge (Duke Nukem 3D, 47 x 29 pixels) still gets 3 x 2 cells */
   ex = v[0] - v[2] + v[4] - v[6];
   ey = v[1] - v[3] + v[5] - v[7];
   if (ex * ex + ey * ey < YGLM_BIL_EMIN * YGLM_BIL_EMIN)
      return -1;
   lu = YglLen(v[0], v[1], v[2], v[3]);
   lv = YglLen(v[6], v[7], v[4], v[5]);
   if (lv > lu) lu = lv;
   Nu = (int)(lu / YGLM_BIL_CELL);
   lu = YglLen(v[0], v[1], v[6], v[7]);
   lv = YglLen(v[2], v[3], v[4], v[5]);
   if (lv > lu) lu = lv;
   Nv = (int)(lu / YGLM_BIL_CELL);
   if (Nu > YGLM_BIL_N) Nu = YGLM_BIL_N;
   if (Nv > YGLM_BIL_N) Nv = YGLM_BIL_N;
   if (Nu < 1) Nu = 1;
   if (Nv < 1) Nv = 1;
   if (Nu * Nv < 2)
      return -1;
   need = 12 * Nu * Nv;

   /* the corners as written: texture coordinates (flips included), gouraud colours, GPU decode */
   tp = (texturecoordinate_struct *)(program->textcoords + base * 2);
   va = program->vertexAttribute + base * 2;
   for (i = 0; i < 4; i++)
   {
      tc[i] = tp[corner[i]];
      for (c = 0; c < 4; c++)
         col[i][c] = va[corner[i] * 4 + c];
   }
   has_a2 = (program->vertexAttribute2 != NULL);
   for (c = 0; c < 4; c++)
      a2[c] = has_a2 ? program->vertexAttribute2[base * 2 + c] : 0.0f;

   if (base + need > program->maxQuad)
   {
      while (base + need > program->maxQuad)
         program->maxQuad += 12 * 128;
      program->quads = (float *)realloc(program->quads, program->maxQuad * sizeof(float));
      program->textcoords = (float *)realloc(program->textcoords, program->maxQuad * sizeof(float) * 2);
      program->vertexAttribute = (float *)realloc(program->vertexAttribute, program->maxQuad * sizeof(float) * 2);
      program->vertexAttribute2 = (float *)realloc(program->vertexAttribute2, program->maxQuad * sizeof(float) * 2);
      YglCacheReset();
      if (program->quads == NULL || program->textcoords == NULL || program->vertexAttribute == NULL)
      {
         yglm_bad("bilinear split", base, program->maxQuad);
         program->currentQuad = 0;
         return 0;
      }
   }

   pos = program->quads + base;
   tp = (texturecoordinate_struct *)(program->textcoords + base * 2);
   va = program->vertexAttribute + base * 2;
   vb = (has_a2 && program->vertexAttribute2 != NULL) ? program->vertexAttribute2 + base * 2 : NULL;
   for (j = 0; j < Nv; j++)
   {
      for (i = 0; i < Nu; i++)
      {
         for (k = 0; k < 6; k++)
         {
            const int cv = cellv[k];
            const float u = (float)(i + ((cv == 1 || cv == 2) ? 1 : 0)) / (float)Nu;
            const float t = (float)(j + ((cv == 2 || cv == 3) ? 1 : 0)) / (float)Nv;
            const float w0 = (1.0f - u) * (1.0f - t), w1 = u * (1.0f - t), w2 = u * t, w3 = (1.0f - u) * t;
            float x = w0 * v[0] + w1 * v[2] + w2 * v[4] + w3 * v[6];
            float y = w0 * v[1] + w1 * v[3] + w2 * v[5] + w3 * v[7];
            if (w < 1.0f)
            {
               const float d = hm[6] * u + hm[7] * t + 1.0f;
               const float px = (hm[0] * u + hm[1] * t + hm[2]) / d;
               const float py = (hm[3] * u + hm[4] * t + hm[5]) / d;
               x = px + w * (x - px);
               y = py + w * (y - py);
            }
            pos[0] = x;
            pos[1] = y;
            pos += 2;
            tp->s = w0 * tc[0].s + w1 * tc[1].s + w2 * tc[2].s + w3 * tc[3].s;
            tp->t = w0 * tc[0].t + w1 * tc[1].t + w2 * tc[2].t + w3 * tc[3].t;
            tp->r = tc[0].r;
            tp->q = 1.0f;
            tp++;
            for (c = 0; c < 4; c++)
               va[c] = w0 * col[0][c] + w1 * col[1][c] + w2 * col[2][c] + w3 * col[3][c];
            va += 4;
            if (vb != NULL)
            {
               for (c = 0; c < 4; c++)
                  vb[c] = a2[c];
               vb += 4;
            }
         }
      }
   }
   program->currentQuad = base + need;
   return 0;
}

int YglQuadGrowShading(YglSprite * input, YglTexture * output, float * colors,YglCache * c) {
   unsigned int x, y;
   YglProgram *program;
   texturecoordinate_struct *tmp;
   float * vtxa;
   float q[4];
   int prg = PG_VFP1_GOURAUDSAHDING;
   float * pos;


   if( (input->blendmode&0x03) == 2 )
   {
      prg = PG_VDP2_ADDBLEND;
   }else if( input->blendmode == 0x80 )
   {
      prg = PG_VFP1_GOURAUDSAHDING_HALFTRANS;
   }
   else if( input->blendmode == 0x40 && yglm_v1shadow_ok )
   {
      prg = PG_VFP1_GOURAUDSAHDING_SHADOW;   /* [yabause] VDP1 shadow (yglshaderes.c) */
   }

   if (input->linescreen){
     prg = PG_LINECOLOR_INSERT;
   }


   program = YglGetProgram(input,prg);
   if( program == NULL ) return -1;
   //YGLLOG( "program->quads = %X,%X,%d/%d\n",program->quads,program->vertexBuffer,program->currentQuad,program->maxQuad );
   if( program->quads == NULL ) {
       int a=0;
   }

   program->color_offset_val[0] = (float)(input->cor)/255.0f;
   program->color_offset_val[1] = (float)(input->cog)/255.0f;
   program->color_offset_val[2] = (float)(input->cob)/255.0f;
   program->color_offset_val[3] = 0;

   // Vertex
   pos = program->quads + program->currentQuad;

/*
   float dx = input->vertices[4] - input->vertices[0];
   float dy = input->vertices[5] - input->vertices[1];
 
   if (dx < 0.0 && dy < 0.0 ){
	   pos[0] = input->vertices[2*1 + 0]; // 1
	   pos[1] = input->vertices[2*1 + 1];
	   pos[2] = input->vertices[2 * 0 + 0]; // 0
	   pos[3] = input->vertices[2 * 0 + 1];
	   pos[4] = input->vertices[2 * 2 + 0]; // 2
	   pos[5] = input->vertices[2 * 2 + 1];
	   pos[6] = input->vertices[2 * 1 + 0]; // 1
	   pos[7] = input->vertices[2 * 1 + 1];
	   pos[8] = input->vertices[2 * 2 + 0]; // 2
	   pos[9] = input->vertices[2 * 2 + 1];
	   pos[10] = input->vertices[2 * 3 + 0]; //3
	   pos[11] = input->vertices[2 * 3 + 1];
   }
   else
*/  
   {
	   pos[0] = input->vertices[0];
	   pos[1] = input->vertices[1];
	   pos[2] = input->vertices[2];
	   pos[3] = input->vertices[3];
	   pos[4] = input->vertices[4];
	   pos[5] = input->vertices[5];
	   pos[6] = input->vertices[0];
	   pos[7] = input->vertices[1];
	   pos[8] = input->vertices[4];
	   pos[9] = input->vertices[5];
	   pos[10] = input->vertices[6];
	   pos[11] = input->vertices[7];
   }


   // Color
   vtxa = (program->vertexAttribute + (program->currentQuad * 2));
   if( colors == NULL ) {
      memset(vtxa,0,sizeof(float)*24);
   } else {
	   vtxa[0] = colors[0];
	   vtxa[1] = colors[1];
	   vtxa[2] = colors[2];
	   vtxa[3] = colors[3];

	   vtxa[4] = colors[4];
	   vtxa[5] = colors[5];
	   vtxa[6] = colors[6];
	   vtxa[7] = colors[7];

	   vtxa[8] = colors[8];
	   vtxa[9] = colors[9];
	   vtxa[10] = colors[10];
	   vtxa[11] = colors[11];

	   vtxa[12] = colors[0];
	   vtxa[13] = colors[1];
	   vtxa[14] = colors[2];
	   vtxa[15] = colors[3];

	   vtxa[16] = colors[8];
	   vtxa[17] = colors[9];
	   vtxa[18] = colors[10];
	   vtxa[19] = colors[11];

	   vtxa[20] = colors[12];
	   vtxa[21] = colors[13];
	   vtxa[22] = colors[14];
	   vtxa[23] = colors[15];
   }

   // texture
   tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));
   YglV1ParamWrite(program->vertexAttribute2 + (program->currentQuad * 2));   /* [yabause] */

   program->currentQuad += 12;

   if (yglm_v1p_on) { x = 0; y = 0; }   /* [yabause] decoded on the GPU: texels of the sprite */
   else YglTMAllocate(output, input->w, input->h, &x, &y);

   tmp[0].r = tmp[1].r = tmp[2].r = tmp[3].r = tmp[4].r = tmp[5].r = yglm_v1p_on ? yglm_v1shadow : 0.0f;   /* [yabause] normal shadow code for the GPU decode */

   if (input->flip & 0x1) {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x + input->w)-ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x)+ATLAS_BIAS;
   } else {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x)+ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x + input->w)-ATLAS_BIAS;
   }
   if (input->flip & 0x2) {
      tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + input->h)-ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y)+ATLAS_BIAS;
   } else {
      tmp[0].t = tmp[1].t = tmp[3].t = (float)(y)+ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + input->h)-ATLAS_BIAS;
   }

   if( c != NULL )
   {
      switch(input->flip) {
        case 0:
          c->x = *(program->textcoords + ((program->currentQuad - 12) * 2));   // upper left coordinates(0)
          c->y = *(program->textcoords + ((program->currentQuad - 12) * 2)+1); // upper left coordinates(0)
          break;
        case 1:
          c->x = *(program->textcoords + ((program->currentQuad - 10) * 2));   // upper left coordinates(0)
          c->y = *(program->textcoords + ((program->currentQuad - 10) * 2)+1); // upper left coordinates(0)
          break;
       case 2:
          c->x = *(program->textcoords + ((program->currentQuad - 2) * 2));   // upper left coordinates(0)
          c->y = *(program->textcoords + ((program->currentQuad - 2) * 2)+1); // upper left coordinates(0)
          break;
       case 3:
          c->x = *(program->textcoords + ((program->currentQuad - 4) * 2));   // upper left coordinates(0)
          c->y = *(program->textcoords + ((program->currentQuad - 4) * 2)+1); // upper left coordinates(0)
          break;
      }
   }




   if( input->dst == 1 )
   {
      YglCalcTextureQ(input->vertices,q);
      if (YglQuadBilinear(program, input->vertices, q) == 0)
         return 0;   /* [yabause] split into bilinear cells (YglQuadBilinear) */

      tmp[0].s *= q[0];
      tmp[0].t *= q[0];
      tmp[1].s *= q[1];
      tmp[1].t *= q[1];
      tmp[2].s *= q[2];
      tmp[2].t *= q[2];
      tmp[3].s *= q[0];
      tmp[3].t *= q[0];
      tmp[4].s *= q[2];
      tmp[4].t *= q[2];
      tmp[5].s *= q[3];
      tmp[5].t *= q[3];

      tmp[0].q = q[0];
      tmp[1].q = q[1];
      tmp[2].q = q[2];
      tmp[3].q = q[0];
      tmp[4].q = q[2];
      tmp[5].q = q[3];
   }else{
      tmp[0].q = 1.0f;
      tmp[1].q = 1.0f;
      tmp[2].q = 1.0f;
      tmp[3].q = 1.0f;
      tmp[4].q = 1.0f;
      tmp[5].q = 1.0f;
   }

#if YAB_V1DUMP
   if (g_v1dump_on) yglm_v1dump_quad("new", input, pos, (const float *)tmp, x, y);
#endif
   return 0;
}

//////////////////////////////////////////////////////////////////////////////
/* [yabause] An NBG layer in cell mode drawn on the GPU (PG_VDP2_NBGCELL): one quad over the
   screen; the texture coordinates are the screen dots, the pixel shader finds the pattern, the
   character and the colour (yglshaderes_hlsl.h). Each layer gets its own program entry, since
   the parameters of the layer are per program. */
int YglNbgCellQuad(YglSprite * input, const float * params, int prg)
{
   YglProgram * program;
   texturecoordinate_struct * tmp;
   float * pos;
   float * vtxa;
   int i;

   program = YglGetProgram(input, prg);
   if (program == NULL) return -1;
   if (program->currentQuad != 0)
   {
      YglLevel * level = &_Ygl->levels[input->priority];
      if (YglProgramChange(level, prg) != 0) return -1;
      program = &level->prg[level->prgcurrent];
      if (program->quads == NULL || program->maxQuad < 12) return -1;
   }
   program->color_offset_val[0] = (float)(input->cor) / 255.0f;
   program->color_offset_val[1] = (float)(input->cog) / 255.0f;
   program->color_offset_val[2] = (float)(input->cob) / 255.0f;
   program->color_offset_val[3] = 0;
   for (i = 0; i < ((prg == PG_VDP2_RBGCELL) ? 112 : 64); i++)   /* [yabause] RBG: 112 (parameter B, line color) */
      program->nbg[i] = params[i];

   pos = program->quads + program->currentQuad;
   pos[0] = input->vertices[0]; pos[1] = input->vertices[1];
   pos[2] = input->vertices[2]; pos[3] = input->vertices[3];
   pos[4] = input->vertices[4]; pos[5] = input->vertices[5];
   pos[6] = input->vertices[0]; pos[7] = input->vertices[1];
   pos[8] = input->vertices[4]; pos[9] = input->vertices[5];
   pos[10] = input->vertices[6]; pos[11] = input->vertices[7];

   tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));
   vtxa = (program->vertexAttribute + (program->currentQuad * 2));
   memset(vtxa, 0, sizeof(float) * 24);
   for (i = 0; i < 6; i++)
   {
      tmp[i].s = pos[i * 2 + 0];
      tmp[i].t = pos[i * 2 + 1];
      tmp[i].r = 0.0f;
      tmp[i].q = 1.0f;
   }
   program->currentQuad += 12;
   return 0;
}

/* [yabause] The VDP2 VRAM (512 KB, bytes as in memory) and the colour RAM (2048 entries,
   R G B A) for PG_VDP2_NBGCELL, once per frame before the layers are drawn. */
void YglUploadVdp2Tables(const void * vram, const u32 * pal)
{
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
   glActiveTexture(GL_TEXTURE0);
   if (_Ygl->vdp2ram_tex == 0)
   {
      glGenTextures(1, &_Ygl->vdp2ram_tex);
      glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2ram_tex);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 512, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      glGenTextures(1, &_Ygl->vdp2pal_tex);
      glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2pal_tex);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2048, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
   }
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2ram_tex);
   glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 512, 256, GL_RGBA, GL_UNSIGNED_BYTE, vram);
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp2pal_tex);
   glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 2048, 1, GL_RGBA, GL_UNSIGNED_BYTE, pal);
   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
}

/* [yabause] VDP1 RAM (same layout as the VDP2 VRAM), the colour RAM (row 0) and the resolved LUTs
   of the mode 1 sprites (rows 1.., 16 texels per sprite) for the VDP1 textures decoded on the GPU,
   before YglRenderVDP1 when a sprite of this render uses them. Only the 4 KB pages of VDP1 RAM
   written since the previous upload are sent (pages: 128 flags, NULL = all; a page is two rows of
   the 512x256 texture); with glsub through glsub_TexSubImageRows, one update per texture. */
static u32 yglm_v1palbuf[2048 * 64];
static unsigned char yglm_v1rows[256];

static void YglTexRows(int w, int h, const unsigned char * rows, const void * pixels)
{
#if defined(YGL_REAL_GL)
   int y = 0;
   while (y < h)
   {
      int y0;
      if (!rows[y]) { y++; continue; }
      y0 = y;
      while (y < h && rows[y]) y++;
      glTexSubImage2D(GL_TEXTURE_2D, 0, 0, y0, w, y - y0, GL_RGBA, GL_UNSIGNED_BYTE, (const u8 *)pixels + (size_t)y0 * w * 4);
   }
#else
   glsub_TexSubImageRows(w, h, rows, pixels);
#endif
}

void YglUploadVdp1Tables(const void * vram1, const unsigned char * pages, const u32 * pal, const u32 * lut, int nlut)
{
   int i, nrows;
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
   glActiveTexture(GL_TEXTURE0);
   if (_Ygl->vdp1ram_tex == 0)
   {
      glGenTextures(1, &_Ygl->vdp1ram_tex);
      glBindTexture(GL_TEXTURE_2D, _Ygl->vdp1ram_tex);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 512, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      glGenTextures(1, &_Ygl->v1pal_tex);
      glBindTexture(GL_TEXTURE_2D, _Ygl->v1pal_tex);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 2048, 64, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      pages = NULL;   /* new texture: everything */
   }
   for (i = 0; i < 128; i++)
      yglm_v1rows[2 * i] = yglm_v1rows[2 * i + 1] = (pages == NULL || pages[i]) ? 1 : 0;
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp1ram_tex);
   YglTexRows(512, 256, yglm_v1rows, vram1);
   /* colour RAM and LUTs: one update of the rows in use */
   if (nlut > YGLM_V1LUT_MAX) nlut = YGLM_V1LUT_MAX;
   memcpy(yglm_v1palbuf, pal, 2048 * sizeof(u32));
   if (nlut > 0)
      memcpy(yglm_v1palbuf + 2048, lut, (size_t)nlut * 16 * sizeof(u32));
   nrows = 1 + (nlut * 16 + 2047) / 2048;
   for (i = 0; i < 64; i++)
      yglm_v1rows[i] = (i < nrows) ? 1 : 0;
   glBindTexture(GL_TEXTURE_2D, _Ygl->v1pal_tex);
   YglTexRows(2048, 64, yglm_v1rows, yglm_v1palbuf);
   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
}

void YglCachedQuadOffset(YglSprite * input, YglCache * cache, int cx, int cy, float sx, float sy ) {
	YglProgram * program;
	unsigned int x, y;
	texturecoordinate_struct *tmp;
	float * pos;
	float * vtxa;
	int vHeight;

	int prg = PG_NORMAL;

	if ((input->blendmode & 0x03) == 2)
	{
		prg = PG_VDP2_ADDBLEND;
	}

  if (input->linescreen){
    prg = PG_LINECOLOR_INSERT;
  }

	program = YglGetProgram(input, prg);
	if (program == NULL) return;

	program->color_offset_val[0] = (float)(input->cor) / 255.0f;
	program->color_offset_val[1] = (float)(input->cog) / 255.0f;
	program->color_offset_val[2] = (float)(input->cob) / 255.0f;
	program->color_offset_val[3] = 0;

	x = cache->x;
	y = cache->y;

	// Vertex
	vHeight = input->vertices[5] - input->vertices[1];
	pos = program->quads + program->currentQuad;
	pos[0] = (input->vertices[0] - cx) * sx;
	pos[1] = input->vertices[1] * sy;
	pos[2] = (input->vertices[2] - cx) * sx;
	pos[3] = input->vertices[3] * sy;
	pos[4] = (input->vertices[4] - cx) * sx;
	pos[5] = input->vertices[5] * sy;
	pos[6] = (input->vertices[0] - cx) * sx;
	pos[7] = (input->vertices[1]) * sy;
	pos[8] = (input->vertices[4] - cx)*sx;
	pos[9] = input->vertices[5] * sy;
	pos[10] = (input->vertices[6] - cx) * sx;
	pos[11] = input->vertices[7] * sy;

	// Color
	tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));
	vtxa = (program->vertexAttribute + (program->currentQuad * 2));
	memset(vtxa, 0, sizeof(float) * 24);

	program->currentQuad += 12;

	tmp[0].r = tmp[1].r = tmp[2].r = tmp[3].r = tmp[4].r = tmp[5].r = 0; // these can stay at 0

	if (input->flip & 0x1) {
		tmp[0].s = tmp[3].s = tmp[5].s = (float)(x + input->w) - ATLAS_BIAS;
		tmp[1].s = tmp[2].s = tmp[4].s = (float)(x)+ATLAS_BIAS;
	}
	else {
		tmp[0].s = tmp[3].s = tmp[5].s = (float)(x)+ATLAS_BIAS;
		tmp[1].s = tmp[2].s = tmp[4].s = (float)(x + input->w) - ATLAS_BIAS;
	}
	if (input->flip & 0x2) {
		tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + input->h - cy) - ATLAS_BIAS;
		tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + input->h - (cy + vHeight)) + ATLAS_BIAS;
	}
	else {
		tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + cy) + ATLAS_BIAS;
		tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + (cy + vHeight)) - ATLAS_BIAS;
	}

	tmp[0].q = 1.0f;
	tmp[1].q = 1.0f;
	tmp[2].q = 1.0f;
	tmp[3].q = 1.0f;
	tmp[4].q = 1.0f;
	tmp[5].q = 1.0f;

}

void YglCachedQuad(YglSprite * input, YglCache * cache) {
   YglProgram * program;
   unsigned int x,y;
   texturecoordinate_struct *tmp;
   float q[4];
   float * pos;
   float * vtxa;

   int prg = PG_NORMAL;

   if( (input->blendmode&0x03) == 2 )
   {
      prg = PG_VDP2_ADDBLEND;
   }else if( input->blendmode == 0x80 )
   {
      prg = PG_VFP1_HALFTRANS;
   }else if( input->priority == 8 )
   {
      prg = PG_VDP1_NORMAL;
   }

   if (input->linescreen){
     prg = PG_LINECOLOR_INSERT;
   }

   program = YglGetProgram(input,prg);
   if( program == NULL ) return;

   program->color_offset_val[0] = (float)(input->cor)/255.0f;
   program->color_offset_val[1] = (float)(input->cog)/255.0f;
   program->color_offset_val[2] = (float)(input->cob)/255.0f;
   program->color_offset_val[3] = 0;

   x = cache->x;
   y = cache->y;

   // Vertex
   pos = program->quads + program->currentQuad;
   pos[0] = input->vertices[0];
   pos[1] = input->vertices[1];
   pos[2] = input->vertices[2];
   pos[3] = input->vertices[3];
   pos[4] = input->vertices[4];
   pos[5] = input->vertices[5];
   pos[6] = input->vertices[0];
   pos[7] = input->vertices[1];
   pos[8] = input->vertices[4];
   pos[9] = input->vertices[5];
   pos[10] = input->vertices[6];
   pos[11] = input->vertices[7];

   // Color
   tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));
   vtxa = (program->vertexAttribute + (program->currentQuad * 2));
   memset(vtxa,0,sizeof(float)*24);

   program->currentQuad += 12;

  tmp[0].r = tmp[1].r = tmp[2].r = tmp[3].r = tmp[4].r = tmp[5].r = 0; // these can stay at 0

   if (input->flip & 0x1) {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x + input->w)-ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x)+ATLAS_BIAS;
   } else {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x)+ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x + input->w)-ATLAS_BIAS;
   }
   if (input->flip & 0x2) {
      tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + input->h)-ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y)+ATLAS_BIAS;
   } else {
      tmp[0].t = tmp[1].t = tmp[3].t = (float)(y)+ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + input->h)-ATLAS_BIAS;
   }



   if( input->dst == 1 )
   {
      YglCalcTextureQ(input->vertices,q);
      tmp[0].s *= q[0];
      tmp[0].t *= q[0];
      tmp[1].s *= q[1];
      tmp[1].t *= q[1];
      tmp[2].s *= q[2];
      tmp[2].t *= q[2];
      tmp[3].s *= q[0];
      tmp[3].t *= q[0];
      tmp[4].s *= q[2];
      tmp[4].t *= q[2];
      tmp[5].s *= q[3];
      tmp[5].t *= q[3];

      tmp[0].q = q[0];
      tmp[1].q = q[1];
      tmp[2].q = q[2];
      tmp[3].q = q[0];
      tmp[4].q = q[2];
      tmp[5].q = q[3];
   }else{
      tmp[0].q = 1.0f;
      tmp[1].q = 1.0f;
      tmp[2].q = 1.0f;
      tmp[3].q = 1.0f;
      tmp[4].q = 1.0f;
      tmp[5].q = 1.0f;
   }

}

//////////////////////////////////////////////////////////////////////////////

void YglCacheQuadGrowShading(YglSprite * input, float * colors,YglCache * cache) {
   YglProgram * program;
   unsigned int x,y;
   texturecoordinate_struct *tmp;
   float q[4];
   int prg = PG_VFP1_GOURAUDSAHDING;
   int currentpg = 0;
   float * vtxa;
   float *pos;


  if( (input->blendmode&0x03) == 2 )
   {
      prg = PG_VDP2_ADDBLEND;
   }else if( input->blendmode == 0x80 )
   {
      prg = PG_VFP1_GOURAUDSAHDING_HALFTRANS;
   }
   else if( input->blendmode == 0x40 && yglm_v1shadow_ok )
   {
      prg = PG_VFP1_GOURAUDSAHDING_SHADOW;   /* [yabause] VDP1 shadow (yglshaderes.c) */
   }

   if (input->linescreen){
     prg = PG_LINECOLOR_INSERT;
   }

   program = YglGetProgram(input,prg);
   if( program == NULL ) return;

   program->color_offset_val[0] = (float)(input->cor)/255.0f;
   program->color_offset_val[1] = (float)(input->cog)/255.0f;
   program->color_offset_val[2] = (float)(input->cob)/255.0f;
   program->color_offset_val[3] = 0;

   x = cache->x;
   y = cache->y;

   // Vertex
   pos = program->quads + program->currentQuad;
   pos[0] = input->vertices[0];
   pos[1] = input->vertices[1];
   pos[2] = input->vertices[2];
   pos[3] = input->vertices[3];
   pos[4] = input->vertices[4];
   pos[5] = input->vertices[5];
   pos[6] = input->vertices[0];
   pos[7] = input->vertices[1];
   pos[8] = input->vertices[4];
   pos[9] = input->vertices[5];
   pos[10] = input->vertices[6];
   pos[11] = input->vertices[7];

   // Color
   vtxa = (program->vertexAttribute + (program->currentQuad * 2));
   if( colors == NULL )
   {
        memset(vtxa,0,sizeof(float)*24);
   }else{
       vtxa[0] = colors[0];
       vtxa[1] = colors[1];
       vtxa[2] = colors[2];
       vtxa[3] = colors[3];

       vtxa[4] = colors[4];
       vtxa[5] = colors[5];
       vtxa[6] = colors[6];
       vtxa[7] = colors[7];

       vtxa[8] = colors[8];
       vtxa[9] = colors[9];
       vtxa[10] = colors[10];
       vtxa[11] = colors[11];

       vtxa[12] = colors[0];
       vtxa[13] = colors[1];
       vtxa[14] = colors[2];
       vtxa[15] = colors[3];

       vtxa[16] = colors[8];
       vtxa[17] = colors[9];
       vtxa[18] = colors[10];
       vtxa[19] = colors[11];

       vtxa[20] = colors[12];
       vtxa[21] = colors[13];
       vtxa[22] = colors[14];
       vtxa[23] = colors[15];
   }

   // Texture
   tmp = (texturecoordinate_struct *)(program->textcoords + (program->currentQuad * 2));
   YglV1ParamWrite(program->vertexAttribute2 + (program->currentQuad * 2));   /* [yabause] */

   program->currentQuad += 12;

  tmp[0].r = tmp[1].r = tmp[2].r = tmp[3].r = tmp[4].r = tmp[5].r = yglm_v1p_on ? yglm_v1shadow : 0.0f;   /* [yabause] normal shadow code for the GPU decode */

   if (input->flip & 0x1) {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x + input->w)-ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x)+ATLAS_BIAS;
   } else {
      tmp[0].s = tmp[3].s = tmp[5].s = (float)(x)+ATLAS_BIAS;
      tmp[1].s = tmp[2].s = tmp[4].s = (float)(x + input->w)-ATLAS_BIAS;
   }
   if (input->flip & 0x2) {
      tmp[0].t = tmp[1].t = tmp[3].t = (float)(y + input->h)-ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y)+ATLAS_BIAS;
   } else {
      tmp[0].t = tmp[1].t = tmp[3].t = (float)(y)+ATLAS_BIAS;
      tmp[2].t = tmp[4].t = tmp[5].t = (float)(y + input->h)-ATLAS_BIAS;
   }

   if( input->dst == 1 )
   {
      YglCalcTextureQ(input->vertices,q);
      if (YglQuadBilinear(program, input->vertices, q) == 0)
         return;   /* [yabause] split into bilinear cells (YglQuadBilinear) */
      tmp[0].s *= q[0];
      tmp[0].t *= q[0];
      tmp[1].s *= q[1];
      tmp[1].t *= q[1];
      tmp[2].s *= q[2];
      tmp[2].t *= q[2];
      tmp[3].s *= q[0];
      tmp[3].t *= q[0];
      tmp[4].s *= q[2];
      tmp[4].t *= q[2];
      tmp[5].s *= q[3];
      tmp[5].t *= q[3];
      tmp[0].q = q[0];
      tmp[1].q = q[1];
      tmp[2].q = q[2];
      tmp[3].q = q[0];
      tmp[4].q = q[2];
      tmp[5].q = q[3];
   }else{
      tmp[0].q = 1.0f;
      tmp[1].q = 1.0f;
      tmp[2].q = 1.0f;
      tmp[3].q = 1.0f;
      tmp[4].q = 1.0f;
      tmp[5].q = 1.0f;
   }
#if YAB_V1DUMP
   if (g_v1dump_on) yglm_v1dump_quad("cache", input, pos, (const float *)tmp, x, y);
#endif
}


//////////////////////////////////////////////////////////////////////////////
int yglm_v1_selfclear = 0;   /* [yabause] set by YglmV1SelfClear (vidogl.c) */

/* [yabause] Colour RAM at display time. The VDP1 frame buffer holds palette numbers and the VDP2 looks the colours up
   while it shows them; this renderer stores colours, looked up when VDP1 draws. A video that sends the first pictures of a
   scene before their palette was shown with the palette of the previous scene (The Need for Speed, at every cut). The
   palette sprites of the last VDP1 list are kept, with their parameters for the GPU decode (the texture of VDP1 RAM keeps
   what they were drawn from), and they are drawn again over their picture when a colour they use has changed, at the frame
   change that shows it and while it is on screen. Only lists where that gives the exact picture, and short ones (full
   screen pictures): no CPU decoded quad, blending or user clipping from the first palette sprite on, V1RC_MAX quads. */
#define V1RC_MAX 64
extern void YglmBuildPal(u32 *pal);   /* vidogl.c */
static int v1rc_n = 0;                /* quads kept, 0: nothing to do */
static int v1rc_target;               /* frame buffer they were drawn into */
static int v1rc_mode;                 /* colour RAM mode, and colour RAM when they were drawn */
static u8 v1rc_cram[0x1000];
static YglProgram v1rc_prg;
static float v1rc_pos[V1RC_MAX * 12];
static float v1rc_tex[V1RC_MAX * 24];
static float v1rc_va[V1RC_MAX * 24];
static float v1rc_va2[V1RC_MAX * 24];

void YglV1RecolorForget(void)
{
   v1rc_n = 0;
}

/* from YglRenderVDP1, before the quads of the list are drawn */
static void YglV1RecolorKeep(const YglLevel * level)
{
   int j, q, total = 0, clip = 0, n = 0;

   v1rc_n = 0;
   for (j = 0; j <= level->prgcurrent; j++)
      total += level->prg[j].currentQuad / 12;
   if (total == 0 || total > V1RC_MAX)
      return;
   for (j = 0; j <= level->prgcurrent; j++)
   {
      const YglProgram * p = &level->prg[j];
      const int nq = p->currentQuad / 12;
      if (p->prgid == PG_VFP1_STARTUSERCLIP) clip = 1;
      else if (p->prgid == PG_VFP1_ENDUSERCLIP) clip = 0;
      if (p->prgid != PG_VFP1_GOURAUDSAHDING || p->vertexAttribute == NULL || p->vertexAttribute2 == NULL)
      {
         if (n > 0 && nq > 0) return;
         continue;
      }
      for (q = 0; q < nq; q++)
      {
         const int par = (int)p->vertexAttribute2[q * 24 + 1];   /* width + 512 mode + flags, 0: not decoded on the GPU */
         const int mode = (par >> 9) & 7;
         if (n == 0 && (par == 0 || mode == 1 || mode > 4)) continue;   /* below the first palette sprite: stays as it is */
         if (par == 0 || clip) return;
         if (n == 0) v1rc_prg = *p;
         memcpy(v1rc_pos + n * 12, p->quads + q * 12, 12 * sizeof(float));
         memcpy(v1rc_tex + n * 24, p->textcoords + q * 24, 24 * sizeof(float));
         memcpy(v1rc_va + n * 24, p->vertexAttribute + q * 24, 24 * sizeof(float));
         memcpy(v1rc_va2 + n * 24, p->vertexAttribute2 + q * 24, 24 * sizeof(float));
         n++;
      }
   }
   if (n == 0)
      return;
   v1rc_prg.quads = v1rc_pos;
   v1rc_prg.textcoords = v1rc_tex;
   v1rc_prg.vertexAttribute = v1rc_va;
   v1rc_prg.vertexAttribute2 = v1rc_va2;
   v1rc_prg.currentQuad = n * 12;
   memcpy(v1rc_cram, Vdp2ColorRam, sizeof(v1rc_cram));
   v1rc_mode = Vdp2Internal.ColorMode;
   v1rc_target = _Ygl->drawframe;
   v1rc_n = n;
}

/* has a colour of the kept sprites changed since they were drawn? */
static int YglV1RecolorChanged(void)
{
   const int shift = (v1rc_mode == 2) ? 2 : 1;
   int q;

   if (Vdp2Internal.ColorMode != v1rc_mode) return 1;
   if (memcmp(v1rc_cram, Vdp2ColorRam, sizeof(v1rc_cram)) == 0) return 0;
   for (q = 0; q < v1rc_n; q++)
   {
      const int par = (int)v1rc_va2[q * 24 + 1];
      const int mode = (par >> 9) & 7;
      const u32 z = (u32)v1rc_va2[q * 24 + 2];   /* colour bank + 65536 (colour RAM offset / 256) */
      const u32 first = (z & 0xFFFF) + ((z >> 16) << 8);
      const u32 cnt = (mode == 0) ? 16 : ((mode == 2) ? 64 : ((mode == 3) ? 128 : 256));
      u32 i;
      if (mode == 1 || mode > 4) continue;
      for (i = 0; i < cnt; i++)
      {
         const u32 a = ((first + i) << shift) & 0xFFF;
         if (memcmp(v1rc_cram + a, Vdp2ColorRam + a, (size_t)1 << shift) != 0) return 1;
      }
   }
   return 0;
}

/* change 1: at the frame change, before the swap; 0: before the VDP2 picture */
void YglV1Recolor(int change)
{
   if (v1rc_n == 0 || v1rc_target != (int)(change ? _Ygl->drawframe : _Ygl->readframe) || _Ygl->v1pal_tex == 0)
      return;
   if (!YglV1RecolorChanged())
      return;
   memcpy(v1rc_cram, Vdp2ColorRam, sizeof(v1rc_cram));
   v1rc_mode = Vdp2Internal.ColorMode;

   /* row 0 of the palette texture: the colour RAM of now */
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
   glActiveTexture(GL_TEXTURE0);
   YglmBuildPal(yglm_v1palbuf);
   memset(yglm_v1rows, 0, sizeof(yglm_v1rows));
   yglm_v1rows[0] = 1;
   glBindTexture(GL_TEXTURE_2D, _Ygl->v1pal_tex);
   YglTexRows(2048, 64, yglm_v1rows, yglm_v1palbuf);
   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);

   glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[v1rc_target], 0);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_depth);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_stencil);
   if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
   {
      glDisable(GL_STENCIL_TEST);
      glDisable(GL_DEPTH_TEST);
      glDisable(GL_BLEND);
      glDisable(GL_CULL_FACE);
      glUseProgram(v1rc_prg.prg);
      if (v1rc_prg.setupUniform) v1rc_prg.setupUniform((void *)&v1rc_prg);
      glUniformMatrix4fv(v1rc_prg.mtxModelView, 1, GL_FALSE, (GLfloat *)&_Ygl->mtxModelView.m[0][0]);
      glVertexAttribPointer(v1rc_prg.vertexp, 2, GL_FLOAT, GL_FALSE, 0, (GLvoid *)v1rc_pos);
      glVertexAttribPointer(v1rc_prg.texcoordp, 4, GL_FLOAT, GL_FALSE, 0, (GLvoid *)v1rc_tex);
      if (v1rc_prg.vaid != 0)
         glVertexAttribPointer(v1rc_prg.vaid, 4, GL_FLOAT, GL_FALSE, 0, v1rc_va);
      glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 0, v1rc_va2);
      glDrawArrays(GL_TRIANGLES, 0, v1rc_n * 6);
      if (v1rc_prg.cleanupUniform) v1rc_prg.cleanupUniform((void *)&v1rc_prg);
   }
   glBindFramebuffer(GL_FRAMEBUFFER, 0);
   glEnable(GL_DEPTH_TEST);
   glEnable(GL_BLEND);
}
void YglRenderVDP1(void) {

   YglLevel * level;
   GLuint cprg=0;
   int j;
   int status;

   if (_Ygl->pFrameBuffer != NULL) {
     _Ygl->pFrameBuffer = NULL;
     glBindBuffer(GL_PIXEL_PACK_BUFFER, _Ygl->vdp1pixelBufferID);
     glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
     glBindBuffer(GL_PIXEL_PACK_BUFFER, 0);
   }
   YGLLOG("YglRenderVDP1 %d, PTMR = %d\n", _Ygl->drawframe, Vdp1Regs->PTMR);

   YglV1CpuWriteFlush();   /* [yabause] dots the CPU wrote into this buffer first (vidogl.c) */

   level = &(_Ygl->levels[_Ygl->depth]);
   glDisable(GL_STENCIL_TEST);
   glActiveTexture(GL_TEXTURE0);
   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
   if (YglTM->texture != NULL) {
     glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
     glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
     if (yglm_tm_allocs != yglm_tm_uploaded) {   /* [yabause] nothing allocated since the last upload: no copy */
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, YglTM->width, YglTM->yMax, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        yglm_tm_uploaded = yglm_tm_allocs;
     }
     glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
     YglTM->texture = NULL;
   }

   cprg = -1;

   glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[_Ygl->drawframe], 0);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_depth);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_stencil);
   status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
   if( status != GL_FRAMEBUFFER_COMPLETE )
   {
      YGLLOG("YglRenderVDP1: Framebuffer status = %08X\n", status );
      return;
   }else{
      //YGLLOG("Framebuffer status OK = %08X\n", status );
   }

   // Many regressions to Enable it
   //if(  ((Vdp1Regs->TVMR & 0x08) && (Vdp1Regs->FBCR&0x03)==0x03) || ((Vdp1Regs->FBCR & 2) == 0) || Vdp1External.manualerase)
#if 0   /* [yabause] the erase is done by YglEraseWriteVDP1 when vdp2.cpp asks for it */
   {
     u16 color;
     int priority;
     u16 alpha;
#if 0
     h = (Vdp1Regs->EWRR & 0x1FF) + 1;
     if (h > vdp1height) h = vdp1height;
     w = ((Vdp1Regs->EWRR >> 6) & 0x3F8) + 8;
     if (w > vdp1width) w = vdp1width;

     if (vdp1pixelsize == 2)
     {
       for (i2 = (Vdp1Regs->EWLR & 0x1FF); i2 < h; i2++)
       {
         for (i = ((Vdp1Regs->EWLR >> 6) & 0x1F8); i < w; i++)
           ((u16 *)vdp1backframebuffer)[(i2 * vdp1width) + i] = Vdp1Regs->EWDR;
       }
     }
     else
     {
       for (i2 = (Vdp1Regs->EWLR & 0x1FF); i2 < h; i2++)
       {
         for (i = ((Vdp1Regs->EWLR >> 6) & 0x1F8); i < w; i++)
           vdp1backframebuffer[(i2 * vdp1width) + i] = Vdp1Regs->EWDR & 0xFF;
       }
     }
#endif

     color = Vdp1Regs->EWDR;
     priority = 0;

     if (color & 0x8000)
       priority = Vdp2Regs->PRISA & 0x7;
     else
     {
       int shadow, colorcalc;
       Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &color, &shadow, &yglm_normalshadow, &priority, &colorcalc);
#ifdef WORDS_BIGENDIAN
       priority = ((u8 *)&Vdp2Regs->PRISA)[priority ^ 1] & 0x7;
#else
       priority = ((u8 *)&Vdp2Regs->PRISA)[priority] & 0x7;
#endif
     }

     if (color == 0)
     {
       alpha = 0;
       priority = 0;
     }
     else{
       alpha = 0xF8;
     }
     alpha |= priority;

     glClearColor((color & 0x1F) / 31.0f, ((color >> 5) & 0x1F) / 31.0f, ((color >> 10) & 0x1F) / 31.0f, alpha / 255.0f);
     glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
     Vdp1External.manualerase = 0;
     YGLLOG("YglRenderVDP1: clear %d\n", _Ygl->drawframe);

   }
#endif
   if (yglm_v1_selfclear) {   /* [yabause] erase sprite first in the list (YglmV1SelfClear) */
      glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
      glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
      yglm_v1_selfclear = 0;
   } else
   glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);   /* [yabause] colour erase: YglEraseWriteVDP1 */



   glDisable(GL_DEPTH_TEST);
   glDisable(GL_BLEND);
   YglV1RecolorKeep(level);   /* [yabause] */
   glCullFace(GL_FRONT_AND_BACK);
   glDisable(GL_CULL_FACE);

   for( j=0;j<(level->prgcurrent+1); j++ )
   {
      if( level->prg[j].prgid != cprg )
      {
         cprg = level->prg[j].prgid;
         glUseProgram(level->prg[j].prg);
      }
      if(level->prg[j].setupUniform)
      {
         level->prg[j].setupUniform((void*)&level->prg[j]);
      }
        
		  if( level->prg[j].currentQuad != 0 )
		  {
				glUniformMatrix4fv(level->prg[j].mtxModelView, 1, GL_FALSE, (GLfloat*)&_Ygl->mtxModelView.m[0][0]);
				glVertexAttribPointer(level->prg[j].vertexp, 2, GL_FLOAT, GL_FALSE, 0, (GLvoid *)level->prg[j].quads);
			    glVertexAttribPointer(level->prg[j].texcoordp,4,GL_FLOAT,GL_FALSE,0,(GLvoid *)level->prg[j].textcoords );
          if( level->prg[j].vaid != 0 ) {
             glVertexAttribPointer(level->prg[j].vaid,4, GL_FLOAT, GL_FALSE, 0, level->prg[j].vertexAttribute);
          }
          if (level->prg[j].vertexAttribute2 != NULL && (level->prg[j].prgid == PG_VFP1_GOURAUDSAHDING || level->prg[j].prgid == PG_VFP1_GOURAUDSAHDING_HALFTRANS || level->prg[j].prgid == PG_VFP1_GOURAUDSAHDING_SHADOW))   /* [yabause] */
             glVertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, 0, level->prg[j].vertexAttribute2);
			    glDrawArrays(GL_TRIANGLES, 0, level->prg[j].currentQuad/2);
          level->prg[j].currentQuad = 0;
		  }

      if( level->prg[j].cleanupUniform )
      {
         level->prg[j].cleanupUniform((void*)&level->prg[j]);
      }

   }
   level->prgcurrent = 0;
   /* [yabause] the stencil holding the user clipping rectangle is cleared at the start of every VDP1
      render, so the next frame must draw its rectangle again: forget the current mode and rectangle */
   level->uclipcurrent = 0;
   level->ux1 = level->uy1 = level->ux2 = level->uy2 = -1;
   
#if 0
   if ( (((Vdp1Regs->TVMR & 0x08)==0) && ((Vdp1Regs->FBCR & 0x03)==0x03) )
	)
   {
	   u32 current_drawframe = 0;
	   current_drawframe = _Ygl->drawframe;
	   _Ygl->drawframe = _Ygl->readframe;
	   _Ygl->readframe = current_drawframe;
     Vdp1External.manualchange = 0;
     YGLLOG("YglRenderVDP1: swap drawframe =%d readframe = %d\n", _Ygl->drawframe, _Ygl->readframe);
   }
#endif
#if 0   /* [yabause] the frame change is done by YglFrameChangeVDP1 */
   if ((((Vdp1Regs->TVMR & 0x08) == 0) && ((Vdp1Regs->FBCR & 0x03) == 0x03)) ||
	   ((Vdp1Regs->FBCR & 2) == 0) || 
	   Vdp1External.manualchange)
   {
	   u32 current_drawframe = 0;
	   current_drawframe = _Ygl->drawframe;
	   _Ygl->drawframe = _Ygl->readframe;
	   _Ygl->readframe = current_drawframe;
	   Vdp1External.manualchange = 0;
	   YGLLOG("YglRenderVDP1: swap drawframe =%d readframe = %d\n", _Ygl->drawframe, _Ygl->readframe);
   }
#endif

   // glFlush(); need??
   glBindFramebuffer(GL_FRAMEBUFFER, 0);
   glEnable(GL_DEPTH_TEST);
   glEnable(GL_BLEND);

}

/* [yabause] VDP1 erase, called by vdp2.cpp (VIDYGL.Vdp1EraseWrite): clears the
   displayed framebuffer, which becomes the draw target at the next frame change
   (VIDSoft erases its front buffer in the same way). Master did this at the
   start of every YglRenderVDP1. */
void YglEraseWriteVDP1(void)
{
   if (v1rc_target == (int)_Ygl->readframe) YglV1RecolorForget();   /* [yabause] */
   glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
   glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[_Ygl->readframe], 0);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_depth);
   glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_stencil);
   if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
   {
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
      return;
   }
   {
     u16 color;
     int priority;
     u16 alpha;
#if 0
     h = (Vdp1Regs->EWRR & 0x1FF) + 1;
     if (h > vdp1height) h = vdp1height;
     w = ((Vdp1Regs->EWRR >> 6) & 0x3F8) + 8;
     if (w > vdp1width) w = vdp1width;

     if (vdp1pixelsize == 2)
     {
       for (i2 = (Vdp1Regs->EWLR & 0x1FF); i2 < h; i2++)
       {
         for (i = ((Vdp1Regs->EWLR >> 6) & 0x1F8); i < w; i++)
           ((u16 *)vdp1backframebuffer)[(i2 * vdp1width) + i] = Vdp1Regs->EWDR;
       }
     }
     else
     {
       for (i2 = (Vdp1Regs->EWLR & 0x1FF); i2 < h; i2++)
       {
         for (i = ((Vdp1Regs->EWLR >> 6) & 0x1F8); i < w; i++)
           vdp1backframebuffer[(i2 * vdp1width) + i] = Vdp1Regs->EWDR & 0xFF;
       }
     }
#endif

     color = Vdp1EraseEWDR;   /* [yabause] latched with the erase of this field (vdp2.cpp) */
     priority = 0;

     if (color & 0x8000)
       priority = Vdp2Regs->PRISA & 0x7;
     else
     {
       int shadow, colorcalc;
       Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &color, &shadow, &yglm_normalshadow, &priority, &colorcalc);
#ifdef WORDS_BIGENDIAN
       priority = ((u8 *)&Vdp2Regs->PRISA)[priority ^ 1] & 0x7;
#else
       priority = ((u8 *)&Vdp2Regs->PRISA)[priority] & 0x7;
#endif
     }

     if (color == 0)
     {
       alpha = 0;
       priority = 0;
     }
     else{
       alpha = 0xF8;
     }
     alpha |= priority;

     /* [yabause] only the erase window (YglV1EraseWindow, vidogl.c); depth and stencil all of it */
     glClear(GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
     if (!YglV1EraseWindow(color, alpha))
     {
       glClearColor((color & 0x1F) / 31.0f, ((color >> 5) & 0x1F) / 31.0f, ((color >> 10) & 0x1F) / 31.0f, alpha / 255.0f);
       glClear(GL_COLOR_BUFFER_BIT);
     }

   }
   glBindFramebuffer(GL_FRAMEBUFFER, 0);
}

/* [yabause] VDP1 frame change, called by vdp2.cpp (VIDYGL.Vdp1FrameChange) */
void YglFrameChangeVDP1(void)
{
   u32 current_drawframe = _Ygl->drawframe;
   _Ygl->drawframe = _Ygl->readframe;
   _Ygl->readframe = current_drawframe;
}

void YglDmyRenderVDP1(void) {

    /* [yabause] manualerase belongs to vdp2.cpp */

#if 0   /* [yabause] the frame change is done by YglFrameChangeVDP1 */
    if ( (((Vdp1Regs->TVMR & 0x08)==0) && ((Vdp1Regs->FBCR & 0x03)==0x03) ) ||
          ((Vdp1Regs->FBCR & 2) == 0) ||
          Vdp1External.manualchange )
    {
		u32 current_drawframe = 0;
		current_drawframe = _Ygl->drawframe;
		_Ygl->drawframe = _Ygl->readframe;
		_Ygl->readframe = current_drawframe;

      Vdp1External.manualchange = 0;
      YGLLOG("YglRenderVDP1: swap drawframe =%d readframe = %d\n", _Ygl->drawframe, _Ygl->readframe);
    }
#endif
}

void YglNeedToUpdateWindow()
{
   _Ygl->bUpdateWindow = 1;
}

void YglSetVdp2Window()
{
    int bwin0,bwin1;
   //if( _Ygl->bUpdateWindow && (_Ygl->win0_vertexcnt != 0 || _Ygl->win1_vertexcnt != 0 ) )

    bwin0 = (Vdp2Regs->WCTLC >> 9) &0x01;
    bwin1 = (Vdp2Regs->WCTLC >> 11) &0x01;
   if( (_Ygl->win0_vertexcnt != 0 || _Ygl->win1_vertexcnt != 0 )  )
   {

     Ygl_uniformWindow(&_Ygl->windowpg);
     glUniformMatrix4fv( _Ygl->windowpg.mtxModelView, 1, GL_FALSE, (GLfloat*) &_Ygl->mtxModelView.m[0][0] );

      //
     glColorMask(GL_FALSE,GL_FALSE,GL_FALSE,GL_FALSE);
     glDepthMask(GL_FALSE);
     glDisable(GL_TEXTURE_2D);
     glDisable(GL_DEPTH_TEST);

     //glClearStencil(0);
     //glClear(GL_STENCIL_BUFFER_BIT);
     glEnable(GL_STENCIL_TEST);
     glDisable(GL_TEXTURE_2D);

     glStencilOp(GL_REPLACE,GL_REPLACE,GL_REPLACE);

      if( _Ygl->win0_vertexcnt != 0 )
      {
           glStencilMask(0x01);
           glStencilFunc(GL_ALWAYS,0x01,0x01);
           glVertexAttribPointer(_Ygl->windowpg.vertexp,2,GL_INT, GL_FALSE,0,(GLvoid *)_Ygl->win0v );
           glDrawArrays(GL_TRIANGLE_STRIP,0,_Ygl->win0_vertexcnt);
      }

      if( _Ygl->win1_vertexcnt != 0 )
      {
          glStencilMask(0x02);
          glStencilFunc(GL_ALWAYS,0x02,0x02);
          glVertexAttribPointer(_Ygl->windowpg.vertexp,2,GL_INT, GL_FALSE,0,(GLvoid *)_Ygl->win1v );
          glDrawArrays(GL_TRIANGLE_STRIP,0,_Ygl->win1_vertexcnt);
      }

      glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
      glDepthMask(GL_TRUE);
      glEnable(GL_DEPTH_TEST);
      glDisable(GL_STENCIL_TEST);
      glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);
      glStencilFunc(GL_ALWAYS,0,0xFF);
      glStencilMask(0xFFFFFFFF);

      _Ygl->bUpdateWindow = 0;
   }
   return;
}


void YglRenderFrameBuffer( int from , int to ) {

   GLint   vertices[12];
   GLfloat texcord[12];
   float offsetcol[4];
   int bwin0,bwin1,logwin0,logwin1,winmode;

   // Out of range, do nothing
   if( _Ygl->vdp1_maxpri < from ) return;
   if( _Ygl->vdp1_minpri > to ) return;

   //YGLLOG("YglRenderFrameBuffer: %d to %d\n", from , to );

   offsetcol[0] = vdp1cor / 255.0f;
   offsetcol[1] = vdp1cog / 255.0f;
   offsetcol[2] = vdp1cob / 255.0f;
   offsetcol[3] = 0.0f;

   if ( (Vdp2Regs->CCCTL & 0x540) == 0x140 ){
		// Sprite Add Color
	   Ygl_uniformVDP2DrawFramebuffer_addcolor(&_Ygl->renderfb, (float)(from) / 10.0f, (float)(to) / 10.0f, offsetcol);
   }else if (Vdp2Regs->LNCLEN & 0x20){
		Ygl_uniformVDP2DrawFramebuffer_linecolor(&_Ygl->renderfb, (float)(from) / 10.0f, (float)(to) / 10.0f, offsetcol);
   }
   else{
     Ygl_uniformVDP2DrawFramebuffer(&_Ygl->renderfb, (float)(from) / 10.0f, (float)(to) / 10.0f, offsetcol);
   }
   glBindTexture(GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[_Ygl->readframe]);
   //glBindTexture(GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[_Ygl->drawframe]);

   YGLLOG("YglRenderFrameBuffer: %d to %d: fb %d\n", from, to, _Ygl->readframe);

   // Window Mode
   bwin0 = (Vdp2Regs->WCTLC >> 9) &0x01;
   logwin0 = (Vdp2Regs->WCTLC >> 8) & 0x01;
   bwin1 = (Vdp2Regs->WCTLC >> 11) &0x01;
   logwin1 = (Vdp2Regs->WCTLC >> 10) & 0x01;
   winmode    = (Vdp2Regs->WCTLC >> 15 ) & 0x01;

   if( bwin0 || bwin1 )
   {
      glEnable(GL_STENCIL_TEST);
      glStencilOp(GL_KEEP,GL_KEEP,GL_KEEP);

      if( bwin0 && !bwin1 )
      {
         if( logwin0 )
         {
            glStencilFunc(GL_EQUAL,0x01,0x01);
         }else{
            glStencilFunc(GL_NOTEQUAL,0x01,0x01);
         }
      }else if( !bwin0 && bwin1 ) {

         if( logwin1 )
         {
            glStencilFunc(GL_EQUAL,0x02,0x02);
         }else{
            glStencilFunc(GL_NOTEQUAL,0x02,0x02);
         }
      }else if( bwin0 && bwin1 ) {
         // and
         if( winmode == 0x0 )
         {
			 if (logwin0 == 1 && logwin1 == 1){ // show inside
				glStencilFunc(GL_EQUAL, 0x03, 0x03);
			}
			 else if(logwin0 == 0 && logwin1 == 0) {
				glStencilFunc(GL_NOTEQUAL, 0x03, 0x03);
			 }
			 else{
				glStencilFunc(GL_ALWAYS, 0x00, 0x00);
			 }

         // OR
         }else if( winmode == 0x01 )
         {
			 // OR
			 if (logwin0 == 1 && logwin1 == 1){ // show inside
				 glStencilFunc(GL_LEQUAL, 0x01, 0x03);
			 }
			 else if (logwin0 == 0 && logwin1 == 0) {
				 glStencilFunc(GL_GREATER, 0x01, 0x03);
			 }
			 else{
				 glStencilFunc(GL_ALWAYS, 0x00, 0x00);
			 }
         }
      }
   }

   // render
   vertices[0] = 0;
   vertices[1] = 0;
   vertices[2] = _Ygl->rwidth+1;
   vertices[3] = 0;
   vertices[4] = _Ygl->rwidth+1;
   vertices[5] = _Ygl->rheight+1;

   vertices[6] = 0;
   vertices[7] = 0;
   vertices[8] = _Ygl->rwidth+1;
   vertices[9] = _Ygl->rheight+1;
   vertices[10] = 0;
   vertices[11] = _Ygl->rheight+1;


   texcord[0] = 0.0f;
   texcord[1] = 1.0f;
   texcord[2] = 1.0f;
   texcord[3] = 1.0f;
   texcord[4] = 1.0f;
   texcord[5] = 0.0f;

   texcord[6] = 0.0f;
   texcord[7] = 1.0f;
   texcord[8] = 1.0f;
   texcord[9] = 0.0f;
   texcord[10] = 0.0f;
   texcord[11] = 0.0f;

   glUniformMatrix4fv( _Ygl->renderfb.mtxModelView, 1, GL_FALSE, (GLfloat*)&_Ygl->mtxModelView.m[0][0] );
   glVertexAttribPointer(_Ygl->renderfb.vertexp,2,GL_INT, GL_FALSE,0,(GLvoid *)vertices );
   glVertexAttribPointer(_Ygl->renderfb.texcoordp,2,GL_FLOAT,GL_FALSE,0,(GLvoid *)texcord );
   glDrawArrays(GL_TRIANGLES, 0, 6);

   if( bwin0 || bwin1 )
   {
      glDisable(GL_STENCIL_TEST);
      glStencilFunc(GL_ALWAYS,0,0xFF);
   }
}

void YglSetClearColor(float r, float g, float b){
	_Ygl->clear_r = r;
	_Ygl->clear_g = g;
	_Ygl->clear_b = b;
}


void YglRender(void) {
   YglLevel * level;
   GLuint cprg=0;
   int from = 0;
   int to   = 0;
   YglMatrix mtx;
   YglMatrix dmtx;
   unsigned int i,j;

   YGLLOG("YglRender\n");

   glBindFramebuffer(GL_FRAMEBUFFER,0);

   glClearColor(_Ygl->clear_r, _Ygl->clear_g, _Ygl->clear_b, 1.0f);
   glClearDepthf(0.0f);
   glDepthMask(GL_TRUE);
   glEnable(GL_DEPTH_TEST);
   glClear(GL_COLOR_BUFFER_BIT|GL_DEPTH_BUFFER_BIT|GL_STENCIL_BUFFER_BIT);

   glActiveTexture(GL_TEXTURE0);
   glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
   if (YglTM->texture != NULL) {
     glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
     glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
     if (yglm_tm_allocs != yglm_tm_uploaded) {   /* [yabause] nothing allocated since the last upload: no copy */
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, YglTM->width, YglTM->yMax, GL_RGBA, GL_UNSIGNED_BYTE, 0);
        yglm_tm_uploaded = yglm_tm_allocs;
     }
     glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
     YglTM->texture = NULL;
   }
   
#if 0 // Test
   ShaderDrawTest();
#else
   glEnable(GL_BLEND);
   glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

   //YglRenderVDP1();

   YglLoadIdentity(&mtx);

   cprg = -1;

   YglSetVdp2Window();

   YglTranslatef(&mtx,0.0f,0.0f,-1.0f);

   for(i = 0;i < _Ygl->depth;i++)
   {
      level = _Ygl->levels + i;

         if( level->blendmode != 0 )
         {
            to = i;

            glEnable(GL_BLEND);
            glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

			if(Vdp1External.disptoggle&0x01) YglRenderFrameBuffer(from, to);
            from = to;

            // clean up
            cprg = -1;
            glUseProgram(0);
            glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
         }

         glDisable(GL_STENCIL_TEST);
         for( j=0;j<(level->prgcurrent+1); j++ )
         {
            if( level->prg[j].prgid != cprg )
            {
               cprg = level->prg[j].prgid;
               glUseProgram(level->prg[j].prg);


            }
            if(level->prg[j].setupUniform)
            {
               level->prg[j].setupUniform((void*)&level->prg[j]);
            }

            YglMatrixMultiply(&dmtx, &mtx, &_Ygl->mtxModelView);
            
  		    if( level->prg[j].currentQuad != 0 )
			    {
#if 0
            if (level->blendmode == 0){
              glDisable(GL_BLEND);
            }
            else if (level->blendmode == 1){
              glEnable(GL_BLEND);
              glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
            }
            else if (level->blendmode == 2){
              glEnable(GL_BLEND);
              glBlendFunc(GL_ONE, GL_ONE);
            }
#endif
					glUniformMatrix4fv(level->prg[j].mtxModelView, 1, GL_FALSE, (GLfloat*)&dmtx.m[0][0]);
				    glVertexAttribPointer(level->prg[j].vertexp,2,GL_FLOAT, GL_FALSE,0,(GLvoid *)level->prg[j].quads );
				    glVertexAttribPointer(level->prg[j].texcoordp,4,GL_FLOAT,GL_FALSE,0,(GLvoid *)level->prg[j].textcoords );
				    if( level->prg[j].vaid != 0 ) { glVertexAttribPointer(level->prg[j].vaid,4, GL_FLOAT, GL_FALSE, 0, level->prg[j].vertexAttribute); }
                    glDrawArrays(GL_TRIANGLES, 0, level->prg[j].currentQuad/2);
                    level->prg[j].currentQuad = 0;
			    }

          if( level->prg[j].cleanupUniform )
          {
               level->prg[j].cleanupUniform((void*)&level->prg[j]);
          }

         }
         level->prgcurrent = 0;

         YglTranslatef(&mtx,0.0f,0.0f,0.1f);

   }

   glEnable(GL_BLEND);
   glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
   if (Vdp1External.disptoggle & 0x01) YglRenderFrameBuffer(from, 8);

#endif
   glDisable(GL_TEXTURE_2D);
   glUseProgram(0);
   glGetError();
   glBindBuffer(GL_ARRAY_BUFFER, 0);
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER,0);
   glDisableVertexAttribArray(0);
   glDisableVertexAttribArray(1);
   glDisableVertexAttribArray(2);
   glDisable(GL_DEPTH_TEST);
   glDisable(GL_SCISSOR_TEST);
   YuiSwapBuffers();
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
   YglTM->texture = (unsigned int*)glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, 2048 * 1024 * 4, GL_MAP_WRITE_BIT);
#if defined(YGLM_DEBUG)
   if (YglTM->texture == NULL) { GLint m = -1, sz = -1; glGetBufferParameteriv(GL_PIXEL_UNPACK_BUFFER, GL_BUFFER_MAPPED, &m); glGetBufferParameteriv(GL_PIXEL_UNPACK_BUFFER, GL_BUFFER_SIZE, &sz); fprintf(stderr, "[YGLM] map fail err=%x mapped=%d size=%d pbo=%u\n", glGetError(), m, sz, _Ygl->pixelBufferID); }
#endif
   if (YglTM->texture == NULL){
	   abort();
   }
#if 0
   if ( ((Vdp1Regs->FBCR & 2) == 0) )
   {
	   YabThreadLock(_Ygl->mutex);
	   u32 current_drawframe = 0;
	   current_drawframe = _Ygl->drawframe;
	   _Ygl->drawframe = _Ygl->readframe;
	   _Ygl->readframe = current_drawframe;
	   Vdp1External.manualchange = 0;
	   YGLLOG("YglRenderVDP1: swap drawframe =%d readframe = %d\n", _Ygl->drawframe, _Ygl->readframe);
	   YabThreadUnLock(_Ygl->mutex);
   }
#endif
   return;
}

//////////////////////////////////////////////////////////////////////////////

void YglReset(void) {
   YglLevel * level;
   unsigned int i,j;

   YglTMReset();

   for(i = 0;i < (_Ygl->depth+1) ;i++) {
     level = _Ygl->levels + i;
     level->blendmode  = 0;
     level->prgcurrent = 0;
     level->uclipcurrent = 0;
     level->ux1 = -1;   /* [yabause] no rectangle: the first clipped sprite always draws its own */
     level->uy1 = -1;
     level->ux2 = -1;
     level->uy2 = -1;
     for( j=0; j< level->prgcount; j++ )
     {
         _Ygl->levels[i].prg[j].currentQuad = 0;
     }
   }
   _Ygl->msglength = 0;
}

//////////////////////////////////////////////////////////////////////////////

void YglShowTexture(void) {
   _Ygl->st = !_Ygl->st;
}

u32 * YglGetLineColorPointer(){
  int error;
  if (_Ygl->lincolor_tex == 0){
    glGetError();
    glGenTextures(1, &_Ygl->lincolor_tex);

    glGenBuffers(1, &_Ygl->linecolor_pbo);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->linecolor_pbo);
    glBufferData(GL_PIXEL_UNPACK_BUFFER, 512 * 4, NULL, GL_STREAM_DRAW);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

    glBindTexture(GL_TEXTURE_2D, _Ygl->lincolor_tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 512, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    if ((error = glGetError()) != GL_NO_ERROR)
    {
      YGLLOG("Fail to init lincolor_tex %04X", error);
      return NULL;
    }
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

  }

  glBindTexture(GL_TEXTURE_2D, _Ygl->lincolor_tex);
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->linecolor_pbo);
  _Ygl->lincolor_buf = (u32 *)glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, 512 * 4, GL_MAP_WRITE_BIT | GL_MAP_INVALIDATE_BUFFER_BIT);
  if ((error = glGetError()) != GL_NO_ERROR)
  {
    YGLLOG("Fail to init YglTM->texture %04X", error);
    return NULL;
  }
  glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);

  return _Ygl->lincolor_buf;
}

void YglSetLineColor(u32 * pbuf, int size){

  glBindTexture(GL_TEXTURE_2D, _Ygl->lincolor_tex);
  //if (_Ygl->lincolor_buf == pbuf) {
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->linecolor_pbo);
    glUnmapBuffer(GL_PIXEL_UNPACK_BUFFER);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, size, 1, GL_RGBA, GL_UNSIGNED_BYTE, 0);
    glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);
    _Ygl->lincolor_buf = NULL;
  //}
  glBindTexture(GL_TEXTURE_2D, 0 );
  return;
}

//////////////////////////////////////////////////////////////////////////////

void YglChangeResolution(int w, int h) {
   YglLoadIdentity(&_Ygl->mtxModelView);
   YglOrtho(&_Ygl->mtxModelView, 0.0f, (float)w, (float)h, 0.0f, 10.0f, 0.0f);

   if( _Ygl->rwidth != w || _Ygl->rheight != h ) {
       if (_Ygl->smallfbo != 0) {
         glDeleteFramebuffers(1, &_Ygl->smallfbo);
         _Ygl->smallfbo = 0;
         glDeleteTextures(1, &_Ygl->smallfbotex);
         _Ygl->smallfbotex = 0;
         glDeleteBuffers(1, &_Ygl->vdp1pixelBufferID);
         _Ygl->vdp1pixelBufferID = 0;
         _Ygl->pFrameBuffer = NULL;
       }
   }

   _Ygl->rwidth = w;
   _Ygl->rheight = h;

}

//////////////////////////////////////////////////////////////////////////////

void YglOnScreenDebugMessage(char *string, ...) {
   va_list arglist;

   va_start(arglist, string);
   vsprintf(_Ygl->message, string, arglist);
   va_end(arglist);
   _Ygl->msglength = (int)strlen(_Ygl->message);
}

#endif
