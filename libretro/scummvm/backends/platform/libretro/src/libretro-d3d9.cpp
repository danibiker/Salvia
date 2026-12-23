/*
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 */

/* No ScummVM headers in this file: see libretro-d3d9.h */
#include "../include/libretro-d3d9.h"

#ifdef USE_SALVIA_D3D9

#ifdef _XBOX
#include <xtl.h>
#include <xgraphics.h>
#else
#include <windows.h>
#include <d3d9.h>
#endif
#include <d3dx9.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SAFE_RELEASE(p) do { if (p) { (p)->Release(); (p) = NULL; } } while (0)

#ifdef _XBOX
/* Linear textures: written row by row. They can't wrap */
#define FMT_ARGB8888 D3DFMT_LIN_A8R8G8B8
#define FMT_RGB565   D3DFMT_LIN_R5G6B5
#define FMT_L16      D3DFMT_LIN_A8L8
#define VB_COUNT     4
#define VB_VERTICES  32768
#else
#define FMT_ARGB8888 D3DFMT_A8R8G8B8
#define FMT_RGB565   D3DFMT_R5G6B5
#define FMT_L16      D3DFMT_A8L8
#define VB_COUNT     1
#define VB_VERTICES  65536
#endif

#define VIDEO_RING 3

struct Rd3dTexture {
	int width, height;
	D3DFORMAT format;
	int bytes;
	bool dynamic;
	int levels;
	int count, current;
	uint32_t used; /* last frame it was drawn in */
	LPDIRECT3DTEXTURE9 tex[VIDEO_RING];
};

/* Constants of the vertex shaders */
enum {
	VSC_MODELVIEW = 0,
	VSC_MVP = 3,
	VSC_PARAMS = 7,
	VSC_LIGHT_POS = 8,
	VSC_LIGHT_COLOR = 16,
	VSC_LIGHT_SPOT = 24,
	VSC_LIGHT_EXP = 32,
	VSC_COUNT = 34
};

/* Simple HLSL, for the compilers of the XDK, of Windows and of Wine: all the
 * constants in one array, no loops and no unused inputs */
static const char *const kShaders =
	"float4 c[34] : register(c0);\n"
	"#define MV(i) c[i]\n"
	"#define MVP(i) c[3 + i]\n"
	"#define PARAMS c[7]\n" /* half pixel x, y; alpha */
	"sampler s0     : register(s0);\n"
	"struct VO { float4 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; };\n"
	"float4 project(float4 p) {\n"
	"  float4 o;\n"
	"  o.x = dot(MVP(0), p); o.y = dot(MVP(1), p); o.z = dot(MVP(2), p); o.w = dot(MVP(3), p);\n"
	"  o.xy += PARAMS.xy * o.w;\n"
	"  return o;\n"
	"}\n"
	"VO vs_color(float3 p : POSITION, float2 uv : TEXCOORD0, float4 col : COLOR0) {\n"
	"  VO o; o.pos = project(float4(p, 1)); o.col = col; o.uv = uv; return o;\n"
	"}\n"
	"struct BO { float4 pos : POSITION; float4 col : COLOR0; float2 uv : TEXCOORD0; float4 lim : TEXCOORD1; };\n"
	"BO vs_bounded(float3 p : POSITION, float3 n : NORMAL, float2 uv : TEXCOORD0, float4 col : COLOR0) {\n"
	"  BO o; o.pos = project(float4(p.xy, 0, 1)); o.col = col; o.uv = uv; o.lim = float4(n, p.z); return o;\n"
	"}\n"
	"float3 one_light(float3 e, float3 n, float4 p, float4 col, float4 spot, float exponent) {\n"
	"  float3 d = p.xyz - e * p.w;\n"
	"  float dd = max(dot(d, d), 1e-12);\n"
	"  d *= rsqrt(dd);\n"
	"  float s = -dot(d, spot.xyz);\n"
	"  float att = saturate((s - spot.w) * 1e5) * pow(max(s, 1e-4), exponent) / (1.0 + col.w * dd * p.w);\n"
	"  return col.xyz * (att * max(dot(n, d), 0.0));\n"
	"}\n"
	/* position, colour (w: quadratic attenuation), spot (w: cosine of the cutoff), exponent */
	"#define LIGHT(i, x) one_light(e, en, c[8 + i], c[16 + i], c[24 + i], x)\n"
	"VO lit_vertex(float3 color, float3 p, float2 uv) {\n"
	"  VO o; o.pos = project(float4(p, 1)); o.col = float4(saturate(color), PARAMS.z); o.uv = uv; return o;\n"
	"}\n"
	"float3 eye_pos(float3 p) { float4 v = float4(p, 1); return float3(dot(MV(0), v), dot(MV(1), v), dot(MV(2), v)); }\n"
	"float3 eye_normal(float3 n) {\n"
	"  return normalize(float3(dot(MV(0).xyz, n), dot(MV(1).xyz, n), dot(MV(2).xyz, n)) + float3(0, 0, 1e-12));\n"
	"}\n"
	"#define FOUR LIGHT(0, c[32].x) + LIGHT(1, c[32].y) + LIGHT(2, c[32].z) + LIGHT(3, c[32].w)\n"
	"VO vs_lit4(float3 p : POSITION, float3 n : NORMAL, float2 uv : TEXCOORD0) {\n"
	"  float3 e = eye_pos(p), en = eye_normal(n);\n"
	"  return lit_vertex(FOUR, p, uv);\n"
	"}\n"
	"VO vs_lit8(float3 p : POSITION, float3 n : NORMAL, float2 uv : TEXCOORD0) {\n"
	"  float3 e = eye_pos(p), en = eye_normal(n);\n"
	"  return lit_vertex(FOUR + LIGHT(4, c[33].x) + LIGHT(5, c[33].y) + LIGHT(6, c[33].z) + LIGHT(7, c[33].w), p, uv);\n"
	"}\n"
	"float4 ps_color(float4 col : COLOR0, float2 uv : TEXCOORD0) : COLOR0 { return tex2D(s0, uv) * col; }\n"
	"float4 ps_grey(float4 col : COLOR0, float2 uv : TEXCOORD0) : COLOR0 {\n"
	"  float4 t = tex2D(s0, uv); float g = (t.r + t.g + t.b) / 3.0; return float4(g, g, g, 1) * col;\n"
	"}\n"
	"float4 ps_bounded(float4 col : COLOR0, float2 uv : TEXCOORD0, float4 lim : TEXCOORD1) : COLOR0 {\n"
	"  return tex2D(s0, min(max(uv, lim.xy), lim.zw)) * col;\n"
	"}\n"
	"float4 ps_fade(float4 col : COLOR0, float2 uv : TEXCOORD0, float4 lim : TEXCOORD1) : COLOR0 {\n"
	"  float4 t = tex2D(s0, uv) * col; return float4(t.rgb + lim.x * t.a, t.a);\n"
	"}\n"
	"void ps_depth(float2 uv : TEXCOORD0, out float4 o : COLOR0, out float z : DEPTH) {\n"
	"  float4 t = tex2D(s0, uv); o = 0; z = (t.r * 255.0 + t.a * 65280.0) / 65535.0;\n"
	"}\n";

static LPDIRECT3DDEVICE9 s_dev = NULL;
static bool s_active = false;
static bool s_wanted = false; /* rd3d_create() waits for the main thread */

static int s_gameW, s_gameH;
static int s_width, s_height; /* of the image */

static LPDIRECT3DVERTEXSHADER9 s_vsColor = NULL, s_vsBounded = NULL;
static LPDIRECT3DVERTEXSHADER9 s_vsLit[2] = { NULL, NULL }; /* up to 4 and 8 lights */
static LPDIRECT3DPIXELSHADER9 s_ps[5] = { NULL, NULL, NULL, NULL, NULL };
static LPDIRECT3DVERTEXDECLARATION9 s_decl = NULL;

static LPDIRECT3DTEXTURE9 s_frame[2] = { NULL, NULL };
static LPDIRECT3DSURFACE9 s_frameSurface[2] = { NULL, NULL }; /* PC */
static LPDIRECT3DSURFACE9 s_edramColor = NULL;                /* Xbox 360 */
static LPDIRECT3DSURFACE9 s_depth = NULL;
static int s_front = 0;
static bool s_frontValid = false;
static Rd3dTexture *s_white = NULL;
static Rd3dTexture *s_stored = NULL;
static bool s_storedValid = false;

static LPDIRECT3DVERTEXBUFFER9 s_vb[VB_COUNT];
static int s_vbIndex = 0;
static int s_vbUsed = 0;       /* vertices already handed out */
static Rd3dVertex *s_vbData = NULL;
#ifdef _XBOX
static DWORD s_vbFence[VB_COUNT];
static bool s_vbFenced[VB_COUNT];
#endif

static bool s_open = false;     /* the device is set up for us */
static bool s_partial = false;  /* the back texture has an unfinished frame */

static Rd3dState s_batch;       /* of the vertices not drawn yet */
static int s_batchStart = 0;
static int s_batchCount = 0;
static Rd3dState s_applied;
static bool s_appliedValid = false;
static const void *s_appliedVS = NULL;
static bool s_appliedLevels = false;

struct Area {
	int x, y, width, height;
};
static Area s_view;             /* what the core wants */
static Area s_appliedView;

static float s_modelview[16], s_projection[16];
static bool s_matricesDirty = true;
static Rd3dLight s_lights[RD3D_MAX_LIGHTS];
static int s_lightCount = 0;
static bool s_lightsDirty = true;
static float s_alpha = -1.0f;

static Rd3dStats s_stats;
static uint32_t s_frameNumber = 1;

static void log_hr(bool error, const char *what, HRESULT hr) {
	char text[100];
	sprintf(text, "%.80s (0x%08lX)", what, (unsigned long)hr);
	retro_d3d_log(error, text);
}

/* ---- State of the frontend ---------------------------------------------- */

static const D3DRENDERSTATETYPE kSavedStates[] = {
	D3DRS_ZENABLE, D3DRS_ZWRITEENABLE, D3DRS_ZFUNC, D3DRS_CULLMODE,
	D3DRS_STENCILENABLE, D3DRS_STENCILFAIL, D3DRS_STENCILZFAIL, D3DRS_STENCILPASS,
	D3DRS_STENCILFUNC, D3DRS_STENCILREF, D3DRS_STENCILMASK, D3DRS_STENCILWRITEMASK,
	D3DRS_ALPHABLENDENABLE, D3DRS_SRCBLEND, D3DRS_DESTBLEND, D3DRS_BLENDOP,
	D3DRS_ALPHATESTENABLE, D3DRS_ALPHAFUNC, D3DRS_ALPHAREF,
	D3DRS_SCISSORTESTENABLE, D3DRS_COLORWRITEENABLE,
	D3DRS_DEPTHBIAS, D3DRS_SLOPESCALEDEPTHBIAS,
	D3DRS_SRCBLENDALPHA, D3DRS_DESTBLENDALPHA,
#ifdef _XBOX
	D3DRS_VIEWPORTENABLE, D3DRS_HIZENABLE, D3DRS_HIZWRITEENABLE
#else
	D3DRS_FILLMODE, D3DRS_CLIPPING, D3DRS_FOGENABLE, D3DRS_SRGBWRITEENABLE,
	D3DRS_TWOSIDEDSTENCILMODE, D3DRS_SEPARATEALPHABLENDENABLE
#endif
};
static const D3DSAMPLERSTATETYPE kSavedSampler[] = {
	D3DSAMP_MINFILTER, D3DSAMP_MAGFILTER, D3DSAMP_MIPFILTER, D3DSAMP_ADDRESSU, D3DSAMP_ADDRESSV
};
#define ARRAY_COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))

static struct {
	DWORD states[ARRAY_COUNT(kSavedStates)];
	DWORD sampler[ARRAY_COUNT(kSavedSampler)];
	LPDIRECT3DBASETEXTURE9 texture;
	LPDIRECT3DVERTEXSHADER9 vs;
	LPDIRECT3DPIXELSHADER9 ps;
	LPDIRECT3DVERTEXDECLARATION9 decl;
	LPDIRECT3DSURFACE9 target, depth;
	D3DVIEWPORT9 viewport;
	RECT scissor;
	float constants[VSC_COUNT][4];
#ifndef _XBOX
	LPDIRECT3DVERTEXBUFFER9 stream;
	UINT offset, stride;
	bool scene;
#endif
} s_saved;

static void save_frontend_state() {
	memset(&s_saved, 0, sizeof(s_saved));
	int i;
	for (i = 0; i < ARRAY_COUNT(kSavedStates); i++)
		s_dev->GetRenderState(kSavedStates[i], &s_saved.states[i]);
	for (i = 0; i < ARRAY_COUNT(kSavedSampler); i++)
		s_dev->GetSamplerState(0, kSavedSampler[i], &s_saved.sampler[i]);
	s_dev->GetTexture(0, &s_saved.texture);
	s_dev->GetVertexShader(&s_saved.vs);
	s_dev->GetPixelShader(&s_saved.ps);
	s_dev->GetVertexDeclaration(&s_saved.decl);
	s_dev->GetViewport(&s_saved.viewport);
	s_dev->GetScissorRect(&s_saved.scissor);
	s_dev->GetVertexShaderConstantF(0, s_saved.constants[0], VSC_COUNT);
	if (FAILED(s_dev->GetRenderTarget(0, &s_saved.target)))
		s_saved.target = NULL;
	if (FAILED(s_dev->GetDepthStencilSurface(&s_saved.depth)))
		s_saved.depth = NULL;
#ifndef _XBOX
	s_dev->GetStreamSource(0, &s_saved.stream, &s_saved.offset, &s_saved.stride);
	/* (fails if the frontend had one open: then it's its business) */
	s_saved.scene = SUCCEEDED(s_dev->BeginScene());
#endif
}

static void restore_frontend_state() {
	int i;
#ifndef _XBOX
	if (s_saved.scene)
		s_dev->EndScene();
	s_dev->SetStreamSource(0, s_saved.stream, s_saved.offset, s_saved.stride);
	SAFE_RELEASE(s_saved.stream);
#else
	/* (the frontend sets its own before each quad) */
	s_dev->SetStreamSource(0, NULL, 0, 0);
#endif
	if (s_saved.target)
		s_dev->SetRenderTarget(0, s_saved.target);
	s_dev->SetDepthStencilSurface(s_saved.depth);
	SAFE_RELEASE(s_saved.target);
	SAFE_RELEASE(s_saved.depth);
	for (i = 0; i < ARRAY_COUNT(kSavedStates); i++)
		s_dev->SetRenderState(kSavedStates[i], s_saved.states[i]);
	for (i = 0; i < ARRAY_COUNT(kSavedSampler); i++)
		s_dev->SetSamplerState(0, kSavedSampler[i], s_saved.sampler[i]);
	s_dev->SetTexture(0, s_saved.texture);
	SAFE_RELEASE(s_saved.texture);
	s_dev->SetVertexShader(s_saved.vs);
	s_dev->SetPixelShader(s_saved.ps);
	s_dev->SetVertexDeclaration(s_saved.decl);
	SAFE_RELEASE(s_saved.vs);
	SAFE_RELEASE(s_saved.ps);
	SAFE_RELEASE(s_saved.decl);
	/* after SetRenderTarget, which changes them */
	s_dev->SetViewport(&s_saved.viewport);
	s_dev->SetScissorRect(&s_saved.scissor);
	s_dev->SetVertexShaderConstantF(0, s_saved.constants[0], VSC_COUNT);
}

/* ---- Textures ------------------------------------------------------------ */

static void write_rows(void *dst, int dstPitch, const void *src, int pitch, int rowBytes, int rows) {
	for (int y = 0; y < rows; y++)
		memcpy((uint8_t *)dst + y * dstPitch, (const uint8_t *)src + y * pitch, rowBytes);
}

static bool fill_texture(LPDIRECT3DTEXTURE9 tex, int level, bool discard, const void *data, int pitch, int rowBytes, int rows) {
	D3DLOCKED_RECT lr;
#ifdef _XBOX
	DWORD flags = 0;
	(void)discard;
#else
	DWORD flags = discard ? D3DLOCK_DISCARD : 0;
#endif
	if (FAILED(tex->LockRect(level, &lr, NULL, flags)))
		return false;
	write_rows(lr.pBits, lr.Pitch, data, pitch, rowBytes, rows);
	tex->UnlockRect(level);
	return true;
}

#ifdef _XBOX
/* A linear texture for the CPU to read, which takes ages out of its cache
 * (20 MB/s) */
static HRESULT create_cached_texture(int width, int height, LPDIRECT3DTEXTURE9 *tex) {
	HRESULT hr = s_dev->CreateTexture(width, height, 1, D3DUSAGE_CPU_CACHED_MEMORY, D3DFMT_LIN_A8R8G8B8, D3DPOOL_DEFAULT, tex, NULL);
	if (FAILED(hr))
		hr = s_dev->CreateTexture(width, height, 1, 0, D3DFMT_LIN_A8R8G8B8, D3DPOOL_DEFAULT, tex, NULL);
	return hr;
}
#endif

/* data: one image per level, each half the size of the previous one. pitch: of
 * the first one; the rest have their rows together */
static LPDIRECT3DTEXTURE9 create_model_texture(int width, int height, int levels, const void *const *data, int pitch) {
	LPDIRECT3DTEXTURE9 tex = NULL;
	LPDIRECT3DTEXTURE9 temp = NULL;
	int i;
	HRESULT hr = s_dev->CreateTexture(width, height, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &tex, NULL);
#ifdef _XBOX
	/* Only tiled textures can wrap, and the CPU can't write them directly */
	for (i = 0; i < levels && SUCCEEDED(hr); i++) {
		const int w = width >> i, h = height >> i;
		LPDIRECT3DSURFACE9 src = NULL, dst = NULL;
		hr = create_cached_texture(w, h, &temp);
		if (SUCCEEDED(hr) && !fill_texture(temp, 0, false, data[i], i ? w * 4 : pitch, w * 4, h))
			hr = E_FAIL;
		if (SUCCEEDED(hr)) {
			temp->GetSurfaceLevel(0, &src);
			tex->GetSurfaceLevel(i, &dst);
			hr = (src && dst) ? D3DXLoadSurfaceFromSurface(dst, NULL, NULL, src, NULL, NULL, D3DX_FILTER_NONE, 0) : E_FAIL;
			SAFE_RELEASE(src);
			SAFE_RELEASE(dst);
		}
		SAFE_RELEASE(temp);
	}
#else
	if (SUCCEEDED(hr))
		hr = s_dev->CreateTexture(width, height, levels, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &temp, NULL);
	for (i = 0; i < levels && SUCCEEDED(hr); i++) {
		const int w = width >> i, h = height >> i;
		if (!fill_texture(temp, i, false, data[i], i ? w * 4 : pitch, w * 4, h))
			hr = E_FAIL;
	}
	if (SUCCEEDED(hr))
		hr = s_dev->UpdateTexture(temp, tex);
	SAFE_RELEASE(temp);
#endif
	if (FAILED(hr))
		SAFE_RELEASE(tex);
	return tex;
}

static Rd3dTexture *new_model_texture(int width, int height, int levels, const void *const *data, int pitch) {
	if (!s_dev || width <= 0 || height <= 0 || levels <= 0 || !data[0])
		return NULL;
	Rd3dTexture *t = (Rd3dTexture *)calloc(1, sizeof(Rd3dTexture));
	if (!t)
		return NULL;
	t->width = width;
	t->height = height;
	t->bytes = 4;
	t->format = D3DFMT_A8R8G8B8;
	t->levels = levels;
	t->count = 1;
	t->tex[0] = create_model_texture(width, height, levels, data, pitch);
	if (!t->tex[0]) {
		log_hr(true, "D3D9: a texture could not be created", E_FAIL);
		free(t);
		return NULL;
	}
	return t;
}

Rd3dTexture *rd3d_texture_create_levels(int width, int height, int levels, const uint32_t *const *data) {
	/* (On Xbox 360 the ones of 16 pixels and less share a block) */
	int count = 1;
	while (count < levels && count < 8 && (width >> count) >= 32 && (height >> count) >= 32)
		count++;
	const void *rows[8];
	for (int i = 0; i < count; i++)
		rows[i] = data[i];
	return new_model_texture(width, height, count, rows, width * 4);
}

Rd3dTexture *rd3d_texture_create(int width, int height, Rd3dFormat format, Rd3dUsage usage, const void *data, int pitch) {
	if (usage == RD3D_USAGE_MODEL)
		return new_model_texture(width, height, 1, &data, pitch);
	if (!s_dev || width <= 0 || height <= 0)
		return NULL;

	Rd3dTexture *t = (Rd3dTexture *)calloc(1, sizeof(Rd3dTexture));
	if (!t)
		return NULL;
	t->width = width;
	t->height = height;
	t->bytes = (format == RD3D_FMT_ARGB8888) ? 4 : 2;
	t->format = (format == RD3D_FMT_ARGB8888) ? FMT_ARGB8888 : (format == RD3D_FMT_RGB565) ? FMT_RGB565 : FMT_L16;
	t->levels = 1;
	t->count = 1;

	HRESULT hr = S_OK;
#ifdef _XBOX
	/* The GPU may still be reading the previous image of the video */
	if (usage == RD3D_USAGE_VIDEO)
		t->count = VIDEO_RING;
	for (int i = 0; i < t->count && SUCCEEDED(hr); i++)
		hr = s_dev->CreateTexture(width, height, 1, 0, t->format, D3DPOOL_DEFAULT, &t->tex[i], NULL);
	if (SUCCEEDED(hr) && data)
		rd3d_texture_update(t, data, pitch);
#else
	if (usage == RD3D_USAGE_VIDEO) {
		t->dynamic = true;
		hr = s_dev->CreateTexture(width, height, 1, D3DUSAGE_DYNAMIC, t->format, D3DPOOL_DEFAULT, &t->tex[0], NULL);
		if (SUCCEEDED(hr) && data)
			rd3d_texture_update(t, data, pitch);
	} else {
		LPDIRECT3DTEXTURE9 temp = NULL;
		hr = s_dev->CreateTexture(width, height, 1, 0, t->format, D3DPOOL_DEFAULT, &t->tex[0], NULL);
		if (SUCCEEDED(hr))
			hr = s_dev->CreateTexture(width, height, 1, 0, t->format, D3DPOOL_SYSTEMMEM, &temp, NULL);
		if (SUCCEEDED(hr) && data && fill_texture(temp, 0, false, data, pitch, width * t->bytes, height))
			hr = s_dev->UpdateTexture(temp, t->tex[0]);
		SAFE_RELEASE(temp);
	}
#endif
	if (FAILED(hr)) {
		log_hr(true, "D3D9: an image could not be created", hr);
		rd3d_texture_destroy(t);
		return NULL;
	}
	return t;
}

static void flush();

void rd3d_texture_update(Rd3dTexture *t, const void *data, int pitch) {
	if (!t || !data)
		return;
	if (s_batchCount && s_batch.texture == t)
		flush();
	if (t->count > 1) {
		t->current = (t->current + 1) % t->count;
		/* it's another texture for the device */
		s_appliedValid = false;
	}
	fill_texture(t->tex[t->current], 0, t->dynamic, data, pitch, t->width * t->bytes, t->height);
}

void rd3d_texture_destroy(Rd3dTexture *t) {
	if (!t)
		return;
	if (s_batchCount && s_batch.texture == t)
		flush();
	if (s_appliedValid && s_applied.texture == t) {
		if (s_open)
			s_dev->SetTexture(0, NULL);
		s_appliedValid = false;
	}
#ifdef _XBOX
	/* The GPU can still have to draw with it */
	if (s_dev && t->used && s_frameNumber - t->used < 4)
		s_dev->BlockUntilIdle();
#endif
	for (int i = 0; i < VIDEO_RING; i++)
		SAFE_RELEASE(t->tex[i]);
	free(t);
}

/* ---- Batches ------------------------------------------------------------- */

static void multiply_row(float out[4], const float *a, int row, const float *b) {
	/* row of a * b, both column major */
	for (int c = 0; c < 4; c++)
		out[c] = a[row] * b[c * 4] + a[4 + row] * b[c * 4 + 1] + a[8 + row] * b[c * 4 + 2] + a[12 + row] * b[c * 4 + 3];
}

static void apply_view(const Area &a) {
	if (!memcmp(&a, &s_appliedView, sizeof(a)))
		return;
	D3DVIEWPORT9 vp;
	vp.X = a.x;
	vp.Y = a.y;
	vp.Width = a.width;
	vp.Height = a.height;
	vp.MinZ = 0.0f;
	vp.MaxZ = 1.0f;
	s_dev->SetViewport(&vp);
	const bool whole = (a.x == 0 && a.y == 0 && a.width == s_width && a.height == s_height);
	if (!whole) {
		RECT rect;
		rect.left = a.x;
		rect.top = a.y;
		rect.right = a.x + a.width;
		rect.bottom = a.y + a.height;
		s_dev->SetScissorRect(&rect);
	}
	s_dev->SetRenderState(D3DRS_SCISSORTESTENABLE, !whole);
	s_appliedView = a;
	s_alpha = -1.0f; /* its constant has the size of a pixel too */
}

/* Clearing and copying are for the whole image */
static void apply_whole_view() {
	Area a;
	a.x = 0;
	a.y = 0;
	a.width = s_width;
	a.height = s_height;
	apply_view(a);
}

static void apply_constants(const Rd3dState &st) {
	if (s_matricesDirty) {
		float c[7][4];
		int i;
		for (i = 0; i < 3; i++) {
			for (int k = 0; k < 4; k++)
				c[i][k] = s_modelview[k * 4 + i];
		}
		for (i = 0; i < 4; i++)
			multiply_row(c[3 + i], s_projection, i, s_modelview);
		/* z: from [-w, w] to [0, w] */
		for (i = 0; i < 4; i++)
			c[5][i] = 0.5f * (c[5][i] + c[6][i]);
		s_dev->SetVertexShaderConstantF(VSC_MODELVIEW, c[0], 7);
		s_matricesDirty = false;
	}
	if (st.alpha != s_alpha) {
		float params[4];
		params[0] = -1.0f / s_appliedView.width;
		params[1] = 1.0f / s_appliedView.height;
		params[2] = st.alpha;
		params[3] = 0.0f;
		s_dev->SetVertexShaderConstantF(VSC_PARAMS, params, 1);
		s_alpha = st.alpha;
	}
	if (st.lighting && s_lightsDirty) {
		float c[VSC_COUNT - VSC_LIGHT_POS][4];
		memset(c, 0, sizeof(c));
		for (int i = 0; i < RD3D_MAX_LIGHTS; i++) {
			float *spot = c[2 * RD3D_MAX_LIGHTS + i];
			spot[3] = -2.0f;
			if (i >= s_lightCount) {
				c[i][2] = 1.0f;
				continue;
			}
			const Rd3dLight &l = s_lights[i];
			memcpy(c[i], l.pos, sizeof(l.pos));
			memcpy(c[RD3D_MAX_LIGHTS + i], l.color, sizeof(l.color));
			c[RD3D_MAX_LIGHTS + i][3] = l.quadratic;
			memcpy(spot, l.spot_dir, sizeof(l.spot_dir));
			spot[3] = l.spot_cos;
			c[VSC_LIGHT_EXP - VSC_LIGHT_POS + i / 4][i % 4] = l.spot_exp;
		}
		s_dev->SetVertexShaderConstantF(VSC_LIGHT_POS, c[0], VSC_COUNT - VSC_LIGHT_POS);
		s_lightsDirty = false;
	}
}

static DWORD float_bits(float f) {
	DWORD d;
	memcpy(&d, &f, sizeof(d));
	return d;
}

static void apply_state(const Rd3dState &st) {
	const bool all = !s_appliedValid;
	const Rd3dState &old = s_applied;
#define CHANGED(f) (all || old.f != st.f)
#define RS(s, v) s_dev->SetRenderState(s, v)

	LPDIRECT3DVERTEXSHADER9 vs = st.lighting ? s_vsLit[s_lightCount > 4] : (st.program == RD3D_PROGRAM_BOUNDED || st.program == RD3D_PROGRAM_FADE) ? s_vsBounded : s_vsColor;
	if (all || vs != s_appliedVS) {
		s_dev->SetVertexShader(vs);
		s_appliedVS = vs;
	}
	if (CHANGED(program))
		s_dev->SetPixelShader(s_ps[st.program]);
	if (CHANGED(texture)) {
		Rd3dTexture *t = st.texture ? st.texture : s_white;
		t->used = s_frameNumber;
		s_dev->SetTexture(0, t->tex[t->current]);
		if (all || (t->levels > 1) != s_appliedLevels) {
			s_appliedLevels = t->levels > 1;
			s_dev->SetSamplerState(0, D3DSAMP_MIPFILTER, s_appliedLevels ? D3DTEXF_POINT : D3DTEXF_NONE);
		}
	}
	if (CHANGED(linear)) {
		s_dev->SetSamplerState(0, D3DSAMP_MINFILTER, st.linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
		s_dev->SetSamplerState(0, D3DSAMP_MAGFILTER, st.linear ? D3DTEXF_LINEAR : D3DTEXF_POINT);
	}
	if (CHANGED(wrap)) {
		const DWORD mode = st.wrap == RD3D_WRAP_MIRROR ? D3DTADDRESS_MIRROR : st.wrap ? D3DTADDRESS_WRAP : D3DTADDRESS_CLAMP;
		s_dev->SetSamplerState(0, D3DSAMP_ADDRESSU, mode);
		s_dev->SetSamplerState(0, D3DSAMP_ADDRESSV, mode);
	}
	if (CHANGED(blend)) {
		RS(D3DRS_ALPHABLENDENABLE, st.blend != RD3D_BLEND_OFF);
		if (st.blend != RD3D_BLEND_OFF) {
			RS(D3DRS_SRCBLEND, st.blend == RD3D_BLEND_PREMULTIPLIED ? D3DBLEND_ONE : D3DBLEND_SRCALPHA);
			RS(D3DRS_DESTBLEND, st.blend == RD3D_BLEND_ADD ? D3DBLEND_ONE : D3DBLEND_INVSRCALPHA);
			/* On Xbox 360 the alpha channel always has factors of its own */
			RS(D3DRS_SRCBLENDALPHA, D3DBLEND_ONE);
			RS(D3DRS_DESTBLENDALPHA, D3DBLEND_ONE);
		}
	}
	/* The depth is only written with the test on */
	if (CHANGED(depth_test) || CHANGED(depth_func) || CHANGED(depth_write)) {
		RS(D3DRS_ZENABLE, st.depth_test ? D3DZB_TRUE : D3DZB_FALSE);
		RS(D3DRS_ZWRITEENABLE, st.depth_test && st.depth_write);
		RS(D3DRS_ZFUNC, st.depth_func == RD3D_ZFUNC_LESS ? D3DCMP_LESS : st.depth_func == RD3D_ZFUNC_LEQUAL ? D3DCMP_LESSEQUAL : D3DCMP_ALWAYS);
	}
	if (CHANGED(color_write))
		RS(D3DRS_COLORWRITEENABLE, st.color_write ? 0xF : 0);
	if (CHANGED(alpha_test) || CHANGED(alpha_ref)) {
		RS(D3DRS_ALPHATESTENABLE, st.alpha_test != RD3D_ALPHA_OFF);
		RS(D3DRS_ALPHAFUNC, st.alpha_test == RD3D_ALPHA_GREATER ? D3DCMP_GREATER : D3DCMP_GREATEREQUAL);
		RS(D3DRS_ALPHAREF, st.alpha_ref);
	}
	if (CHANGED(cull))
		RS(D3DRS_CULLMODE, st.cull ? D3DCULL_CCW : D3DCULL_NONE);
	if (CHANGED(stencil)) {
		RS(D3DRS_STENCILENABLE, st.stencil != RD3D_STENCIL_OFF);
		if (st.stencil != RD3D_STENCIL_OFF) {
			const bool once = (st.stencil == RD3D_STENCIL_ONCE);
			const DWORD op = (st.stencil == RD3D_STENCIL_MARK) ? D3DSTENCILOP_REPLACE : D3DSTENCILOP_KEEP;
			RS(D3DRS_STENCILFUNC, st.stencil == RD3D_STENCIL_MARK ? D3DCMP_ALWAYS : D3DCMP_EQUAL);
			RS(D3DRS_STENCILREF, once ? 0 : 1);
			RS(D3DRS_STENCILMASK, 0xFF);
			RS(D3DRS_STENCILWRITEMASK, 0xFF);
			RS(D3DRS_STENCILFAIL, op);
			RS(D3DRS_STENCILZFAIL, op);
			RS(D3DRS_STENCILPASS, once ? D3DSTENCILOP_INCRSAT : op);
		}
	}
	if (CHANGED(offset_slope) || CHANGED(offset_units)) {
		RS(D3DRS_SLOPESCALEDEPTHBIAS, float_bits(st.offset_slope));
		RS(D3DRS_DEPTHBIAS, float_bits(st.offset_units / 16777216.0f));
	}
#undef CHANGED
	s_applied = st;
	s_appliedValid = true;
}

static void unlock_vb() {
	if (s_vbData) {
		s_vb[s_vbIndex]->Unlock();
		s_vbData = NULL;
	}
}

static bool lock_vb(int count) {
	void *p = NULL;
#ifdef _XBOX
	/* It stays locked until it's full: writing vertices the GPU hasn't been
	 * told about yet is harmless */
	if (s_vbData && s_vbUsed + count <= VB_VERTICES)
		return true;
	if (s_vbData) {
		unlock_vb();
		s_vbFence[s_vbIndex] = s_dev->InsertFence();
		s_vbFenced[s_vbIndex] = true;
		s_vbIndex = (s_vbIndex + 1) % VB_COUNT;
	}
	if (s_vbFenced[s_vbIndex]) {
		if (s_dev->IsFencePending(s_vbFence[s_vbIndex]))
			s_dev->BlockOnFence(s_vbFence[s_vbIndex]);
		s_vbFenced[s_vbIndex] = false;
	}
	s_vb[s_vbIndex]->Lock(0, VB_VERTICES * sizeof(Rd3dVertex), &p, 0);
	s_vbUsed = 0;
	s_dev->SetStreamSource(0, s_vb[s_vbIndex], 0, sizeof(Rd3dVertex));
#else
	if (s_vbData)
		return true;
	/* The whole rest: the size of the batch isn't known yet. The caller
	 * flushes when the next vertices don't fit */
	if (s_vbUsed + count > VB_VERTICES)
		s_vbUsed = 0;
	s_vb[0]->Lock(s_vbUsed * sizeof(Rd3dVertex), (VB_VERTICES - s_vbUsed) * sizeof(Rd3dVertex), &p,
	              s_vbUsed ? D3DLOCK_NOOVERWRITE : D3DLOCK_DISCARD);
	if (p)
		p = (Rd3dVertex *)p - s_vbUsed;
#endif
	s_vbData = (Rd3dVertex *)p;
	return p != NULL;
}

static void flush() {
	if (!s_batchCount)
		return;
	const int per = (s_batch.primitive == RD3D_LINES) ? 2 : 3;
#ifndef _XBOX
	unlock_vb();
#endif
	apply_view(s_view);
	apply_constants(s_batch);
	apply_state(s_batch);
	s_dev->DrawPrimitive(s_batch.primitive == RD3D_LINES ? D3DPT_LINELIST : D3DPT_TRIANGLELIST, s_batchStart, s_batchCount / per);
	s_stats.draws++;
	s_stats.vertices += s_batchCount;
	s_batchCount = 0;
}

static Rd3dVertex *add_vertices(const Rd3dState &state, int count, bool constants) {
	if (count <= 0 || count > RD3D_MAX_BATCH)
		return NULL;
	if (s_batchCount && (constants || s_vbUsed + count > VB_VERTICES || memcmp(&s_batch, &state, sizeof(state)) != 0))
		flush();
	if (!lock_vb(count))
		return NULL;
	if (!s_batchCount) {
		s_batch = state;
		s_batchStart = s_vbUsed;
	}
	Rd3dVertex *v = s_vbData + s_vbUsed;
	s_vbUsed += count;
	s_batchCount += count;
	return v;
}

/* ---- Frames -------------------------------------------------------------- */

/* The whole target from a texture, or a rectangle of its size in black */
static void draw_whole(LPDIRECT3DTEXTURE9 tex, bool linear) {
	Rd3dVertex v[4];
	float identity[4][4];
	int i;

	flush();
	apply_whole_view();
	memset(v, 0, sizeof(v));
	for (i = 0; i < 4; i++) {
		v[i].u = (float)(i & 1);
		v[i].v = (float)(i >> 1);
		v[i].x = v[i].u * 2.0f - 1.0f;
		v[i].y = 1.0f - v[i].v * 2.0f;
		v[i].color = 0xFFFFFFFF;
	}
	Rd3dState st;
	memset(&st, 0, sizeof(st));
	st.color_write = 1;
	st.linear = linear;
	st.alpha = 1.0f;
	apply_constants(st);
	apply_state(st);
	memset(identity, 0, sizeof(identity));
	for (i = 0; i < 4; i++)
		identity[i][i] = 1.0f;
	s_dev->SetVertexShaderConstantF(VSC_MVP, identity[0], 4);
	s_dev->SetTexture(0, tex);
	s_dev->DrawPrimitiveUP(D3DPT_TRIANGLESTRIP, 2, v, sizeof(Rd3dVertex));
	/* DrawPrimitiveUP leaves no stream */
#ifdef _XBOX
	s_dev->SetStreamSource(0, s_vb[s_vbIndex], 0, sizeof(Rd3dVertex));
#else
	s_dev->SetStreamSource(0, s_vb[0], 0, sizeof(Rd3dVertex));
#endif
	s_matricesDirty = true;
	s_appliedValid = false;
}

static void open_frame(bool restore) {
	if (s_open)
		return;
	save_frontend_state();
	s_open = true;
	s_appliedValid = false;
	s_matricesDirty = true;
	s_lightsDirty = true;
	s_alpha = -1.0f;

	/* The texture that is going to be the target can't stay bound */
	s_dev->SetTexture(0, NULL);
#ifdef _XBOX
	s_dev->SetRenderTarget(0, s_edramColor);
#else
	s_dev->SetRenderTarget(0, s_frameSurface[s_front ^ 1]);
#endif
	s_dev->SetDepthStencilSurface(s_depth);
	memset(&s_appliedView, 0, sizeof(s_appliedView));
	apply_whole_view();
	s_dev->SetVertexDeclaration(s_decl);
	s_dev->SetStreamSource(0, s_vb[s_vbIndex], 0, sizeof(Rd3dVertex));
	RS(D3DRS_BLENDOP, D3DBLENDOP_ADD);
	s_dev->SetSamplerState(0, D3DSAMP_MIPFILTER, D3DTEXF_NONE);
#ifdef _XBOX
	RS(D3DRS_VIEWPORTENABLE, TRUE);
	RS(D3DRS_HIZENABLE, D3DHIZ_DISABLE);
	RS(D3DRS_HIZWRITEENABLE, D3DHIZ_DISABLE);
#else
	RS(D3DRS_FILLMODE, D3DFILL_SOLID);
	RS(D3DRS_CLIPPING, TRUE);
	RS(D3DRS_FOGENABLE, FALSE);
	RS(D3DRS_SRGBWRITEENABLE, FALSE);
	RS(D3DRS_TWOSIDEDSTENCILMODE, FALSE);
	RS(D3DRS_SEPARATEALPHABLENDENABLE, FALSE);
	s_dev->SetSamplerState(0, D3DSAMP_SRGBTEXTURE, FALSE);
#endif

	if (s_partial) {
		/* Back to a frame left halfway */
#ifdef _XBOX
		s_dev->Clear(0, NULL, D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0, 1.0f, 0);
		draw_whole(s_frame[s_front ^ 1], false);
#endif
		s_partial = false;
	} else if (restore) {
		/* The games expect the previous image to be there */
		s_dev->Clear(0, NULL, D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL, 0xFF000000, 1.0f, 0);
		if (s_frontValid)
			draw_whole(s_frame[s_front], false);
	}
}

static void resolve_to(LPDIRECT3DTEXTURE9 tex) {
#ifdef _XBOX
	apply_whole_view();
	D3DRECT rect;
	D3DPOINT point;
	rect.x1 = 0;
	rect.y1 = 0;
	rect.x2 = s_width;
	rect.y2 = s_height;
	point.x = 0;
	point.y = 0;
	s_dev->Resolve(D3DRESOLVE_RENDERTARGET0, &rect, tex, &point, 0, 0, NULL, 0.0f, 0, NULL);
#else
	(void)tex;
#endif
}

void rd3d_clear(bool color, bool depth, bool stencil) {
	if (!s_active)
		return;
	/* Vertices about to be covered don't matter, but the ones written so far
	 * may have a depth or a stencil that does */
	if (!s_open && color)
		s_partial = false;
	open_frame(!color);
	flush();
	DWORD flags = (color ? D3DCLEAR_TARGET : 0) | (depth ? D3DCLEAR_ZBUFFER : 0) | (stencil ? D3DCLEAR_STENCIL : 0);
	if (flags)
		apply_whole_view();
	if (flags)
		s_dev->Clear(0, NULL, flags, 0xFF000000, 1.0f, 0);
}

void rd3d_set_viewport(int x, int y, int width, int height) {
	Area a;
	a.x = x < 0 ? 0 : x;
	a.y = y < 0 ? 0 : y;
	a.width = (x + width > s_width ? s_width : x + width) - a.x;
	a.height = (y + height > s_height ? s_height : y + height) - a.y;
	if (a.width <= 0 || a.height <= 0 || !memcmp(&a, &s_view, sizeof(a)))
		return;
	if (s_batchCount)
		flush();
	s_view = a;
}

void rd3d_set_matrices(const float modelview[16], const float projection[16]) {
	if (!memcmp(s_modelview, modelview, sizeof(s_modelview)) && !memcmp(s_projection, projection, sizeof(s_projection)))
		return;
	if (s_batchCount)
		flush();
	memcpy(s_modelview, modelview, sizeof(s_modelview));
	memcpy(s_projection, projection, sizeof(s_projection));
	s_matricesDirty = true;
}

void rd3d_set_lights(const Rd3dLight *lights, int count) {
	if (count > RD3D_MAX_LIGHTS)
		count = RD3D_MAX_LIGHTS;
	if (count == s_lightCount && !memcmp(s_lights, lights, count * sizeof(Rd3dLight)))
		return;
	if (s_batchCount && s_batch.lighting)
		flush();
	memcpy(s_lights, lights, count * sizeof(Rd3dLight));
	s_lightCount = count;
	s_lightsDirty = true;
}

Rd3dVertex *rd3d_vertices(const Rd3dState &state, int count) {
	if (!s_active)
		return NULL;
	open_frame(true);
	return add_vertices(state, count, false);
}

/* Ends our use of the device; the image is in the back texture */
static void close_frame() {
	flush();
#ifdef _XBOX
	resolve_to(s_frame[s_front ^ 1]);
#else
	unlock_vb();
#endif
	restore_frontend_state();
	s_open = false;
	s_appliedValid = false;
}

void rd3d_flip(void) {
	if (!s_active)
		return;
	if (!s_open) {
		/* Nothing drawn since the last one: the same image. (If it was left
		 * halfway, the back texture has it all) */
		if (!s_partial)
			return;
	} else {
		close_frame();
	}
	s_partial = false;
	s_front ^= 1;
	s_frontValid = true;
	s_stats.frames++;
	s_frameNumber++;
}

void rd3d_suspend(void) {
	if (!s_open)
		return;
	close_frame();
	s_partial = true;
	s_stats.suspends++;
}

bool rd3d_frame_open(void) {
	return s_open;
}

void *rd3d_front_texture(unsigned *width, unsigned *height) {
	if (!s_active || !s_frontValid)
		return NULL;
	*width = s_width;
	*height = s_height;
	return s_frame[s_front];
}

static Rd3dTexture *create_target_texture() {
	Rd3dTexture *t = (Rd3dTexture *)calloc(1, sizeof(Rd3dTexture));
	if (!t)
		return NULL;
	t->width = s_width;
	t->height = s_height;
	t->format = D3DFMT_A8R8G8B8;
	t->bytes = 4;
	t->levels = 1;
	t->count = 1;
#ifdef _XBOX
	HRESULT hr = s_dev->CreateTexture(s_width, s_height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t->tex[0], NULL);
#else
	HRESULT hr = s_dev->CreateTexture(s_width, s_height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &t->tex[0], NULL);
#endif
	if (FAILED(hr)) {
		free(t);
		return NULL;
	}
	return t;
}

void rd3d_store(void) {
	if (!s_active)
		return;
	if (!s_stored)
		s_stored = create_target_texture();
	if (!s_stored)
		return;
	open_frame(true);
	flush();
#ifdef _XBOX
	resolve_to(s_stored->tex[0]);
#else
	LPDIRECT3DSURFACE9 dst = NULL;
	s_stored->tex[0]->GetSurfaceLevel(0, &dst);
	if (dst)
		s_dev->StretchRect(s_frameSurface[s_front ^ 1], NULL, dst, NULL, D3DTEXF_NONE);
	SAFE_RELEASE(dst);
#endif
	s_storedValid = true;
}

Rd3dTexture *rd3d_stored_texture(void) {
	return s_storedValid ? s_stored : NULL;
}

bool rd3d_read(bool stored, uint32_t *argb, int width, int height) {
	LPDIRECT3DTEXTURE9 tex;
	LPDIRECT3DTEXTURE9 temp = NULL;
	bool ok = false;

	if (!s_active)
		return false;
	if (stored) {
		if (!s_storedValid)
			return false;
		tex = s_stored->tex[0];
	} else if (s_open) {
		flush();
		tex = s_frame[s_front ^ 1];
		resolve_to(tex);
	} else if (s_partial) {
		tex = s_frame[s_front ^ 1];
	} else if (s_frontValid) {
		tex = s_frame[s_front];
	} else {
		return false;
	}

	LPDIRECT3DSURFACE9 src = NULL, dst = NULL;
	D3DLOCKED_RECT lr;
	tex->GetSurfaceLevel(0, &src);
#ifdef _XBOX
	s_dev->BlockUntilIdle();
	if (SUCCEEDED(create_cached_texture(width, height, &temp))) {
		temp->GetSurfaceLevel(0, &dst);
		if (src && dst && SUCCEEDED(D3DXLoadSurfaceFromSurface(dst, NULL, NULL, src, NULL, NULL,
		                                                       (width == s_width) ? D3DX_FILTER_NONE : D3DX_FILTER_LINEAR, 0)) &&
		    SUCCEEDED(dst->LockRect(&lr, NULL, D3DLOCK_READONLY))) {
			for (int y = 0; y < height; y++)
				memcpy(argb + y * width, (const uint8_t *)lr.pBits + y * lr.Pitch, width * 4);
			dst->UnlockRect();
			ok = true;
		}
	}
#else
	if (SUCCEEDED(s_dev->CreateTexture(s_width, s_height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_SYSTEMMEM, &temp, NULL))) {
		temp->GetSurfaceLevel(0, &dst);
		if (src && dst && SUCCEEDED(s_dev->GetRenderTargetData(src, dst)) &&
		    SUCCEEDED(dst->LockRect(&lr, NULL, D3DLOCK_READONLY))) {
			for (int y = 0; y < height; y++) {
				const int sy = (y * 2 + 1) * s_height / (height * 2);
				const uint32_t *row = (const uint32_t *)((const uint8_t *)lr.pBits + sy * lr.Pitch);
				for (int x = 0; x < width; x++)
					argb[y * width + x] = row[(x * 2 + 1) * s_width / (width * 2)];
			}
			dst->UnlockRect();
			ok = true;
		}
	}
#endif
	SAFE_RELEASE(src);
	SAFE_RELEASE(dst);
	SAFE_RELEASE(temp);
	return ok;
}

void rd3d_get_stats(Rd3dStats *stats) {
	*stats = s_stats;
	memset(&s_stats, 0, sizeof(s_stats));
}

/* ---- Creation ------------------------------------------------------------ */

static bool compile(const char *entry, const char *profile, LPDIRECT3DVERTEXSHADER9 *vs, LPDIRECT3DPIXELSHADER9 *ps) {
	LPD3DXBUFFER code = NULL, errors = NULL;
	HRESULT hr = D3DXCompileShader(kShaders, (UINT)strlen(kShaders), NULL, NULL, entry, profile, 0, &code, &errors, NULL);
	if (SUCCEEDED(hr) && code) {
		const DWORD *data = (const DWORD *)code->GetBufferPointer();
		hr = vs ? s_dev->CreateVertexShader(data, vs) : s_dev->CreatePixelShader(data, ps);
	} else {
		if (SUCCEEDED(hr))
			hr = E_FAIL;
		if (errors)
			log_hr(true, (const char *)errors->GetBufferPointer(), hr);
	}
	SAFE_RELEASE(code);
	SAFE_RELEASE(errors);
	if (FAILED(hr)) {
		log_hr(true, entry, hr);
		return false;
	}
	return true;
}

static void release_all() {
	int i;
	retro_show_d3d_texture(NULL, 0, 0);
	if (s_open) {
		s_batchCount = 0;
		restore_frontend_state();
		s_open = false;
	}
	if (s_dev) {
		unlock_vb();
#ifdef _XBOX
		s_dev->BlockUntilIdle();
#endif
	}
	rd3d_texture_destroy(s_white);
	rd3d_texture_destroy(s_stored);
	s_white = NULL;
	s_stored = NULL;
	s_storedValid = false;
	for (i = 0; i < 2; i++) {
		SAFE_RELEASE(s_frameSurface[i]);
		SAFE_RELEASE(s_frame[i]);
	}
	SAFE_RELEASE(s_edramColor);
	SAFE_RELEASE(s_depth);
	for (i = 0; i < VB_COUNT; i++)
		SAFE_RELEASE(s_vb[i]);
	SAFE_RELEASE(s_vsColor);
	SAFE_RELEASE(s_vsBounded);
	SAFE_RELEASE(s_vsLit[0]);
	SAFE_RELEASE(s_vsLit[1]);
	for (i = 0; i < 5; i++)
		SAFE_RELEASE(s_ps[i]);
	SAFE_RELEASE(s_decl);
	s_active = false;
	s_dev = NULL;
}

static bool create_all() {
	static const D3DVERTEXELEMENT9 elements[] = {
		{ 0, 0,  D3DDECLTYPE_FLOAT3,   D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_POSITION, 0 },
		{ 0, 12, D3DDECLTYPE_FLOAT3,   D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_NORMAL, 0 },
		{ 0, 24, D3DDECLTYPE_FLOAT2,   D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_TEXCOORD, 0 },
		{ 0, 32, D3DDECLTYPE_D3DCOLOR, D3DDECLMETHOD_DEFAULT, D3DDECLUSAGE_COLOR, 0 },
		D3DDECL_END()
	};
	HRESULT hr;
	int i;

	if (!compile("vs_color", "vs_3_0", &s_vsColor, NULL) || !compile("vs_lit4", "vs_3_0", &s_vsLit[0], NULL) ||
	    !compile("vs_lit8", "vs_3_0", &s_vsLit[1], NULL) ||
	    !compile("vs_bounded", "vs_3_0", &s_vsBounded, NULL) ||
	    !compile("ps_bounded", "ps_3_0", NULL, &s_ps[RD3D_PROGRAM_BOUNDED]) ||
	    !compile("ps_fade", "ps_3_0", NULL, &s_ps[RD3D_PROGRAM_FADE]) ||
	    !compile("ps_color", "ps_3_0", NULL, &s_ps[RD3D_PROGRAM_COLOR]) ||
	    !compile("ps_depth", "ps_3_0", NULL, &s_ps[RD3D_PROGRAM_DEPTH]) ||
	    !compile("ps_grey", "ps_3_0", NULL, &s_ps[RD3D_PROGRAM_GREY]))
		return false;

	hr = s_dev->CreateVertexDeclaration(elements, &s_decl);
#ifdef _XBOX
	if (SUCCEEDED(hr)) {
		D3DSURFACE_PARAMETERS params;
		memset(&params, 0, sizeof(params));
		hr = s_dev->CreateRenderTarget(s_width, s_height, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE, 0, FALSE, &s_edramColor, &params);
		params.Base = XGSurfaceSize(s_width, s_height, D3DFMT_A8R8G8B8, D3DMULTISAMPLE_NONE);
		if (SUCCEEDED(hr))
			hr = s_dev->CreateDepthStencilSurface(s_width, s_height, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &s_depth, &params);
	}
	for (i = 0; i < 2 && SUCCEEDED(hr); i++)
		hr = s_dev->CreateTexture(s_width, s_height, 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &s_frame[i], NULL);
	for (i = 0; i < VB_COUNT && SUCCEEDED(hr); i++) {
		s_vbFenced[i] = false;
		hr = s_dev->CreateVertexBuffer(VB_VERTICES * sizeof(Rd3dVertex), D3DUSAGE_WRITEONLY, 0, D3DPOOL_DEFAULT, &s_vb[i], NULL);
	}
#else
	if (SUCCEEDED(hr))
		hr = s_dev->CreateDepthStencilSurface(s_width, s_height, D3DFMT_D24S8, D3DMULTISAMPLE_NONE, 0, FALSE, &s_depth, NULL);
	for (i = 0; i < 2 && SUCCEEDED(hr); i++) {
		hr = s_dev->CreateTexture(s_width, s_height, 1, D3DUSAGE_RENDERTARGET, D3DFMT_A8R8G8B8, D3DPOOL_DEFAULT, &s_frame[i], NULL);
		if (SUCCEEDED(hr))
			hr = s_frame[i]->GetSurfaceLevel(0, &s_frameSurface[i]);
	}
	if (SUCCEEDED(hr))
		hr = s_dev->CreateVertexBuffer(VB_VERTICES * sizeof(Rd3dVertex), D3DUSAGE_WRITEONLY | D3DUSAGE_DYNAMIC, 0, D3DPOOL_DEFAULT, &s_vb[0], NULL);
#endif
	if (FAILED(hr)) {
		log_hr(true, "D3D9: buffers", hr);
		return false;
	}
	const uint32_t white = 0xFFFFFFFF;
	s_white = rd3d_texture_create(1, 1, RD3D_FMT_ARGB8888, RD3D_USAGE_SCREEN, &white, 4);
	return s_white != NULL;
}

bool rd3d_main_poll(void) {
	if (!s_wanted)
		return false;
	s_wanted = false;
	s_dev = (LPDIRECT3DDEVICE9)retro_get_d3d_device();
	if (!s_dev) {
		retro_d3d_log(false, "D3D9: the frontend has no Direct3D device to share");
		return true;
	}
	s_view.x = 0;
	s_view.y = 0;
	s_view.width = s_width;
	s_view.height = s_height;
	s_vbIndex = 0;
	s_vbUsed = 0;
	s_batchCount = 0;
	s_front = 0;
	s_frontValid = false;
	s_partial = false;
	s_appliedValid = false;
	s_lightCount = 0;
	if (create_all())
		s_active = true;
	else
		release_all();
	return true;
}

bool rd3d_create(int width, int height, float scale) {
	rd3d_destroy();
	s_gameW = width;
	s_gameH = height;
	/* Multiple of 8, for Resolve */
	s_width = ((int)(width * scale) + 7) & ~7;
	s_height = ((int)(height * scale) + 7) & ~7;
	s_wanted = true;
	retro_run_main_poll();
	if (s_active) {
		char text[64];
		sprintf(text, "D3D9: ready, %dx%d", s_width, s_height);
		retro_d3d_log(false, text);
	}
	return s_active;
}

void rd3d_destroy(void) {
	s_wanted = false;
	if (s_active)
		release_all();
}

bool rd3d_active(void) {
	return s_active;
}

void rd3d_image_size(unsigned *width, unsigned *height) {
	*width = s_width;
	*height = s_height;
}

#else /* !USE_SALVIA_D3D9 */

/* Elsewhere there is no device */
bool rd3d_create(int, int, float) { return false; }
void rd3d_destroy(void) {}
bool rd3d_active(void) { return false; }
void rd3d_image_size(unsigned *width, unsigned *height) { *width = *height = 0; }
bool rd3d_main_poll(void) { return false; }
Rd3dTexture *rd3d_texture_create(int, int, Rd3dFormat, Rd3dUsage, const void *, int) { return NULL; }
Rd3dTexture *rd3d_texture_create_levels(int, int, int, const uint32_t *const *) { return NULL; }
void rd3d_texture_update(Rd3dTexture *, const void *, int) {}
void rd3d_texture_destroy(Rd3dTexture *) {}
void rd3d_clear(bool, bool, bool) {}
void rd3d_set_viewport(int, int, int, int) {}
void rd3d_set_matrices(const float *, const float *) {}
void rd3d_set_lights(const Rd3dLight *, int) {}
Rd3dVertex *rd3d_vertices(const Rd3dState &, int) { return NULL; }
void rd3d_flip(void) {}
void rd3d_suspend(void) {}
bool rd3d_frame_open(void) { return false; }
void rd3d_store(void) {}
Rd3dTexture *rd3d_stored_texture(void) { return NULL; }
bool rd3d_read(bool, uint32_t *, int, int) { return false; }
void *rd3d_front_texture(unsigned *, unsigned *) { return NULL; }
void rd3d_get_stats(Rd3dStats *stats) { stats->frames = stats->draws = stats->vertices = stats->suspends = 0; }

#endif
