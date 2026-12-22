/*  Copyright 2003-2006 Guillaume Duhamel
    Copyright 2004 Lawrence Sebald
    Copyright 2004-2007 Theo Berkau
 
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

/*! \file vidogl.c
    \brief OpenGL video renderer
*/

#if defined(YAB_YGL_RENDER)   /* [yabause] GPU renderer of Yabause master, see glsub.h */

#include <math.h>
#define EPSILON (1e-10 )


#include "vidogl.h"
#include "vidshared.h"
#include "debug.h"
#include "vdp2.h"
#include "yabause.h"
#include "ygl.h"
/* [yabause] the fork's Vdp2ColorRamGetColor_func takes a 4th argument (u8);
   master's calls through the pointer pass 3: YGLM_CRGC adds it */
#define YGLM_CRGC(f_, ...) f_(__VA_ARGS__, 0)

/* [yabause] the fork's Vdp1ProcessSpritePixel reports the normal shadow apart
   (master folds it into shadow); not used here */
static int yglm_normalshadow;
#include "yui.h"
#include "../yab_perf.h"   /* [yabause] */

#if defined WORDS_BIGENDIAN
#define SAT2YAB1(alpha,temp)      (alpha | (temp & 0x7C00) << 1 | (temp & 0x3E0) << 14 | (temp & 0x1F) << 27)
#else
#define SAT2YAB1(alpha,temp)      (alpha << 24 | (temp & 0x1F) << 3 | (temp & 0x3E0) << 6 | (temp & 0x7C00) << 9)
#endif

#if defined WORDS_BIGENDIAN
#define SAT2YAB2(alpha,dot1,dot2)       (((dot2 & 0xFF) << 24) | ((dot2 & 0xFF00) << 8) | ((dot1 & 0xFF) << 8) | alpha)
#else
#define SAT2YAB2(alpha,dot1,dot2)       (alpha << 24 | ((dot1 & 0xFF) << 16) | (dot2 & 0xFF00) | (dot2 & 0xFF))
#endif

#define COLOR_ADDt(b)      (b>0xFF?0xFF:(b<0?0:b))
#define COLOR_ADDb(b1,b2)   COLOR_ADDt((signed) (b1) + (b2))
#ifdef WORDS_BIGENDIAN
#define COLOR_ADD(l,r,g,b)   (COLOR_ADDb((l >> 24) & 0xFF, r) << 24) | \
            (COLOR_ADDb((l >> 16) & 0xFF, g) << 16) | \
            (COLOR_ADDb((l >> 8) & 0xFF, b) << 8) | \
            (l & 0xFF)
#else
#define COLOR_ADD(l,r,g,b)   COLOR_ADDb((l & 0xFF), r) | \
            (COLOR_ADDb((l >> 8 ) & 0xFF, g) << 8) | \
            (COLOR_ADDb((l >> 16 ) & 0xFF, b) << 16) | \
            (l & 0xFF000000)
#endif

int VIDOGLInit(void);
void VIDOGLDeInit(void);
void VIDOGLResize(unsigned int, unsigned int, int);
int VIDOGLIsFullscreen(void);
int VIDOGLVdp1Reset(void);
void VIDOGLVdp1DrawStart(void);
void VIDOGLVdp1DrawEnd(void);
void VIDOGLVdp1NormalSpriteDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer);
void VIDOGLVdp1ScaledSpriteDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer);
void VIDOGLVdp1DistortedSpriteDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer);
void VIDOGLVdp1PolygonDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer);
void VIDOGLVdp1PolylineDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer);
void VIDOGLVdp1LineDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer);
void VIDOGLVdp1UserClipping(u8 * ram, Vdp1 * regs);
void VIDOGLVdp1SystemClipping(u8 * ram, Vdp1 * regs);
void VIDOGLVdp1LocalCoordinate(u8 * ram, Vdp1 * regs);
int VIDOGLVdp2Reset(void);
void VIDOGLVdp2DrawStart(void);
void VIDOGLVdp2DrawEnd(void);
void VIDOGLVdp2DrawScreens(void);
void VIDOGLVdp2SetResolution(u16 TVMD);
void YglGetGlSize(int *width, int *height);
void VIDOGLGetNativeResolution(int *width, int *height, int*interlace);
void VIDOGLVdp1ReadFrameBuffer(u32 type, u32 addr, void * out);
void VIDOGLVdp2DispOff(void);

/* [yabause] interface adapted to the VideoInterface_struct of this fork:
   - Resize takes (x, y, w, h, on, keep)
   - vdp2.cpp decides the VDP1 erase and the frame change per field and calls
     Vdp1EraseWrite / Vdp1FrameChange (master did both in YglRenderVDP1)
   - id VIDCORE_YGL so it can live beside the fork's own OpenGL renderer */
static int vdp2width;   /* [yabause] tentative definitions, defined below */
static int vdp2height;
static void VIDYglResize(int x, int y, unsigned int w, unsigned int h, int on, int keep)
{
   (void)x; (void)y; (void)keep;
   /* YglGLInit (in VIDOGLResize) creates the texture buffer again and maps
      it: unmap and free the old one first, and leave the new one unmapped,
      since this is also called from YuiSwapBuffers inside YglRender, which
      maps it right after */
   YglTMUnmap();
   if (_Ygl->pixelBufferID != 0)
   {
      glDeleteBuffers(1, &_Ygl->pixelBufferID);
      _Ygl->pixelBufferID = 0;
   }
   VIDOGLResize(w, h, on);
   YglTMUnmap();
}

static void VIDYglVdp1EraseWrite(void)
{
   YglEraseWriteVDP1();
}

static void VIDYglVdp1WriteFrameBuffer(u32 type, u32 addr, u32 val);   /* [yabause] below */
void YglV1CpuWriteFlush(void);
void YglV1Recolor(int change);   /* [yabause] ygles.c */
void YglV1RecolorForget(void);
static void VIDYglVdp1FrameChange(void)
{
   YglV1Recolor(1);   /* [yabause] with the colour RAM of now */
   YglV1CpuWriteFlush();   /* [yabause] dots the CPU wrote, onto the buffer being changed */
   YglFrameChangeVDP1();
}

static void VIDYglSetSettingValue(int type, int value)
{
   (void)type; (void)value;
}

static void VIDYglSync(void)
{
}

static void VIDYglOnUpdateColorRamWord(u32 addr)
{
   (void)addr;
}

static void VIDYglGetScreenshot(void ** outbuf, int * width, int * height)
{
   *outbuf = NULL;
   *width = 0;
   *height = 0;
}

static void VIDYglGetNativeResolution(int *width, int *height, int *interlace)
{
   *width = vdp2width;
   *height = vdp2height;
   *interlace = ((Vdp2Regs->TVMD & 0xC0) == 0xC0) ? 1 : 0;
}

VideoInterface_struct VIDYGL = {
VIDCORE_YGL,
"Yabause OpenGL/Direct3D Video Interface",
VIDOGLInit,
VIDOGLDeInit,
VIDYglResize,
VIDOGLIsFullscreen,
VIDOGLVdp1Reset,
VIDOGLVdp1DrawStart,
VIDOGLVdp1DrawEnd,
VIDOGLVdp1NormalSpriteDraw,
VIDOGLVdp1ScaledSpriteDraw,
VIDOGLVdp1DistortedSpriteDraw,
VIDOGLVdp1PolygonDraw,
VIDOGLVdp1PolylineDraw,
VIDOGLVdp1LineDraw,
VIDOGLVdp1UserClipping,
VIDOGLVdp1SystemClipping,
VIDOGLVdp1LocalCoordinate,
VIDOGLVdp1ReadFrameBuffer,
VIDYglVdp1WriteFrameBuffer,   /* [yabause] */
VIDYglVdp1EraseWrite,
VIDYglVdp1FrameChange,
VIDOGLVdp2Reset,
VIDOGLVdp2DrawStart,
VIDOGLVdp2DrawEnd,
VIDOGLVdp2DrawScreens,
YglGetGlSize,
VIDYglSetSettingValue,
VIDYglSync,
VIDYglGetNativeResolution,
VIDOGLVdp2DispOff,
VIDYglOnUpdateColorRamWord,
VIDYglGetScreenshot
};

float vdp1wratio=1;
float vdp1hratio=1;

int GlWidth=320;
int GlHeight=224;

int vdp1cor=0;
int vdp1cog=0;
int vdp1cob=0;

static int vdp2width;
static int vdp2height;
static int nbg0priority=0;
static int nbg1priority=0;
static int nbg2priority=0;
static int nbg3priority=0;
static int rbg0priority=0;

static u32 Vdp2ColorRamGetColor(u32 colorindex, int alpha);
static void Vdp2PatternAddrPos(vdp2draw_struct *info, int planex, int x, int planey, int y);
static void Vdp2DrawPatternPos(vdp2draw_struct *info, YglTexture *texture, int x, int y, int cx, int cy);
static INLINE void ReadVdp2ColorOffset(Vdp2 * regs, vdp2draw_struct *info, int mask);

// Window Parameter
static vdp2WindowInfo * m_vWindinfo0 = NULL;
static int m_vWindinfo0_size = -1;
static int m_b0WindowChg;
static vdp2WindowInfo * m_vWindinfo1 = NULL;
static int m_vWindinfo1_size = -1;
static int m_b1WindowChg;

static vdp2Lineinfo lineNBG0[512];
static vdp2Lineinfo lineNBG1[512];



// Rotate Screen
static vdp2rotationparameter_struct  paraA;
static vdp2rotationparameter_struct  paraB;



vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue2W( vdp2rotationparameter_struct * param, int index );
vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue1W( vdp2rotationparameter_struct * param, int index );
vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue2Wm3( vdp2rotationparameter_struct * param, int index );
vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue1Wm3( vdp2rotationparameter_struct * param, int index );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode00NoK( vdp2draw_struct * info, int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode00WithK( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode01NoK( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode01WithK( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode02NoK( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode02WithKA( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode02WithKB( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03NoK( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03WithKA( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03WithKB( vdp2draw_struct * info,int h, int v );
vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03WithK( vdp2draw_struct * info,int h, int v );


static void FASTCALL Vdp1ReadPriority(vdp1cmd_struct *cmd, int * priority, int * colorcl, int * normal_shadow );
static void FASTCALL Vdp1ReadTexture(vdp1cmd_struct *cmd, YglSprite *sprite, YglTexture *texture);

/* [yabause] Effective rotation parameter mode of RBG0. In mode 3 the VDP2 manual (8.2) shows the
   image of parameter B inside the effective area of the rotation parameter window and A elsewhere;
   with neither W0 (RPW0E) nor W1 (RPW1E) enabled in WCTLD there is no effective area, so the whole
   screen is parameter A, which is mode 0. Taking the W0 coordinates without its enable bit (as the
   original code did) put parameter B in the last 64 columns of Fighters Megamix in 704 wide mode:
   its W0 is 0..638 and B has no coefficients, so the floor showed a block of garbage there. */
static int YglRbgRpmd(void)
{
   const int m = Vdp2Regs->RPMD & 3;
   if (m == 3 && (Vdp2Regs->WCTLD & 0x0A) == 0) return 0;
   return m;
}

u32 FASTCALL Vdp2ColorRamGetColorCM01SC0(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot );
u32 FASTCALL Vdp2ColorRamGetColorCM01SC1(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot );
u32 FASTCALL Vdp2ColorRamGetColorCM01SC3(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot );
u32 FASTCALL Vdp2ColorRamGetColorCM2(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot );


//////////////////////////////////////////////////////////////////////////////

/* [yabause] The VDP2 takes a sprite dot as transparent only when its whole frame buffer word is 0 (8 bit
   sprite types: its low byte; with the sprite window on, types 2 to 7: its 15 low bits), not when the
   colour code left after the priority and colour calculation bits is 0 (Mednafen vdp2_render.cpp,
   T_DrawSpriteData): a word such as 0x4000 is colour 0 of the palette, opaque. Rayman draws the black
   frame around the binoculars of its level select with polygons of colour 0x4000 (sprite type 1:
   priority register 2, colour 0); they were dropped and the picture behind showed through. */
static int Vdp1PolyColorTransparent(u16 raw)
{
   const int type = Vdp2Regs->SPCTL & 0xF;
   if (type & 0x8)
      return (raw & 0xFF) == 0;
   if (raw == 0)
      return 1;
   if ((Vdp2Regs->SPCTL & 0x10) && type >= 2 && type <= 7 && (raw & 0x7FFF) == 0)
      return 1;
   return 0;
}

/* [yabause] Polygons, polylines and lines have no texture, but the VDP1 still runs the dot fetch of the colour mode
   for them, at the end of VDP1 RAM (Mednafen vdp1_line.cpp/vdp1_poly.cpp: TexFetch(0xFFFFFFFF)), and SPD and the end
   codes then decide whether CMDCOLR is drawn at all. The Need for Speed draws the needles of the dashboard as lines in
   colour mode 4 without SPD: they show because that RAM holds its power-on pattern (Vdp1Init); taking SPD alone made
   them transparent, and colour modes 1-5 took the colour from a lookup table, a bank without the low bits or a
   texture dot instead of CMDCOLR. */
static int Vdp1PolyFetchTransparent(const vdp1cmd_struct *cmd)
{
   const int SPD = (cmd->CMDPMOD & 0x40) != 0;
   const int ECD = (cmd->CMDPMOD & 0x80) != 0;   /* 1: end codes off */
   const int mode = (cmd->CMDPMOD >> 3) & 0x7;
   u32 v;
   if (mode <= 1)
   {
      v = T1ReadWord(Vdp1Ram, 0x7FFFE) & 0xF;
      return (!ECD && v == 0xF) || (!SPD && v == 0);
   }
   if (mode <= 4)
   {
      v = T1ReadWord(Vdp1Ram, 0x7FFFE) & 0xFF;
      return (!ECD && v == 0xFF) || (!SPD && v == 0);
   }
   v = T1ReadWord(Vdp1Ram, (mode >= 6) ? 0 : 0x7FFFE);
   return (!ECD && (v & 0xC000) == 0x4000) || (!SPD && v < 0x4000);
}

static u32 FASTCALL Vdp1ReadPolygonColor(vdp1cmd_struct *cmd)
{
	int shadow = 0;
	int priority = 0;
	int colorcl = 0;

	int endcnt = 0;
	int nromal_shadow = 0;

	u8 SPD = ((cmd->CMDPMOD & 0x40) != 0);
	u8 END = ((cmd->CMDPMOD & 0x80) != 0);
	u8 MSB = ((cmd->CMDPMOD & 0x8000) != 0);
	u32 alpha = 0xFF;
	u32 color = 0x00;
	int SPCCCS = (Vdp2Regs->SPCTL >> 12) & 0x3;

	VDP1LOG("Making new sprite %08X\n", charAddr);

	{
		/* [yabause] priority and colour calculation of CMDCOLR itself: no lookup table for a polygon */
		vdp1cmd_struct c0 = *cmd;
		c0.CMDPMOD &= ~0x38;
		Vdp1ReadPriority(&c0, &priority, &colorcl, &nromal_shadow);
	}
	alpha = 0xF8;
	if (((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01)
	{
		switch (SPCCCS)
		{
		case 0:
			if (priority <= ((Vdp2Regs->SPCTL >> 8) & 0x07))
				alpha = 0xF8 - ((colorcl << 3) & 0xF8);
			break;
		case 1:
			if (priority == ((Vdp2Regs->SPCTL >> 8) & 0x07))
				alpha = 0xF8 - ((colorcl << 3) & 0xF8);
			break;
		case 2:
			if (priority >= ((Vdp2Regs->SPCTL >> 8) & 0x07))
				alpha = 0xF8 - ((colorcl << 3) & 0xF8);
			break;
		case 3:
			//if( priority <= (Vdp2Regs->SPCTL>>8)&0x07 )
			//   alpha = 0xF8-((colorcl<<3)&0xF8);      
			break;
		}
	}

	alpha |= priority;

	/* [yabause] Transparent as the hardware decides it for a dot without texture (Vdp1PolyFetchTransparent); the
	   dot is CMDCOLR in every colour mode, so the colour is worked out as for colour mode 0 below. */
	if (Vdp1PolyFetchTransparent(cmd))
		return 0x00;
	switch (0)
	{
	case 0:
	{
		// 4 bpp Bank mode
		u32 colorBank = cmd->CMDCOLR;
		u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;

		// Pixel 1
		if (MSB) color = (alpha << 24);
		else if (colorBank == 0x0000){
			u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
			talpha |= priority;
			color = Vdp2ColorRamGetColor(colorBank + colorOffset, talpha);
		}
		else if (colorBank == nromal_shadow){
			u32 talpha = (u8)0xF8 - (u8)0x80;
			talpha |= priority;
			color = (talpha << 24);
		}
		else{

			if (SPCCCS == 0x03 ){
				u16 checkcol = T2ReadWord(Vdp2ColorRam, ((colorBank + colorOffset)<<2)&0xFFF );
				if (checkcol & 0x8000){
					u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
					talpha |= priority;
					color = Vdp2ColorRamGetColor(colorBank + colorOffset, talpha);
				}
				else{
					color = Vdp2ColorRamGetColor(colorBank + colorOffset, alpha);
				}
			}
			else{
				color = Vdp2ColorRamGetColor(colorBank + colorOffset, alpha);
			}
		}
		break;
	}
	}

	return color;
}



/* [yabause] Colour RAM lookup for the VDP1 texture decode: the colour of each CRAM entry without
   alpha (the alpha field of SAT2YAB1/2 is a separate OR), refreshed when CRAM or the colour mode
   changed. Vdp2ColorRamGetColor (a call, a switch and a CRAM read per texel) was most of v1dist.
   Checked at most once per line: as on the CPU path, the commands of one line see one CRAM. */
static u32 v1pal_rgb[2048];
static u8 v1pal_cram[0x1000];
static int v1pal_mode = -1;
static u32 v1pal_mask = 0x7FF;
static u32 v1pal_key = 0xFFFFFFFF;

static void Vdp1PalCheck(void)
{
   const u32 key = (yabsys.frame_count << 10) ^ yabsys.LineCount;
   int i;
   if (key == v1pal_key)
      return;
   v1pal_key = key;
   if (v1pal_mode == Vdp2Internal.ColorMode && memcmp(v1pal_cram, Vdp2ColorRam, 0x1000) == 0)
      return;
   memcpy(v1pal_cram, Vdp2ColorRam, 0x1000);
   v1pal_mode = Vdp2Internal.ColorMode;
   v1pal_mask = (v1pal_mode == 2) ? 0x3FF : 0x7FF;
   for (i = 0; i < 2048; i++)
      v1pal_rgb[i] = Vdp2ColorRamGetColor(i, 0);
}

#define Vdp1PalColor(idx, alpha) (v1pal_rgb[(idx) & v1pal_mask] | SAT2YAB1((u32)(alpha), 0))
#if defined(YGL_REAL_GL)
/* test harness: V1PAL_CHECK=1 compares every lookup with Vdp2ColorRamGetColor */
static unsigned long v1pal_n, v1pal_bad;
static u32 Vdp1PalColorChk(u32 idx, u32 alpha)
{
   static int on = -1;
   u32 c = v1pal_rgb[idx & v1pal_mask] | SAT2YAB1(alpha, 0);
   if (on < 0) on = getenv("V1PAL_CHECK") != NULL;
   if (on)
   {
      v1pal_n++;
      if (c != Vdp2ColorRamGetColor(idx, alpha)) v1pal_bad++;
      if ((v1pal_n & 0xFFFFF) == 0) fprintf(stderr, "[v1pal] %lu lookups, %lu different\n", v1pal_n, v1pal_bad);
   }
   return c;
}
#undef Vdp1PalColor
#define Vdp1PalColor(idx, alpha) Vdp1PalColorChk((u32)(idx), (u32)(alpha))
#endif

static void FASTCALL Vdp1ReadTexture(vdp1cmd_struct *cmd, YglSprite *sprite, YglTexture *texture)
{
   int shadow = 0;
   int priority = 0;
   int colorcl = 0;
   
   int ednmode;
   int endcnt = 0;
   int nromal_shadow = 0;

   u32 charAddr = cmd->CMDSRCA * 8;
   u32 dot;
   u8 SPD = ((cmd->CMDPMOD & 0x40) != 0);
   u8 END = ((cmd->CMDPMOD & 0x80) != 0);
   u8 MSB = ((cmd->CMDPMOD & 0x8000) != 0);
   u32 alpha = 0xFF;
   int SPCCCS = (Vdp2Regs->SPCTL >> 12) & 0x3;
   VDP1LOG("Making new sprite %08X\n", charAddr);
   Vdp1PalCheck();
   
   
   if( (cmd->CMDPMOD & 0x20) == 0)
      ednmode = 1;
   else 
      ednmode = 0;
   
   Vdp1ReadPriority(cmd, &priority, &colorcl, &nromal_shadow );

   
   alpha = 0xF8;
   if( ((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01  )
   {
	   switch (SPCCCS)
      {
      case 0:
         if( priority <= ((Vdp2Regs->SPCTL>>8)&0x07) )
         alpha = 0xF8-((colorcl<<3)&0xF8);      
         break;
      case 1:
         if( priority == ((Vdp2Regs->SPCTL>>8)&0x07) )
         alpha = 0xF8-((colorcl<<3)&0xF8);      
         break;
      case 2:
         if( priority >= ((Vdp2Regs->SPCTL>>8)&0x07) )
         alpha = 0xF8-((colorcl<<3)&0xF8);      
         break;
      case 3:
         //if( priority <= (Vdp2Regs->SPCTL>>8)&0x07 )
      //   alpha = 0xF8-((colorcl<<3)&0xF8);      
         break;
      }
   }

   alpha |= priority;
   
   switch((cmd->CMDPMOD >> 3) & 0x7)
   {
      case 0:
      {
         // 4 bpp Bank mode
         u32 colorBank = cmd->CMDCOLR;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
         u16 i;

         for(i = 0;i < sprite->h;i++)
         {
            u16 j;
            j = 0;
            while(j < sprite->w)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF);

               // Pixel 1
               if (((dot >> 4) == 0) && !SPD) *texture->textdata++ = 0x00;
               else if( ((dot >> 4) == 0x0F) && !END ) *texture->textdata++ = 0x00;
               else if( MSB ) *texture->textdata++ = (alpha<<24);
			   else if (((dot >> 4) | colorBank) == 0x0000){
				   //u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
				   //talpha |= priority;
				   *texture->textdata++ = 0; //Vdp1PalColor(((dot >> 4) | colorBank) + colorOffset, talpha);
			   }
			   else if (((dot >> 4) | colorBank) == nromal_shadow){
				   u32 talpha = (u8)0xF8 - (u8)0x80;
				   talpha |= priority;
				   *texture->textdata++ = (talpha << 24);
			   }
			   else{
				   int colorindex = ((dot >> 4) | colorBank) + colorOffset;
				   if (SPCCCS == 0x03){
					   u16 checkcol = T2ReadWord(Vdp2ColorRam, ((colorindex) << Vdp2Internal.ColorMode) & 0xFFF);
					   if (checkcol & 0x8000){
						   u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
						   talpha |= priority;
						   *texture->textdata++ = Vdp1PalColor(colorindex, talpha);
					   }
					   else{
						   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
					   }
				   }
				   else{
					   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
				   }
			   }
               j += 1;

               // Pixel 2
               if (((dot & 0xF) == 0) && !SPD) *texture->textdata++  = 0x00;
               else if( ((dot & 0xF) == 0x0F) && !END ) *texture->textdata++ = 0x00;
               else if( MSB ) *texture->textdata++ = (alpha<<24);
               else if (((dot & 0x0F) | colorBank) == 0x0000){
                 //u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
                 //talpha |= priority;
				   *texture->textdata++ = 0; // Vdp1PalColor(((dot & 0xF) | colorBank) + colorOffset, talpha);
			   }
			   else if (((dot & 0xF) | colorBank) == nromal_shadow){
				   u32 talpha = (u8)0xF8 - (u8)0x80;
				   talpha |= priority;
				   *texture->textdata++ = (talpha << 24);
			   }
			   else{
				   int colorindex = ((dot & 0xF) | colorBank) + colorOffset;
				   if (SPCCCS == 0x03){
					   u16 checkcol = T2ReadWord(Vdp2ColorRam, ((colorindex) << Vdp2Internal.ColorMode) & 0xFFF);
					   if (checkcol & 0x8000){
						   u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
						   talpha |= priority;
						   *texture->textdata++ = Vdp1PalColor(colorindex, talpha);
					   }
					   else{
						   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
					   }
				   }
				   else{
					   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
				   }
			   }
               j += 1;

               charAddr += 1;
            }
            texture->textdata += texture->w;
         }
         break;
      }
      case 1:
      {
         // 4 bpp LUT mode
         u16 temp;
         u32 colorLut = cmd->CMDCOLR * 8;
         u16 i;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
         const u32 rgb_alpha = alpha;   /* [yabause] RGB entries: the alpha of the command, not that of the last palette entry */
         
         for(i = 0;i < sprite->h;i++)
         {
            u16 j;
            j = 0;
            endcnt = 0;
            while(j < sprite->w)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF);

               if( ednmode && endcnt >= 2 )
               {
                  *texture->textdata++ = 0x00;
               }else if (((dot >> 4) == 0) && !SPD)
               {
                  *texture->textdata++ = 0;
               }else if (((dot >> 4) == 0x0F) && !END ) // 6. Commandtable end code
               {
                  *texture->textdata++ = 0x0;
                  endcnt++;
                  
               }else{
                  temp = T1ReadWord(Vdp1Ram, ((dot >> 4) * 2 + colorLut) & 0x7FFFF);
                  if (temp & 0x8000)
                  {
                     if( MSB ) *texture->textdata++ = (rgb_alpha<<24);
                     else *texture->textdata++ = SAT2YAB1(rgb_alpha, temp);
                  }else if( temp != 0x0000)
                  {
                     Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &temp, &shadow, &yglm_normalshadow, &priority, &colorcl);
                     if( shadow != 0 ) 
                     {
						 u32 talpha = (u8)0xF8 - (u8)0x80;
						 talpha |= priority;
						 *texture->textdata++ = (talpha << 24);
                     }else{
#ifdef WORDS_BIGENDIAN
                        priority = ((u8 *)&Vdp2Regs->PRISA)[priority^1]&0x7;
                        colorcl =  ((u8 *)&Vdp2Regs->CCRSA)[colorcl^1]&0x1F;
#else
                        priority = ((u8 *)&Vdp2Regs->PRISA)[priority]&0x7;
                        colorcl =  ((u8 *)&Vdp2Regs->CCRSA)[colorcl]&0x1F;
#endif
                        alpha = 0xF8;
                        if( ((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01  )
                        {
							switch (SPCCCS)
                           {
                           case 0:
                              if( priority <= ((Vdp2Regs->SPCTL>>8)&0x07) )
                              alpha = 0xF8-((colorcl<<3)&0xF8);      
                              break;
                           case 1:
                              if( priority == ((Vdp2Regs->SPCTL>>8)&0x07) )
                              alpha = 0xF8-((colorcl<<3)&0xF8);      
                              break;
                           case 2:
                              if( priority >= ((Vdp2Regs->SPCTL>>8)&0x07) )
                              alpha = 0xF8-((colorcl<<3)&0xF8);      
                              break;
						   case 3:
						   {
							   u16 checkcol = T2ReadWord(Vdp2ColorRam, ((temp + colorOffset) << Vdp2Internal.ColorMode) & 0xFFF);
							   if (checkcol & 0x8000){
								   alpha = 0xF8 - ((colorcl << 3) & 0xF8);
							   }
						   }
                              break;
                           }                     
                        }
                        alpha |= priority;
                        if( MSB ) *texture->textdata++ = (alpha<<24);
                        else *texture->textdata++ = Vdp1PalColor(temp+colorOffset, alpha);
                        
                     }
                  }else{
                     *texture->textdata++ = 0x0;
                  }
               }

               j += 1;

               if( ednmode && endcnt >= 2 )
               {
                  *texture->textdata++ = 0x00;
               }else if (((dot & 0xF) == 0) && !SPD)
               {
                  *texture->textdata++ = 0x00;
               }else if (((dot&0x0F) == 0x0F) && !END )
               {
                  *texture->textdata++ = 0x0;
                  endcnt++;
               }else{
                  
                  temp = T1ReadWord(Vdp1Ram, ((dot & 0xF) * 2 + colorLut) & 0x7FFFF);
                  
                  if (temp & 0x8000)
                  {
                     if( MSB ) *texture->textdata++ = (rgb_alpha<<24);
                     else *texture->textdata++ = SAT2YAB1(rgb_alpha, temp);
                  }else if( temp != 0x0000)
                  {
                     
                     Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &temp, &shadow, &yglm_normalshadow, &priority, &colorcl);
                     if( shadow != 0 ) 
                     {
						 u32 talpha = (u8)0xF8 - (u8)0x80;
						 talpha |= priority;
						 *texture->textdata++ = (talpha << 24);
                     }else{                     
#ifdef WORDS_BIGENDIAN
                        priority = ((u8 *)&Vdp2Regs->PRISA)[priority^1]&0x7;
                        colorcl =  ((u8 *)&Vdp2Regs->CCRSA)[colorcl^1]&0x1F;
#else
                        priority = ((u8 *)&Vdp2Regs->PRISA)[priority]&0x7;
                        colorcl =  ((u8 *)&Vdp2Regs->CCRSA)[colorcl]&0x1F;
#endif
                        alpha = 0xF8;
                        if( ((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01  )
                        {
							switch (SPCCCS)
                           {
                           case 0:
                              if( priority <= ((Vdp2Regs->SPCTL>>8)&0x07) )
                              alpha = 0xF8-((colorcl<<3)&0xF8);      
                              break;
                           case 1:
                              if( priority == ((Vdp2Regs->SPCTL>>8)&0x07) )
                              alpha = 0xF8-((colorcl<<3)&0xF8);      
                              break;
                           case 2:
                              if( priority >= ((Vdp2Regs->SPCTL>>8)&0x07) )
                              alpha = 0xF8-((colorcl<<3)&0xF8);      
                              break;
						   case 3:
						   {
							   u16 checkcol = T2ReadWord(Vdp2ColorRam, ((temp + colorOffset) << Vdp2Internal.ColorMode) & 0xFFF);
							   if (checkcol & 0x8000){
								   alpha = 0xF8 - ((colorcl << 3) & 0xF8);
							   }
						   }
                              break;
                           } 
                        }
                        alpha |= priority;
                        if( MSB ) *texture->textdata++ = (alpha<<24);
                        else *texture->textdata++ = Vdp1PalColor(temp+colorOffset, alpha);
                     }
                  }else
                     *texture->textdata++ = 0x0;
               }

               j += 1;

               charAddr += 1;
            }
            texture->textdata += texture->w;
         }
         break;
      }
      case 2:
      {
         // 8 bpp(64 color) Bank mode
        u32 colorBank = cmd->CMDCOLR & 0xFFC0;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;

         u16 i, j;
         
         for(i = 0;i < sprite->h;i++)
         {
            for(j = 0;j < sprite->w;j++)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF) & 0x3F;
               charAddr++;

               if ((dot == 0) && !SPD) *texture->textdata++ = 0x00;
			   else if (dot == 0x0000){ *texture->textdata++ = 0x00; }
               else if( (dot == 0x3F) && !END ) *texture->textdata++ = 0x00;
               else if( MSB ) *texture->textdata++ = (alpha<<24);
			   else if ((dot | colorBank) == nromal_shadow){
				   u32 talpha = (u8)0xF8 - (u8)0x80;
				   talpha |= priority;
				   *texture->textdata++ = (talpha << 24);
			   }
			   else{
				   const int colorindex = (dot | colorBank) + colorOffset;
				   if (SPCCCS == 0x03){
					   u16 checkcol = T2ReadWord(Vdp2ColorRam, ((colorindex) << Vdp2Internal.ColorMode) & 0xFFF);
					   if (checkcol & 0x8000){
						   u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
						   talpha |= priority;
						   *texture->textdata++ = Vdp1PalColor(colorindex, talpha);
					   }
					   else{
						   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
					   }
				   }
				   else{
					   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
				   }
			   }
            }
            texture->textdata += texture->w;
         }
         break;
      }
      case 3:
      {
         // 8 bpp(128 color) Bank mode
        u32 colorBank = cmd->CMDCOLR & 0xFF80;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
         u16 i, j;
         
         for(i = 0;i < sprite->h;i++)
         {
            for(j = 0;j < sprite->w;j++)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF) &0x7F;
               charAddr++;

               if ((dot == 0) && !SPD) *texture->textdata++ = 0x00;
			   else if (dot == 0x0000){ *texture->textdata++ = 0x00; }
               else if( (dot == 0x7F) && !END ) *texture->textdata++ = 0x00;
               else if( MSB ) *texture->textdata++ = (alpha<<24);
			   else if ((dot | colorBank) == nromal_shadow){
				   u32 talpha = (u8)0xF8 - (u8)0x80;
				   talpha |= priority;
				   *texture->textdata++ = (talpha << 24);
			   }else{
				   const int colorindex = (dot | colorBank) + colorOffset;
				   if (SPCCCS == 0x03){
					   u16 checkcol = T2ReadWord(Vdp2ColorRam, ((colorindex) << Vdp2Internal.ColorMode) & 0xFFF);
					   if (checkcol & 0x8000){
						   u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
						   talpha |= priority;
						   *texture->textdata++ = Vdp1PalColor(colorindex, talpha);
					   }
					   else{
						   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
					   }
				   }
				   else{
					   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
				   }
			   }

            }
            texture->textdata += texture->w;
         }
         break;
      }
      case 4:
      {
         // 8 bpp(256 color) Bank mode
        u32 colorBank = cmd->CMDCOLR & 0xFF00;
         u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
         u16 i, j;

         for(i = 0;i < sprite->h;i++)
         {
            for(j = 0;j < sprite->w;j++)
            {
               dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF);
               charAddr++;

               if ((dot == 0) && !SPD) *texture->textdata++ = 0x00;
			   else if (dot == 0x0000){ *texture->textdata++ = 0x00; }
               else if( (dot == 0xFF) && !END ) *texture->textdata++ = 0x0;
               else if( MSB ) *texture->textdata++ = (alpha<<24);
			   else if ((dot | colorBank) == nromal_shadow){
				   u32 talpha = (u8)0xF8 - (u8)0x80;
				   talpha |= priority;
				   *texture->textdata++ = (talpha << 24);
			   }
			   else{
				   const int colorindex = (dot | colorBank) + colorOffset;
				   if (SPCCCS == 0x03){
					   u16 checkcol = T2ReadWord(Vdp2ColorRam, ((colorindex) << Vdp2Internal.ColorMode) & 0xFFF);
					   if (checkcol & 0x8000){
						   u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
						   talpha |= priority;
						   *texture->textdata++ = Vdp1PalColor(colorindex, talpha);
					   }
					   else{
						   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
					   }
				   }
				   else{
					   *texture->textdata++ = Vdp1PalColor(colorindex, alpha);
				   }
			   }
            }
            texture->textdata += texture->w;
         }
         break;
      }
      case 5:
      {
         // 16 bpp Bank mode
         u16 i, j;
         for(i = 0;i < sprite->h;i++)
         {
            for(j = 0;j < sprite->w;j++)
            {
               dot = T1ReadWord(Vdp1Ram, charAddr & 0x7FFFF);
               charAddr += 2;

               //if (!(dot & 0x8000) && (Vdp2Regs->SPCTL & 0x20)) printf("mixed mode\n");
               if (!(dot & 0x8000) && !SPD) *texture->textdata++ = 0x00;
			   else if (dot == 0x0000){ *texture->textdata++ = 0x00; }
               else if( (dot == 0x7FFF) && !END ) *texture->textdata++ = 0x0;
               else if( MSB ) *texture->textdata++ = (alpha<<24);
			   else if (dot == nromal_shadow){
				   u32 talpha = (u8)0xF8 - (u8)0x80;
				   talpha |= priority;
				   *texture->textdata++ = (talpha << 24);
			   }
			   else if (SPCCCS == 0x03 && (dot&0x8000) ){
				   u32 talpha = 0xF8 - ((colorcl << 3) & 0xF8);
				   talpha |= priority;
				   *texture->textdata++ = SAT2YAB1(talpha, dot);
			   }
			   else *texture->textdata++ = SAT2YAB1(alpha, dot);
            }
            texture->textdata += texture->w;
         }
         break;
      }
      default:
         VDP1LOG("Unimplemented sprite color mode: %X\n", (cmd->CMDPMOD >> 3) & 0x7);
         break;
   }
}

//////////////////////////////////////////////////////////////////////////////

static void FASTCALL Vdp1ReadPriority(vdp1cmd_struct *cmd, int * priority, int * colorcl, int * normal_shadow )
{
   u8 SPCLMD = Vdp2Regs->SPCTL;
   u8 sprite_register;
   u8 *sprprilist = (u8 *)&Vdp2Regs->PRISA;
   u8 *cclist = (u8 *)&Vdp2Regs->CCRSA;   
   u16 lutPri;
   u16 *reg_src = &cmd->CMDCOLR;
   int not_lut = 1;

   // is the sprite is RGB or LUT (in fact, LUT can use bank color, we just hope it won't...)
   /* [yabause] colour mode 5 (RGB) ignores CMDCOLR: the texels carry their own MSB, so with mixed
      RGB/palette (SPCLMD) they use register 0 whatever is left in CMDCOLR. Fighters Megamix leaves
      garbage there on alternate frames: a whole fighter took priority register 3 and vanished
      behind the background (flickering, missing polygons). */
   if ((SPCLMD & 0x20) && ((cmd->CMDCOLR & 0x8000) || ((cmd->CMDPMOD >> 3) & 0x7) == 5))
   {
      // RGB data, use register 0
      *priority = Vdp2Regs->PRISA & 0x7;
      return;
   }

   if (((cmd->CMDPMOD >> 3) & 0x7) == 1) {
      u32 charAddr, dot, colorLut;

      *priority = Vdp2Regs->PRISA & 0x7;
      /* [yabause] Mixed RGB/palette (SPCLMD): the RGB entries of the table use register 0 (priority and colour
         calculation ratio); each palette entry takes its own priority bits per dot (Vdp1ReadTexture,
         Vdp1GpuLut). The priority of the first dot was taken for the whole sprite: in Sega Ages OutRun the
         lower half of the cars starts on a shadow dot (0x1000, priority 5 = colour calculation condition), so
         its RGB body came out almost transparent. */
      if (SPCLMD & 0x20)
      {
         *colorcl = Vdp2Regs->CCRSA & 0x1F;
         return;
      }

      charAddr = cmd->CMDSRCA * 8;
      dot = T1ReadByte(Vdp1Ram, charAddr & 0x7FFFF);
      colorLut = cmd->CMDCOLR * 8;
      lutPri = T1ReadWord(Vdp1Ram, (dot >> 4) * 2 + colorLut);
      if (!(lutPri & 0x8000)) {
         not_lut = 0;
         reg_src = &lutPri;
      } else
         return;
   }

   {
      u8 sprite_type = SPCLMD & 0xF;
      switch(sprite_type)
      {
         case 0:
            sprite_register = (*reg_src & 0xC000) >> 14;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>11)&0x07)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[(cmd->CMDCOLR>>11)&0x07]&0x1F;
#endif
			*normal_shadow = 0x7FE;
            if (not_lut) cmd->CMDCOLR &= 0x7FF;
            break;
         case 1:
            sprite_register = (*reg_src & 0xE000) >> 13;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>11)&0x03)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[(cmd->CMDCOLR>>11)&0x03]&0x1F;
#endif
			*normal_shadow = 0x7FE;
            if (not_lut) cmd->CMDCOLR &= 0x7FF;
            break;
         case 2:
            sprite_register = (*reg_src >> 14) & 0x1;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>11)&0x07)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[(cmd->CMDCOLR>>11)&0x07]&0x1F;
#endif
			*normal_shadow = 0x7FE;
            if (not_lut) cmd->CMDCOLR &= 0x7FF;
            break;
         case 3:
            sprite_register = (*reg_src & 0x6000) >> 13;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>11)&0x03)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>11)&0x03)]&0x1F;
#endif
			*normal_shadow = 0x7FE;
            if (not_lut) cmd->CMDCOLR &= 0x7FF;
            break;
         case 4:
            sprite_register = (*reg_src & 0x6000) >> 13;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>10)&0x07)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>10)&0x07)]&0x1F;
#endif
			*normal_shadow = 0x3FE;
            if (not_lut) cmd->CMDCOLR &= 0x3FF;
            break;
         case 5:
            sprite_register = (*reg_src & 0x7000) >> 12;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>11)&0x01)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>11)&0x01)]&0x1F;
#endif
			*normal_shadow = 0x7FE;
            if (not_lut) cmd->CMDCOLR &= 0x7FF;
            break;
         case 6:
            sprite_register = (*reg_src & 0x7000) >> 12;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>10)&0x03)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>10)&0x03)]&0x1F;
#endif
			*normal_shadow = 0x3FE;
            if (not_lut) cmd->CMDCOLR &= 0x3FF;
            break;
         case 7:
            sprite_register = (*reg_src & 0x7000) >> 12;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>9)&0x07)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>9)&0x07)]&0x1F;
#endif
			*normal_shadow = 0x1FE;
            if (not_lut) cmd->CMDCOLR &= 0x1FF;
            break;
         case 8:
            sprite_register = (*reg_src & 0x80) >> 7;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
#else
            *priority = sprprilist[sprite_register] & 0x7;
#endif
			*normal_shadow = 0x7E;
            *colorcl =  cclist[0]&0x1F;
            if (not_lut) cmd->CMDCOLR &= 0x7F;
            break;
         case 9:
            sprite_register = (*reg_src & 0x80) >> 7;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x01)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x01)]&0x1F;
#endif
			*normal_shadow = 0x3E;
            if (not_lut) cmd->CMDCOLR &= 0x3F;
            break;
         case 10:
            sprite_register = (*reg_src & 0xC0) >> 6;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
#else
            *priority = sprprilist[sprite_register] & 0x7;
#endif
            *colorcl =  cclist[0]&0x1F;
            if (not_lut) cmd->CMDCOLR &= 0x3F;
            break;
         case 11:
            sprite_register = 0;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x03)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x03)]&0x1F;
#endif
			*normal_shadow = 0x3E;
            if (not_lut) cmd->CMDCOLR &= 0x3F;
            break;
         case 12:
            sprite_register = (*reg_src & 0x80) >> 7;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
#else
            *priority = sprprilist[sprite_register] & 0x7;
#endif
            *colorcl =  cclist[0]&0x1F;
			*normal_shadow = 0x3E;
            if (not_lut) cmd->CMDCOLR &= 0xFF;
            break;
         case 13:
            sprite_register = (*reg_src & 0x80) >> 7;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x01)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x01)]&0x1F;
#endif
			*normal_shadow = 0xFE;
            if (not_lut) cmd->CMDCOLR &= 0xFF;
            break;
         case 14:
            sprite_register = (*reg_src & 0xC0) >> 6;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[1]&0x1F;            
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[0]&0x1F;
#endif
			*normal_shadow = 0xFE;
            if (not_lut) cmd->CMDCOLR &= 0xFF;
            break;
         case 15:
            sprite_register = 0;
#ifdef WORDS_BIGENDIAN
            *priority = sprprilist[sprite_register^1] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x03)^1]&0x1F;
#else
            *priority = sprprilist[sprite_register] & 0x7;
            *colorcl =  cclist[((cmd->CMDCOLR>>6)&0x03)]&0x1F;
#endif
			*normal_shadow = 0xFE;
            if (not_lut) cmd->CMDCOLR &= 0xFF;
            break;
         default:
            VDP1LOG("sprite type %d not implemented\n", sprite_type);

            // if we don't know what to do with a sprite, we put it on top
            *priority = 7;
            break;
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

static void Vdp1SetTextureRatio(int vdp2widthratio, int vdp2heightratio)
{
   float vdp1w=1;
   float vdp1h=1;

   // may need some tweaking

   // Figure out which vdp1 screen mode to use
   switch (Vdp1Regs->TVMR & 7)
   {
      case 0:
      case 2:
      case 3:
          vdp1w=1;
          break;
      case 1:
          vdp1w=2;
          break;
      default:
          vdp1w=1;
          vdp1h=1;
          break;
   }

   // Is double-interlace enabled?
   if (Vdp1Regs->FBCR & 0x8)
      vdp1h=2;

   vdp1wratio = (float)vdp2widthratio / vdp1w;
   vdp1hratio = (float)vdp2heightratio / vdp1h;
}

//////////////////////////////////////////////////////////////////////////////

static u32 Vdp2ColorRamGetColor(u32 colorindex, int alpha)
{
   switch(Vdp2Internal.ColorMode)
   {
      case 0:
      case 1:
      {
         u32 tmp;
         colorindex <<= 1;
         tmp = T2ReadWord(Vdp2ColorRam, colorindex & 0xFFF);
         return SAT2YAB1(alpha, tmp);
      }
      case 2:
      {
         u32 tmp1, tmp2;
         colorindex <<= 2;
         colorindex &= 0xFFF;
         tmp1 = T2ReadWord(Vdp2ColorRam, colorindex);
         tmp2 = T2ReadWord(Vdp2ColorRam, colorindex+2);
         return SAT2YAB2(alpha, tmp1, tmp2);
      }
      default: break;
   }
   return 0;
}

u32 FASTCALL Vdp2ColorRamGetColorCM01SC0(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot )
{
   u32 tmp;
   tmp = T2ReadWord(Vdp2ColorRam, (colorindex<<1) & 0xFFF);
   return SAT2YAB1(alpha,tmp);
}

u32 FASTCALL Vdp2ColorRamGetColorCM01SC1(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot )
{
   u32 tmp;
   tmp = T2ReadWord(Vdp2ColorRam, (colorindex<<1) & 0xFFF);   
   if( (info->specialcolorfunction & 1) == 0 )
   {
      return SAT2YAB1(0xFF,tmp);
   }
   return SAT2YAB1(alpha,tmp);
}

u32 FASTCALL Vdp2ColorRamGetColorCM01SC3(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot )
{
   u32 tmp;
   colorindex <<= 1;
   tmp = T2ReadWord(Vdp2ColorRam, colorindex & 0xFFF);
   if( ((tmp & 0x8000) == 0) )
   {
      return SAT2YAB1(0xFF,tmp);
   }
   return SAT2YAB1(alpha,tmp);
}

u32 FASTCALL Vdp2ColorRamGetColorCM2(vdp2draw_struct * info, u32 colorindex, int alpha, u8 lowdot )
{
   u32 tmp1, tmp2;
   colorindex <<= 2;
   colorindex &= 0xFFF;
   tmp1 = T2ReadWord(Vdp2ColorRam, colorindex);
   tmp2 = T2ReadWord(Vdp2ColorRam, colorindex+2);
   return SAT2YAB2(alpha, tmp1, tmp2);   
}

static int Vdp2SetGetColor( vdp2draw_struct * info )
{
   switch(Vdp2Internal.ColorMode)
   {
      case 0:
      case 1:
         switch( info->specialcolormode )
         {
         case 0:
            info->Vdp2ColorRamGetColor = (Vdp2ColorRamGetColor_func) Vdp2ColorRamGetColorCM01SC0;
            break;
         case 1:
            info->Vdp2ColorRamGetColor = (Vdp2ColorRamGetColor_func) Vdp2ColorRamGetColorCM01SC1;
            break;
         case 2:
            info->Vdp2ColorRamGetColor = (Vdp2ColorRamGetColor_func) Vdp2ColorRamGetColorCM01SC0; // Not Supported Yet!
            break;
         case 3:
            info->Vdp2ColorRamGetColor = (Vdp2ColorRamGetColor_func) Vdp2ColorRamGetColorCM01SC3;
            break;
         default:             
            info->Vdp2ColorRamGetColor = (Vdp2ColorRamGetColor_func) Vdp2ColorRamGetColorCM01SC0;
            break;
         }
         break;
      case 2:
         info->Vdp2ColorRamGetColor = (Vdp2ColorRamGetColor_func) Vdp2ColorRamGetColorCM2;
         break;
      default: 
         info->Vdp2ColorRamGetColor = (Vdp2ColorRamGetColor_func) Vdp2ColorRamGetColorCM01SC0;
         break;
   }   
   return 0;
}

//////////////////////////////////////////////////////////////////////////////
// Window

static void Vdp2GenerateWindowInfo(void)
{
    int i;
    int HShift;
    int v = 0;
    u32 LineWinAddr;

    // Is there BG uses Window0?
    if( (Vdp2Regs->WCTLA & 0X2) || (Vdp2Regs->WCTLA & 0X200) || (Vdp2Regs->WCTLB & 0X2) || (Vdp2Regs->WCTLB & 0X200) ||
        (Vdp2Regs->WCTLC & 0X2) || (Vdp2Regs->WCTLC & 0X200) || (Vdp2Regs->WCTLD & 0X2) || (Vdp2Regs->WCTLD & 0X200) || (Vdp2Regs->RPMD == 0X03) )
    {

        // resize to fit resolusion
        if( m_vWindinfo0_size != vdp2height )
        {
            if(m_vWindinfo0 != NULL) free(m_vWindinfo0);
            m_vWindinfo0 = (vdp2WindowInfo*)malloc(sizeof(vdp2WindowInfo)*(vdp2height+8));

            for( i=0; i<vdp2height; i++ )
            {
               m_vWindinfo0[i].WinShowLine = 1; 
               m_vWindinfo0[i].WinHStart   = 0;
               m_vWindinfo0[i].WinHEnd     = 1024;
            }

            m_vWindinfo0_size = vdp2height;
            m_b0WindowChg = 1;
        }

        HShift = 0;
        if( vdp2width>=640 ) HShift = 0; else HShift = 1;


        // Line Table mode
        if( (Vdp2Regs->LWTA0.part.U & 0x8000) )
        {
            int preHStart = -1;
            int preHEnd = -1;
            
            // start address
            LineWinAddr = (u32)((( (Vdp2Regs->LWTA0.part.U & 0x07) << 15) | (Vdp2Regs->LWTA0.part.L >> 1) ) << 2);
            _Ygl->win0_vertexcnt = 0;
            
            for( v = 0; v < vdp2height; v++ )
            {
                if( v < Vdp2Regs->WPSY0 || v > Vdp2Regs->WPEY0 )
                {
                    if( m_vWindinfo0[v].WinShowLine ) m_b0WindowChg = 1;
                    m_vWindinfo0[v].WinShowLine = 0;

                }else{
                    short HStart = T1ReadWord(Vdp2Ram, LineWinAddr + (v << 2));
                    short HEnd   = T1ReadWord(Vdp2Ram, LineWinAddr + (v << 2) + 2);

                    if( HStart < HEnd )
                    {
                        HStart >>= HShift;
                        HEnd   >>= HShift;

                        if( !( m_vWindinfo0[v].WinHStart == HStart && m_vWindinfo0[v].WinHEnd == HEnd ) )
                        {
                            m_b0WindowChg = 1;
                        }

                        m_vWindinfo0[v].WinHStart = HStart;
                        m_vWindinfo0[v].WinHEnd   = HEnd;
                        m_vWindinfo0[v].WinShowLine = 1;

                    }else{
                        if( m_vWindinfo0[v].WinShowLine ) m_b0WindowChg = 1;
                        m_vWindinfo0[v].WinHStart = 0;
                        m_vWindinfo0[v].WinHEnd   = 0;
                        m_vWindinfo0[v].WinShowLine = 0;
                    
                    }

					if (v == Vdp2Regs->WPSY0)
					{
						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 0] = HStart;
						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 1] = v;
						_Ygl->win0_vertexcnt++;
						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 0] = HEnd;
						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 1] = v;
						_Ygl->win0_vertexcnt++;

					}
					else if ((HStart != preHStart || HEnd != preHEnd) || v == (Vdp2Regs->WPEY0 - 1))
					{
						if ((v - 1) != _Ygl->win0v[(_Ygl->win0_vertexcnt - 1) * 2 + 1])
						{
							_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 0] = preHStart;
							_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 1] = v - 1;
							_Ygl->win0_vertexcnt++;
							_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 0] = preHEnd;
							_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 1] = v - 1;
							_Ygl->win0_vertexcnt++;
						}

						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 0] = HStart;
						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 1] = v;
						_Ygl->win0_vertexcnt++;
						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 0] = HEnd;
						_Ygl->win0v[_Ygl->win0_vertexcnt * 2 + 1] = v;
						_Ygl->win0_vertexcnt++;
					}

					preHStart = HStart;
					preHEnd = HEnd;


                }
            }

        // Parameter Mode
        }else{

            // Check Update
            if( !( m_vWindinfo0[0].WinHStart == (Vdp2Regs->WPSX0>>HShift) && m_vWindinfo0[0].WinHEnd == (Vdp2Regs->WPEX0>>HShift) ) )
            {
                m_b0WindowChg = 1;
            }

            for( v = 0; v < vdp2height; v++ )
            {

                m_vWindinfo0[v].WinHStart = Vdp2Regs->WPSX0 >> HShift;
                m_vWindinfo0[v].WinHEnd   = Vdp2Regs->WPEX0 >> HShift;
                if( v < Vdp2Regs->WPSY0 || v >= Vdp2Regs->WPEY0 )
                {
                    if( m_vWindinfo0[v].WinShowLine ) m_b0WindowChg = 1;
                    m_vWindinfo0[v].WinShowLine = 0;
                }else{
                   if( m_vWindinfo0[v].WinShowLine == 0) m_b0WindowChg = 1;
                    m_vWindinfo0[v].WinShowLine = 1;
                }
            }
            
            _Ygl->win0v[0]= Vdp2Regs->WPSX0 >> HShift;
            _Ygl->win0v[1]= Vdp2Regs->WPSY0;
            _Ygl->win0v[2]= Vdp2Regs->WPEX0 >> HShift;
            _Ygl->win0v[3]= Vdp2Regs->WPSY0;
            _Ygl->win0v[4]= Vdp2Regs->WPSX0 >> HShift;
            _Ygl->win0v[5]= Vdp2Regs->WPEY0;
            _Ygl->win0v[6]= Vdp2Regs->WPEX0 >> HShift;
            _Ygl->win0v[7]= Vdp2Regs->WPEY0;
            _Ygl->win0_vertexcnt = 4;
            /* [yabause] a window that starts past its end is empty (see window 1 below) */
            if (((Vdp2Regs->WPSX0 & 0x3FF) >> HShift) > ((Vdp2Regs->WPEX0 & 0x3FF) >> HShift) ||
                (Vdp2Regs->WPSY0 & 0x1FF) > (Vdp2Regs->WPEY0 & 0x1FF))
               _Ygl->win0_vertexcnt = 0;

        }
               
    // there is no Window BG
    }else{
       if( m_vWindinfo0_size != 0 )
       {
          m_b0WindowChg = 1;
       }

       
        if( m_vWindinfo0 != NULL )
        {
            free(m_vWindinfo0);
            m_vWindinfo0 = NULL;
        }
        m_vWindinfo0_size = 0;
        _Ygl->win0_vertexcnt = 0;

    }


    // Is there BG uses Window1?
    if( (Vdp2Regs->WCTLA & 0x8) || (Vdp2Regs->WCTLA & 0x800) || (Vdp2Regs->WCTLB & 0x8) || (Vdp2Regs->WCTLB & 0x800) ||
        (Vdp2Regs->WCTLC & 0x8) || (Vdp2Regs->WCTLC & 0x800) || (Vdp2Regs->WCTLD & 0x8) || (Vdp2Regs->WCTLD & 0x800)  )
    {

        // resize to fit resolution
        if( m_vWindinfo1_size != vdp2height )
        {
            if(m_vWindinfo1 != NULL) free(m_vWindinfo1);
            m_vWindinfo1 = (vdp2WindowInfo*)malloc(sizeof(vdp2WindowInfo)*vdp2height);

            for( i=0; i<vdp2height; i++ )
            {
               m_vWindinfo1[i].WinShowLine = 1; 
               m_vWindinfo1[i].WinHStart   = 0;
               m_vWindinfo1[i].WinHEnd     = 1024;
            }

            m_vWindinfo1_size = vdp2height;
            m_b1WindowChg = 1;
        }

        if( vdp2width>=640 ) HShift = 0; else HShift = 1;


        // LineTable mode
        if( (Vdp2Regs->LWTA1.part.U & 0x8000) )
        {
            int preHStart = -1;
            int preHEnd = -1;
           
            _Ygl->win1_vertexcnt = 0;
            // start address for Window table
            LineWinAddr = (u32)((( (Vdp2Regs->LWTA1.part.U & 0x07) << 15) | (Vdp2Regs->LWTA1.part.L >> 1) ) << 2);
            
            for( v = 0; v < vdp2height; v++ )
            {
                if( v < Vdp2Regs->WPSY1 || v > Vdp2Regs->WPEY1 )
                {
                    if( m_vWindinfo1[v].WinShowLine ) m_b1WindowChg = 1;
                    m_vWindinfo1[v].WinShowLine = 0;
                }else{
                    short HStart = T1ReadWord(Vdp2Ram, LineWinAddr + (v << 2));
                    short HEnd   = T1ReadWord(Vdp2Ram, LineWinAddr + (v << 2) + 2);
                    if( HStart < HEnd )
                    {
                        HStart >>= HShift;
                        HEnd   >>= HShift;

                        if( !( m_vWindinfo1[v].WinHStart == HStart && m_vWindinfo1[v].WinHEnd == HEnd ) )
                        {
                            m_b1WindowChg = 1;
                        }

                        m_vWindinfo1[v].WinHStart = HStart;
                        m_vWindinfo1[v].WinHEnd   = HEnd;
                        m_vWindinfo1[v].WinShowLine = 1;

                    }else{
                        if( m_vWindinfo1[v].WinShowLine ) m_b1WindowChg = 1;
                        m_vWindinfo1[v].WinShowLine = 0;
                    }

                        if( v == Vdp2Regs->WPSY1  )
                        {
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+0]= HStart;
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+1]= v;                    
                           _Ygl->win1_vertexcnt++;
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+0]= HEnd;
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+1]= v; 
                           _Ygl->win1_vertexcnt++;
                           
                        }else if( ( HStart != preHStart || HEnd != preHEnd) || v == (Vdp2Regs->WPEY1-1) )
                        {
                           if( (v-1) != _Ygl->win1v[(_Ygl->win1_vertexcnt-1)*2+1] )
                           {
                              _Ygl->win1v[_Ygl->win1_vertexcnt*2+0]= preHStart;
                              _Ygl->win1v[_Ygl->win1_vertexcnt*2+1]= v-1;                    
                              _Ygl->win1_vertexcnt++;
                              _Ygl->win1v[_Ygl->win1_vertexcnt*2+0]= preHEnd;
                              _Ygl->win1v[_Ygl->win1_vertexcnt*2+1]= v-1; 
                              _Ygl->win1_vertexcnt++;                           
                           }
                           
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+0]= HStart;
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+1]= v;                    
                           _Ygl->win1_vertexcnt++;
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+0]= HEnd;
                           _Ygl->win1v[_Ygl->win1_vertexcnt*2+1]= v; 
                           _Ygl->win1_vertexcnt++;                           
                        }
                        
                        preHStart = HStart;
                        preHEnd = HEnd;
                    
                }
            }

        // parameter mode
        }else{

            // check update
            if( !( m_vWindinfo1[0].WinHStart == (Vdp2Regs->WPSX1>>HShift) && m_vWindinfo1[0].WinHEnd == (Vdp2Regs->WPEX1>>HShift) ) )
            {
                m_b1WindowChg = 1;
            }

            for( v = 0; v < vdp2height; v++ )
            {
                m_vWindinfo1[v].WinHStart = Vdp2Regs->WPSX1 >> HShift;
                m_vWindinfo1[v].WinHEnd   = Vdp2Regs->WPEX1 >> HShift;
                if( v < Vdp2Regs->WPSY1 || v > Vdp2Regs->WPEY1 )
                {
                    if( m_vWindinfo1[v].WinShowLine ) m_b1WindowChg = 1;
                    m_vWindinfo1[v].WinShowLine = 0;
                }else{
                   if( m_vWindinfo1[v].WinShowLine == 0) m_b1WindowChg = 1;
                    m_vWindinfo1[v].WinShowLine = 1;
                }
            }
            
            _Ygl->win1v[0]= Vdp2Regs->WPSX1 >> HShift;
            _Ygl->win1v[1]= Vdp2Regs->WPSY1;
            _Ygl->win1v[2]= Vdp2Regs->WPEX1 >> HShift;
            _Ygl->win1v[3]= Vdp2Regs->WPSY1;
            _Ygl->win1v[4]= Vdp2Regs->WPSX1 >> HShift;
            _Ygl->win1v[5]= Vdp2Regs->WPEY1;
            _Ygl->win1v[6]= Vdp2Regs->WPEX1 >> HShift;
            _Ygl->win1v[7]= Vdp2Regs->WPEY1;
            _Ygl->win1_vertexcnt = 4;            
            /* [yabause] a window that starts past its end is empty (Mednafen: x >= start && x <= end never
               holds). Duke Nukem 3D hides the RBG0 sky indoors with W1 = 640,240-0,0; drawn as a quad it
               covered the whole screen and the sky showed above and below the status bar. */
            if (((Vdp2Regs->WPSX1 & 0x3FF) >> HShift) > ((Vdp2Regs->WPEX1 & 0x3FF) >> HShift) ||
                (Vdp2Regs->WPSY1 & 0x1FF) > (Vdp2Regs->WPEY1 & 0x1FF))
               _Ygl->win1_vertexcnt = 0;

        }

    // no BG uses Window1
    }else{
       
       if( m_vWindinfo1_size != 0 )
       {
          m_b1WindowChg = 1;
       }

        if( m_vWindinfo1 != NULL )
        {
             free(m_vWindinfo1);
            m_vWindinfo1 = NULL;
        }
        m_vWindinfo1_size = 0;
        _Ygl->win1_vertexcnt = 0;
    }
    
   if( m_b1WindowChg || m_b0WindowChg )
   {
       YglNeedToUpdateWindow();
       m_b0WindowChg = 0;
       m_b1WindowChg = 0;      
   }

}

// 0 .. outside,1 .. inside
static INLINE int Vdp2CheckWindow(vdp2draw_struct *info, int x, int y, int area, vdp2WindowInfo * vWindinfo )
{
   /* [yabause] tiles reach above and below the screen (y < 0, y >= height): out of the arrays
      (AddressSanitizer, crash in Windows); there the line has no window */
   const int wsize = (vWindinfo == m_vWindinfo0) ? m_vWindinfo0_size : m_vWindinfo1_size;
   if (vWindinfo == NULL || y < 0 || y >= wsize)
      return (area == 1) ? 0 : 1;
   // inside
    if( area == 1 )
    {
        if( vWindinfo[y].WinShowLine == 0  ) return 0;
        if( x > vWindinfo[y].WinHStart && x < vWindinfo[y].WinHEnd )
        {
            return 1;
        }else{
            return 0;
        }
    // outside
    }else{
        if( vWindinfo[y].WinShowLine == 0  ) return 1;
        if( x < vWindinfo[y].WinHStart ) return 1;
        if( x > vWindinfo[y].WinHEnd ) return 1;
        return 0;
    }
    return 0;
}

// 0 .. outside,1 .. inside 
static int FASTCALL Vdp2CheckWindowDot(vdp2draw_struct *info, int x, int y )
{
    if( info->bEnWin0 != 0 &&  info->bEnWin1 == 0 )
    {
		if (m_vWindinfo0==NULL) Vdp2GenerateWindowInfo();
        return Vdp2CheckWindow(info, x, y, info->WindowArea0, m_vWindinfo0 );
    }else if( info->bEnWin0 == 0 &&  info->bEnWin1 != 0 )
    {
		if (m_vWindinfo1 == NULL) Vdp2GenerateWindowInfo();
        return Vdp2CheckWindow(info, x, y, info->WindowArea1, m_vWindinfo1 );
    }else if( info->bEnWin0 != 0 &&  info->bEnWin1 != 0 )
    {
		if (m_vWindinfo0 == NULL || m_vWindinfo1 == NULL) Vdp2GenerateWindowInfo();
        if( info->LogicWin == 0 )
        {
            return (Vdp2CheckWindow(info, x, y, info->WindowArea0, m_vWindinfo0 )&
                    Vdp2CheckWindow(info, x, y, info->WindowArea1, m_vWindinfo1 ));
        }else{
            return (Vdp2CheckWindow(info, x, y, info->WindowArea0, m_vWindinfo0 )|
                    Vdp2CheckWindow(info, x, y, info->WindowArea1, m_vWindinfo1 ));
        }
    }
    return 0;
}

// 0 .. all outsize, 1~3 .. partly inside, 4.. all inside 
static int FASTCALL Vdp2CheckWindowRange(vdp2draw_struct *info, int x, int y, int w, int h )
{
    int rtn=0;
    
    if( info->bEnWin0 != 0 &&  info->bEnWin1 == 0 )
    {
        rtn += Vdp2CheckWindow(info, x, y, info->WindowArea0, m_vWindinfo0 );
        rtn += Vdp2CheckWindow(info, x+w, y, info->WindowArea0, m_vWindinfo0 );
        rtn += Vdp2CheckWindow(info, x+w, y+h, info->WindowArea0, m_vWindinfo0 );
        rtn += Vdp2CheckWindow(info, x, y+h, info->WindowArea0, m_vWindinfo0 );
        return rtn;
    }else if( info->bEnWin0 == 0 &&  info->bEnWin1 != 0 )
    {
        rtn += Vdp2CheckWindow(info, x, y, info->WindowArea1, m_vWindinfo1 );
        rtn += Vdp2CheckWindow(info, x+w, y, info->WindowArea1, m_vWindinfo1 );
        rtn += Vdp2CheckWindow(info, x+w, y+h, info->WindowArea1, m_vWindinfo1 );
        rtn += Vdp2CheckWindow(info, x, y+h, info->WindowArea1, m_vWindinfo1 );
        return rtn;       
    }else if( info->bEnWin0 != 0 &&  info->bEnWin1 != 0 )
    {
        if( info->LogicWin == 0 )
        {
            rtn += (Vdp2CheckWindow(info, x, y, info->WindowArea0, m_vWindinfo0 ) & 
                    Vdp2CheckWindow(info, x, y, info->WindowArea1, m_vWindinfo1 ) );
            rtn += (Vdp2CheckWindow(info, x+w, y, info->WindowArea0, m_vWindinfo0 )& 
                    Vdp2CheckWindow(info, x+w, y, info->WindowArea1, m_vWindinfo1 ) );
            rtn += (Vdp2CheckWindow(info, x+w, y+h, info->WindowArea0, m_vWindinfo0 )& 
                    Vdp2CheckWindow(info, x+w, y+h, info->WindowArea1, m_vWindinfo1 ) );
            rtn += (Vdp2CheckWindow(info, x, y+h, info->WindowArea0, m_vWindinfo0 ) & 
                    Vdp2CheckWindow(info, x, y+h, info->WindowArea1, m_vWindinfo1 ) );
            return rtn;
        }else{
            rtn += (Vdp2CheckWindow(info, x, y, info->WindowArea0, m_vWindinfo0 ) | 
                    Vdp2CheckWindow(info, x, y, info->WindowArea1, m_vWindinfo1 ) );
            rtn += (Vdp2CheckWindow(info, x+w, y, info->WindowArea0, m_vWindinfo0 ) | 
                    Vdp2CheckWindow(info, x+w, y, info->WindowArea1, m_vWindinfo1 ) );
            rtn += (Vdp2CheckWindow(info, x+w, y+h, info->WindowArea0, m_vWindinfo0 ) | 
                    Vdp2CheckWindow(info, x+w, y+h, info->WindowArea1, m_vWindinfo1 ) );
            rtn += (Vdp2CheckWindow(info, x, y+h, info->WindowArea0, m_vWindinfo0 ) | 
                    Vdp2CheckWindow(info, x, y+h, info->WindowArea1, m_vWindinfo1 ) );
            return rtn;       
        }  
    }
    return 0;
}

void Vdp2GenLineinfo( vdp2draw_struct *info )
{
   int bound = 0;
   int i;
   u16 val1,val2;
   int index = 0;
   int lineindex = 0;
   if( info->lineinc == 0 || info->islinescroll == 0 ) return;
   
   if( VDPLINE_SY(info->islinescroll)) bound += 0x04;
   if( VDPLINE_SX(info->islinescroll)) bound += 0x04;
   if( VDPLINE_SZ(info->islinescroll)) bound += 0x04;   
   
   for( i = 0; i < vdp2height; i += info->lineinc )
   {
      index = 0;
      if( VDPLINE_SX(info->islinescroll))
      {
		  info->lineinfo[lineindex].LineScrollValH = T1ReadWord(Vdp2Ram, info->linescrolltbl + (i / info->lineinc)*bound);
		  if ((info->lineinfo[lineindex].LineScrollValH & 0x400)) info->lineinfo[lineindex].LineScrollValH |= 0xF800; else info->lineinfo[lineindex].LineScrollValH &= 0x07FF;
         index += 4;
      }else{
		  info->lineinfo[lineindex].LineScrollValH = 0;
      }

      if( VDPLINE_SY(info->islinescroll))
      {
		  info->lineinfo[lineindex].LineScrollValV = T1ReadWord(Vdp2Ram, info->linescrolltbl + (i / info->lineinc)*bound + index);
		  if ((info->lineinfo[lineindex].LineScrollValV & 0x400)) info->lineinfo[lineindex].LineScrollValV |= 0xF800; else info->lineinfo[lineindex].LineScrollValV &= 0x07FF;
         index += 4;
      }else{
		  info->lineinfo[lineindex].LineScrollValV = 0;
      }

      if( VDPLINE_SZ(info->islinescroll))
      {
         val1=T1ReadWord(Vdp2Ram, info->linescrolltbl+(i/info->lineinc)*bound+index);
         val2=T1ReadWord(Vdp2Ram, info->linescrolltbl+(i/info->lineinc)*bound+index+2);
         //info->lineinfo[i].CoordinateIncH = (float)( (int)((val1) & 0x07) + (float)( (val2) >> 8) / 255.0f );
		 info->lineinfo[lineindex].CoordinateIncH = (((int)((val1)& 0x07) << 8) | (int)((val2) >> 8));
		 if (info->lineinfo[lineindex].CoordinateIncH == 0){
			 info->lineinfo[lineindex].CoordinateIncH = 0x0100;
		 }
         index += 4;
      }else{
		  info->lineinfo[lineindex].CoordinateIncH = 0x0100;
      }

	  lineindex++;
   }
}

static void FASTCALL Vdp2DrawCell(vdp2draw_struct *info, YglTexture *texture)
{
   u32 color;
   int i, j;

   switch(info->colornumber)
   {
      case 0: // 4 BPP
         for(i = 0;i < info->cellh;i++)
         {
            for(j = 0;j < info->cellw;j+=4)
            {
               u16 dot = T1ReadWord(Vdp2Ram, info->charaddr & 0x7FFFF);

               info->charaddr += 2;
               if (!(dot & 0xF000) && info->transparencyenable) color = 0x00000000;
               else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info,info->coloroffset + ((info->paladdr << 4) | ((dot & 0xF000) >> 12)), info->alpha);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
               if (!(dot & 0xF00) && info->transparencyenable) color = 0x00000000;
               else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info,info->coloroffset + ((info->paladdr << 4) | ((dot & 0xF00) >> 8)), info->alpha);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
               if (!(dot & 0xF0) && info->transparencyenable) color = 0x00000000;
               else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info,info->coloroffset + ((info->paladdr << 4) | ((dot & 0xF0) >> 4)), info->alpha);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
               if (!(dot & 0xF) && info->transparencyenable) color = 0x00000000;
               else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info,info->coloroffset + ((info->paladdr << 4) | (dot & 0xF)), info->alpha);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
            }
            texture->textdata += texture->w;
         }
         break;
      case 1: // 8 BPP
         for(i = 0;i < info->cellh;i++)
         {
            for(j = 0;j < info->cellw;j+=2)
            {
               u16 dot = T1ReadWord(Vdp2Ram, info->charaddr & 0x7FFFF);

               info->charaddr += 2;
               if (!(dot & 0xFF00) && info->transparencyenable) color = 0x00000000;
               else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info,info->coloroffset + ((info->paladdr << 4) | ((dot & 0xFF00) >> 8)), info->alpha);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
               if (!(dot & 0xFF) && info->transparencyenable) color = 0x00000000;
               else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info,info->coloroffset + ((info->paladdr << 4) | (dot & 0xFF)), info->alpha);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
            }
            texture->textdata += texture->w;
         }
         break;
    case 2: // 16 BPP(palette)
      for(i = 0;i < info->cellh;i++)
      {
        for(j = 0;j < info->cellw;j++)
        {
          u16 dot = T1ReadWord(Vdp2Ram, info->charaddr & 0x7FFFF);
          if ((dot == 0) && info->transparencyenable) color = 0x00000000;
          else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info,info->coloroffset + dot, info->alpha);
          info->charaddr += 2;
          *texture->textdata++ = info->PostPixelFetchCalc(info, color);
    }
        texture->textdata += texture->w;
      }
      break;
    case 3: // 16 BPP(RGB)
	  if (info->isbitmap && info->islinescroll) // Nights Movie
      {
         for(i = 0;i < info->cellh;i++)
         {
            int sh,sv;
            u32 baseaddr;
            vdp2Lineinfo * line;
            baseaddr = (u32)info->charaddr;
            line = &(info->lineinfo[i*info->lineinc]);
            
            if( VDPLINE_SX(info->islinescroll) )
               sh = line->LineScrollValH+info->sh;
            else
               sh = info->sh;
            
            if( VDPLINE_SY(info->islinescroll) )
               sv = line->LineScrollValV;
            else
               sv = i+info->sv;

            sh &= (info->cellw-1);
            sv &= (info->cellh-1);
            if( line->LineScrollValH < sh ) sv-=1; 

            baseaddr += ((sh+ sv * info->cellw)<<1);
           
            for(j = 0;j < info->cellw;j++)
            {
               u16 dot;
               u32 addr;
               if( Vdp2CheckWindowDot(info,j,i)==0 ){ *texture->textdata++=0; continue; }
               addr = baseaddr + (j<<1);
               dot = T1ReadWord(Vdp2Ram, addr & 0x7FFFF);
               if (!(dot & 0x8000) && info->transparencyenable) color = 0x00000000;
               else color = SAT2YAB1(info->alpha, dot);   /* [yabause] colour calculation ratio of the layer (was 0xFF: RGB dots never mixed) */
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
            }
            texture->textdata += texture->w;
         }
         
      }else{
         for(i = 0;i < info->cellh;i++)
         {
         for(j = 0;j < info->cellw;j++)
         {
            u16 dot = T1ReadWord(Vdp2Ram, info->charaddr & 0x7FFFF);
            info->charaddr += 2;
            if (!(dot & 0x8000) && info->transparencyenable) color = 0x00000000;
            else color = SAT2YAB1(info->alpha, dot);   /* [yabause] as above */
            *texture->textdata++ = info->PostPixelFetchCalc(info, color);
         }
         texture->textdata += texture->w;
         }
      }
      break;
    case 4: // 32 BPP
	  if (info->isbitmap && info->islinescroll) // Nights Movie
      {
         for(i = 0;i < info->cellh;i++)
         {
            int sh,sv;
            u32 baseaddr;
            vdp2Lineinfo * line;
         	baseaddr = (u32)info->charaddr;
            line = &(info->lineinfo[i*info->lineinc]);
            
			   if( VDPLINE_SX(info->islinescroll) )
				   sh = line->LineScrollValH+info->sh;
			   else
				   sh = info->sh;
			
			   if( VDPLINE_SY(info->islinescroll) )
				   sv = line->LineScrollValV;
			   else
               sv = i+info->sv;

            sh &= (info->cellw-1);
            sv &= (info->cellh-1);
            if( line->LineScrollValH < sh ) sv-=1; 

            baseaddr += ((sh+ sv * info->cellw)<<2);
            
            for(j = 0;j < info->cellw;j++)
            {
               u16 dot1, dot2;
               u32 addr;
   			   if( Vdp2CheckWindowDot(info,j,i)==0 ){ *texture->textdata++=0; continue; }
	   		   addr = baseaddr + (j<<2);
               dot1 = T1ReadWord(Vdp2Ram, addr & 0x7FFFF);
               dot2 = T1ReadWord(Vdp2Ram, (addr+2) & 0x7FFFF);
               if (!(dot1 & 0x8000) && info->transparencyenable) color = 0x00000000;
               else color = SAT2YAB2(info->alpha, dot1, dot2);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
            }
            texture->textdata += texture->w;
         }
      }else{
         for(i = 0;i < info->cellh;i++)
         {
            for(j = 0;j < info->cellw;j++)
            {
               u16 dot1, dot2;
               dot1 = T1ReadWord(Vdp2Ram, info->charaddr & 0x7FFFF);
               info->charaddr += 2;
               dot2 = T1ReadWord(Vdp2Ram, info->charaddr & 0x7FFFF);
               info->charaddr += 2;
               if (!(dot1 & 0x8000) && info->transparencyenable) color = 0x00000000;
               else color = SAT2YAB2(info->alpha, dot1, dot2);
               *texture->textdata++ = info->PostPixelFetchCalc(info, color);
            }
            texture->textdata += texture->w;
         }
      }
      break;
  }
}

/* [yabause] One dot of a bitmap screen, as Vdp2DrawCell converts it (column c, row r of the bitmap), read from ram
   (Vdp2Ram with mask 0x7FFFF, or the rows of Vdp2RasterRender). */
static INLINE u32 Vdp2BitmapDot(vdp2draw_struct *info, u8 *ram, u32 mask, u32 base, int c, int r)
{
   const u32 n = (u32)r * (u32)info->cellw + (u32)c;   /* dot number in the bitmap */
   u32 color;
   switch (info->colornumber)
   {
   case 0: /* 4 BPP */
   {
      const u16 dot = T1ReadWord(ram, (base + ((n >> 2) << 1)) & mask);
      const u32 v = (dot >> (12 - ((n & 3) << 2))) & 0xF;
      if (!v && info->transparencyenable) color = 0x00000000;
      else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info, info->coloroffset + ((info->paladdr << 4) | v), info->alpha);
      break;
   }
   case 1: /* 8 BPP */
   {
      const u16 dot = T1ReadWord(ram, (base + (n & ~1u)) & mask);
      const u32 v = (n & 1) ? (dot & 0xFF) : (dot >> 8);
      if (!v && info->transparencyenable) color = 0x00000000;
      else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info, info->coloroffset + ((info->paladdr << 4) | v), info->alpha);
      break;
   }
   case 2: /* 16 BPP (palette) */
   {
      const u16 dot = T1ReadWord(ram, (base + (n << 1)) & mask);
      if ((dot == 0) && info->transparencyenable) color = 0x00000000;
      else color = YGLM_CRGC(info->Vdp2ColorRamGetColor, info, info->coloroffset + dot, info->alpha);
      break;
   }
   case 3: /* 16 BPP (RGB) */
   {
      const u16 dot = T1ReadWord(ram, (base + (n << 1)) & mask);
      if (!(dot & 0x8000) && info->transparencyenable) color = 0x00000000;
      else color = SAT2YAB1(info->alpha, dot);   /* [yabause] ratio of the layer, as 32 BPP */
      break;
   }
   default: /* 32 BPP */
   {
      const u16 dot1 = T1ReadWord(ram, (base + (n << 2)) & mask);
      const u16 dot2 = T1ReadWord(ram, (base + (n << 2) + 2) & mask);
      if (!(dot1 & 0x8000) && info->transparencyenable) color = 0x00000000;
      else color = SAT2YAB2(info->alpha, dot1, dot2);
      break;
   }
   }
   return info->PostPixelFetchCalc(info, color);
}

/* [yabause] A bitmap screen without zoom or line scroll is drawn as copies of the whole bitmap (up to 1024x512)
   placed at the scroll position, but only the dots the screen shows are ever sampled. Converting just those
   (plus one dot around, wrapping like the copies) gives the same picture: Duke Nukem 3D draws its 3D view in a
   1024x512 bitmap of NBG0, and converting all of it took about 11 ms per frame on the Xbox 360 for a 320x224
   view. Returns 0 when the whole bitmap has to be converted (Vdp2DrawCell). */
static int Vdp2DrawBitmapVisible(vdp2draw_struct *info, YglTexture *texture)
{
   const u32 base = (u32)info->charaddr;
   const int pitch = info->cellw + texture->w;
   int vw = vdp2width + 2, vh = vdp2height + 2;   /* one dot around the screen */
   int x0, y0, i, j;
   if (info->islinescroll || info->coordincx < 1.0f || info->coordincy < 1.0f || info->colornumber > 4 ||
       info->cellw <= 0 || info->cellh <= 0)
      return 0;
   if (info->coordincx != 1.0f || info->coordincy != 1.0f)
   {
      /* [yabause] Enlarged (coordincx/y screen dots per bitmap dot). The bitmap loops of Vdp2DrawNBG0/1 place
         the next copy at (int)(x + cellw * coordincx) * coordincx: while that is past the screen in both
         directions only the first copy shows, and the screen samples the dots from -x, -y on, vdp2width /
         coordincx of them across (plus one around). Otherwise the whole bitmap is converted. Burning Rangers
         shows the fire of its rooms through a 512x256 RGB bitmap of NBG1 at zoom 2: 176x112 of its dots are
         seen, and all 131072 were converted every frame (a quarter of the Duke Nukem 3D case above). */
      const int nx = (int)(info->x + info->cellw * info->coordincx);
      const int ny = (int)(info->y + info->cellh * info->coordincy);
      if ((float)nx * info->coordincx < (float)vdp2width || (float)ny * info->coordincy < (float)vdp2height)
         return 0;
      vw = (int)((float)vdp2width / info->coordincx) + 3;
      vh = (int)((float)vdp2height / info->coordincy) + 3;
   }
   if (vw >= info->cellw && vh >= info->cellh)
      return 0;
   /* the copies start at info->x, info->y (0 or negative): screen dot X shows bitmap column (X - info->x) */
   x0 = ((-info->x - 1) % info->cellw + info->cellw) % info->cellw;
   y0 = ((-info->y - 1) % info->cellh + info->cellh) % info->cellh;
   for (i = 0; i < vh && i < info->cellh; i++)
   {
      int r = y0 + i, c = x0;
      u32 *row;
      if (r >= info->cellh) r -= info->cellh;   /* y0 < cellh and i < cellh: one wrap at most */
      row = texture->textdata + r * pitch;
      for (j = 0; j < vw && j < info->cellw; j++)
      {
         row[c] = Vdp2BitmapDot(info, Vdp2Ram, 0x7FFFF, base, c, r);
         if (++c == info->cellw) c = 0;
      }
   }
   return 1;
}

/* [yabause] Bitmap screen refilled while the beam runs (Vdp2RasterLine in vdp2.cpp, True Pinball): the rows each display
   line showed, if the capture of layer k (0 = NBG0, 1 = NBG1) belongs to the bitmap drawn now. Not with vertical zoom
   or line scroll (not captured either). */
static const Vdp2RasterBitmap *Vdp2BitmapRaster(const vdp2draw_struct *info, int k)
{
   const Vdp2RasterBitmap *rb = &Vdp2RasterRender[k];
   const u32 bits = (info->colornumber == 0) ? 4 : (info->colornumber == 1) ? 8 : (info->colornumber <= 3) ? 16 : 32;
   if (!rb->on || rb->rows == NULL || info->islinescroll || info->coordincy != 1.0f || rb->lines != vdp2height ||
       rb->key != VDP2RASTER_KEY(info->charaddr, info->colornumber, info->cellw, info->cellh) ||
       rb->pitch != (u32)info->cellw * bits / 8)
      return NULL;
   return rb;
}

/* [yabause] Texture of such a layer: row D of the texture is display line D (the caller draws it from y = 0 with
   cellh = rb->lines). Across, only the dots the screen shows are converted, as in Vdp2DrawBitmapVisible. */
static void Vdp2DrawBitmapRaster(vdp2draw_struct *info, YglTexture *texture, const Vdp2RasterBitmap *rb)
{
   const int pitch = info->cellw + texture->w;
   int vw = vdp2width + 2, x0, i, j;
   if (info->coordincx != 1.0f || vw >= info->cellw)
   {
      vw = info->cellw;
      x0 = 0;
   }
   else
      x0 = ((-info->x - 1) % info->cellw + info->cellw) % info->cellw;
   for (i = 0; i < rb->lines; i++)
   {
      u8 *src = rb->rows + (size_t)i * rb->pitch;
      u32 *row = texture->textdata + i * pitch;
      int c = x0;
      for (j = 0; j < vw; j++)
      {
         row[c] = Vdp2BitmapDot(info, src, 0xFFFFFFFF, 0, c, 0);
         if (++c == info->cellw) c = 0;
      }
   }
}

static void Vdp2DrawPatternPos(vdp2draw_struct *info, YglTexture *texture, int x, int y, int cx, int cy  )
{
	u32 cacheaddr = ((u32)(info->alpha >> 3) << 27) | (info->paladdr << 20) | info->charaddr | info->transparencyenable;
	YglCache c;
	YglSprite tile;
	int winmode = 0;
	tile.dst = 0;
	tile.uclipmode = 0;
	tile.blendmode = info->blendmode;
	tile.linescreen = info->linescreen;

	tile.w = tile.h = info->patternpixelwh;
	tile.flip = info->flipfunction;

	if (info->specialprimode == 1)
		tile.priority = (info->priority & 0xFFFFFFFE) | info->specialfunction;
	else
		tile.priority = info->priority;

	tile.vertices[0] = x;
	tile.vertices[1] = y;
	tile.vertices[2] = (x + tile.w);
	tile.vertices[3] = y;
	tile.vertices[4] = (x + tile.w);
	tile.vertices[5] = (y + (float)info->lineinc);
	tile.vertices[6] = x;
	tile.vertices[7] = (y + (float)info->lineinc);

	// Screen culling
	//if (tile.vertices[0] >= vdp2width || tile.vertices[1] >= vdp2height || tile.vertices[2] < 0 || tile.vertices[5] < 0)
	//{
	//	return;
	//}

	if ((info->bEnWin0 != 0 || info->bEnWin1 != 0) && info->coordincx == 1.0f)
	{                                                 // coordinate inc is not supported yet.
		winmode = Vdp2CheckWindowRange(info, x-cx, y-cy, tile.w, info->lineinc);
		if (winmode == 0) // all outside, no need to draw 
		{
			return;
		}
	}

	tile.cor = info->cor;
	tile.cog = info->cog;
	tile.cob = info->cob;


	if (1 == YglIsCached(cacheaddr, &c))
	{
		YglCachedQuadOffset(&tile, &c, cx, cy, info->coordincx, info->coordincy);
		return;
	}

	YglQuadOffset(&tile, texture, &c, cx, cy, info->coordincx, info->coordincy);
	YglCacheAdd(cacheaddr, &c);

	switch (info->patternwh)
	{
	case 1:
		Vdp2DrawCell(info, texture);
		break;
	case 2:
		texture->w += 8;
		Vdp2DrawCell(info, texture);
		texture->textdata -= (texture->w + 8) * 8 - 8;
		Vdp2DrawCell(info, texture);
		texture->textdata -= 8;
		Vdp2DrawCell(info, texture);
		texture->textdata -= (texture->w + 8) * 8 - 8;
		Vdp2DrawCell(info, texture);
		break;
	}
}


static void Vdp2DrawPattern(vdp2draw_struct *info, YglTexture *texture)
{
	u32 cacheaddr = ((u32)(info->alpha >> 3) << 27) | (info->paladdr << 20) | info->charaddr | info->transparencyenable;
   YglCache c;
   YglSprite tile;
   int winmode=0;
   tile.dst = 0;
   tile.uclipmode = 0;
   tile.blendmode = info->blendmode;
    tile.linescreen = info->linescreen;
  tile.w = tile.h = info->patternpixelwh;
  tile.flip = info->flipfunction;

   if (info->islinescroll){
	   tile.h = info->lineinc;
   }


   if (info->specialprimode == 1)
      tile.priority = (info->priority & 0xFFFFFFFE) | info->specialfunction;
   else
      tile.priority = info->priority;
   
 
   tile.vertices[0] = info->x * info->coordincx;
   tile.vertices[1] = info->y * info->coordincy;
   tile.vertices[2] = (info->x + tile.w) * info->coordincx;
   tile.vertices[3] = info->y * info->coordincy;
   tile.vertices[4] = (info->x + tile.w) * info->coordincx;
   tile.vertices[5] = (info->y + tile.h) * info->coordincy;
   tile.vertices[6] = info->x * info->coordincx;
   tile.vertices[7] = (info->y + tile.h) * info->coordincy;
   
   
   // Screen culling
   if( tile.vertices[0] >= vdp2width || tile.vertices[1] >= vdp2height || tile.vertices[2] < 0 || tile.vertices[5] < 0 )
   {   
      info->x += tile.w;
      info->y += tile.h;      
      return;
   }

   if( (info->bEnWin0 != 0 || info->bEnWin1 != 0) && info->coordincy == 1.0f )
   {                                                 // coordinate inc is not supported yet.
      winmode=Vdp2CheckWindowRange( info,info->x,info->y,tile.w,tile.h);
      if( winmode == 0 ) // all outside, no need to draw 
      {
         info->x += tile.w;
         info->y += tile.h;
         return;
      }
   }

   tile.cor = info->cor;
   tile.cog = info->cog;
   tile.cob = info->cob;

   if (1 == YglIsCached(cacheaddr,&c) )
   {
      YglCachedQuad(&tile, &c);
      info->x += tile.w;
      info->y += tile.h;
      return;
   }

   YglQuad(&tile, texture, &c);
   YglCacheAdd(cacheaddr, &c);

   switch(info->patternwh)
   {
      case 1:
         Vdp2DrawCell(info, texture);
         break;
      case 2:
         texture->w += 8;
         Vdp2DrawCell(info, texture);
         texture->textdata -= (texture->w + 8) * 8 - 8;
         Vdp2DrawCell(info, texture);
         texture->textdata -= 8;
         Vdp2DrawCell(info, texture);
         texture->textdata -= (texture->w + 8) * 8 - 8;
         Vdp2DrawCell(info, texture);
         break;
   }
   info->x += tile.w;
   info->y += tile.h;
}

//////////////////////////////////////////////////////////////////////////////

static void Vdp2PatternAddr(vdp2draw_struct *info)
{
   switch(info->patterndatasize)
   {
      case 1:
      {
         u16 tmp = T1ReadWord(Vdp2Ram, info->addr);

         info->addr += 2;
         info->specialfunction = (info->supplementdata >> 9) & 0x1;
         info->specialcolorfunction = (info->supplementdata >> 8) & 0x1;

         switch(info->colornumber)
         {
            case 0: // in 16 colors
               info->paladdr = ((tmp & 0xF000) >> 12) | ((info->supplementdata & 0xE0) >> 1);
               break;
            default: // not in 16 colors
               info->paladdr = (tmp & 0x7000) >> 8;
               break;
         }

         switch(info->auxmode)
         {
            case 0:
               info->flipfunction = (tmp & 0xC00) >> 10;

               switch(info->patternwh)
               {
                  case 1:
                     info->charaddr = (tmp & 0x3FF) | ((info->supplementdata & 0x1F) << 10);
                     break;
                  case 2:
                     info->charaddr = ((tmp & 0x3FF) << 2) | (info->supplementdata & 0x3) | ((info->supplementdata & 0x1C) << 10);
                     break;
               }
               break;
            case 1:
               info->flipfunction = 0;

               switch(info->patternwh)
               {
                  case 1:
                     info->charaddr = (tmp & 0xFFF) | ((info->supplementdata & 0x1C) << 10);
                     break;
                  case 2:
                     info->charaddr = ((tmp & 0xFFF) << 2) | (info->supplementdata & 0x3) | ((info->supplementdata & 0x10) << 10);
                     break;
               }
               break;
         }

         break;
      }
      case 2: {
         u16 tmp1 = T1ReadWord(Vdp2Ram, info->addr);
         u16 tmp2 = T1ReadWord(Vdp2Ram, info->addr+2);
         info->addr += 4;
         info->charaddr = tmp2 & 0x7FFF;
         info->flipfunction = (tmp1 & 0xC000) >> 14;
         switch(info->colornumber) {
            case 0:
               info->paladdr = (tmp1 & 0x7F);
               break;
            default:
               info->paladdr = (tmp1 & 0x70);
               break;
         }
         info->specialfunction = (tmp1 & 0x2000) >> 13;
         info->specialcolorfunction = (tmp1 & 0x1000) >> 12;
         break;
      }
   }

   if (!(Vdp2Regs->VRSIZE & 0x8000))
      info->charaddr &= 0x3FFF;

   info->charaddr *= 0x20; // thanks Runik
}


static void Vdp2PatternAddrPos(vdp2draw_struct *info, int planex, int x, int planey, int y )
{
	u32 addr = info->addr +
		(info->pagewh*info->pagewh*info->planew*planey +
		info->pagewh*info->pagewh*planex +
		info->pagewh*y +
		x)*info->patterndatasize*2;

	switch (info->patterndatasize)
	{
	case 1:
	{
		u16 tmp = T1ReadWord(Vdp2Ram, addr);

		info->specialfunction = (info->supplementdata >> 9) & 0x1;
		info->specialcolorfunction = (info->supplementdata >> 8) & 0x1;

		switch (info->colornumber)
		{
		case 0: // in 16 colors
			info->paladdr = ((tmp & 0xF000) >> 12) | ((info->supplementdata & 0xE0) >> 1);
			break;
		default: // not in 16 colors
			info->paladdr = (tmp & 0x7000) >> 8;
			break;
		}

		switch (info->auxmode)
		{
		case 0:
			info->flipfunction = (tmp & 0xC00) >> 10;

			switch (info->patternwh)
			{
			case 1:
				info->charaddr = (tmp & 0x3FF) | ((info->supplementdata & 0x1F) << 10);
				break;
			case 2:
				info->charaddr = ((tmp & 0x3FF) << 2) | (info->supplementdata & 0x3) | ((info->supplementdata & 0x1C) << 10);
				break;
			}
			break;
		case 1:
			info->flipfunction = 0;

			switch (info->patternwh)
			{
			case 1:
				info->charaddr = (tmp & 0xFFF) | ((info->supplementdata & 0x1C) << 10);
				break;
			case 2:
				info->charaddr = ((tmp & 0xFFF) << 2) | (info->supplementdata & 0x3) | ((info->supplementdata & 0x10) << 10);
				break;
			}
			break;
		}

		break;
	}
	case 2: {
		u16 tmp1 = T1ReadWord(Vdp2Ram, addr);
		u16 tmp2 = T1ReadWord(Vdp2Ram, addr+2);
		info->charaddr = tmp2 & 0x7FFF;
		info->flipfunction = (tmp1 & 0xC000) >> 14;
		switch (info->colornumber) {
		case 0:
			info->paladdr = (tmp1 & 0x7F);
			break;
		default:
			info->paladdr = (tmp1 & 0x70);
			break;
		}
		info->specialfunction = (tmp1 & 0x2000) >> 13;
		info->specialcolorfunction = (tmp1 & 0x1000) >> 12;
		break;
	}
	}

	if (!(Vdp2Regs->VRSIZE & 0x8000))
		info->charaddr &= 0x3FFF;

	info->charaddr *= 0x20; // thanks Runik
}


static void Vdp2DrawPage(vdp2draw_struct *info, YglTexture *texture)
{
   int X, Y;
   int i, j;

   X = info->x;
   for(i = 0;i < info->pagewh;i++)
   {
      Y = info->y;
      info->x = X;
      for(j = 0;j < info->pagewh;j++)
      {
         info->y = Y;
         if ((info->x >= -info->patternpixelwh) &&
             (info->y >= -info->patternpixelwh) &&
             (info->x <= info->draww) &&
             (info->y <= info->drawh))
         {
            Vdp2PatternAddr(info);
            Vdp2DrawPattern(info, texture);
         }
         else
         {
            info->addr += info->patterndatasize * 2;
            info->x += info->patternpixelwh;
            info->y += info->patternpixelwh;
         }
      }
   }
}

//////////////////////////////////////////////////////////////////////////////


static void Vdp2DrawPlane(vdp2draw_struct *info, YglTexture *texture)
{
   int X, Y;
   int i, j;

   X = info->x;
   for(i = 0;i < info->planeh;i++)
   {
      Y = info->y;
      info->x = X;
      for(j = 0;j < info->planew;j++)
      {
		 info->y = Y;
         Vdp2DrawPage(info, texture);
      }
   }
}

//////////////////////////////////////////////////////////////////////////////

static void Vdp2DrawMapPerLine(vdp2draw_struct *info, YglTexture *texture){

	int lineindex = 0;

	int sx; //, sy;
	int mapx, mapy;
	int planex, planey;
	int pagex, pagey;
	int charx, chary;
    int dot_on_planey;
    int dot_on_pagey;
    int dot_on_planex;
    int dot_on_pagex;
    int h,v;
    const int planeh_shift = 9 + (info->planeh-1);
    const int planew_shift = 9 + (info->planew-1);
    const int plane_shift = 9;
    const int plane_mask = 0x1FF;
    const int page_shift = 9 - 7 + (64/info->pagewh);
    const int page_mask = 0x0f >> ((info->pagewh/32)-1);

	info->patternpixelwh = 8*info->patternwh;
	info->draww = (int)((float)vdp2width / info->coordincx);
	info->drawh = (int)((float)vdp2height / info->coordincy);




	for (v = 0; v < info->drawh; v += info->lineinc){  // ToDo: info->coordincy
		int targetv = 0;
		Vdp2 * regs;
		sx = info->x + info->lineinfo[lineindex].LineScrollValH;
		if (VDPLINE_SY(info->islinescroll)) {
			targetv = info->y + info->lineinfo[lineindex].LineScrollValV;
		}else{
			targetv = info->y + v;
		}

		if (info->isverticalscroll)	{
			// this is *wrong*, vertical scroll use a different value per cell
			// info->verticalscrolltbl should be incremented by info->verticalscrollinc
			// each time there's a cell change and reseted at the end of the line...
			// or something like that :)
			targetv += T1ReadLong(Vdp2Ram, info->verticalscrolltbl) >> 16;
		}

		info->coordincx = info->lineinfo[lineindex].CoordinateIncH / 256.0f;
		info->coordincx = 1.0f / info->coordincx;
		if (info->coordincx < info->maxzoom) info->coordincx = info->maxzoom;
		info->draww = (int)((float)vdp2width / info->coordincx);

		regs = Vdp2RestoreRegs(v, Vdp2Lines);
		if (regs) ReadVdp2ColorOffset(regs, info, info->linecheck_mask);

		// determine which chara shoud be used.
		//mapy   = (v+sy) / (512 * info->planeh);
		mapy = (targetv) >> planeh_shift;
		//int dot_on_planey = (v + sy) - mapy*(512 * info->planeh);
		dot_on_planey = (targetv)-(mapy << planeh_shift);
		mapy = mapy & 0x01;
		//planey = dot_on_planey / 512;
		planey = dot_on_planey >> plane_shift;
		//int dot_on_pagey = dot_on_planey - planey * 512;
        dot_on_pagey = dot_on_planey & plane_mask;
		planey = planey & (info->planeh - 1);
		//pagey = dot_on_pagey / (512 / info->pagewh);
		pagey = dot_on_pagey >> page_shift;
		//chary = dot_on_pagey - pagey*(512 / info->pagewh);
		chary = dot_on_pagey & page_mask;
		if (pagey < 0) pagey = info->pagewh - 1 + pagey;

		for (h = -info->patternpixelwh; h < info->draww + info->patternpixelwh; h += info->patternpixelwh){

			//mapx = (h + sx) / (512 * info->planew);
			mapx = (h + sx) >> planew_shift;
			//int dot_on_planex = (h + sx) - mapx*(512 * info->planew);
            dot_on_planex = (h + sx) - (mapx << planew_shift);
			mapx = mapx & 0x01;
			//planex = dot_on_planex / 512;
			planex = dot_on_planex >> plane_shift;
			//int dot_on_pagex = dot_on_planex - planex * 512;
            dot_on_pagex = dot_on_planex & plane_mask;
			planex = planex & (info->planew - 1);
			//pagex = dot_on_pagex / (512 / info->pagewh);
			pagex = dot_on_pagex >> page_shift;
			//charx = dot_on_pagex - pagex*(512 / info->pagewh);
			charx = dot_on_pagex & page_mask;
			if (pagex < 0) pagex = info->pagewh - 1 + pagex;

			info->PlaneAddr(info, info->mapwh * mapy + mapx, Vdp2Regs);
			Vdp2PatternAddrPos(info, planex,pagex, planey,pagey);
			Vdp2DrawPatternPos(info, texture, h, v, charx, chary);

		}

		lineindex++;
	}

}

static void Vdp2DrawMapTest(vdp2draw_struct *info, YglTexture *texture){

	int lineindex = 0;

	int sx; //, sy;
	int mapx, mapy;
	int planex, planey;
	int pagex, pagey;
	int charx, chary;
	int dot_on_planey;
	int dot_on_pagey;
	int dot_on_planex;
	int dot_on_pagex;
	int h, v;
	const int planeh_shift = 9 + (info->planeh - 1);
	const int planew_shift = 9 + (info->planew - 1);
	const int plane_shift = 9;
	const int plane_mask = 0x1FF;
	const int page_shift = 9 - 7 + (64 / info->pagewh);
	const int page_mask = 0x0f >> ((info->pagewh / 32) - 1);

	info->patternpixelwh = 8 * info->patternwh;
	info->draww = (int)((float)vdp2width / info->coordincx);
	info->drawh = (int)((float)vdp2height / info->coordincy);
	info->lineinc = info->patternpixelwh;

	//info->coordincx = 1.0f;

	for (v = -info->patternpixelwh; v < info->drawh + info->patternpixelwh; v += info->patternpixelwh){
		int targetv = 0;
		sx = info->x;
		targetv = info->y + v;

		if (info->isverticalscroll)	{
			// this is *wrong*, vertical scroll use a different value per cell
			// info->verticalscrolltbl should be incremented by info->verticalscrollinc
			// each time there's a cell change and reseted at the end of the line...
			// or something like that :)
			targetv += T1ReadLong(Vdp2Ram, info->verticalscrolltbl) >> 16;
		}

		// determine which chara shoud be used.
		//mapy   = (v+sy) / (512 * info->planeh);
		mapy = (targetv) >> planeh_shift;
		//int dot_on_planey = (v + sy) - mapy*(512 * info->planeh);
		dot_on_planey = (targetv)-(mapy << planeh_shift);
		mapy = mapy & 0x01;
		//planey = dot_on_planey / 512;
		planey = dot_on_planey >> plane_shift;
		//int dot_on_pagey = dot_on_planey - planey * 512;
		dot_on_pagey = dot_on_planey & plane_mask;
		planey = planey & (info->planeh - 1);
		//pagey = dot_on_pagey / (512 / info->pagewh);
		pagey = dot_on_pagey >> page_shift;
		//chary = dot_on_pagey - pagey*(512 / info->pagewh);
		chary = dot_on_pagey & page_mask;
		if (pagey < 0) pagey = info->pagewh - 1 + pagey;

		for (h = -info->patternpixelwh; h < info->draww + info->patternpixelwh; h += info->patternpixelwh){

			//mapx = (h + sx) / (512 * info->planew);
			mapx = (h + sx) >> planew_shift;
			//int dot_on_planex = (h + sx) - mapx*(512 * info->planew);
			dot_on_planex = (h + sx) - (mapx << planew_shift);
			mapx = mapx & 0x01;
			//planex = dot_on_planex / 512;
			planex = dot_on_planex >> plane_shift;
			//int dot_on_pagex = dot_on_planex - planex * 512;
			dot_on_pagex = dot_on_planex & plane_mask;
			planex = planex & (info->planew - 1);
			//pagex = dot_on_pagex / (512 / info->pagewh);
			pagex = dot_on_pagex >> page_shift;
			//charx = dot_on_pagex - pagex*(512 / info->pagewh);
			charx = dot_on_pagex & page_mask;
			if (pagex < 0) pagex = info->pagewh - 1 + pagex;

			info->PlaneAddr(info, info->mapwh * mapy + mapx, Vdp2Regs);
			Vdp2PatternAddrPos(info, planex, pagex, planey, pagey);
			Vdp2DrawPatternPos(info, texture, h - charx, v - chary, 0, 0);

		}

		lineindex++;
	}

}


//////////////////////////////////////////////////////////////////////////////

static void Vdp2DrawMap(vdp2draw_struct *info, YglTexture *texture)
{
   int i, j;
   int X, Y;
   int xx,yy;

   info->patternpixelwh = 8 * info->patternwh;
   info->draww = (int)((float)vdp2width / info->coordincx);
   info->drawh = (int)((float)vdp2height / info->coordincy);

   i=0;
   X = info->x;
   yy = info->y*info->coordincy;
   while( yy < vdp2height )
   {
      Y = info->y;
      j=0;
      info->x = X;      
      xx = info->x*info->coordincx;
      while( xx < vdp2width )
      {
         info->y = Y;
         info->PlaneAddr(info, info->mapwh * i + j, Vdp2Regs);
         Vdp2DrawPlane(info, texture);
         j++;
         j &= (info->mapwh-1);
         xx += (info->patternpixelwh*info->pagewh*info->planew) * info->coordincx;
      }
      i++;
      i&=(info->mapwh-1);      
      yy += (info->patternpixelwh*info->pagewh*info->planeh) * info->coordincy;
   }
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL DoNothing(UNUSED void *info, u32 pixel)
{
   return pixel;
}

//////////////////////////////////////////////////////////////////////////////

static u32 FASTCALL DoColorOffset(void *info, u32 pixel)
{
    return pixel;
}

#if 0
static u32 FASTCALL DoColorOffset(void *info, u32 pixel)
{
    return COLOR_ADD(pixel, ((vdp2draw_struct *)info)->cor,
                     ((vdp2draw_struct *)info)->cog,
                     ((vdp2draw_struct *)info)->cob);
}
#endif



//////////////////////////////////////////////////////////////////////////////

static INLINE void ReadVdp2ColorOffset(Vdp2 * regs, vdp2draw_struct *info, int mask)
{
	if (regs->CLOFEN & mask)
   {
      // color offset enable
	   if (regs->CLOFSL & mask)
      {
         // color offset B
		  info->cor = regs->COBR & 0xFF;
		  if (regs->COBR & 0x100)
            info->cor |= 0xFFFFFF00;

		  info->cog = regs->COBG & 0xFF;
		  if (regs->COBG & 0x100)
            info->cog |= 0xFFFFFF00;

		  info->cob = regs->COBB & 0xFF;
		  if (regs->COBB & 0x100)
            info->cob |= 0xFFFFFF00;
      }
      else
      {
         // color offset A
		  info->cor = regs->COAR & 0xFF;
		  if (regs->COAR & 0x100)
            info->cor |= 0xFFFFFF00;

		  info->cog = regs->COAG & 0xFF;
		  if (regs->COAG & 0x100)
            info->cog |= 0xFFFFFF00;

		  info->cob = regs->COAB & 0xFF;
		  if (regs->COAB & 0x100)
            info->cob |= 0xFFFFFF00;
      }

      info->PostPixelFetchCalc = &DoColorOffset;
   }
   else{ // color offset disable

      info->PostPixelFetchCalc = &DoNothing;
    info->cor=0;
      info->cob=0;
      info->cog=0;

    }
}

//////////////////////////////////////////////////////////////////////////////

static INLINE u32 Vdp2RotationFetchPixel(vdp2draw_struct *info, int x, int y, int cellw)
{
   u32 dot;

   switch(info->colornumber)
   {
      case 0: // 4 BPP
         dot = T1ReadByte(Vdp2Ram, ((info->charaddr + ((y * cellw) + x) / 2) & 0x7FFFF));
         if (!(x & 0x1)) dot >>= 4;
         if (!(dot & 0xF) && info->transparencyenable) return 0x00000000;
         else return Vdp2ColorRamGetColor(info->coloroffset + ((info->paladdr << 4) | (dot & 0xF)), info->alpha);
      case 1: // 8 BPP
         dot = T1ReadByte(Vdp2Ram, ((info->charaddr + (y * cellw) + x) & 0x7FFFF));
         if (!(dot & 0xFF) && info->transparencyenable) return 0x00000000;
         else return Vdp2ColorRamGetColor(info->coloroffset + ((info->paladdr << 4) | (dot & 0xFF)), info->alpha);
      case 2: // 16 BPP(palette)
         dot = T1ReadWord(Vdp2Ram, ((info->charaddr + ((y * cellw) + x) * 2) & 0x7FFFF));
         if ((dot == 0) && info->transparencyenable) return 0x00000000;
         else return Vdp2ColorRamGetColor(info->coloroffset + dot, info->alpha);
      case 3: // 16 BPP(RGB)
         dot = T1ReadWord(Vdp2Ram, ((info->charaddr + ((y * cellw) + x) * 2) & 0x7FFFF));
         if (!(dot & 0x8000) && info->transparencyenable) return 0x00000000;
         else return SAT2YAB1(info->alpha, dot);   /* [yabause] ratio of the layer, as 32 BPP */
      case 4: // 32 BPP
         dot = T1ReadLong(Vdp2Ram, ((info->charaddr + ((y * cellw) + x) * 4) & 0x7FFFF));
         if (!(dot & 0x80000000) && info->transparencyenable) return 0x00000000;
         else return SAT2YAB2(info->alpha, (dot >> 16), dot);
      default:
         return 0;
   }
}

//////////////////////////////////////////////////////////////////////////////
static void FASTCALL Vdp2DrawRotation(vdp2draw_struct *info, vdp2rotationparameter_struct *dmy, YglTexture *texture)
{
   int useb = 0;
   int i, j;
   int x, y;
   int cellw, cellh;
   int pagepixelwh;
   int planepixelwidth;
   int planepixelheight;
   int screenwidth;
   int screenheight;
   int oldcellx=-1, oldcelly=-1;
   u32 color;
   int vres,hres;
   int h;
   int v;
   int pagesize;
   int patternshift;
   u32 LineColorRamAdress;   
   vdp2draw_struct line_info;
   YglTexture line_texture;
   int lineInc = Vdp2Regs->LCTA.part.U & 0x8000 ? 2 : 0;
   int linecl = 0xFF;
   vdp2rotationparameter_struct *parameter;
   Vdp2 * regs;
   if ((Vdp2Regs->CCCTL >> 5) & 0x01){
	   linecl = ((~Vdp2Regs->CCRLB & 0x1F) << 3) + 0x7;
   }

   if( vdp2height >= 448 ) vres = (vdp2height>>1); else vres = vdp2height;
   if( vdp2width >= 640 ) hres = (vdp2width>>1); else hres = vdp2width;
   info->vertices[0] = 0;
   info->vertices[1] = 0;
   info->vertices[2] = vdp2width;
   info->vertices[3] = 0;
   info->vertices[4] = vdp2width;
   info->vertices[5] = vdp2height;
   info->vertices[6] = 0;
   info->vertices[7] = vdp2height;
   cellw = info->cellw;
   cellh = info->cellh;   
   info->cellw = hres;
   info->cellh = vres;
   info->flipfunction = 0;
   info->linescreen = 0;
   info->cor = 0x00;
   info->cog = 0x00;
   info->cob = 0x00;
   
   if( YglRbgRpmd() != 0 ) useb = 1;
   
   if (!info->isbitmap)
   {
      pagepixelwh=64*8;
      planepixelwidth=info->planew*pagepixelwh;
      planepixelheight=info->planeh*pagepixelwh;
      screenwidth=4*planepixelwidth;
      screenheight=4*planepixelheight;
      oldcellx=-1;
      oldcelly=-1;
      pagesize=info->pagewh*info->pagewh;
      patternshift = (2+info->patternwh);
   }
   else
   {
      pagepixelwh=0;
      planepixelwidth=0;
      planepixelheight=0;
      screenwidth=0;
      screenheight=0;
      oldcellx=0;
      oldcelly=0;
      pagesize=0;
      patternshift = 0;      
   }
   
   regs = Vdp2RestoreRegs(3, Vdp2Lines);
   if (regs) ReadVdp2ColorOffset(regs, info, info->linecheck_mask);

   line_texture.textdata = NULL;
   if( info->LineColorBase !=0 )
   {
	   memcpy(&line_info, info, sizeof(vdp2draw_struct));
	   line_info.blendmode = 0;
	   YglQuad((YglSprite *)&line_info, &line_texture, NULL);
	   LineColorRamAdress = (T1ReadWord(Vdp2Ram, info->LineColorBase) & 0x7FF);// +info->coloroffset;
   }else{
      LineColorRamAdress = 0x00;
   }

   YglQuad((YglSprite *)info, texture, NULL);
   info->cellw = cellw;
   info->cellh = cellh;
   x = 0;
   y = 0;

    paraA.dx = paraA.A * paraA.deltaX + paraA.B * paraA.deltaY;
    paraA.dy = paraA.D * paraA.deltaX + paraA.E * paraA.deltaY;      
    paraA.Xp = paraA.A * (paraA.Px - paraA.Cx) + 
               paraA.B * (paraA.Py - paraA.Cy) + 
               paraA.C * (paraA.Pz - paraA.Cz) + paraA.Cx + paraA.Mx;
    paraA.Yp = paraA.D * (paraA.Px - paraA.Cx) + 
               paraA.E * (paraA.Py - paraA.Cy) + 
               paraA.F * (paraA.Pz - paraA.Cz) + paraA.Cy + paraA.My;
                
    if(useb)
    {
      paraB.dx = paraB.A * paraB.deltaX + paraB.B * paraB.deltaY;
      paraB.dy = paraB.D * paraB.deltaX + paraB.E * paraB.deltaY;           
      paraB.Xp = paraB.A * (paraB.Px - paraB.Cx) + paraB.B * (paraB.Py - paraB.Cy) 
               + paraB.C * (paraB.Pz - paraB.Cz) + paraB.Cx + paraB.Mx;
      paraB.Yp = paraB.D * (paraB.Px - paraB.Cx) + paraB.E * (paraB.Py - paraB.Cy)
               + paraB.F * (paraB.Pz - paraB.Cz) + paraB.Cy + paraB.My;
    }
    
   
   for (j = 0; j < vres; j++)
   {   
      paraA.Xsp = paraA.A * ((paraA.Xst + paraA.deltaXst * j) - paraA.Px) +
                  paraA.B * ((paraA.Yst + paraA.deltaYst * j) - paraA.Py) +
                  paraA.C * (paraA.Zst - paraA.Pz);
               
      paraA.Ysp = paraA.D * ((paraA.Xst + paraA.deltaXst *j) - paraA.Px) +
                  paraA.E * ((paraA.Yst + paraA.deltaYst * j) - paraA.Py) +
                  paraA.F * (paraA.Zst - paraA.Pz);
               
      paraA.KtablV = paraA.deltaKAst* j;               
      if(useb)
      {
         paraB.Xsp = paraB.A * ((paraB.Xst + paraB.deltaXst * j) - paraB.Px) +
                  paraB.B * ((paraB.Yst + paraB.deltaYst * j) - paraB.Py) +
                  paraB.C * (paraB.Zst - paraB.Pz);
                  
         paraB.Ysp = paraB.D * ((paraB.Xst + paraB.deltaXst * j) - paraB.Px) +
                  paraB.E * ((paraB.Yst + paraB.deltaYst * j) - paraB.Py) +
                  paraB.F * (paraB.Zst - paraB.Pz);
                  
         paraB.KtablV = paraB.deltaKAst * j;   
      }
      

      if( (Vdp2Regs->LCTA.part.U & 0x8000) != 0 && info->LineColorBase !=0 )
      {
		  LineColorRamAdress = (T1ReadWord(Vdp2Ram, info->LineColorBase) & 0x7FF);
		 info->LineColorBase += lineInc;
      }      

//	  Vdp2 * regs = Vdp2RestoreRegs(j);
//	  if (regs) ReadVdp2ColorOffset(regs, info, info->linecheck_mask);

	  for (i = 0; i < hres; i++)
	  {
		  parameter = info->GetRParam(info, i, j);
		  if (parameter == NULL)
		  {
			  *(texture->textdata++) = 0x00000000;
			  if (line_texture.textdata) *(line_texture.textdata++) = 0x00000000;
			  continue;
		  }

		  h = (parameter->ky * (parameter->Xsp + parameter->dx * i) + parameter->Xp);
		  v = (parameter->ky * (parameter->Ysp + parameter->dy * i) + parameter->Yp);

		  if (info->isbitmap)
		  {
			  h &= cellw - 1;
			  v &= cellh - 1;

			  // Fetch Pixel
			  color = Vdp2RotationFetchPixel(info, h, v, cellw);
		  }
		  else
		  {
			  // Tile
			  int planenum;
			  if ((h < 0 || h >= parameter->MaxH) || (v < 0 || v >= parameter->MaxV))
			  {
				  switch (parameter->screenover)
				  {
				  case OVERMODE_REPEAT:
					  h &= (parameter->MaxH - 1);
					  v &= (parameter->MaxH - 1);
					  break;
				  case OVERMODE_SELPATNAME:
					  *(texture->textdata++) = 0x00;  // ToDO
					  if (line_texture.textdata) *(line_texture.textdata++) = 0x00000000;
					  continue;
					  break;
				  default:
					  *(texture->textdata++) = 0x00;
					  if (line_texture.textdata) *(line_texture.textdata++) = 0x00000000;
					  continue;
				  }
			  }

			  x = h;
			  y = v;


			  if ((x >> patternshift) != oldcellx || (y >> patternshift) != oldcelly)
			  {
				  oldcellx = x >> patternshift;
				  oldcelly = y >> patternshift;

				  // Calculate which plane we're dealing with
				  planenum = (x >> parameter->ShiftPaneX) + ((y >> parameter->ShiftPaneY) << 2);
				  x &= parameter->MskH;
				  y &= parameter->MskV;
				  info->addr = parameter->PlaneAddrv[planenum];

				  // Figure out which page it's on(if plane size is not 1x1)
				  info->addr += (((y >> 9) * pagesize * info->planew) +
					  ((x >> 9) * pagesize) +
					  (((y & 511) >> patternshift) * info->pagewh) +
					  ((x & 511) >> patternshift)) << info->patterndatasize;

				  Vdp2PatternAddr(info); // Heh, this could be optimized
			  }

			  // Figure out which pixel in the tile we want
			  if (info->patternwh == 1)
			  {
				  x &= 8 - 1;
				  y &= 8 - 1;

				  // vertical flip
				  if (info->flipfunction & 0x2)
					  y = 8 - 1 - y;

				  // horizontal flip
				  if (info->flipfunction & 0x1)
					  x = 8 - 1 - x;
			  }
			  else
			  {
				  if (info->flipfunction)
				  {
					  y &= 16 - 1;
					  if (info->flipfunction & 0x2)
					  {
						  if (!(y & 8))
							  y = 8 - 1 - y + 16;
						  else
							  y = 16 - 1 - y;
					  }
					  else if (y & 8)
						  y += 8;

					  if (info->flipfunction & 0x1)
					  {
						  if (!(x & 8))
							  y += 8;

						  x &= 8 - 1;
						  x = 8 - 1 - x;
					  }
					  else if (x & 8)
					  {
						  y += 8;
						  x &= 8 - 1;
					  }
					  else
						  x &= 8 - 1;
				  }
				  else
				  {
					  y &= 16 - 1;
					  if (y & 8)
						  y += 8;
					  if (x & 8)
						  y += 8;
					  x &= 8 - 1;
				  }
			  }

			  // Fetch pixel
			  color = Vdp2RotationFetchPixel(info, x, y, 8);
		  }

		  if (line_texture.textdata) {
			  if ((color & 0xFF000000) == 0) {
				  *(line_texture.textdata++) = 0x00000000;
			  }else{
				  if (parameter->lineaddr != 0xFFFFFFFF)
				  {
					  u32 linecolor = Vdp2ColorRamGetColor(LineColorRamAdress | parameter->lineaddr, linecl);
					  *(line_texture.textdata++) = linecolor;
				  } else{
					  *(line_texture.textdata++) = 0x0 | (linecl << 24);
				  }
			  }
		  }

		  *(texture->textdata++) = color;
		}
		if (line_texture.textdata) line_texture.textdata += line_texture.w;
        texture->textdata += texture->w;
   }

 
}

   


//////////////////////////////////////////////////////////////////////////////

static void SetSaturnResolution(int width, int height)
{
   YglChangeResolution(width, height);

   vdp2width=width;
   vdp2height=height;
}

//////////////////////////////////////////////////////////////////////////////

int VIDOGLInit(void)
{

   if (YglInit(2048, 1024, 8) != 0)
      return -1;

   SetSaturnResolution(320, 224);

   vdp1wratio = 1;
   vdp1hratio = 1;

   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLDeInit(void)
{
   YglDeInit();
   /* [yabause] the window tables of the lines (Vdp2GenerateWindowInfo) */
   free(m_vWindinfo0);
   m_vWindinfo0 = NULL;
   m_vWindinfo0_size = -1;
   free(m_vWindinfo1);
   m_vWindinfo1 = NULL;
   m_vWindinfo1_size = -1;
}

//////////////////////////////////////////////////////////////////////////////

int _VIDOGLIsFullscreen;

void VIDOGLResize(unsigned int w, unsigned int h, int on)
{
//   glDeleteTextures(1, &_Ygl->texture);

   _VIDOGLIsFullscreen = on;

   GlHeight=h;
   GlWidth=w;

   _Ygl->width = w;
   _Ygl->height = h;

   
   YglGLInit(2048, 1024);
   glViewport(0, 0, w, h);
   YglNeedToUpdateWindow();

   SetSaturnResolution(vdp2width, vdp2height);

}

//////////////////////////////////////////////////////////////////////////////

int VIDOGLIsFullscreen(void) {
   return _VIDOGLIsFullscreen;
}

//////////////////////////////////////////////////////////////////////////////

int VIDOGLVdp1Reset(void)
{
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] YAB_V1DUMP (yab_prof.h): dump of the VDP1 drawing of 2 frames, armed by L3+R3 (libretro.c).
   One text file per frame with every VDP1 command (vdp1.cpp) and every quad sent to the renderer
   (ygles.c), the VDP1 RAM, the VDP1 and VDP2 registers and the colour RAM in binary, and the CPU
   texture atlas as a BMP. To find vertices or texture coordinates that come out wrong. */
#if YAB_V1DUMP
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
void YuiMsg(const char *format, ...);   /* libretro.c */
static int yglm_v1gpu_enabled(void);    /* below */
volatile int g_v1dump_arm = 0;
int g_v1dump_on = 0;
static FILE *v1dump_f = NULL;
static int v1dump_left = 0, v1dump_seq = 0;
static unsigned v1dump_lines = 0;

static const char *v1dump_dir(void)
{
#if defined(_XBOX)
   static const char *const cand[] = { "game:\\", "devkit:\\", "cache:\\" };
#else
   static const char *const cand[] = { "" };
#endif
   static const char *found = NULL;
   static int searched = 0;
   int i;
   if (searched)
      return found;
   searched = 1;
   for (i = 0; i < (int)(sizeof(cand) / sizeof(cand[0])); i++)
   {
      char path[96];
      FILE *f;
      sprintf(path, "%syabdump.tmp", cand[i]);
      f = fopen(path, "wb");
      if (f)
      {
         fclose(f);
         remove(path);
         found = cand[i];
         YuiMsg("[V1DUMP] files in '%s'\n", found);
         return found;
      }
   }
   YuiMsg("[V1DUMP] no writable folder for the dump\n");
   return NULL;
}

const char *yab_v1dump_dir(void)   /* [yabause] the CRAM write log (vdp2.cpp) writes beside the dump */
{
   return v1dump_dir();
}

void yab_v1dump(const char *fmt, ...)
{
   va_list ap;
   if (!v1dump_f || v1dump_lines >= 60000)
      return;
   v1dump_lines++;
   va_start(ap, fmt);
   vfprintf(v1dump_f, fmt, ap);
   va_end(ap);
}

static void v1dump_bin(const char *dir, const char *what, const void *a, size_t na, const void *b, size_t nb)
{
   char path[128];
   FILE *f;
   sprintf(path, "%syabdump_%d_%s.bin", dir, v1dump_seq, what);
   f = fopen(path, "wb");
   if (!f)
      return;
   if (a && na) fwrite(a, 1, na, f);
   if (b && nb) fwrite(b, 1, nb, f);
   fclose(f);
}

static void v1dump_put32(unsigned char *p, u32 v)
{
   p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

/* the CPU texture atlas (rows 0..yMax) as a 24-bit BMP; texel bytes R, G, B = bits 0-7, 8-15, 16-23 */
static void v1dump_atlas(const char *dir)
{
   char path[128];
   unsigned char hdr[54], *row;
   u32 w, h, x, y, stride;
   FILE *f;
   if (YglTM == NULL || YglTM->texture == NULL || YglTM->width == 0)
      return;
   w = YglTM->width;
   h = YglTM->yMax ? YglTM->yMax : YglTM->currentY + 1;
   if (h > YglTM->height) h = YglTM->height;
   if (h == 0) return;
   stride = (w * 3 + 3) & ~3u;
   sprintf(path, "%syabdump_%d_atlas.bmp", dir, v1dump_seq);
   f = fopen(path, "wb");
   if (!f)
      return;
   memset(hdr, 0, sizeof(hdr));
   hdr[0] = 'B'; hdr[1] = 'M';
   v1dump_put32(hdr + 2, 54u + stride * h);
   v1dump_put32(hdr + 10, 54u);
   v1dump_put32(hdr + 14, 40u);
   v1dump_put32(hdr + 18, w);
   v1dump_put32(hdr + 22, (u32)(-(s32)h));   /* top to bottom */
   hdr[26] = 1; hdr[28] = 24;
   v1dump_put32(hdr + 34, stride * h);
   fwrite(hdr, 1, sizeof(hdr), f);
   row = (unsigned char *)calloc(stride, 1);
   if (row)
   {
      for (y = 0; y < h; y++)
      {
         const unsigned int *src = YglTM->texture + y * w;
         for (x = 0; x < w; x++)
         {
            const u32 v = src[x];
            row[x * 3 + 0] = (unsigned char)(v >> 16);   /* B */
            row[x * 3 + 1] = (unsigned char)(v >> 8);    /* G */
            row[x * 3 + 2] = (unsigned char)v;           /* R */
         }
         fwrite(row, 1, stride, f);
      }
      free(row);
   }
   fclose(f);
   yab_v1dump("# atlas %ux%u (rows used) in %s\n", w, h, path);
}

static void v1dump_end(void);

static void v1dump_begin(void)
{
   const char *dir;
   char path[128];
   if (g_v1dump_on)
      v1dump_end();   /* a frame without VIDOGLVdp1DrawEnd: close it */
   if (g_v1dump_arm)
   {
      g_v1dump_arm = 0;
      v1dump_left = 2;
   }
   if (v1dump_left <= 0 || (dir = v1dump_dir()) == NULL)
   {
      v1dump_left = 0;
      return;
   }
   v1dump_seq++;
   sprintf(path, "%syabdump_%d.txt", dir, v1dump_seq);
   v1dump_f = fopen(path, "w");
   if (!v1dump_f)
   {
      v1dump_left = 0;
      return;
   }
   v1dump_lines = 0;
   g_v1dump_on = 1;
   YuiMsg("[V1DUMP] frame %d -> %s\n", v1dump_seq, path);
   {
      char mk[64];
      sprintf(mk, "VDP1 draw start, dump %d", v1dump_seq);
      yab_cramlog_mark(mk);
   }
   yab_v1dump("# yabause VDP1 dump %d, emulated frame %u\n", v1dump_seq, (unsigned)yabsys.frame_count);
   yab_v1dump("# VDP1 TVMR=%04X FBCR=%04X PTMR=%04X EWDR=%04X EWLR=%04X EWRR=%04X local=%d,%d ratio=%.3f,%.3f\n",
              Vdp1Regs->TVMR, Vdp1Regs->FBCR, Vdp1Regs->PTMR, Vdp1Regs->EWDR, Vdp1Regs->EWLR, Vdp1Regs->EWRR,
              Vdp1Regs->localX, Vdp1Regs->localY, vdp1wratio, vdp1hratio);
   yab_v1dump("# VDP2 TVMD=%04X SPCTL=%04X SDCTL=%04X CCCTL=%04X PRISA=%04X | resolution %ux%u, "
              "VDP1 GPU decode %d\n", Vdp2Regs->TVMD, Vdp2Regs->SPCTL, Vdp2Regs->SDCTL, Vdp2Regs->CCCTL, Vdp2Regs->PRISA,
              (unsigned)_Ygl->width, (unsigned)_Ygl->height, yglm_v1gpu_enabled());
   yab_v1dump("# C<n> @addr: command words (CTRL LINK PMOD COLR SRCA SIZE, A-D raw, GRDA); then for each quad drawn:\n"
              "#   new|cache gpu dst flip bl uclip w h atlas x,y / pos (6 vertices = triangles 0-1-2, 0-2-3) /"
              " stq (texture coordinates premultiplied by q, and q)\n");
   v1dump_bin(dir, "vdp1ram", Vdp1Ram, 0x80000, NULL, 0);
   v1dump_bin(dir, "regs", Vdp1Regs, sizeof(*Vdp1Regs), Vdp2Regs, sizeof(*Vdp2Regs));
   v1dump_bin(dir, "cram", Vdp2ColorRam, 0x1000, NULL, 0);
   {
      extern u8 *HighWram;
      extern u8 *LowWram;
      v1dump_bin(dir, "wramh", HighWram, 0x100000, NULL, 0);   /* sources of DMA into colour RAM (yabdump_cramw.txt) */
      v1dump_bin(dir, "wraml", LowWram, 0x100000, NULL, 0);
   }
}

static void v1dump_end(void)
{
   const char *dir;
   if (!g_v1dump_on)
      return;
   dir = v1dump_dir();
   if (dir)
      v1dump_atlas(dir);
   yab_v1dump("# end (%u lines)\n", v1dump_lines);
   fclose(v1dump_f);
   v1dump_f = NULL;
   g_v1dump_on = 0;
   v1dump_left--;
   YuiMsg("[V1DUMP] frame %d done (%u lines)\n", v1dump_seq, v1dump_lines);
}
#endif /* YAB_V1DUMP */

/* [yabause] Colour offset of the sprite layer (vdp1cor/cog/cob, YglRenderFrameBuffer), from CLOFEN/CLOFSL and
   COA/COB. It was taken only when the VDP1 starts drawing, but the VDP2 applies it when it shows the frame:
   while the VDP1 draws nothing (manual frame change), the offset of the last drawing stayed. Rayman fades to
   black (offset -256), writes its picture into the frame buffer with the CPU, stops the VDP1 and sets the
   offset back to 0: the picture stayed black. Now also taken with the VDP2 registers of each frame
   (VIDOGLVdp2DrawEnd). */
static void Vdp1SpriteColorOffset(void)
{
   if (Vdp2Regs->CLOFEN & 0x40)
   {
      // color offset enable
      if (Vdp2Regs->CLOFSL & 0x40)
      {
         // color offset B
         vdp1cor = Vdp2Regs->COBR & 0xFF;
         if (Vdp2Regs->COBR & 0x100)
            vdp1cor |= 0xFFFFFF00;

         vdp1cog = Vdp2Regs->COBG & 0xFF;
         if (Vdp2Regs->COBG & 0x100)
            vdp1cog |= 0xFFFFFF00;

         vdp1cob = Vdp2Regs->COBB & 0xFF;
         if (Vdp2Regs->COBB & 0x100)
            vdp1cob |= 0xFFFFFF00;
      }
      else
      {
         // color offset A
         vdp1cor = Vdp2Regs->COAR & 0xFF;
         if (Vdp2Regs->COAR & 0x100)
            vdp1cor |= 0xFFFFFF00;

         vdp1cog = Vdp2Regs->COAG & 0xFF;
         if (Vdp2Regs->COAG & 0x100)
            vdp1cog |= 0xFFFFFF00;

         vdp1cob = Vdp2Regs->COAB & 0xFF;
         if (Vdp2Regs->COAB & 0x100)
            vdp1cob |= 0xFFFFFF00;
      }
   }
   else // color offset disable
      vdp1cor = vdp1cog = vdp1cob = 0;
}

void VIDOGLVdp1DrawStart(void)
{
   int i;
   int maxpri;
   int minpri;
   u8 *sprprilist = (u8 *)&Vdp2Regs->PRISA;
#if YAB_V1DUMP
   v1dump_begin();
#endif

   if (YglTM->texture == NULL) {
     glActiveTexture(GL_TEXTURE0);
     glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
     glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
     YglTM->texture = (unsigned int*)glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, 2048 * 1024 * 4, GL_MAP_WRITE_BIT);
	 if (YglTM->texture == NULL){
		 abort();
	 }
   }

   YglCacheReset();
   

   maxpri = 0x00;
   minpri = 0x07;   
   for( i=0; i<8; i++ )
   {
      if( (sprprilist[i]&0x07) < minpri ) minpri = (sprprilist[i]&0x07);
      if( (sprprilist[i]&0x07) > maxpri ) maxpri = (sprprilist[i]&0x07);
   }
   _Ygl->vdp1_maxpri = maxpri;
   _Ygl->vdp1_minpri = minpri;

   Vdp1SpriteColorOffset();

   YPERF_PUSH(YPERF_V1);   /* [yabause] VDP1 command walk (the sprite kinds are nested buckets) */
   Vdp1DrawCommands(Vdp1Ram, Vdp1Regs, NULL);
   YPERF_POP();
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] VDP1 textures decoded on the GPU (point 2 of the plan). The colours and alphas are
   those of Vdp1ReadTexture: the per-command part (Vdp1ReadPriority, alpha of colour calculation)
   is computed here, the per-texel part in the pixel shader (YGLM_V1DEC_FUNCS). LUT sprites
   (mode 1: priority per colour of the table) stay on the CPU. */
extern int yglm_v1gpu_ok;   /* yglshaderes.c */
extern u8 g_v1gpu_dirty[128];   /* vdp1.cpp: VDP1 RAM pages written since the last upload */
extern int g_v1gpu_all;
int g_ygl_vdp2_gpu = 1;   /* [yabause] VDP2 layers decoded on the GPU (libretro core option) */
int g_ygl_vdp1_gpu = 1;   /* [yabause] VDP1 textures decoded on the GPU (libretro core option) */
static int yglm_v1gpu_enabled(void)
{
#if defined(YGL_REAL_GL)
   static int e = -1;
   if (e < 0) e = getenv("V1_CPU") ? 0 : 1;   /* test harness: compare with the CPU decode */
   return e;
#else
   return g_ygl_vdp1_gpu;   /* core option yabasanshiro_vdp1_gpu */
#endif
}

/* [yabause] mode 1 (LUT) sprites on the GPU: the 16 entries of the table are resolved here exactly
   as Vdp1ReadTexture does per texel (RGB entry, or palette entry with its own priority and colour
   calculation through Vdp1ProcessSpritePixel); the shader only picks the entry of each nibble.
   RGB entries use the alpha of the command (the CPU loop carried the alpha of the last palette
   texel over to them). Two end codes in a row (rest of the row transparent) stay on the CPU. */
static u32 yglm_v1lut[YGLM_V1LUT_MAX * 16];
static int yglm_v1lut_n = 0;

static int Vdp1GpuLut(vdp1cmd_struct *cmd, YglSprite *sprite, u32 alpha)
{
   const u32 colorLut = cmd->CMDCOLR * 8;
   const u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
   const int SPCCCS = (Vdp2Regs->SPCTL >> 12) & 0x3;
   const int MSB = (cmd->CMDPMOD & 0x8000) != 0;
   u32 *out;
   int d;
   if (yglm_v1lut_n >= YGLM_V1LUT_MAX)
      return -1;
   if ((cmd->CMDPMOD & 0x80) == 0 && (cmd->CMDPMOD & 0x20) == 0)
   {
      /* end codes processed: look for a row with two of them */
      u32 a = (cmd->CMDSRCA * 8) & 0x7FFFF;
      int i, j;
      for (i = 0; i < sprite->h; i++)
      {
         int endcnt = 0;
         for (j = 0; j < sprite->w; j += 2, a++)
         {
            u8 dot = T1ReadByte(Vdp1Ram, a & 0x7FFFF);
            if ((dot >> 4) == 0xF) endcnt++;
            if ((dot & 0xF) == 0xF) endcnt++;
         }
         if (endcnt >= 2)
            return -1;
      }
   }
   out = yglm_v1lut + yglm_v1lut_n * 16;
   for (d = 0; d < 16; d++)
   {
      u16 temp = T1ReadWord(Vdp1Ram, (d * 2 + colorLut) & 0x7FFFF);
      if (temp & 0x8000)
         out[d] = MSB ? (alpha << 24) : SAT2YAB1(alpha, temp);
      else if (temp != 0x0000)
      {
         int shadow = 0, priority = 0, colorcl = 0;
         Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &temp, &shadow, &yglm_normalshadow, &priority, &colorcl);
         if (shadow != 0)
         {
            u32 talpha = ((u8)0xF8 - (u8)0x80) | priority;
            out[d] = talpha << 24;
         }
         else
         {
            u32 a2 = 0xF8;
#ifdef WORDS_BIGENDIAN
            priority = ((u8 *)&Vdp2Regs->PRISA)[priority ^ 1] & 0x7;
            colorcl = ((u8 *)&Vdp2Regs->CCRSA)[colorcl ^ 1] & 0x1F;
#else
            priority = ((u8 *)&Vdp2Regs->PRISA)[priority] & 0x7;
            colorcl = ((u8 *)&Vdp2Regs->CCRSA)[colorcl] & 0x1F;
#endif
            if (((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01)
            {
               switch (SPCCCS)
               {
               case 0: if (priority <= ((Vdp2Regs->SPCTL >> 8) & 0x07)) a2 = 0xF8 - ((colorcl << 3) & 0xF8); break;
               case 1: if (priority == ((Vdp2Regs->SPCTL >> 8) & 0x07)) a2 = 0xF8 - ((colorcl << 3) & 0xF8); break;
               case 2: if (priority >= ((Vdp2Regs->SPCTL >> 8) & 0x07)) a2 = 0xF8 - ((colorcl << 3) & 0xF8); break;
               case 3:
                  if (T2ReadWord(Vdp2ColorRam, ((temp + colorOffset) << Vdp2Internal.ColorMode) & 0xFFF) & 0x8000)
                     a2 = 0xF8 - ((colorcl << 3) & 0xF8);
                  break;
               }
            }
            a2 |= priority;
            out[d] = MSB ? (a2 << 24) : Vdp2ColorRamGetColor(temp + colorOffset, a2);
         }
      }
      else
         out[d] = 0;
   }
   return yglm_v1lut_n++;
}

static int Vdp1GpuTex(vdp1cmd_struct *cmd, YglSprite *sprite, float *col)
{
   vdp1cmd_struct c2;
   int priority = 0, colorcl = 0, nshadow = 0;
   const int mode = (cmd->CMDPMOD >> 3) & 0x7;
   const int SPCCCS = (Vdp2Regs->SPCTL >> 12) & 0x3;
   u32 alpha, talpha, bank;

#if defined(YGL_REAL_GL)
   {
      static unsigned long cnt[8], tot = 0;
      static int dbg = -1;
      if (dbg < 0) dbg = getenv("V1_DEBUG") != NULL;
      if (dbg)
      {
         cnt[(cmd->CMDPMOD >> 3) & 7]++;
         if ((++tot % 20000) == 0)
            fprintf(stderr, "[v1gpu] modes %lu %lu %lu %lu %lu %lu (gpu %d)\n", cnt[0], cnt[1], cnt[2], cnt[3], cnt[4], cnt[5], yglm_v1gpu_enabled());
      }
   }
#endif
   if (!yglm_v1gpu_enabled() || !yglm_v1gpu_ok || mode > 5 || sprite->w <= 0 || sprite->h <= 0 || sprite->w > 504)
      return 0;
   c2 = *cmd;   /* Vdp1ReadPriority masks CMDCOLR */
   Vdp1ReadPriority(&c2, &priority, &colorcl, &nshadow);
   alpha = 0xF8;
   if (((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01)
   {
      switch (SPCCCS)
      {
      case 0: if (priority <= ((Vdp2Regs->SPCTL >> 8) & 0x07)) alpha = 0xF8 - ((colorcl << 3) & 0xF8); break;
      case 1: if (priority == ((Vdp2Regs->SPCTL >> 8) & 0x07)) alpha = 0xF8 - ((colorcl << 3) & 0xF8); break;
      case 2: if (priority >= ((Vdp2Regs->SPCTL >> 8) & 0x07)) alpha = 0xF8 - ((colorcl << 3) & 0xF8); break;
      default: break;
      }
   }
   alpha |= priority;
   talpha = (0xF8 - ((colorcl << 3) & 0xF8)) | priority;
   switch (mode)
   {
   case 0: bank = c2.CMDCOLR; break;
   case 2: bank = c2.CMDCOLR & 0xFFC0; break;
   case 3: bank = c2.CMDCOLR & 0xFF80; break;
   case 4: bank = c2.CMDCOLR & 0xFF00; break;
   case 1:
   {
      int slot = Vdp1GpuLut(cmd, sprite, alpha & 0xFF);
      if (slot < 0) return 0;
      bank = (u32)slot;
      break;
   }
   default: bank = 0; break;
   }
   yglm_v1p[0] = (float)((cmd->CMDSRCA * 8) & 0x7FFFF);
   yglm_v1p[1] = (float)(sprite->w + 512 * mode + ((cmd->CMDPMOD & 0x40) ? 4096 : 0) +
                         ((cmd->CMDPMOD & 0x80) ? 8192 : 0) + ((cmd->CMDPMOD & 0x8000) ? 16384 : 0));
   yglm_v1p[2] = (mode == 1) ? (float)bank : (float)(bank + 65536 * ((Vdp2Regs->CRAOFB & 0x70) >> 4));
   yglm_v1p[3] = (float)((alpha & 0xFF) + 256 * (talpha & 0xFF) + (SPCCCS == 3 ? 65536 : 0));
   yglm_v1shadow = (float)nshadow;
   yglm_v1p_on = 1;
   YglQuadGrowShading(sprite, NULL, col, NULL);
   yglm_v1p_on = 0;
   return 1;
}

/* colour RAM as R G B A for the GPU, alpha = MSB of the CRAM entry (special colour calculation) */
void YglmBuildPal(u32 *pal)
{
   int i;
   for (i = 0; i < 2048; i++)
   {
      u32 w = (Vdp2Internal.ColorMode == 2) ? T2ReadWord(Vdp2ColorRam, (i << 2) & 0xFFF) : T2ReadWord(Vdp2ColorRam, (i << 1) & 0xFFF);
      pal[i] = Vdp2ColorRamGetColor(i, (w & 0x8000) ? 0xFF : 0x00);
   }
}

void VIDOGLVdp1DrawEnd(void)
{
  YPERF_PUSH(YPERF_YR1);
  if (yglm_v1gpu_used)
  {
     /* [yabause] VDP1 RAM and colour RAM for the sprites decoded on the GPU */
     static u32 pal[2048];
     YglmBuildPal(pal);
     YglUploadVdp1Tables(Vdp1Ram, g_v1gpu_all ? NULL : g_v1gpu_dirty, pal, yglm_v1lut, yglm_v1lut_n);
     memset(g_v1gpu_dirty, 0, sizeof(g_v1gpu_dirty));
     g_v1gpu_all = 0;
  }
#if YAB_V1DUMP
  v1dump_end();   /* before the render: the atlas is still the one of this frame */
#endif
  YglRenderVDP1();
  yglm_v1gpu_used = 0;
  yglm_v1lut_n = 0;
  YPERF_POP();
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp1NormalSpriteDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer)
{
   vdp1cmd_struct cmd;
   YglSprite sprite;
   YglTexture texture;
   YglCache cash;
   u32 tmp;
   s16 x, y;
   u16 CMDPMOD;
   u16 color2;
   float col[4*4];
   int i;
   short CMDXA;
   short CMDYA;

   
   Vdp1ReadCommand(&cmd, Vdp1Regs->addr, Vdp1Ram);
   sprite.dst=0;
   sprite.blendmode=0;
   sprite.linescreen = 0;

   CMDXA = cmd.CMDXA;
   CMDYA = cmd.CMDYA;

   if ((CMDXA & 0x800)) CMDXA |= 0xF800; else CMDXA &= ~(0xF800);
   if ((CMDYA & 0x800)) CMDYA |= 0xF800; else CMDYA &= ~(0xF800);

   x = CMDXA + Vdp1Regs->localX;
   y = CMDYA + Vdp1Regs->localY;
   sprite.w = ((cmd.CMDSIZE >> 8) & 0x3F) * 8;
   sprite.h = cmd.CMDSIZE & 0xFF;

   sprite.flip = (cmd.CMDCTRL & 0x30) >> 4;

   sprite.vertices[0] = (int)((float)x * vdp1wratio);
   sprite.vertices[1] = (int)((float)y * vdp1hratio);
   sprite.vertices[2] = (int)((float)(x + sprite.w) * vdp1wratio);
   sprite.vertices[3] = (int)((float)y * vdp1hratio);
   sprite.vertices[4] = (int)((float)(x + sprite.w) * vdp1wratio);
   sprite.vertices[5] = (int)((float)(y + sprite.h) * vdp1hratio);
   sprite.vertices[6] = (int)((float)x * vdp1wratio);
   sprite.vertices[7] = (int)((float)(y + sprite.h) * vdp1hratio);

   tmp = cmd.CMDSRCA;
   tmp <<= 16;
   tmp |= cmd.CMDCOLR;

   sprite.priority = 8;

   CMDPMOD = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x4);
   
   sprite.uclipmode=(CMDPMOD>>9)&0x03;
   
   // Half trans parent to VDP1 Framebuffer
   if( (CMDPMOD & 0x3)==0x03 || (CMDPMOD & 0x100) )
   {
      tmp |= 0x00010000;
      sprite.blendmode = 0x80;
   }
   /* [yabause] shadow (colour calculation 1): the sprite gives only its shape, the VDP1 halves the drawn
      frame buffer pixels under it and leaves the empty ones (Mednafen vdp1_common.h). Drawn with its
      program (ygles.c); Duke Nukem 3D showed the texture of its shadows, beige with a red circle, on the
      floor and under the status bar */
   else if ((CMDPMOD & 0x7) == 0x1)
      sprite.blendmode = 0x40;
   
   if((CMDPMOD & 0x8000) != 0)
   {
      tmp |= 0x00020000;
   }

   if( (CMDPMOD & 4)  )
   {
      for (i=0; i<4; i++)
      {
         color2 = T1ReadWord(Vdp1Ram, (T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1C) << 3) + (i << 1));
         col[(i << 2) + 0] = (float)((color2 & 0x001F))/(float)(0x1F)-0.5f;
         col[(i << 2) + 1] = (float)((color2 & 0x03E0)>>5)/(float)(0x1F)-0.5f;
         col[(i << 2) + 2] = (float)((color2 & 0x7C00)>>10)/(float)(0x1F)-0.5f;
         col[(i << 2) + 3] = 1.0f;
      }
     
      if (sprite.w > 0 && sprite.h > 0)
      {
         if (Vdp1GpuTex(&cmd, &sprite, col)) return;   /* [yabause] decoded on the GPU */
         if (1 == YglIsCached(tmp,&cash) )
         {
            YglCacheQuadGrowShading(&sprite, col,&cash);
            return;
         }

         YglQuadGrowShading(&sprite, &texture,col,&cash);
         YglCacheAdd(tmp,&cash);
         Vdp1ReadTexture(&cmd, &sprite, &texture);
         return;
      }
   
   }
   else // No Gouraud shading, use same color for all 4 vertices
   {
      if (sprite.w > 0 && sprite.h > 0)
      {
         if (Vdp1GpuTex(&cmd, &sprite, NULL)) return;   /* [yabause] decoded on the GPU */
         if (1 == YglIsCached(tmp,&cash) )
         {
            YglCacheQuadGrowShading(&sprite, NULL,&cash);
            return;
         }

         YglQuadGrowShading(&sprite, &texture,NULL,&cash);
         YglCacheAdd(tmp,&cash);

         Vdp1ReadTexture(&cmd, &sprite, &texture);
	  }
   }
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] A sprite that writes colour 0 everywhere (SPD on, replace, every dot 0) over the whole screen,
   first in the list, erases the VDP1 framebuffer by drawing (Tomb Raider: FBCR manual change, no erase).
   The shaders discard alpha 0, so YglRenderVDP1 does it as a colour clear of the draw buffer. */
extern int yglm_v1_selfclear;
static int YglmV1SelfClear(vdp1cmd_struct *cmd, int x, int y, int w, int h)
{
   YglLevel *l;
   u32 addr, n, k;
   int mode, j;
   u16 pmod = cmd->CMDPMOD;
   if (!(pmod & 0x40) || (pmod & 0x8107) != 0)
      return 0;
   if (x > 0 || y > 0 || x + w < vdp2width || y + h < vdp2height)
      return 0;
   mode = (pmod >> 3) & 7;
   if (mode > 5 || (mode != 1 && mode != 5 && cmd->CMDCOLR != 0))
      return 0;
   /* [yabause] mode 1 (lookup table): every dot 0 is drawn with entry 0 of the table, which has to be 0x0000. Shining
      the Holy Ark erases its menus this way every frame (FBCR manual change, no erase): without it the panels of the
      previous menu stayed in the framebuffer (traces that flickered between the two buffers), and old opaque dots
      covered RBG0, the green grid of the background. With the user clipping the erase would be partial: not taken. */
   if (mode == 1 && ((pmod & 0x0400) || T1ReadWord(Vdp1Ram, (cmd->CMDCOLR * 8) & 0x7FFFF) != 0))
      return 0;
   n = ((cmd->CMDSIZE >> 8) & 0x3F) * 8 * (cmd->CMDSIZE & 0xFF);
   n = (mode <= 1) ? n / 2 : ((mode == 5) ? n * 2 : n);   /* [yabause] modes 0 and 1: 4 bits per dot */
   if (n == 0 || n > 4096)
      return 0;
   addr = (cmd->CMDSRCA * 8) & 0x7FFFF;
   for (k = 0; k < n; k++)
      if (T1ReadByte(Vdp1Ram, (addr + k) & 0x7FFFF))
         return 0;
   l = &_Ygl->levels[_Ygl->depth];
   for (j = 0; j <= l->prgcurrent; j++)
      if (l->prg && l->prg[j].currentQuad)
         return 0;
   yglm_v1_selfclear = 1;
   return 1;
}

void VIDOGLVdp1ScaledSpriteDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer)
{
   vdp1cmd_struct cmd;
   YglSprite sprite;
   YglTexture texture;
   YglCache cash;
   u32 tmp;
   s16 rw=0, rh=0;
   s16 x, y;
   u16 CMDPMOD;
   u16 color2;
   float col[4*4];
   int i;

   Vdp1ReadCommand(&cmd, Vdp1Regs->addr, Vdp1Ram);
   sprite.dst=0;
   sprite.blendmode=0;
   sprite.linescreen = 0;

   if ((cmd.CMDYA & 0x800)) cmd.CMDYA |= 0xF800; else cmd.CMDYA &= ~(0xF800);
   if ((cmd.CMDYC & 0x800)) cmd.CMDYC |= 0xF800; else cmd.CMDYC &= ~(0xF800);
   if ((cmd.CMDYB & 0x800)) cmd.CMDYB |= 0xF800; else cmd.CMDYB &= ~(0xF800);
   if ((cmd.CMDYD & 0x800)) cmd.CMDYD |= 0xF800; else cmd.CMDYD &= ~(0xF800);
   
   x = cmd.CMDXA + Vdp1Regs->localX;
   y = cmd.CMDYA + Vdp1Regs->localY;
   sprite.w = ((cmd.CMDSIZE >> 8) & 0x3F) * 8;
   sprite.h = cmd.CMDSIZE & 0xFF;
   sprite.flip = (cmd.CMDCTRL & 0x30) >> 4;

   // Setup Zoom Point
   switch ((cmd.CMDCTRL & 0xF00) >> 8)
   {
      case 0x0: // Only two coordinates
         rw = cmd.CMDXC - x + Vdp1Regs->localX + 1;
         rh = cmd.CMDYC - y + Vdp1Regs->localY + 1;
         break;
      case 0x5: // Upper-left
         rw = cmd.CMDXB + 1;
         rh = cmd.CMDYB + 1;
         break;
      case 0x6: // Upper-Center
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         x = x - rw/2;
         rw++;
         rh++;
         break;
      case 0x7: // Upper-Right
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         x = x - rw;
         rw++;
         rh++;
         break;
      case 0x9: // Center-left
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         y = y - rh/2;
         rw++;
         rh++;
         break;
      case 0xA: // Center-center
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         x = x - rw/2;
         y = y - rh/2;
         rw++;
         rh++;
         break;
      case 0xB: // Center-right
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         x = x - rw;
         y = y - rh/2;
         rw++;
         rh++;
         break;
      case 0xD: // Lower-left
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         y = y - rh;
         rw++;
         rh++;
         break;
      case 0xE: // Lower-center
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         x = x - rw/2;
         y = y - rh;
         rw++;
         rh++;
         break;
      case 0xF: // Lower-right
         rw = cmd.CMDXB;
         rh = cmd.CMDYB;
         x = x - rw;
         y = y - rh;
         rw++;
         rh++;
         break;
      default: break;
   }

   sprite.vertices[0] = (int)((float)x * vdp1wratio);
   sprite.vertices[1] = (int)((float)y * vdp1hratio);
   sprite.vertices[2] = (int)((float)(x + rw) * vdp1wratio);
   sprite.vertices[3] = (int)((float)y * vdp1hratio);
   sprite.vertices[4] = (int)((float)(x + rw) * vdp1wratio);
   sprite.vertices[5] = (int)((float)(y + rh) * vdp1hratio);
   sprite.vertices[6] = (int)((float)x * vdp1wratio);
   sprite.vertices[7] = (int)((float)(y + rh) * vdp1hratio);
   if (YglmV1SelfClear(&cmd, x, y, rw, rh)) return;   /* [yabause] */

   tmp = cmd.CMDSRCA;
   tmp <<= 16;
   tmp |= cmd.CMDCOLR;

   CMDPMOD = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x4);
   sprite.uclipmode=(CMDPMOD>>9)&0x03;
   
   sprite.priority = 8;
   
   // Half trans parent to VDP1 Framebuffer
   if( (CMDPMOD & 0x3)==0x03 || (CMDPMOD & 0x100) )
   {
      tmp |= 0x00010000;
      sprite.blendmode = 0x80;
   }  
   /* [yabause] shadow (colour calculation 1): the sprite gives only its shape, the VDP1 halves the drawn
      frame buffer pixels under it and leaves the empty ones (Mednafen vdp1_common.h). Drawn with its
      program (ygles.c); Duke Nukem 3D showed the texture of its shadows, beige with a red circle, on the
      floor and under the status bar */
   else if ((CMDPMOD & 0x7) == 0x1)
      sprite.blendmode = 0x40;
   
   // MSB
   if((CMDPMOD & 0x8000) != 0)
   {
      tmp |= 0x00020000;
   }
   
   
   if ( (CMDPMOD & 4) )
   {
      for (i=0; i<4; i++)
      {
         color2 = T1ReadWord(Vdp1Ram, (T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1C) << 3) + (i << 1));
         col[(i << 2) + 0] = (float)((color2 & 0x001F))/(float)(0x1F)-0.5f;
         col[(i << 2) + 1] = (float)((color2 & 0x03E0)>>5)/(float)(0x1F)-0.5f;
         col[(i << 2) + 2] = (float)((color2 & 0x7C00)>>10)/(float)(0x1F)-0.5f;
         col[(i << 2) + 3] = 1.0f;
      }
     
      if (sprite.w > 0 && sprite.h > 0)
      {
         if (Vdp1GpuTex(&cmd, &sprite, col)) return;   /* [yabause] decoded on the GPU */
         if (1 == YglIsCached(tmp,&cash) )
         {
            YglCacheQuadGrowShading(&sprite, col,&cash);
            return;
         }

         YglQuadGrowShading(&sprite, &texture,col,&cash);
         YglCacheAdd(tmp,&cash);
         Vdp1ReadTexture(&cmd, &sprite, &texture);
         return;
	  }

   
   }
   else // No Gouraud shading, use same color for all 4 vertices
   {
      if (sprite.w > 0 && sprite.h > 0)
      {
         if (Vdp1GpuTex(&cmd, &sprite, NULL)) return;   /* [yabause] decoded on the GPU */
         if (1 == YglIsCached(tmp,&cash) )
         {
            YglCacheQuadGrowShading(&sprite, NULL,&cash);
            return;
         }

         YglQuadGrowShading(&sprite, &texture,NULL,&cash);
         YglCacheAdd(tmp,&cash);

         Vdp1ReadTexture(&cmd, &sprite, &texture);
	  }

   }
  
}

//////////////////////////////////////////////////////////////////////////////
/* [yabause] from the GL renderer of this fork (src/vidogl.c), switched on here: the VDP1
   rasterises inclusively and OpenGL half-open, so distorted quads reach the GPU one Saturn pixel
   too small and leave holes between them (Sega Rally road in the distance). Each vertex goes out
   by a = 0.5 px along its two edges. */
#define SEAM_MINEDGE 4.0f
static float PolySeamValue(void)
{
   return 0.5f;
}

static void PolySeamOutset(float * v)
{
  const float a = PolySeamValue();
  float ex[4], ey[4], ox[4], oy[4];
  float extent = 0.0f;
  int k;
  if (a <= 0.0f) return;
  for (k = 0; k < 4; k++) {
    const int n = (k + 1) & 3;
    const float dx = v[(n << 1) + 0] - v[(k << 1) + 0];
    const float dy = v[(n << 1) + 1] - v[(k << 1) + 1];
    extent += fabsf(dx) + fabsf(dy);
  }
  if (extent < SEAM_MINEDGE) return;
  for (k = 0; k < 4; k++) {
    const int n = (k + 1) & 3;
    const float dx = v[(n << 1) + 0] - v[(k << 1) + 0];
    const float dy = v[(n << 1) + 1] - v[(k << 1) + 1];
    const float l2 = dx * dx + dy * dy;
    /* Do not touch degenerate quads: if an edge collapses to zero length the quad is really a triangle, which has
    its own drawing branch. */
    if (l2 < 1.0f) return;
    { const float inv = 1.0f / sqrtf(l2); ex[k] = dx * inv; ey[k] = dy * inv; }
  }
  for (k = 0; k < 4; k++) {
    const int pp = (k + 3) & 3;
    ox[k] = a * (ex[pp] - ex[k]);
    oy[k] = a * (ey[pp] - ey[k]);
  }
  for (k = 0; k < 4; k++) {
    v[(k << 1) + 0] += ox[k];
    v[(k << 1) + 1] += oy[k];
  }
}

/* [yabause] from the GL renderer of this fork (src/vidogl.c): the far terrain of Sega Rally
   left holes, thin distorted quads that hit no pixel centre */
/* The Saturn rasterizes a quad as a stack of lines along AD/BC, so it is always at least one pixel wide
   (Mednafen vdp1_sprite.cpp, Ymir QuadStepper). The GL path draws two triangles; a band thinner than one pixel
   hardly hits any pixel centers and vanishes piecewise (Tennis Arena court lines). Widen such bands across their
   centre line to one Saturn pixel; the corner order (texture mapping) is kept.
   Returns 1 for a band along AB (A~D, B~C), 2 for a band along AD (A~B, D~C), 0 otherwise. Ends may be up to
   2 px wide, but only for a long band (length >= 8 px). */
static int ThinQuadBand(const float *v)
{
  const float t = 2.0f;
  if (fabsf(v[0] - v[6]) <= t && fabsf(v[1] - v[7]) <= t && fabsf(v[2] - v[4]) <= t && fabsf(v[3] - v[5]) <= t &&
      fabsf(v[0] + v[6] - v[2] - v[4]) + fabsf(v[1] + v[7] - v[3] - v[5]) >= 16.0f) return 1;
  if (fabsf(v[0] - v[2]) <= t && fabsf(v[1] - v[3]) <= t && fabsf(v[6] - v[4]) <= t && fabsf(v[7] - v[5]) <= t &&
      fabsf(v[0] + v[2] - v[6] - v[4]) + fabsf(v[1] + v[3] - v[7] - v[5]) >= 16.0f) return 2;
  return 0;
}

static void ThinQuadWiden(float *v)
{
  float *e0, *e1, *f0, *f1;   /* band runs from the (e0|f0) midpoint to the (e1|f1) midpoint */
  switch (ThinQuadBand(v)) {
    case 1: e0 = v + 0; e1 = v + 2; f0 = v + 6; f1 = v + 4; break;
    case 2: e0 = v + 0; e1 = v + 6; f0 = v + 2; f1 = v + 4; break;
    default: return;
  }
  {
    const float m0x = (e0[0] + f0[0]) * 0.5f, m0y = (e0[1] + f0[1]) * 0.5f;
    const float m1x = (e1[0] + f1[0]) * 0.5f, m1y = (e1[1] + f1[1]) * 0.5f;
    float nx = -(m1y - m0y), ny = m1x - m0x, len = sqrtf(nx * nx + ny * ny);
    if (len <= EPSILON) { nx = 0.0f; ny = 1.0f; } else { nx /= len; ny /= len; }
    /* keep the opposite edge on its side */
    if ((f0[0] + f1[0] - e0[0] - e1[0]) * nx + (f0[1] + f1[1] - e0[1] - e1[1]) * ny < 0.0f) { nx = -nx; ny = -ny; }
    {
      /* only raise the width across the band to one pixel at each end; wider ends stay untouched */
      const float p0 = (f0[0] - e0[0]) * nx + (f0[1] - e0[1]) * ny, p1 = (f1[0] - e1[0]) * nx + (f1[1] - e1[1]) * ny;
      if (p0 < 1.0f) { const float h = 0.5f * (1.0f - p0); e0[0] -= h * nx; e0[1] -= h * ny; f0[0] += h * nx; f0[1] += h * ny; }
      if (p1 < 1.0f) { const float h = 0.5f * (1.0f - p1); e1[0] -= h * nx; e1[1] -= h * ny; f1[0] += h * nx; f1[1] += h * ny; }
    }
  }
}


/* [yabause] A distorted sprite or polygon whose four corners lie within two pixel rows (or two columns) is drawn
   by the Saturn as those full rows: its lines run from AD to BC, and every line is at least a pixel wide. The two
   triangles of the GPU have almost no area and hit few pixel centres (holes in the far road of Sega Rally, where
   the corners of a road strip spread along one row: A=-31,3 B=-45,3 C=-40,4 D=-23,3). Such a quad becomes a band
   over those rows (y from the top of the first to the bottom of the last): the texture edge AB or DC that is
   higher keeps the top, the other the bottom; x of every corner is kept. The same across columns. Not for bands
   along one edge (ThinQuadWiden). */
static void FlatQuadSpread(float *v)
{
  float mnx = v[0], mxx = v[0], mny = v[1], mxy = v[1];
  int k;
  for (k = 1; k < 4; k++) {
    if (v[k * 2] < mnx) mnx = v[k * 2];
    if (v[k * 2] > mxx) mxx = v[k * 2];
    if (v[k * 2 + 1] < mny) mny = v[k * 2 + 1];
    if (v[k * 2 + 1] > mxy) mxy = v[k * 2 + 1];
  }
  if (mxy - mny <= 1.0f && mxx - mnx >= 2.0f) {
    const int ab_top = (v[1] + v[3]) <= (v[5] + v[7]);
    v[1] = v[3] = ab_top ? mny : mxy + 1.0f;
    v[5] = v[7] = ab_top ? mxy + 1.0f : mny;
  } else if (mxx - mnx <= 1.0f && mxy - mny >= 2.0f) {
    const int ad_left = (v[0] + v[6]) <= (v[2] + v[4]);
    v[0] = v[6] = ad_left ? mnx : mxx + 1.0f;
    v[2] = v[4] = ad_left ? mxx + 1.0f : mnx;
  }
}

void VIDOGLVdp1DistortedSpriteDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer)
{
   vdp1cmd_struct cmd;
   YglSprite sprite;
   YglTexture texture;
   YglCache cash;
   u32 tmp;
   u16 CMDPMOD;
   u16 color2;
   int i;
   float col[4*4];
   int isSquare;
   

   Vdp1ReadCommand(&cmd, Vdp1Regs->addr, Vdp1Ram);
   sprite.blendmode=0;
   sprite.linescreen = 0; 
   sprite.dst = 1;
   sprite.w = ((cmd.CMDSIZE >> 8) & 0x3F) * 8;
   sprite.h = cmd.CMDSIZE & 0xFF;
   sprite.cor = 0;
   sprite.cog = 0;
   sprite.cob = 0;

   sprite.flip = (cmd.CMDCTRL & 0x30) >> 4;

   if ((cmd.CMDYA & 0x800)) cmd.CMDYA |= 0xF800; else cmd.CMDYA &= ~(0xF800);
   if ((cmd.CMDYC & 0x800)) cmd.CMDYC |= 0xF800; else cmd.CMDYC &= ~(0xF800);
   if ((cmd.CMDYB & 0x800)) cmd.CMDYB |= 0xF800; else cmd.CMDYB &= ~(0xF800);
   if ((cmd.CMDYD & 0x800)) cmd.CMDYD |= 0xF800; else cmd.CMDYD &= ~(0xF800);


   sprite.vertices[0] = (s16)cmd.CMDXA;
   sprite.vertices[1] = (s16)cmd.CMDYA;
   sprite.vertices[2] = (s16)cmd.CMDXB;
   sprite.vertices[3] = (s16)cmd.CMDYB;
   sprite.vertices[4] = (s16)cmd.CMDXC;
   sprite.vertices[5] = (s16)cmd.CMDYC;
   sprite.vertices[6] = (s16)cmd.CMDXD;
   sprite.vertices[7] = (s16)cmd.CMDYD;

   isSquare = 1;
   for (i = 0; i < 3; i++){
	   float dx = sprite.vertices[((i + 1) << 1) + 0] - sprite.vertices[((i + 0) << 1) + 0];
	   float dy = sprite.vertices[((i + 1) << 1) + 1] - sprite.vertices[((i + 0) << 1) + 1];
	   float d2x = sprite.vertices[(((i + 2)&0x3) << 1) + 0] - sprite.vertices[((i + 1) << 1) + 0];
	   float d2y = sprite.vertices[(((i + 2)&0x3) << 1) + 1] - sprite.vertices[((i + 1) << 1) + 1];
	   float dot = dx*d2x + dy*d2y;
	   if (dot >= EPSILON || dot <= -EPSILON){
		   isSquare = 0;
		   break;
	   }
   }
   if (isSquare){
	   float minx;
	   float miny;
	   int lt_index;
	   
	   sprite.dst = 0;

	   // find upper left opsition
	   minx = 65535.0f;
	   miny = 65535.0f;
	   lt_index = -1;
	   for( i = 0; i < 4; i++){
		   if (sprite.vertices[(i << 1) + 0] <= minx && sprite.vertices[(i << 1) + 1] <= miny){
			   minx = sprite.vertices[(i << 1) + 0];
			   miny = sprite.vertices[(i << 1) + 1];
			   lt_index = i;
		   }
	   }

	   for (i = 0; i < 4; i++){
		   if (i != lt_index){
			   float nx;
			   float ny;
			   // vectorize
			   float dx = sprite.vertices[(i << 1) + 0] - sprite.vertices[((lt_index) << 1) + 0];
			   float dy = sprite.vertices[(i << 1) + 1] - sprite.vertices[((lt_index) << 1) + 1];

			   // normalize
			   float len = fabsf(sqrtf(dx*dx + dy*dy));
			   if (len <= EPSILON){
				   continue;
			   }
			   nx = dx / len;
			   ny = dy / len;
			   if (nx >= EPSILON) nx = 1.0f; else nx = 0.0f;
			   if (ny >= EPSILON) ny = 1.0f; else ny = 0.0f;

			   // expand vertex
			   sprite.vertices[(i << 1) + 0] += nx;
			   sprite.vertices[(i << 1) + 1] += ny;
		   }
	   }
   }

   if (!isSquare) FlatQuadSpread(sprite.vertices);   /* [yabause] */
   if (!isSquare) ThinQuadWiden(sprite.vertices);   /* [yabause] */
   if (!isSquare) PolySeamOutset(sprite.vertices);   /* [yabause] */
   sprite.vertices[0] = (sprite.vertices[0] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[1] = (sprite.vertices[1] + Vdp1Regs->localY) * vdp1hratio;
   sprite.vertices[2] = (sprite.vertices[2] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[3] = (sprite.vertices[3] + Vdp1Regs->localY) * vdp1hratio;
   sprite.vertices[4] = (sprite.vertices[4] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[5] = (sprite.vertices[5] + Vdp1Regs->localY) * vdp1hratio;
   sprite.vertices[6] = (sprite.vertices[6] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[7] = (sprite.vertices[7] + Vdp1Regs->localY) * vdp1hratio;


   tmp = cmd.CMDSRCA;

   tmp <<= 16;
   tmp |= cmd.CMDCOLR;

   CMDPMOD = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x4);
   
   sprite.priority = 8;
   
   sprite.uclipmode=(CMDPMOD>>9)&0x03;
   
   // Half trans parent to VDP1 Framebuffer
   if( (CMDPMOD & 0x3)==0x03 || (CMDPMOD & 0x100) )
   {
      tmp |= 0x00010000;
      sprite.blendmode = 0x80;
   }   
   /* [yabause] shadow (colour calculation 1): the sprite gives only its shape, the VDP1 halves the drawn
      frame buffer pixels under it and leaves the empty ones (Mednafen vdp1_common.h). Drawn with its
      program (ygles.c); Duke Nukem 3D showed the texture of its shadows, beige with a red circle, on the
      floor and under the status bar */
   else if ((CMDPMOD & 0x7) == 0x1)
      sprite.blendmode = 0x40;

   // MSB
   if((CMDPMOD & 0x8000) != 0)
   {
      tmp |= 0x00020000;
   }
   
   // Check if the Gouraud shading bit is set and the color mode is RGB
   if ( (CMDPMOD & 4) )
   {
      for (i=0; i<4; i++)
      {
         color2 = T1ReadWord(Vdp1Ram, (T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1C) << 3) + (i << 1));
         col[(i << 2) + 0] = (float)((color2 & 0x001F))/(float)(0x1F)-0.5f;
         col[(i << 2) + 1] = (float)((color2 & 0x03E0)>>5)/(float)(0x1F)-0.5f;
         col[(i << 2) + 2] = (float)((color2 & 0x7C00)>>10)/(float)(0x1F)-0.5f;
         col[(i << 2) + 3] = 1.0f;
      }
     
         if (Vdp1GpuTex(&cmd, &sprite, col)) return;   /* [yabause] decoded on the GPU */
      if (1 == YglIsCached(tmp,&cash) )
      {
	      YglCacheQuadGrowShading(&sprite, col,&cash);
          return;
      }

		YglQuadGrowShading(&sprite, &texture,col,&cash);
		YglCacheAdd(tmp,&cash);
		Vdp1ReadTexture(&cmd, &sprite, &texture);
		return;
   }
   else // No Gouraud shading, use same color for all 4 vertices
   {
         if (Vdp1GpuTex(&cmd, &sprite, NULL)) return;   /* [yabause] decoded on the GPU */
		if (1 == YglIsCached(tmp,&cash) )
        {
			YglCacheQuadGrowShading(&sprite, NULL,&cash);
			return;
		}
		YglQuadGrowShading(&sprite, &texture,NULL,&cash);
		YglCacheAdd(tmp,&cash);
		Vdp1ReadTexture(&cmd, &sprite, &texture);
   }
   
   return ;
}

//////////////////////////////////////////////////////////////////////////////

#define IS_MESH(a) (a&0x100)
#define IS_GLOWSHADING(a) (a&0x04)
#define IS_REPLACE(a) ((a&0x03)==0x00)
#define IS_DONOT_DRAW_OR_SHADOW(a) ((a&0x03)==0x01)
#define IS_HALF_LUMINANCE(a)   ((a&0x03)==0x02)
#define IS_REPLACE_OR_HALF_TRANSPARENT(a) ((a&0x03)==0x03)


void VIDOGLVdp1PolygonDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer)
{
   u16 color;
   u16 rawcolor;   /* [yabause] CMDCOLR as written to the frame buffer (Vdp1PolyColorTransparent) */
   u16 CMDPMOD;
   u8 alpha;
   YglSprite sprite;
   YglTexture texture;
   u16 color2;
   int i;
   float col[4*4];
   int gouraud=0;
   int priority;
   short CMDYA;
   short CMDYB;
   short CMDYC;
   short CMDYD;
   int isSquare;

   vdp1cmd_struct cmd;

   sprite.linescreen = 0;

   Vdp1ReadCommand(&cmd, Vdp1Regs->addr, Vdp1Ram);

   CMDYA = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0xE);
   CMDYB = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x12);
   CMDYC = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x16);
   CMDYD = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1A);
   
   if ((CMDYA & 0x800)) CMDYA |= 0xF800; else CMDYA &= ~(0xF800);
   if ((CMDYC & 0x800)) CMDYC |= 0xF800; else CMDYC &= ~(0xF800);
   if ((CMDYB & 0x800)) CMDYB |= 0xF800; else CMDYB &= ~(0xF800);
   if ((CMDYD & 0x800)) CMDYD |= 0xF800; else CMDYD &= ~(0xF800);

   sprite.blendmode = 0;
   sprite.dst = 0;


   sprite.vertices[0] = (s16)cmd.CMDXA;
   sprite.vertices[1] = (s16)cmd.CMDYA;
   sprite.vertices[2] = (s16)cmd.CMDXB;
   sprite.vertices[3] = (s16)cmd.CMDYB;
   sprite.vertices[4] = (s16)cmd.CMDXC;
   sprite.vertices[5] = (s16)cmd.CMDYC;
   sprite.vertices[6] = (s16)cmd.CMDXD;
   sprite.vertices[7] = (s16)cmd.CMDYD;

   isSquare = 1;
   for (i = 0; i < 3; i++){
	   float dx = sprite.vertices[((i + 1) << 1) + 0] - sprite.vertices[((i + 0) << 1) + 0];
	   float dy = sprite.vertices[((i + 1) << 1) + 1] - sprite.vertices[((i + 0) << 1) + 1];
	   float d2x = sprite.vertices[(((i + 2) & 0x3) << 1) + 0] - sprite.vertices[((i + 1) << 1) + 0];
	   float d2y = sprite.vertices[(((i + 2) & 0x3) << 1) + 1] - sprite.vertices[((i + 1) << 1) + 1];
	   float dot = dx*d2x + dy*d2y;
	   if (dot >= EPSILON || dot <= -EPSILON){
		   isSquare = 0;
		   break;
	   }
   }
   if (isSquare){
	   // find upper left opsition
	   float minx = 65535.0f;
	   float miny = 65535.0f;
	   int lt_index = -1;

	   sprite.dst = 0;

	   for (i = 0; i < 4; i++){
		   if (sprite.vertices[(i << 1) + 0] <= minx && sprite.vertices[(i << 1) + 1] <= miny){
			   minx = sprite.vertices[(i << 1) + 0];
			   miny = sprite.vertices[(i << 1) + 1];
			   lt_index = i;
		   }
	   }

	   for (i = 0; i < 4; i++){
		   if (i != lt_index){
			   // vectorize
			   float dx = sprite.vertices[(i << 1) + 0] - sprite.vertices[((lt_index) << 1) + 0];
			   float dy = sprite.vertices[(i << 1) + 1] - sprite.vertices[((lt_index) << 1) + 1];
			   float nx;
			   float ny;

			   // normalize
			   float len = fabsf(sqrtf(dx*dx + dy*dy));
			   if (len <= EPSILON){
				   continue;
			   }
			   nx = dx / len;
			   ny = dy / len;
			   if (nx >= EPSILON) nx = 1.0f; else nx = 0.0f;
			   if (ny >= EPSILON) ny = 1.0f; else ny = 0.0f;

			   // expand vertex
			   sprite.vertices[(i << 1) + 0] += nx;
			   sprite.vertices[(i << 1) + 1] += ny;
		   }
	   }
   }

   // Line Polygon
   if ( (sprite.vertices[1] == sprite.vertices[3]) &&
	   (sprite.vertices[3]  == sprite.vertices[5]) &&
	   (sprite.vertices[5]  == sprite.vertices[7])) {
	   sprite.vertices[5] += 1;
	   sprite.vertices[7] += 1;
   }

   if (!isSquare) FlatQuadSpread(sprite.vertices);   /* [yabause] */
   if (!isSquare) ThinQuadWiden(sprite.vertices);   /* [yabause] */
   if (!isSquare) PolySeamOutset(sprite.vertices);   /* [yabause] */
   sprite.vertices[0] = (sprite.vertices[0] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[1] = (sprite.vertices[1] + Vdp1Regs->localY) * vdp1hratio;
   sprite.vertices[2] = (sprite.vertices[2] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[3] = (sprite.vertices[3] + Vdp1Regs->localY) * vdp1hratio;
   sprite.vertices[4] = (sprite.vertices[4] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[5] = (sprite.vertices[5] + Vdp1Regs->localY) * vdp1hratio;
   sprite.vertices[6] = (sprite.vertices[6] + Vdp1Regs->localX) * vdp1wratio;
   sprite.vertices[7] = (sprite.vertices[7] + Vdp1Regs->localY) * vdp1hratio;

   color = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x6);
   rawcolor = color;
   CMDPMOD = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x4);
   sprite.uclipmode = (CMDPMOD >> 9) & 0x03;
   
 
   // Half trans parent to VDP1 Framebuffer
   if( (CMDPMOD & 0x3)==0x03 || (CMDPMOD & 0x100) )
   {
	   sprite.blendmode = 0x80;
   }   

   // Check if the Gouraud shading bit is set and the color mode is RGB
   if( (CMDPMOD & 4) )
   {
      for (i=0; i<4; i++)
      {
         color2 = T1ReadWord(Vdp1Ram, (T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1C) << 3) + (i << 1));
         col[(i << 2) + 0] = (float)((color2 & 0x001F))/(float)(0x1F)-0.5f;
         col[(i << 2) + 1] = (float)((color2 & 0x03E0)>>5)/(float)(0x1F)-0.5f;
         col[(i << 2) + 2] = (float)((color2 & 0x7C00)>>10)/(float)(0x1F)-0.5f;
         col[(i << 2) + 3] = 1.0f;
      }
      gouraud = 1;
   }

   if (color & 0x8000)
      priority = Vdp2Regs->PRISA & 0x7;
   else
   {
      int shadow, colorcalc;
      priority = 0;  // Avoid compiler warning
      Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &color, &shadow, &yglm_normalshadow, &priority, &colorcalc);
#ifdef WORDS_BIGENDIAN
      priority = ((u8 *)&Vdp2Regs->PRISA)[priority^1] & 0x7;
#else
      priority = ((u8 *)&Vdp2Regs->PRISA)[priority] & 0x7;
#endif
   }

  
   sprite.priority = 8;
   sprite.w = 1;
   sprite.h = 1;
   sprite.flip = 0;
   sprite.cor = 0x00;
   sprite.cog = 0x00;
   sprite.cob = 0x00;


   
   /* [yabause] 0x8000 is black in RGB mode (SPCTL SPCLMD), not transparent: the windows
      and the shadow of the cars in Sega Rally are black polygons (the shadow with mesh) */
   if (Vdp1PolyColorTransparent(rawcolor) || (rawcolor == 0x8000 && !(Vdp2Regs->SPCTL & 0x20)))
   {
	  YglQuad(&sprite, &texture, NULL);
      alpha = 0;   
      priority = 0;
	  *texture.textdata = 0;
	  return;
   }


   alpha = 0xF8;
   if (gouraud == 1)
   {
	   YglQuadGrowShading(&sprite, &texture, col, NULL);
   }
   else{
	   YglQuadGrowShading(&sprite, &texture, NULL, NULL);
   }

   if (IS_REPLACE(CMDPMOD)){
	   alpha = 0xF8;
   }
   else if (IS_DONOT_DRAW_OR_SHADOW(CMDPMOD)){
	   alpha = 0x00;
   }
   else if (IS_HALF_LUMINANCE(CMDPMOD)){
	   alpha = 0xF8;
	   
   }
   else if (IS_REPLACE_OR_HALF_TRANSPARENT(CMDPMOD)){
	   alpha = 0x80;
   }
   
   if (IS_MESH(CMDPMOD)){
	   alpha = 0x80;
   }



   if (Vdp2Regs->SDCTL & 0x100 ){
   }
   
   /*
   if( (CMDPMOD & 0x100) || (CMDPMOD & 0x7) == 0x3)
   {
      alpha = 0x80;
   }
   */

   
   alpha |= priority;
   if (color & 0x8000){
	   *texture.textdata = SAT2YAB1(alpha, color);
   }else{
	   *texture.textdata = Vdp1ReadPolygonColor(&cmd);
   }
}

//////////////////////////////////////////////////////////////////////////////


static void  makeLinePolygon(s16 *v1, s16 *v2, float *outv){
	float dx;
	float dy;
	float len;
	float nx;
	float ny;
	float ex;
	float ey;
	float offset;

	if (v1[0] == v2[0] && v1[1] == v2[1]){
		outv[0] = v1[0];
		outv[1] = v1[1];
		outv[2] = v2[0];
		outv[3] = v2[1];
		outv[4] = v2[0];
		outv[5] = v2[1];
		outv[6] = v1[0];
		outv[7] = v1[1];
		return;
	}

	// vectorize;
	dx = v2[0] - v1[0];
	dy = v2[1] - v1[1];

	// normalize
	len = fabs( sqrtf((dx*dx) + (dy*dy)) );
	if (len < EPSILON ){
		// fail;
		outv[0] = v1[0];
		outv[1] = v1[1];
		outv[2] = v2[0];
		outv[3] = v2[1];
		outv[4] = v2[0];
		outv[5] = v2[1];
		outv[6] = v1[0];
		outv[7] = v1[1];
		return;
	}

	nx = dx / len;
	ny = dy / len;

	// turn
	dx = ny  * 0.5f;
	dy = -nx * 0.5f;

	// extend
	ex = nx * 0.5f;
	ey = ny * 0.5f;

	// offset
	offset = 0.5f;

	// triangle
	outv[0] = v1[0] - ex - dx + offset;
	outv[1] = v1[1] - ey - dy + offset;
	outv[2] = v1[0] - ex + dx + offset;
	outv[3] = v1[1] - ey + dy + offset;
	outv[4] = v2[0] + ex + dx + offset;
	outv[5] = v2[1] + ey + dy + offset;
	outv[6] = v2[0] + ex - dx + offset;
	outv[7] = v2[1] + ey - dy + offset;


}

void VIDOGLVdp1PolylineDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer)
{
   s16 v[8];
   float line_poygon[8];
   u16 color;
   u16 rawcolor;   /* [yabause] CMDCOLR as written to the frame buffer (Vdp1PolyColorTransparent) */
   u16 CMDPMOD;
   u8 alpha;
   YglSprite polygon;
   YglTexture texture;
   YglCache c;
   int priority;
   vdp1cmd_struct cmd;
   float col[4 * 4];
   float linecol[4 * 4];
   int gouraud = 0;
   u16 color2;

   polygon.blendmode=0;   
   polygon.linescreen = 0;
   polygon.dst = 0;
   v[0] = Vdp1Regs->localX + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x0C));
   v[1] = Vdp1Regs->localY + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x0E));
   v[2] = Vdp1Regs->localX + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x10));
   v[3] = Vdp1Regs->localY + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x12));
   v[4] = Vdp1Regs->localX + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x14));
   v[5] = Vdp1Regs->localY + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x16));
   v[6] = Vdp1Regs->localX + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x18));
   v[7] = Vdp1Regs->localY + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1A));

   color = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x6);
   rawcolor = color;
   CMDPMOD = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x4);
   polygon.uclipmode=(CMDPMOD>>9)&0x03;
   

   // Half trans parent to VDP1 Framebuffer
   if( (CMDPMOD & 0x3)==0x03 || (CMDPMOD & 0x100) )
   {
      polygon.blendmode = 0x80;
   }     
      
   if (color & 0x8000)
      priority = Vdp2Regs->PRISA & 0x7;
   else
   {
      int shadow, colorcalc;

      priority = 0;  // Avoid compiler warning
      Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &color, &shadow, &yglm_normalshadow, &priority, &colorcalc);
#ifdef WORDS_BIGENDIAN
      priority = ((u8 *)&Vdp2Regs->PRISA)[priority^1] & 0x7;
#else
      priority = ((u8 *)&Vdp2Regs->PRISA)[priority] & 0x7;
#endif
   }
   
   polygon.priority = 8;
   polygon.w = 1;
   polygon.h = 1;
   polygon.flip = 0;

   if ((CMDPMOD & 4))
   {
	   int i;
	   for (i = 0; i<4; i++)
	   {
		   color2 = T1ReadWord(Vdp1Ram, (T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1C) << 3) + (i << 1));
		   col[(i << 2) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
		   col[(i << 2) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
		   col[(i << 2) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
		   col[(i << 2) + 3] = 1.0f;
	   }
	   gouraud = 1;
   }

   makeLinePolygon(&v[0], &v[2], line_poygon);
   polygon.vertices[0] = line_poygon[0] * vdp1wratio;
   polygon.vertices[1] = line_poygon[1] * vdp1hratio;
   polygon.vertices[2] = line_poygon[2] * vdp1wratio;
   polygon.vertices[3] = line_poygon[3] * vdp1hratio;
   polygon.vertices[4] = line_poygon[4] * vdp1wratio;
   polygon.vertices[5] = line_poygon[5] * vdp1hratio;
   polygon.vertices[6] = line_poygon[6] * vdp1wratio;
   polygon.vertices[7] = line_poygon[7] * vdp1hratio;

   if (gouraud){
	   linecol[0] = col[(0 << 2) + 0];
	   linecol[1] = col[(0 << 2) + 1];
	   linecol[2] = col[(0 << 2) + 2];
	   linecol[3] = col[(0 << 2) + 3];
	   linecol[4] = col[(0 << 2) + 0];
	   linecol[5] = col[(0 << 2) + 1];
	   linecol[6] = col[(0 << 2) + 2];
	   linecol[7] = col[(0 << 2) + 3];
	   linecol[8] = col[(1 << 2) + 0];
	   linecol[9] = col[(1 << 2) + 1];
	   linecol[10] = col[(1 << 2) + 2];
	   linecol[11] = col[(1 << 2) + 3];
	   linecol[12] = col[(1 << 2) + 0];
	   linecol[13] = col[(1 << 2) + 1];
	   linecol[14] = col[(1 << 2) + 2];
	   linecol[15] = col[(1 << 2) + 3];
	   YglQuadGrowShading(&polygon, &texture, linecol, &c);
   }
   else{
	   YglQuadGrowShading(&polygon, &texture, NULL, &c);
   }

   if (Vdp1PolyColorTransparent(rawcolor))   /* [yabause] the whole word, not the colour code */
   {
	   alpha = 0;
	   priority = 0;
   }
   else{
	   alpha = 0xF8;
	   if (CMDPMOD & 0x100)
	   {
		   alpha = 0x80;
	   }
   }

   alpha |= priority;

   if (color & 0x8000)
	   *texture.textdata = SAT2YAB1(alpha, color);
   else{
      Vdp1ReadCommand(&cmd, Vdp1Regs->addr, Vdp1Ram);
	   *texture.textdata = Vdp1ReadPolygonColor(&cmd);
   }

   makeLinePolygon(&v[2], &v[4], line_poygon);
   polygon.vertices[0] = line_poygon[0] * vdp1wratio;
   polygon.vertices[1] = line_poygon[1] * vdp1hratio;
   polygon.vertices[2] = line_poygon[2] * vdp1wratio;
   polygon.vertices[3] = line_poygon[3] * vdp1hratio;
   polygon.vertices[4] = line_poygon[4] * vdp1wratio;
   polygon.vertices[5] = line_poygon[5] * vdp1hratio;
   polygon.vertices[6] = line_poygon[6] * vdp1wratio;
   polygon.vertices[7] = line_poygon[7] * vdp1hratio;
   if (gouraud){
	   linecol[0] = col[(1 << 2) + 0];
	   linecol[1] = col[(1 << 2) + 1];
	   linecol[2] = col[(1 << 2) + 2];
	   linecol[3] = col[(1 << 2) + 3];

	   linecol[4] = col[(1 << 2) + 0];
	   linecol[5] = col[(1 << 2) + 1];
	   linecol[6] = col[(1 << 2) + 2];
	   linecol[7] = col[(1 << 2) + 3];
	   
	   linecol[8]  = col[(2 << 2) + 0];
	   linecol[9]  = col[(2 << 2) + 1];
	   linecol[10] = col[(2 << 2) + 2];
	   linecol[11] = col[(2 << 2) + 3];
	   
	   linecol[12] = col[(2 << 2) + 0];
	   linecol[13] = col[(2 << 2) + 1];
	   linecol[14] = col[(2 << 2) + 2];
	   linecol[15] = col[(2 << 2) + 3];
	   
	   YglCacheQuadGrowShading(&polygon, linecol, &c);
   }
   else{
	   YglCacheQuadGrowShading(&polygon, NULL, &c);
   }

   makeLinePolygon(&v[4], &v[6], line_poygon);
   polygon.vertices[0] = line_poygon[0] * vdp1wratio;
   polygon.vertices[1] = line_poygon[1] * vdp1hratio;
   polygon.vertices[2] = line_poygon[2] * vdp1wratio;
   polygon.vertices[3] = line_poygon[3] * vdp1hratio;
   polygon.vertices[4] = line_poygon[4] * vdp1wratio;
   polygon.vertices[5] = line_poygon[5] * vdp1hratio;
   polygon.vertices[6] = line_poygon[6] * vdp1wratio;
   polygon.vertices[7] = line_poygon[7] * vdp1hratio;
   if (gouraud){
	   linecol[0] = col[(2 << 2) + 0];
	   linecol[1] = col[(2 << 2) + 1];
	   linecol[2] = col[(2 << 2) + 2];
	   linecol[3] = col[(2 << 2) + 3];
	   linecol[4] = col[(2 << 2) + 0];
	   linecol[5] = col[(2 << 2) + 1];
	   linecol[6] = col[(2 << 2) + 2];
	   linecol[7] = col[(2 << 2) + 3];
	   linecol[8] = col[(3 << 2) + 0];
	   linecol[9] = col[(3 << 2) + 1];
	   linecol[10] = col[(3 << 2) + 2];
	   linecol[11] = col[(3 << 2) + 3];
	   linecol[12] = col[(3 << 2) + 0];
	   linecol[13] = col[(3 << 2) + 1];
	   linecol[14] = col[(3 << 2) + 2];
	   linecol[15] = col[(3 << 2) + 3];
	   YglCacheQuadGrowShading(&polygon, linecol, &c);
   }
   else{
	   YglCacheQuadGrowShading(&polygon, NULL, &c);
   }


   if ( !(v[6] == v[0] && v[7] == v[1]) ){
	   makeLinePolygon(&v[6], &v[0], line_poygon);
	   polygon.vertices[0] = line_poygon[0] * vdp1wratio;
	   polygon.vertices[1] = line_poygon[1] * vdp1hratio;
	   polygon.vertices[2] = line_poygon[2] * vdp1wratio;
	   polygon.vertices[3] = line_poygon[3] * vdp1hratio;
	   polygon.vertices[4] = line_poygon[4] * vdp1wratio;
	   polygon.vertices[5] = line_poygon[5] * vdp1hratio;
	   polygon.vertices[6] = line_poygon[6] * vdp1wratio;
	   polygon.vertices[7] = line_poygon[7] * vdp1hratio;
	   if (gouraud){
		   linecol[0] = col[(3 << 2) + 0];
		   linecol[1] = col[(3 << 2) + 1];
		   linecol[2] = col[(3 << 2) + 2];
		   linecol[3] = col[(3 << 2) + 3];
		   linecol[4] = col[(3 << 2) + 0];
		   linecol[5] = col[(3 << 2) + 1];
		   linecol[6] = col[(3 << 2) + 2];
		   linecol[7] = col[(3 << 2) + 3];
		   linecol[8] = col[(0 << 2) + 0];
		   linecol[9] = col[(0 << 2) + 1];
		   linecol[10] = col[(0 << 2) + 2];
		   linecol[11] = col[(0 << 2) + 3];
		   linecol[12] = col[(0 << 2) + 0];
		   linecol[13] = col[(0 << 2) + 1];
		   linecol[14] = col[(0 << 2) + 2];
		   linecol[15] = col[(0 << 2) + 3];
		   YglCacheQuadGrowShading(&polygon, linecol, &c);
	   }
	   else{
		   YglCacheQuadGrowShading(&polygon, NULL, &c);
	   }
   }


}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp1LineDraw(u8 * ram, Vdp1 * regs, u8* back_framebuffer)
{
   s16 v[4];
   u16 color;
   u16 rawcolor;   /* [yabause] CMDCOLR as written to the frame buffer (Vdp1PolyColorTransparent) */
   u16 CMDPMOD;
   u8 alpha;
   YglSprite polygon;
   YglTexture texture;
   int priority;
   float line_poygon[8];
   vdp1cmd_struct cmd;
   float col[4 * 2];
   int gouraud = 0;
   u16 color2;

   polygon.blendmode=0;
   polygon.linescreen = 0;
   polygon.dst = 0;
   v[0] = Vdp1Regs->localX + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x0C));
   v[1] = Vdp1Regs->localY + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x0E));
   v[2] = Vdp1Regs->localX + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x10));
   v[3] = Vdp1Regs->localY + VDP1_COORD13(T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x12));

   color = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x6);
   rawcolor = color;
   CMDPMOD = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x4);
   polygon.uclipmode=(CMDPMOD>>9)&0x03;

   // Half trans parent to VDP1 Framebuffer
   if( (CMDPMOD & 0x3)==0x03 || (CMDPMOD & 0x100) )
   {
      polygon.blendmode = 0x80;
   }  

   if (color & 0x8000)
      priority = Vdp2Regs->PRISA & 0x7;
   else
   {
      int shadow, colorcalc;

      priority = 0;  // Avoid compiler warning
      Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &color, &shadow, &yglm_normalshadow, &priority, &colorcalc);
#ifdef WORDS_BIGENDIAN
      priority = ((u8 *)&Vdp2Regs->PRISA)[priority^1] & 0x7;
#else
      priority = ((u8 *)&Vdp2Regs->PRISA)[priority] & 0x7;
#endif
   }
   
   polygon.priority = 8;

   // Check if the Gouraud shading bit is set and the color mode is RGB
   if ((CMDPMOD & 4))
   {
	   int i;
	   for (i = 0; i<2; i++)
	   {
		   color2 = T1ReadWord(Vdp1Ram, (T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x1C) << 3) + (i << 1));
		   col[(i << 2) + 0] = (float)((color2 & 0x001F)) / (float)(0x1F) - 0.5f;
		   col[(i << 2) + 1] = (float)((color2 & 0x03E0) >> 5) / (float)(0x1F) - 0.5f;
		   col[(i << 2) + 2] = (float)((color2 & 0x7C00) >> 10) / (float)(0x1F) - 0.5f;
		   col[(i << 2) + 3] = 1.0f;
	   }
	   gouraud = 1;
   }


   makeLinePolygon(&v[0], &v[2], line_poygon);
   polygon.vertices[0] = line_poygon[0] * vdp1wratio;
   polygon.vertices[1] = line_poygon[1] * vdp1hratio;
   polygon.vertices[2] = line_poygon[2] * vdp1wratio;
   polygon.vertices[3] = line_poygon[3] * vdp1hratio;
   polygon.vertices[4] = line_poygon[4] * vdp1wratio;
   polygon.vertices[5] = line_poygon[5] * vdp1hratio;
   polygon.vertices[6] = line_poygon[6] * vdp1wratio;
   polygon.vertices[7] = line_poygon[7] * vdp1hratio;

   polygon.w = 1;
   polygon.h = 1;
   polygon.flip = 0;

   if (gouraud == 1){
	   /* [yabause] 4 vertex colours as the polyline: A, A, B, B (makeLinePolygon: two at each end). col
	      holds only A and B; YglQuadGrowShading read colours 2 and 3 past its end (stack garbage: white
	      on the Xbox 360, red on PC; Tomb Raider health bar) */
	   float linecol[4 * 4];
	   int k;
	   for (k = 0; k < 4; k++)
	   {
	      linecol[k] = col[k];
	      linecol[4 + k] = col[k];
	      linecol[8 + k] = col[4 + k];
	      linecol[12 + k] = col[4 + k];
	   }
	   YglQuadGrowShading(&polygon, &texture, linecol, NULL);
   }
   else{
	   YglQuadGrowShading(&polygon, &texture, NULL, NULL);
   }
   
   if (Vdp1PolyColorTransparent(rawcolor))   /* [yabause] the whole word, not the colour code */
   {
      alpha = 0;  
      priority = 0;
   }else{
      alpha = 0xF8;
      if (CMDPMOD & 0x100)
      {
         alpha = 0x80;
      }
   }
   alpha |= priority;
   


   if (color & 0x8000)
      *texture.textdata = SAT2YAB1(alpha,color);
   else{
      Vdp1ReadCommand(&cmd, Vdp1Regs->addr, Vdp1Ram);
	   *texture.textdata = Vdp1ReadPolygonColor(&cmd);
   }
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp1UserClipping(u8 * ram, Vdp1 * regs)
{
   Vdp1Regs->userclipX1 = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0xC);
   Vdp1Regs->userclipY1 = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0xE);
   Vdp1Regs->userclipX2 = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x14);
   Vdp1Regs->userclipY2 = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x16);
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp1SystemClipping(u8 * ram, Vdp1 * regs)
{
   Vdp1Regs->systemclipX1 = 0;
   Vdp1Regs->systemclipY1 = 0;
   Vdp1Regs->systemclipX2 = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x14);
   Vdp1Regs->systemclipY2 = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0x16);
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp1LocalCoordinate(u8 * ram, Vdp1 * regs)
{
   Vdp1Regs->localX = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0xC);
   Vdp1Regs->localY = T1ReadWord(Vdp1Ram, Vdp1Regs->addr + 0xE);
}

//////////////////////////////////////////////////////////////////////////////

int VIDOGLVdp2Reset(void)
{
   return 0;
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp2DrawStart(void)
{
   YglReset();
   YglCacheReset();
}

//////////////////////////////////////////////////////////////////////////////

static void YglDrawBackLines(void);   /* [yabause] below */
void VIDOGLVdp2DrawEnd(void)
{
   YglV1Recolor(0);   /* [yabause] the VDP1 picture on screen, if its colours changed */
   YglDrawBackLines();   /* [yabause] per-line back screen */
   Vdp1SpriteColorOffset();   /* [yabause] the sprite colour offset of this frame, also without VDP1 drawing */
   YPERF_PUSH(YPERF_YR2);
   YglRender();
   YPERF_POP();
   /* It would be better to reset manualchange in a Vdp1SwapFrameBuffer
   function that would be called here and during a manual change */
   //Vdp1External.manualchange = 0;
}

//////////////////////////////////////////////////////////////////////////////


   
/* [yabause] Per-line back screen, drawn as the first quad of priority 1 (under every layer; level 0 sits on
   the near plane and is clipped), textured with one texel per line. It is drawn from VIDOGLVdp2DrawEnd,
   right before YglRender uploads the texture atlas, from the line colours kept by Vdp2DrawBackScreen. */
static u16 yglm_back_lines[512];
static int yglm_back_n = 0;
static s32 yglm_back_cor, yglm_back_cog, yglm_back_cob;
static void YglDrawBackLines(void)
{
   vdp2draw_struct info = { 0 };
   YglTexture texture;
   YglCache c;
   int y;
   if (yglm_back_n <= 0 || vdp2width <= 0)
      return;
   if (YglTM->texture == NULL)
   {
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
      glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
      YglTM->texture = (unsigned int*)glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, 2048 * 1024 * 4, GL_MAP_WRITE_BIT);
      if (YglTM->texture == NULL)
      {
         yglm_back_n = 0;
         return;
      }
   }
   info.priority = 1;
   info.cellw = 1;
   info.cellh = yglm_back_n;
   info.alpha = 0xFF;
   info.cor = yglm_back_cor;
   info.cog = yglm_back_cog;
   info.cob = yglm_back_cob;
   info.vertices[0] = 0.0f;              info.vertices[1] = 0.0f;
   info.vertices[2] = (float)vdp2width;  info.vertices[3] = 0.0f;
   info.vertices[4] = (float)vdp2width;  info.vertices[5] = (float)yglm_back_n;
   info.vertices[6] = 0.0f;              info.vertices[7] = (float)yglm_back_n;
   texture.textdata = NULL;   /* YglQuad returns 0 even on success: a NULL texture means no program */
   YglQuad((YglSprite *)&info, &texture, &c);
   if (texture.textdata != NULL)
   {
      for (y = 0; y < yglm_back_n; y++)
      {
         *texture.textdata++ = SAT2YAB1(0xFF, yglm_back_lines[y]);
         texture.textdata += texture.w;
      }
   }
   yglm_back_n = 0;
}

static void Vdp2DrawBackScreen(void)
{
   u32 scrAddr;
   int dot;
  
   static unsigned char lineColors[512 * 3];
   static int line[512*4];

   if (Vdp2Regs->VRSIZE & 0x8000)
	   scrAddr = (((Vdp2Regs->BKTAU & 0x7) << 16) | Vdp2Regs->BKTAL) * 2;
   else
	   scrAddr = (((Vdp2Regs->BKTAU & 0x3) << 16) | Vdp2Regs->BKTAL) * 2;

#if defined(__ANDROID__) || defined(_OGLES3_) || defined(_OGL3_) || defined(YGL_REAL_GL)   /* [yabause] the test harness too */
   dot = T1ReadWord(Vdp2Ram, scrAddr);
   YglSetClearColor(
	   (float)(dot & 0x1F) / (float)(0x1F), 
	   (float)((dot & 0x3E0) >> 5) / (float)(0x1F), 
	   (float)((dot & 0x7C00) >> 10)/ (float)(0x1F)
	   );
   /* [yabause] Per-line back screen (BKTAU bit 15): only the first colour went to the clear colour, so a game
      that paints the sky and the ground with it (Sega Ages OutRun: blue sky, sand) got one colour. When the
      lines differ, their colours are kept here and YglDrawBackLines (VIDOGLVdp2DrawEnd) draws them. */
   yglm_back_n = 0;
   if ((Vdp2Regs->BKTAU & 0x8000) && vdp2height > 0 && vdp2height <= 512 && vdp2width > 0)
   {
      int y, same = 1;
      for (y = 0; y < vdp2height; y++)
      {
         yglm_back_lines[y] = T1ReadWord(Vdp2Ram, (scrAddr + y * 2) & 0x7FFFF);
         if ((int)yglm_back_lines[y] != dot)
            same = 0;
      }
      if (!same)
      {
         vdp2draw_struct info = { 0 };
         ReadVdp2ColorOffset(Vdp2Regs, &info, 0x20);
         yglm_back_cor = info.cor;
         yglm_back_cog = info.cog;
         yglm_back_cob = info.cob;
         yglm_back_n = vdp2height;
      }
   }
#else
   if (Vdp2Regs->BKTAU & 0x8000)
   {
		int y;

      for(y = 0; y < vdp2height; y++)
      {
         dot = T1ReadWord(Vdp2Ram, scrAddr);
         scrAddr += 2;
         
         lineColors[3*y+0] = (dot & 0x1F) << 3;
         lineColors[3*y+1] = (dot & 0x3E0) >> 2;
         lineColors[3*y+2] = (dot & 0x7C00) >> 7;
         line[4*y+0] = 0;
         line[4*y+1] = y;
         line[4*y+2] = vdp2width;
         line[4*y+3] = y;         
      }
      
      glColorPointer(3, GL_UNSIGNED_BYTE, 0, lineColors);
      glEnableClientState(GL_COLOR_ARRAY);
      glVertexPointer(2, GL_INT, 0, line);
      glEnableClientState(GL_VERTEX_ARRAY);
      glDrawArrays(GL_LINES,0,vdp2height*2);
      glDisableClientState(GL_COLOR_ARRAY);      
      glColor3ub(0xFF, 0xFF, 0xFF);
   }
   else
   {
      dot = T1ReadWord(Vdp2Ram, scrAddr);

      glColor3ub((dot & 0x1F) << 3, (dot & 0x3E0) >> 2, (dot & 0x7C00) >> 7);

      line[0] = 0;
      line[1] = 0;
      line[2] = vdp2width;
      line[3] = 0;    
      line[4] = vdp2width;
      line[5] = vdp2height;
      line[6] = 0;
      line[7] = vdp2height;    

      glDisable(GL_TEXTURE_2D);
      glVertexPointer(2, GL_INT, 0, line);
      glEnableClientState(GL_VERTEX_ARRAY);
      glDisableClientState(GL_TEXTURE_COORD_ARRAY);
      glDrawArrays(GL_TRIANGLE_FAN,0,8);
      glColor3ub(0xFF, 0xFF, 0xFF);
      glEnableClientState(GL_TEXTURE_COORD_ARRAY);
   }
#endif
}

//////////////////////////////////////////////////////////////////////////////
// 11.3 Line Color insertion
//  7.1 Line Color Screen
static void Vdp2DrawLineColorScreen(void)
{

  u32 cacheaddr = 0xFFFFFFFF;
  int inc = 0;
  int line_cnt = vdp2height;
  int i;
  u32 * line_pixel_data;
  u32 addr;

  if ( Vdp2Regs->LNCLEN == 0) return;

  line_pixel_data = YglGetLineColorPointer();
  if( line_pixel_data == NULL ){
      return;
  }

  if ((Vdp2Regs->LCTA.part.U & 0x8000)){
    inc = 0x02; // single color
  } else{
    inc = 0x00; // color per line
  }

  addr = (Vdp2Regs->LCTA.all & 0x7FFFF) * 0x2;
  for (i = 0; i < line_cnt; i++){

    u16 LineColorRamAdress = T1ReadWord(Vdp2Ram, addr);
    *(line_pixel_data) = Vdp2ColorRamGetColor(LineColorRamAdress, 0xFF);
    line_pixel_data++;
    addr += inc;
  }

  YglSetLineColor( line_pixel_data, line_cnt );

}

 
//////////////////////////////////////////////////////////////////////////////

/* [yabause] NBG layers in cell mode on the GPU (PG_VDP2_NBGCELL): the parameters of the layer
   for the pixel shader (yglshaderes_hlsl.h) and one quad over the screen, instead of a quad and a
   CPU-decoded texture per pattern (Vdp2DrawMapTest). 0 = not handled here (the CPU path draws
   it): bitmaps, line and vertical cell scroll, per-pattern special priority, special colour
   calculation, additive blending, line colour insertion, interlaced double density. */
#if defined(YGL_REAL_GL)
/* [yabause] test harness: draw the VDP2 screens of the current frame again (front.c FRONT_REDRAW),
   e.g. with the NBG/RBG layers on the CPU, to compare both paths on the same emulated frame */
int yglm_nbg_cpu_override = -1;
void VIDOGLVdp2DrawStart(void);
void VIDOGLVdp2DrawEnd(void);
void VIDOGLVdp2DrawScreens(void);
void YglmHarnessRedraw(int cpu)
{
   yglm_nbg_cpu_override = cpu;
   VIDOGLVdp2DrawStart();
   VIDOGLVdp2DrawScreens();
   VIDOGLVdp2DrawEnd();
   yglm_nbg_cpu_override = -1;
}
#endif
static int yglm_nbg_gpu_enabled(void)
{
#if defined(YGL_REAL_GL)
   extern int yglm_nbg_cpu_override;
   static int e = -1;
   if (yglm_nbg_cpu_override >= 0) return !yglm_nbg_cpu_override;
   if (e < 0) e = getenv("YGLM_NBG_CPU") ? 0 : 1;   /* test harness: compare with the CPU path */
   return e;
#else
   return g_ygl_vdp2_gpu;   /* core option yabasanshiro_vdp2_gpu */
#endif
}

void YuiMsg(const char *format, ...);   /* libretro.c */
static int YglNbgGpu(vdp2draw_struct *info)
{
   float p[64];
   YglSprite s;
   u32 supp;
   int i;

#if defined(YGL_REAL_GL)
   if (getenv("YGLM_NBG_DEBUG")) fprintf(stderr, "nbgchk bmp=%d ls=%d vs=%d sp=%d sc=%d bl=%d lsc=%d h=%d cn=%d inc=%g,%g\n", info->isbitmap, info->islinescroll, info->isverticalscroll, info->specialprimode, info->specialcolormode, info->blendmode, info->linescreen, vdp2height, info->colornumber, info->coordincx, info->coordincy);
#endif
#if YAB_DIAG_ENABLED   /* yab_prof.h */
   {
      /* [yabause] log why a layer stays on the CPU (once per new combination) */
      static u32 seen[8];
      static int nseen = 0;
      /* [yabause] 8 (colour calculation "add") and 20 (more than 256 lines: double-density interlace,
         Sonic Jam, Burning Rangers) are done on the GPU now */
      u32 why = (info->isbitmap ? 1 : 0) | (info->linescreen ? 0x10 : 0) |
                (info->colornumber > 4 ? 0x40 : 0) |
                (info->coordincx <= 0.0f || info->coordincy <= 0.0f ? 0x80 : 0);
      if (why != 0 && yglm_nbg_gpu_enabled())
      {
         int k;
         why |= ((u32)info->priority << 8) | ((u32)info->colornumber << 12) | ((u32)info->islinescroll << 16);
         for (k = 0; k < nseen; k++)
            if (seen[k] == why) break;
         if (k == nseen && nseen < 8)
         {
            seen[nseen++] = why;
            YuiMsg("[ygl] NBG CPU why=%02X pri=%d cn=%d ls=%d (1bmp 2lscr 4vscr 8bl2 10lscreen 20h 40cn 80zoom)\n",
                   why & 0xFF, info->priority, info->colornumber, info->islinescroll);
         }
      }
   }
#endif
   if (!yglm_nbg_gpu_enabled() || info->isbitmap ||
       info->linescreen || info->colornumber > 4 || info->coordincx <= 0.0f ||
       info->coordincy <= 0.0f)
      return 0;

   memset(p, 0, sizeof(p));
   p[0] = (float)info->x;
   p[1] = (float)info->y;
   p[2] = 1.0f / info->coordincx;
   p[3] = 1.0f / info->coordincy;
   p[4] = (float)info->planew;
   p[5] = (float)info->planeh;
   p[6] = (float)info->pagewh;
   p[7] = (float)info->patternwh;
   for (i = 0; i < 4; i++)
   {
      info->PlaneAddr(info, i, Vdp2Regs);
      p[8 + i] = (float)(info->addr & 0x7FFFF);
   }
   p[12] = (float)info->patterndatasize;
   p[13] = (float)info->colornumber;
   p[14] = info->transparencyenable ? 1.0f : 0.0f;
   p[15] = (float)info->alpha / 255.0f;
   supp = info->supplementdata;
   if (info->auxmode == 0)
   {
      p[16] = 1024.0f;
      p[19] = 1.0f;
      if (info->patternwh == 1) { p[17] = 1.0f; p[18] = (float)((supp & 0x1F) << 10); }
      else { p[17] = 4.0f; p[18] = (float)((supp & 0x3) | ((supp & 0x1C) << 10)); }
   }
   else
   {
      p[16] = 4096.0f;
      p[19] = 0.0f;
      if (info->patternwh == 1) { p[17] = 1.0f; p[18] = (float)((supp & 0x1C) << 10); }
      else { p[17] = 4.0f; p[18] = (float)((supp & 0x3) | ((supp & 0x10) << 10)); }
   }
   p[20] = (float)((supp & 0xE0) >> 1);
   p[21] = (float)info->coloroffset;
   p[22] = (Vdp2Regs->VRSIZE & 0x8000) ? 32768.0f : 16384.0f;
   p[23] = 0.0f;
   if (info->islinescroll && info->lineinc > 0)
   {
      /* line scroll table read per pixel row by the shader (as Vdp2GenLineinfo/Vdp2DrawMapPerLine) */
      int bound = 0;
      if (VDPLINE_SY(info->islinescroll)) bound += 4;
      if (VDPLINE_SX(info->islinescroll)) bound += 4;
      if (VDPLINE_SZ(info->islinescroll)) bound += 4;
      p[24] = (float)(info->linescrolltbl & 0x7FFFF);
      p[25] = (float)bound;
      p[26] = (float)info->lineinc;
      p[27] = (float)(info->islinescroll & 7);
   }
   if (info->isverticalscroll)
      p[1] += (float)(T1ReadLong(Vdp2Ram, info->verticalscrolltbl & 0x7FFFF) >> 16);   /* as the CPU path: first entry only */
   /* [yabause] colour calculation "add": blend ONE, ONE in Ygl_uniformNbgCell (as PG_VDP2_ADDBLEND); p[30] is
      not a shader uniform (u_p0..u_p6 = p[0..27]) */
   p[30] = ((info->blendmode & 0x03) == 2) ? 1.0f : 0.0f;

   memset(&s, 0, sizeof(s));
   s.vertices[0] = 0.0f;               s.vertices[1] = 0.0f;
   s.vertices[2] = (float)vdp2width;   s.vertices[3] = 0.0f;
   s.vertices[4] = (float)vdp2width;   s.vertices[5] = (float)vdp2height;
   s.vertices[6] = 0.0f;               s.vertices[7] = (float)vdp2height;
   s.priority = info->priority;
   s.blendmode = info->blendmode;
   s.cor = info->cor;
   s.cog = info->cog;
   s.cob = info->cob;
#if defined(YGL_REAL_GL)
   if (getenv("YGLM_NBG_DEBUG")) fprintf(stderr, "nbg pri=%d sc=%g,%g inc=%g,%g pl=%gx%g pagewh=%g pw=%g planes=%05X %05X %05X %05X pnd=%g cn=%g te=%g a=%g f=%g m=%g add=%g fl=%g ph=%g co=%g mask=%g\n", info->priority, p[0],p[1],p[2],p[3],p[4],p[5],p[6],p[7],(int)p[8],(int)p[9],(int)p[10],(int)p[11],p[12],p[13],p[14],p[15],p[16],p[17],p[18],p[19],p[20],p[21],p[22]);
#endif
   {
      int scm = (Vdp2Internal.ColorMode == 2 || info->specialcolormode == 2) ? 0 : info->specialcolormode;
      float ctl = (float)(scm * 4 + ((supp >> 9) & 1) * 16 + ((supp >> 8) & 1) * 32);
      p[23] = ctl;
      if (info->specialprimode != 1)
         return YglNbgCellQuad(&s, p, PG_VDP2_NBGCELL) == 0;
      if (info->patterndatasize == 1)
      {
         s.priority = (info->priority & ~1) | ((supp >> 9) & 1);
         return YglNbgCellQuad(&s, p, PG_VDP2_NBGCELL) == 0;
      }
      /* 2-word names: per-tile priority bit, one quad per priority */
      s.priority = info->priority & ~1;
      p[23] = ctl + 1.0f;
      if (YglNbgCellQuad(&s, p, PG_VDP2_NBGCELL) != 0) return 0;
      s.priority = info->priority | 1;
      p[23] = ctl + 2.0f;
      return YglNbgCellQuad(&s, p, PG_VDP2_NBGCELL) == 0;
   }
}

/* [yabause] Rotation screen in cell mode on the GPU (PG_VDP2_RBGCELL): one quad per screen,
   the pixel shader evaluates the rotation parameter (and the coefficient table) per pixel.
   Only RPMD 0/1 (a single parameter) without line color screen; the rest stays on the CPU. */
extern int yglm_rbg_gpu_ok;   /* yglshaderes.c */
/* [yabause] RPMD 3 (parameter A inside the rotation parameter window, B outside) on the GPU: the
   window of WCTLD (W0, or W1 when only W1 is enabled; with none enabled YglRbgRpmd already gives mode 0) as a
   rectangle. Returns that window, or -1 when it stays on the CPU: a line window table, both
   windows or the sprite window, a bitmap screen, or a coefficient table for parameter B.
   Fighters Megamix draws its floor this way in high resolution: 8 ms of CPU per frame on the
   Xbox 360. */
static int YglRbgRpWindow(const vdp2draw_struct *info)
{
   const u16 w = Vdp2Regs->WCTLD;
   if (info->isbitmap || paraB.coefenab || (w & 0x20) || ((w & 0x02) && (w & 0x08)))
      return -1;
   if (w & 0x08)
      return (Vdp2Regs->LWTA1.part.U & 0x8000) ? -1 : 1;
   return (Vdp2Regs->LWTA0.part.U & 0x8000) ? -1 : 0;
}

static int YglRbgGpu(vdp2draw_struct *info, int which)
{
   float p[112];
   YglSprite s;
   vdp2rotationparameter_struct *rp;
   Vdp2 *regs;
   u32 supp;
   int i, hres, vres;
   /* [yabause] RPMD 2 (parameter B where the coefficient of A has the MSB, Panzer Dragoon), the line
      color screen and colour calculation "add" are done on the GPU too, and RPMD 3 with a rectangle
      window (YglRbgRpWindow). Bitmaps with RPMD 2 as well (The Need for Speed: the road in the view from
      inside the car, 13.6 ms of CPU per frame on the Xbox 360): the CPU path reads parameter B from the same
      bitmap as A, wrapped at its size, so B only needs the bitmap size; not when B has a coefficient table
      (the shader has none for B) */
   const int rpmd2 = (which < 0 && YglRbgRpmd() == 2);
   const int rpmd3 = (which < 0 && YglRbgRpmd() == 3);   /* [yabause] parameter by window */

   if (!yglm_nbg_gpu_enabled() || !yglm_rbg_gpu_ok || (rpmd3 && YglRbgRpWindow(info) < 0) ||
       (rpmd2 && info->isbitmap && paraB.coefenab) || (which >= 0 && info->LineColorBase != 0) || info->colornumber > 4)
      return 0;
   rp = (which == 1 || (which < 0 && YglRbgRpmd() == 1)) ? &paraB : &paraA;
   if (rp->coefenab && rp->coefmode < 3 && rp->k_mem_type != 0)
      return 0;   /* coefficient table in CRAM */

   vres = (vdp2height >= 448) ? (vdp2height >> 1) : vdp2height;
   hres = (vdp2width >= 640) ? (vdp2width >> 1) : vdp2width;

   memset(p, 0, sizeof(p));
   p[4] = (float)info->planew;
   p[5] = (float)info->planeh;
   p[6] = (float)info->pagewh;
   p[7] = (float)info->patternwh;
   p[12] = (float)info->patterndatasize;
   p[13] = (float)info->colornumber;
   p[14] = info->transparencyenable ? 1.0f : 0.0f;
   p[15] = (float)info->alpha / 255.0f;
   supp = info->supplementdata;
   if (info->auxmode == 0)
   {
      p[16] = 1024.0f;
      p[19] = 1.0f;
      if (info->patternwh == 1) { p[17] = 1.0f; p[18] = (float)((supp & 0x1F) << 10); }
      else { p[17] = 4.0f; p[18] = (float)((supp & 0x3) | ((supp & 0x1C) << 10)); }
   }
   else
   {
      p[16] = 4096.0f;
      p[19] = 0.0f;
      if (info->patternwh == 1) { p[17] = 1.0f; p[18] = (float)((supp & 0x1C) << 10); }
      else { p[17] = 4.0f; p[18] = (float)((supp & 0x3) | ((supp & 0x10) << 10)); }
   }
   p[20] = (float)((supp & 0xE0) >> 1);
   p[21] = (float)info->coloroffset;
   p[22] = (Vdp2Regs->VRSIZE & 0x8000) ? 32768.0f : 16384.0f;
   p[23] = 0.0f;   /* rotation screens: no special priority/color calculation per tile */

   p[24] = rp->A * (rp->Xst - rp->Px) + rp->B * (rp->Yst - rp->Py) + rp->C * (rp->Zst - rp->Pz);
   p[25] = rp->A * rp->deltaXst + rp->B * rp->deltaYst;
   p[26] = rp->D * (rp->Xst - rp->Px) + rp->E * (rp->Yst - rp->Py) + rp->F * (rp->Zst - rp->Pz);
   p[27] = rp->D * rp->deltaXst + rp->E * rp->deltaYst;
   p[28] = rp->A * rp->deltaX + rp->B * rp->deltaY;
   p[29] = rp->D * rp->deltaX + rp->E * rp->deltaY;
   p[30] = rp->A * (rp->Px - rp->Cx) + rp->B * (rp->Py - rp->Cy) + rp->C * (rp->Pz - rp->Cz) + rp->Cx + rp->Mx;
   p[31] = rp->D * (rp->Px - rp->Cx) + rp->E * (rp->Py - rp->Cy) + rp->F * (rp->Pz - rp->Cz) + rp->Cy + rp->My;
   p[32] = rp->kx;
   p[33] = rp->ky;
   p[34] = rp->deltaKAst;
   p[35] = rp->deltaKAx;
   p[36] = (float)(rp->coeftbladdr & 0x7FFFF);
   p[37] = (rp->coefenab && rp->coefmode < 3) ? 1.0f : 0.0f;
   p[38] = (float)rp->coefmode;
   p[39] = (float)rp->coefdatasize;
   p[40] = (float)rp->screenover;
   p[41] = (float)rp->MaxH;
   p[42] = (float)rp->MaxV;
   p[44] = 512.0f * rp->planew;
   p[45] = 512.0f * rp->planeh;
   p[46] = (float)hres / (float)vdp2width;
   p[47] = (float)vres / (float)vdp2height;
   for (i = 0; i < 16; i++)
      p[48 + i] = (float)(rp->PlaneAddrv[i] & 0x7FFFF);
   if (rpmd2 || rpmd3)
   {
      /* [yabause] parameter B (u_b0..u_b7), as p[24..31], p[32..33], p[40..42], p[44..45], p[48..63] */
      vdp2rotationparameter_struct *b = &paraB;
      p[64] = b->A * (b->Xst - b->Px) + b->B * (b->Yst - b->Py) + b->C * (b->Zst - b->Pz);
      p[65] = b->A * b->deltaXst + b->B * b->deltaYst;
      p[66] = b->D * (b->Xst - b->Px) + b->E * (b->Yst - b->Py) + b->F * (b->Zst - b->Pz);
      p[67] = b->D * b->deltaXst + b->E * b->deltaYst;
      p[68] = b->A * b->deltaX + b->B * b->deltaY;
      p[69] = b->D * b->deltaX + b->E * b->deltaY;
      p[70] = b->A * (b->Px - b->Cx) + b->B * (b->Py - b->Cy) + b->C * (b->Pz - b->Cz) + b->Cx + b->Mx;
      p[71] = b->D * (b->Px - b->Cx) + b->E * (b->Py - b->Cy) + b->F * (b->Pz - b->Cz) + b->Cy + b->My;
      p[72] = b->kx;
      p[73] = b->ky;
      p[74] = (float)b->screenover;
      p[76] = (float)b->MaxH;
      p[77] = (float)b->MaxV;
      p[78] = 512.0f * b->planew;
      p[79] = 512.0f * b->planeh;
      for (i = 0; i < 16; i++)
         p[80 + i] = (float)(b->PlaneAddrv[i] & 0x7FFFF);
      p[96] = rpmd2 ? 1.0f : 0.0f;   /* RPMD 2: B where the coefficient of A has the MSB */
   }
   if (info->LineColorBase != 0)
   {
      /* [yabause] line color screen (u_l0, u_l1): table address, one entry per line, alpha */
      int linecl = 0xFF;
      if ((Vdp2Regs->CCCTL >> 5) & 0x01)
         linecl = ((~Vdp2Regs->CCRLB & 0x1F) << 3) + 0x7;
      p[98] = (float)(info->LineColorBase & 0x7FFFF);
      p[99] = (Vdp2Regs->LCTA.part.U & 0x8000) ? 1.0f : 0.0f;
      p[100] = (float)linecl / 255.0f;
   }
   p[101] = ((info->blendmode & 0x03) == 2) ? 1.0f : 0.0f;   /* colour calculation "add" */
   if (rpmd3)
   {
      /* [yabause] the window in the units of the rotation pixels (ri, rj of the shader): X always in
         half pixels of the high resolution, Y in fields in double density; ends included */
      const int win = YglRbgRpWindow(info);
      const int dd = (vdp2height >= 448) ? 1 : 0;
      const int hs = (win == 1) ? Vdp2Regs->WPSX1 : Vdp2Regs->WPSX0;
      const int he = (win == 1) ? Vdp2Regs->WPEX1 : Vdp2Regs->WPEX0;
      const int vs = (win == 1) ? Vdp2Regs->WPSY1 : Vdp2Regs->WPSY0;
      const int ve = (win == 1) ? Vdp2Regs->WPEY1 : Vdp2Regs->WPEY0;
      p[102] = (float)((hs & 0x3FF) >> 1);
      p[103] = (float)((he & 0x3FF) >> 1);
      p[104] = 1.0f;
      p[105] = (float)((Vdp2Regs->WCTLD >> (win == 1 ? 2 : 0)) & 1);   /* area: 1 = outside */
      p[106] = (float)((vs & 0x1FF) >> dd);
      p[107] = (float)((ve & 0x1FF) >> dd);
   }
   if (info->isbitmap)
   {
      p[0] = (float)(info->charaddr & 0x7FFFF);
      p[1] = (float)info->paladdr;
      p[12] = 1.0f;
      p[41] = (float)info->cellw;
      p[42] = (float)info->cellh;
      p[43] = 1.0f;
      if (rpmd2)
      {
         p[76] = (float)info->cellw;   /* [yabause] parameter B: the same bitmap (Vdp2DrawRotation) */
         p[77] = (float)info->cellh;
      }
   }

   /* the CPU path takes the color offset of line 3 */
   info->cor = info->cog = info->cob = 0;
   regs = Vdp2RestoreRegs(3, Vdp2Lines);
   if (regs) ReadVdp2ColorOffset(regs, info, info->linecheck_mask);

   memset(&s, 0, sizeof(s));
   s.vertices[0] = 0.0f;               s.vertices[1] = 0.0f;
   s.vertices[2] = (float)vdp2width;   s.vertices[3] = 0.0f;
   s.vertices[4] = (float)vdp2width;   s.vertices[5] = (float)vdp2height;
   s.vertices[6] = 0.0f;               s.vertices[7] = (float)vdp2height;
   s.priority = info->priority;
   s.blendmode = info->blendmode;
   s.cor = info->cor;
   s.cog = info->cog;
   s.cob = info->cob;
#if defined(YGL_REAL_GL)
   if (getenv("YGLM_NBG_DEBUG")) fprintf(stderr, "rbggpu pri=%d k=%g,%g so=%g max=%g,%g pl=%g,%g s=%g,%g\n", info->priority, p[32], p[33], p[40], p[41], p[42], p[44], p[45], p[46], p[47]);
#endif
   if (info->LineColorBase != 0)
   {
      /* [yabause] the line color screen first, without colour calculation, as the CPU path
         (line_info in Vdp2DrawRotation); then the layer on it */
      float pl[112];
      YglSprite sl = s;
      memcpy(pl, p, sizeof(pl));
      pl[97] = 1.0f;
      pl[101] = 0.0f;
      sl.blendmode = 0;
      if (YglNbgCellQuad(&sl, pl, PG_VDP2_RBGCELL) != 0)
         return 0;
   }
   return YglNbgCellQuad(&s, p, PG_VDP2_RBGCELL) == 0;
}

/* [yabause] Layers on during the display lines. The layers were enabled with BGON as it is when the frame
   is drawn (VBlank), but the hardware shows a layer only on the lines where it is on (the soft renderer
   does this per line). Sega Ages OutRun turns NBG2/NBG3 on in VBlank and off for the whole display:
   drawn anyway, they covered the picture with black stripes. yglm_bgon_lines is the OR of BGON over the
   visible lines (Vdp2LinesRender), worked out at the start of VIDOGLVdp2DrawScreens. */
static u16 yglm_bgon_lines = 0xFFFF;
static void YglUpdateLineBgon(void)
{
   int l, h = vdp2height, sh = (vdp2height >= 400) ? 1 : 0;
   u16 m = 0;
   if (Vdp2LinesRender == NULL || h <= 0)
   {
      yglm_bgon_lines = 0xFFFF;
      return;
   }
   if (h > 512) h = 512;
   for (l = 0; l < h; l++)
   {
      int li = l >> sh;
      if (li > 269) li = 269;
      m |= Vdp2LinesRender[li].BGON;
   }
   yglm_bgon_lines = m;
}
#define YglLayerOn(bit) (Vdp2Regs->BGON & yglm_bgon_lines & (bit))

/* [yabause] Per-line BGON for the bitmap layers. Vdp2LinesRender holds the registers of every
   line, but the layers are drawn with the registers of the end of the frame. F-1 Challenge turns
   NBG1 off from line 143 down: its bitmap holds the track map at the top and the cockpit at the
   bottom, which must only show in the cockpit view (it stayed in every camera).
   Returns 1 when the enable bit changes between the visible lines; lon[] then holds for every
   screen line whether the layer is on. */
static int YglBitmapLineEnable(u16 bit, u8 * lon)
{
   int l, n = 0, h = vdp2height, sh = (vdp2height >= 400) ? 1 : 0;
   if (Vdp2LinesRender == NULL || h <= 0) return 0;
   if (h > 512) h = 512;
   for (l = 0; l < h; l++)
   {
      int li = l >> sh;
      if (li > 269) li = 269;
      lon[l] = (Vdp2LinesRender[li].BGON & bit) ? 1 : 0;
      n += lon[l];
   }
   return (n != 0 && n != h);
}

/* [yabause] Makes the decoded bitmap rows transparent that only land on lines where the layer is
   off. Same tile walk as the bitmap loops of Vdp2DrawNBG0/1 (the texture is reused per tile). */
static void YglBitmapLineMask(vdp2draw_struct * info, unsigned int * tex, int pitch, const u8 * lon)
{
   int r, h = vdp2height;
   if (tex == NULL || pitch < info->cellw) return;
   if (h > 512) h = 512;
   for (r = 0; r < info->cellh; r++)
   {
      int yy = info->y, seen = 0, shown = 0;
      while (yy < vdp2height)
      {
         int line = (int)((yy + r) * info->coordincy);
         if (line >= 0 && line < h) { seen = 1; shown |= lon[line]; }
         yy += info->cellh * info->coordincy;
      }
      if (seen && !shown) memset(tex + r * pitch, 0, info->cellw * sizeof(unsigned int));
   }
}

/* [yabause] Colour calculation with the ratio of the second image (CCCTL bit 9, CCRTMD; Mednafen MixIt): the top image
   is mixed at the ratio set for the image right under it instead of its own. True Pinball sets it on its title and
   menus: the texts (sprites, ratio 19) take the ratio 8 of NBG0 under them and NBG0 the ratio 6 of the line colour
   screen inserted under it. With their own ratios the texts were almost transparent. The image under a layer is
   taken per layer, not per dot: the highest scroll screen shown under it (lower priority, or the same priority and
   below it in the order RBG0, NBG0, NBG1, NBG2, NBG3), else the back screen; sprites under a scroll screen are not
   considered. k: 0 RBG0, 1 NBG0 (or RBG1), 2 NBG1, 3 NBG2, 4 NBG3. */
static int Vdp2CcLayer(int k, int *prio, int *ratio)
{
   const int rbg1 = (Vdp2Regs->BGON & 0x20) != 0;
   switch (k)
   {
   case 0: *prio = Vdp2Regs->PRIR & 0x7; *ratio = Vdp2Regs->CCRR & 0x1F; return (Vdp2Regs->BGON & 0x10) != 0;
   case 1: *prio = Vdp2Regs->PRINA & 0x7; *ratio = Vdp2Regs->CCRNA & 0x1F; return (Vdp2Regs->BGON & (rbg1 ? 0x20 : 0x1)) != 0;
   case 2: *prio = (Vdp2Regs->PRINA >> 8) & 0x7; *ratio = (Vdp2Regs->CCRNA >> 8) & 0x1F; return !rbg1 && (Vdp2Regs->BGON & 0x2);
   case 3: *prio = Vdp2Regs->PRINB & 0x7; *ratio = Vdp2Regs->CCRNB & 0x1F; return !rbg1 && (Vdp2Regs->BGON & 0x4);
   default: *prio = (Vdp2Regs->PRINB >> 8) & 0x7; *ratio = (Vdp2Regs->CCRNB >> 8) & 0x1F; return !rbg1 && (Vdp2Regs->BGON & 0x8);
   }
}

/* Ratio of the image under layer self (k of Vdp2CcLayer, -1 for the sprites, which are over the scroll screens of their
   priority) shown at priority prio. */
static int Vdp2CcSecondRatio(int self, int prio)
{
   int k, p, r, bestp = 0, bestr = (Vdp2Regs->CCRLB >> 8) & 0x1F;   /* back screen */
   for (k = 0; k < 5; k++)
   {
      if (k == self || !Vdp2CcLayer(k, &p, &r) || p == 0) continue;
      if (p > prio || (p == prio && self >= 0 && k < self)) continue;
      if (p > bestp) { bestp = p; bestr = r; }   /* same priority: the first one (the upper) stays */
   }
   return bestr;
}

/* Alpha of a scroll screen with colour calculation (cc) in CCRTMD ratio mode: the ratio of the line colour screen if it
   is inserted under the layer, else the one of the image under it. */
static void Vdp2CcRtmd(vdp2draw_struct *info, int self, int cc)
{
   int r;
   if (!cc || (Vdp2Regs->CCCTL & 0x300) != 0x200) return;
   r = info->linescreen ? (Vdp2Regs->CCRLB & 0x1F) : Vdp2CcSecondRatio(self, info->priority);
   info->alpha = ((31 - r) << 3) + 0x7;
}

/* For the drawing of the VDP1 framebuffer (yglshaderes.c). cchi: for each of the 8 sprite ratios the alpha/8 its dots
   carry in the framebuffer (0xF8 - ratio * 8, see Vdp1ReadPolygonColor), -1 for ratio 0 (no different from no colour
   calculation). ccrt: with CCRTMD the alpha for the dots with colour calculation per sprite priority (the one of the
   image under them), else -1. lcalpha: with CCRTMD the alpha of the line colour screen, else -1. */
void YglSpriteCcUniforms(float *ccrt, float *cchi, float *lcalpha)
{
   const u8 *ccrs = (const u8 *)&Vdp2Regs->CCRSA;
   const int rtmd = (Vdp2Regs->CCCTL & 0x340) == 0x240;   /* sprite colour calculation, ratio mode, CCRTMD */
   int k;
   for (k = 0; k < 8; k++)
   {
#ifdef WORDS_BIGENDIAN
      const int r = ccrs[k ^ 1] & 0x1F;
#else
      const int r = ccrs[k] & 0x1F;
#endif
      cchi[k] = r ? (float)(31 - r) : -1.0f;
      ccrt[k] = rtmd ? (float)(((31 - Vdp2CcSecondRatio(-1, k)) << 3) + 7) / 255.0f : -1.0f;
   }
   *lcalpha = rtmd ? (float)(((31 - (Vdp2Regs->CCRLB & 0x1F)) << 3) + 7) / 255.0f : -1.0f;
}

static void Vdp2DrawNBG0(void)
{
   vdp2draw_struct info = { 0 };
   YglTexture texture;
   YglCache tmpc;
   u8 lon[512];               /* [yabause] per-line BGON */
   int lmask = 0, lpitch = 0;
   unsigned int * ltex = NULL;
   vdp2rotationparameter_struct parameter;
   info.dst=0;
   info.uclipmode=0;
   
   info.coordincx = 1.0f;
   info.coordincy = 1.0f;

   info.cor = 0;
   info.cog = 0;
   info.cob = 0;

   info.cellw = 512;
   info.cellh = 256;

   if (Vdp2Regs->BGON & 0x20)
   {
      // RBG1 mode
      info.enable = YglLayerOn(0x20);   /* [yabause] */

      // Read in Parameter B
      Vdp2ReadRotationTable(1, &parameter, Vdp2Regs, Vdp2Ram);

      if((info.isbitmap = Vdp2Regs->CHCTLA & 0x2) != 0)
      {
         // Bitmap Mode

         ReadBitmapSize(&info, Vdp2Regs->CHCTLA >> 2, 0x3);

         info.charaddr = (Vdp2Regs->MPOFR & 0x70) * 0x2000;
         info.paladdr = (Vdp2Regs->BMPNA & 0x7) << 4;
         info.flipfunction = 0;
         info.specialfunction = 0;
      }
      else
      {
         // Tile Mode
         info.mapwh = 4;
         ReadPlaneSize(&info, Vdp2Regs->PLSZ >> 12);
         ReadPatternData(&info, Vdp2Regs->PNCN0, Vdp2Regs->CHCTLA & 0x1);
      }

      info.rotatenum = 1;
      info.PlaneAddr = (void FASTCALL (*)(void *, int, Vdp2*))&Vdp2ParameterBPlaneAddr;
      parameter.coefenab = Vdp2Regs->KTCTL & 0x100;

      info.LineColorBase = 0x00;
      if (paraB.coefenab)
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode01WithK;
      else
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode01NoK;
   }
   else if (Vdp2Regs->BGON & 0x1)
   {
      // NBG0 mode
      info.enable = YglLayerOn(0x1);   /* [yabause] */

      if((info.isbitmap = Vdp2Regs->CHCTLA & 0x2) != 0)
      {
         // Bitmap Mode

         ReadBitmapSize(&info, Vdp2Regs->CHCTLA >> 2, 0x3);

         info.x = - ((Vdp2Regs->SCXIN0 & 0x7FF) % info.cellw);
         info.y = - ((Vdp2Regs->SCYIN0 & 0x7FF) % info.cellh);

         info.charaddr = (Vdp2Regs->MPOFN & 0x7) * 0x20000;
         info.paladdr = (Vdp2Regs->BMPNA & 0x7) << 4;
         info.flipfunction = 0;
         info.specialfunction = 0;
      }
      else
      {
         // Tile Mode
         info.mapwh = 2;

         ReadPlaneSize(&info, Vdp2Regs->PLSZ);

         info.x = - ((Vdp2Regs->SCXIN0 & 0x7FF) % (512 * info.planew));
         info.y = - ((Vdp2Regs->SCYIN0 & 0x7FF) % (512 * info.planeh));
         ReadPatternData(&info, Vdp2Regs->PNCN0, Vdp2Regs->CHCTLA & 0x1);
      }

      if( (Vdp2Regs->ZMXN0.all & 0x7FF00) == 0 )
         info.coordincx = 1.0f; 
      else
         info.coordincx = (float) 65536 / (Vdp2Regs->ZMXN0.all & 0x7FF00);
      
      switch(Vdp2Regs->ZMCTL&0x03)
      {
      case 0:
		  info.maxzoom = 1.0f;
         break;
      case 1:
		  info.maxzoom = 0.5f;
         if( info.coordincx < 0.5f )  info.coordincx = 0.5f;
         break;
      case 2:
      case 3:
		  info.maxzoom = 0.25f;
         if( info.coordincx < 0.25f )  info.coordincx = 0.25f;
         break;
      }

      if( (Vdp2Regs->ZMYN0.all & 0x7FF00) == 0 )
         info.coordincy = 1.0f; 
      else
         info.coordincy = (float) 65536 / (Vdp2Regs->ZMYN0.all & 0x7FF00);
      
      info.PlaneAddr = (void FASTCALL(*)(void *, int, Vdp2*))&Vdp2NBG0PlaneAddr;
   }
   else
      // Not enabled
      return;
   
   info.transparencyenable = !(Vdp2Regs->BGON & 0x100);
   info.specialprimode   = Vdp2Regs->SFPRMD & 0x3;
   info.specialcolormode = Vdp2Regs->SFCCMD & 0x3;

   info.colornumber = (Vdp2Regs->CHCTLA & 0x70) >> 4;

   
   if(Vdp2Regs->CCCTL & 0x1)
   {
      info.alpha = ((~Vdp2Regs->CCRNA & 0x1F) << 3) + 0x7;
      if(Vdp2Regs->CCCTL & 0x100 && info.specialcolormode == 0)
         info.blendmode=2;
      else
         info.blendmode=1;
   }else{
      info.alpha = 0xFF;
      info.blendmode=0;
   }

   info.linescreen = 0;
   if ((Vdp2Regs->LNCLEN & 0x1) && info.blendmode != 0)   /* [yabause] line colour insertion only with colour calculation (Mednafen) */
     info.linescreen = 1;

   info.coloroffset = (Vdp2Regs->CRAOFA & 0x7) << 8;
   ReadVdp2ColorOffset(Vdp2Regs,&info, 0x1);
   info.linecheck_mask = 0x01;
   info.priority = Vdp2Regs->PRINA & 0x7;
   Vdp2CcRtmd(&info, 1, info.blendmode != 0);   /* [yabause] CCRTMD */

   /* [yabause] per-line BGON of the bitmap (not in RBG1 mode), see YglBitmapLineEnable */
   lmask = (!(Vdp2Regs->BGON & 0x20) && info.isbitmap) ? YglBitmapLineEnable(0x1, lon) : 0;
   if (lmask) info.enable = 1;

   if (!(info.enable & Vdp2External.disptoggle) || (info.priority == 0))
      return;
   
   // Window Mode
   info.bEnWin0 = (Vdp2Regs->WCTLA >> 1) &0x01;
   info.WindowArea0 = (Vdp2Regs->WCTLA >> 0) & 0x01;  
   info.bEnWin1 = (Vdp2Regs->WCTLA >> 3) &0x01;
   info.WindowArea1 = (Vdp2Regs->WCTLA >> 2) & 0x01; 
   info.LogicWin    = (Vdp2Regs->WCTLA >> 7 ) & 0x01;
   
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglStartWindow(&info,info.bEnWin0, info.WindowArea0,info.bEnWin1, info.WindowArea1,info.LogicWin);
   
   ReadLineScrollData(&info, Vdp2Regs->SCRCTL & 0xFF, Vdp2Regs->LSTA0.all);
   info.lineinfo = lineNBG0;
   Vdp2GenLineinfo( &info );
   Vdp2SetGetColor( &info );

   if (Vdp2Regs->SCRCTL & 1)
   {
	   info.isverticalscroll = 1;
	   info.verticalscrolltbl = (Vdp2Regs->VCSTA.all & 0x7FFFE) << 1;
	   if (Vdp2Regs->SCRCTL & 0x100)
		   info.verticalscrollinc = 8;
	   else
		   info.verticalscrollinc = 4;
   }
   else
	   info.isverticalscroll = 0;

   if (info.enable == 1)
   {
      // NBG0 draw
      if (info.isbitmap)
      {
         int xx,yy;
         int isCached = 0;
         const Vdp2RasterBitmap *rb = (Vdp2Regs->BGON & 0x20) ? NULL : Vdp2BitmapRaster(&info, 0);   /* [yabause] */
      
         if(info.islinescroll) // Nights Movie
         {
            info.sh = (Vdp2Regs->SCXIN0 & 0x7FF);
            info.sv = (Vdp2Regs->SCYIN0 & 0x7FF);
            info.x = 0;
            info.y = 0;
         }

         if (rb) { info.y = 0; info.cellh = rb->lines; }   /* [yabause] rows of the display lines, Vdp2BitmapRaster */
         yy = info.y;
         while( yy < vdp2height )
         {
            xx = info.x;
            while( xx < vdp2width )
            {
               info.vertices[0] = xx * info.coordincx;
               info.vertices[1] = yy * info.coordincy;
               info.vertices[2] = (xx + info.cellw) * info.coordincx;
               info.vertices[3] = yy * info.coordincy;
               info.vertices[4] = (xx + info.cellw) * info.coordincx;
               info.vertices[5] = (yy + info.cellh) * info.coordincy;
               info.vertices[6] = xx * info.coordincx;
               info.vertices[7] = (yy + info.cellh) * info.coordincy;            

               if( isCached == 0 )
               {
                  YglQuad((YglSprite *)&info, &texture,&tmpc);
                  ltex = texture.textdata; lpitch = info.cellw + texture.w;
                  if (rb) Vdp2DrawBitmapRaster(&info, &texture, rb);   /* [yabause] refilled during the display */
                  else if (lmask || !Vdp2DrawBitmapVisible(&info, &texture)) Vdp2DrawCell(&info, &texture);   /* [yabause] */
                  if (lmask) YglBitmapLineMask(&info, ltex, lpitch, lon);   /* [yabause] per-line BGON */
                  isCached = 1;
               }else{
                  YglCachedQuad((YglSprite *)&info, &tmpc);
               }
               xx += info.cellw* info.coordincx;
            }
            yy += info.cellh* info.coordincy;
         }
      
      }
      else
      {
		  if (info.islinescroll){
			  info.x = Vdp2Regs->SCXIN0 & 0x7FF;
			  info.y = Vdp2Regs->SCYIN0 & 0x7FF;
			  if (!YglNbgGpu(&info)) Vdp2DrawMapPerLine(&info, &texture);   /* [yabause] */
		  }
		  else{
			  info.x = Vdp2Regs->SCXIN0 & 0x7FF;
			  info.y = Vdp2Regs->SCYIN0 & 0x7FF;
			  if (!YglNbgGpu(&info)) Vdp2DrawMapTest(&info, &texture);   /* [yabause] */
		  }
      }
   }
   else
   {
      // RBG1 draw
      if (!YglRbgGpu(&info, 1)) Vdp2DrawRotation(&info, &parameter, &texture);   /* [yabause] */
   }
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglEndWindow(&info);
   
}

//////////////////////////////////////////////////////////////////////////////

static void Vdp2DrawNBG1(void)
{
   vdp2draw_struct info = { 0 };   /* [yabause] as NBG0: no field left undefined */
   YglTexture texture;
   YglCache tmpc;
   u8 lon[512];               /* [yabause] per-line BGON */
   int lmask = 0, lpitch = 0;
   unsigned int * ltex = NULL;
   info.dst=0;
   info.uclipmode=0;
   info.cor = 0;
   info.cog = 0;
   info.cob = 0;

   info.enable = YglLayerOn(0x2);   /* [yabause] */
   info.transparencyenable = !(Vdp2Regs->BGON & 0x200);
   info.specialprimode = (Vdp2Regs->SFPRMD >> 2) & 0x3;

   info.colornumber = (Vdp2Regs->CHCTLA & 0x3000) >> 12;

   if((info.isbitmap = Vdp2Regs->CHCTLA & 0x200) != 0)
   {
      ReadBitmapSize(&info, Vdp2Regs->CHCTLA >> 10, 0x3);

      info.x = -((Vdp2Regs->SCXIN1 & 0x7FF) % info.cellw);
      info.y = -((Vdp2Regs->SCYIN1 & 0x7FF) % info.cellh);
      info.charaddr = ((Vdp2Regs->MPOFN & 0x70) >> 4) * 0x20000;
      info.paladdr = (Vdp2Regs->BMPNA & 0x700) >> 4;
      info.flipfunction = 0;
      info.specialfunction = 0;
   }
   else
   {
      info.mapwh = 2;

      ReadPlaneSize(&info, Vdp2Regs->PLSZ >> 2);

      info.x = - ((Vdp2Regs->SCXIN1 & 0x7FF) % (512 * info.planew));
      info.y = - ((Vdp2Regs->SCYIN1 & 0x7FF) % (512 * info.planeh));

      ReadPatternData(&info, Vdp2Regs->PNCN1, Vdp2Regs->CHCTLA & 0x100);
   }

   info.specialcolormode = (Vdp2Regs->SFCCMD>>2) & 0x3;

   if (Vdp2Regs->CCCTL & 0x2)
   {
      info.alpha = ((~Vdp2Regs->CCRNA & 0x1F00) >> 5) + 0x7;
      if(Vdp2Regs->CCCTL & 0x100 && info.specialcolormode == 0 )
      {
         info.blendmode=2;
      }else{
         info.blendmode=1;
      }
   }else{
      info.alpha = 0xFF;
      info.blendmode=0;
   }

   info.linescreen = 0;
   if ((Vdp2Regs->LNCLEN & 0x2) && info.blendmode != 0)   /* [yabause] line colour insertion only with colour calculation (Mednafen) */
     info.linescreen = 1;

   info.coloroffset = (Vdp2Regs->CRAOFA & 0x70) << 4;
   ReadVdp2ColorOffset(Vdp2Regs,&info, 0x2);
   info.linecheck_mask = 0x02;

   if( (Vdp2Regs->ZMXN1.all & 0x7FF00) == 0 )
      info.coordincx = 1.0f; 
   else
      info.coordincx = (float) 65536 / (Vdp2Regs->ZMXN1.all & 0x7FF00);
      
   switch((Vdp2Regs->ZMCTL>>8)&0x03)
   {
   case 0:
		info.maxzoom = 1.0f;
      break;
   case 1:
	   info.maxzoom = 0.5f;
      if( info.coordincx < 0.5f )  info.coordincx = 0.5f;
      break;
   case 2:
   case 3:
	   info.maxzoom = 0.25f;
      if( info.coordincx < 0.25f )  info.coordincx = 0.25f;
      break;
   }

   if( (Vdp2Regs->ZMYN1.all & 0x7FF00) == 0 )
      info.coordincy = 1.0f; 
   else
      info.coordincy = (float) 65536 / (Vdp2Regs->ZMYN1.all & 0x7FF00);
      
      
   info.priority = (Vdp2Regs->PRINA >> 8) & 0x7;;
   Vdp2CcRtmd(&info, 2, info.blendmode != 0);   /* [yabause] CCRTMD */
   info.PlaneAddr = (void FASTCALL(*)(void *, int, Vdp2*))&Vdp2NBG1PlaneAddr;

   /* [yabause] per-line BGON of the bitmap, see YglBitmapLineEnable */
   lmask = info.isbitmap ? YglBitmapLineEnable(0x2, lon) : 0;
   if (lmask) info.enable = 0x2;

   if (!(info.enable & Vdp2External.disptoggle) || (info.priority == 0) ||
      (Vdp2Regs->BGON & 0x1 && (Vdp2Regs->CHCTLA & 0x70) >> 4 == 4)) // If NBG0 16M mode is enabled, don't draw
      return;
   
   // Window Mode
   info.bEnWin0 = (Vdp2Regs->WCTLA >> 9) &0x01;
   info.WindowArea0 = (Vdp2Regs->WCTLA >> 8) & 0x01;  
   info.bEnWin1 = (Vdp2Regs->WCTLA >> 11) &0x01;
   info.WindowArea1 = (Vdp2Regs->WCTLA >> 10) & 0x01; 
   info.LogicWin    = (Vdp2Regs->WCTLA >> 15 ) & 0x01;
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglStartWindow(&info,info.bEnWin0, info.WindowArea0,info.bEnWin1, info.WindowArea1,info.LogicWin);
   
   ReadLineScrollData(&info, Vdp2Regs->SCRCTL >> 8, Vdp2Regs->LSTA1.all);
   info.lineinfo = lineNBG1;
   Vdp2GenLineinfo( &info );
   Vdp2SetGetColor( &info );
   
   if (Vdp2Regs->SCRCTL & 0x100)
   {
	   info.isverticalscroll = 1;
	   if (Vdp2Regs->SCRCTL & 0x1)
	   {
		   info.verticalscrolltbl = 4 + ((Vdp2Regs->VCSTA.all & 0x7FFFE) << 1);
		   info.verticalscrollinc = 8;
	   }
	   else
	   {
		   info.verticalscrolltbl = (Vdp2Regs->VCSTA.all & 0x7FFFE) << 1;
		   info.verticalscrollinc = 4;
	   }
   }
   else
	   info.isverticalscroll = 0;

   
   if (info.isbitmap)
   {
      int xx,yy;
      int isCached = 0;
      const Vdp2RasterBitmap *rb = Vdp2BitmapRaster(&info, 1);   /* [yabause] */
      if(info.islinescroll)
      {
          info.sh = (Vdp2Regs->SCXIN1 & 0x7FF);
          info.sv = (Vdp2Regs->SCYIN1 & 0x7FF);
          info.x = 0;
          info.y = 0;
      }
      
      if (rb) { info.y = 0; info.cellh = rb->lines; }   /* [yabause] rows of the display lines, Vdp2BitmapRaster */
      yy = info.y;
      while( yy < vdp2height )
      {
         xx = info.x;
         while( xx < vdp2width )
         {
            info.vertices[0] = xx * info.coordincx;
            info.vertices[1] = yy * info.coordincy;
            info.vertices[2] = (xx + info.cellw) * info.coordincx;
            info.vertices[3] = yy * info.coordincy;
            info.vertices[4] = (xx + info.cellw) * info.coordincx;
            info.vertices[5] = (yy + info.cellh) * info.coordincy;
            info.vertices[6] = xx * info.coordincx;
            info.vertices[7] = (yy + info.cellh) * info.coordincy;            

            if( isCached == 0 )
            {
               YglQuad((YglSprite *)&info, &texture,&tmpc);
               ltex = texture.textdata; lpitch = info.cellw + texture.w;
               if (rb) Vdp2DrawBitmapRaster(&info, &texture, rb);   /* [yabause] refilled during the display */
               else if (lmask || !Vdp2DrawBitmapVisible(&info, &texture)) Vdp2DrawCell(&info, &texture);   /* [yabause] */
               if (lmask) YglBitmapLineMask(&info, ltex, lpitch, lon);   /* [yabause] per-line BGON */
               isCached = 1;
            }else{
               YglCachedQuad((YglSprite *)&info, &tmpc);
            }
            xx += info.cellw* info.coordincx;
         }
         yy += info.cellh* info.coordincy;
      }
      
   }
   else{
	   if (info.islinescroll){
		   info.x = (Vdp2Regs->SCXIN1 & 0x7FF);
		   info.y = (Vdp2Regs->SCYIN1 & 0x7FF);
		   if (!YglNbgGpu(&info)) Vdp2DrawMapPerLine(&info, &texture);   /* [yabause] */
	   }
	   else{
		   //Vdp2DrawMap(&info, &texture);
		   info.x = Vdp2Regs->SCXIN1 & 0x7FF;
		   info.y = Vdp2Regs->SCYIN1 & 0x7FF;
		   if (!YglNbgGpu(&info)) Vdp2DrawMapTest(&info, &texture);   /* [yabause] */
	   }
   }
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglEndWindow(&info);   
}

//////////////////////////////////////////////////////////////////////////////

static void Vdp2DrawNBG2(void)
{
   vdp2draw_struct info = { 0 };   /* [yabause] as NBG0: no field left undefined */
   YglTexture texture;
   info.dst=0;
   info.uclipmode=0;
   info.cor = 0;
   info.cog = 0;
   info.cob = 0;

   info.enable = YglLayerOn(0x4);   /* [yabause] */
   info.transparencyenable = !(Vdp2Regs->BGON & 0x400);
   info.specialprimode = (Vdp2Regs->SFPRMD >> 4) & 0x3;

   info.colornumber = (Vdp2Regs->CHCTLB & 0x2) >> 1;
   info.mapwh = 2;

   ReadPlaneSize(&info, Vdp2Regs->PLSZ >> 4);
   info.x = - ((Vdp2Regs->SCXN2 & 0x7FF) % (512 * info.planew));
   info.y = - ((Vdp2Regs->SCYN2 & 0x7FF) % (512 * info.planeh));
   ReadPatternData(&info, Vdp2Regs->PNCN2, Vdp2Regs->CHCTLB & 0x1);

   info.specialcolormode = (Vdp2Regs->SFCCMD>>4) & 0x3;

   if (Vdp2Regs->CCCTL & 0x4)
   {
      info.alpha = ((~Vdp2Regs->CCRNB & 0x1F) << 3) + 0x7;
      if(Vdp2Regs->CCCTL & 0x100 && info.specialcolormode == 0 )
      {
         info.blendmode=2;
      }else{
         info.blendmode=1;
      }
   }else{
      info.alpha = 0xFF;
      info.blendmode=0;
   }

   info.linescreen = 0;
   if ((Vdp2Regs->LNCLEN & 0x4) && info.blendmode != 0)   /* [yabause] line colour insertion only with colour calculation (Mednafen) */
     info.linescreen = 1;

   info.coloroffset = Vdp2Regs->CRAOFA & 0x700;
   ReadVdp2ColorOffset(Vdp2Regs,&info, 0x4);
   info.linecheck_mask = 0x04;
   info.coordincx = info.coordincy = 1;

   info.priority = Vdp2Regs->PRINB & 0x7;;
   Vdp2CcRtmd(&info, 3, info.blendmode != 0);   /* [yabause] CCRTMD */
   info.PlaneAddr = (void FASTCALL(*)(void *, int, Vdp2*))&Vdp2NBG2PlaneAddr;

   if (!(info.enable & Vdp2External.disptoggle) || (info.priority == 0) ||
      (Vdp2Regs->BGON & 0x1 && (Vdp2Regs->CHCTLA & 0x70) >> 4 >= 2)) // If NBG0 2048/32786/16M mode is enabled, don't draw
      return;
   
   // Window Mode
   info.bEnWin0 = (Vdp2Regs->WCTLB >> 1) &0x01;
   info.WindowArea0 = (Vdp2Regs->WCTLB >> 0) & 0x01;  
   info.bEnWin1 = (Vdp2Regs->WCTLB >> 3) &0x01;
   info.WindowArea1 = (Vdp2Regs->WCTLB >> 2) & 0x01;    
   info.LogicWin    = (Vdp2Regs->WCTLB >> 7 ) & 0x01;

   Vdp2SetGetColor( &info );   
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglStartWindow(&info,info.bEnWin0, info.WindowArea0,info.bEnWin1, info.WindowArea1,info.LogicWin);
   
   info.islinescroll = 0;
   info.linescrolltbl = 0;
   info.lineinc = 0;   
   info.isverticalscroll = 0;
   info.x = Vdp2Regs->SCXN2 & 0x7FF;
   info.y = Vdp2Regs->SCYN2 & 0x7FF;
   if (!YglNbgGpu(&info)) Vdp2DrawMapTest(&info, &texture);   /* [yabause] */
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglEndWindow(&info);   
}

//////////////////////////////////////////////////////////////////////////////

/* [yabause] Castlevania SOTN (Dracula X) programs the VRAM cycle pattern so that NBG3 reads its pattern
   names one cell late: the hardware shows in each cell the character of the previous one, i.e. the layer
   8 dots to the right (vidsoft.c, "dracula x bad cycle setting", reads the character of the previous
   pattern name; Mednafen shows the same). Drawing NBG3 with its scroll 8 dots less gives that picture.
   Without it the frames and texts of the menus were 8 dots to the left of the sprites: portraits out of
   their frames, the name entry cursor off its letter, the boxes of the data select. */
static int YglNbg3LateFetch(void)
{
   return Vdp2Regs->CYCA0L == 0x5566 && Vdp2Regs->CYCA0U == 0x47ff &&
          Vdp2Regs->CYCA1L == 0xffff && Vdp2Regs->CYCA1U == 0xffff &&
          Vdp2Regs->CYCB0L == 0x12ff && Vdp2Regs->CYCB0U == 0x03ff &&
          Vdp2Regs->CYCB1L == 0xffff && Vdp2Regs->CYCB1U == 0xffff;
}

static void Vdp2DrawNBG3(void)
{
   vdp2draw_struct info = { 0 };   /* [yabause] as NBG0: no field left undefined */
   YglTexture texture;
   info.dst=0;
   info.uclipmode=0;
   info.cor = 0;
   info.cog = 0;
   info.cob = 0;

   info.enable = YglLayerOn(0x8);   /* [yabause] */
   info.transparencyenable = !(Vdp2Regs->BGON & 0x800);
   info.specialprimode = (Vdp2Regs->SFPRMD >> 6) & 0x3;

   info.colornumber = (Vdp2Regs->CHCTLB & 0x20) >> 5;

   info.mapwh = 2;

   ReadPlaneSize(&info, Vdp2Regs->PLSZ >> 6);
   info.x = - ((Vdp2Regs->SCXN3 & 0x7FF) % (512 * info.planew));
   info.y = - ((Vdp2Regs->SCYN3 & 0x7FF) % (512 * info.planeh));
   ReadPatternData(&info, Vdp2Regs->PNCN3, Vdp2Regs->CHCTLB & 0x10);

   info.specialcolormode = (Vdp2Regs->SFCCMD>>6) & 0x03;
   
   if (Vdp2Regs->CCCTL & 0x8)
   {
      info.alpha = ((~Vdp2Regs->CCRNB & 0x1F00) >> 5) + 0x7;
      if(Vdp2Regs->CCCTL & 0x100 && info.specialcolormode == 0 )
      {
         info.blendmode=2;
      }else{
         info.blendmode=1;
      }
   }else{
      info.alpha = 0xFF;
      info.blendmode=0;
   }
   
   info.linescreen = 0;
   if ((Vdp2Regs->LNCLEN & 0x8) && info.blendmode != 0)   /* [yabause] line colour insertion only with colour calculation (Mednafen) */
     info.linescreen = 1;

   info.coloroffset = (Vdp2Regs->CRAOFA & 0x7000) >> 4;
   ReadVdp2ColorOffset(Vdp2Regs,&info, 0x8);
   info.linecheck_mask = 0x08;
   info.coordincx = info.coordincy = 1;

   info.priority = (Vdp2Regs->PRINB >> 8) & 0x7;
   Vdp2CcRtmd(&info, 4, info.blendmode != 0);   /* [yabause] CCRTMD */
   info.PlaneAddr = (void FASTCALL (*)(void *, int, Vdp2*))&Vdp2NBG3PlaneAddr;

   if (!(info.enable & Vdp2External.disptoggle) || (info.priority == 0) ||
      (Vdp2Regs->BGON & 0x1 && (Vdp2Regs->CHCTLA & 0x70) >> 4 == 4) || // If NBG0 16M mode is enabled, don't draw
      (Vdp2Regs->BGON & 0x2 && (Vdp2Regs->CHCTLA & 0x3000) >> 12 >= 2)) // If NBG1 2048/32786 is enabled, don't draw
      return;
 
   // Window Mode
   info.bEnWin0 = (Vdp2Regs->WCTLB >> 9) &0x01;
   info.WindowArea0 = (Vdp2Regs->WCTLB >> 8) & 0x01;
   info.bEnWin1 = (Vdp2Regs->WCTLB >> 11) &0x01;
   info.WindowArea1 = (Vdp2Regs->WCTLB >> 10) & 0x01;
   info.LogicWin    = (Vdp2Regs->WCTLB >> 15 ) & 0x01;
   
   Vdp2SetGetColor( &info );   

   if( info.bEnWin0 || info.bEnWin1 )
      YglStartWindow(&info,info.bEnWin0, info.WindowArea0,info.bEnWin1, info.WindowArea1,info.LogicWin);
   
   info.islinescroll = 0;
   info.linescrolltbl = 0;
   info.lineinc = 0;   
   info.isverticalscroll = 0;
   info.x = (Vdp2Regs->SCXN3 - (YglNbg3LateFetch() ? 8 : 0)) & 0x7FF;   /* [yabause] see YglNbg3LateFetch */
   info.y = Vdp2Regs->SCYN3 & 0x7FF;
   if (!YglNbgGpu(&info)) Vdp2DrawMapTest(&info, &texture);   /* [yabause] */
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglEndWindow(&info);   
}

//////////////////////////////////////////////////////////////////////////////

static void Vdp2DrawRBG0(void)
{
   vdp2draw_struct info;
   YglTexture texture;
   vdp2rotationparameter_struct parameter;
   info.dst=0;
   info.uclipmode=0;
   info.cor = 0;
   info.cog = 0;
   info.cob = 0;

   info.enable = YglLayerOn(0x10);   /* [yabause] */
   info.priority = Vdp2Regs->PRIR & 0x7;
   if (!(info.enable & Vdp2External.disptoggle) || (info.priority == 0))
      return;
   info.transparencyenable = !(Vdp2Regs->BGON & 0x1000);
   info.specialprimode = (Vdp2Regs->SFPRMD >> 8) & 0x3;

   info.colornumber = (Vdp2Regs->CHCTLB & 0x7000) >> 12;

   info.bEnWin0     = (Vdp2Regs->WCTLC >> 1) & 0x01;
   info.WindowArea0 = (Vdp2Regs->WCTLC >> 0) & 0x01;

   info.bEnWin1     = (Vdp2Regs->WCTLC >> 3) & 0x01;
   info.WindowArea1 = (Vdp2Regs->WCTLC >> 2) & 0x01;

   info.LogicWin    = (Vdp2Regs->WCTLC >> 7 ) & 0x01;

   info.islinescroll = 0;
   info.linescrolltbl = 0;
   info.lineinc = 0;   
   
   Vdp2ReadRotationTable(0, &paraA, Vdp2Regs, Vdp2Ram);
   Vdp2ReadRotationTable(1, &paraB, Vdp2Regs, Vdp2Ram);
   paraA.charaddr = (Vdp2Regs->MPOFR & 0x7) * 0x20000;
   paraB.charaddr = (Vdp2Regs->MPOFR & 0x70) * 0x2000;
   ReadPlaneSizeR(&paraA,Vdp2Regs->PLSZ >> 8);
   ReadPlaneSizeR(&paraB,Vdp2Regs->PLSZ >> 12);
   
    
    
    if( paraA.coefdatasize == 2)
    {
        if(paraA.coefmode < 3 )
        {
            info.GetKValueA = vdp2rGetKValue1W;
        }else{
            info.GetKValueA = vdp2rGetKValue1Wm3;
        }

    }else{
        if(paraA.coefmode < 3 )
        {
            info.GetKValueA = vdp2rGetKValue2W;
        }else{
            info.GetKValueA = vdp2rGetKValue2Wm3;
        }
    }

    if( paraB.coefdatasize == 2)
    {
        if(paraB.coefmode < 3 )
        {
            info.GetKValueB = vdp2rGetKValue1W;
        }else{
            info.GetKValueB = vdp2rGetKValue1Wm3;
        }

    }else{
        if(paraB.coefmode < 3 )
        {
            info.GetKValueB = vdp2rGetKValue2W;
        }else{
            info.GetKValueB = vdp2rGetKValue2Wm3;
        }
    }

   if( YglRbgRpmd() == 0x00 )
   {
      if(!(paraA.coefenab))
      {
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode00NoK;
      }else{
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode00WithK;
      }

   }else if( YglRbgRpmd() == 0x01 )
   {
      if(!(paraB.coefenab))
      {
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode01NoK;
      }else{
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode01WithK;
      }

   }else if( YglRbgRpmd() == 0x02 )
   {
      if(!(paraA.coefenab))
      {
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode02NoK;
      }else{
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode02WithKA;
      }

   }else if( YglRbgRpmd() == 0x03 )
   {
      // Window0
      if( ((Vdp2Regs->WCTLD >> 1) & 0x01) == 0x01 )
      {
         info.pWinInfo = m_vWindinfo0;
         info.WindwAreaMode = (Vdp2Regs->WCTLD & 0x01) ;
      }else if(  ((Vdp2Regs->WCTLD >> 3) & 0x01) == 0x01 )
      {
         info.pWinInfo = m_vWindinfo1;
         info.WindwAreaMode = ((Vdp2Regs->WCTLD >>2)& 0x01) ;
      }else{
         info.pWinInfo = m_vWindinfo0;
         info.WindwAreaMode = (Vdp2Regs->WCTLD & 0x01) ;
      }

      if( paraA.coefenab == 0 && paraB.coefenab == 0 )
      {
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode03NoK;
      }else if( paraA.coefenab && paraB.coefenab == 0 )
      {
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode03WithKA;
      }else if( paraA.coefenab == 0 && paraB.coefenab )
      {
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode03WithKB;
      }else if( paraA.coefenab && paraB.coefenab )
      {
         info.GetRParam = (Vdp2GetRParam_func) vdp2RGetParamMode03WithK;
      }
   }
   
   
   paraA.screenover = (Vdp2Regs->PLSZ >> 10)  & 0x03;
   paraB.screenover = (Vdp2Regs->PLSZ >> 14)  & 0x03;

   
   
   // Figure out which Rotation Parameter we're uqrt
   switch (YglRbgRpmd())
   {
      case 0:
         // Parameter A
         info.rotatenum = 0;
		 info.rotatemode = 0;
       info.PlaneAddr = (void FASTCALL(*)(void *, int, Vdp2*))&Vdp2ParameterAPlaneAddr;
         break;
      case 1:
         // Parameter B
         info.rotatenum = 1;
		 info.rotatemode = 0;
       info.PlaneAddr = (void FASTCALL(*)(void *, int, Vdp2*))&Vdp2ParameterBPlaneAddr;
         break;
      case 2:
         // Parameter A+B switched via coefficients
         // FIX ME(need to figure out which Parameter is being used)
      case 3:
      default:
         // Parameter A+B switched via rotation parameter window
         // FIX ME(need to figure out which Parameter is being used)
         VDP2LOG("Rotation Parameter Mode %d not supported!\n", YglRbgRpmd());
         info.rotatenum = 0;
		 info.rotatemode = 1 + (Vdp2Regs->RPMD & 0x1);
       info.PlaneAddr = (void FASTCALL(*)(void *, int, Vdp2*))&Vdp2ParameterAPlaneAddr;
         break;
   }

   

   if((info.isbitmap = Vdp2Regs->CHCTLB & 0x200) != 0)
   {
      // Bitmap Mode
      ReadBitmapSize(&info, Vdp2Regs->CHCTLB >> 10, 0x1);

      if (info.rotatenum == 0)
         // Parameter A
         info.charaddr = (Vdp2Regs->MPOFR & 0x7) * 0x20000;
      else
         // Parameter B
         info.charaddr = (Vdp2Regs->MPOFR & 0x70) * 0x2000;

      info.paladdr = (Vdp2Regs->BMPNB & 0x7) << 4;
      info.flipfunction = 0;
      info.specialfunction = 0;
   }
   else
   {
      int i;
      // Tile Mode
      info.mapwh = 4;

      if (info.rotatenum == 0)
         // Parameter A
         ReadPlaneSize(&info, Vdp2Regs->PLSZ >> 8);
      else
         // Parameter B
         ReadPlaneSize(&info, Vdp2Regs->PLSZ >> 12);

      ReadPatternData(&info, Vdp2Regs->PNCR, Vdp2Regs->CHCTLB & 0x100);
  
      paraA.ShiftPaneX = 8 + paraA.planew;
      paraA.ShiftPaneY = 8 + paraA.planeh;
      paraB.ShiftPaneX = 8 + paraB.planew;
      paraB.ShiftPaneY = 8 + paraB.planeh;      

      paraA.MskH = (8 * 64 * paraA.planew)-1;
      paraA.MskV = (8 * 64 * paraA.planeh)-1;
      paraB.MskH = (8 * 64 * paraB.planew)-1;
      paraB.MskV = (8 * 64 * paraB.planeh)-1;
    
	   paraA.MaxH = 8 * 64 * paraA.planew * 4;
	   paraA.MaxV = 8 * 64 * paraA.planeh * 4;
	   paraB.MaxH = 8 * 64 * paraB.planew * 4;
	   paraB.MaxV = 8 * 64 * paraB.planeh * 4;

	   if( paraA.screenover == OVERMODE_512 )
	   {
		   paraA.MaxH = 512;
		   paraA.MaxV = 512;
	   }

	   if( paraB.screenover == OVERMODE_512 )
	   {
		   paraB.MaxH = 512;
		   paraB.MaxV = 512;
	   }
	   
	   for( i=0; i<16; i++ )
       {
         Vdp2ParameterAPlaneAddr(&info, i, Vdp2Regs);  /* [yabause] fork: no PlaneAddr pointer */
         paraA.PlaneAddrv[i] = info.addr;
         Vdp2ParameterBPlaneAddr(&info, i, Vdp2Regs);
         paraB.PlaneAddrv[i] = info.addr;
       }
   }

   info.specialcolormode = (Vdp2Regs->SFCCMD>>8) & 0x03;
   
   info.blendmode=0;         
   if( (Vdp2Regs->LNCLEN & 0x10) == 0x00 )
   {
      info.LineColorBase = 0x00;
      paraA.lineaddr = 0xFFFFFFFF;
      paraB.lineaddr = 0xFFFFFFFF;
   }else{
//      info.alpha = 0xFF;
      info.LineColorBase = ((Vdp2Regs->LCTA.all)&0x7FFFF) << 1;
      if( info.LineColorBase >= 0x80000 ) info.LineColorBase = 0x00;
      paraA.lineaddr = 0xFFFFFFFF;
      paraB.lineaddr = 0xFFFFFFFF;
   }

   if ( (Vdp2Regs->CCCTL & 0x410) == 0x10 )
   {
	   info.alpha = ((~Vdp2Regs->CCRR & 0x1F) << 3) + 0x7;
	   if (Vdp2Regs->CCCTL & 0x100 && info.specialcolormode == 0)
	   {
		   info.blendmode = 2;
	   }
	   else{
		   info.blendmode = 1;
	   }
   }
   else{
	   info.alpha = 0xFF;
   }
   /* [yabause] CCRTMD: the ratio of the image under RBG0 (Vdp2CcRtmd) */
   if ((Vdp2Regs->CCCTL & 0x410) == 0x10 && (Vdp2Regs->CCCTL & 0x300) == 0x200)
      info.alpha = ((31 - Vdp2CcSecondRatio(0, info.priority)) << 3) + 0x7;

   info.coloroffset = (Vdp2Regs->CRAOFB & 0x7) << 8;

   ReadVdp2ColorOffset(Vdp2Regs,&info, 0x10);
   info.linecheck_mask = 0x10;
   info.coordincx = info.coordincy = 1;
   
   // Window Mode
   info.bEnWin0 = (Vdp2Regs->WCTLC >> 1) &0x01;
   info.WindowArea0 = (Vdp2Regs->WCTLC >> 0) & 0x01;  
   info.bEnWin1 = (Vdp2Regs->WCTLC >> 3) &0x01;
   info.WindowArea1 = (Vdp2Regs->WCTLC >> 2) & 0x01;    
   info.LogicWin    = (Vdp2Regs->WCTLC >> 7 ) & 0x01;
   
   Vdp2SetGetColor( &info );   

   if( info.bEnWin0 || info.bEnWin1 )
      YglStartWindow(&info,info.bEnWin0, info.WindowArea0,info.bEnWin1, info.WindowArea1,info.LogicWin);
   
#if defined(YGL_REAL_GL)
   if (getenv("YGLM_NBG_DEBUG")) fprintf(stderr, "rbg0 rpmd=%d bmp=%d cn=%d ke=%d/%d km=%d/%d kmem=%d/%d kds=%d lc=%X so=%d/%d pl=%dx%d pnd=%d pw=%d bl=%d win=%d/%d spm=%d scm=%d h=%d dKAx=%g\n", Vdp2Regs->RPMD, info.isbitmap, info.colornumber, paraA.coefenab, paraB.coefenab, paraA.coefmode, paraB.coefmode, paraA.k_mem_type, paraB.k_mem_type, paraA.coefdatasize, info.LineColorBase, paraA.screenover, paraB.screenover, paraA.planew, paraA.planeh, info.patterndatasize, info.patternwh, info.blendmode, info.bEnWin0, info.bEnWin1, info.specialprimode, info.specialcolormode, vdp2height, paraA.deltaKAx);
#endif
   if (!YglRbgGpu(&info, -1)) Vdp2DrawRotation(&info, &parameter, &texture);   /* [yabause] */
   
   if( info.bEnWin0 || info.bEnWin1 )
      YglEndWindow(&info);   
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp2DrawScreens(void)
{
	if (YglTM->texture == NULL) {
		glActiveTexture(GL_TEXTURE0);
		glBindTexture(GL_TEXTURE_2D, _Ygl->texture);
		glBindBuffer(GL_PIXEL_UNPACK_BUFFER, _Ygl->pixelBufferID);
		YglTM->texture = (unsigned int*)glMapBufferRange(GL_PIXEL_UNPACK_BUFFER, 0, 2048 * 1024 * 4, GL_MAP_WRITE_BIT);
		if (YglTM->texture == NULL){
			abort();
		}
	}

   YPERF_PUSH(YPERF_V2UP);
   VIDOGLVdp2SetResolution(Vdp2Regs->TVMD);
   {
      /* [yabause] VRAM and colour RAM for the NBG layers drawn on the GPU (YglNbgGpu) */
      static u32 pal[2048];
      int i;
      for (i = 0; i < 2048; i++)
      {
         u32 w = (Vdp2Internal.ColorMode == 2) ? T2ReadWord(Vdp2ColorRam, (i << 2) & 0xFFF) : T2ReadWord(Vdp2ColorRam, (i << 1) & 0xFFF);
         pal[i] = Vdp2ColorRamGetColor(i, (w & 0x8000) ? 0xFF : 0x00);   /* alpha = CRAM MSB (special color calc mode 3) */
      }
      YglUploadVdp2Tables(Vdp2Ram, pal);
   }
   YPERF_SWITCH(YPERF_V2MISC);
   YglUpdateLineBgon();   /* [yabause] */
   Vdp2GenerateWindowInfo();
   Vdp2DrawBackScreen();
   Vdp2DrawLineColorScreen();

   YPERF_SWITCH(YPERF_V2NBG);
   Vdp2DrawNBG3();
   Vdp2DrawNBG2();
   Vdp2DrawNBG1();
   Vdp2DrawNBG0();
   YPERF_SWITCH(YPERF_V2RBG);
   Vdp2DrawRBG0();
   YPERF_POP();
}

//////////////////////////////////////////////////////////////////////////////

void VIDOGLVdp2SetResolution(u16 TVMD)
{
   int width=0, height=0;
   int wratio=1, hratio=1;

   // Horizontal Resolution
   switch (TVMD & 0x7)
   {
      case 0:
         width = 320;
         wratio = 1;
         break;
      case 1:
         width = 352;
         wratio = 1;
         break;
      case 2:
         width = 640;
         wratio = 2;
         break;
      case 3:
         width = 704;
         wratio = 2;
         break;
      case 4:
         width = 320;
         wratio = 1;
         break;
      case 5:
         width = 352;
         wratio = 1;
         break;
      case 6:
         width = 640;
         wratio = 2;
         break;
      case 7:
         width = 704;
         wratio = 2;
         break;
   }

   // Vertical Resolution
   switch ((TVMD >> 4) & 0x3)
   {
      case 0:
         height = 224;
         break;
      case 1: height = 240;
                 break;
      case 2: height = 256;
                 break;
      default: break;
   }

   hratio = 1;

   // Check for interlace
   switch ((TVMD >> 6) & 0x3)
   {
      case 3: // Double-density Interlace
         height *= 2;
         hratio = 2;
         break;
      case 2: // Single-density Interlace
      case 0: // Non-interlace
      default: break;
   }

   SetSaturnResolution(width, height);
   Vdp1SetTextureRatio(wratio, hratio);
}

//////////////////////////////////////////////////////////////////////////////

void YglGetGlSize(int *width, int *height)
{
   *width = GlWidth;
   *height = GlHeight;
}

void VIDOGLGetNativeResolution(int *width, int *height, int*interlace)
{
   *width = 0;
   *height = 0;
   *interlace = 0;
}

void VIDOGLVdp2DispOff()
{
}

vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue2W( vdp2rotationparameter_struct * param, int index )
{
   float kval;
   int   kdata;
      
   kdata = T1ReadLong(Vdp2Ram, (param->coeftbladdr&0x7FFFF) + (index<<2) );
   if( kdata & 0x80000000 ) return NULL;

   kval = (float) (int) ((kdata & 0x00FFFFFF) | (kdata & 0x00800000 ? 0xFF800000 : 0x00000000)) / 65536.0f;
    
   switch( param->coefmode )
   {
   case 0: 
       param->kx = kval;
       param->ky = kval;
       break;
   case 1: 
       param->kx = kval;
       break;
   case 2: 
       param->ky = kval;
       break;
   }

   param->lineaddr = (kdata >> 24)&0x7F;
   return param;
}

vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue1W( vdp2rotationparameter_struct * param, int index )
{
   float kval;
   u16   kdata;
  
   kdata = T1ReadWord(Vdp2Ram, param->coeftbladdr + (index<<1) );
   if( kdata & 0x8000 ) return NULL;

   kval = (float) (signed) ((kdata & 0x7FFF) | (kdata & 0x4000 ? 0x8000 : 0x0000)) / 1024.0f;
   
   switch( param->coefmode )
   {
   case 0: 
       param->kx = kval;
       param->ky = kval;
       break;
   case 1: 
       param->kx = kval;
       break;
   case 2: 
       param->ky = kval;
       break;
   }
   return param;
   
}

vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue2Wm3( vdp2rotationparameter_struct * param, int index )
{
   return param; // ToDo:
}

vdp2rotationparameter_struct * FASTCALL vdp2rGetKValue1Wm3( vdp2rotationparameter_struct * param, int index )
{
   return param; // ToDo:   
}


vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode00NoK( vdp2draw_struct * info, int h, int v )
{
   return &paraA;
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode00WithK( vdp2draw_struct * info,int h, int v )
{
   h = paraA.KtablV+(paraA.deltaKAx * h);
   return info->GetKValueA( &paraA, h );
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode01NoK( vdp2draw_struct * info,int h, int v )
{
    return &paraB;   
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode01WithK( vdp2draw_struct * info,int h, int v )
{
   h = (paraB.KtablV+(paraB.deltaKAx * h));
   return info->GetKValueB( &paraB, h );   
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode02NoK( vdp2draw_struct * info,int h, int v )
{
   return &paraA;
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode02WithKA( vdp2draw_struct * info,int h, int v )
{
    h = (paraA.KtablV+(paraA.deltaKAx * h));
    if( info->GetKValueA( &paraA, h ) == NULL )
    {
        return &paraB;
    }
    return &paraA;
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode02WithKB( vdp2draw_struct * info,int h, int v )
{
   return &paraA;   
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03NoK( vdp2draw_struct * info,int h, int v )
{
   if( info->WindwAreaMode == 0 )
   {
      if( info->pWinInfo[v].WinShowLine == 0  )
      {
         return (&paraB);
      }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
            return (&paraB);
         }else{
            return (&paraA);
         }
      }
   }
   else
   {
      if( info->pWinInfo[v].WinShowLine == 0 )
      {
         return (&paraB);
      }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
            return (&paraA);
         }else{
            return (&paraB);
         }
      }
   }
   return NULL;   
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03WithKA( vdp2draw_struct * info,int h, int v )
{
  
    if( info->WindwAreaMode == 0 )
   {
      if( info->pWinInfo[v].WinShowLine == 0 )
      {
         return (&paraB);
      }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
            return (&paraB);
         }else{
            h = (paraA.KtablV+(paraA.deltaKAx * h));
            return info->GetKValueA( &paraA, h );
         }
      }
   }else{
        if( info->pWinInfo[v].WinShowLine == 0 )
        {
            h = (paraA.KtablV+(paraA.deltaKAx * h));
            return info->GetKValueA( &paraA, h );
        }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
            h = (paraA.KtablV+(paraA.deltaKAx * h));
            return info->GetKValueA( &paraA, h );
         }else{
            return (&paraB);
         }
      }
   }
   return NULL;

}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03WithKB( vdp2draw_struct * info,int h, int v )
{
   if( info->WindwAreaMode == 0 )
   {
      if( info->pWinInfo[v].WinShowLine == 0 )
      {
         h = (paraB.KtablV+(paraB.deltaKAx * h));
         return info->GetKValueB( &paraB, h );
      }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
            h = (paraB.KtablV+(paraB.deltaKAx * h));
            return info->GetKValueB( &paraB, h );
         }else{
            return &paraA;
         }
      }
   }else{
      {
        if( info->pWinInfo[v].WinShowLine == 0 )
        {
            return &paraA;
        }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
            h = (paraA.KtablV+(paraA.deltaKAx * h));
            return info->GetKValueA( &paraA, h );
         }else{
            h = (paraB.KtablV+(paraB.deltaKAx * h));
            return info->GetKValueB( &paraB, h );
         }
         }
      }
   }
   return NULL;
}

vdp2rotationparameter_struct * FASTCALL vdp2RGetParamMode03WithK( vdp2draw_struct * info,int h, int v )
{
   vdp2rotationparameter_struct * p;

   if( info->WindwAreaMode == 0 )
   {
      if( info->pWinInfo[v].WinShowLine == 0 )
      {
		  h = (paraB.KtablV + (paraB.deltaKAx * h));
		  p = info->GetKValueB(&paraB, h);
		  if (p) return p;
		  h = (paraA.KtablV + (paraA.deltaKAx * h));
		  return info->GetKValueA(&paraA, h);
      }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
            h = (paraB.KtablV+(paraB.deltaKAx * h));
			p = info->GetKValueB(&paraB, h);
			if (p) return p;
			h = (paraA.KtablV + (paraA.deltaKAx * h));
			return info->GetKValueA(&paraA, h);
         }else{
            h = (paraA.KtablV+(paraA.deltaKAx * h));
			p =  info->GetKValueA(&paraA, h);
			if (p) return p;
			h = (paraB.KtablV + (paraB.deltaKAx * h));
			return info->GetKValueB(&paraB, h);
         }
      }
   }else{
      if( info->pWinInfo[v].WinShowLine == 0 )
      {
		  h = (paraB.KtablV + (paraB.deltaKAx * h));
		  p = info->GetKValueB(&paraB, h);
		  if (p) return p;
		  h = (paraA.KtablV + (paraA.deltaKAx * h));
		  return info->GetKValueA(&paraA, h);
      }else{
         if( h < info->pWinInfo[v].WinHStart || h >= info->pWinInfo[v].WinHEnd )
         {
			 h = (paraB.KtablV + (paraB.deltaKAx * h));
			 p = info->GetKValueB(&paraB, h);
			 if (p) return p;
			 h = (paraA.KtablV + (paraA.deltaKAx * h));
			 return info->GetKValueA(&paraA, h);
         }else{
			 h = (paraA.KtablV + (paraA.deltaKAx * h));
			 p = info->GetKValueA(&paraA, h);
			 if (p) return p;
			 h = (paraB.KtablV + (paraB.deltaKAx * h));
			 return info->GetKValueB(&paraB, h);
         }
      }
   }

   return NULL;
}


//////////////////////////////////////////////////////////////////////////////
/* [yabause] CPU writes into the VDP1 frame buffer (VIDCore->Vdp1WriteFrameBuffer). This renderer had
   none: the CPU copy took them (vdp1.cpp) but the GPU frame buffer, which is displayed, never did.
   Duke Nukem 3D shows its three opening credits (Deep Water, 3D Realms, Lobotomy) by writing the
   pictures word by word into the frame buffer, with no VDP1 command and no VDP2 layer: all black.
   The SH2 thread stores each written dot here, in the colour this renderer gives a VDP1 dot (alpha:
   priority and colour calculation, as Vdp1ReadTexture); the render thread copies the written dots, and
   only them, onto the GPU frame buffer before VDP1 draws into it (YglRenderVDP1) and before a frame
   change (VIDYglVdp1FrameChange), so a sprite drawn over them afterwards stays on top. Both run under
   the VRAM lock (vdp1.cpp, vdp2.cpp). 16 bits a dot and frame buffers up to 512 x 256 only; 8 bits a
   dot and the high resolutions stay as they were. */
u32 Vdp1FrameBufferCpuRead(u32 type, u32 addr);   /* vdp1.cpp */
int YglBlitRects(u32 srcTexture, u32 targetFbo, const float *pos, const float *uv, int nvert);   /* yglshaderes.c */
static u32 *v1cw_pix = NULL;     /* written dots, RGBA, line y at row (height - 1 - y) as the GPU frame buffer */
static u8 *v1cw_mask = NULL;     /* 1: written since the last copy */
static int v1cw_w = 0, v1cw_h = 0;
static int v1cw_y0 = 0, v1cw_y1 = -1;   /* lines written */
static int v1cw_target = -1;     /* GPU frame buffer the writes go to (_Ygl->drawframe) */
static GLuint v1cw_tex = 0;
static int v1cw_tex_w = 0, v1cw_tex_h = 0;
static float *v1cw_pos = NULL, *v1cw_uv = NULL;
static int v1cw_cap = 0;         /* vertices */

/* colour of a frame buffer word, as the VDP1 texture decode gives a dot (Vdp1ReadTexture: RGB in mode 5,
   palette dots of the lookup table mode) */
static u32 Vdp1CpuWordColor(u16 w)
{
   int priority = 0, colorcl = 0, shadow = 0;
   u32 alpha = 0xF8;
   const int SPCCCS = (Vdp2Regs->SPCTL >> 12) & 0x3;
   u16 temp = w;

   if (w == 0)
      return 0;
   if ((w & 0x8000) && (Vdp2Regs->SPCTL & 0x20))
   {
      /* RGB dot with mixed RGB/palette: register 0 (Vdp1ReadPriority) */
      priority = Vdp2Regs->PRISA & 0x7;
      colorcl = Vdp2Regs->CCRSA & 0x1F;
      if (SPCCCS == 3)
         alpha = 0xF8 - ((colorcl << 3) & 0xF8);
      else if (((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01)
      {
         const int cond = (Vdp2Regs->SPCTL >> 8) & 0x07;
         if ((SPCCCS == 0 && priority <= cond) || (SPCCCS == 1 && priority == cond) || (SPCCCS == 2 && priority >= cond))
            alpha = 0xF8 - ((colorcl << 3) & 0xF8);
      }
      alpha |= priority;
      return SAT2YAB1(alpha, w);   /* one variable: SAT2YAB1 does not parenthesise its arguments */
   }
   Vdp1ProcessSpritePixel(Vdp2Regs->SPCTL & 0xF, &temp, &shadow, &yglm_normalshadow, &priority, &colorcl);
   if (shadow != 0)
      return (u32)(((0xF8 - 0x80) | priority) << 24);
#ifdef WORDS_BIGENDIAN
   priority = ((u8 *)&Vdp2Regs->PRISA)[priority ^ 1] & 0x7;
   colorcl = ((u8 *)&Vdp2Regs->CCRSA)[colorcl ^ 1] & 0x1F;
#else
   priority = ((u8 *)&Vdp2Regs->PRISA)[priority] & 0x7;
   colorcl = ((u8 *)&Vdp2Regs->CCRSA)[colorcl] & 0x1F;
#endif
   {
      const u32 colorOffset = (Vdp2Regs->CRAOFB & 0x70) << 4;
      if (((Vdp2Regs->CCCTL >> 6) & 0x01) == 0x01)
      {
         const int cond = (Vdp2Regs->SPCTL >> 8) & 0x07;
         if ((SPCCCS == 0 && priority <= cond) || (SPCCCS == 1 && priority == cond) || (SPCCCS == 2 && priority >= cond))
            alpha = 0xF8 - ((colorcl << 3) & 0xF8);
         else if (SPCCCS == 3)
         {
            const u16 checkcol = T2ReadWord(Vdp2ColorRam, ((temp + colorOffset) << Vdp2Internal.ColorMode) & 0xFFF);
            if (checkcol & 0x8000)
               alpha = 0xF8 - ((colorcl << 3) & 0xF8);
         }
      }
      return Vdp2ColorRamGetColor(temp + colorOffset, alpha | priority);
   }
}

static void VIDYglVdp1WriteFrameBuffer(u32 type, u32 addr, u32 val)
{
   u16 wd[2];
   int n, k, x, y;

   if ((Vdp1Regs->TVMR & 0x1) || _Ygl->rwidth > 512 || _Ygl->rheight > 256 || _Ygl->rwidth <= 0 || _Ygl->rheight <= 0)
      return;
   if (v1cw_w != _Ygl->rwidth || v1cw_h != _Ygl->rheight)
   {
      free(v1cw_pix);
      free(v1cw_mask);
      v1cw_w = _Ygl->rwidth;
      v1cw_h = _Ygl->rheight;
      v1cw_pix = (u32 *)calloc((size_t)v1cw_w * v1cw_h, sizeof(u32));
      v1cw_mask = (u8 *)calloc((size_t)v1cw_w * v1cw_h, 1);
      v1cw_y0 = 0;
      v1cw_y1 = -1;
      v1cw_target = -1;
   }
   if (v1cw_pix == NULL || v1cw_mask == NULL)
      return;
   addr &= 0x3FFFF;
   y = (int)(addr >> 10);
   x = (int)((addr & 0x3FF) >> 1);
   if (type == 0)
   {
      /* the CPU copy takes the byte after this call: the word with the new byte */
      const u16 old = (u16)Vdp1FrameBufferCpuRead(1, addr & ~1u);
      wd[0] = (addr & 1) ? (u16)((old & 0xFF00) | (val & 0xFF)) : (u16)((old & 0x00FF) | ((val & 0xFF) << 8));
      n = 1;
   }
   else if (type == 1)
   {
      wd[0] = (u16)val;
      n = 1;
   }
   else
   {
      wd[0] = (u16)(val >> 16);
      wd[1] = (u16)val;
      n = 2;
   }
   if (y >= v1cw_h)
      return;
   for (k = 0; k < n; k++, x++)
   {
      int i;
      if (x >= v1cw_w)
         break;
      i = (v1cw_h - 1 - y) * v1cw_w + x;
      v1cw_pix[i] = Vdp1CpuWordColor(wd[k]);
      v1cw_mask[i] = 1;
   }
   if (v1cw_y1 < v1cw_y0)
      v1cw_y0 = v1cw_y1 = y;
   else
   {
      if (y < v1cw_y0) v1cw_y0 = y;
      if (y > v1cw_y1) v1cw_y1 = y;
   }
   v1cw_target = _Ygl->drawframe;
   YglV1RecolorForget();
}

/* render thread: the dots written since the last copy onto their GPU frame buffer */
void YglV1CpuWriteFlush(void)
{
   int y, x, r0, r1, nv;
   float sx, sy;

   if (v1cw_target < 0 || v1cw_y1 < v1cw_y0 || v1cw_pix == NULL)
      return;
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);   /* with the mapped atlas buffer bound, glTexImage2D fails (GL_INVALID_OPERATION) and the texture stays incomplete */
   if (v1cw_tex == 0 || v1cw_tex_w != v1cw_w || v1cw_tex_h != v1cw_h)
   {
      if (v1cw_tex == 0)
         glGenTextures(1, &v1cw_tex);
      glActiveTexture(GL_TEXTURE0);
      glBindTexture(GL_TEXTURE_2D, v1cw_tex);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, v1cw_w, v1cw_h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
      v1cw_tex_w = v1cw_w;
      v1cw_tex_h = v1cw_h;
   }
   r0 = v1cw_h - 1 - v1cw_y1;   /* texture rows of the written lines */
   r1 = v1cw_h - 1 - v1cw_y0;
   glActiveTexture(GL_TEXTURE0);
   glBindTexture(GL_TEXTURE_2D, v1cw_tex);
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);   /* the pointer is client memory, not an offset into the atlas buffer */
   glTexSubImage2D(GL_TEXTURE_2D, 0, 0, r0, v1cw_w, r1 - r0 + 1, GL_RGBA, GL_UNSIGNED_BYTE, v1cw_pix + (size_t)r0 * v1cw_w);

   /* a rectangle per run of written dots on a line, positions and texture coordinates from 0 to 2 and 0 to 1 */
   nv = 0;
   sx = 2.0f / (float)v1cw_w;
   sy = 2.0f / (float)v1cw_h;
   for (y = r0; y <= r1; y++)
   {
      u8 *m = v1cw_mask + (size_t)y * v1cw_w;
      x = 0;
      while (x < v1cw_w)
      {
         int xa;
         float px0, px1, py0, py1;
         if (!m[x])
         {
            x++;
            continue;
         }
         xa = x;
         while (x < v1cw_w && m[x])
            m[x++] = 0;
         if (nv + 6 > v1cw_cap)
         {
            const int cap = v1cw_cap ? v1cw_cap * 2 : 6 * 512;
            float *p = (float *)realloc(v1cw_pos, (size_t)cap * 2 * sizeof(float));
            float *u = (float *)realloc(v1cw_uv, (size_t)cap * 2 * sizeof(float));
            if (p) v1cw_pos = p;
            if (u) v1cw_uv = u;
            if (!p || !u)
               break;
            v1cw_cap = cap;
         }
         px0 = xa * sx; px1 = x * sx;
         py0 = y * sy;  py1 = (y + 1) * sy;
         {
            float vx[6], vy[6];
            int k;
            vx[0] = px0; vx[1] = px1; vx[2] = px1; vx[3] = px0; vx[4] = px1; vx[5] = px0;
            vy[0] = py0; vy[1] = py0; vy[2] = py1; vy[3] = py0; vy[4] = py1; vy[5] = py1;
            for (k = 0; k < 6; k++)
            {
               v1cw_pos[(nv + k) * 2] = vx[k];
               v1cw_pos[(nv + k) * 2 + 1] = vy[k];
               v1cw_uv[(nv + k) * 2] = vx[k] * 0.5f;
               v1cw_uv[(nv + k) * 2 + 1] = vy[k] * 0.5f;
            }
         }
         nv += 6;
      }
   }
   if (nv > 0)
   {
      glBindFramebuffer(GL_FRAMEBUFFER, _Ygl->vdp1fbo);
      glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, _Ygl->vdp1FrameBuff[v1cw_target], 0);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_depth);
      glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, _Ygl->rboid_stencil);
      if (glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE)
      {
         glDisable(GL_STENCIL_TEST);
         YglBlitRects(v1cw_tex, _Ygl->vdp1fbo, v1cw_pos, v1cw_uv, nv);
      }
      glBindFramebuffer(GL_FRAMEBUFFER, 0);
   }
   v1cw_y0 = 0;
   v1cw_y1 = -1;
   v1cw_target = -1;
}

/* [yabause] VDP1 erase (YglEraseWriteVDP1) limited to the erase window EWLR/EWRR, as the VDP1 does
   (Mednafen vdp1.cpp: lines EWLR..EWRR inclusive, columns from EWLR in groups of 8 words up to EWRR,
   at least one group and one line). The whole buffer was cleared: Duke Nukem 3D writes its opening
   credits into the frame buffer once and sets the window to 8 x 2 dots (EWRR = 0001) so the erase at
   each frame change leaves them, and they were gone two frames later. 1: done here; 0: the window
   covers the frame buffer, or a mode this does not handle (8 bits a dot, high resolution), and the
   caller clears it all as before. The frame buffer object is bound by the caller and left unbound. */
extern u16 Vdp1EraseEWLR, Vdp1EraseEWRR;   /* vdp2.cpp: the erase window latched with the erase of the field */
static GLuint v1er_tex = 0;

/* [yabause] YglInit: a new GL context (the game launched again, the core reloaded); the texture names
   and the dots kept belong to the previous one. Without this the second launch drew the opening
   credits of Duke Nukem 3D black again. */
void YglV1CpuWriteReset(void)
{
   free(v1cw_pix);
   free(v1cw_mask);
   free(v1cw_pos);   /* [yabause] and the vertex arrays of the CPU writes */
   free(v1cw_uv);
   v1cw_pos = v1cw_uv = NULL;
   v1cw_cap = 0;
   v1cw_pix = NULL;
   v1cw_mask = NULL;
   v1cw_w = v1cw_h = 0;
   v1cw_y0 = 0;
   v1cw_y1 = -1;
   v1cw_target = -1;
   v1cw_tex = 0;
   v1cw_tex_w = v1cw_tex_h = 0;
   v1er_tex = 0;
}
int YglV1EraseWindow(u16 color, u16 alpha)
{
   int x0, y0, x1, y1;
   float pos[12], uv[12];
   u8 px[4];
   int k;

   if ((Vdp1Regs->TVMR & 0x1) || _Ygl->rwidth > 512 || _Ygl->rheight > 256 || _Ygl->rwidth <= 0 || _Ygl->rheight <= 0)
      return 0;
   x0 = ((Vdp1EraseEWLR >> 9) & 0x3F) << 3;
   y0 = Vdp1EraseEWLR & 0x1FF;
   x1 = ((Vdp1EraseEWRR >> 9) & 0x7F) << 3;
   y1 = Vdp1EraseEWRR & 0x1FF;
   if (x1 < x0 + 8) x1 = x0 + 8;   /* x from x0 to x1 - 1 */
   if (y1 < y0) y1 = y0;           /* y from y0 to y1 */
   if (x0 == 0 && y0 == 0 && x1 >= _Ygl->rwidth && y1 >= _Ygl->rheight - 1)
      return 0;
   if (x0 >= _Ygl->rwidth || y0 >= _Ygl->rheight)
      return 1;
   if (x1 > _Ygl->rwidth) x1 = _Ygl->rwidth;
   if (y1 > _Ygl->rheight - 1) y1 = _Ygl->rheight - 1;

   px[0] = (u8)(((color & 0x1F) * 255 + 15) / 31);
   px[1] = (u8)((((color >> 5) & 0x1F) * 255 + 15) / 31);
   px[2] = (u8)((((color >> 10) & 0x1F) * 255 + 15) / 31);
   px[3] = (u8)(alpha & 0xFF);
   glActiveTexture(GL_TEXTURE0);
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);   /* with the mapped atlas buffer bound, glTexImage2D fails (GL_INVALID_OPERATION) and the texture stays incomplete */
   if (v1er_tex == 0)
   {
      glGenTextures(1, &v1er_tex);
      glBindTexture(GL_TEXTURE_2D, v1er_tex);
      glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
      glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
   }
   glBindTexture(GL_TEXTURE_2D, v1er_tex);
   glBindBuffer(GL_PIXEL_UNPACK_BUFFER, 0);   /* the pointer is client memory, not an offset into the atlas buffer */
   glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, px);

   /* positions from 0 to 2 over the buffer, from the bottom row (line rheight - 1) up */
   {
      const float fx0 = 2.0f * (float)x0 / (float)_Ygl->rwidth;
      const float fx1 = 2.0f * (float)x1 / (float)_Ygl->rwidth;
      const float fy0 = 2.0f * (float)(_Ygl->rheight - 1 - y1) / (float)_Ygl->rheight;
      const float fy1 = 2.0f * (float)(_Ygl->rheight - y0) / (float)_Ygl->rheight;
      pos[0] = fx0; pos[1] = fy0; pos[2] = fx1; pos[3] = fy0; pos[4] = fx1; pos[5] = fy1;
      pos[6] = fx0; pos[7] = fy0; pos[8] = fx1; pos[9] = fy1; pos[10] = fx0; pos[11] = fy1;
   }
   for (k = 0; k < 12; k++)
      uv[k] = 0.5f;
   glDisable(GL_STENCIL_TEST);
   YglBlitRects(v1er_tex, _Ygl->vdp1fbo, pos, uv, 6);
   return 1;
}

#endif

