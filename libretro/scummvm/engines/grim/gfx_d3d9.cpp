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

#include "common/system.h"
#include "common/config-manager.h"

#include "graphics/surface.h"
#include "graphics/cursorman.h"

#include "math/vector3d.h"
#include "math/quat.h"
#include "math/glmath.h"

#include "engines/grim/actor.h"
#include "engines/grim/colormap.h"
#include "engines/grim/font.h"
#include "engines/grim/material.h"
#include "engines/grim/gfx_d3d9.h"
#include "engines/grim/grim.h"
#include "engines/grim/bitmap.h"
#include "engines/grim/primitives.h"
#include "engines/grim/model.h"
#include "engines/grim/sprite.h"
#include "engines/grim/set.h"
#include "engines/grim/emi/modelemi.h"

namespace Grim {

struct GfxD3D9::Image {
	Rd3dTexture *texture;
	int width, height;
	int x, y; // of the lines of text
	bool holes; // the transparent pixels are completely so
};

struct GfxD3D9::BitmapImages {
	int count;
	Image **images;
};

static const uint32 kWhite = 0xFFFFFFFF;

static uint32 packColor(byte r, byte g, byte b, byte a = 255) {
	return ((uint32)a << 24) | ((uint32)r << 16) | ((uint32)g << 8) | b;
}

static Graphics::PixelFormat argbFormat() {
	return Graphics::PixelFormat(4, 8, 8, 8, 8, 16, 8, 0, 24);
}

static Graphics::PixelFormat rgb565Format() {
	return Graphics::PixelFormat(2, 5, 6, 5, 0, 11, 5, 0, 0);
}

static void setVertex(Rd3dVertex *v, float x, float y, float z, float tu, float tv, uint32 color) {
	v->x = x;
	v->y = y;
	v->z = z;
	v->nx = 0.0f;
	v->ny = 0.0f;
	v->nz = 1.0f;
	v->u = tu;
	v->v = tv;
	v->color = color;
}

// ---- Matrices: column major, like OpenGL's

GfxD3D9::MatrixStack::MatrixStack() : top(0), lost(0) {
	identity();
}

void GfxD3D9::MatrixStack::identity() {
	memset(m[top], 0, sizeof(m[top]));
	m[top][0] = m[top][5] = m[top][10] = m[top][15] = 1.0f;
}

void GfxD3D9::MatrixStack::load(const float *a) {
	memcpy(m[top], a, sizeof(m[top]));
}

void GfxD3D9::MatrixStack::multiply(const float *a) {
	float r[16];
	const float *t = m[top];
	for (int c = 0; c < 16; c += 4) {
		for (int i = 0; i < 4; i++)
			r[c + i] = t[i] * a[c] + t[4 + i] * a[c + 1] + t[8 + i] * a[c + 2] + t[12 + i] * a[c + 3];
	}
	memcpy(m[top], r, sizeof(r));
}

void GfxD3D9::MatrixStack::push() {
	if (top + 1 >= kMaxMatrices) {
		// OpenGL ignores it too
		if (lost++ == 0)
			warning("GfxD3D9: matrix stack overflow");
		return;
	}
	memcpy(m[top + 1], m[top], sizeof(m[top]));
	top++;
}

void GfxD3D9::MatrixStack::pop() {
	if (lost > 0)
		lost--;
	else if (top > 0)
		top--;
}

void GfxD3D9::MatrixStack::translate(float x, float y, float z) {
	float *t = m[top];
	for (int i = 0; i < 4; i++)
		t[12 + i] += t[i] * x + t[4 + i] * y + t[8 + i] * z;
}

void GfxD3D9::MatrixStack::scale(float x, float y, float z) {
	float *t = m[top];
	for (int i = 0; i < 4; i++) {
		t[i] *= x;
		t[4 + i] *= y;
		t[8 + i] *= z;
	}
}

void GfxD3D9::MatrixStack::frustum(float left, float right, float bottom, float top_, float zNear, float zFar) {
	float f[16];
	memset(f, 0, sizeof(f));
	f[0] = 2.0f * zNear / (right - left);
	f[5] = 2.0f * zNear / (top_ - bottom);
	f[8] = (right + left) / (right - left);
	f[9] = (top_ + bottom) / (top_ - bottom);
	f[10] = -(zFar + zNear) / (zFar - zNear);
	f[11] = -1.0f;
	f[14] = -(2.0f * zFar * zNear) / (zFar - zNear);
	multiply(f);
}

// ----

GfxBase *CreateGfxD3D9(int screenW, int screenH, float scale) {
	if (!rd3d_create(screenW, screenH, scale))
		return nullptr;
	return new GfxD3D9();
}

GfxD3D9::GfxD3D9() :
		_filterImages(false), _lighting(false), _texture2D(false), _blend(false), _additive(false),
		_depthTest(false), _depthMask(true), _alphaTest(false), _alphaGEqual(false),
		_cull(false), _polygonOffset(false), _colorMask(true), _alphaRef(0),
		_stencil(RD3D_STENCIL_OFF), _color(kWhite), _boundTexture(nullptr), _boundClamp(false),
		_texScaleU(1.0f), _texScaleV(1.0f), _lightsChanged(true),
		_alpha(1.f), _currentActor(nullptr), _emergFont(nullptr),
		_movieTexture(nullptr), _movieWidth(0), _movieHeight(0) {
	type = Graphics::RendererType::kRendererTypeTinyGL;
	// LEQUAL in EMI: some models draw the same triangles more than once,
	// first with the colors and then with the textures.
	_depthFunc = (g_grim->getGameType() == GType_MONKEY4) ? RD3D_ZFUNC_LEQUAL : RD3D_ZFUNC_LESS;
	memset(_lights, 0, sizeof(_lights));
	_emiColorsModel[0] = _emiColorsModel[1] = nullptr;
}

GfxD3D9::~GfxD3D9() {
	releaseMovieFrame();
	for (unsigned int i = 0; i < _numSpecialtyTextures; i++) {
		destroyTexture(&_specialtyTextures[i]);
	}
	rd3d_texture_destroy(_emergFont);
	rd3d_destroy();
}

void GfxD3D9::setupScreen(int screenW, int screenH) {
	_screenWidth = screenW;
	_screenHeight = screenH;
	_scaleW = _screenWidth / (float)_gameWidth;
	_scaleH = _screenHeight / (float)_gameHeight;

	CursorMan.showMouse(false);
	_currentShadowArray = nullptr;

	// With a whole number of pixels per pixel there's nothing to smooth
	unsigned width = 0, height = 0;
	rd3d_image_size(&width, &height);
	_filterImages = (width % screenW) != 0 || (height % screenH) != 0;
}

const char *GfxD3D9::getVideoDeviceName() {
	return "Direct3D 9 (Salvia)";
}

void GfxD3D9::setupCameraFrustum(float fov, float nclip, float fclip) {
	_projection.identity();
	const float right = nclip * tan(fov / 2 * ((float)M_PI / 180));
	_projection.frustum(-right, right, -right * 0.75f, right * 0.75f, nclip, fclip);
	_modelview.identity();
}

void GfxD3D9::positionCamera(const Math::Vector3d &pos, const Math::Vector3d &interest, float roll) {
	Math::Vector3d up_vec(0, 0, 1);

	rotateViewpoint(Math::Angle(roll), Math::Vector3d(0, 0, -1));

	if (pos.x() == interest.x() && pos.y() == interest.y())
		up_vec = Math::Vector3d(0, 1, 0);

	Math::Matrix4 lookMatrix = Math::makeLookAtMatrix(pos, interest, up_vec);
	_modelview.multiply(lookMatrix.getData());
	_modelview.translate(-pos.x(), -pos.y(), -pos.z());
}

void GfxD3D9::positionCamera(const Math::Vector3d &pos, const Math::Matrix4 &rot) {
	_modelview.scale(1.0f, 1.0f, -1.0f);
	_currentPos = pos;
	_currentRot = rot;
}

Math::Matrix4 GfxD3D9::getModelView() {
	Math::Matrix4 modelView;

	if (g_grim->getGameType() == GType_MONKEY4) {
		_modelview.push();
		_modelview.multiply(_currentRot.getData());
		_modelview.translate(-_currentPos.x(), -_currentPos.y(), -_currentPos.z());
		memcpy(modelView.getData(), _modelview.get(), 16 * sizeof(float));
		_modelview.pop();
	} else {
		memcpy(modelView.getData(), _modelview.get(), 16 * sizeof(float));
	}

	modelView.transpose();
	return modelView;
}

Math::Matrix4 GfxD3D9::getProjection() {
	Math::Matrix4 projection;
	memcpy(projection.getData(), _projection.get(), 16 * sizeof(float));
	projection.transpose();
	return projection;
}

void GfxD3D9::clearScreen() {
	rd3d_clear(true, true, false);
}

void GfxD3D9::clearDepthBuffer() {
	rd3d_clear(false, true, false);
}

void GfxD3D9::flipBuffer(bool opportunistic) {
	if (!opportunistic)
		rd3d_flip();
	g_system->updateScreen();
}

bool GfxD3D9::isHardwareAccelerated() {
	return true;
}

bool GfxD3D9::supportsShaders() {
	return false;
}

// ---- Drawing

void GfxD3D9::initState(Rd3dState &st) const {
	memset(&st, 0, sizeof(st));
	st.texture = _texture2D ? _boundTexture : nullptr;
	st.primitive = RD3D_TRIANGLES;
	st.program = RD3D_PROGRAM_COLOR;
	st.blend = !_blend ? RD3D_BLEND_OFF : _additive ? RD3D_BLEND_ADD : RD3D_BLEND_ALPHA;
	st.depth_test = _depthTest;
	st.depth_func = _depthFunc;
	st.depth_write = _depthMask;
	st.color_write = _colorMask;
	st.alpha_test = !_alphaTest ? RD3D_ALPHA_OFF : _alphaGEqual ? RD3D_ALPHA_GEQUAL : RD3D_ALPHA_GREATER;
	st.alpha_ref = _alphaTest ? _alphaRef : 0;
	st.cull = _cull;
	st.stencil = _stencil;
	st.lighting = _lighting;
	st.linear = 1;
	st.wrap = !_boundClamp;
	if (_polygonOffset && g_grim->getGameType() == GType_GRIM) {
		st.offset_slope = -6.0f;
		st.offset_units = -6.0f;
	}
	st.alpha = 1.0f;
}

void GfxD3D9::init2DState(Rd3dState &st) const {
	memset(&st, 0, sizeof(st));
	st.primitive = RD3D_TRIANGLES;
	st.program = RD3D_PROGRAM_COLOR;
	st.color_write = 1;
	st.linear = _filterImages;
	st.alpha = 1.0f;
}

void GfxD3D9::setGameMatrices() {
	rd3d_set_matrices(_modelview.get(), _projection.get());
}

void GfxD3D9::set2DMatrices() {
	// 0, 0 to 640, 480, y going down
	static const float identity[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 };
	float ortho[16];
	memcpy(ortho, identity, sizeof(ortho));
	ortho[0] = 2.0f / _screenWidth;
	ortho[5] = -2.0f / _screenHeight;
	ortho[12] = -1.0f;
	ortho[13] = 1.0f;
	rd3d_set_matrices(identity, ortho);
}

static void putQuad(Rd3dVertex *v, float x1, float y1, float x2, float y2,
                    float u1, float v1, float u2, float v2, uint32 color) {
	setVertex(v + 0, x1, y1, 0.0f, u1, v1, color);
	setVertex(v + 1, x2, y1, 0.0f, u2, v1, color);
	setVertex(v + 2, x2, y2, 0.0f, u2, v2, color);
	setVertex(v + 3, x1, y1, 0.0f, u1, v1, color);
	setVertex(v + 4, x2, y2, 0.0f, u2, v2, color);
	setVertex(v + 5, x1, y2, 0.0f, u1, v2, color);
}

void GfxD3D9::drawQuad(const Rd3dState &state, float x1, float y1, float x2, float y2,
                       float u1, float v1, float u2, float v2, uint32 color) {
	set2DMatrices();
	Rd3dVertex *v = rd3d_vertices(state, 6);
	if (v)
		putQuad(v, x1, y1, x2, y2, u1, v1, u2, v2, color);
}

void GfxD3D9::fillRect(float x1, float y1, float x2, float y2, uint32 color) {
	Rd3dState st;
	init2DState(st);
	if ((color >> 24) != 0xFF)
		st.blend = RD3D_BLEND_ALPHA;
	drawQuad(st, x1, y1, x2, y2, 0.0f, 0.0f, 1.0f, 1.0f, color);
}

// A line as wide as a pixel of the game, whatever the size of the image
void GfxD3D9::drawSegment(float x1, float y1, float x2, float y2, uint32 color) {
	float dx = x2 - x1, dy = y2 - y1;
	const float length = sqrt(dx * dx + dy * dy);
	if (length <= 0.0f) {
		fillRect(x1, y1, x1 + 1, y1 + 1, color);
		return;
	}
	// Centered on the pixels and as far as the outer edge of both ends
	dx *= 0.5f / length;
	dy *= 0.5f / length;
	x1 += 0.5f - dx;
	y1 += 0.5f - dy;
	x2 += 0.5f + dx;
	y2 += 0.5f + dy;

	Rd3dState st;
	init2DState(st);
	set2DMatrices();
	Rd3dVertex *v = rd3d_vertices(st, 6);
	if (!v)
		return;
	setVertex(v + 0, x1 - dy, y1 + dx, 0.0f, 0.0f, 0.0f, color);
	setVertex(v + 1, x1 + dy, y1 - dx, 0.0f, 0.0f, 0.0f, color);
	setVertex(v + 2, x2 + dy, y2 - dx, 0.0f, 0.0f, 0.0f, color);
	setVertex(v + 3, x1 - dy, y1 + dx, 0.0f, 0.0f, 0.0f, color);
	setVertex(v + 4, x2 + dy, y2 - dx, 0.0f, 0.0f, 0.0f, color);
	setVertex(v + 5, x2 - dy, y2 + dx, 0.0f, 0.0f, 0.0f, color);
}

// ---- Actors

static void shadowProjection(float *mat, const Math::Vector3d &light, const Math::Vector3d &plane, const Math::Vector3d &normal, bool dontNegate) {
	// Based on GPL shadow projection example by
	// (c) 2002-2003 Phaetos <phaetos@gaffga.de>
	float nx = normal.x();
	float ny = normal.y();
	float nz = normal.z();
	// for some unknown for me reason normal need negation
	if (!dontNegate) {
		nx = -nx;
		ny = -ny;
		nz = -nz;
	}
	const float lx = light.x();
	const float ly = light.y();
	const float lz = light.z();

	const float d = nx * lx + ny * ly + nz * lz;
	const float c = plane.x() * nx + plane.y() * ny + plane.z() * nz - d;

	mat[0] = lx * nx + c;
	mat[4] = ny * lx;
	mat[8] = nz * lx;
	mat[12] = -lx * c - lx * d;

	mat[1] = nx * ly;
	mat[5] = ly * ny + c;
	mat[9] = nz * ly;
	mat[13] = -ly * c - ly * d;

	mat[2] = nx * lz;
	mat[6] = ny * lz;
	mat[10] = lz * nz + c;
	mat[14] = -lz * c - lz * d;

	mat[3] = nx;
	mat[7] = ny;
	mat[11] = nz;
	mat[15] = -d;
}

// Same results as Math::gluMathProject() for each vertex, but multiplying the
// matrices only once
void GfxD3D9::projectBounds(const float *vertices, int count, int stride, ScreenBounds &b) {
	MatrixStack mvp;
	mvp.load(_projection.get());
	mvp.multiply(_modelview.get());
	const float *m = mvp.get();

	for (int i = 0; i < count; i++, vertices += stride) {
		const float x = vertices[0], y = vertices[1], z = vertices[2];
		const float w = m[3] * x + m[7] * y + m[11] * z + m[15];
		if (w == 0.0f)
			continue;
		const float iw = 1.0f / w;
		const float wx = ((m[0] * x + m[4] * y + m[8] * z + m[12]) * iw * 0.5f + 0.5f) * _screenWidth;
		const float wy = ((m[1] * x + m[5] * y + m[9] * z + m[13]) * iw * 0.5f + 0.5f) * _screenHeight;
		b.right = MAX(b.right, wx);
		b.left = MIN(b.left, wx);
		b.top = MIN(b.top, wy);
		b.bottom = MAX(b.bottom, wy);
	}
}

bool GfxD3D9::finishBounds(ScreenBounds &b) const {
	const float t = b.bottom;
	b.bottom = _gameHeight - b.top;
	b.top = _gameHeight - t;

	if (b.left < 0)
		b.left = 0;
	if (b.right >= _gameWidth)
		b.right = _gameWidth - 1;
	if (b.top < 0)
		b.top = 0;
	if (b.bottom >= _gameHeight)
		b.bottom = _gameHeight - 1;

	return !(b.top >= _gameHeight || b.left >= _gameWidth || b.bottom < 0 || b.right < 0);
}

void GfxD3D9::getScreenBoundingBox(const Mesh *model, int *x1, int *y1, int *x2, int *y2) {
	ScreenBounds b = { 1000, 1000, -1000, -1000 };

	if (!_currentShadowArray) {
		for (int i = 0; i < model->_numFaces; i++) {
			for (int j = 0; j < model->_faces[i].getNumVertices(); j++)
				projectBounds(model->_vertices + 3 * model->_faces[i].getVertex(j), 1, 3, b);
		}
		if (finishBounds(b)) {
			*x1 = (int)b.left;
			*y1 = (int)b.top;
			*x2 = (int)b.right;
			*y2 = (int)b.bottom;
			return;
		}
	}
	*x1 = *y1 = *x2 = *y2 = -1;
}

void GfxD3D9::getScreenBoundingBox(const EMIModel *model, int *x1, int *y1, int *x2, int *y2) {
	ScreenBounds b = { 1000, 1000, -1000, -1000 };

	if (!_currentShadowArray) {
		for (uint i = 0; i < model->_numFaces; i++) {
			const uint16 *indices = (const uint16 *)model->_faces[i]._indexes;
			for (uint j = 0; j < model->_faces[i]._faceLength * 3; j++)
				projectBounds(model->_drawVertices[indices[j]].getData(), 1, 3, b);
		}
		if (finishBounds(b)) {
			*x1 = (int)b.left;
			*y1 = (int)(_gameHeight - b.bottom);
			*x2 = (int)b.right;
			*y2 = (int)(_gameHeight - b.top);
			return;
		}
	}
	*x1 = *y1 = *x2 = *y2 = -1;
}

void GfxD3D9::getActorScreenBBox(const Actor *actor, Common::Point &p1, Common::Point &p2) {
	// Get the actor's bounding box information (describes a 3D box)
	Math::Vector3d bboxPos, bboxSize;
	actor->getBBoxInfo(bboxPos, bboxSize);

	// Translate the bounding box to the actor's position
	Math::Matrix4 m = actor->getFinalMatrix();
	bboxPos = bboxPos + actor->getWorldPos();

	// Apply the view transform.
	_modelview.push();
	_modelview.multiply(_currentRot.getData());
	_modelview.translate(-_currentPos.x(), -_currentPos.y(), -_currentPos.z());

	ScreenBounds b = { 1000, 1000, -1000, -1000 };

	// Project all of the points in the 3D bounding box
	for (int i = 0; i < 8; i++) {
		Math::Vector3d added(bboxSize.x() * 0.5f * ((i & 4) ? 1 : -1), bboxSize.y() * 0.5f * ((i & 2) ? 1 : -1), bboxSize.z() * 0.5f * ((i & 1) ? 1 : -1));
		m.transform(&added, false);
		const Math::Vector3d p = bboxPos + added;
		projectBounds(p.getData(), 1, 3, b);
	}
	_modelview.pop();

	// The y coordinates go up
	p1.x = (int16)b.left;
	p1.y = 480 - (int16)b.bottom;
	p2.x = (int16)b.right;
	p2.y = 480 - (int16)b.top;
}

void GfxD3D9::startActorDraw(const Actor *actor) {
	const bool emi = g_grim->getGameType() == GType_MONKEY4;

	_currentActor = actor;
	_emiColorsModel[0] = _emiColorsModel[1] = nullptr;
	_texture2D = true;
	_lighting = true;
	_projection.push();
	_modelview.push();

	if (emi && !actor->isInOverworld()) {
		// Apply the view transform.
		_modelview.multiply(_currentRot.getData());
		_modelview.translate(-_currentPos.x(), -_currentPos.y(), -_currentPos.z());
	}

	if (_currentShadowArray) {
		Sector *shadowSector = _currentShadowArray->planeList.front().sector;
		_depthMask = false;
		_polygonOffset = true;
		_lighting = false;
		_texture2D = false;
		if (!emi) {
			_color = packColor(_shadowColorR, _shadowColorG, _shadowColorB);
		} else {
			_color = packColor(_currentShadowArray->color.getRed(), _currentShadowArray->color.getGreen(), _currentShadowArray->color.getBlue());
		}
		float mat[16];
		shadowProjection(mat, _currentShadowArray->pos, shadowSector->getVertices()[0], shadowSector->getNormal(), _currentShadowArray->dontNegate);
		_modelview.multiply(mat);
	}

	const float alpha = actor->getEffectiveAlpha();
	if (alpha < 1.f) {
		_alpha = alpha;
		_blend = true;
		_additive = false;
	}

	if (emi) {
		_cull = true;

		if (actor->isInOverworld()) {
			const Math::Vector3d &pos = actor->getWorldPos();
			const Math::Quaternion &quat = actor->getRotationQuat();
			// At distance 3.2, a 6.4x4.8 actor fills the screen.
			const float right = 1;
			const float top = right * 0.75;
			const float div = 6.0f;
			_projection.identity();
			_projection.frustum(-right / div, right / div, -top / div, top / div, 1.0f / div, 3276.8f);
			_modelview.identity();
			_modelview.scale(1.0, 1.0, -1.0);
			_modelview.translate(pos.x(), pos.y(), pos.z());
			_modelview.multiply(quat.toMatrix().getData());
		} else {
			Math::Matrix4 m = actor->getFinalMatrix();
			m.transpose();
			_modelview.multiply(m.getData());
		}
	} else {
		// Grim
		Math::Vector3d pos = actor->getWorldPos();
		const Math::Quaternion &quat = actor->getRotationQuat();
		const float &scale = actor->getScale();

		_modelview.translate(pos.x(), pos.y(), pos.z());
		_modelview.scale(scale, scale, scale);
		_modelview.multiply(quat.toMatrix().getData());
	}
}

void GfxD3D9::finishActorDraw() {
	_modelview.pop();
	_projection.pop();

	_texture2D = false;
	if (_alpha < 1.f) {
		_blend = false;
		_alpha = 1.f;
	}

	if (_currentShadowArray) {
		_lighting = true;
		_color = kWhite;
		_polygonOffset = false;
	}

	_cull = false;
	_currentActor = nullptr;
}

void GfxD3D9::drawShadowPlanes() {
	_modelview.push();

	if (g_grim->getGameType() == GType_MONKEY4) {
		// Apply the view transform.
		_modelview.multiply(_currentRot.getData());
		_modelview.translate(-_currentPos.x(), -_currentPos.y(), -_currentPos.z());
	}

	// The shadow will only be drawn where these are
	rd3d_clear(false, false, true);
	_depthMask = false;
	_lighting = false;
	_texture2D = false;
	_color = kWhite;
	_colorMask = false;
	_stencil = RD3D_STENCIL_MARK;

	Rd3dState st;
	initState(st);
	setGameMatrices();
	for (SectorListType::iterator i = _currentShadowArray->planeList.begin(); i != _currentShadowArray->planeList.end(); ++i) {
		Sector *sector = i->sector;
		const int triangles = sector->getNumVertices() - 2;
		Rd3dVertex *v = triangles > 0 ? rd3d_vertices(st, triangles * 3) : nullptr;
		if (!v)
			continue;
		const Math::Vector3d *p = sector->getVertices();
		for (int k = 1; k <= triangles; k++, v += 3) {
			setVertex(v + 0, p[0].x(), p[0].y(), p[0].z(), 0.0f, 0.0f, kWhite);
			setVertex(v + 1, p[k].x(), p[k].y(), p[k].z(), 0.0f, 0.0f, kWhite);
			setVertex(v + 2, p[k + 1].x(), p[k + 1].y(), p[k + 1].z(), 0.0f, 0.0f, kWhite);
		}
	}

	_colorMask = true;
	_stencil = RD3D_STENCIL_MARKED;
	_modelview.pop();
}

void GfxD3D9::setShadow(Shadow *shadow) {
	_currentShadowArray = shadow;
}

void GfxD3D9::setShadowMode() {
	GfxBase::setShadowMode();
}

void GfxD3D9::clearShadowMode() {
	GfxBase::clearShadowMode();

	_stencil = RD3D_STENCIL_OFF;
	_depthMask = true;
}

void GfxD3D9::setShadowColor(byte r, byte g, byte b) {
	_shadowColorR = r;
	_shadowColorG = g;
	_shadowColorB = b;
}

void GfxD3D9::getShadowColor(byte *r, byte *g, byte *b) {
	*r = _shadowColorR;
	*g = _shadowColorG;
	*b = _shadowColorB;
}

void GfxD3D9::set3DMode() {
	_depthTest = true;
}

// The colors of all the vertices of a model, which its faces share
const uint32 *GfxD3D9::emiColors(const EMIModel *model, bool lighting) {
	Common::Array<uint32> &colors = _emiColors[lighting];
	if (_emiColorsModel[lighting] == model)
		return colors.begin();

	_emiColorsModel[lighting] = model;
	if (colors.size() < (uint)model->_numVertices)
		colors.resize(model->_numVertices);

	const bool replace = model->_meshAlphaMode == Actor::AlphaReplace;
	const float alpha = replace ? _alpha * model->_meshAlpha : _alpha;
	const byte fixedAlpha = (byte)(int)(alpha * 255.f);

	for (int i = 0; i < model->_numVertices; i++) {
		const EMIColormap &c = model->_colorMap[i];
		const byte a = replace ? (byte)(int)(alpha * (c.a * _currentActor->getLocalAlpha(i))) : fixedAlpha;
		if (lighting) {
			const float *l = model->_lighting[i].getData();
			colors[i] = packColor((byte)(c.r * l[0]), (byte)(c.g * l[1]), (byte)(c.b * l[2]), a);
		} else {
			colors[i] = packColor(c.r, c.g, c.b, a);
		}
	}
	return colors.begin();
}

void GfxD3D9::drawEMIModelFace(const EMIModel *model, const EMIMeshFace *face) {
	const uint16 *indices = (const uint16 *)face->_indexes;

	_depthTest = true;
	_alphaTest = false;
	_lighting = false;
	_texture2D = !_currentShadowArray && face->_hasTexture;
	if (face->_flags & EMIMeshFace::kAlphaBlend || face->_flags & EMIMeshFace::kUnknownBlend || _currentActor->hasLocalAlpha() || _alpha < 1.0f)
		_blend = true;

	Rd3dState st;
	initState(st);
	setGameMatrices();

	const uint32 *colors = _currentShadowArray ? nullptr : emiColors(model, !(face->_flags & EMIMeshFace::kNoLighting));
	const uint32 color = _color;
	const bool textured = _texture2D;

	int left = face->_faceLength * 3;
	while (left > 0) {
		const int count = MIN<int>(left, RD3D_MAX_BATCH / 3 * 3);
		Rd3dVertex *v = rd3d_vertices(st, count);
		if (!v)
			break;
		for (int j = 0; j < count; j++, v++) {
			const uint16 index = indices[j];
			const float *p = model->_drawVertices[index].getData();
			v->x = p[0];
			v->y = p[1];
			v->z = p[2];
			v->nx = 0.0f;
			v->ny = 0.0f;
			v->nz = 1.0f;
			if (textured) {
				v->u = model->_texVerts[index].getX();
				v->v = model->_texVerts[index].getY();
			} else {
				v->u = 0.0f;
				v->v = 0.0f;
			}
			v->color = colors ? colors[index] : color;
		}
		indices += count;
		left -= count;
	}

	if (!_currentShadowArray)
		_color = kWhite;

	_texture2D = true;
	_alphaTest = true;
	_lighting = true;
	_blend = false;

	if (!_currentShadowArray)
		_depthMask = true;
}

void GfxD3D9::drawModelFace(const Mesh *mesh, const MeshFace *face) {
	const float *vertices = mesh->_vertices;
	const float *vertNormals = mesh->_vertNormals;
	const float *textureVerts = mesh->_textureVerts;
	const int triangles = face->getNumVertices() - 2;

	// Support transparency in actor objects, such as the message tube
	// in Manny's Office
	_alphaTest = true;
	_alphaGEqual = false;
	_alphaRef = 127;

	Rd3dState st;
	initState(st);
	setGameMatrices();
	if (_lighting)
		updateLights();

	Rd3dVertex *v = triangles > 0 ? rd3d_vertices(st, triangles * 3) : nullptr;
	if (v) {
		const bool textured = face->hasTexture();
		for (int t = 1; t <= triangles; t++) {
			for (int k = 0; k < 3; k++, v++) {
				const int i = (k == 0) ? 0 : t + k - 1;
				const float *p = vertices + 3 * face->getVertex(i);
				const float *n = vertNormals + 3 * face->getVertex(i);
				v->x = p[0];
				v->y = p[1];
				v->z = p[2];
				v->nx = n[0];
				v->ny = n[1];
				v->nz = n[2];
				if (textured) {
					const float *uv = textureVerts + 2 * face->getTextureVertex(i);
					v->u = uv[0] * _texScaleU;
					v->v = uv[1] * _texScaleV;
				} else {
					v->u = 0.0f;
					v->v = 0.0f;
				}
				v->color = _color;
			}
		}
	}
	// Done with transparency-capable objects
	_alphaTest = false;
}

void GfxD3D9::drawSprite(const Sprite *sprite) {
	const bool emi = g_grim->getGameType() == GType_MONKEY4;
	_modelview.push();

	if (emi) {
		const float *mv = _modelview.get();
		Math::Matrix4 act;
		act.buildAroundZ(_currentActor->getYaw());
		act.transpose();
		act(3, 0) = mv[12];
		act(3, 1) = mv[13];
		act(3, 2) = mv[14];
		_modelview.load(act.getData());
		_modelview.translate(sprite->_pos.x(), sprite->_pos.y(), -sprite->_pos.z());
	} else {
		_modelview.translate(sprite->_pos.x(), sprite->_pos.y(), sprite->_pos.z());
		// We want screen-aligned sprites so reset the rotation part of the matrix.
		float *mv = _modelview.get();
		for (int i = 0; i < 3; i++) {
			for (int j = 0; j < 3; j++)
				mv[i * 4 + j] = (i == j) ? 1.0f : 0.0f;
		}
	}

	_additive = (sprite->_flags1 & Sprite::BlendAdditive) != 0;
	_lighting = false;

	_alphaGEqual = true;
	if (!emi) {
		_alphaTest = true;
		_alphaRef = 128;
	} else if (sprite->_flags2 & Sprite::AlphaTest) {
		_alphaTest = true;
		_alphaRef = 26;
	} else {
		_alphaTest = false;
	}

	_depthTest = (sprite->_flags2 & Sprite::DepthTest) != 0;
	if (emi)
		_depthMask = true;

	Rd3dState st;
	initState(st);
	setGameMatrices();

	Rd3dVertex corners[4];
	const float halfWidth = sprite->_width / 2;
	if (emi) {
		const float halfHeight = sprite->_height / 2;
		static const float vertexX[] = { -1.0f, 1.0f, 1.0f, -1.0f };
		static const float vertexY[] = { 1.0f, 1.0f, -1.0f, -1.0f };
		for (int i = 0; i < 4; i++) {
			const byte a = (byte)(sprite->_alpha[i] * _alpha);
			setVertex(corners + i, vertexX[i] * halfWidth, vertexY[i] * halfHeight, 0.0f, sprite->_texCoordX[i], sprite->_texCoordY[i],
			          packColor((byte)sprite->_red[i], (byte)sprite->_green[i], (byte)sprite->_blue[i], a));
		}
	} else {
		// In Grim, the bottom edge of the sprite is at y=0 and
		// the texture is flipped along the X-axis.
		const float height = sprite->_height;
		setVertex(corners + 0, +halfWidth, 0.0f, 0.0f, 0.0f, 1.0f, _color);
		setVertex(corners + 1, +halfWidth, height, 0.0f, 0.0f, 0.0f, _color);
		setVertex(corners + 2, -halfWidth, height, 0.0f, 1.0f, 0.0f, _color);
		setVertex(corners + 3, -halfWidth, 0.0f, 0.0f, 1.0f, 1.0f, _color);
	}
	Rd3dVertex *v = rd3d_vertices(st, 6);
	if (v) {
		v[0] = corners[0];
		v[1] = corners[1];
		v[2] = corners[2];
		v[3] = corners[0];
		v[4] = corners[2];
		v[5] = corners[3];
	}

	_lighting = true;
	_alphaTest = false;
	_depthMask = true;
	_additive = false;
	_blend = false;
	_depthTest = true;

	_modelview.pop();
}

void GfxD3D9::translateViewpointStart() {
	_modelview.push();
}

void GfxD3D9::translateViewpoint(const Math::Vector3d &vec) {
	_modelview.translate(vec.x(), vec.y(), vec.z());
}

void GfxD3D9::rotateViewpoint(const Math::Angle &angle, const Math::Vector3d &axis) {
	const float length = axis.getMagnitude();
	if (length == 0.0f)
		return;
	const float x = axis.x() / length, y = axis.y() / length, z = axis.z() / length;
	const float s = angle.getSine(), c = angle.getCosine(), t = 1.0f - c;
	float r[16];
	r[0] = t * x * x + c;
	r[1] = t * x * y + s * z;
	r[2] = t * x * z - s * y;
	r[3] = 0.0f;
	r[4] = t * x * y - s * z;
	r[5] = t * y * y + c;
	r[6] = t * y * z + s * x;
	r[7] = 0.0f;
	r[8] = t * x * z + s * y;
	r[9] = t * y * z - s * x;
	r[10] = t * z * z + c;
	r[11] = r[12] = r[13] = r[14] = 0.0f;
	r[15] = 1.0f;
	_modelview.multiply(r);
}

void GfxD3D9::rotateViewpoint(const Math::Matrix4 &rot) {
	_modelview.multiply(rot.getData());
}

void GfxD3D9::translateViewpointFinish() {
	_modelview.pop();
}

// ---- Lights

void GfxD3D9::enableLights() {
	_lighting = true;
}

void GfxD3D9::disableLights() {
	_lighting = false;
}

void GfxD3D9::setupLight(Light *light, int lightId) {
	_lighting = true;
	if (lightId < 0 || lightId >= RD3D_MAX_LIGHTS)
		return;

	Rd3dLight &l = _lights[lightId].light;
	memset(&l, 0, sizeof(l));
	_lights[lightId].enabled = true;
	_lightsChanged = true;

	const float intensity = light->_scaledintensity;
	l.color[0] = light->_color.getRed() * intensity;
	l.color[1] = light->_color.getGreen() * intensity;
	l.color[2] = light->_color.getBlue() * intensity;

	Math::Vector3d pos(0.0f, 0.0f, 0.0f), dir(0.0f, 0.0f, -1.0f);
	l.pos[3] = 1.0f;
	l.spot_cos = -2.0f;
	l.quadratic = 1.0f;

	if (light->_type == Light::Omni) {
		pos = light->_pos;
	} else if (light->_type == Light::Direct) {
		pos = -light->_dir;
		l.pos[3] = 0.0f;
	} else if (light->_type == Light::Spot) {
		pos = light->_pos;
		dir = light->_dir;
		l.spot_exp = 2.0f;
		l.spot_cos = cosf(light->_penumbraangle * (float)M_PI / 180.0f);
		l.quadratic = 0.0f;
	}

	// To the space of the camera
	const float *m = _modelview.get();
	float length = 0.0f;
	for (int i = 0; i < 3; i++) {
		l.pos[i] = m[i] * pos.x() + m[4 + i] * pos.y() + m[8 + i] * pos.z() + m[12 + i] * l.pos[3];
		l.spot_dir[i] = m[i] * dir.x() + m[4 + i] * dir.y() + m[8 + i] * dir.z();
		length += l.spot_dir[i] * l.spot_dir[i];
	}
	if (length > 0.0f) {
		length = 1.0f / sqrt(length);
		for (int i = 0; i < 3; i++)
			l.spot_dir[i] *= length;
	}
}

void GfxD3D9::turnOffLight(int lightId) {
	if (lightId < 0 || lightId >= RD3D_MAX_LIGHTS || !_lights[lightId].enabled)
		return;
	_lights[lightId].enabled = false;
	_lightsChanged = true;
}

void GfxD3D9::updateLights() {
	if (!_lightsChanged)
		return;
	Rd3dLight lights[RD3D_MAX_LIGHTS];
	int count = 0;
	for (int i = 0; i < RD3D_MAX_LIGHTS; i++) {
		if (_lights[i].enabled)
			lights[count++] = _lights[i].light;
	}
	rd3d_set_lights(lights, count);
	_lightsChanged = false;
}

// ---- Textures and images

void GfxD3D9::createTexture(Texture *texture, const uint8 *data, const CMap *cmap, bool clamp) {
	const int count = texture->_width * texture->_height;
	uint32 *pixels = new uint32[count];

	if (cmap != nullptr) { // EMI doesn't have colour-maps
		uint32 colors[256];
		colors[0] = texture->_hasAlpha ? 0 : 0xFF000000;
		for (int i = 1; i < 256; i++)
			colors[i] = packColor(cmap->_colors[3 * i], cmap->_colors[3 * i + 1], cmap->_colors[3 * i + 2]);
		for (int i = 0; i < count; i++)
			pixels[i] = colors[data[i]];
	} else if (texture->_bpp == 4) {
		for (int i = 0; i < count; i++, data += 4)
			pixels[i] = packColor(data[0], data[1], data[2], data[3]);
	} else {
		for (int i = 0; i < count; i++, data += 3)
			pixels[i] = packColor(data[0], data[1], data[2]);
	}

	Image *image = new Image();
	// Remove darkened lines in EMI intro
	clamp = clamp && g_grim->getGameType() == GType_MONKEY4;
	image->x = clamp;
	image->texture = rd3d_texture_create(texture->_width, texture->_height, RD3D_FMT_ARGB8888,
	                                     clamp ? RD3D_USAGE_SCREEN : RD3D_USAGE_MODEL, pixels, texture->_width * 4);
	texture->_texture = image;
	delete[] pixels;
}

void GfxD3D9::selectTexture(const Texture *texture) {
	const Image *image = (const Image *)texture->_texture;
	_boundTexture = image ? image->texture : nullptr;
	_boundClamp = image && image->x;

	if (texture->_hasAlpha && g_grim->getGameType() == GType_MONKEY4) {
		_blend = true;
	}

	// Grim has inverted tex-coords, EMI doesn't
	if (g_grim->getGameType() != GType_MONKEY4) {
		_texScaleU = 1.0f / texture->_width;
		_texScaleV = 1.0f / texture->_height;
	}
}

void GfxD3D9::destroyTexture(Texture *texture) {
	Image *image = (Image *)texture->_texture;
	if (image) {
		if (_boundTexture == image->texture)
			_boundTexture = nullptr;
		destroyImage(image);
		texture->_texture = nullptr;
	}
}

// When the images are smoothed, the pixels around the transparent ones take
// part of their color: better one that is near than the color key.
// Returns true if every pixel is either opaque or fully transparent.
static bool spreadColors(uint32 *pixels, int width, int height) {
	static const int8 around[8][2] = { { -1, 0 }, { 1, 0 }, { 0, -1 }, { 0, 1 }, { -1, -1 }, { 1, -1 }, { -1, 1 }, { 1, 1 } };
	bool binary = true;
	for (int y = 0; y < height; y++) {
		uint32 *row = pixels + y * width;
		for (int x = 0; x < width; x++) {
			const uint32 alpha = row[x] >> 24;
			if (alpha) {
				binary = binary && alpha == 0xFF;
				continue;
			}
			uint32 color = 0;
			for (int k = 0; k < 8; k++) {
				const int i = x + around[k][0], j = y + around[k][1];
				if (i < 0 || j < 0 || i >= width || j >= height)
					continue;
				const uint32 other = pixels[j * width + i];
				if (other >> 24) {
					color = other;
					break;
				}
			}
			row[x] = color & 0x00FFFFFF;
		}
	}
	return binary;
}

GfxD3D9::Image *GfxD3D9::createImage(const Graphics::Surface &surface, bool colorKey, bool &transparent) {
	const Graphics::PixelFormat format565 = rgb565Format();
	const int width = surface.w, height = surface.h;
	Image *image = new Image();
	image->width = width;
	image->height = height;
	image->x = image->y = 0;
	image->texture = nullptr;
	image->holes = false;

	if (surface.format == format565) {
		bool holes = false;
		for (int y = 0; y < height && colorKey && !holes; y++) {
			const uint16 *src = (const uint16 *)surface.getBasePtr(0, y);
			for (int x = 0; x < width; x++) {
				if (src[x] == 0xf81f) {
					holes = true;
					break;
				}
			}
		}
		if (!holes) {
			image->texture = rd3d_texture_create(width, height, RD3D_FMT_RGB565, RD3D_USAGE_SCREEN, surface.getPixels(), surface.pitch);
			return image;
		}
		transparent = true;
		uint32 *pixels = new uint32[width * height];
		for (int y = 0; y < height; y++) {
			const uint16 *src = (const uint16 *)surface.getBasePtr(0, y);
			uint32 *dst = pixels + y * width;
			for (int x = 0; x < width; x++) {
				const uint32 p = src[x];
				const uint32 r = p >> 11, g = (p >> 5) & 0x3f, b = p & 0x1f;
				dst[x] = (p == 0xf81f) ? 0 : packColor((r << 3) | (r >> 2), (g << 2) | (g >> 4), (b << 3) | (b >> 2));
			}
		}
		spreadColors(pixels, width, height);
		image->texture = rd3d_texture_create(width, height, RD3D_FMT_ARGB8888, RD3D_USAGE_SCREEN, pixels, width * 4);
		delete[] pixels;
		return image;
	}

	Graphics::Surface *converted = surface.convertTo(argbFormat());
	if (colorKey)
		image->holes = spreadColors((uint32 *)converted->getPixels(), converted->pitch / 4, height);
	image->texture = rd3d_texture_create(width, height, RD3D_FMT_ARGB8888, RD3D_USAGE_SCREEN, converted->getPixels(), converted->pitch);
	converted->free();
	delete converted;
	return image;
}

void GfxD3D9::destroyImage(Image *image) {
	if (image) {
		rd3d_texture_destroy(image->texture);
		delete image;
	}
}

void GfxD3D9::createBitmap(BitmapData *bitmap) {
	BitmapImages *images = new BitmapImages();
	images->count = bitmap->_numImages;
	images->images = new Image *[bitmap->_numImages];
	bitmap->_texIds = images;
	bitmap->_numTex = 1;
	bitmap->_hasTransparency = false;

	if (bitmap->_format == 1) {
		for (int i = 0; i < bitmap->_numImages; i++)
			images->images[i] = createImage(bitmap->getImageData(i), true, bitmap->_hasTransparency);
	} else {
		const int count = bitmap->_width * bitmap->_height;
		uint16 *depth = new uint16[count];
		for (int pic = 0; pic < bitmap->_numImages; pic++) {
			const uint16 *src = (const uint16 *)bitmap->getImageData(pic).getPixels();
			for (int i = 0; i < count; i++) {
				uint32 val = src[i];
				// fix the value if it is incorrectly set to the bitmap transparency color
				if (val == 0xf81f)
					val = 0;
				val = val * 0x10000 / 100 / (0x10000 - val);
				depth[i] = (uint16)(0xffff - MIN<uint32>(val, 0xffff));
			}
			Image *image = new Image();
			image->width = bitmap->_width;
			image->height = bitmap->_height;
			image->x = image->y = 0;
			image->texture = rd3d_texture_create(bitmap->_width, bitmap->_height, RD3D_FMT_L16, RD3D_USAGE_SCREEN, depth, bitmap->_width * 2);
			images->images[pic] = image;
		}
		delete[] depth;
	}
	bitmap->freeData();
}

void GfxD3D9::drawBitmap(const Bitmap *bitmap, int x, int y, uint32 layer) {
	const BitmapImages *images = (const BitmapImages *)bitmap->getTexIds();
	Rd3dState st;
	init2DState(st);

	// PS2 EMI uses a TGA for it's splash-screen, avoid using the following
	// code for drawing that (as it has no tiles).
	if (g_grim->getGameType() == GType_MONKEY4 && bitmap->_data && bitmap->_data->_texc) {
		const BitmapData *data = bitmap->_data;

		assert(layer < data->_numLayers);
		set2DMatrices();

		const uint32 offset = data->_layers[layer]._offset;
		for (uint32 i = offset; i < offset + data->_layers[layer]._numImages; ++i) {
			const BitmapData::Vert &vert = data->_verts[i];
			const Image *image = images->images[vert._texid];
			st.texture = image->texture;
			if (!st.texture)
				continue;
			// The layers are made of pieces: smoothing their edges would show,
			// between one and the next, what is behind or the color of the
			// pieces that are beside them in the texture
			const bool holes = image->holes;
			const float halfU = 0.5f / image->width, halfV = 0.5f / image->height;
			st.program = RD3D_PROGRAM_BOUNDED;
			st.blend = holes ? RD3D_BLEND_OFF : RD3D_BLEND_ALPHA;
			st.alpha_test = holes ? RD3D_ALPHA_GEQUAL : RD3D_ALPHA_OFF;
			st.alpha_ref = holes ? 128 : 0;
			const float *c = data->_texc + vert._pos * 4;
			for (uint32 quad = 0; quad < vert._verts / 4; quad++, c += 16) {
				Rd3dVertex *v = rd3d_vertices(st, 6);
				if (!v)
					return;
				static const int order[6] = { 0, 1, 2, 0, 2, 3 };
				const float u1 = MIN(c[2], c[10]) + halfU, u2 = MAX(c[2], c[10]) - halfU;
				const float v1 = MIN(c[3], c[11]) + halfV, v2 = MAX(c[3], c[11]) - halfV;
				for (int k = 0; k < 6; k++, v++) {
					const float *p = c + 4 * order[k];
					v->x = (p[0] + 1.0f) * 0.5f * _screenWidth;
					v->y = (1.0f - p[1]) * 0.5f * _screenHeight;
					v->z = v2;
					v->nx = u1;
					v->ny = v1;
					v->nz = u2;
					v->u = p[2];
					v->v = p[3];
					v->color = kWhite;
				}
			}
		}
		_blend = false;
		_texture2D = false;
		_depthMask = true;
		_depthTest = true;
		_lighting = true;
		return;
	}

	const int format = bitmap->getFormat();
	if ((format == 1 && !_renderBitmaps) || (format == 5 && !_renderZBitmaps)) {
		return;
	}

	assert(bitmap->getActiveImage() > 0);
	const int num = bitmap->getActiveImage() - 1;
	if (num >= images->count) {
		warning("GfxD3D9: image %d of %d", num, images->count);
		return;
	}

	const Image *image = images->images[num];
	st.texture = image->texture;
	if (!st.texture)
		return;

	if (format == 1) {
		if (bitmap->getHasTransparency()) {
			st.alpha_test = RD3D_ALPHA_GEQUAL;
			st.alpha_ref = 128;
		}
	} else {
		st.program = RD3D_PROGRAM_DEPTH;
		st.linear = 0;
		st.color_write = 0;
		st.depth_test = 1;
		st.depth_write = 1;
		st.depth_func = RD3D_ZFUNC_ALWAYS;
	}
	drawQuad(st, x, y, x + image->width, y + image->height, 0.0f, 0.0f, 1.0f, 1.0f, kWhite);
}

void GfxD3D9::destroyBitmap(BitmapData *bitmap) {
	BitmapImages *images = (BitmapImages *)bitmap->_texIds;
	if (images) {
		for (int i = 0; i < images->count; i++)
			destroyImage(images->images[i]);
		delete[] images->images;
		delete images;
		bitmap->_texIds = nullptr;
	}
}

// ---- Text

void GfxD3D9::createFont(Font *font) {
}

void GfxD3D9::destroyFont(Font *font) {
}

void GfxD3D9::createTextObject(TextObject *text) {
	const int numLines = text->getNumLines();
	const Common::String *lines = text->getLines();
	const Font *font = text->getFont();
	const Color &fgColor = text->getFGColor();
	const uint32 color = packColor(fgColor.getRed(), fgColor.getGreen(), fgColor.getBlue());

	Image **images = new Image *[numLines];
	text->setUserData(images);
	for (int j = 0; j < numLines; j++) {
		Graphics::Surface buf;
		bool transparent;
		// The key is the transparent black
		font->render(buf, lines[j], argbFormat(), 0xFF000000, color, 0);
		images[j] = createImage(buf, false, transparent);
		images[j]->x = text->getLineX(j);
		images[j]->y = text->getLineY(j);
		if (g_grim->getGameType() == GType_MONKEY4) {
			images[j]->y -= font->getBaseOffsetY();
			if (images[j]->y < 0)
				images[j]->y = 0;
		}
		buf.free();
	}
}

void GfxD3D9::drawTextObject(const TextObject *text) {
	Image *const *images = (Image *const *)text->getUserData();
	if (!images)
		return;
	Rd3dState st;
	init2DState(st);
	st.blend = RD3D_BLEND_ALPHA;
	for (int i = 0; i < text->getNumLines(); ++i) {
		const Image *image = images[i];
		st.texture = image->texture;
		if (st.texture)
			drawQuad(st, image->x, image->y, image->x + image->width, image->y + image->height, 0.0f, 0.0f, 1.0f, 1.0f, kWhite);
	}
}

void GfxD3D9::destroyTextObject(TextObject *text) {
	Image **images = (Image **)const_cast<void *>(text->getUserData());
	if (images) {
		for (int i = 0; i < text->getNumLines(); ++i)
			destroyImage(images[i]);
		delete[] images;
		text->setUserData(nullptr);
	}
}

void GfxD3D9::loadEmergFont() {
	// All the characters side by side
	uint32 *pixels = new uint32[96 * 8 * 13];
	for (int i = 0; i < 96; i++) {
		const uint8 *ptr = BitmapFont::emerFont[i];
		for (int py = 0; py < 13; py++) {
			int line = ptr[12 - py];
			for (int px = 0; px < 8; px++, line <<= 1)
				pixels[py * 96 * 8 + i * 8 + px] = (line & 0x80) ? 0xFFFFFFFF : 0x00FFFFFF;
		}
	}
	_emergFont = rd3d_texture_create(96 * 8, 13, RD3D_FMT_ARGB8888, RD3D_USAGE_SCREEN, pixels, 96 * 8 * 4);
	delete[] pixels;
}

void GfxD3D9::drawEmergString(int x, int y, const char *text, const Color &fgColor) {
	Rd3dState st;
	init2DState(st);
	st.texture = _emergFont;
	st.blend = RD3D_BLEND_ALPHA;
	st.linear = 0;
	if (!st.texture)
		return;
	const uint32 color = packColor(fgColor.getRed(), fgColor.getGreen(), fgColor.getBlue());
	for (; *text; text++, x += 10) {
		const int c = (byte)*text - 32;
		if (c >= 0 && c < 96)
			drawQuad(st, x, y, x + 8, y + 13, c / 96.0f, 0.0f, (c + 1) / 96.0f, 1.0f, color);
	}
}

// ---- The screen

Bitmap *GfxD3D9::getScreenshot(int w, int h, bool useStored) {
	const uint size = _screenWidth * _screenHeight;
	if (_readBuffer.size() < size)
		_readBuffer.resize(size);
	if (!rd3d_read(useStored, _readBuffer.begin(), _screenWidth, _screenHeight))
		memset(_readBuffer.begin(), 0, size * 4);

	Graphics::Surface surface;
	surface.init(_screenWidth, _screenHeight, _screenWidth * 4, _readBuffer.begin(), argbFormat());
	return createScreenshotBitmap(&surface, w, h, true);
}

void GfxD3D9::createSpecialtyTextureFromScreen(uint id, uint8 *data, int x, int y, int width, int height) {
	// makeScreenTextures() asks for all the pieces in a row, from the first
	const uint size = _screenWidth * _screenHeight;
	if (id == 0 || _readBuffer.size() < size) {
		if (_readBuffer.size() < size)
			_readBuffer.resize(size);
		if (!rd3d_read(false, _readBuffer.begin(), _screenWidth, _screenHeight))
			memset(_readBuffer.begin(), 0, size * 4);
	}
	uint8 *out = data;
	for (int i = y; i < y + height; i++) {
		for (int j = x; j < x + width; j++, out += 4) {
			const uint32 p = (i < _screenHeight && j < _screenWidth) ? _readBuffer[i * _screenWidth + j] : 0;
			out[0] = (p >> 16) & 0xFF;
			out[1] = (p >> 8) & 0xFF;
			out[2] = p & 0xFF;
			out[3] = 255;
		}
	}
	createSpecialtyTexture(id, data, width, height);
}

void GfxD3D9::storeDisplay() {
	rd3d_store();
}

void GfxD3D9::copyStoredToDisplay() {
	Rd3dState st;
	init2DState(st);
	st.texture = rd3d_stored_texture();
	if (!st.texture)
		return;
	st.linear = 0;
	// Like the bitmaps of getScreenshot()
	if (g_grim->getGameType() != GType_MONKEY4)
		st.program = RD3D_PROGRAM_GREY;
	drawQuad(st, 0, 0, _screenWidth, _screenHeight, 0.0f, 0.0f, 1.0f, 1.0f, kWhite);
}

void GfxD3D9::dimScreen() {
	dimRegion(0, 0, _gameWidth, _gameHeight, 0.2f);
}

void GfxD3D9::dimRegion(int x, int y, int w, int h, float level) {
	fillRect(x, y, x + w, y + h, packColor(0, 0, 0, (byte)((1.0f - level) * 255.0f + 0.5f)));
}

void GfxD3D9::irisAroundRegion(int x1, int y1, int x2, int y2) {
	const uint32 black = packColor(0, 0, 0);
	fillRect(0, 0, _screenWidth, y1, black);
	fillRect(0, y2, _screenWidth, _screenHeight, black);
	fillRect(0, y1, x1, y2, black);
	fillRect(x2, y1, _screenWidth, y2, black);
}

void GfxD3D9::drawRectangle(const PrimitiveObject *primitive) {
	const Color &c = primitive->getColor();
	const uint32 color = packColor(c.getRed(), c.getGreen(), c.getBlue());
	const float x1 = primitive->getP1().x;
	const float y1 = primitive->getP1().y;
	const float x2 = primitive->getP2().x;
	const float y2 = primitive->getP2().y;

	if (primitive->isFilled()) {
		fillRect(x1, y1, x2 + 1, y2 + 1, color);
	} else {
		fillRect(x1, y1, x2 + 1, y1 + 1, color);
		fillRect(x1, y2, x2 + 1, y2 + 1, color);
		fillRect(x1, y1, x1 + 1, y2 + 1, color);
		fillRect(x2, y1, x2 + 1, y2 + 1, color);
	}
}

void GfxD3D9::drawLine(const PrimitiveObject *primitive) {
	const Color &c = primitive->getColor();
	drawSegment(primitive->getP1().x, primitive->getP1().y, primitive->getP2().x, primitive->getP2().y,
	            packColor(c.getRed(), c.getGreen(), c.getBlue()));
}

void GfxD3D9::drawPolygon(const PrimitiveObject *primitive) {
	const Color &c = primitive->getColor();
	const uint32 color = packColor(c.getRed(), c.getGreen(), c.getBlue());
	drawSegment(primitive->getP1().x, primitive->getP1().y, primitive->getP2().x, primitive->getP2().y, color);
	drawSegment(primitive->getP3().x, primitive->getP3().y, primitive->getP4().x, primitive->getP4().y, color);
}

void GfxD3D9::drawDimPlane() {
	if (_dimLevel == 0.0f)
		return;
	fillRect(0, 0, _screenWidth, _screenHeight, packColor(0, 0, 0, (byte)(CLIP(_dimLevel, 0.0f, 1.0f) * 255.0f)));
}

// ---- Movies

const Graphics::PixelFormat GfxD3D9::getMovieFormat() const {
	return rgb565Format();
}

void GfxD3D9::prepareMovieFrame(Graphics::Surface *frame) {
	Graphics::Surface *converted = nullptr;
	if (frame->format != rgb565Format()) {
		converted = frame->convertTo(rgb565Format());
		frame = converted;
	}
	if (_movieTexture && (_movieWidth != frame->w || _movieHeight != frame->h))
		releaseMovieFrame();
	if (!_movieTexture) {
		_movieWidth = frame->w;
		_movieHeight = frame->h;
		_movieTexture = rd3d_texture_create(frame->w, frame->h, RD3D_FMT_RGB565, RD3D_USAGE_VIDEO, frame->getPixels(), frame->pitch);
	} else {
		rd3d_texture_update(_movieTexture, frame->getPixels(), frame->pitch);
	}
	if (converted) {
		converted->free();
		delete converted;
	}
}

void GfxD3D9::drawMovieFrame(int offsetX, int offsetY) {
	Rd3dState st;
	init2DState(st);
	st.texture = _movieTexture;
	if (st.texture)
		drawQuad(st, offsetX, offsetY, offsetX + _movieWidth, offsetY + _movieHeight, 0.0f, 0.0f, 1.0f, 1.0f, kWhite);
}

void GfxD3D9::releaseMovieFrame() {
	rd3d_texture_destroy(_movieTexture);
	_movieTexture = nullptr;
}

void GfxD3D9::setBlendMode(bool additive) {
	_additive = additive;
}

} // end of namespace Grim
