/* ScummVM - Graphic Adventure Engine
 *
 * ScummVM is the legal property of its developers, whose names
 * are too numerous to list here. Please refer to the COPYRIGHT
 * file distributed with this source distribution.
 *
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

#ifndef STARK_GFX_D3D9_H
#define STARK_GFX_D3D9_H

#if defined(USE_SALVIA_D3D9)

#include "common/array.h"

#include "engines/stark/gfx/bitmap.h"
#include "engines/stark/gfx/driver.h"
#include "engines/stark/gfx/faderenderer.h"
#include "engines/stark/gfx/renderentry.h"
#include "engines/stark/gfx/surfacerenderer.h"
#include "engines/stark/gfx/texture.h"
#include "engines/stark/visual/actor.h"
#include "engines/stark/visual/prop.h"

#include "backends/platform/libretro/include/libretro-d3d9.h"

namespace Stark {
namespace Gfx {

/**
 * Drawing with the Direct3D 9 device of the Salvia frontend (Windows and
 * Xbox 360), at the resolution chosen in the options of the core.
 */
class D3D9Driver : public Driver {
public:
	D3D9Driver();
	~D3D9Driver();

	/** false if the frontend has no device: the caller has to use another driver */
	bool start(float scale);

	void init() override;

	void setScreenViewport(bool noScaling) override;
	void setViewport(const Common::Rect &rect) override;

	void clearScreen() override;
	void flipBuffer() override;

	Texture *createTexture() override;
	Bitmap *createBitmap(const Graphics::Surface *surface = nullptr, const byte *palette = nullptr) override;
	VisualActor *createActorRenderer() override;
	VisualProp *createPropRenderer() override;
	SurfaceRenderer *createSurfaceRenderer() override;
	FadeRenderer *createFadeRenderer() override;

	void set3DMode() override {}
	bool computeLightsEnabled() override { return false; }

	Common::Point convertSystemToCurrent(const Common::Point &point) const override;

	Graphics::Surface *getViewportScreenshot(uint w, uint h) const override;

	const Common::Rect &getViewport() const { return _viewport; }
	const Common::Rect &getUnscaledViewport() const { return _unscaledViewport; }

	/** Two triangles facing the screen. The coordinates go from 0 to 1 over the viewport */
	static void drawQuad(const Rd3dState &state, float x0, float y0, float x1, float y1, uint32 color, float fade);

protected:
	void getOutputSize(int32 &width, int32 &height) const override;

private:
	Common::Rect _viewport;
	Common::Rect _unscaledViewport;
	int32 _width, _height;
};

class D3D9Texture : public Texture {
public:
	D3D9Texture();
	~D3D9Texture();

	void bind() const override {}
	void setLevelCount(uint32 count) override;
	void addLevel(uint32 level, const Graphics::Surface *surface, const byte *palette = nullptr) override;

	/** Creates the texture the first time, once it has all its levels */
	Rd3dTexture *get() const;

private:
	struct Level {
		int width, height;
		uint32 *pixels;
	};

	void freeLevels() const;

	mutable Common::Array<Level> _levels;
	mutable Rd3dTexture *_texture;
};

class D3D9Bitmap : public Bitmap {
public:
	D3D9Bitmap();
	~D3D9Bitmap();

	void bind() const override {}
	void update(const Graphics::Surface *surface, const byte *palette = nullptr) override;
	void setSamplingFilter(SamplingFilter filter) override { _linear = (filter == kLinear); }
	Graphics::PixelFormat getBestPixelFormat() const override;

	Rd3dTexture *get() const { return _texture; }
	bool isLinear() const { return _linear; }

private:
	Rd3dTexture *_texture;
	uint32 _textureWidth, _textureHeight;
	bool _video;
	bool _linear;
};

class D3D9SurfaceRenderer : public SurfaceRenderer {
public:
	D3D9SurfaceRenderer(D3D9Driver *gfx) : _gfx(gfx) {}

	void render(const Bitmap *bitmap, const Common::Point &dest) override;
	void render(const Bitmap *bitmap, const Common::Point &dest, uint width, uint height) override;
	void fill(const Color &color, const Common::Point &dest, uint width, uint height) override;

private:
	void draw(const Rd3dState &state, const Common::Point &dest, uint width, uint height, uint32 color, float fade);

	D3D9Driver *_gfx;
};

class D3D9FadeRenderer : public FadeRenderer {
public:
	void render(float fadeLevel) override;
};

/** The lights of a location, ready to be applied to many vertices */
class D3D9Lights {
public:
	D3D9Lights(const LightEntryArray &lights);

	/** Eye space position and normal (which doesn't have to be normalized) */
	void apply(const float *pos, const float *normal, float *color) const;

private:
	enum { kMaxLights = 10 };

	struct Light {
		LightEntry::Type type;
		float pos[3];
		float dir[3]; // towards the light
		float color[3];
		float farDist, farSquared, falloff;
		float innerCos, cone;
	};

	float _ambient[3];
	Light _lights[kMaxLights];
	int _count;
};

class D3D9ActorRenderer : public VisualActor {
public:
	void render(const Math::Vector3d &position, float direction, const LightEntryArray &lights) override;

private:
	struct Vertex {
		float pos1[3], pos2[3], normal[3];
		float u, v;
		float weight; // of the first bone
		uint16 bone1, bone2;
	};
	struct FaceRange {
		uint32 first, count;
	};

	void prepareModel();
	bool getShadowDirection(const LightEntryArray &lights, const Math::Vector3d &position,
	                        const Math::Matrix4 &model, float *direction) const;

	Common::Array<Vertex> _vertices;
	Common::Array<FaceRange> _ranges; // of the vertices of each face
};

class D3D9PropRenderer : public VisualProp {
public:
	void render(const Math::Vector3d &position, float direction, const LightEntryArray &lights) override;
};

} // End of namespace Gfx
} // End of namespace Stark

#endif // USE_SALVIA_D3D9

#endif // STARK_GFX_D3D9_H
