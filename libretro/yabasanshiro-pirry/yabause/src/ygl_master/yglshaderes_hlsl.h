/*
 * yglshaderes_hlsl.h - [yabause] HLSL versions of the GLSL programs of
 * yglshaderes.c, for glsub on Direct3D 9 (glsub.h, glsub_d3d9.cpp).
 *
 * Same uniform names as the GLSL (the renderer finds them by name), vertex
 * attribute k = TEXCOORDk.  glsub_d3d9.cpp puts a prelude in front:
 *   vertex shaders: glsub_pos(p)  clip position of OpenGL -> Direct3D
 *                   (viewport, row order of the target, half pixel, depth)
 *   pixel shaders:  glsub_cpu(c)  texel of a texture written by the CPU
 *                   (bytes R, G, B, A) as RGBA
 *                   glsub_fetch_cpu(s, p, size)  texelFetch of such a texture
 *                   glsub_fragcoord(vpos)  gl_FragCoord.xy
 * No `discard` (the Xbox 360 shader compiler rejects it): one clip() at the
 * end.  int(a * 255.0) of the GLSL is floor(a * 255.0 + 0.5) here, since the
 * 8-bit alpha does not always come back as an exact float.
 */
#ifndef YGLSHADERES_HLSL_H
#define YGLSHADERES_HLSL_H

/* Yglprg_normal_v: PG_NORMAL and PG_LINECOLOR_INSERT */
#define YGLM_HLSL_NORMAL_V \
"row_major float4x4 u_mvpMatrix;\n" \
"struct VO { float4 pos : POSITION; float4 tc : TEXCOORD0; };\n" \
"VO main(float4 a_position : TEXCOORD0, float4 a_texcoord : TEXCOORD1)\n" \
"{\n" \
"  VO o;\n" \
"  o.pos = glsub_pos(mul(u_mvpMatrix, a_position));\n" \
"  o.tc = a_texcoord;\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_NORMAL_F \
"float4 u_color_offset;\n" \
"sampler2D s_texture;\n" \
"float4 main(float4 tc : TEXCOORD0) : COLOR0\n" \
"{\n" \
"  float4 txcol = glsub_fetch_cpu(s_texture, floor(tc.xy), float2(2048.0, 1024.0));\n" \
"  float4 o = saturate(txcol + u_color_offset);\n" \
"  clip(txcol.a > 0.0 ? 1.0 : -1.0);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_WINDOW_V \
"row_major float4x4 u_mvpMatrix;\n" \
"float4 main(float4 a_position : TEXCOORD0) : POSITION\n" \
"{\n" \
"  return glsub_pos(mul(u_mvpMatrix, a_position));\n" \
"}\n"

#define YGLM_HLSL_WINDOW_F \
"float4 main() : COLOR0\n" \
"{\n" \
"  return float4(1.0, 1.0, 1.0, 1.0);\n" \
"}\n"

#define YGLM_HLSL_VDP1_NORMAL_V \
"row_major float4x4 u_mvpMatrix;\n" \
"struct VO { float4 pos : POSITION; float4 tc : TEXCOORD0; };\n" \
"VO main(float4 a_position : TEXCOORD0, float4 a_texcoord : TEXCOORD1)\n" \
"{\n" \
"  VO o;\n" \
"  o.pos = glsub_pos(mul(u_mvpMatrix, a_position));\n" \
"  o.tc = a_texcoord;\n" \
"  o.tc.xy = o.tc.xy / float2(2048.0, 1024.0);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_VDP1_NORMAL_F \
"sampler2D s_texture;\n" \
"float4 main(float4 tc : TEXCOORD0) : COLOR0\n" \
"{\n" \
"  return glsub_cpu(tex2Dlod(s_texture, float4(tc.xy / tc.w, 0.0, 0.0)));\n" \
"}\n"

/* [yabause] VDP1 textures decoded on the GPU (point 2 of the plan): the sprite commands put their
   parameters in attribute 3 (a_v1p, see Vdp1GpuTex in vidogl.c) and texture coordinates in texels
   of the sprite; the pixel shader reads the character from VDP1 RAM (s_v1ram) and the colour from
   colour RAM (s_v1pal) like Vdp1ReadTexture. Quads without parameters (a_v1p.y == 0: polygons,
   lines, sprites still decoded on the CPU) sample the texture atlas as before.
   a_v1p: x character address, y width + 512 mode + 4096 SPD + 8192 ECD-off + 16384 MSB,
          z colour bank + 65536 (colour RAM offset / 256), w alpha + 256 alpha of colour calc
          by CRAM MSB + 65536 (SPCCCS == 3); texcoord r: the normal shadow code. */
#define YGLM_V1DEC_FUNCS \
"float v1byte(float a)\n" \
"{\n" \
"  float t, k; float4 b;\n" \
"  a = fmod(a, 524288.0);\n" \
"  t = floor(a / 4.0);\n" \
"  k = a - t * 4.0;\n" \
"  b = v1vb(t);\n" \
"  return k < 0.5 ? b.x : (k < 1.5 ? b.y : (k < 2.5 ? b.z : b.w));\n" \
"}\n" \
"float v1or4(float a, float d)\n" \
"{\n" \
"  float lo = fmod(a, 16.0);\n" \
"  float r = a - lo;\n" \
"  float b3 = max(floor(lo / 8.0), floor(d / 8.0));\n" \
"  float b2, b1;\n" \
"  lo = fmod(lo, 8.0); d = fmod(d, 8.0);\n" \
"  b2 = max(floor(lo / 4.0), floor(d / 4.0));\n" \
"  lo = fmod(lo, 4.0); d = fmod(d, 4.0);\n" \
"  b1 = max(floor(lo / 2.0), floor(d / 2.0));\n" \
"  lo = fmod(lo, 2.0); d = fmod(d, 2.0);\n" \
"  return r + b3 * 8.0 + b2 * 4.0 + b1 * 2.0 + max(lo, d);\n" \
"}\n" \
"float4 v1decode(float2 uv, float4 p, float shd)\n" \
"{\n" \
"  float w = fmod(p.y, 512.0);\n" \
"  float mode = floor(fmod(p.y, 4096.0) / 512.0);\n" \
"  float spd = fmod(floor(p.y / 4096.0), 2.0);\n" \
"  float endc = fmod(floor(p.y / 8192.0), 2.0);\n" \
"  float msb = floor(p.y / 16384.0);\n" \
"  float bank = fmod(p.z, 65536.0);\n" \
"  float coff = floor(p.z / 65536.0) * 256.0;\n" \
"  float alpha = fmod(p.w, 256.0);\n" \
"  float talpha = fmod(floor(p.w / 256.0), 256.0);\n" \
"  float sc3 = floor(p.w / 65536.0);\n" \
"  float pix = uv.y * w + uv.x;\n" \
"  float addr = p.x + (mode < 1.5 ? floor(pix / 2.0) : (mode < 4.5 ? pix : pix * 2.0));\n" \
"  float b = v1byte(addr);\n" \
"  float b2 = v1byte(addr + 1.0);\n" \
"  float d, dmax, tr, ci, sh;\n" \
"  float4 r, pc, rgb;\n" \
"  if (mode < 1.5) d = (fmod(pix, 2.0) < 0.5) ? floor(b / 16.0) : fmod(b, 16.0);\n" \
"  else if (mode < 4.5) d = fmod(b, mode < 2.5 ? 64.0 : (mode < 3.5 ? 128.0 : 256.0));\n" \
"  else d = b * 256.0 + b2;\n" \
"  dmax = mode < 1.5 ? 15.0 : (mode < 2.5 ? 63.0 : (mode < 3.5 ? 127.0 : (mode < 4.5 ? 255.0 : 32767.0)));\n" \
"  tr = 0.0;\n" \
"  if (d < 0.5 && (spd < 0.5 || mode > 1.5)) tr = 1.0;\n" \
"  if (mode > 4.5 && d < 32768.0 && spd < 0.5) tr = 1.0;\n" \
"  if (d == dmax && endc < 0.5) tr = 1.0;\n" \
"  ci = (mode < 0.5) ? v1or4(bank, d) : bank + d;\n" \
"  pc = v1pal(fmod(ci + coff, 2048.0));\n" \
"  rgb = float4(fmod(d, 32.0), fmod(floor(d / 32.0), 32.0), fmod(floor(d / 1024.0), 32.0), 0.0) * (8.0 / 255.0);\n" \
"  r = (mode > 4.5) ? rgb : pc;\n" \
"  r.a = ((sc3 > 0.5 && ((mode > 4.5) ? (d >= 32768.0) : (pc.a > 0.5))) ? talpha : alpha) / 255.0;\n" \
"  sh = (mode > 4.5) ? d : ci;\n" \
"  if (sh == shd) r = float4(0.0, 0.0, 0.0, (120.0 + fmod(alpha, 8.0)) / 255.0);\n" \
"  if (mode < 4.5 && ci < 0.5) r = float4(0.0, 0.0, 0.0, 0.0);\n" \
"  if (msb > 0.5) r = float4(0.0, 0.0, 0.0, alpha / 255.0);\n" \
"  if (mode > 0.5 && mode < 1.5) r = v1lut(p.z * 16.0 + d);\n" \
"  if (tr > 0.5) r = float4(0.0, 0.0, 0.0, 0.0);\n" \
"  return r;\n" \
"}\n"

#define YGLM_HLSL_V1_SPRITE \
"sampler2D s_v1ram;\n" \
"sampler2D s_v1pal;\n" \
"float4 v1vb(float t)\n" \
"{\n" \
"  float4 c = glsub_cpu(tex2Dlod(s_v1ram, float4((fmod(t, 512.0) + 0.5) / 512.0, (floor(t / 512.0) + 0.5) / 256.0, 0.0, 0.0)));\n" \
"  return floor(c * 255.0 + 0.5);\n" \
"}\n" \
"float4 v1pal(float i) { return glsub_fetch_cpu(s_v1pal, float2(i, 0.0), float2(2048.0, 64.0)); }\n" \
"float4 v1lut(float i) { return glsub_fetch_cpu(s_v1pal, float2(fmod(i, 2048.0), 1.0 + floor(i / 2048.0)), float2(2048.0, 64.0)); }\n" \
YGLM_V1DEC_FUNCS

#define YGLM_GLSL_V1_SPRITE \
"uniform sampler2D s_v1ram;\n" \
"uniform sampler2D s_v1pal;\n" \
"float4 v1vb(float t) { return floor(texelFetch(s_v1ram, ivec2(int(mod(t, 512.0)), int(floor(t / 512.0))), 0) * 255.0 + 0.5); }\n" \
"float4 v1pal(float i) { return texelFetch(s_v1pal, ivec2(int(i), 0), 0); }\n" \
"float4 v1lut(float i) { return texelFetch(s_v1pal, ivec2(int(mod(i, 2048.0)), 1 + int(floor(i / 2048.0))), 0); }\n" \
YGLM_V1DEC_FUNCS

/* texel of a sprite: decoded (a_v1p.y > 0) or from the atlas; both are computed and one is kept
   (straight-line code: the Xbox 360 microcode compiler failed on the branching version) */
#define YGLM_HLSL_V1_SAMPLE \
"  float2 sa = tc.xy / tc.w;\n" \
"  float2 suv = floor(sa * float2(2048.0, 1024.0));\n" \
"  float4 sdec, satl, sc;\n" \
"  suv.x = clamp(suv.x, 0.0, max(fmod(vp.y, 512.0) - 1.0, 0.0));\n" \
"  suv.y = max(suv.y, 0.0);\n" \
"  sdec = v1decode(suv, vp, tc.z);\n" \
"  satl = glsub_cpu(tex2Dlod(u_sprite, float4(sa, 0.0, 0.0)));\n" \
"  sc = (vp.y > 0.5) ? sdec : satl;\n"

#define YGLM_GLSL_V1_SAMPLE \
"  float2 sa = v_texcoord.xy / v_texcoord.w;\n" \
"  float2 suv = floor(sa * float2(2048.0, 1024.0));\n" \
"  float4 spriteColor;\n" \
"  suv.x = clamp(suv.x, 0.0, max(mod(v_v1p.y, 512.0) - 1.0, 0.0));\n" \
"  suv.y = max(suv.y, 0.0);\n" \
"  spriteColor = (v_v1p.y > 0.5) ? v1decode(suv, v_v1p, v_texcoord.z) : texture(u_sprite, sa);\n"

#define YGLM_GLSL_PRELUDE \
"#version 330 \n" \
"precision highp float;\n" \
"#define float2 vec2\n" \
"#define float4 vec4\n" \
"#define fmod mod\n"

#define YGLM_GLSL_VDP1_GOURAUD_V \
"#version 330 \n" \
"uniform mat4 u_mvpMatrix;\n" \
"layout (location = 0) in vec4 a_position;\n" \
"layout (location = 1) in vec4 a_texcoord;\n" \
"layout (location = 2) in vec4 a_grcolor;\n" \
"layout (location = 3) in vec4 a_v1p;\n" \
"out vec4 v_texcoord;\n" \
"out vec4 v_vtxcolor;\n" \
"out vec4 v_v1p;\n" \
"void main() {\n" \
"  v_vtxcolor = a_grcolor;\n" \
"  v_v1p = a_v1p;\n" \
"  v_texcoord = a_texcoord;\n" \
"  v_texcoord.s = v_texcoord.s / 2048.0;\n" \
"  v_texcoord.t = v_texcoord.t / 1024.0;\n" \
"  gl_Position = a_position * u_mvpMatrix;\n" \
"}\n"

#define YGLM_GLSL_VDP1_GOURAUD_F \
YGLM_GLSL_PRELUDE \
"uniform sampler2D u_sprite;\n" \
"in vec4 v_texcoord;\n" \
"in vec4 v_vtxcolor;\n" \
"in vec4 v_v1p;\n" \
"out vec4 fragColor;\n" \
YGLM_GLSL_V1_SPRITE \
"void main() {\n" \
YGLM_GLSL_V1_SAMPLE \
"  if (spriteColor.a == 0.0) discard;\n" \
"  fragColor = clamp(spriteColor + v_vtxcolor, vec4(0.0), vec4(1.0));\n" \
"  fragColor.a = spriteColor.a;\n" \
"}\n"

#define YGLM_GLSL_VDP1_GOURAUD_HF_F \
YGLM_GLSL_PRELUDE \
"uniform sampler2D u_sprite;\n" \
"uniform sampler2D u_fbo;\n" \
"uniform int u_fbowidth;\n" \
"uniform int u_fbohegiht;\n" \
"in vec4 v_texcoord;\n" \
"in vec4 v_vtxcolor;\n" \
"in vec4 v_v1p;\n" \
"out vec4 fragColor;\n" \
YGLM_GLSL_V1_SPRITE \
"void main() {\n" \
"  vec2 faddr = vec2(gl_FragCoord.x / float(u_fbowidth), gl_FragCoord.y / float(u_fbohegiht));\n" \
YGLM_GLSL_V1_SAMPLE \
"  if (spriteColor.a == 0.0) discard;\n" \
"  vec4 fboColor = texture(u_fbo, faddr);\n" \
"  spriteColor += vec4(v_vtxcolor.r, v_vtxcolor.g, v_vtxcolor.b, 0.0);\n" \
"  if (fboColor.a > 0.0 && spriteColor.a > 0.0) {\n" \
"    fragColor = spriteColor * 0.5 + fboColor * 0.5;\n" \
"    fragColor.a = fboColor.a;\n" \
"  } else {\n" \
"    fragColor = spriteColor;\n" \
"  }\n" \
"}\n"

/* gouraud shading, gouraud + half transparency and half transparency */
#define YGLM_HLSL_VDP1_GOURAUD_V \
"row_major float4x4 u_mvpMatrix;\n" \
"struct VO { float4 pos : POSITION; float4 tc : TEXCOORD0; float4 vc : TEXCOORD1; float4 vp : TEXCOORD2; };\n" \
"VO main(float4 a_position : TEXCOORD0, float4 a_texcoord : TEXCOORD1, float4 a_grcolor : TEXCOORD2, float4 a_v1p : TEXCOORD3)\n" \
"{\n" \
"  VO o;\n" \
"  o.vc = a_grcolor;\n" \
"  o.vp = a_v1p;\n" \
"  o.tc = a_texcoord;\n" \
"  o.tc.xy = o.tc.xy / float2(2048.0, 1024.0);\n" \
"  o.pos = glsub_pos(mul(u_mvpMatrix, a_position));\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_VDP1_GOURAUD_F \
"sampler2D u_sprite;\n" \
YGLM_HLSL_V1_SPRITE \
"float4 main(float4 tc : TEXCOORD0, float4 vc : TEXCOORD1, float4 vp : TEXCOORD2) : COLOR0\n" \
"{\n" \
YGLM_HLSL_V1_SAMPLE \
"  float4 o = saturate(sc + vc);\n" \
"  o.a = sc.a;\n" \
"  clip(sc.a > 0.0 ? 1.0 : -1.0);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_VDP1_GOURAUD_HF_F \
"sampler2D u_sprite;\n" \
"sampler2D u_fbo;\n" \
"float u_fbowidth;\n" \
"float u_fbohegiht;\n" \
YGLM_HLSL_V1_SPRITE \
"float4 main(float4 tc : TEXCOORD0, float4 vc : TEXCOORD1, float4 vp : TEXCOORD2, float2 vpos : VPOS) : COLOR0\n" \
"{\n" \
"  float2 faddr = glsub_fragcoord(vpos) / float2(u_fbowidth, u_fbohegiht);\n" \
YGLM_HLSL_V1_SAMPLE \
"  float keep = sc.a > 0.0 ? 1.0 : -1.0;\n" \
"  float4 fb = tex2Dlod(u_fbo, float4(faddr, 0.0, 0.0));\n" \
"  float4 o;\n" \
"  sc += float4(vc.rgb, 0.0);\n" \
"  if (fb.a > 0.0 && sc.a > 0.0)\n" \
"  {\n" \
"    o = sc * 0.5 + fb * 0.5;\n" \
"    o.a = fb.a;\n" \
"  }\n" \
"  else\n" \
"    o = sc;\n" \
"  clip(keep);\n" \
"  return o;\n" \
"}\n"

/* the same programs sampling only the atlas (the VDP1 textures decoded on the CPU): used if the
   ones above do not compile on a device (yglshaderes.c, yglm_v1gpu_ok) */
#define YGLM_HLSL_VDP1_GOURAUD_F_ATLAS \
"sampler2D u_sprite;\n" \
"float4 main(float4 tc : TEXCOORD0, float4 vc : TEXCOORD1) : COLOR0\n" \
"{\n" \
"  float4 sc = glsub_cpu(tex2Dlod(u_sprite, float4(tc.xy / tc.w, 0.0, 0.0)));\n" \
"  float4 o = saturate(sc + vc);\n" \
"  o.a = sc.a;\n" \
"  clip(sc.a > 0.0 ? 1.0 : -1.0);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_VDP1_GOURAUD_HF_F_ATLAS \
"sampler2D u_sprite;\n" \
"sampler2D u_fbo;\n" \
"float u_fbowidth;\n" \
"float u_fbohegiht;\n" \
"float4 main(float4 tc : TEXCOORD0, float4 vc : TEXCOORD1, float2 vpos : VPOS) : COLOR0\n" \
"{\n" \
"  float2 faddr = glsub_fragcoord(vpos) / float2(u_fbowidth, u_fbohegiht);\n" \
"  float4 sc = glsub_cpu(tex2Dlod(u_sprite, float4(tc.xy / tc.w, 0.0, 0.0)));\n" \
"  float keep = sc.a > 0.0 ? 1.0 : -1.0;\n" \
"  float4 fb = tex2Dlod(u_fbo, float4(faddr, 0.0, 0.0));\n" \
"  float4 o;\n" \
"  sc += float4(vc.rgb, 0.0);\n" \
"  if (fb.a > 0.0 && sc.a > 0.0)\n" \
"  {\n" \
"    o = sc * 0.5 + fb * 0.5;\n" \
"    o.a = fb.a;\n" \
"  }\n" \
"  else\n" \
"    o = sc;\n" \
"  clip(keep);\n" \
"  return o;\n" \
"}\n"

/* [yabause] shadow of the VDP1 (colour calculation 1, Mednafen vdp1_common.h): the sprite gives only its
   shape; under each of its pixels that is not transparent a drawn frame buffer pixel is halved (alpha, the
   priority, kept) and an empty one stays empty. The MSB of the pixel is not in this frame buffer: every
   drawn pixel is halved, the hardware halves only the RGB ones. Straight-line code with clip at the end,
   as in the programs above (the Xbox 360 microcode compiler failed on branching) */
#define YGLM_GLSL_VDP1_SHADOW_F \
YGLM_GLSL_PRELUDE \
"uniform sampler2D u_sprite;\n" \
"uniform sampler2D u_fbo;\n" \
"uniform int u_fbowidth;\n" \
"uniform int u_fbohegiht;\n" \
"in vec4 v_texcoord;\n" \
"in vec4 v_vtxcolor;\n" \
"in vec4 v_v1p;\n" \
"out vec4 fragColor;\n" \
YGLM_GLSL_V1_SPRITE \
"void main() {\n" \
"  vec2 faddr = vec2(gl_FragCoord.x / float(u_fbowidth), gl_FragCoord.y / float(u_fbohegiht));\n" \
YGLM_GLSL_V1_SAMPLE \
"  vec4 fboColor = texture(u_fbo, faddr);\n" \
"  if (spriteColor.a == 0.0 || fboColor.a == 0.0) discard;\n" \
"  fragColor = vec4(fboColor.rgb * 0.5, fboColor.a);\n" \
"}\n"

#define YGLM_HLSL_VDP1_SHADOW_F \
"sampler2D u_sprite;\n" \
"sampler2D u_fbo;\n" \
"float u_fbowidth;\n" \
"float u_fbohegiht;\n" \
YGLM_HLSL_V1_SPRITE \
"float4 main(float4 tc : TEXCOORD0, float4 vc : TEXCOORD1, float4 vp : TEXCOORD2, float2 vpos : VPOS) : COLOR0\n" \
"{\n" \
"  float2 faddr = glsub_fragcoord(vpos) / float2(u_fbowidth, u_fbohegiht);\n" \
YGLM_HLSL_V1_SAMPLE \
"  float4 fb = tex2Dlod(u_fbo, float4(faddr, 0.0, 0.0));\n" \
"  float keep = min(sc.a, fb.a) > 0.0 ? 1.0 : -1.0;\n" \
"  float4 o = float4(fb.rgb * 0.5, fb.a);\n" \
"  clip(keep);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_VDP1_SHADOW_F_ATLAS \
"sampler2D u_sprite;\n" \
"sampler2D u_fbo;\n" \
"float u_fbowidth;\n" \
"float u_fbohegiht;\n" \
"float4 main(float4 tc : TEXCOORD0, float4 vc : TEXCOORD1, float2 vpos : VPOS) : COLOR0\n" \
"{\n" \
"  float2 faddr = glsub_fragcoord(vpos) / float2(u_fbowidth, u_fbohegiht);\n" \
"  float4 sc = glsub_cpu(tex2Dlod(u_sprite, float4(tc.xy / tc.w, 0.0, 0.0)));\n" \
"  float4 fb = tex2Dlod(u_fbo, float4(faddr, 0.0, 0.0));\n" \
"  float keep = min(sc.a, fb.a) > 0.0 ? 1.0 : -1.0;\n" \
"  float4 o = float4(fb.rgb * 0.5, fb.a);\n" \
"  clip(keep);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_VDP1_HALFTRANS_F \
"sampler2D u_sprite;\n" \
"sampler2D u_fbo;\n" \
"float u_fbowidth;\n" \
"float u_fbohegiht;\n" \
"float4 main(float4 tc : TEXCOORD0, float2 vpos : VPOS) : COLOR0\n" \
"{\n" \
"  float2 faddr = glsub_fragcoord(vpos) / float2(u_fbowidth, u_fbohegiht);\n" \
"  float4 sc = glsub_cpu(tex2Dlod(u_sprite, float4(tc.xy / tc.w, 0.0, 0.0)));\n" \
"  float4 fb = tex2Dlod(u_fbo, float4(faddr, 0.0, 0.0));\n" \
"  float4 o;\n" \
"  if (fb.a > 0.0 && sc.a > 0.0)\n" \
"  {\n" \
"    o = sc * 0.5 + fb * 0.5;\n" \
"    o.a = fb.a;\n" \
"  }\n" \
"  else\n" \
"    o = sc;\n" \
"  clip(sc.a > 0.0 ? 1.0 : -1.0);\n" \
"  return o;\n" \
"}\n"

/* VDP1 framebuffer drawn over the VDP2 layers */
#define YGLM_HLSL_DRAWFB_V \
"row_major float4x4 u_mvpMatrix;\n" \
"struct VO { float4 pos : POSITION; float2 tc : TEXCOORD0; };\n" \
"VO main(float4 a_position : TEXCOORD0, float2 a_texcoord : TEXCOORD1)\n" \
"{\n" \
"  VO o;\n" \
"  o.tc = a_texcoord;\n" \
"  o.pos = glsub_pos(mul(u_mvpMatrix, a_position));\n" \
"  return o;\n" \
"}\n"

/* the priority (3 bits) and the alpha (5 bits) of the VDP1 framebuffer */
#define YGLM_HLSL_FB_DECODE \
"  float4 fb = tex2Dlod(s_vdp1FrameBuffer, float4(tc, 0.0, 0.0));\n" \
"  float additional = floor(fb.a * 255.0 + 0.5);\n" \
"  float hi = floor(additional / 8.0);\n" \
"  float alpha = hi * 8.0 / 255.0;\n" \
"  float depth = (additional - hi * 8.0) / 10.0 + 0.05;\n" \
"  float keep = (depth < u_from || depth > u_to || alpha <= 0.0) ? -1.0 : 1.0;\n"

/* [yabause] colour calculation with the ratio of the second image (CCRTMD), see YGLM_GLSL_FB_CCRTMD in yglshaderes.c */
#define YGLM_HLSL_FB_CCRTMD \
"  float pr = additional - hi * 8.0;\n" \
"  float second = dot(u_ccrt0, float4(pr == 0.0, pr == 1.0, pr == 2.0, pr == 3.0)) + dot(u_ccrt1, float4(pr == 4.0, pr == 5.0, pr == 6.0, pr == 7.0));\n" \
"  float iscc = (any(u_cchi0 == float4(hi, hi, hi, hi)) || any(u_cchi1 == float4(hi, hi, hi, hi))) ? 1.0 : 0.0;\n" \
"  o.c.a = (second >= 0.0 && iscc > 0.0) ? second : o.c.a;\n"

#define YGLM_HLSL_DRAWFB_F \
"sampler2D s_vdp1FrameBuffer;\n" \
"float u_from;\n" \
"float u_to;\n" \
"float4 u_coloroffset;\n" \
"float4 u_ccrt0;\n" \
"float4 u_ccrt1;\n" \
"float4 u_cchi0;\n" \
"float4 u_cchi1;\n" \
"struct PO { float4 c : COLOR0; float d : DEPTH; };\n" \
"PO main(float2 tc : TEXCOORD0)\n" \
"{\n" \
"  PO o;\n" \
YGLM_HLSL_FB_DECODE \
"  o.c = fb + u_coloroffset;\n" \
"  o.c.a = alpha + 7.0 / 255.0;\n" \
YGLM_HLSL_FB_CCRTMD \
"  o.d = (depth + 1.0) / 2.0;\n" \
"  clip(keep);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_DRAWFB_LINECOLOR_F \
"sampler2D s_vdp1FrameBuffer;\n" \
"float u_from;\n" \
"float u_to;\n" \
"float4 u_coloroffset;\n" \
"float u_emu_height;\n" \
"sampler2D s_line;\n" \
"float u_vheight;\n" \
"float4 u_cchi0;\n" \
"float4 u_cchi1;\n" \
"float u_lcalpha;\n" \
"struct PO { float4 c : COLOR0; float d : DEPTH; };\n" \
"PO main(float2 tc : TEXCOORD0, float2 vpos : VPOS)\n" \
"{\n" \
"  PO o;\n" \
YGLM_HLSL_FB_DECODE \
"  float lx = floor((u_vheight - glsub_fragcoord(vpos).y) * u_emu_height);\n" \
"  float4 lncol = glsub_fetch_cpu(s_line, float2(lx, 0.0), float2(512.0, 1.0));\n" \
"  float iscc = (any(u_cchi0 == float4(hi, hi, hi, hi)) || any(u_cchi1 == float4(hi, hi, hi, hi))) ? 1.0 : 0.0;\n" \
"  float a = (u_lcalpha >= 0.0) ? u_lcalpha : alpha + 7.0 / 255.0;\n" \
"  o.c = fb;\n" \
"  o.c.rgb = (iscc > 0.0) ? fb.rgb * a + lncol.rgb * (1.0 - a) : fb.rgb;\n" \
"  o.c = o.c + u_coloroffset;\n" \
"  o.c.a = 1.0;\n" \
"  o.d = (depth + 1.0) / 2.0;\n" \
"  clip(keep);\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_DRAWFB_ADDCOLOR_F \
"sampler2D s_vdp1FrameBuffer;\n" \
"float u_from;\n" \
"float u_to;\n" \
"float4 u_coloroffset;\n" \
"struct PO { float4 c : COLOR0; float d : DEPTH; };\n" \
"PO main(float2 tc : TEXCOORD0)\n" \
"{\n" \
"  PO o;\n" \
YGLM_HLSL_FB_DECODE \
"  o.c = fb + u_coloroffset;\n" \
"  o.c.a = (alpha >= 0.75) ? 0.0 : 1.0;\n" \
"  o.d = (depth + 1.0) / 2.0;\n" \
"  clip(keep);\n" \
"  return o;\n" \
"}\n"

/* line colour insertion (with Yglprg_normal_v) */
#define YGLM_HLSL_LINECOL_F \
"float4 u_color_offset;\n" \
"float u_emu_height;\n" \
"float u_vheight;\n" \
"float u_lcadd;\n" \
"sampler2D s_texture;\n" \
"sampler2D s_line;\n" \
"float4 main(float4 tc : TEXCOORD0, float2 vpos : VPOS) : COLOR0\n" \
"{\n" \
"  float lx = floor((u_vheight - glsub_fragcoord(vpos).y) * u_emu_height);\n" \
"  float4 txcol = glsub_fetch_cpu(s_texture, floor(tc.xy), float2(2048.0, 1024.0));\n" \
"  float4 lncol = glsub_fetch_cpu(s_line, float2(lx, 0.0), float2(512.0, 1.0));\n" \
"  float4 o = (u_lcadd > 0.5) ? txcol + lncol : float4(txcol.rgb * txcol.a + lncol.rgb * (1.0 - txcol.a), 1.0);\n" \
"  o = o + u_color_offset;\n" \
"  o.a = 1.0;\n" \
"  clip(txcol.a > 0.0 ? 1.0 : -1.0);\n" \
"  return o;\n" \
"}\n"

/* YglBlitFramebuffer */
#define YGLM_HLSL_BLIT_V \
"float u_w;\n" \
"float u_h;\n" \
"struct VO { float4 pos : POSITION; float2 uv : TEXCOORD0; };\n" \
"VO main(float2 a_Position : TEXCOORD0, float2 a_Uv : TEXCOORD1)\n" \
"{\n" \
"  VO o;\n" \
"  o.pos = glsub_pos(float4(a_Position.x * u_w - 1.0, a_Position.y * u_h - 1.0, 0.0, 1.0));\n" \
"  o.uv = a_Uv;\n" \
"  return o;\n" \
"}\n"

#define YGLM_HLSL_BLIT_F \
"sampler2D u_Src;\n" \
"float4 main(float2 uv : TEXCOORD0) : COLOR0\n" \
"{\n" \
"  return tex2D(u_Src, uv);\n" \
"}\n"

/* YglBlitRects: the source is a texture written by the CPU (bytes R, G, B, A), read through glsub_cpu */
#define YGLM_HLSL_BLITCPU_F \
"sampler2D u_Src;\n" \
"float4 main(float2 uv : TEXCOORD0) : COLOR0\n" \
"{\n" \
"  return glsub_cpu(tex2D(u_Src, uv));\n" \
"}\n"


/* ---------------------------------------------------------------------------------------------
 * [yabause] NBG layer in cell mode decoded on the GPU (PG_VDP2_NBGCELL, vertex shader
 * Yglprg_normal_v). One quad per layer; the texture coordinates are the Saturn screen dot.
 * Same steps as Vdp2DrawMapTest + Vdp2PatternAddrPos + Vdp2DrawCell (vidogl.c), with float
 * arithmetic only (no integers in SM3): every value is an integer below 2^20, exact in float.
 * The body is shared by the GLSL (YGL_REAL_GL) and the HLSL version; each language defines
 *   vb(t)      the 4 bytes of the texel t of the VRAM texture, 0..255, in memory order
 *   palAt(i)   the colour of the entry i of the colour RAM (rgb 0..1)
 *   bits(v, s, n), byteAt(a), wordAt(a) are below.
 * Parameters (set by vidogl.c YglNbgGpu):
 *   u_p0 = scroll x, scroll y, coordinate increment x, y
 *   u_p1 = plane width, plane height (pages), patterns per page row (64/32), pattern size (1/2)
 *   u_p2 = byte addresses of the planes A, B, C, D
 *   u_p3 = pattern name words (1/2), colour number (0..4), transparency, alpha (0..1)
 *   u_p4 = 1-word pattern names: character field size (1024/4096), its multiplier (1/4),
 *          constant character bits from the supplement, flip bits present (1/0)
 *   u_p5 = palette bits of the supplement (16 colours), colour RAM offset, character modulus
 * --------------------------------------------------------------------------------------------- */
#define YGLM_NBGCELL_FUNCS \
"float bits(float v, float s, float n) { return fmod(floor(v / exp2(s)), exp2(n)); }\n" \
"float byteAt(float a)\n" \
"{\n" \
"  float t, k; float4 b;\n" \
"  a = fmod(a, 524288.0);\n" \
"  t = floor(a / 4.0);\n" \
"  k = a - t * 4.0;\n" \
"  b = vb(t);\n" \
"  return k < 0.5 ? b.x : (k < 1.5 ? b.y : (k < 2.5 ? b.z : b.w));\n" \
"}\n" \
"float wordAt(float a) { return byteAt(a) * 256.0 + byteAt(a + 1.0); }\n"

#define YGLM_CELL_DECL \
"  float mx, my, xp, yp, pgx, pgy, xg, yg, pd, ptx, pty, cx, cy, pidx, base, pn, t1, t2;\n" \
"  float chr, pal, flip, cell, dx, dy, cn, cb, ca, pix, keep, sf, scf, scm;\n" \
"  float4 col;\n"

#define YGLM_NBGCELL_BODY \
YGLM_CELL_DECL \
"  float2 scr = floor(tc.xy);\n" \
"  float X, Y;\n" \
"  if (u_p6.w > 0.5) {\n" \
"    float li = floor(scr.y / u_p6.z);\n" \
"    float la = u_p6.x + li * u_p6.y;\n" \
"    float lo = 0.0;\n" \
"    float hv = 0.0;\n" \
"    float vv = scr.y;\n" \
"    float zi = u_p0.z;\n" \
"    if (fmod(u_p6.w, 2.0) > 0.5) {\n" \
"      hv = fmod(wordAt(la), 2048.0);\n" \
"      if (hv >= 1024.0) hv -= 2048.0;\n" \
"      lo = 4.0;\n" \
"    }\n" \
"    if (fmod(floor(u_p6.w / 2.0), 2.0) > 0.5) {\n" \
"      vv = fmod(wordAt(la + lo), 2048.0);\n" \
"      if (vv >= 1024.0) vv -= 2048.0;\n" \
"      vv += scr.y - li * u_p6.z;\n" \
"      lo += 4.0;\n" \
"    }\n" \
"    if (u_p6.w > 3.5) {\n" \
"      zi = fmod(wordAt(la + lo), 8.0) * 256.0 + floor(wordAt(la + lo + 2.0) / 256.0);\n" \
"      if (zi < 0.5) zi = 256.0;\n" \
"      zi /= 256.0;\n" \
"    }\n" \
"    X = floor(u_p0.x + hv + scr.x * zi);\n" \
"    Y = floor(u_p0.y + vv);\n" \
"  } else {\n" \
"    X = floor(u_p0.x + scr.x * u_p0.z);\n" \
"    Y = floor(u_p0.y + scr.y * u_p0.w);\n" \
"  }\n" \
"  float plW = u_p1.x * 512.0;\n" \
"  float plH = u_p1.y * 512.0;\n" \
"  X = X - floor(X / (2.0 * plW)) * (2.0 * plW);\n" \
"  Y = Y - floor(Y / (2.0 * plH)) * (2.0 * plH);\n" \
"  mx = floor(X / plW);\n" \
"  my = floor(Y / plH);\n" \
"  xp = X - mx * plW;\n" \
"  yp = Y - my * plH;\n" \
"  pidx = my * 2.0 + mx;\n" \
"  base = pidx < 0.5 ? u_p2.x : (pidx < 1.5 ? u_p2.y : (pidx < 2.5 ? u_p2.z : u_p2.w));\n" \
YGLM_CELL_TAIL \
YGLM_CELL_PIX

#define YGLM_CELL_TAIL \
"  pgx = floor(xp / 512.0);\n" \
"  pgy = floor(yp / 512.0);\n" \
"  xg = xp - pgx * 512.0;\n" \
"  yg = yp - pgy * 512.0;\n" \
"  pd = 8.0 * u_p1.w;\n" \
"  ptx = floor(xg / pd);\n" \
"  pty = floor(yg / pd);\n" \
"  cx = xg - ptx * pd;\n" \
"  cy = yg - pty * pd;\n" \
"  pn = base + ((pgy * u_p1.x + pgx) * u_p1.z * u_p1.z + pty * u_p1.z + ptx) * u_p3.x * 2.0;\n" \
"  t1 = wordAt(pn);\n" \
"  t2 = wordAt(pn + 2.0);\n" \
"  if (u_p3.x < 1.5) {\n" \
"    pal = (u_p3.y < 0.5) ? bits(t1, 12.0, 4.0) + u_p5.x : bits(t1, 12.0, 3.0) * 16.0;\n" \
"    chr = fmod(t1, u_p4.x) * u_p4.y + u_p4.z;\n" \
"    flip = (u_p4.w > 0.5) ? bits(t1, 10.0, 2.0) : 0.0;\n" \
"  } else {\n" \
"    chr = fmod(t2, 32768.0);\n" \
"    flip = bits(t1, 14.0, 2.0);\n" \
"    pal = (u_p3.y < 0.5) ? fmod(t1, 128.0) : bits(t1, 4.0, 3.0) * 16.0;\n" \
"  }\n" \
"  chr = fmod(chr, u_p5.z);\n" \
"  if (fmod(flip, 2.0) > 0.5) cx = pd - 1.0 - cx;\n" \
"  if (flip > 1.5) cy = pd - 1.0 - cy;\n" \
"  cell = (u_p1.w > 1.5) ? floor(cy / 8.0) * 2.0 + floor(cx / 8.0) : 0.0;\n" \
"  dx = fmod(cx, 8.0);\n" \
"  dy = fmod(cy, 8.0);\n" \
"  cn = u_p3.y;\n" \
"  cb = cn < 0.5 ? 32.0 : (cn < 1.5 ? 64.0 : (cn < 3.5 ? 128.0 : 256.0));\n" \
"  ca = chr * 32.0 + cell * cb;\n" \
"  pix = dy * 8.0 + dx;\n"

#define YGLM_CELL_PIX \
"  keep = 1.0;\n" \
"  {\n" \
"    float ctl = u_p5.w;\n" \
"    float selp = fmod(ctl, 4.0);\n" \
"    sf = bits(ctl, 4.0, 1.0);\n" \
"    scf = bits(ctl, 5.0, 1.0);\n" \
"    if (u_p3.x > 1.5) { sf = bits(t1, 13.0, 1.0); scf = bits(t1, 12.0, 1.0); }\n" \
"    if (selp > 0.5 && abs(sf - (selp - 1.0)) > 0.5) keep = -1.0;\n" \
"  }\n" \
"  if (cn < 0.5) {\n" \
"    float b = byteAt(ca + floor(pix / 2.0));\n" \
"    float d = (fmod(pix, 2.0) < 0.5) ? floor(b / 16.0) : fmod(b, 16.0);\n" \
"    if (d < 0.5 && u_p3.z > 0.5) keep = -1.0;\n" \
"    col = palAt(u_p5.y + pal * 16.0 + d);\n" \
"  } else if (cn < 1.5) {\n" \
"    float d = byteAt(ca + pix);\n" \
"    if (d < 0.5 && u_p3.z > 0.5) keep = -1.0;\n" \
"    col = palAt(u_p5.y + pal * 16.0 + d);\n" \
"  } else if (cn < 2.5) {\n" \
"    float d = fmod(wordAt(ca + pix * 2.0), 2048.0);\n" \
"    if (d < 0.5 && u_p3.z > 0.5) keep = -1.0;\n" \
"    col = palAt(u_p5.y + d);\n" \
"  } else if (cn < 3.5) {\n" \
"    float w = wordAt(ca + pix * 2.0);\n" \
"    if (w < 32768.0 && u_p3.z > 0.5) keep = -1.0;\n" \
"    col = float4(fmod(w, 32.0), bits(w, 5.0, 5.0), bits(w, 10.0, 5.0), 0.0) * (8.0 / 255.0);\n" \
"  } else {\n" \
"    float4 l = vb(floor(fmod(ca + pix * 4.0, 524288.0) / 4.0));\n" \
"    if (l.x < 128.0 && u_p3.z > 0.5) keep = -1.0;\n" \
"    col = float4(l.w, l.z, l.y, 0.0) / 255.0;\n" \
"  }\n" \
"  scm = bits(u_p5.w, 2.0, 2.0);\n" \
"  col.a = (cn < 2.5 && ((scm > 0.5 && scm < 1.5 && scf < 0.5) || (scm > 2.5 && col.a < 0.5))) ? 1.0 : u_p3.w;\n" \
"  col = clamp(col + u_color_offset, 0.0, 1.0);\n"

#define YGLM_NBGCELL_UNIFORMS \
"uniform float4 u_color_offset;\n" \
"uniform float4 u_p0;\n" \
"uniform float4 u_p1;\n" \
"uniform float4 u_p2;\n" \
"uniform float4 u_p3;\n" \
"uniform float4 u_p4;\n" \
"uniform float4 u_p5;\n" \
"uniform float4 u_p6;\n"

/* HLSL */
#define YGLM_HLSL_NBGCELL_F \
YGLM_NBGCELL_UNIFORMS \
"sampler2D s_vram;\n" \
"sampler2D s_pal;\n" \
"float4 vb(float t)\n" \
"{\n" \
"  float4 c = glsub_cpu(tex2Dlod(s_vram, float4((fmod(t, 512.0) + 0.5) / 512.0, (floor(t / 512.0) + 0.5) / 256.0, 0.0, 0.0)));\n" \
"  return floor(c * 255.0 + 0.5);\n" \
"}\n" \
"float4 palAt(float i) { return glsub_fetch_cpu(s_pal, float2(fmod(i, 2048.0), 0.0), float2(2048.0, 1.0)); }\n" \
YGLM_NBGCELL_FUNCS \
"float4 main(float4 tc : TEXCOORD0) : COLOR0\n" \
"{\n" \
YGLM_NBGCELL_BODY \
"  clip(keep);\n" \
"  return col;\n" \
"}\n"

/* GLSL (YGL_REAL_GL, test harness) */
#define YGLM_GLSL_NBGCELL_F \
"#version 330 \n" \
"precision highp float;\n" \
"#define float2 vec2\n" \
"#define float4 vec4\n" \
"#define fmod mod\n" \
"in highp vec4 v_texcoord;\n" \
"out vec4 fragColor;\n" \
YGLM_NBGCELL_UNIFORMS \
"uniform sampler2D s_vram;\n" \
"uniform sampler2D s_pal;\n" \
"float4 vb(float t) { return floor(texelFetch(s_vram, ivec2(int(mod(t, 512.0)), int(floor(t / 512.0))), 0) * 255.0 + 0.5); }\n" \
"float4 palAt(float i) { return texelFetch(s_pal, ivec2(int(mod(i, 2048.0)), 0), 0); }\n" \
YGLM_NBGCELL_FUNCS \
"void main()\n" \
"{\n" \
"  float4 tc = v_texcoord;\n" \
YGLM_NBGCELL_BODY \
"  if (keep < 0.0) discard;\n" \
"  fragColor = col;\n" \
"}\n"
/* [yabause] Rotation screen (RBG) in cell mode decoded on the GPU: rotation parameter A or B
   (RPMD 0/1), optional coefficient table in VRAM, screen over modes. u_r0..u_r9 hold the
   parameter (see YglRbgGpu in vidogl.c); the pattern/character decode is YGLM_CELL_TAIL. */
#define YGLM_RBG_UNIFORMS \
"uniform float4 u_r0;\n" \
"uniform float4 u_r1;\n" \
"uniform float4 u_r2;\n" \
"uniform float4 u_r3;\n" \
"uniform float4 u_r4;\n" \
"uniform float4 u_r5;\n" \
"uniform float4 u_r6;\n" \
"uniform float4 u_r7;\n" \
"uniform float4 u_r8;\n" \
"uniform float4 u_r9;\n" \
"uniform float4 u_b0;\n" \
"uniform float4 u_b1;\n" \
"uniform float4 u_b2;\n" \
"uniform float4 u_b3;\n" \
"uniform float4 u_b4;\n" \
"uniform float4 u_b5;\n" \
"uniform float4 u_b6;\n" \
"uniform float4 u_b7;\n" \
"uniform float4 u_l0;\n" \
"uniform float4 u_l1;\n" \
"uniform float4 u_l2;\n"

/* [yabause] u_b0..u_b7: parameter B for RPMD 2 (u_l0.x), where the coefficient of A has the MSB:
   b0/b1 as r0/r1, b2 = kx ky screenover, b3 = MaxH MaxV plane size, b4..b7 the plane addresses.
   u_l0.y: line color screen pass (the colour of the line color table instead of the dot):
   u_l0.z table address, u_l0.w one entry per line; u_l1.x its alpha (CCRLB).
   RPMD 3: u_l2.x on, u_l2.y window area outside, window from u_l1.z to u_l1.w (ri) and u_l2.z to
   u_l2.w (rj), ends included; outside the window area parameter B (YglRbgRpWindow). */
#define YGLM_RBG_FUNCS \
"float tz(float v) { return v < 0.0 ? -floor(-v) : floor(v); }\n" \
"float or7(float a, float b)\n" \
"{\n" \
"  float lo = fmod(a, 128.0);\n" \
"  float r = a - lo;\n" \
"  float e = 1.0;\n" \
"  float k;\n" \
"  for (k = 0.0; k < 7.0; k += 1.0) {\n" \
"    r += max(fmod(floor(lo / e), 2.0), fmod(floor(b / e), 2.0)) * e;\n" \
"    e *= 2.0;\n" \
"  }\n" \
"  return r;\n" \
"}\n"

#define YGLM_RBG_BODY \
YGLM_CELL_DECL \
"  float2 scr = floor(tc.xy);\n" \
"  float ri = floor(scr.x * u_r5.z);\n" \
"  float rj = floor(scr.y * u_r5.w);\n" \
"  float kx = u_r2.x;\n" \
"  float ky = u_r2.y;\n" \
"  float pre = 1.0;\n" \
"  float useb = 0.0;\n" \
"  float lad = -1.0;\n" \
"  float rh, rv, pnum, pc;\n" \
"  float4 pa, q0, q1, q4, q5, g0, g1, g2, g3;\n" \
"  if (u_l2.x > 0.5) {\n" \
"    float inw = (ri >= u_l1.z && ri <= u_l1.w && rj >= u_l2.z && rj <= u_l2.w) ? 1.0 : 0.0;\n" \
"    if (u_l2.y > 0.5) inw = 1.0 - inw;\n" \
"    if (inw < 0.5) useb = 1.0;\n" \
"  }\n" \
"  if (u_r3.y > 0.5 && useb < 0.5) {\n" \
"    float kidx = tz(tz(u_r2.z * rj) + u_r2.w * ri);\n" \
"    float kv;\n" \
"    float msb = 0.0;\n" \
"    if (u_r3.w < 3.0) {\n" \
"      float kd = wordAt(u_r3.x + kidx * 2.0);\n" \
"      if (kd >= 32768.0) msb = 1.0;\n" \
"      kv = fmod(kd, 32768.0);\n" \
"      if (kv >= 16384.0) kv -= 32768.0;\n" \
"      kv /= 1024.0;\n" \
"    } else {\n" \
"      float ka = u_r3.x + kidx * 4.0;\n" \
"      float kh = wordAt(ka);\n" \
"      if (kh >= 32768.0) msb = 1.0;\n" \
"      lad = bits(kh, 8.0, 7.0);\n" \
"      kv = fmod(kh, 256.0) * 65536.0 + wordAt(ka + 2.0);\n" \
"      if (kv >= 8388608.0) kv -= 16777216.0;\n" \
"      kv /= 65536.0;\n" \
"    }\n" \
"    if (msb > 0.5) {\n" \
"      if (u_l0.x > 0.5) useb = 1.0; else pre = -1.0;\n" \
"    } else if (u_r3.z < 0.5) { kx = kv; ky = kv; }\n" \
"    else if (u_r3.z < 1.5) kx = kv;\n" \
"    else if (u_r3.z < 2.5) ky = kv;\n" \
"  }\n" \
"  q0 = u_r0; q1 = u_r1; q4 = u_r4; q5 = u_r5;\n" \
"  g0 = u_r6; g1 = u_r7; g2 = u_r8; g3 = u_r9;\n" \
"  if (useb > 0.5) {\n" \
"    q0 = u_b0; q1 = u_b1; kx = u_b2.x; ky = u_b2.y; lad = -1.0;\n" \
"    q4 = float4(u_b2.z, u_b3.x, u_b3.y, u_r4.w);\n" \
"    q5 = float4(u_b3.z, u_b3.w, u_r5.z, u_r5.w);\n" \
"    g0 = u_b4; g1 = u_b5; g2 = u_b6; g3 = u_b7;\n" \
"  }\n" \
"  rh = tz(kx * (q0.x + q0.y * rj + q1.x * ri) + q1.z);\n" \
"  rv = tz(ky * (q0.z + q0.w * rj + q1.y * ri) + q1.w);\n" \
"  if (q4.w > 0.5) {\n" \
"    rh = rh - floor(rh / q4.y) * q4.y;\n" \
"    rv = rv - floor(rv / q4.z) * q4.z;\n" \
"    cn = u_p3.y;\n" \
"    t1 = 0.0;\n" \
"    pal = u_p0.y;\n" \
"    ca = u_p0.x;\n" \
"    pix = rv * q4.y + rh;\n" \
"  } else {\n" \
"  if (rh < 0.0 || rh >= q4.y || rv < 0.0 || rv >= q4.z) {\n" \
"    if (q4.x < 0.5) {\n" \
"      rh = rh - floor(rh / q4.y) * q4.y;\n" \
"      rv = rv - floor(rv / q4.z) * q4.z;\n" \
"    } else pre = -1.0;\n" \
"  }\n" \
"  pnum = floor(rh / q5.x) + floor(rv / q5.y) * 4.0;\n" \
"  xp = rh - floor(rh / q5.x) * q5.x;\n" \
"  yp = rv - floor(rv / q5.y) * q5.y;\n" \
"  pa = pnum < 3.5 ? g0 : (pnum < 7.5 ? g1 : (pnum < 11.5 ? g2 : g3));\n" \
"  pc = fmod(pnum, 4.0);\n" \
"  base = pc < 0.5 ? pa.x : (pc < 1.5 ? pa.y : (pc < 2.5 ? pa.z : pa.w));\n" \
YGLM_CELL_TAIL \
"  }\n" \
YGLM_CELL_PIX \
"  if (pre < 0.0) keep = -1.0;\n" \
"  if (cn > 2.5 && cn < 3.5) col.a = 1.0;\n" \
"  if (u_l0.y > 0.5) {\n" \
"    float lcr = fmod(wordAt(u_l0.z + (u_l0.w > 0.5 ? rj * 2.0 : 0.0)), 2048.0);\n" \
"    float4 lcol = float4(0.0, 0.0, 0.0, 0.0);\n" \
"    if (lad >= 0.0) lcol = palAt(or7(lcr, lad));\n" \
"    lcol.a = 0.0;\n" \
"    col = clamp(lcol + u_color_offset, 0.0, 1.0);\n" \
"    col.a = u_l1.x;\n" \
"  }\n"

#define YGLM_HLSL_RBGCELL_F \
YGLM_NBGCELL_UNIFORMS \
YGLM_RBG_UNIFORMS \
"sampler2D s_vram;\n" \
"sampler2D s_pal;\n" \
"float4 vb(float t)\n" \
"{\n" \
"  float4 c = glsub_cpu(tex2Dlod(s_vram, float4((fmod(t, 512.0) + 0.5) / 512.0, (floor(t / 512.0) + 0.5) / 256.0, 0.0, 0.0)));\n" \
"  return floor(c * 255.0 + 0.5);\n" \
"}\n" \
"float4 palAt(float i) { return glsub_fetch_cpu(s_pal, float2(fmod(i, 2048.0), 0.0), float2(2048.0, 1.0)); }\n" \
YGLM_NBGCELL_FUNCS \
YGLM_RBG_FUNCS \
"float4 main(float4 tc : TEXCOORD0) : COLOR0\n" \
"{\n" \
YGLM_RBG_BODY \
"  clip(keep);\n" \
"  return col;\n" \
"}\n"

#define YGLM_GLSL_RBGCELL_F \
"#version 330 \n" \
"precision highp float;\n" \
"#define float2 vec2\n" \
"#define float4 vec4\n" \
"#define fmod mod\n" \
"in highp vec4 v_texcoord;\n" \
"out vec4 fragColor;\n" \
YGLM_NBGCELL_UNIFORMS \
YGLM_RBG_UNIFORMS \
"uniform sampler2D s_vram;\n" \
"uniform sampler2D s_pal;\n" \
"float4 vb(float t) { return floor(texelFetch(s_vram, ivec2(int(mod(t, 512.0)), int(floor(t / 512.0))), 0) * 255.0 + 0.5); }\n" \
"float4 palAt(float i) { return texelFetch(s_pal, ivec2(int(mod(i, 2048.0)), 0), 0); }\n" \
YGLM_NBGCELL_FUNCS \
YGLM_RBG_FUNCS \
"void main()\n" \
"{\n" \
"  float4 tc = v_texcoord;\n" \
YGLM_RBG_BODY \
"  if (keep < 0.0) discard;\n" \
"  fragColor = col;\n" \
"}\n"

#endif /* YGLSHADERES_HLSL_H */
