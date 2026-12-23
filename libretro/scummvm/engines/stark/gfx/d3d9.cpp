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

#include "engines/stark/gfx/d3d9.h"

#if defined(USE_SALVIA_D3D9)

#include "engines/stark/formats/biffmesh.h"
#include "engines/stark/gfx/color.h"
#include "engines/stark/model/animhandler.h"
#include "engines/stark/model/model.h"
#include "engines/stark/scene.h"
#include "engines/stark/services/services.h"
#include "engines/stark/services/settings.h"

#include "common/system.h"

#include "graphics/surface.h"

namespace Stark {
namespace Gfx {

static const float kIdentity[16] = { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };

static Graphics::PixelFormat argbFormat() {
	return Graphics::PixelFormat(4, 8, 8, 8, 8, 16, 8, 0, 24);
}

static inline uint32 colorByte(float f) {
	return f <= 0.0f ? 0 : f >= 1.0f ? 255 : (uint32)(f * 255.0f + 0.5f);
}

static inline uint32 packColor(float r, float g, float b, float a = 1.0f) {
	return (colorByte(a) << 24) | (colorByte(r) << 16) | (colorByte(g) << 8) | colorByte(b);
}

// ---- Pixels

/** Rows of width pixels, together */
static void convertPixels(uint32 *dst, const Graphics::Surface *surface, const byte *palette) {
	const int w = surface->w, h = surface->h;

	if (surface->format == argbFormat()) {
		for (int y = 0; y < h; y++)
			memcpy(dst + y * w, surface->getBasePtr(0, y), w * 4);
	} else if (surface->format == Driver::getRGBAPixelFormat()) {
		for (int y = 0; y < h; y++) {
			const uint32 *src = (const uint32 *)surface->getBasePtr(0, y);
			for (int x = 0; x < w; x++) {
				const uint32 p = *src++;
#ifdef SCUMM_BIG_ENDIAN
				*dst++ = (p >> 8) | (p << 24);
#else
				*dst++ = (p & 0xFF00FF00) | ((p >> 16) & 0xFF) | ((p & 0xFF) << 16);
#endif
			}
		}
	} else if (surface->format.isCLUT8() && palette) {
		uint32 colors[256];
		// (it may have less: only the ones in use are read)
		bool ready[256];
		memset(ready, 0, sizeof(ready));
		for (int y = 0; y < h; y++) {
			const byte *src = (const byte *)surface->getBasePtr(0, y);
			for (int x = 0; x < w; x++) {
				const byte i = *src++;
				if (!ready[i]) {
					colors[i] = 0xFF000000 | (palette[i * 3] << 16) | (palette[i * 3 + 1] << 8) | palette[i * 3 + 2];
					ready[i] = true;
				}
				*dst++ = colors[i];
			}
		}
	} else {
		Graphics::Surface *converted = surface->convertTo(argbFormat(), palette);
		for (int y = 0; y < h; y++)
			memcpy(dst + y * w, converted->getBasePtr(0, y), w * 4);
		converted->free();
		delete converted;
	}
}

// ---- Driver

D3D9Driver::D3D9Driver() : _width(kOriginalWidth), _height(kOriginalHeight) {
}

D3D9Driver::~D3D9Driver() {
	rd3d_destroy();
}

bool D3D9Driver::start(float scale) {
	if (!rd3d_create(kOriginalWidth, kOriginalHeight, scale))
		return false;

	unsigned w, h;
	rd3d_image_size(&w, &h);
	_width = w;
	_height = h;
	return true;
}

void D3D9Driver::init() {
	computeScreenViewport();
	setScreenViewport(false);
	clearScreen();
}

void D3D9Driver::getOutputSize(int32 &width, int32 &height) const {
	width = _width;
	height = _height;
}

Common::Point D3D9Driver::convertSystemToCurrent(const Common::Point &point) const {
	return Common::Point(point.x * _width / g_system->getWidth(), point.y * _height / g_system->getHeight());
}

void D3D9Driver::setScreenViewport(bool noScaling) {
	if (noScaling) {
		_viewport = Common::Rect(_width, _height);
		_unscaledViewport = _viewport;
	} else {
		_viewport = _screenViewport;
		_unscaledViewport = Common::Rect(kOriginalWidth, kOriginalHeight);
	}
	rd3d_set_viewport(_viewport.left, _viewport.top, _viewport.width(), _viewport.height());
}

void D3D9Driver::setViewport(const Common::Rect &rect) {
	// Rounded on both sides: there can't be a gap between two windows
	_viewport.left = _screenViewport.left + _screenViewport.width() * rect.left / kOriginalWidth;
	_viewport.right = _screenViewport.left + _screenViewport.width() * rect.right / kOriginalWidth;
	_viewport.top = _screenViewport.top + _screenViewport.height() * rect.top / kOriginalHeight;
	_viewport.bottom = _screenViewport.top + _screenViewport.height() * rect.bottom / kOriginalHeight;
	_unscaledViewport = rect;
	rd3d_set_viewport(_viewport.left, _viewport.top, _viewport.width(), _viewport.height());
}

void D3D9Driver::clearScreen() {
	rd3d_clear(true, true, true);
}

void D3D9Driver::flipBuffer() {
	rd3d_flip();
	g_system->updateScreen();
}

Texture *D3D9Driver::createTexture() {
	return new D3D9Texture();
}

Bitmap *D3D9Driver::createBitmap(const Graphics::Surface *surface, const byte *palette) {
	D3D9Bitmap *bitmap = new D3D9Bitmap();
	if (surface)
		bitmap->update(surface, palette);
	return bitmap;
}

VisualActor *D3D9Driver::createActorRenderer() {
	return new D3D9ActorRenderer();
}

VisualProp *D3D9Driver::createPropRenderer() {
	return new D3D9PropRenderer();
}

SurfaceRenderer *D3D9Driver::createSurfaceRenderer() {
	return new D3D9SurfaceRenderer(this);
}

FadeRenderer *D3D9Driver::createFadeRenderer() {
	return new D3D9FadeRenderer();
}

Graphics::Surface *D3D9Driver::getViewportScreenshot(uint w, uint h) const {
	Graphics::Surface screen;
	screen.create(_width, _height, argbFormat());
	if (!rd3d_read(false, (uint32 *)screen.getPixels(), _width, _height))
		screen.fillRect(Common::Rect(_width, _height), 0xFF000000);

	const Graphics::Surface area = screen.getSubArea(_viewport);
	Graphics::Surface *scaled = area.scale(w, h, true);
	screen.free();
	return scaled;
}

void D3D9Driver::drawQuad(const Rd3dState &state, float x0, float y0, float x1, float y1, uint32 color, float fade) {
	static const float corners[6][2] = { { 0, 0 }, { 1, 0 }, { 0, 1 }, { 0, 1 }, { 1, 0 }, { 1, 1 } };

	rd3d_set_matrices(kIdentity, kIdentity);
	Rd3dVertex *v = rd3d_vertices(state, 6);
	if (!v)
		return;
	for (int i = 0; i < 6; i++, v++) {
		const float tu = corners[i][0], tv = corners[i][1];
		v->x = (x0 + (x1 - x0) * tu) * 2.0f - 1.0f;
		v->y = 1.0f - (y0 + (y1 - y0) * tv) * 2.0f;
		v->z = 0.0f;
		v->nx = fade;
		v->ny = 0.0f;
		v->nz = 0.0f;
		v->u = tu;
		v->v = tv;
		v->color = color;
	}
}

// ---- Textures

D3D9Texture::D3D9Texture() : _texture(nullptr) {
}

D3D9Texture::~D3D9Texture() {
	freeLevels();
	rd3d_texture_destroy(_texture);
}

void D3D9Texture::freeLevels() const {
	for (uint i = 0; i < _levels.size(); i++)
		delete[] _levels[i].pixels;
	_levels.clear();
}

void D3D9Texture::setLevelCount(uint32 count) {
	freeLevels();
	Level empty;
	empty.width = empty.height = 0;
	empty.pixels = nullptr;
	_levels.resize(count);
	for (uint i = 0; i < count; i++)
		_levels[i] = empty;
}

void D3D9Texture::addLevel(uint32 level, const Graphics::Surface *surface, const byte *palette) {
	if (level >= _levels.size())
		return;
	Level &l = _levels[level];
	delete[] l.pixels;
	l.width = surface->w;
	l.height = surface->h;
	l.pixels = new uint32[surface->w * surface->h];
	convertPixels(l.pixels, surface, palette);
}

Rd3dTexture *D3D9Texture::get() const {
	if (!_texture && !_levels.empty()) {
		Common::Array<const uint32_t *> data;
		for (uint i = 0; i < _levels.size(); i++) {
			const Level &l = _levels[i];
			if (!l.pixels || l.width != (_levels[0].width >> i) || l.height != (_levels[0].height >> i))
				break;
			data.push_back((const uint32_t *)l.pixels);
		}
		if (!data.empty())
			_texture = rd3d_texture_create_levels(_levels[0].width, _levels[0].height, data.size(), data.begin());
		freeLevels();
	}
	return _texture;
}

D3D9Bitmap::D3D9Bitmap() :
		_texture(nullptr),
		_textureWidth(0),
		_textureHeight(0),
		_video(false),
		_linear(false) {
}

D3D9Bitmap::~D3D9Bitmap() {
	rd3d_texture_destroy(_texture);
}

Graphics::PixelFormat D3D9Bitmap::getBestPixelFormat() const {
	return argbFormat();
}

void D3D9Bitmap::update(const Graphics::Surface *surface, const byte *palette) {
	_width = surface->w;
	_height = surface->h;
	if (!_width || !_height)
		return;

	uint32 *temp = nullptr;
	const void *pixels = surface->getPixels();
	int pitch = surface->pitch;
	if (surface->format != argbFormat()) {
		temp = new uint32[_width * _height];
		convertPixels(temp, surface, palette);
		pixels = temp;
		pitch = _width * 4;
	}

	const bool sameSize = _texture && _textureWidth == _width && _textureHeight == _height;
	if (sameSize && _video) {
		rd3d_texture_update(_texture, pixels, pitch);
	} else {
		// The ones that change once are likely to go on doing it
		_video = sameSize;
		rd3d_texture_destroy(_texture);
		_texture = rd3d_texture_create(_width, _height, RD3D_FMT_ARGB8888,
		                               _video ? RD3D_USAGE_VIDEO : RD3D_USAGE_SCREEN, pixels, pitch);
		_textureWidth = _width;
		_textureHeight = _height;
	}
	delete[] temp;
}

// ---- 2D

static void set2DState(Rd3dState &state) {
	memset(&state, 0, sizeof(state));
	// The images have their colours multiplied by the alpha: no fringes
	state.blend = RD3D_BLEND_PREMULTIPLIED;
	state.color_write = 1;
	state.alpha = 1.0f;
}

void D3D9SurfaceRenderer::render(const Bitmap *bitmap, const Common::Point &dest) {
	render(bitmap, dest, bitmap->width(), bitmap->height());
}

void D3D9SurfaceRenderer::render(const Bitmap *bitmap, const Common::Point &dest, uint width, uint height) {
	const D3D9Bitmap *image = (const D3D9Bitmap *)bitmap;
	if (!image->get())
		return;

	Rd3dState state;
	set2DState(state);
	state.texture = image->get();
	state.linear = image->isLinear();
	if (_fadeLevel != 0.0f)
		state.program = RD3D_PROGRAM_FADE;
	draw(state, dest, width, height, 0xFFFFFFFF, _fadeLevel);
}

void D3D9SurfaceRenderer::fill(const Color &color, const Common::Point &dest, uint width, uint height) {
	Rd3dState state;
	set2DState(state);
	const float a = color.a / 255.0f;
	const float fade = _fadeLevel * a;
	draw(state, dest, width, height, packColor(color.r / 255.0f + fade, color.g / 255.0f + fade, color.b / 255.0f + fade, a), 0.0f);
}

void D3D9SurfaceRenderer::draw(const Rd3dState &state, const Common::Point &dest, uint width, uint height, uint32 color, float fade) {
	const Common::Rect &viewport = _gfx->getViewport();
	const Common::Rect &original = _gfx->getUnscaledViewport();
	const Common::Rect &sizes = _noScalingOverride ? viewport : original;

	float x0 = dest.x / (float)original.width();
	float y0 = dest.y / (float)original.height();
	float x1 = x0 + width / (float)sizes.width();
	float y1 = y0 + height / (float)sizes.height();

	if (_snapToGrid) {
		// Text is drawn at the resolution of the screen
		const float w = viewport.width(), h = viewport.height();
		x0 = floorf(x0 * w + 0.5f) / w;
		y0 = floorf(y0 * h + 0.5f) / h;
		x1 = floorf(x1 * w + 0.5f) / w;
		y1 = floorf(y1 * h + 0.5f) / h;
	}

	if (x0 >= 1.0f || y0 >= 1.0f || x1 <= 0.0f || y1 <= 0.0f)
		return;
	D3D9Driver::drawQuad(state, x0, y0, x1, y1, color, fade);
}

void D3D9FadeRenderer::render(float fadeLevel) {
	Rd3dState state;
	set2DState(state);
	D3D9Driver::drawQuad(state, 0.0f, 0.0f, 1.0f, 1.0f, packColor(0.0f, 0.0f, 0.0f, 1.0f - fadeLevel), 0.0f);
}

// ---- Lights

D3D9Lights::D3D9Lights(const LightEntryArray &lights) : _count(0) {
	_ambient[0] = _ambient[1] = _ambient[2] = 0.0f;

	for (uint i = 0; i < lights.size(); i++) {
		const LightEntry *entry = lights[i];
		if (entry->type == LightEntry::kAmbient) {
			// It's always the first one
			if (i == 0) {
				for (int k = 0; k < 3; k++)
					_ambient[k] = entry->color.getValue(k);
			}
			continue;
		}
		if (_count >= kMaxLights || (entry->color.x() == 0.0f && entry->color.y() == 0.0f && entry->color.z() == 0.0f))
			continue;

		Light &l = _lights[_count++];
		l.type = entry->type;
		for (int k = 0; k < 3; k++) {
			l.pos[k] = entry->eyePosition.getValue(k);
			l.dir[k] = -entry->eyeDirection.getValue(k);
			l.color[k] = entry->color.getValue(k);
		}
		l.farDist = entry->falloffFar;
		l.farSquared = entry->falloffFar > 0.0f ? entry->falloffFar * entry->falloffFar : 0.0f;
		l.falloff = 1.0f / MAX(0.001f, entry->falloffFar - entry->falloffNear);
		l.innerCos = l.cone = 0.0f;
		if (entry->type == LightEntry::kSpot) {
			l.innerCos = entry->innerConeAngle.getCosine();
			l.cone = 1.0f / MAX(0.001f, entry->outerConeAngle.getCosine() - l.innerCos);
		}
	}
}

static inline float dot3(const float *a, const float *b) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void D3D9Lights::apply(const float *pos, const float *normal, float *color) const {
	float r = _ambient[0], g = _ambient[1], b = _ambient[2];

	const float length = dot3(normal, normal);
	const float invLength = length > 0.0f ? 1.0f / sqrtf(length) : 0.0f;

	for (int i = 0; i < _count; i++) {
		const Light &l = _lights[i];
		float amount;

		if (l.type == LightEntry::kDirectional) {
			amount = dot3(normal, l.dir);
			if (amount <= 0.0f)
				continue;
		} else {
			float d[3];
			d[0] = l.pos[0] - pos[0];
			d[1] = l.pos[1] - pos[1];
			d[2] = l.pos[2] - pos[2];
			amount = dot3(normal, d);
			if (amount <= 0.0f)
				continue;
			const float squared = dot3(d, d);
			if (squared >= l.farSquared)
				continue;
			const float dist = sqrtf(squared);
			const float invDist = 1.0f / dist;
			const float attn = (l.farDist - dist) * l.falloff;
			amount *= invDist;
			if (attn < 1.0f)
				amount *= attn;
			if (l.type == LightEntry::kSpot) {
				const float angle = dot3(d, l.dir) * invDist;
				const float cone = ((angle > 0.0f ? angle : 0.0f) - l.innerCos) * l.cone;
				if (cone <= 0.0f)
					continue;
				if (cone < 1.0f)
					amount *= cone;
			}
		}
		amount *= invLength;
		r += l.color[0] * amount;
		g += l.color[1] * amount;
		b += l.color[2] * amount;
	}

	color[0] = r < 0.0f ? 0.0f : r > 1.0f ? 1.0f : r;
	color[1] = g < 0.0f ? 0.0f : g > 1.0f ? 1.0f : g;
	color[2] = b < 0.0f ? 0.0f : b > 1.0f ? 1.0f : b;
}

// ---- 3D

/** The matrices of a model, which are also sent to the device */
struct ModelMatrices {
	float eye[3][4];

	ModelMatrices(const Math::Matrix4 &model) {
		const Math::Matrix4 modelView = StarkScene->getViewMatrix() * model;
		Math::Matrix4 projection = StarkScene->getProjectionMatrix();

		// No scaling: the normals only need the rotation. (The other drivers end
		// up with the transposed one, which is nearly the same because the
		// models are mirrored, unless the camera looks down)
		for (int i = 0; i < 3; i++) {
			for (int k = 0; k < 4; k++)
				eye[i][k] = modelView.getValue(i, k);
		}

		Math::Matrix4 columns = modelView;
		columns.transpose();
		projection.transpose();
		rd3d_set_matrices(columns.getData(), projection.getData());
	}

	void toEye(const float *p, float *out) const {
		for (int i = 0; i < 3; i++)
			out[i] = eye[i][0] * p[0] + eye[i][1] * p[1] + eye[i][2] * p[2] + eye[i][3];
	}
};

static void set3DState(Rd3dState &state, const Texture *texture) {
	memset(&state, 0, sizeof(state));
	state.texture = texture ? ((const D3D9Texture *)texture)->get() : nullptr;
	state.wrap = RD3D_WRAP_MIRROR;
	state.linear = 1;
	state.depth_test = 1;
	state.depth_write = 1;
	state.depth_func = RD3D_ZFUNC_LESS;
	state.color_write = 1;
	state.alpha = 1.0f;
}

/** After the animation and the lights */
struct ShadedVertex {
	float x, y, z;
	float u, v;
	uint32 color;
	float shadowX, shadowZ;
};

/** Reused by all the models: they are drawn one after the other */
static Common::Array<ShadedVertex> s_shaded;

static ShadedVertex *getShadedVertices(uint count) {
	if (s_shaded.size() < count)
		s_shaded.resize(count);
	return s_shaded.begin();
}

static void drawTriangles(const Rd3dState &state, const ShadedVertex *vertices, const uint32 *indices, uint count, bool shadow) {
	while (count > 0) {
		const uint n = MIN<uint>(count, RD3D_MAX_BATCH);
		Rd3dVertex *v = rd3d_vertices(state, n);
		if (!v)
			return;
		if (shadow) {
			for (uint i = 0; i < n; i++, v++) {
				const ShadedVertex &s = vertices[indices[i]];
				v->x = s.shadowX;
				v->y = 0.0f;
				v->z = s.shadowZ;
				v->nx = v->ny = v->nz = 0.0f;
				v->u = v->v = 0.0f;
				v->color = 0x80000000;
			}
		} else {
			for (uint i = 0; i < n; i++, v++) {
				const ShadedVertex &s = vertices[indices[i]];
				v->x = s.x;
				v->y = s.y;
				v->z = s.z;
				v->nx = v->ny = v->nz = 0.0f;
				v->u = s.u;
				v->v = s.v;
				v->color = s.color;
			}
		}
		indices += n;
		count -= n;
	}
}

void D3D9ActorRenderer::prepareModel() {
	const Common::Array<VertNode *> &nodes = _model->getVertices();
	_vertices.resize(nodes.size());
	for (uint i = 0; i < nodes.size(); i++) {
		const VertNode *node = nodes[i];
		Vertex &v = _vertices[i];
		for (int k = 0; k < 3; k++) {
			v.pos1[k] = node->_pos1.getValue(k);
			v.pos2[k] = node->_pos2.getValue(k);
			v.normal[k] = node->_normal.getValue(k);
		}
		v.u = -node->_texS;
		v.v = node->_texT;
		v.weight = node->_boneWeight;
		v.bone1 = node->_bone1;
		v.bone2 = node->_bone2;
	}

	const Common::Array<Face *> &faces = _model->getFaces();
	_ranges.resize(faces.size());
	for (uint i = 0; i < faces.size(); i++) {
		const Common::Array<uint32> &indices = faces[i]->vertexIndices;
		uint32 first = indices.empty() ? 0 : indices[0], last = first;
		for (uint k = 1; k < indices.size(); k++) {
			first = MIN(first, indices[k]);
			last = MAX(last, indices[k]);
		}
		_ranges[i].first = first;
		_ranges[i].count = indices.empty() ? 0 : last + 1 - first;
	}
}

/** Rotation and position of a bone, and its rotation in eye space for the normals */
struct BoneMatrix {
	float m[3][4];
	float n[3][3];
};

static Common::Array<BoneMatrix> s_bones;

void D3D9ActorRenderer::render(const Math::Vector3d &position, float direction, const LightEntryArray &lights) {
	if (_modelIsDirty) {
		prepareModel();
		_modelIsDirty = false;
	}

	_animHandler->animate(_time);
	_model->updateBoundingBox();

	const Common::Array<Face *> &faces = _model->getFaces();
	const Common::Array<Material *> &materials = _model->getMaterials();
	const Common::Array<BoneNode *> &bones = _model->getBones();
	if (_vertices.empty() || bones.empty())
		return;

	const Math::Matrix4 model = getModelMatrix(position, direction);
	const ModelMatrices matrices(model);
	const D3D9Lights shading(lights);

	float shadow[3];
	const bool drawShadow = _castsShadow && StarkScene->shouldRenderShadows() &&
	                        StarkSettings->getBoolSetting(Settings::kShadow) &&
	                        getShadowDirection(lights, position, model, shadow);
	const float shadowX = drawShadow ? -shadow[0] / shadow[1] : 0.0f;
	const float shadowZ = drawShadow ? -shadow[2] / shadow[1] : 0.0f;

	if (s_bones.size() < bones.size())
		s_bones.resize(bones.size());
	BoneMatrix *boneMatrices = s_bones.begin();
	for (uint i = 0; i < bones.size(); i++) {
		const Math::Matrix4 rotation = bones[i]->_animRot.toMatrix();
		BoneMatrix &b = boneMatrices[i];
		for (int r = 0; r < 3; r++) {
			for (int c = 0; c < 3; c++) {
				b.m[r][c] = rotation.getValue(r, c);
				b.n[r][c] = matrices.eye[r][0] * rotation.getValue(0, c) +
				            matrices.eye[r][1] * rotation.getValue(1, c) +
				            matrices.eye[r][2] * rotation.getValue(2, c);
			}
			b.m[r][3] = bones[i]->_animPos.getValue(r);
		}
	}

	ShadedVertex *shaded = getShadedVertices(_vertices.size());
	const Vertex *source = _vertices.begin();

	for (uint f = 0; f < faces.size(); f++) {
		const Material *material = materials[faces[f]->materialId];
		const Texture *texture = resolveTexture(material);
		const float tint[3] = { texture ? 1.0f : material->r, texture ? 1.0f : material->g, texture ? 1.0f : material->b };
		const Vertex *in = source + _ranges[f].first;
		ShadedVertex *out = shaded + _ranges[f].first;

		for (uint i = 0; i < _ranges[f].count; i++, in++, out++) {
			const BoneMatrix &b1 = boneMatrices[in->bone1];
			const BoneMatrix &b2 = boneMatrices[in->bone2];
			const float w1 = in->weight, w2 = 1.0f - in->weight;
			const float *p1 = in->pos1, *p2 = in->pos2, *n = in->normal;
			float pos[3], normal[3], eye[3], color[3];

			for (int r = 0; r < 3; r++) {
				const float *m1 = b1.m[r], *m2 = b2.m[r];
				const float *n1 = b1.n[r], *n2 = b2.n[r];
				pos[r] = (m1[0] * p1[0] + m1[1] * p1[1] + m1[2] * p1[2] + m1[3]) * w1 +
				         (m2[0] * p2[0] + m2[1] * p2[1] + m2[2] * p2[2] + m2[3]) * w2;
				normal[r] = (n1[0] * n[0] + n1[1] * n[1] + n1[2] * n[2]) * w1 +
				            (n2[0] * n[0] + n2[1] * n[1] + n2[2] * n[2]) * w2;
			}
			matrices.toEye(pos, eye);
			shading.apply(eye, normal, color);

			out->x = pos[0];
			out->y = pos[1];
			out->z = pos[2];
			out->u = in->u;
			out->v = in->v;
			out->color = packColor(color[0] * tint[0], color[1] * tint[1], color[2] * tint[2]);
			// On the floor, y = 0
			out->shadowX = pos[0] + shadowX * pos[1];
			out->shadowZ = pos[2] + shadowZ * pos[1];
		}

		Rd3dState state;
		set3DState(state, texture);
		drawTriangles(state, shaded, faces[f]->vertexIndices.begin(), faces[f]->vertexIndices.size(), false);
	}

	if (drawShadow) {
		Rd3dState state;
		set3DState(state, nullptr);
		state.blend = RD3D_BLEND_ALPHA;
		// So that it isn't darker where several triangles, or shadows, overlap
		state.stencil = RD3D_STENCIL_ONCE;
		for (uint f = 0; f < faces.size(); f++)
			drawTriangles(state, shaded, faces[f]->vertexIndices.begin(), faces[f]->vertexIndices.size(), true);
	}
}

/** How much a light counts for the direction of the shadow */
static bool addShadowLight(const LightEntry *light, const Math::Vector3d &position, Math::Vector3d &sum) {
	const float brightness = (light->color.x() + light->color.y() + light->color.z()) / 3.0f;
	if (brightness <= 0.0f || light->type == LightEntry::kAmbient)
		return false;

	Math::Vector3d direction;
	float weight = brightness;
	if (light->type == LightEntry::kDirectional) {
		direction = light->direction;
	} else {
		direction = position - light->position;
		const float distance = direction.getMagnitude();
		if (distance > light->falloffFar)
			return false;
		if (distance > light->falloffNear) {
			const float range = light->falloffFar - light->falloffNear;
			weight *= range > 1.0f ? 1.0f - (distance - light->falloffNear) / range : 0.0f;
		}
		if (light->type == LightEntry::kSpot) {
			const float inner = light->innerConeAngle.getCosine();
			const float angle = distance > 0.0f ? MAX(0.0f, Math::Vector3d::dotProduct(direction, light->direction) / distance) : 0.0f;
			weight *= CLIP((angle - inner) / MAX(0.001f, light->outerConeAngle.getCosine() - inner), 0.0f, 1.0f);
		}
		if (weight <= 0.0f)
			return false;
	}
	direction.normalize();
	sum += direction * weight;
	return true;
}

bool D3D9ActorRenderer::getShadowDirection(const LightEntryArray &lights, const Math::Vector3d &position,
                                           const Math::Matrix4 &model, float *direction) const {
	Math::Vector3d sum;
	bool any = false;
	for (uint i = 1; i < lights.size(); i++)
		any |= addShadowLight(lights[i], position, sum);

	// From above, not longer than the location allows
	float x = 0.0f, y = 0.0f;
	const float length = sqrtf(sum.x() * sum.x() + sum.y() * sum.y());
	if (any && length > 0.0f) {
		const float limit = MIN(length, StarkScene->getMaxShadowLength()) / length;
		x = sum.x() * limit;
		y = sum.y() * limit;
	}

	Math::Matrix4 inverse = model;
	inverse.inverse();
	const Math::Vector3d local = inverse.getRotation() * Math::Vector3d(x, y, -1.0f);
	for (int k = 0; k < 3; k++)
		direction[k] = local.getValue(k);
	return direction[1] != 0.0f;
}

void D3D9PropRenderer::render(const Math::Vector3d &position, float direction, const LightEntryArray &lights) {
	const Common::Array<Face> &faces = _model->getFaces();
	const Common::Array<Material> &materials = _model->getMaterials();
	const Common::Array<Formats::BiffMesh::Vertex> &vertices = _model->getVertices();
	if (vertices.empty())
		return;

	const ModelMatrices matrices(getModelMatrix(position, direction));
	const D3D9Lights shading(lights);

	// All of them once: the faces share the vertices, not the material
	ShadedVertex *shaded = getShadedVertices(vertices.size());
	Common::Array<float> colors;
	colors.resize(vertices.size() * 3);
	for (uint i = 0; i < vertices.size(); i++) {
		const Formats::BiffMesh::Vertex &in = vertices[i];
		ShadedVertex &out = shaded[i];
		const float pos[3] = { in.position.x(), in.position.y(), in.position.z() };
		float normal[3], eye[3];
		for (int r = 0; r < 3; r++)
			normal[r] = matrices.eye[r][0] * in.normal.x() + matrices.eye[r][1] * in.normal.y() + matrices.eye[r][2] * in.normal.z();
		matrices.toEye(pos, eye);
		shading.apply(eye, normal, &colors[i * 3]);
		out.x = pos[0];
		out.y = pos[1];
		out.z = pos[2];
	}

	for (uint f = 0; f < faces.size(); f++) {
		const Common::Array<uint32> &indices = faces[f].vertexIndices;
		const Material &material = materials[faces[f].materialId];
		const Texture *texture = _texture->getTexture(material.texture);

		for (uint i = 0; i < indices.size(); i++) {
			const uint32 index = indices[i];
			const float *color = &colors[index * 3];
			ShadedVertex &out = shaded[index];
			if (texture) {
				const Math::Vector3d &uv = vertices[index].texturePosition;
				out.u = material.doubleSided ? uv.x() : 1.0f - uv.x();
				out.v = 1.0f - uv.y();
				out.color = packColor(color[0], color[1], color[2]);
			} else {
				out.u = out.v = 0.0f;
				out.color = packColor(color[0] * material.r, color[1] * material.g, color[2] * material.b);
			}
		}

		Rd3dState state;
		set3DState(state, texture);
		drawTriangles(state, shaded, indices.begin(), indices.size(), false);
	}
}

} // End of namespace Gfx
} // End of namespace Stark

#endif // USE_SALVIA_D3D9
