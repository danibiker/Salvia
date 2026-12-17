/*
 * glsub_d3d9.cpp - [yabause] the OpenGL subset of glsub.h on Direct3D 9, for the GPU renderer of
 * Yabause master (ygl_master/) in Salvia: Xbox 360 and Windows.
 *
 * Rewritten on 2026-12-02 from glsub.h, the uses in ygl_master/ and the history of the port.
 *
 * Conventions (glsub.h, yglshaderes_hlsl.h):
 *   - vertex attribute k is TEXCOORDk; the arrays are client memory (or a bound GL_ARRAY_BUFFER);
 *   - framebuffer objects keep the OpenGL row order (row 0 = bottom of OpenGL = first row of the
 *     Direct3D surface): glsub_pos flips y for them; the default framebuffer (the image for the
 *     frontend) is stored top-down;
 *   - textures written by the CPU keep the bytes R, G, B, A; the HLSL reads them through glsub_cpu;
 *   - HLSL programs: a prelude with glsub_pos, glsub_cpu, glsub_fetch_cpu and glsub_fragcoord is
 *     put in front of the sources; the uniforms are found by name in the D3DX constant tables.
 *
 * Xbox 360:
 *   - there is one device per process: it is Salvia's (environment 30002); the image goes back to
 *     Salvia as a texture (environment 30003, YglSubOutputTexture);
 *   - drawing goes to EDRAM surfaces placed BEHIND the back buffer of the frontend (the frontend
 *     draws in its own tiles between two retro_run): the default framebuffer and up to 3 slots for
 *     framebuffer objects; a slot is resolved to its texture before the texture is sampled, when
 *     another texture needs the slot, and at the end of retro_run; a texture that gets a slot back
 *     after losing it is drawn into the EDRAM first;
 *   - textures written by the CPU: a ring of 3 linear textures with fences (the CPU never writes a
 *     texture the GPU may still read); each new ring texture gets the rows changed by the update and
 *     by the two before it;
 *   - Resolve never goes past its destination texture (a resolve beyond the texture hangs the GPU);
 *   - nothing the frontend still samples is released: the output texture that was handed to Salvia
 *     is kept until Salvia gets the new one, and released resources wait for an idle GPU.
 * Windows: the same API on a desktop Direct3D 9 device; framebuffer objects are render-target
 * textures, a texture sampled while it is the render target is read through a copy.
 */
#if !defined(YGL_REAL_GL)

#if defined(_XBOX)
#include <xtl.h>
#include <xgraphics.h>
#include <d3dx9.h>
#else
#include <windows.h>
#include <d3d9.h>
#include <d3dx9.h>
#endif
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include "glsub.h"
#include "../yab_prof.h"   /* [yabause] YAB_DIAG_ENABLED: the [diag] counters and lines */
#if YAB_DIAG_ENABLED
#define DG(x) x
#else
#define DG(x)
#endif

extern "C" void YuiMsg(const char *format, ...);   /* libretro.c */

#define GLSUB_SAFE_RELEASE(p) do { if (p) { (p)->Release(); (p) = 0; } } while (0)

enum
{
   MAX_TEX = 512, MAX_FBO = 64, MAX_RB = 64, MAX_BUF = 64, MAX_SHADER = 256, MAX_PROG = 128,
   MAX_UNITS = 4, MAX_ATTR = 4, MAX_UNIFORM = 48, MAX_GRAVE = 128, MAX_SLOTS = 3,
   MAX_SAVED_SAMPLERS = 8,
   CHUNK_VERTS = 3072,                 /* vertices per DrawPrimitiveUP (multiple of 2 and 3) */
   VS_PRELUDE_REG = 255,               /* glsub_vsc */
   PS_PRELUDE_REG = 223                /* glsub_psc (ps_3_0 on PC has c0..c223) */
};

enum { TEX_NONE = 0, TEX_CPU = 1, TEX_RT = 2 };

struct GlsubVertex { float a[MAX_ATTR][4]; };

struct GlsubTex
{
   int used;
   int w, h;
   int kind;
   IDirect3DTexture9 *t;               /* the texture sampled now */
   GLint minf, magf, wraps, wrapt;
   int has_content;                    /* render target: the texture holds an image */
#if defined(_XBOX)
   IDirect3DTexture9 *ring[3];         /* TEX_CPU */
   DWORD fence[3];
   int fence_ok[3];
   int ri;
   int ring_full[3];                   /* the ring texture got all rows at least once */
   unsigned char *rhist;               /* rows changed by the last two updates (2 x h) */
   unsigned char *shadow;              /* copy of the image, for updates of part of it */
   int slot;                           /* TEX_RT: EDRAM slot, -1 none */
#else
   IDirect3DTexture9 *copy;            /* TEX_RT: copy sampled while the texture is the target */
#endif
};

struct GlsubRb
{
   int used;
   GLenum fmt;
   int w, h;
#if !defined(_XBOX)
   IDirect3DSurface9 *ds;
#endif
};

struct GlsubFbo { int used; GLuint color; GLuint depth; GLuint stencil; };

struct GlsubBuf { int used; unsigned char *data; size_t size; int mapped; };

struct GlsubConst { char name[48]; int set; int reg; int cnt; };

struct GlsubShader
{
   int used;
   GLenum type;
   char *src;
   int compiled;
   char *log;
   IDirect3DVertexShader9 *vs;
   IDirect3DPixelShader9 *ps;
   int nc;
   GlsubConst c[MAX_UNIFORM];
};

struct GlsubUniform
{
   char name[48];
   int vs_set, vs_reg, vs_cnt;         /* vs_reg < 0: not in the vertex shader */
   int ps_set, ps_reg, ps_cnt;
   int sampler;                        /* ps_reg is a sampler register */
   int unit;
   float v[16];
};

struct GlsubProgram
{
   int used;
   GLuint vsid, psid;
   int linked;
   char *log;
   IDirect3DVertexShader9 *vs;
   IDirect3DPixelShader9 *ps;
   int nu;
   GlsubUniform u[MAX_UNIFORM];
};

#if defined(_XBOX)
struct GlsubSlot
{
   IDirect3DSurface9 *c, *ds;
   GLuint owner;                       /* texture whose image is in this EDRAM, 0 none */
   int dirty;                          /* drawn since the last resolve */
   int restore;                        /* the EDRAM does not hold the texture yet */
   unsigned lru;
};
#endif

static struct GlsubState
{
   IDirect3DDevice9 *dev;
   IDirect3DVertexDeclaration9 *decl;
   int acquired;
   GLenum err;

   /* what the frontend had, given back at YglSubRelease */
   IDirect3DSurface9 *saved_rt, *saved_ds;
   D3DVIEWPORT9 saved_vp;
#if !defined(_XBOX)
   IDirect3DStateBlock9 *sb;
   int in_scene;
#endif

   /* OpenGL state */
   GLuint unit;
   GLuint unit_tex[MAX_UNITS];
   GLuint prog;
   GLuint draw_fbo, read_fbo, rb_bound;
   GLuint buf_array, buf_unpack, buf_pack;
   struct { int enabled; GLint size; GLenum type; GLsizei stride; const void *ptr; } attr[MAX_ATTR];
   int blend, depth, stencil;
   GLenum bsrc, bdst;
   GLenum dfunc;
   int dmask;
   GLenum sfunc;
   GLint sref;
   GLuint smask, swmask;
   GLenum sfail, szfail, spass;
   unsigned cmask;
   float ccolor[4];
   float cdepth;
   GLint cstencil;
   GLint vp[4];

   /* the default framebuffer: the image for the frontend */
   int out_w, out_h;
   IDirect3DTexture9 *out_tex;
   IDirect3DTexture9 *out_given;       /* the last one handed to the frontend */
   unsigned out_given_w, out_given_h;
   IDirect3DTexture9 *out_keep;        /* replaced, but the frontend still draws it */
   int out_dirty;
#if !defined(_XBOX)
   IDirect3DSurface9 *out_ds;
#endif

   /* the bound target */
   int cur_valid;
   GLuint cur_fbo;                     /* 0 = default framebuffer */
   GLuint cur_color;                   /* texture of the object */
   int cur_w, cur_h, cur_flip, cur_has_ds;

#if defined(_XBOX)
   /* EDRAM: [frontend][output colour][output depth][slot colour, slot depth] x nslots */
   UINT fb_tiles;
   IDirect3DSurface9 *e_out, *e_out_ds;
   int e_out_w, e_out_h;
   int e_fbo_w, e_fbo_h;               /* size of a slot */
   int want_fbo_w, want_fbo_h;         /* the largest framebuffer object so far */
   int nslots;
   GlsubSlot slot[MAX_SLOTS];
   unsigned lru_tick;
   int cur_slot;
   GlsubProgram copy_prog;             /* texture -> EDRAM (slot restore) */
   IDirect3DResource9 *grave[MAX_GRAVE];
   int ngrave;
#endif

   GlsubVertex *verts;
   int verts_cap;
} g;

/* [diag] counters of the first frames, written to the log by YglSubOutputTexture */
static struct
{
   unsigned frames, draws, draws_out, clears, clears_out, skip_prog, skip_target, skip_vp, resolves;
   int first_logged;
} dg;

static GlsubTex s_tex[MAX_TEX];
static GlsubFbo s_fbo[MAX_FBO];
static GlsubRb s_rb[MAX_RB];
static GlsubBuf s_buf[MAX_BUF];
static GlsubShader s_shader[MAX_SHADER];
static GlsubProgram s_prog[MAX_PROG];

/* ======================================================================
 * Small helpers
 * ==================================================================== */
static void glsub_log(const char *fmt, ...)
{
   char buf[400];
   va_list ap;
   va_start(ap, fmt);
   vsnprintf(buf, sizeof(buf), fmt, ap);
   va_end(ap);
   buf[sizeof(buf) - 1] = 0;
   YuiMsg("[glsub] %s\n", buf);
}

static void set_err(GLenum e)
{
   if (g.err == GL_NO_ERROR)
      g.err = e;
}

static char *dup_str(const char *s)
{
   size_t n = strlen(s);
   char *d = (char *)malloc(n + 1);
   if (d)
      memcpy(d, s, n + 1);
   return d;
}

static GlsubTex *tex_get(GLuint id)
{
   return (id > 0 && id < MAX_TEX && s_tex[id].used) ? &s_tex[id] : 0;
}

static GlsubFbo *fbo_get(GLuint id)
{
   return (id > 0 && id < MAX_FBO && s_fbo[id].used) ? &s_fbo[id] : 0;
}

static GlsubRb *rb_get(GLuint id)
{
   return (id > 0 && id < MAX_RB && s_rb[id].used) ? &s_rb[id] : 0;
}

static GlsubBuf *buf_get(GLuint id)
{
   return (id > 0 && id < MAX_BUF && s_buf[id].used) ? &s_buf[id] : 0;
}

static GlsubShader *shader_get(GLuint id)
{
   return (id > 0 && id < MAX_SHADER && s_shader[id].used) ? &s_shader[id] : 0;
}

static GlsubProgram *prog_get(GLuint id)
{
   return (id > 0 && id < MAX_PROG && s_prog[id].used) ? &s_prog[id] : 0;
}

/* ======================================================================
 * Resources released once the GPU is done with them
 * ==================================================================== */
#if defined(_XBOX)
static void release_graves(void)
{
   int i;
   if (g.ngrave == 0)
      return;
   /* Release does not wait for the GPU on the console */
   g.dev->BlockUntilIdle();
   for (i = 0; i < g.ngrave; i++)
      g.grave[i]->Release();
   g.ngrave = 0;
}
#endif

static void bury(IDirect3DResource9 *r)
{
   if (!r)
      return;
#if defined(_XBOX)
   if (g.ngrave >= MAX_GRAVE)
      release_graves();
   g.grave[g.ngrave++] = r;
#else
   r->Release();   /* the runtime keeps it while the GPU uses it */
#endif
}

/* ======================================================================
 * Device ownership: the frontend's state is saved at the first call of a
 * frame and given back at YglSubRelease
 * ==================================================================== */
static void acquire(void)
{
   if (g.acquired || !g.dev)
      return;
   g.saved_rt = 0;
   g.saved_ds = 0;
   g.dev->GetRenderTarget(0, &g.saved_rt);
   if (FAILED(g.dev->GetDepthStencilSurface(&g.saved_ds)))
      g.saved_ds = 0;
   g.dev->GetViewport(&g.saved_vp);
#if defined(_XBOX)
   /* the frontend sets its shaders, textures and states for each draw: only the target and the
      viewport are given back (the render states read back on the console are not reliable) */
   g.acquired = 1;
   g.cur_valid = 0;
   release_graves();
#else
   if (!g.sb)
      g.dev->CreateStateBlock(D3DSBT_ALL, &g.sb);
   else
      g.sb->Capture();
   g.in_scene = SUCCEEDED(g.dev->BeginScene());
   g.acquired = 1;
   g.cur_valid = 0;
#endif
}

#if defined(_XBOX)
static void resolve_slot(int k);
#endif

extern "C" void YglSubRelease(void)
{
   if (!g.acquired || !g.dev)
      return;
#if defined(_XBOX)
   {
      int i;
      /* the textures hold the images when the next frame samples them */
      for (i = 0; i < g.nslots; i++)
         if (g.slot[i].owner && g.slot[i].dirty)
            resolve_slot(i);
      /* What XBOX_SetupQuadState (Salvia) does not set again and is changed here: the same as
         RestoreFrontendStates of pcsxr-360 (its overlay blends with SRCALPHA/INVSRCALPHA taking
         BLENDOP ADD for granted; without a depth surface ZENABLE has to be off). */
      g.dev->SetRenderState(D3DRS_ZENABLE, D3DZB_FALSE);
      g.dev->SetRenderState(D3DRS_ZWRITEENABLE, FALSE);
      g.dev->SetRenderState(D3DRS_ZFUNC, D3DCMP_LESSEQUAL);
      g.dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
      g.dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
      g.dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
      g.dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
      g.dev->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
      g.dev->SetRenderState(D3DRS_SRCBLEND, D3DBLEND_ONE);
      g.dev->SetRenderState(D3DRS_DESTBLEND, D3DBLEND_ZERO);
      g.dev->SetRenderState(D3DRS_BLENDOPALPHA, D3DBLENDOP_ADD);
      g.dev->SetRenderState(D3DRS_SRCBLENDALPHA, D3DBLEND_ONE);
      g.dev->SetRenderState(D3DRS_DESTBLENDALPHA, D3DBLEND_ZERO);
      g.dev->SetRenderState(D3DRS_BLENDFACTOR, 0xFFFFFFFF);
      g.dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
      g.dev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                                    D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
      g.dev->SetRenderState(D3DRS_HALFPIXELOFFSET, FALSE);
      g.dev->SetRenderState(D3DRS_HIZENABLE, D3DHIZ_AUTOMATIC);
      g.dev->SetRenderState(D3DRS_HIZWRITEENABLE, D3DHIZ_AUTOMATIC);
      for (i = 0; i < MAX_UNITS; i++)
      {
         g.dev->SetTexture(i, NULL);
         g.dev->SetSamplerState(i, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
         g.dev->SetSamplerState(i, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
         g.dev->SetSamplerState(i, D3DSAMP_MINFILTER, D3DTEXF_LINEAR);
         g.dev->SetSamplerState(i, D3DSAMP_MAGFILTER, D3DTEXF_LINEAR);
         g.dev->SetSamplerState(i, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
      }
      g.dev->SetPixelShader(NULL);
      g.dev->SetVertexShader(NULL);
      /* the target last (it also sets the viewport to the whole back buffer) */
      if (g.saved_rt)
         g.dev->SetRenderTarget(0, g.saved_rt);
      g.dev->SetDepthStencilSurface(g.saved_ds);
   }
#else
   if (g.in_scene)
      g.dev->EndScene();
   g.in_scene = 0;
   if (g.sb)
      g.sb->Apply();
   g.dev->SetRenderTarget(0, g.saved_rt);
   g.dev->SetDepthStencilSurface(g.saved_ds);
   g.dev->SetViewport(&g.saved_vp);
#endif
   GLSUB_SAFE_RELEASE(g.saved_rt);
   GLSUB_SAFE_RELEASE(g.saved_ds);
   g.acquired = 0;
   g.cur_valid = 0;
}

/* ======================================================================
 * Resolve (Xbox 360): EDRAM -> texture, never past the texture
 * ==================================================================== */
#if defined(_XBOX)
static void resolve_to(IDirect3DTexture9 *tex, int w, int h)
{
   D3DRECT r;
   D3DPOINT pt;
   D3DSURFACE_DESC d;
   if (!tex || FAILED(tex->GetLevelDesc(0, &d)))
      return;
   if (w > (int)d.Width) w = (int)d.Width;
   if (h > (int)d.Height) h = (int)d.Height;
   if (w <= 0 || h <= 0)
      return;
   r.x1 = 0;
   r.y1 = 0;
   /* multiples of 8; the texture memory is padded to 32x32 tiles */
   r.x2 = (w + 7) & ~7;
   r.y2 = (h + 7) & ~7;
   pt.x = 0;
   pt.y = 0;
   g.dev->Resolve(D3DRESOLVE_RENDERTARGET0, &r, tex, &pt, 0, 0, NULL, 0.0f, 0, NULL);
}

static void resolve_slot(int k)
{
   GlsubSlot *s = &g.slot[k];
   GlsubTex *t = tex_get(s->owner);
   if (!s->dirty)
      return;
   s->dirty = 0;
   if (!t || t->kind != TEX_RT || !t->t || !s->c)
      return;
   g.dev->SetRenderTarget(0, s->c);
   resolve_to(t->t, t->w, t->h);
   t->has_content = 1;
   g.cur_valid = 0;
}

static void resolve_out(void)
{
   if (!g.out_dirty || !g.out_tex || !g.e_out)
      return;
   g.out_dirty = 0;
   DG(dg.resolves++);
   g.dev->SetRenderTarget(0, g.e_out);
   resolve_to(g.out_tex, (g.e_out_w < g.out_w) ? g.e_out_w : g.out_w, (g.e_out_h < g.out_h) ? g.e_out_h : g.out_h);
   g.cur_valid = 0;
}

/* ======================================================================
 * EDRAM layout (Xbox 360)
 * ==================================================================== */
static void edram_free(void)
{
   int i;
   GLSUB_SAFE_RELEASE(g.e_out);
   GLSUB_SAFE_RELEASE(g.e_out_ds);
   for (i = 0; i < MAX_SLOTS; i++)
   {
      GlsubTex *t = tex_get(g.slot[i].owner);
      if (t)
         t->slot = -1;
      GLSUB_SAFE_RELEASE(g.slot[i].c);
      GLSUB_SAFE_RELEASE(g.slot[i].ds);
      memset(&g.slot[i], 0, sizeof(g.slot[i]));
   }
   g.nslots = 0;
   g.e_out_w = g.e_out_h = g.e_fbo_w = g.e_fbo_h = 0;
   g.cur_valid = 0;
}

static int edram_layout(int ow, int oh, int fw, int fh)
{
   D3DSURFACE_PARAMETERS sp;
   UINT oc, od, fc, fd, base, per;
   HRESULT hr;
   int i, n;
   if (g.e_out && g.nslots > 0 && ow == g.e_out_w && oh == g.e_out_h && fw == g.e_fbo_w && fh == g.e_fbo_h)
      return 1;
   /* what the old surfaces hold goes to the textures first */
   for (i = 0; i < g.nslots; i++)
      if (g.slot[i].owner && g.slot[i].dirty)
         resolve_slot(i);
   resolve_out();
   g.dev->BlockUntilIdle();
   edram_free();
   {
      IDirect3DSurface9 *bb = 0;
      g.fb_tiles = 0;
      if (SUCCEEDED(g.dev->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &bb)) && bb)
      {
         D3DSURFACE_DESC d;
         if (SUCCEEDED(bb->GetDesc(&d)))
            g.fb_tiles = XGSurfaceSize(d.Width, d.Height, d.Format, d.MultiSampleType);
         bb->Release();
      }
   }
   base = g.fb_tiles;
   oc = XGSurfaceSize(ow, oh, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE);
   od = XGSurfaceSize(ow, oh, D3DFMT_D24S8, D3DMULTISAMPLE_NONE);
   fc = XGSurfaceSize(fw, fh, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE);
   fd = XGSurfaceSize(fw, fh, D3DFMT_D24S8, D3DMULTISAMPLE_NONE);
   per = fc + fd;
   if (base + oc + od + per > 2048)
   {
      glsub_log("EDRAM: no room (frontend %u + output %u + objects %u tiles of 2048)", base, oc + od, per);
      return 0;
   }
   n = (int)((2048 - base - oc - od) / per);
   if (n > MAX_SLOTS)
      n = MAX_SLOTS;
   memset(&sp, 0, sizeof(sp));
   sp.Base = base;
   hr = g.dev->CreateRenderTarget(ow, oh, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &g.e_out, &sp);
   if (SUCCEEDED(hr))
   {
      memset(&sp, 0, sizeof(sp));
      sp.Base = base + oc;
      hr = g.dev->CreateDepthStencilSurface(ow, oh, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &g.e_out_ds, &sp);
   }
   for (i = 0; i < n && SUCCEEDED(hr); i++)
   {
      memset(&sp, 0, sizeof(sp));
      sp.Base = base + oc + od + (UINT)i * per;
      hr = g.dev->CreateRenderTarget(fw, fh, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &g.slot[i].c, &sp);
      if (SUCCEEDED(hr))
      {
         memset(&sp, 0, sizeof(sp));
         sp.Base = base + oc + od + (UINT)i * per + fc;
         hr = g.dev->CreateDepthStencilSurface(fw, fh, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &g.slot[i].ds, &sp);
      }
   }
   if (FAILED(hr))
   {
      glsub_log("EDRAM surfaces: 0x%08X", (unsigned)hr);
      edram_free();
      return 0;
   }
   g.nslots = n;
   g.e_out_w = ow; g.e_out_h = oh;
   g.e_fbo_w = fw; g.e_fbo_h = fh;
   glsub_log("EDRAM: frontend %u tiles, base %u, output %dx%d, objects %dx%d (%d slots)", g.fb_tiles, base, ow, oh, fw, fh, n);
   return 1;
}
#endif /* _XBOX */

/* ======================================================================
 * Textures
 * ==================================================================== */
static void tex_free_d3d(GlsubTex *t)
{
#if defined(_XBOX)
   int i;
   if (t->kind == TEX_CPU)
   {
      for (i = 0; i < 3; i++)
      {
         bury(t->ring[i]);
         t->ring[i] = 0;
         t->fence_ok[i] = 0;
         t->ring_full[i] = 0;
      }
      t->t = 0;
   }
   else
   {
      bury(t->t);
      t->t = 0;
   }
   free(t->rhist);
   t->rhist = 0;
   free(t->shadow);
   t->shadow = 0;
   if (t->slot >= 0 && t->slot < MAX_SLOTS)
   {
      g.slot[t->slot].owner = 0;
      g.slot[t->slot].dirty = 0;
      g.slot[t->slot].restore = 0;
   }
   t->slot = -1;
#else
   bury(t->t);
   t->t = 0;
   bury(t->copy);
   t->copy = 0;
#endif
   t->kind = TEX_NONE;
   t->has_content = 0;
   g.cur_valid = 0;
}

/* storage of the kind asked for; another kind is made again (the image is lost) */
static int tex_make(GlsubTex *t, int kind)
{
   HRESULT hr;
   if (t->kind == kind)
      return 1;
   if (t->w <= 0 || t->h <= 0 || !g.dev)
      return 0;
   if (t->kind != TEX_NONE)
      tex_free_d3d(t);
   if (kind == TEX_CPU)
   {
#if defined(_XBOX)
      int i;
      for (i = 0; i < 3; i++)
      {
         hr = g.dev->CreateTexture(t->w, t->h, 1, 0, D3DFMT_LIN_A8R8G8B8, D3DPOOL_DEFAULT, &t->ring[i], NULL);
         if (FAILED(hr))
         {
            glsub_log("texture %dx%d: 0x%08X", t->w, t->h, (unsigned)hr);
            t->kind = TEX_CPU;
            tex_free_d3d(t);
            return 0;
         }
         t->fence_ok[i] = 0;
         t->ring_full[i] = 0;
      }
      t->rhist = (unsigned char *)malloc(2 * (size_t)t->h);
      if (t->rhist)
         memset(t->rhist, 1, 2 * (size_t)t->h);
      t->ri = 0;
      t->t = t->ring[0];
#else
      hr = g.dev->CreateTexture(t->w, t->h, 1, D3DUSAGE_DYNAMIC, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t->t, NULL);
      if (FAILED(hr))
         hr = g.dev->CreateTexture(t->w, t->h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &t->t, NULL);
      if (FAILED(hr))
      {
         glsub_log("texture %dx%d: 0x%08X", t->w, t->h, (unsigned)hr);
         t->t = 0;
         return 0;
      }
#endif
   }
   else if (kind == TEX_RT)
   {
#if defined(_XBOX)
      /* destination of Resolve: tiled */
      hr = g.dev->CreateTexture(t->w, t->h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t->t, NULL);
      t->slot = -1;
#else
      hr = g.dev->CreateTexture(t->w, t->h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t->t, NULL);
#endif
      if (FAILED(hr))
      {
         glsub_log("render target %dx%d: 0x%08X", t->w, t->h, (unsigned)hr);
         t->t = 0;
         return 0;
      }
   }
   t->kind = kind;
   t->has_content = 0;
   return 1;
}

#if defined(_XBOX)
/* the image of a texture of the CPU into its shadow copy (once; reads GPU memory, slow) */
static int tex_shadow_make(GlsubTex *t)
{
   D3DLOCKED_RECT lr;
   int y;
   if (t->shadow)
      return 1;
   t->shadow = (unsigned char *)malloc((size_t)t->w * t->h * 4);
   if (!t->shadow)
      return 0;
   memset(t->shadow, 0, (size_t)t->w * t->h * 4);
   if (t->t)
   {
      g.dev->BlockUntilIdle();
      if (SUCCEEDED(t->t->LockRect(0, &lr, NULL, D3DLOCK_READONLY)))
      {
         for (y = 0; y < t->h; y++)
            memcpy(t->shadow + (size_t)y * t->w * 4, (const unsigned char *)lr.pBits + (size_t)y * lr.Pitch, (size_t)t->w * 4);
         t->t->UnlockRect(0);
      }
   }
   return 1;
}

/* Next texture of the ring for an update. touched[y]: rows changed by this update; full: the
   whole image (pitch w x 4) or NULL, then it comes from the shadow copy. */
static void tex_ring_update(GlsubTex *t, const unsigned char *touched, const unsigned char *full)
{
   D3DLOCKED_RECT lr;
   const unsigned char *base = full ? full : t->shadow;
   int y, all;
   if (!base)
      return;
   /* the next texture of the ring, once the GPU is done with it */
   t->fence[t->ri] = g.dev->InsertFence();
   t->fence_ok[t->ri] = 1;
   t->ri = (t->ri + 1) % 3;
   if (t->fence_ok[t->ri] && g.dev->IsFencePending(t->fence[t->ri]))
      g.dev->BlockOnFence(t->fence[t->ri]);
   t->fence_ok[t->ri] = 0;
   t->t = t->ring[t->ri];
   all = !t->ring_full[t->ri] || !t->rhist;
   if (FAILED(t->t->LockRect(0, &lr, NULL, 0)))
      return;
   for (y = 0; y < t->h; y++)
      if (all || touched[y] || t->rhist[y] || t->rhist[t->h + y])
         memcpy((unsigned char *)lr.pBits + (size_t)y * lr.Pitch, base + (size_t)y * t->w * 4, (size_t)t->w * 4);
   t->t->UnlockRect(0);
   t->ring_full[t->ri] = 1;
   if (t->rhist)
   {
      memmove(t->rhist + t->h, t->rhist, (size_t)t->h);
      memcpy(t->rhist, touched, (size_t)t->h);
   }
}
#endif

/* CPU data into a rectangle of a texture (pitch = width x 4). full: the whole image with pitch
   t->w x 4 when the caller has it (an update of everything, or a pixel buffer that holds all). */
static void tex_cpu_write(GlsubTex *t, int x0, int y0, int w, int h, const unsigned char *src, const unsigned char *full)
{
   int y;
   if (!tex_make(t, TEX_CPU))
      return;
#if defined(_XBOX)
   {
      unsigned char *touched = (unsigned char *)malloc((size_t)t->h);
      if (!touched)
         return;
      memset(touched, 0, (size_t)t->h);
      for (y = 0; y < h; y++)
         touched[y0 + y] = 1;
      if (!full || t->shadow)
      {
         /* the shadow copy keeps the rows this update does not bring */
         if (tex_shadow_make(t))
            for (y = 0; y < h; y++)
               memcpy(t->shadow + ((size_t)(y0 + y) * t->w + x0) * 4, src + (size_t)y * w * 4, (size_t)w * 4);
      }
      tex_ring_update(t, touched, full);
      free(touched);
   }
#else
   {
      D3DLOCKED_RECT lr;
      RECT r;
      const int whole = (x0 == 0 && y0 == 0 && w == t->w && h == t->h);
      r.left = x0;
      r.top = y0;
      r.right = x0 + w;
      r.bottom = y0 + h;
      (void)full;
      if (FAILED(t->t->LockRect(0, &lr, whole ? NULL : &r, 0)))
         return;
      for (y = 0; y < h; y++)
         memcpy((unsigned char *)lr.pBits + (size_t)y * lr.Pitch, src + (size_t)y * w * 4, (size_t)w * 4);
      t->t->UnlockRect(0);
   }
#endif
}

/* ======================================================================
 * Output texture (default framebuffer)
 * ==================================================================== */
static int out_make(void)
{
   HRESULT hr;
   int w = g.out_w, h = g.out_h;
   if (w <= 0 || h <= 0)
      return 0;
   if (g.out_tex)
   {
      D3DSURFACE_DESC d;
      g.out_tex->GetLevelDesc(0, &d);
      if ((int)d.Width != w || (int)d.Height != h)
      {
         /* the frontend draws the one it has until YglSubOutputTexture gives it the new one */
         if (g.out_tex == g.out_given && !g.out_keep)
            g.out_keep = g.out_tex;
         else
            bury(g.out_tex);
         g.out_tex = 0;
#if !defined(_XBOX)
         GLSUB_SAFE_RELEASE(g.out_ds);
#endif
      }
   }
   if (!g.out_tex)
   {
#if defined(_XBOX)
      hr = g.dev->CreateTexture(w, h, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g.out_tex, NULL);
#else
      hr = g.dev->CreateTexture(w, h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &g.out_tex, NULL);
      if (SUCCEEDED(hr))
         hr = g.dev->CreateDepthStencilSurface(w, h, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &g.out_ds, NULL);
#endif
      if (FAILED(hr))
      {
         glsub_log("output %dx%d: 0x%08X", w, h, (unsigned)hr);
         GLSUB_SAFE_RELEASE(g.out_tex);
         return 0;
      }
   }
   return 1;
}

/* ======================================================================
 * Targets
 * ==================================================================== */
#if defined(_XBOX)
/* the EDRAM slot of texture id: kept, free, or taken from the least recently used */
static int slot_for(GLuint id)
{
   GlsubTex *t = tex_get(id);
   int i, k = -1;
   if (!t)
      return -1;
   if (t->slot >= 0 && t->slot < g.nslots && g.slot[t->slot].owner == id)
      k = t->slot;
   else
   {
      for (i = 0; i < g.nslots; i++)
         if (!g.slot[i].owner)
         {
            k = i;
            break;
         }
      if (k < 0)
      {
         k = 0;
         for (i = 1; i < g.nslots; i++)
            if (g.slot[i].lru < g.slot[k].lru)
               k = i;
         if (g.slot[k].dirty)
            resolve_slot(k);
         if (tex_get(g.slot[k].owner))
            tex_get(g.slot[k].owner)->slot = -1;
      }
      g.slot[k].owner = id;
      g.slot[k].dirty = 0;
      g.slot[k].restore = t->has_content;
      t->slot = k;
   }
   g.slot[k].lru = ++g.lru_tick;
   return k;
}
#endif

/* binds the target of g.draw_fbo; 0 when there is none */
static int target_bind(void)
{
   if (g.cur_valid && g.cur_fbo == g.draw_fbo)
   {
      GlsubFbo *f = fbo_get(g.cur_fbo);
      if (g.cur_fbo == 0 || (f && f->color == g.cur_color))
         return 1;
   }
   if (!g.dev)
      return 0;
   acquire();
   if (g.draw_fbo == 0)
   {
      if (!out_make())
         return 0;
#if defined(_XBOX)
      if (!edram_layout(g.out_w, g.out_h, g.want_fbo_w ? g.want_fbo_w : 8, g.want_fbo_h ? g.want_fbo_h : 8))
         return 0;
      g.dev->SetRenderTarget(0, g.e_out);
      g.dev->SetDepthStencilSurface(g.e_out_ds);
      g.cur_slot = -1;
#else
      {
         IDirect3DSurface9 *s = 0;
         if (FAILED(g.out_tex->GetSurfaceLevel(0, &s)) || !s)
            return 0;
         g.dev->SetRenderTarget(0, s);
         s->Release();
         g.dev->SetDepthStencilSurface(g.out_ds);
      }
#endif
      g.cur_color = 0;
      g.cur_w = g.out_w;
      g.cur_h = g.out_h;
      g.cur_flip = 0;
      g.cur_has_ds = 1;
   }
   else
   {
      GlsubFbo *f = fbo_get(g.draw_fbo);
      GlsubTex *t = f ? tex_get(f->color) : 0;
      if (!t || t->w <= 0 || t->h <= 0)
         return 0;
      if (!tex_make(t, TEX_RT))
         return 0;
#if defined(_XBOX)
      {
         int k;
         if (t->w > g.want_fbo_w) g.want_fbo_w = t->w;
         if (t->h > g.want_fbo_h) g.want_fbo_h = t->h;
         if (!edram_layout(g.out_w > 0 ? g.out_w : 320, g.out_h > 0 ? g.out_h : 224, g.want_fbo_w, g.want_fbo_h))
            return 0;
         k = slot_for(f->color);
         if (k < 0)
            return 0;
         g.dev->SetRenderTarget(0, g.slot[k].c);
         g.dev->SetDepthStencilSurface(g.slot[k].ds);
         g.cur_slot = k;
         g.cur_has_ds = (rb_get(f->depth) || rb_get(f->stencil)) ? 1 : 0;
      }
#else
      {
         IDirect3DSurface9 *s = 0;
         GlsubRb *rb = rb_get(f->depth);
         if (!rb)
            rb = rb_get(f->stencil);
         if (FAILED(t->t->GetSurfaceLevel(0, &s)) || !s)
            return 0;
         g.dev->SetRenderTarget(0, s);
         s->Release();
         if (rb && rb->ds && rb->w >= t->w && rb->h >= t->h)
         {
            g.dev->SetDepthStencilSurface(rb->ds);
            g.cur_has_ds = 1;
         }
         else
         {
            g.dev->SetDepthStencilSurface(NULL);
            g.cur_has_ds = 0;
         }
      }
#endif
      g.cur_color = f->color;
      g.cur_w = t->w;
      g.cur_h = t->h;
      g.cur_flip = 1;
   }
   g.cur_fbo = g.draw_fbo;
   g.cur_valid = 1;
   return 1;
}

/* the drawing went to the bound target */
static void target_drawn(void)
{
#if defined(_XBOX)
   if (g.cur_fbo == 0)
      g.out_dirty = 1;
   else if (g.cur_slot >= 0)
      g.slot[g.cur_slot].dirty = 1;
#else
   GlsubTex *t;
   if (g.cur_fbo != 0 && (t = tex_get(g.cur_color)) != 0)
      t->has_content = 1;
#endif
}

/* Direct3D viewport for the OpenGL viewport on the bound target */
static void viewport_for(int x, int y, int w, int h, D3DVIEWPORT9 *vp)
{
   int top = g.cur_flip ? y : g.cur_h - y - h;
   int x1 = x + w, y1 = top + h;
   if (x < 0) x = 0;
   if (top < 0) top = 0;
   if (x1 > g.cur_w) x1 = g.cur_w;
   if (y1 > g.cur_h) y1 = g.cur_h;
   if (x1 < x) x1 = x;
   if (y1 < top) y1 = top;
   vp->X = (DWORD)x;
   vp->Y = (DWORD)top;
   vp->Width = (DWORD)(x1 - x);
   vp->Height = (DWORD)(y1 - top);
   vp->MinZ = 0.0f;
   vp->MaxZ = 1.0f;
}

/* ======================================================================
 * Shaders
 * ==================================================================== */
static const char s_vs_prelude[] =
   "float4 glsub_vsc : register(c255);\n"
   "float4 glsub_pos(float4 p)\n"
   "{\n"
   "  float4 r = p;\n"
   "  r.y = p.y * glsub_vsc.x;\n"
   "  r.x = r.x - glsub_vsc.y * p.w;\n"
   "  r.y = r.y + glsub_vsc.z * p.w;\n"
   "  r.z = (p.z + p.w) * 0.5;\n"
   "  return r;\n"
   "}\n";

static const char s_ps_prelude[] =
   "float4 glsub_psc : register(c223);\n"
#if defined(_XBOX)
   /* linear A8R8G8B8 written as bytes R, G, B, A: a = R, r = G, g = B, b = A */
   "float4 glsub_cpu(float4 c) { return c.argb; }\n"
#else
   /* A8R8G8B8 in memory B, G, R, A, written as R, G, B, A: b = R, g = G, r = B, a = A */
   "float4 glsub_cpu(float4 c) { return c.bgra; }\n"
#endif
   /* a macro: the Xbox 360 shader compiler does not take samplers as parameters well */
   "#define glsub_fetch_cpu(s, p, size) glsub_cpu(tex2Dlod(s, float4(((p) + 0.5) / (size), 0.0, 0.0)))\n"
   "float2 glsub_fragcoord(float2 vpos)\n"
   "{\n"
   "  float2 f = floor(vpos) + 0.5;\n"
   "  f.y = glsub_psc.x > 0.5 ? f.y : glsub_psc.y - f.y;\n"
   "  return f;\n"
   "}\n";

static void shader_release_d3d(GlsubShader *s)
{
#if defined(_XBOX)
   if ((s->vs || s->ps) && g.dev)
      g.dev->BlockUntilIdle();
#endif
   GLSUB_SAFE_RELEASE(s->vs);
   GLSUB_SAFE_RELEASE(s->ps);
}

static int compile_hlsl(const char *prelude, const char *src, const char *profile, LPD3DXBUFFER *code,
                        LPD3DXCONSTANTTABLE *ctab, char **log)
{
   LPD3DXBUFFER err = 0;
   size_t n1 = strlen(prelude), n2 = strlen(src);
   char *all = (char *)malloc(n1 + n2 + 1);
   HRESULT hr;
   if (!all)
      return 0;
   memcpy(all, prelude, n1);
   memcpy(all + n1, src, n2 + 1);
   hr = D3DXCompileShader(all, (UINT)(n1 + n2), NULL, NULL, "main", profile, 0, code, &err, ctab);
   free(all);
   if (err)
   {
      const char *m = (const char *)err->GetBufferPointer();
      if (m && *m)
      {
         free(*log);
         *log = dup_str(m);
      }
      err->Release();
   }
   if (FAILED(hr))
   {
      glsub_log("%s: 0x%08X %.200s", profile, (unsigned)hr, *log ? *log : "");
      GLSUB_SAFE_RELEASE(*code);
      GLSUB_SAFE_RELEASE(*ctab);
      return 0;
   }
   return 1;
}

static void read_consts(GlsubShader *s, LPD3DXCONSTANTTABLE ctab)
{
   D3DXCONSTANTTABLE_DESC td;
   UINT i;
   s->nc = 0;
   if (!ctab || FAILED(ctab->GetDesc(&td)))
      return;
   for (i = 0; i < td.Constants && s->nc < MAX_UNIFORM; i++)
   {
      D3DXHANDLE h = ctab->GetConstant(NULL, i);
      D3DXCONSTANT_DESC cd;
      UINT n = 1;
      GlsubConst *c;
      if (!h || FAILED(ctab->GetConstantDesc(h, &cd, &n)) || !cd.Name)
         continue;
      if (strncmp(cd.Name, "glsub_", 6) == 0)
         continue;
      c = &s->c[s->nc++];
      strncpy(c->name, cd.Name, sizeof(c->name) - 1);
      c->name[sizeof(c->name) - 1] = 0;
      c->set = (int)cd.RegisterSet;
      c->reg = (int)cd.RegisterIndex;
      c->cnt = (int)cd.RegisterCount;
      if (c->cnt < 1) c->cnt = 1;
      if (c->cnt > 4) c->cnt = 4;
   }
}

/* ======================================================================
 * Internal programs (Xbox 360: texture -> EDRAM)
 * ==================================================================== */
#if defined(_XBOX)
static const char s_copy_vs[] =
   "struct VO { float4 pos : POSITION; float2 uv : TEXCOORD0; };\n"
   "VO main(float4 p : TEXCOORD0, float4 t : TEXCOORD1)\n"
   "{\n"
   "  VO o;\n"
   "  o.pos = float4(p.xy, 0.0, 1.0);\n"
   "  o.uv = t.xy;\n"
   "  return o;\n"
   "}\n";

static const char s_copy_ps[] =
   "sampler2D s_src : register(s0);\n"
   "float4 main(float2 uv : TEXCOORD0) : COLOR0\n"
   "{\n"
   "  return tex2D(s_src, uv);\n"
   "}\n";

static int create_copy_prog(void)
{
   LPD3DXBUFFER code = 0;
   LPD3DXCONSTANTTABLE ctab = 0;
   char *log = 0;
   int ok = 0;
   if (g.copy_prog.vs && g.copy_prog.ps)
      return 1;
   if (compile_hlsl("", s_copy_vs, "vs_3_0", &code, &ctab, &log))
   {
      ok = SUCCEEDED(g.dev->CreateVertexShader((const DWORD *)code->GetBufferPointer(), &g.copy_prog.vs));
      GLSUB_SAFE_RELEASE(code);
      GLSUB_SAFE_RELEASE(ctab);
   }
   if (ok && compile_hlsl("", s_copy_ps, "ps_3_0", &code, &ctab, &log))
   {
      ok = SUCCEEDED(g.dev->CreatePixelShader((const DWORD *)code->GetBufferPointer(), &g.copy_prog.ps));
      GLSUB_SAFE_RELEASE(code);
      GLSUB_SAFE_RELEASE(ctab);
   }
   else
      ok = 0;
   free(log);
   return ok;
}

/* the image of the texture of the bound slot into the EDRAM */
static void slot_restore(void)
{
   GlsubSlot *s;
   GlsubTex *t;
   GlsubVertex v[6];
   D3DVIEWPORT9 vp;
   static const float pos[6][2] = { { -1, 1 }, { 1, 1 }, { -1, -1 }, { 1, 1 }, { 1, -1 }, { -1, -1 } };
   static const float uv[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 1, 0 }, { 1, 1 }, { 0, 1 } };
   int i;
   if (g.cur_slot < 0)
      return;
   s = &g.slot[g.cur_slot];
   if (!s->restore)
      return;
   s->restore = 0;
   t = tex_get(s->owner);
   if (!t || !t->t || !create_copy_prog())
      return;
   memset(v, 0, sizeof(v));
   for (i = 0; i < 6; i++)
   {
      v[i].a[0][0] = pos[i][0];
      v[i].a[0][1] = pos[i][1];
      v[i].a[0][3] = 1.0f;
      v[i].a[1][0] = uv[i][0];
      v[i].a[1][1] = uv[i][1];
   }
   vp.X = 0;
   vp.Y = 0;
   vp.Width = (DWORD)t->w;
   vp.Height = (DWORD)t->h;
   vp.MinZ = 0.0f;
   vp.MaxZ = 1.0f;
   g.dev->SetViewport(&vp);
   g.dev->SetRenderState(D3DRS_VIEWPORTENABLE, TRUE);
   g.dev->SetRenderState(D3DRS_ZENABLE, FALSE);
   g.dev->SetRenderState(D3DRS_STENCILENABLE, FALSE);
   g.dev->SetRenderState(D3DRS_ALPHABLENDENABLE, FALSE);
   g.dev->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
   g.dev->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
   g.dev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                                 D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
   g.dev->SetRenderState(D3DRS_HALFPIXELOFFSET, TRUE);
   g.dev->SetVertexDeclaration(g.decl);
   g.dev->SetVertexShader(g.copy_prog.vs);
   g.dev->SetPixelShader(g.copy_prog.ps);
   g.dev->SetTexture(0, t->t);
   g.dev->SetSamplerState(0, D3DSAMP_MINFILTER, D3DTEXF_POINT);
   g.dev->SetSamplerState(0, D3DSAMP_MAGFILTER, D3DTEXF_POINT);
   g.dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
   g.dev->SetSamplerState(0, D3DSAMP_ADDRESSU, D3DTADDRESS_CLAMP);
   g.dev->SetSamplerState(0, D3DSAMP_ADDRESSV, D3DTADDRESS_CLAMP);
   g.dev->DrawPrimitiveUP(D3DPT_TRIANGLELIST, 2, v, sizeof(GlsubVertex));
}
#endif

static int create_internal(void)
{
   static const D3DVERTEXELEMENT9 el[] =
   {
      { 0, 0, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
      { 0, 16, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 1 },
      { 0, 32, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 2 },
      { 0, 48, D3DDECLTYPE_FLOAT4, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 3 },
      D3DDECL_END()
   };
   if (FAILED(g.dev->CreateVertexDeclaration(el, &g.decl)))
   {
      glsub_log("vertex declaration");
      return 0;
   }
   return 1;
}

/* ======================================================================
 * Objects of a previous game (the device stays for the next one)
 * ==================================================================== */
static void free_all_objects(void)
{
   GLuint i;
   for (i = 1; i < MAX_PROG; i++)
      if (s_prog[i].used) glsub_DeleteProgram(i);
   for (i = 1; i < MAX_SHADER; i++)
      if (s_shader[i].used) glsub_DeleteShader(i);
   for (i = 1; i < MAX_FBO; i++)
      if (s_fbo[i].used) glsub_DeleteFramebuffers(1, &i);
   for (i = 1; i < MAX_RB; i++)
      if (s_rb[i].used) glsub_DeleteRenderbuffers(1, &i);
   for (i = 1; i < MAX_BUF; i++)
      if (s_buf[i].used) glsub_DeleteBuffers(1, &i);
   for (i = 1; i < MAX_TEX; i++)
      if (s_tex[i].used) glsub_DeleteTextures(1, &i);
}

static void reset_gl_state(void)
{
   int i;
   g.err = GL_NO_ERROR;
   g.unit = 0;
   for (i = 0; i < MAX_UNITS; i++)
      g.unit_tex[i] = 0;
   g.prog = 0;
   g.draw_fbo = g.read_fbo = g.rb_bound = 0;
   g.buf_array = g.buf_unpack = g.buf_pack = 0;
   memset(g.attr, 0, sizeof(g.attr));
   g.blend = g.depth = g.stencil = 0;
   g.bsrc = GL_ONE;
   g.bdst = GL_ZERO;
   g.dfunc = GL_LESS;
   g.dmask = 1;
   g.sfunc = GL_ALWAYS;
   g.sref = 0;
   g.smask = g.swmask = 0xFFFFFFFFu;
   g.sfail = g.szfail = g.spass = GL_KEEP;
   g.cmask = 0xF;
   g.ccolor[0] = g.ccolor[1] = g.ccolor[2] = g.ccolor[3] = 0.0f;
   g.cdepth = 1.0f;
   g.cstencil = 0;
   g.vp[0] = g.vp[1] = 0;
   g.vp[2] = g.out_w;
   g.vp[3] = g.out_h;
   g.cur_valid = 0;
}

extern "C" int YglSubAttach(void *device)
{
   if (!device)
      return 0;
   if (g.dev == (IDirect3DDevice9 *)device)
   {
      /* another game: the frontend has no texture of ours now */
      free_all_objects();
      reset_gl_state();
      g.out_given = 0;
      bury(g.out_keep);
      g.out_keep = 0;
      return 1;
   }
   memset(&g, 0, sizeof(g));
   g.dev = (IDirect3DDevice9 *)device;
   g.out_w = 320;
   g.out_h = 224;
   reset_gl_state();
#if defined(_XBOX)
   g.cur_slot = -1;
#endif
   if (!create_internal())
   {
      g.dev = 0;
      return 0;
   }
   glsub_log("Direct3D 9 ready");
   return 1;
}

/* [yabause] The end of a game (retro_unload_game): everything made on the device is released. Salvia
   unloads the core after every game and loads it again for the next one (switchDynamicCore), so this
   module starts from zero then and YglSubAttach cannot free what the previous game left: its textures
   (the 2048x1024 atlas alone is three 8 MB textures on the Xbox 360, and an 8 MB copy in memory), render
   targets, EDRAM surfaces, shaders, pixel buffers and vertex arrays stayed allocated, game after game.
   The vertex declaration stays on the Xbox 360, and on Windows when the device still has it set (the
   frontend may draw before it sets its own): a few bytes. */
extern "C" void YglSubDetach(void)
{
   if (!g.dev)
      return;
   if (g.acquired)
      YglSubRelease();
#if defined(_XBOX)
   /* the GPU must be done with all of it: the console releases at once */
   g.dev->BlockUntilIdle();
#endif
   free_all_objects();
#if defined(_XBOX)
   edram_free();
   GLSUB_SAFE_RELEASE(g.copy_prog.vs);
   GLSUB_SAFE_RELEASE(g.copy_prog.ps);
#else
   GLSUB_SAFE_RELEASE(g.out_ds);
   GLSUB_SAFE_RELEASE(g.sb);
#endif
   if (g.out_keep && g.out_keep != g.out_tex)
      bury(g.out_keep);
   g.out_keep = 0;
   bury(g.out_tex);
   g.out_tex = 0;
   g.out_given = 0;
#if defined(_XBOX)
   release_graves();
#endif
#if !defined(_XBOX)   /* GetVertexDeclaration adds a reference on Windows; the console is not relied upon for that */
   if (g.decl)
   {
      IDirect3DVertexDeclaration9 *cur = 0;
      if (SUCCEEDED(g.dev->GetVertexDeclaration(&cur)) && cur != g.decl)
         GLSUB_SAFE_RELEASE(g.decl);
      if (cur)
         cur->Release();
   }
#endif
   free(g.verts);
   memset(&g, 0, sizeof(g));
   memset(&dg, 0, sizeof(dg));
}

extern "C" void *YglSubOutputTexture(unsigned *width, unsigned *height, int *changed)
{
   *width = (unsigned)g.out_w;
   *height = (unsigned)g.out_h;
   *changed = 0;
#if YAB_DIAG_ENABLED
   dg.frames++;
   if (dg.frames <= 3 || (dg.frames % 600) == 0)
   {
      glsub_log("[diag] frame %u: draws %u (output %u) clears %u (output %u) skipped prog %u target %u viewport %u, resolves %u, out %dx%d tex %p dirty %d",
                dg.frames, dg.draws, dg.draws_out, dg.clears, dg.clears_out, dg.skip_prog, dg.skip_target, dg.skip_vp,
                dg.resolves, g.out_w, g.out_h, (void *)g.out_tex, g.out_dirty);
      dg.draws = dg.draws_out = dg.clears = dg.clears_out = dg.skip_prog = dg.skip_target = dg.skip_vp = dg.resolves = 0;
   }
#endif
   if (!g.dev || !g.out_tex)
      return 0;
#if defined(_XBOX)
   if (g.out_dirty)
   {
      acquire();
      resolve_out();
   }
#endif
   YglSubRelease();
   {
      /* the size of the texture itself: the viewport can announce a new size before the
         texture is made again, and the frontend would read past it */
      D3DSURFACE_DESC d;
      if (SUCCEEDED(g.out_tex->GetLevelDesc(0, &d)))
      {
         if (*width > d.Width) *width = d.Width;
         if (*height > d.Height) *height = d.Height;
      }
   }
   if (g.out_given != g.out_tex || g.out_given_w != *width || g.out_given_h != *height)
   {
      g.out_given = g.out_tex;
      g.out_given_w = *width;
      g.out_given_h = *height;
      if (g.out_keep && g.out_keep != g.out_tex)
      {
         bury(g.out_keep);   /* released once the GPU is idle */
         g.out_keep = 0;
      }
      *changed = 1;
   }
   return g.out_tex;
}

/* ======================================================================
 * OpenGL: state
 * ==================================================================== */
extern "C" {

GLenum glsub_GetError(void)
{
   GLenum e = g.err;
   g.err = GL_NO_ERROR;
   return e;
}

const GLubyte *glsub_GetString(GLenum name)
{
   switch (name)
   {
   case GL_EXTENSIONS: return (const GLubyte *)"GL_EXT_packed_depth_stencil GL_NV_texture_barrier";
   case GL_VERSION: return (const GLubyte *)"3.3 glsub (Direct3D 9)";
   default: return (const GLubyte *)"glsub";
   }
}

void glsub_Enable(GLenum cap)
{
   switch (cap)
   {
   case GL_BLEND: g.blend = 1; break;
   case GL_DEPTH_TEST: g.depth = 1; break;
   case GL_STENCIL_TEST: g.stencil = 1; break;
   default: break;   /* culling, scissor, dither, GL_TEXTURE_2D: not used */
   }
}

void glsub_Disable(GLenum cap)
{
   switch (cap)
   {
   case GL_BLEND: g.blend = 0; break;
   case GL_DEPTH_TEST: g.depth = 0; break;
   case GL_STENCIL_TEST: g.stencil = 0; break;
   default: break;
   }
}

void glsub_BlendFunc(GLenum sfactor, GLenum dfactor) { g.bsrc = sfactor; g.bdst = dfactor; }
void glsub_DepthFunc(GLenum func) { g.dfunc = func; }
void glsub_DepthMask(GLboolean flag) { g.dmask = flag ? 1 : 0; }
void glsub_StencilFunc(GLenum func, GLint ref, GLuint mask) { g.sfunc = func; g.sref = ref; g.smask = mask; }
void glsub_StencilMask(GLuint mask) { g.swmask = mask; }
void glsub_StencilOp(GLenum sfail, GLenum dpfail, GLenum dppass) { g.sfail = sfail; g.szfail = dpfail; g.spass = dppass; }
void glsub_CullFace(GLenum mode) { (void)mode; }
void glsub_PixelStorei(GLenum pname, GLint param) { (void)pname; (void)param; }

void glsub_ColorMask(GLboolean r, GLboolean gg, GLboolean b, GLboolean a)
{
   g.cmask = (r ? 1u : 0u) | (gg ? 2u : 0u) | (b ? 4u : 0u) | (a ? 8u : 0u);
}

void glsub_ClearColor(GLclampf r, GLclampf gg, GLclampf b, GLclampf a)
{
   g.ccolor[0] = r; g.ccolor[1] = gg; g.ccolor[2] = b; g.ccolor[3] = a;
}

void glsub_ClearDepthf(GLclampf d) { g.cdepth = d; }
void glsub_ClearStencil(GLint s) { g.cstencil = s; }

void glsub_Viewport(GLint x, GLint y, GLsizei width, GLsizei height)
{
   g.vp[0] = x; g.vp[1] = y; g.vp[2] = width; g.vp[3] = height;
   /* the default framebuffer is the size of its viewport */
   if (g.draw_fbo == 0 && width > 0 && height > 0 && (width != g.out_w || height != g.out_h))
   {
      g.out_w = width;
      g.out_h = height;
      if (g.cur_fbo == 0)
         g.cur_valid = 0;
   }
}

void glsub_ActiveTexture(GLenum texture)
{
   if (texture >= GL_TEXTURE0 && texture < GL_TEXTURE0 + MAX_UNITS)
      g.unit = texture - GL_TEXTURE0;
   else
      set_err(GL_INVALID_ENUM);
}

/* ======================================================================
 * OpenGL: textures
 * ==================================================================== */
void glsub_GenTextures(GLsizei n, GLuint *textures)
{
   GLsizei k;
   GLuint i = 1;
   for (k = 0; k < n; k++)
   {
      while (i < MAX_TEX && s_tex[i].used)
         i++;
      if (i >= MAX_TEX)
      {
         textures[k] = 0;
         set_err(GL_OUT_OF_MEMORY);
         continue;
      }
      memset(&s_tex[i], 0, sizeof(s_tex[i]));
      s_tex[i].used = 1;
      s_tex[i].minf = GL_LINEAR;
      s_tex[i].magf = GL_LINEAR;
      s_tex[i].wraps = GL_REPEAT;
      s_tex[i].wrapt = GL_REPEAT;
#if defined(_XBOX)
      s_tex[i].slot = -1;
#endif
      textures[k] = i;
   }
}

void glsub_DeleteTextures(GLsizei n, const GLuint *textures)
{
   GLsizei k;
   int u;
   for (k = 0; k < n; k++)
   {
      GlsubTex *t = tex_get(textures[k]);
      if (!t)
         continue;
      tex_free_d3d(t);
      t->used = 0;
      for (u = 0; u < MAX_UNITS; u++)
         if (g.unit_tex[u] == textures[k])
            g.unit_tex[u] = 0;
   }
}

void glsub_BindTexture(GLenum target, GLuint texture)
{
   (void)target;
   g.unit_tex[g.unit] = texture;
}

void glsub_TexParameteri(GLenum target, GLenum pname, GLint param)
{
   GlsubTex *t = tex_get(g.unit_tex[g.unit]);
   (void)target;
   if (!t)
      return;
   switch (pname)
   {
   case GL_TEXTURE_MIN_FILTER: t->minf = param; break;
   case GL_TEXTURE_MAG_FILTER: t->magf = param; break;
   case GL_TEXTURE_WRAP_S: t->wraps = param; break;
   case GL_TEXTURE_WRAP_T: t->wrapt = param; break;
   default: break;
   }
}

void glsub_TexImage2D(GLenum target, GLint level, GLint internalformat, GLsizei width, GLsizei height,
                      GLint border, GLenum format, GLenum type, const void *pixels)
{
   GlsubTex *t = tex_get(g.unit_tex[g.unit]);
   (void)internalformat; (void)border;
   if (!t || level != 0 || width <= 0 || height <= 0)
      return;
   if (t->w != width || t->h != height)
   {
      if (t->kind != TEX_NONE)
         tex_free_d3d(t);
      t->w = width;
      t->h = height;
   }
   if (pixels || g.buf_unpack)
      glsub_TexSubImage2D(target, 0, 0, 0, width, height, format, type, pixels);
}

void glsub_TexSubImage2D(GLenum target, GLint level, GLint xoffset, GLint yoffset, GLsizei width, GLsizei height,
                         GLenum format, GLenum type, const void *pixels)
{
   GlsubTex *t = tex_get(g.unit_tex[g.unit]);
   const unsigned char *src = (const unsigned char *)pixels;
   const unsigned char *full = 0;
   (void)target; (void)format; (void)type;
   if (!t || level != 0 || width <= 0 || height <= 0 || !g.dev)
      return;
   if (xoffset < 0 || yoffset < 0 || xoffset + width > t->w || yoffset + height > t->h)
   {
      set_err(GL_INVALID_VALUE);
      return;
   }
   if (g.buf_unpack)
   {
      GlsubBuf *b = buf_get(g.buf_unpack);
      size_t off = (size_t)pixels;
      if (!b || !b->data || off + (size_t)width * height * 4 > b->size)
      {
         set_err(GL_INVALID_OPERATION);
         return;
      }
      src = b->data + off;
      /* the buffer holds the whole image: rows before and after this update */
      if (xoffset == 0 && (width == t->w || t->h == 1) && off >= (size_t)yoffset * t->w * 4)
      {
         const unsigned char *base = src - (size_t)yoffset * t->w * 4;
         if (base >= b->data && base + (size_t)t->w * t->h * 4 <= b->data + b->size)
            full = base;
      }
   }
   if (!src)
      return;
   if (xoffset == 0 && yoffset == 0 && width == t->w && height == t->h)
      full = src;
   tex_cpu_write(t, xoffset, yoffset, width, height, src, full);
}

/* [yabause] Update the rows of a CPU texture from a whole image (pixels: width x height texels of
   4 bytes; rowmask[y] != 0 for the rows changed since the previous call on this texture), for large
   textures of which a frame changes little (VDP1 RAM). */
void glsub_TexSubImageRows(GLsizei width, GLsizei height, const unsigned char *rowmask, const void *pixels)
{
   GlsubTex *t = tex_get(g.unit_tex[g.unit]);
   const unsigned char *src = (const unsigned char *)pixels;
   int y;
   if (!t || !src || !rowmask || width != t->w || height != t->h || !g.dev || g.buf_unpack)
      return;
   if (!tex_make(t, TEX_CPU))
      return;
#if defined(_XBOX)
   if (t->shadow)
      for (y = 0; y < height; y++)
         if (rowmask[y])
            memcpy(t->shadow + (size_t)y * width * 4, src + (size_t)y * width * 4, (size_t)width * 4);
   tex_ring_update(t, rowmask, src);
#else
   {
      D3DLOCKED_RECT lr;
      if (FAILED(t->t->LockRect(0, &lr, NULL, 0)))
         return;
      for (y = 0; y < height; y++)
         if (rowmask[y])
            memcpy((unsigned char *)lr.pBits + (size_t)y * lr.Pitch, src + (size_t)y * width * 4, (size_t)width * 4);
      t->t->UnlockRect(0);
   }
#endif
}

/* ======================================================================
 * OpenGL: buffers
 * ==================================================================== */
void glsub_GenBuffers(GLsizei n, GLuint *buffers)
{
   GLsizei k;
   GLuint i = 1;
   for (k = 0; k < n; k++)
   {
      while (i < MAX_BUF && s_buf[i].used)
         i++;
      if (i >= MAX_BUF)
      {
         buffers[k] = 0;
         set_err(GL_OUT_OF_MEMORY);
         continue;
      }
      memset(&s_buf[i], 0, sizeof(s_buf[i]));
      s_buf[i].used = 1;
      buffers[k] = i;
   }
}

void glsub_DeleteBuffers(GLsizei n, const GLuint *buffers)
{
   GLsizei k;
   for (k = 0; k < n; k++)
   {
      GlsubBuf *b = buf_get(buffers[k]);
      if (!b)
         continue;
      free(b->data);
      memset(b, 0, sizeof(*b));
      if (g.buf_array == buffers[k]) g.buf_array = 0;
      if (g.buf_unpack == buffers[k]) g.buf_unpack = 0;
      if (g.buf_pack == buffers[k]) g.buf_pack = 0;
   }
}

static GLuint *buf_binding(GLenum target)
{
   switch (target)
   {
   case GL_ARRAY_BUFFER: return &g.buf_array;
   case GL_PIXEL_UNPACK_BUFFER: return &g.buf_unpack;
   case GL_PIXEL_PACK_BUFFER: return &g.buf_pack;
   default: return 0;
   }
}

void glsub_BindBuffer(GLenum target, GLuint buffer)
{
   GLuint *b = buf_binding(target);
   if (b)
      *b = buffer;
   else
      set_err(GL_INVALID_ENUM);
}

void glsub_BufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
   GLuint *id = buf_binding(target);
   GlsubBuf *b = id ? buf_get(*id) : 0;
   (void)usage;
   if (!b || size < 0)
   {
      set_err(GL_INVALID_OPERATION);
      return;
   }
   if ((size_t)size != b->size)
   {
      unsigned char *p = (unsigned char *)realloc(b->data, size > 0 ? (size_t)size : 1);
      if (!p)
      {
         set_err(GL_OUT_OF_MEMORY);
         return;
      }
      b->data = p;
      b->size = (size_t)size;
   }
   if (data && size > 0)
      memcpy(b->data, data, (size_t)size);
   b->mapped = 0;
}

void *glsub_MapBufferRange(GLenum target, GLintptr offset, GLsizeiptr length, GLbitfield access)
{
   GLuint *id = buf_binding(target);
   GlsubBuf *b = id ? buf_get(*id) : 0;
   (void)access;
   if (!b || !b->data || offset < 0 || length < 0 || (size_t)(offset + length) > b->size)
   {
      set_err(GL_INVALID_VALUE);
      return 0;
   }
   b->mapped = 1;
   return b->data + offset;
}

GLboolean glsub_UnmapBuffer(GLenum target)
{
   GLuint *id = buf_binding(target);
   GlsubBuf *b = id ? buf_get(*id) : 0;
   if (!b)
      return GL_FALSE;
   b->mapped = 0;
   return GL_TRUE;
}

void glsub_GetBufferParameteriv(GLenum target, GLenum pname, GLint *params)
{
   GLuint *id = buf_binding(target);
   GlsubBuf *b = id ? buf_get(*id) : 0;
   if (!params)
      return;
   if (!b)
   {
      *params = 0;
      return;
   }
   if (pname == GL_BUFFER_SIZE)
      *params = (GLint)b->size;
   else if (pname == GL_BUFFER_MAPPED)
      *params = b->mapped;
   else
      *params = 0;
}

/* ======================================================================
 * OpenGL: framebuffer objects and renderbuffers
 * ==================================================================== */
void glsub_GenFramebuffers(GLsizei n, GLuint *framebuffers)
{
   GLsizei k;
   GLuint i = 1;
   for (k = 0; k < n; k++)
   {
      while (i < MAX_FBO && s_fbo[i].used)
         i++;
      if (i >= MAX_FBO)
      {
         framebuffers[k] = 0;
         set_err(GL_OUT_OF_MEMORY);
         continue;
      }
      memset(&s_fbo[i], 0, sizeof(s_fbo[i]));
      s_fbo[i].used = 1;
      framebuffers[k] = i;
   }
}

void glsub_DeleteFramebuffers(GLsizei n, const GLuint *framebuffers)
{
   GLsizei k;
   for (k = 0; k < n; k++)
   {
      GlsubFbo *f = fbo_get(framebuffers[k]);
      if (!f)
         continue;
      memset(f, 0, sizeof(*f));
      if (g.draw_fbo == framebuffers[k]) g.draw_fbo = 0;
      if (g.read_fbo == framebuffers[k]) g.read_fbo = 0;
      g.cur_valid = 0;
   }
}

void glsub_BindFramebuffer(GLenum target, GLuint framebuffer)
{
   if (framebuffer != 0 && !fbo_get(framebuffer))
   {
      set_err(GL_INVALID_OPERATION);
      return;
   }
   if (target == GL_FRAMEBUFFER || target == GL_DRAW_FRAMEBUFFER)
      g.draw_fbo = framebuffer;
   if (target == GL_FRAMEBUFFER || target == GL_READ_FRAMEBUFFER)
      g.read_fbo = framebuffer;
}

void glsub_FramebufferTexture2D(GLenum target, GLenum attachment, GLenum textarget, GLuint texture, GLint level)
{
   GlsubFbo *f = fbo_get(target == GL_READ_FRAMEBUFFER ? g.read_fbo : g.draw_fbo);
   (void)textarget; (void)level;
   if (!f)
   {
      set_err(GL_INVALID_OPERATION);
      return;
   }
   if (attachment == GL_COLOR_ATTACHMENT0)
   {
      f->color = texture;
      g.cur_valid = 0;
   }
}

void glsub_FramebufferRenderbuffer(GLenum target, GLenum attachment, GLenum rbtarget, GLuint renderbuffer)
{
   GlsubFbo *f = fbo_get(target == GL_READ_FRAMEBUFFER ? g.read_fbo : g.draw_fbo);
   (void)rbtarget;
   if (!f)
   {
      set_err(GL_INVALID_OPERATION);
      return;
   }
   if (attachment == GL_DEPTH_ATTACHMENT)
      f->depth = renderbuffer;
   else if (attachment == GL_STENCIL_ATTACHMENT)
      f->stencil = renderbuffer;
   g.cur_valid = 0;
}

GLenum glsub_CheckFramebufferStatus(GLenum target)
{
   GlsubFbo *f = fbo_get(target == GL_READ_FRAMEBUFFER ? g.read_fbo : g.draw_fbo);
   GlsubTex *t;
   if (!f)
      return GL_FRAMEBUFFER_COMPLETE;   /* the default framebuffer */
   t = tex_get(f->color);
   return (t && t->w > 0 && t->h > 0) ? GL_FRAMEBUFFER_COMPLETE : GL_FRAMEBUFFER_UNSUPPORTED;
}

void glsub_BlitFramebuffer(GLint srcX0, GLint srcY0, GLint srcX1, GLint srcY1, GLint dstX0, GLint dstY0,
                           GLint dstX1, GLint dstY1, GLbitfield mask, GLenum filter)
{
   /* not used by the renderer (YglBlitFramebuffer draws a quad) */
   (void)srcX0; (void)srcY0; (void)srcX1; (void)srcY1; (void)dstX0; (void)dstY0; (void)dstX1; (void)dstY1;
   (void)mask; (void)filter;
   set_err(GL_INVALID_OPERATION);
}

void glsub_GenRenderbuffers(GLsizei n, GLuint *renderbuffers)
{
   GLsizei k;
   GLuint i = 1;
   for (k = 0; k < n; k++)
   {
      while (i < MAX_RB && s_rb[i].used)
         i++;
      if (i >= MAX_RB)
      {
         renderbuffers[k] = 0;
         set_err(GL_OUT_OF_MEMORY);
         continue;
      }
      memset(&s_rb[i], 0, sizeof(s_rb[i]));
      s_rb[i].used = 1;
      renderbuffers[k] = i;
   }
}

void glsub_DeleteRenderbuffers(GLsizei n, const GLuint *renderbuffers)
{
   GLsizei k;
   for (k = 0; k < n; k++)
   {
      GlsubRb *rb = rb_get(renderbuffers[k]);
      if (!rb)
         continue;
#if !defined(_XBOX)
      bury(rb->ds);
#endif
      memset(rb, 0, sizeof(*rb));
      if (g.rb_bound == renderbuffers[k])
         g.rb_bound = 0;
      g.cur_valid = 0;
   }
}

void glsub_BindRenderbuffer(GLenum target, GLuint renderbuffer)
{
   (void)target;
   g.rb_bound = renderbuffer;
}

void glsub_RenderbufferStorage(GLenum target, GLenum internalformat, GLsizei width, GLsizei height)
{
   GlsubRb *rb = rb_get(g.rb_bound);
   (void)target;
   if (!rb || width <= 0 || height <= 0)
   {
      set_err(GL_INVALID_OPERATION);
      return;
   }
#if !defined(_XBOX)
   bury(rb->ds);
   rb->ds = 0;
   if (g.dev)
   {
      D3DFORMAT fmt = (internalformat == GL_DEPTH_COMPONENT16) ? D3DFMT_D16 : D3DFMT_D24S8;
      if (FAILED(g.dev->CreateDepthStencilSurface(width, height, fmt, D3DMULTISAMPLE_NONE, 0, FALSE, &rb->ds, NULL)))
      {
         glsub_log("depth-stencil %dx%d", width, height);
         rb->ds = 0;
      }
   }
#endif
   rb->fmt = internalformat;
   rb->w = width;
   rb->h = height;
   g.cur_valid = 0;
}

/* ======================================================================
 * OpenGL: shaders and programs
 * ==================================================================== */
GLuint glsub_CreateShader(GLenum type)
{
   GLuint i;
   for (i = 1; i < MAX_SHADER; i++)
      if (!s_shader[i].used)
      {
         memset(&s_shader[i], 0, sizeof(s_shader[i]));
         s_shader[i].used = 1;
         s_shader[i].type = type;
         return i;
      }
   set_err(GL_OUT_OF_MEMORY);
   return 0;
}

void glsub_DeleteShader(GLuint shader)
{
   GlsubShader *s = shader_get(shader);
   if (!s)
      return;
   shader_release_d3d(s);
   free(s->src);
   free(s->log);
   memset(s, 0, sizeof(*s));
}

void glsub_ShaderSource(GLuint shader, GLsizei count, const GLchar * const *string, const GLint *length)
{
   GlsubShader *s = shader_get(shader);
   size_t n = 0;
   GLsizei i;
   char *p;
   if (!s)
      return;
   for (i = 0; i < count; i++)
      if (string[i])
         n += (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
   p = (char *)malloc(n + 1);
   if (!p)
      return;
   n = 0;
   for (i = 0; i < count; i++)
      if (string[i])
      {
         size_t m = (length && length[i] >= 0) ? (size_t)length[i] : strlen(string[i]);
         memcpy(p + n, string[i], m);
         n += m;
      }
   p[n] = 0;
   free(s->src);
   s->src = p;
}

void glsub_CompileShader(GLuint shader)
{
   GlsubShader *s = shader_get(shader);
   LPD3DXBUFFER code = 0;
   LPD3DXCONSTANTTABLE ctab = 0;
   const int vs = s && s->type == GL_VERTEX_SHADER;
   if (!s || !s->src || !g.dev)
      return;
   shader_release_d3d(s);
   s->compiled = 0;
   s->nc = 0;
   if (!compile_hlsl(vs ? s_vs_prelude : s_ps_prelude, s->src, vs ? "vs_3_0" : "ps_3_0", &code, &ctab, &s->log))
      return;
   read_consts(s, ctab);
   if (vs)
      s->compiled = SUCCEEDED(g.dev->CreateVertexShader((const DWORD *)code->GetBufferPointer(), &s->vs));
   else
      s->compiled = SUCCEEDED(g.dev->CreatePixelShader((const DWORD *)code->GetBufferPointer(), &s->ps));
   if (!s->compiled)
   {
      free(s->log);
      s->log = dup_str("Create*Shader failed");
      glsub_log("%s: Create*Shader failed", vs ? "vs_3_0" : "ps_3_0");
   }
   GLSUB_SAFE_RELEASE(code);
   GLSUB_SAFE_RELEASE(ctab);
}

void glsub_GetShaderiv(GLuint shader, GLenum pname, GLint *params)
{
   GlsubShader *s = shader_get(shader);
   if (!params)
      return;
   if (!s)
   {
      *params = 0;
      set_err(GL_INVALID_VALUE);
      return;
   }
   if (pname == GL_COMPILE_STATUS)
      *params = s->compiled ? GL_TRUE : GL_FALSE;
   else if (pname == GL_INFO_LOG_LENGTH)
      *params = s->log ? (GLint)strlen(s->log) + 1 : 0;
   else
      *params = 0;
}

static void copy_log(const char *log, GLsizei bufsize, GLsizei *length, GLchar *infolog)
{
   GLsizei n = 0;
   if (infolog && bufsize > 0)
   {
      if (log)
      {
         n = (GLsizei)strlen(log);
         if (n > bufsize - 1)
            n = bufsize - 1;
         memcpy(infolog, log, (size_t)n);
      }
      infolog[n] = 0;
   }
   if (length)
      *length = n;
}

void glsub_GetShaderInfoLog(GLuint shader, GLsizei bufsize, GLsizei *length, GLchar *infolog)
{
   GlsubShader *s = shader_get(shader);
   copy_log(s ? s->log : 0, bufsize, length, infolog);
}

GLuint glsub_CreateProgram(void)
{
   GLuint i;
   for (i = 1; i < MAX_PROG; i++)
      if (!s_prog[i].used)
      {
         memset(&s_prog[i], 0, sizeof(s_prog[i]));
         s_prog[i].used = 1;
         return i;
      }
   set_err(GL_OUT_OF_MEMORY);
   return 0;
}

void glsub_DeleteProgram(GLuint program)
{
   GlsubProgram *p = prog_get(program);
   if (!p)
      return;
#if defined(_XBOX)
   if ((p->vs || p->ps) && g.dev)
      g.dev->BlockUntilIdle();
#endif
   GLSUB_SAFE_RELEASE(p->vs);
   GLSUB_SAFE_RELEASE(p->ps);
   free(p->log);
   memset(p, 0, sizeof(*p));
   if (g.prog == program)
      g.prog = 0;
}

void glsub_AttachShader(GLuint program, GLuint shader)
{
   GlsubProgram *p = prog_get(program);
   GlsubShader *s = shader_get(shader);
   if (!p || !s)
   {
      set_err(GL_INVALID_VALUE);
      return;
   }
   if (s->type == GL_VERTEX_SHADER)
      p->vsid = shader;
   else
      p->psid = shader;
}

static GlsubUniform *uniform_add(GlsubProgram *p, const char *name)
{
   int i;
   GlsubUniform *u;
   for (i = 0; i < p->nu; i++)
      if (strcmp(p->u[i].name, name) == 0)
         return &p->u[i];
   if (p->nu >= MAX_UNIFORM)
      return 0;
   u = &p->u[p->nu++];
   memset(u, 0, sizeof(*u));
   strncpy(u->name, name, sizeof(u->name) - 1);
   u->vs_reg = -1;
   u->ps_reg = -1;
   return u;
}

void glsub_LinkProgram(GLuint program)
{
   GlsubProgram *p = prog_get(program);
   GlsubShader *vs, *ps;
   int i;
   if (!p)
      return;
   vs = shader_get(p->vsid);
   ps = shader_get(p->psid);
   GLSUB_SAFE_RELEASE(p->vs);
   GLSUB_SAFE_RELEASE(p->ps);
   p->linked = 0;
   p->nu = 0;
   if (!vs || !ps || !vs->compiled || !ps->compiled || !vs->vs || !ps->ps)
   {
      free(p->log);
      p->log = dup_str("glsub: a shader is missing or did not compile");
      return;
   }
   p->vs = vs->vs;
   p->vs->AddRef();
   p->ps = ps->ps;
   p->ps->AddRef();
   for (i = 0; i < vs->nc; i++)
   {
      GlsubUniform *u = uniform_add(p, vs->c[i].name);
      if (!u || vs->c[i].set == D3DXRS_SAMPLER)
         continue;
      u->vs_set = vs->c[i].set;
      u->vs_reg = vs->c[i].reg;
      u->vs_cnt = vs->c[i].cnt;
   }
   for (i = 0; i < ps->nc; i++)
   {
      GlsubUniform *u = uniform_add(p, ps->c[i].name);
      if (!u)
         continue;
      u->ps_set = ps->c[i].set;
      u->ps_reg = ps->c[i].reg;
      u->ps_cnt = ps->c[i].cnt;
      u->sampler = (ps->c[i].set == D3DXRS_SAMPLER);
   }
   p->linked = 1;
}

void glsub_GetProgramiv(GLuint program, GLenum pname, GLint *params)
{
   GlsubProgram *p = prog_get(program);
   if (!params)
      return;
   if (!p)
   {
      *params = 0;
      set_err(GL_INVALID_VALUE);
      return;
   }
   if (pname == GL_LINK_STATUS)
      *params = p->linked ? GL_TRUE : GL_FALSE;
   else if (pname == GL_INFO_LOG_LENGTH)
      *params = p->log ? (GLint)strlen(p->log) + 1 : 0;
   else
      *params = 0;
}

void glsub_GetProgramInfoLog(GLuint program, GLsizei bufsize, GLsizei *length, GLchar *infolog)
{
   GlsubProgram *p = prog_get(program);
   copy_log(p ? p->log : 0, bufsize, length, infolog);
}

void glsub_UseProgram(GLuint program)
{
   g.prog = program;
}

static int is_ident(char c)
{
   return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/* attribute k is TEXCOORDk: "name : TEXCOORDk" in the vertex shader */
GLint glsub_GetAttribLocation(GLuint program, const GLchar *name)
{
   GlsubProgram *p = prog_get(program);
   GlsubShader *s = p ? shader_get(p->vsid) : 0;
   const char *q;
   size_t n;
   if (!s || !s->src || !name)
      return -1;
   n = strlen(name);
   for (q = strstr(s->src, name); q; q = strstr(q + 1, name))
   {
      const char *r = q + n;
      if ((q > s->src && is_ident(q[-1])) || is_ident(*r))
         continue;
      while (*r == ' ' || *r == '\t')
         r++;
      if (*r != ':')
         continue;
      r++;
      while (*r == ' ' || *r == '\t')
         r++;
      if (strncmp(r, "TEXCOORD", 8) == 0 && r[8] >= '0' && r[8] < '0' + MAX_ATTR)
         return r[8] - '0';
   }
   return -1;
}

GLint glsub_GetUniformLocation(GLuint program, const GLchar *name)
{
   GlsubProgram *p = prog_get(program);
   int i;
   if (!p || !name)
      return -1;
   for (i = 0; i < p->nu; i++)
      if (strcmp(p->u[i].name, name) == 0)
         return i;
   return -1;
}

static GlsubUniform *cur_uniform(GLint location)
{
   GlsubProgram *p = prog_get(g.prog);
   if (!p || location < 0 || location >= p->nu)
      return 0;
   return &p->u[location];
}

void glsub_Uniform1f(GLint location, GLfloat v0)
{
   GlsubUniform *u = cur_uniform(location);
   if (!u)
      return;
   u->v[0] = v0;
   u->v[1] = u->v[2] = u->v[3] = 0.0f;
}

void glsub_Uniform1i(GLint location, GLint v0)
{
   GlsubUniform *u = cur_uniform(location);
   if (!u)
      return;
   if (u->sampler)
      u->unit = v0;
   u->v[0] = (float)v0;
   u->v[1] = u->v[2] = u->v[3] = 0.0f;
}

void glsub_Uniform4fv(GLint location, GLsizei count, const GLfloat *value)
{
   GlsubUniform *u = cur_uniform(location);
   if (!u || !value || count <= 0)
      return;
   if (count > 4)
      count = 4;
   memcpy(u->v, value, sizeof(float) * 4 * (size_t)count);
}

void glsub_UniformMatrix4fv(GLint location, GLsizei count, GLboolean transpose, const GLfloat *value)
{
   GlsubUniform *u = cur_uniform(location);
   int r, c;
   if (!u || !value || count <= 0)
      return;
   /* row_major float4x4 with mul(M, v) in the HLSL = v * M of the GLSL: the 16 floats as they are */
   if (!transpose)
      memcpy(u->v, value, sizeof(float) * 16);
   else
      for (r = 0; r < 4; r++)
         for (c = 0; c < 4; c++)
            u->v[r * 4 + c] = value[c * 4 + r];
}

/* ======================================================================
 * OpenGL: vertex arrays
 * ==================================================================== */
void glsub_EnableVertexAttribArray(GLuint index)
{
   if (index < MAX_ATTR)
      g.attr[index].enabled = 1;
}

void glsub_DisableVertexAttribArray(GLuint index)
{
   if (index < MAX_ATTR)
      g.attr[index].enabled = 0;
}

void glsub_VertexAttribPointer(GLuint index, GLint size, GLenum type, GLboolean normalized, GLsizei stride,
                               const void *pointer)
{
   GlsubBuf *b;
   (void)normalized;
   if (index >= MAX_ATTR)
      return;
   g.attr[index].size = size;
   g.attr[index].type = type;
   g.attr[index].stride = stride;
   b = buf_get(g.buf_array);
   g.attr[index].ptr = (b && b->data) ? (const void *)(b->data + (size_t)pointer) : pointer;
}

static void fetch_attr(int k, int i, float *out)
{
   out[0] = out[1] = out[2] = 0.0f;
   out[3] = 1.0f;
   if (!g.attr[k].enabled || !g.attr[k].ptr)
      return;
   {
      const int n = g.attr[k].size < 4 ? g.attr[k].size : 4;
      const GLenum ty = g.attr[k].type;
      const int csize = (ty == GL_UNSIGNED_BYTE) ? 1 : 4;
      const int stride = g.attr[k].stride ? g.attr[k].stride : g.attr[k].size * csize;
      const unsigned char *p = (const unsigned char *)g.attr[k].ptr + (size_t)i * stride;
      int c;
      for (c = 0; c < n; c++)
      {
         if (ty == GL_FLOAT)
            out[c] = ((const float *)p)[c];
         else if (ty == GL_INT)
            out[c] = (float)((const int *)p)[c];
         else if (ty == GL_UNSIGNED_BYTE)
            out[c] = (float)p[c] / 255.0f;
      }
   }
}

static int verts_reserve(int n)
{
   if (n <= g.verts_cap)
      return 1;
   {
      int cap = n + 1024;
      GlsubVertex *v = (GlsubVertex *)realloc(g.verts, sizeof(GlsubVertex) * (size_t)cap);
      if (!v)
      {
         set_err(GL_OUT_OF_MEMORY);
         return 0;
      }
      g.verts = v;
      g.verts_cap = cap;
   }
   return 1;
}

/* ======================================================================
 * Drawing
 * ==================================================================== */
static D3DCMPFUNC cmp_d3d(GLenum f)
{
   switch (f)
   {
   case GL_NEVER: return D3DCMP_NEVER;
   case GL_LESS: return D3DCMP_LESS;
   case GL_EQUAL: return D3DCMP_EQUAL;
   case GL_LEQUAL: return D3DCMP_LESSEQUAL;
   case GL_GREATER: return D3DCMP_GREATER;
   case GL_NOTEQUAL: return D3DCMP_NOTEQUAL;
   case GL_GEQUAL: return D3DCMP_GREATEREQUAL;
   default: return D3DCMP_ALWAYS;
   }
}

static D3DBLEND blend_d3d(GLenum f)
{
   switch (f)
   {
   case GL_ZERO: return D3DBLEND_ZERO;
   case GL_ONE: return D3DBLEND_ONE;
   case GL_SRC_ALPHA: return D3DBLEND_SRCALPHA;
   case GL_ONE_MINUS_SRC_ALPHA: return D3DBLEND_INVSRCALPHA;
   default: return D3DBLEND_ONE;
   }
}

static D3DSTENCILOP stencilop_d3d(GLenum op)
{
   return op == GL_REPLACE ? D3DSTENCILOP_REPLACE : (op == GL_ZERO ? D3DSTENCILOP_ZERO : D3DSTENCILOP_KEEP);
}

static void apply_states(void)
{
   IDirect3DDevice9 *d = g.dev;
   const int z = g.depth && g.cur_has_ds;
   const int st = g.stencil && g.cur_has_ds;
   d->SetRenderState(D3DRS_ZENABLE, z ? D3DZB_TRUE : D3DZB_FALSE);
   d->SetRenderState(D3DRS_ZFUNC, cmp_d3d(g.dfunc));
   d->SetRenderState(D3DRS_ZWRITEENABLE, (z && g.dmask) ? TRUE : FALSE);
   d->SetRenderState(D3DRS_ALPHABLENDENABLE, g.blend ? TRUE : FALSE);
   d->SetRenderState(D3DRS_SRCBLEND, blend_d3d(g.bsrc));
   d->SetRenderState(D3DRS_DESTBLEND, blend_d3d(g.bdst));
   d->SetRenderState(D3DRS_BLENDOP, D3DBLENDOP_ADD);
   d->SetRenderState(D3DRS_STENCILENABLE, st ? TRUE : FALSE);
   d->SetRenderState(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
   d->SetRenderState(D3DRS_STENCILFUNC, cmp_d3d(g.sfunc));
   d->SetRenderState(D3DRS_STENCILREF, (DWORD)g.sref);
   d->SetRenderState(D3DRS_STENCILMASK, (DWORD)g.smask);
   d->SetRenderState(D3DRS_STENCILWRITEMASK, (DWORD)g.swmask);
   d->SetRenderState(D3DRS_STENCILFAIL, stencilop_d3d(g.sfail));
   d->SetRenderState(D3DRS_STENCILZFAIL, stencilop_d3d(g.szfail));
   d->SetRenderState(D3DRS_STENCILPASS, stencilop_d3d(g.spass));
   d->SetRenderState(D3DRS_CULLMODE, D3DCULL_NONE);
   d->SetRenderState(D3DRS_COLORWRITEENABLE, ((g.cmask & 1) ? D3DCOLORWRITEENABLE_RED : 0) |
                                             ((g.cmask & 2) ? D3DCOLORWRITEENABLE_GREEN : 0) |
                                             ((g.cmask & 4) ? D3DCOLORWRITEENABLE_BLUE : 0) |
                                             ((g.cmask & 8) ? D3DCOLORWRITEENABLE_ALPHA : 0));
   d->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
   d->SetRenderState(D3DRS_ALPHATESTENABLE, FALSE);
#if defined(_XBOX)
   /* The frontend leaves VIEWPORTENABLE at FALSE (its quad is already in pixels): without it the
      clip positions would be taken as pixels (as in pcsxr-360 and xbox64). Xenos always blends the
      alpha with its own factors (no SEPARATEALPHABLENDENABLE): the same as glBlendFunc. */
   d->SetRenderState(D3DRS_VIEWPORTENABLE, TRUE);
   d->SetRenderState(D3DRS_SRCBLENDALPHA, blend_d3d(g.bsrc));
   d->SetRenderState(D3DRS_DESTBLENDALPHA, blend_d3d(g.bdst));
   d->SetRenderState(D3DRS_BLENDOPALPHA, D3DBLENDOP_ADD);
   /* pixel centres at +0.5 as in OpenGL; the depth surfaces share no hierarchical Z */
   d->SetRenderState(D3DRS_HALFPIXELOFFSET, TRUE);
   d->SetRenderState(D3DRS_HIZENABLE, D3DHIZ_DISABLE);
   d->SetRenderState(D3DRS_HIZWRITEENABLE, D3DHIZ_DISABLE);
#endif
}

static void set_float_consts(int vs, int set, int reg, int cnt, const float *v)
{
   if (set == D3DXRS_FLOAT4)
   {
      if (vs) g.dev->SetVertexShaderConstantF((UINT)reg, v, (UINT)cnt);
      else g.dev->SetPixelShaderConstantF((UINT)reg, v, (UINT)cnt);
   }
   else if (set == D3DXRS_INT4)
   {
      int iv[16];
      int k;
      for (k = 0; k < cnt * 4; k++)
         iv[k] = (int)v[k];
      if (vs) g.dev->SetVertexShaderConstantI((UINT)reg, iv, (UINT)cnt);
      else g.dev->SetPixelShaderConstantI((UINT)reg, iv, (UINT)cnt);
   }
   else if (set == D3DXRS_BOOL)
   {
      BOOL bv[4];
      int k;
      for (k = 0; k < cnt; k++)
         bv[k] = v[k * 4] != 0.0f;
      if (vs) g.dev->SetVertexShaderConstantB((UINT)reg, bv, (UINT)cnt);
      else g.dev->SetPixelShaderConstantB((UINT)reg, bv, (UINT)cnt);
   }
}

/* the texture a sampler reads, up to date (OpenGL semantics) */
static IDirect3DBaseTexture9 *tex_for_sampling(GLuint id)
{
   GlsubTex *t = tex_get(id);
   if (!t || !t->t)
      return 0;
#if !defined(_XBOX)
   if (g.cur_fbo != 0 && id == g.cur_color && t->kind == TEX_RT)
   {
      /* read while it is the target: through a copy */
      IDirect3DSurface9 *src = 0, *dst = 0;
      if (!t->copy && FAILED(g.dev->CreateTexture(t->w, t->h, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8,
                                                   D3DPOOL_DEFAULT, &t->copy, NULL)))
      {
         t->copy = 0;
         return 0;
      }
      if (SUCCEEDED(t->t->GetSurfaceLevel(0, &src)) && SUCCEEDED(t->copy->GetSurfaceLevel(0, &dst)))
         g.dev->StretchRect(src, NULL, dst, NULL, D3DTEXF_NONE);
      GLSUB_SAFE_RELEASE(src);
      GLSUB_SAFE_RELEASE(dst);
      return t->copy;
   }
#endif
   return t->t;
}

#if defined(_XBOX)
/* textures in a slot that was drawn since its last resolve: to the texture first */
static void samplers_prepare(GlsubProgram *p)
{
   int i;
   for (i = 0; i < p->nu; i++)
   {
      GlsubTex *t;
      if (!p->u[i].sampler || p->u[i].unit < 0 || p->u[i].unit >= MAX_UNITS)
         continue;
      t = tex_get(g.unit_tex[p->u[i].unit]);
      if (t && t->kind == TEX_RT && t->slot >= 0 && t->slot < g.nslots && g.slot[t->slot].dirty)
         resolve_slot(t->slot);
   }
}
#endif

static void set_sampler(DWORD reg, GlsubTex *t)
{
   const int lin_min = t && t->minf == GL_LINEAR;
   const int lin_mag = t && t->magf == GL_LINEAR;
   g.dev->SetSamplerState(reg, D3DSAMP_MINFILTER, lin_min ? D3DTEXF_LINEAR : D3DTEXF_POINT);
   g.dev->SetSamplerState(reg, D3DSAMP_MAGFILTER, lin_mag ? D3DTEXF_LINEAR : D3DTEXF_POINT);
   g.dev->SetSamplerState(reg, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
   g.dev->SetSamplerState(reg, D3DSAMP_ADDRESSU, (t && t->wraps == GL_REPEAT) ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP);
   g.dev->SetSamplerState(reg, D3DSAMP_ADDRESSV, (t && t->wrapt == GL_REPEAT) ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP);
}

static void draw_list(D3DPRIMITIVETYPE pt, int per, int n)
{
   int done = 0;
   const int chunk = (CHUNK_VERTS / per) * per;
   while (done < n)
   {
      int m = n - done;
      if (m > chunk)
         m = chunk;
      g.dev->DrawPrimitiveUP(pt, (UINT)(m / per), g.verts + done, sizeof(GlsubVertex));
      done += m;
   }
}

void glsub_DrawArrays(GLenum mode, GLint first, GLsizei count)
{
   GlsubProgram *p = prog_get(g.prog);
   D3DPRIMITIVETYPE pt;
   D3DVIEWPORT9 vp;
   int i, k, n, per;
   float c[4];
   if (!p || !p->linked || count <= 0 || !g.dev)
   {
      DG(dg.skip_prog++);
      return;
   }
   if (!target_bind())
   {
      DG(dg.skip_target++);
      return;
   }
#if defined(_XBOX)
   slot_restore();
   samplers_prepare(p);
   if (!target_bind())
   {
      DG(dg.skip_target++);
      return;
   }
#endif

   /* vertices: everything as lists */
   if (mode == GL_TRIANGLE_FAN || mode == GL_TRIANGLE_STRIP)
   {
      if (count < 3)
         return;
      n = (count - 2) * 3;
      if (!verts_reserve(n))
         return;
      for (i = 0; i < count - 2; i++)
      {
         int a, b2, c2;
         if (mode == GL_TRIANGLE_FAN)
         {
            a = first; b2 = first + i + 1; c2 = first + i + 2;
         }
         else if ((i & 1) == 0)
         {
            a = first + i; b2 = first + i + 1; c2 = first + i + 2;
         }
         else
         {
            a = first + i + 1; b2 = first + i; c2 = first + i + 2;
         }
         for (k = 0; k < MAX_ATTR; k++)
         {
            fetch_attr(k, a, g.verts[i * 3 + 0].a[k]);
            fetch_attr(k, b2, g.verts[i * 3 + 1].a[k]);
            fetch_attr(k, c2, g.verts[i * 3 + 2].a[k]);
         }
      }
      pt = D3DPT_TRIANGLELIST;
      per = 3;
   }
   else if (mode == GL_TRIANGLES || mode == GL_LINES)
   {
      per = (mode == GL_TRIANGLES) ? 3 : 2;
      n = (count / per) * per;
      if (n <= 0 || !verts_reserve(n))
         return;
      for (i = 0; i < n; i++)
         for (k = 0; k < MAX_ATTR; k++)
            fetch_attr(k, first + i, g.verts[i].a[k]);
      pt = (mode == GL_TRIANGLES) ? D3DPT_TRIANGLELIST : D3DPT_LINELIST;
   }
   else
   {
      set_err(GL_INVALID_ENUM);
      return;
   }

   /* program, constants, textures, states */
   g.dev->SetVertexDeclaration(g.decl);
   g.dev->SetVertexShader(p->vs);
   g.dev->SetPixelShader(p->ps);
   viewport_for(g.vp[0], g.vp[1], g.vp[2], g.vp[3], &vp);
   if (vp.Width == 0 || vp.Height == 0)
   {
      DG(dg.skip_vp++);
      return;
   }
   g.dev->SetViewport(&vp);
   DG(dg.draws++);
   DG(if (g.cur_fbo == 0) dg.draws_out++;)
#if YAB_DIAG_ENABLED
   if (g.cur_fbo == 0 && dg.first_logged < 2)
   {
      /* [diag] the first draws to the output: viewport, matrix, first vertex */
      int m = -1;
      for (i = 0; i < p->nu; i++)
         if (strcmp(p->u[i].name, "u_mvpMatrix") == 0)
            m = i;
      dg.first_logged++;
      glsub_log("[diag] draw: mode %u n %d vp %u,%u %ux%u target %dx%d flip %d ds %d z %d st %d bl %d cm %X vs %p ps %p nu %d",
                (unsigned)mode, n, (unsigned)vp.X, (unsigned)vp.Y, (unsigned)vp.Width, (unsigned)vp.Height, g.cur_w, g.cur_h,
                g.cur_flip, g.cur_has_ds, g.depth, g.stencil, g.blend, g.cmask, (void *)p->vs, (void *)p->ps, p->nu);
      glsub_log("[diag] v0 %.2f %.2f %.2f %.2f | tc %.2f %.2f %.2f %.2f", g.verts[0].a[0][0], g.verts[0].a[0][1],
                g.verts[0].a[0][2], g.verts[0].a[0][3], g.verts[0].a[1][0], g.verts[0].a[1][1], g.verts[0].a[1][2], g.verts[0].a[1][3]);
      if (m >= 0)
         glsub_log("[diag] mvp reg %d cnt %d set %d: %.4f %.4f %.4f %.4f / %.4f %.4f %.4f %.4f / %.4f %.4f %.4f %.4f / %.4f %.4f %.4f %.4f",
                   p->u[m].vs_reg, p->u[m].vs_cnt, p->u[m].vs_set, p->u[m].v[0], p->u[m].v[1], p->u[m].v[2], p->u[m].v[3],
                   p->u[m].v[4], p->u[m].v[5], p->u[m].v[6], p->u[m].v[7], p->u[m].v[8], p->u[m].v[9], p->u[m].v[10],
                   p->u[m].v[11], p->u[m].v[12], p->u[m].v[13], p->u[m].v[14], p->u[m].v[15]);
      for (i = 0; i < p->nu; i++)
         glsub_log("[diag]   uniform %s vs %d/%d/%d ps %d/%d/%d sampler %d unit %d", p->u[i].name, p->u[i].vs_set,
                   p->u[i].vs_reg, p->u[i].vs_cnt, p->u[i].ps_set, p->u[i].ps_reg, p->u[i].ps_cnt, p->u[i].sampler, p->u[i].unit);
   }
#endif
   c[0] = g.cur_flip ? -1.0f : 1.0f;
#if defined(_XBOX)
   c[1] = 0.0f;
   c[2] = 0.0f;
#else
   c[1] = 1.0f / (float)vp.Width;    /* half a pixel: Direct3D 9 samples at the pixel corner */
   c[2] = 1.0f / (float)vp.Height;
#endif
   c[3] = 0.0f;
   g.dev->SetVertexShaderConstantF(VS_PRELUDE_REG, c, 1);
   c[0] = g.cur_flip ? 1.0f : 0.0f;
   c[1] = (float)g.cur_h;
   c[2] = 0.0f;
   c[3] = 0.0f;
   g.dev->SetPixelShaderConstantF(PS_PRELUDE_REG, c, 1);
   for (i = 0; i < p->nu; i++)
   {
      GlsubUniform *u = &p->u[i];
      if (u->sampler)
      {
         GLuint id = (u->unit >= 0 && u->unit < MAX_UNITS) ? g.unit_tex[u->unit] : 0;
         g.dev->SetTexture((DWORD)u->ps_reg, tex_for_sampling(id));
         set_sampler((DWORD)u->ps_reg, tex_get(id));
         continue;
      }
      if (u->vs_reg >= 0)
         set_float_consts(1, u->vs_set, u->vs_reg, u->vs_cnt, u->v);
      if (u->ps_reg >= 0)
         set_float_consts(0, u->ps_set, u->ps_reg, u->ps_cnt, u->v);
   }
   apply_states();
   draw_list(pt, per, n);
   target_drawn();
}

void glsub_Clear(GLbitfield mask)
{
   DWORD flags = 0;
   D3DVIEWPORT9 vp;
   D3DCOLOR col;
   int r, gg, b, a;
   if (!g.dev || !target_bind())
      return;
   if (mask & GL_COLOR_BUFFER_BIT)
      flags |= D3DCLEAR_TARGET;
   if (g.cur_has_ds)
   {
      if (mask & GL_DEPTH_BUFFER_BIT) flags |= D3DCLEAR_ZBUFFER;
      if (mask & GL_STENCIL_BUFFER_BIT) flags |= D3DCLEAR_STENCIL;
   }
   if (!flags)
      return;
#if defined(_XBOX)
   if (g.cur_slot >= 0)
   {
      if (flags & D3DCLEAR_TARGET)
         g.slot[g.cur_slot].restore = 0;   /* the whole image is replaced */
      else
         slot_restore();
   }
#endif
   /* OpenGL clears the whole framebuffer, Direct3D the viewport */
   vp.X = 0;
   vp.Y = 0;
   vp.Width = (DWORD)g.cur_w;
   vp.Height = (DWORD)g.cur_h;
   vp.MinZ = 0.0f;
   vp.MaxZ = 1.0f;
   g.dev->SetViewport(&vp);
   r = (int)(g.ccolor[0] * 255.0f + 0.5f);
   gg = (int)(g.ccolor[1] * 255.0f + 0.5f);
   b = (int)(g.ccolor[2] * 255.0f + 0.5f);
   a = (int)(g.ccolor[3] * 255.0f + 0.5f);
   col = D3DCOLOR_ARGB(a < 0 ? 0 : (a > 255 ? 255 : a), r < 0 ? 0 : (r > 255 ? 255 : r),
                       gg < 0 ? 0 : (gg > 255 ? 255 : gg), b < 0 ? 0 : (b > 255 ? 255 : b));
   g.dev->SetRenderState(D3DRS_COLORWRITEENABLE, D3DCOLORWRITEENABLE_RED | D3DCOLORWRITEENABLE_GREEN |
                                                 D3DCOLORWRITEENABLE_BLUE | D3DCOLORWRITEENABLE_ALPHA);
   g.dev->SetRenderState(D3DRS_SCISSORTESTENABLE, FALSE);
   g.dev->Clear(0, NULL, flags, col, g.cdepth, (DWORD)g.cstencil);
   DG(dg.clears++);
   DG(if (g.cur_fbo == 0) dg.clears_out++;)
   target_drawn();
}

void glsub_TextureBarrierNV(void)
{
#if defined(_XBOX)
   /* what the bound object has drawn becomes visible to its sampling */
   if (g.cur_valid && g.cur_fbo != 0 && g.cur_slot >= 0 && g.slot[g.cur_slot].dirty)
      resolve_slot(g.cur_slot);
#endif
   /* Windows: a texture read while it is the target goes through a copy (tex_for_sampling) */
}

/* ======================================================================
 * Reading back
 * ==================================================================== */
void glsub_ReadPixels(GLint x, GLint y, GLsizei width, GLsizei height, GLenum format, GLenum type, void *pixels)
{
   unsigned char *dst = (unsigned char *)pixels;
   IDirect3DTexture9 *tex = 0;
   int tw, th, flip, row, col;
   unsigned char *img = 0;
   (void)type;
   if (!g.dev || width <= 0 || height <= 0)
      return;
   if (g.buf_pack)
   {
      GlsubBuf *b = buf_get(g.buf_pack);
      if (!b || !b->data || (size_t)pixels + (size_t)width * height * 4 > b->size)
      {
         set_err(GL_INVALID_OPERATION);
         return;
      }
      dst = b->data + (size_t)pixels;
   }
   if (!dst)
      return;
   acquire();
   if (g.read_fbo != 0)
   {
      GlsubFbo *f = fbo_get(g.read_fbo);
      GlsubTex *t = f ? tex_get(f->color) : 0;
      if (!t || t->kind != TEX_RT || !t->t)
         return;
#if defined(_XBOX)
      if (t->slot >= 0 && t->slot < g.nslots && g.slot[t->slot].dirty)
         resolve_slot(t->slot);
#endif
      tex = t->t;
      tw = t->w;
      th = t->h;
      flip = 1;
   }
   else
   {
#if defined(_XBOX)
      resolve_out();
#endif
      tex = g.out_tex;
      tw = g.out_w;
      th = g.out_h;
      flip = 0;
   }
   if (!tex)
      return;
   img = (unsigned char *)malloc((size_t)tw * th * 4);
   if (!img)
      return;
   memset(img, 0, (size_t)tw * th * 4);
#if defined(_XBOX)
   {
      D3DLOCKED_RECT lr;
      D3DSURFACE_DESC d;
      tex->GetLevelDesc(0, &d);
      g.dev->BlockUntilIdle();
      if (SUCCEEDED(tex->LockRect(0, &lr, NULL, D3DLOCK_READONLY)))
      {
         /* Resolve writes tiled: bytes A, R, G, B per texel once untiled */
         unsigned char *lin = (unsigned char *)malloc((size_t)d.Width * d.Height * 4);
         if (lin)
         {
            int yy, xx;
            XGUntileSurface(lin, d.Width * 4, NULL, lr.pBits, d.Width, d.Height, NULL, 4);
            for (yy = 0; yy < th; yy++)
               for (xx = 0; xx < tw; xx++)
               {
                  const unsigned char *s = lin + ((size_t)yy * d.Width + xx) * 4;
                  unsigned char *o = img + ((size_t)yy * tw + xx) * 4;
                  o[0] = s[1]; o[1] = s[2]; o[2] = s[3]; o[3] = s[0];
               }
            free(lin);
         }
         tex->UnlockRect(0);
      }
   }
#else
   {
      IDirect3DSurface9 *s = 0, *sys = 0;
      D3DLOCKED_RECT lr;
      if (SUCCEEDED(tex->GetSurfaceLevel(0, &s)) &&
          SUCCEEDED(g.dev->CreateOffscreenPlainSurface(tw, th, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &sys, NULL)) &&
          SUCCEEDED(g.dev->GetRenderTargetData(s, sys)) && SUCCEEDED(sys->LockRect(&lr, NULL, D3DLOCK_READONLY)))
      {
         int yy, xx;
         /* bytes B, G, R, A */
         for (yy = 0; yy < th; yy++)
            for (xx = 0; xx < tw; xx++)
            {
               const unsigned char *q = (const unsigned char *)lr.pBits + (size_t)yy * lr.Pitch + (size_t)xx * 4;
               unsigned char *o = img + ((size_t)yy * tw + xx) * 4;
               o[0] = q[2]; o[1] = q[1]; o[2] = q[0]; o[3] = q[3];
            }
         sys->UnlockRect();
      }
      GLSUB_SAFE_RELEASE(s);
      GLSUB_SAFE_RELEASE(sys);
   }
#endif
   /* OpenGL rows from the bottom */
   for (row = 0; row < height; row++)
   {
      const int gy = y + row;
      const int sy = flip ? gy : th - 1 - gy;
      unsigned char *o = dst + (size_t)row * width * 4;
      for (col = 0; col < width; col++)
      {
         const int sx = x + col;
         if (sx < 0 || sx >= tw || sy < 0 || sy >= th)
         {
            o[col * 4 + 0] = o[col * 4 + 1] = o[col * 4 + 2] = o[col * 4 + 3] = 0;
            continue;
         }
         {
            const unsigned char *s = img + ((size_t)sy * tw + sx) * 4;
            if (format == GL_BGRA)
            {
               o[col * 4 + 0] = s[2]; o[col * 4 + 1] = s[1]; o[col * 4 + 2] = s[0]; o[col * 4 + 3] = s[3];
            }
            else
            {
               o[col * 4 + 0] = s[0]; o[col * 4 + 1] = s[1]; o[col * 4 + 2] = s[2]; o[col * 4 + 3] = s[3];
            }
         }
      }
   }
   free(img);
}

} /* extern "C" */

#endif /* !YGL_REAL_GL */
