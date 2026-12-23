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

#ifndef LIBRETRO_D3D9_H
#define LIBRETRO_D3D9_H

#include <stddef.h>
#include <stdint.h>

/*
 * Direct3D 9 drawing for the 3D engines, on the device of the Salvia frontend
 * (Windows and Xbox 360). It knows nothing about games: triangles, lines,
 * textures, lights and a few states. No ScummVM headers here nor in
 * libretro-d3d9.cpp, they clash with the ones of the SDK.
 *
 * The frontend and the core share the device, and on Xbox 360 also the EDRAM,
 * the only memory the GPU draws to. So the target surface is only ours while
 * a frame is open (from the first drawing call to rd3d_flip()): the image is
 * then copied to a texture, which is what the frontend shows. If the core has
 * to give the control back in the middle of a frame, rd3d_suspend() keeps
 * what was drawn and the next call paints it again.
 */

enum Rd3dFormat {
	RD3D_FMT_ARGB8888, /* uint32_t 0xAARRGGBB */
	RD3D_FMT_RGB565,   /* uint16_t */
	RD3D_FMT_L16       /* uint16_t */
};

enum Rd3dUsage {
	RD3D_USAGE_MODEL,  /* any addressing mode; slow to create */
	RD3D_USAGE_SCREEN, /* only to be drawn whole or in parts, no wrapping */
	RD3D_USAGE_VIDEO   /* the same, changed often */
};

struct Rd3dTexture;

struct Rd3dVertex {
	float x, y, z;
	float nx, ny, nz;
	float u, v;
	uint32_t color; /* 0xAARRGGBB */
};

enum { RD3D_TRIANGLES = 0, RD3D_LINES = 1 };
enum { RD3D_BLEND_OFF = 0, RD3D_BLEND_ALPHA = 1, RD3D_BLEND_ADD = 2,
       RD3D_BLEND_PREMULTIPLIED = 3 /* the colours already have the alpha in */ };
enum { RD3D_ZFUNC_LESS = 0, RD3D_ZFUNC_LEQUAL = 1, RD3D_ZFUNC_ALWAYS = 2 };
enum { RD3D_ALPHA_OFF = 0, RD3D_ALPHA_GREATER = 1, RD3D_ALPHA_GEQUAL = 2 };
enum { RD3D_STENCIL_OFF = 0, RD3D_STENCIL_MARK = 1, RD3D_STENCIL_MARKED = 2,
       RD3D_STENCIL_ONCE = 3 /* each pixel is drawn once at most (since the last clear) */ };
enum { RD3D_WRAP_OFF = 0, RD3D_WRAP_REPEAT = 1, RD3D_WRAP_MIRROR = 2 };
enum { RD3D_PROGRAM_COLOR = 0, RD3D_PROGRAM_DEPTH = 1, RD3D_PROGRAM_GREY = 2, RD3D_PROGRAM_BOUNDED = 3,
       RD3D_PROGRAM_FADE = 4 };

/* Compared with memcmp(): clear it before filling it */
struct Rd3dState {
	Rd3dTexture *texture; /* NULL: plain colour */
	uint8_t primitive;
	uint8_t program;      /* DEPTH: the texture (L16) goes to the depth buffer
	                       * BOUNDED: the texture is not read further than nx, ny
	                       * (lowest u, v) and nz, z (highest); z is taken as 0
	                       * FADE: nx is added to the colour, by the alpha; z is
	                       * taken as 0 */
	uint8_t blend;
	uint8_t depth_test;
	uint8_t depth_func;
	uint8_t depth_write;
	uint8_t color_write;
	uint8_t alpha_test;
	uint8_t alpha_ref;    /* 0..255 */
	uint8_t cull;         /* counterclockwise (as seen on the screen) faces */
	uint8_t stencil;
	uint8_t lighting;     /* the lights instead of the colour of the vertices */
	uint8_t linear;
	uint8_t wrap;
	uint8_t pad[2];
	float offset_slope;
	float offset_units;
	float alpha;          /* with lighting */
};

struct Rd3dLight {
	float pos[4];   /* eye space; w = 0: direction towards the light */
	float color[3];
	float spot_dir[3];
	float spot_cos;  /* < -1: not a spot */
	float spot_exp;
	float quadratic; /* attenuation = 1 / (1 + quadratic * distance ^ 2) */
};

#define RD3D_MAX_LIGHTS 8
#define RD3D_MAX_BATCH  6144 /* vertices of one rd3d_vertices() call */

/* Provided by the core: asks the frontend for its device, NULL if it has none,
 * and lets its thread run rd3d_main_poll(). */
void *retro_get_d3d_device(void);
void retro_d3d_log(bool error, const char *text);
void retro_run_main_poll(void);
/* NULL: the frontend goes back to the images of the software */
bool retro_show_d3d_texture(void *texture, unsigned width, unsigned height);

/* width x height: coordinates of the game; scale: size of the image */
bool rd3d_create(int width, int height, float scale);
void rd3d_destroy(void);
bool rd3d_active(void);
void rd3d_image_size(unsigned *width, unsigned *height);
/* Main thread: creates the resources (compiling shaders needs more stack than
 * the emulation thread has) */
bool rd3d_main_poll(void); /* false: nothing to do */

Rd3dTexture *rd3d_texture_create(int width, int height, Rd3dFormat format, Rd3dUsage usage, const void *data, int pitch);
/* For models, ARGB8888, with smaller versions of the image: each level has half
 * the size of the previous one, its rows are together. The ones too small to
 * matter are skipped. */
Rd3dTexture *rd3d_texture_create_levels(int width, int height, int levels, const uint32_t *const *data);
void rd3d_texture_update(Rd3dTexture *texture, const void *data, int pitch);
void rd3d_texture_destroy(Rd3dTexture *texture);

void rd3d_clear(bool color, bool depth, bool stencil);
/* Part of the image to draw to, in its pixels (y downwards). The clip space
 * covers it and nothing gets out of it. rd3d_clear() is always for the whole
 * image. */
void rd3d_set_viewport(int x, int y, int width, int height);
/* OpenGL conventions: column major, clip space z in [-w, w] */
void rd3d_set_matrices(const float modelview[16], const float projection[16]);
void rd3d_set_lights(const Rd3dLight *lights, int count);
/* Room for count vertices (whole primitives), to be written right away.
 * NULL if there is nothing to draw on. */
Rd3dVertex *rd3d_vertices(const Rd3dState &state, int count);

/* The frame is finished */
void rd3d_flip(void);
/* The frontend is about to run: leaves the device as it was */
void rd3d_suspend(void);
bool rd3d_frame_open(void);

/* Keeps a copy of what is drawn so far */
void rd3d_store(void);
Rd3dTexture *rd3d_stored_texture(void);
/* What is drawn so far, or the stored copy, in the coordinates of the game.
 * Slow. */
bool rd3d_read(bool stored, uint32_t *argb, int width, int height);

/* For the frontend: texture with the last finished frame, NULL if none */
void *rd3d_front_texture(unsigned *width, unsigned *height);

struct Rd3dStats {
	uint32_t frames, draws, vertices, suspends;
};
void rd3d_get_stats(Rd3dStats *stats); /* and starts again */

#endif
