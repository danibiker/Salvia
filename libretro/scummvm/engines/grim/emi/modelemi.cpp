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

#include "common/endian.h"

#include "engines/grim/debug.h"
#include "engines/grim/grim.h"
#include "engines/grim/material.h"
#include "engines/grim/gfx_base.h"
#include "engines/grim/resource.h"
#include "engines/grim/set.h"
#include "engines/grim/emi/costumeemi.h"
#include "engines/grim/emi/modelemi.h"
#include "engines/grim/emi/animationemi.h"
#include "engines/grim/emi/skeleton.h"

namespace Grim {

struct SkinMatrix {
	float m[12];
};

// What the lighting of a vertex needs from a light
struct ActiveLight {
	Light::LightType type;
	float color[3]; // with the intensity
	float pos[3], dir[3];
	float falloffNear, falloffNearSq, falloffFarSq, falloffScale;
	float umbra, penumbra, penumbraScale;
};
struct Vector3int {
	uint16 _x;
	uint16 _y;
	uint16 _z;
	void setVal(uint16 x, uint16 y, uint16 z) {
		_x = x; _y = y; _z = z;
	}
};

struct BoneInfo {
	int _incFac;
	int _joint;
	float _weight;
};

Common::String readLAString(Common::ReadStream *ms) {
	int strLength = ms->readUint32LE();
	char *readString = new char[strLength];
	ms->read(readString, strLength);

	Common::String retVal(readString);
	delete[] readString;

	return retVal;
}

void EMIMeshFace::loadFace(Common::SeekableReadStream *data) {
	_flags = data->readUint32LE();
	_hasTexture = data->readUint32LE();

	if (_hasTexture)
		_texID = data->readUint32LE();
	_faceLength = data->readUint32LE();
	_faceLength = _faceLength / 3;
	int x = 0, y = 0, z = 0;
	_indexes = new Vector3int[_faceLength];
	int j = 0;
	for (uint32 i = 0; i < _faceLength; i ++) {
		if (g_grim->getGamePlatform() == Common::kPlatformPS2) {
			x = data->readUint32LE();
			y = data->readUint32LE();
			z = data->readUint32LE();
		} else {
			x = data->readUint16LE();
			y = data->readUint16LE();
			z = data->readUint16LE();
		}
		_indexes[j++].setVal(x, y, z);
	}
}

EMIMeshFace::~EMIMeshFace() {
	delete[] _indexes;
}

void EMIModel::setTex(uint32 index) {
	if (index < _numTextures && _mats[index]) {
		_mats[index]->select();
		g_driver->setBlendMode(_texFlags[index] & BlendAdditive);
	}
}

void EMIModel::loadMesh(Common::SeekableReadStream *data) {
	//int strLength = 0; // Useful for PS2-strings

	Common::String nameString = readLAString(data);

	for (uint l = 0; l < nameString.size(); ++l) {
		if (nameString[l] == '\\') {
			nameString.setChar('/', l);
		}
	}
	_meshName = nameString;
	_radius = data->readFloatLE();
	_center->readFromStream(data);

	_boxData->readFromStream(data);
	_boxData2->readFromStream(data);

	_numTexSets = data->readUint32LE();
	_setType = data->readUint32LE();
	_numTextures = data->readUint32LE();

	_texNames = new Common::String[_numTextures];
	_texFlags = new uint32[_numTextures];

	for (uint32 i = 0; i < _numTextures; i++) {
		_texNames[i] = readLAString(data);
		_texFlags[i] = data->readUint32LE();
		if (_texFlags[i] & ~(BlendAdditive)) {
			Debug::debug(Debug::Models, "Model %s has unknown flags (%d) for texture %s", nameString.c_str(), _texFlags[i], _texNames[i].c_str());
		}
	}

	prepareTextures();

	int type = data->readUint32LE();
	// Check that it is one of the known types
	// 3  is no texture vertecies
	// 18 is no normals
	// 19 is regular
	assert(type == 19 || type == 18 || type == 3);

	_numVertices = data->readUint32LE();

	_lighting = new Math::Vector3d[_numVertices];
	for (int i = 0; i < _numVertices; i++) {
		_lighting[i].set(1.0f, 1.0f, 1.0f);
	}

	// Vertices
	_vertices = new Math::Vector3d[_numVertices];
	_drawVertices = new Math::Vector3d[_numVertices];
	for (int i = 0; i < _numVertices; i++) {
		_vertices[i].readFromStream(data);
		_drawVertices[i] = _vertices[i];
	}
	_normals = new Math::Vector3d[_numVertices];
	_drawNormals = new Math::Vector3d[_numVertices];
	if (type != 18) {
		for (int i = 0; i < _numVertices; i++) {
			_normals[i].readFromStream(data);
			_drawNormals[i] = _normals[i];
		}
	}
	_colorMap = new EMIColormap[_numVertices];
	for (int i = 0; i < _numVertices; ++i) {
		_colorMap[i].r = data->readByte();
		_colorMap[i].g = data->readByte();
		_colorMap[i].b = data->readByte();
		_colorMap[i].a = data->readByte();
	}
	if (type != 3) {
		_texVerts = new Math::Vector2d[_numVertices];
		for (int i = 0; i < _numVertices; i++) {
			_texVerts[i].readFromStream(data);
		}
	}
	// Faces

	_numFaces = data->readUint32LE();
	if (data->eos()) {
		_numFaces = 0;
		_faces = nullptr;
		return;
	}

	_faces = new EMIMeshFace[_numFaces];

	for (uint32 j = 0; j < _numFaces; j++) {
		_faces[j].setParent(this);
		_faces[j].loadFace(data);
	}

	int hasBones = data->readUint32LE();

	if (hasBones == 1) {
		_numBones = data->readUint32LE();
		_boneNames = new Common::String[_numBones];
		for (int i = 0; i < _numBones; i++) {
			_boneNames[i] = readLAString(data);
		}

		_numBoneInfos =  data->readUint32LE();
		_boneInfos = new BoneInfo[_numBoneInfos];

		for (int i = 0; i < _numBoneInfos; i++) {
			_boneInfos[i]._incFac = data->readUint32LE();
			_boneInfos[i]._joint = data->readUint32LE();
			_boneInfos[i]._weight = data->readFloatLE();
		}
	} else {
		_numBones = 0;
		_numBoneInfos = 0;
	}
	prepareForRender();
}

void EMIModel::setSkeleton(Skeleton *skel) {
	if (_skeleton == skel) {
		return;
	}
	_skeleton = skel;
	if (!skel || !_numBoneInfos) {
		return;
	}
	delete[] _vertexBoneInfo; _vertexBoneInfo = nullptr;
	_vertexBoneInfo = new int[_numBoneInfos];
	for (int i = 0; i < _numBoneInfos; i++) {
		_vertexBoneInfo[i] = _skeleton->findJointIndex(_boneNames[_boneInfos[i]._joint]);
	}
}

void EMIModel::prepareForRender() {
	if (!_skeleton || !_vertexBoneInfo)
		return;

	// All that is done to a vertex for each of its bones: out of the bind pose,
	// and then to where the joint is now. As a single 3x4 matrix per joint it's
	// a fraction of the work.
	Common::Array<SkinMatrix> skin;
	skin.resize(_skeleton->_numJoints);
	for (int j = 0; j < _skeleton->_numJoints; j++) {
		const float *f = _skeleton->_joints[j]._finalMatrix.getData();
		const float *b = _skeleton->_joints[j]._absMatrix.getData();
		float *s = skin[j].m;
		for (int r = 0; r < 12; r += 4) {
			for (int c = 0; c < 3; c++)
				s[r + c] = f[r] * b[c * 4] + f[r + 1] * b[c * 4 + 1] + f[r + 2] * b[c * 4 + 2];
			s[r + 3] = f[r + 3] - (s[r] * b[3] + s[r + 1] * b[7] + s[r + 2] * b[11]);
		}
	}

	for (int i = 0; i < _numVertices; i++) {
		_drawVertices[i].set(0.0f, 0.0f, 0.0f);
		_drawNormals[i].set(0.0f, 0.0f, 0.0f);
	}

	// The bones of each vertex are together, the first one has _incFac
	int boneVert = -1;
	for (int i = 0; i < _numBoneInfos;) {
		if (_boneInfos[i]._incFac == 1) {
			boneVert++;
		}

		const float *v = _vertices[boneVert].getData();
		const float *n = _normals[boneVert].getData();
		const float x = v[0], y = v[1], z = v[2];
		const float nx = n[0], ny = n[1], nz = n[2];
		float px = 0.0f, py = 0.0f, pz = 0.0f;
		float qx = 0.0f, qy = 0.0f, qz = 0.0f;
		do {
			const float *m = skin[_vertexBoneInfo[i]].m;
			const float w = _boneInfos[i]._weight;
			px += (m[0] * x + m[1] * y + m[2] * z + m[3]) * w;
			py += (m[4] * x + m[5] * y + m[6] * z + m[7]) * w;
			pz += (m[8] * x + m[9] * y + m[10] * z + m[11]) * w;
			qx += (m[0] * nx + m[1] * ny + m[2] * nz) * w;
			qy += (m[4] * nx + m[5] * ny + m[6] * nz) * w;
			qz += (m[8] * nx + m[9] * ny + m[10] * nz) * w;
			i++;
		} while (i < _numBoneInfos && _boneInfos[i]._incFac != 1);

		_drawVertices[boneVert].set(px, py, pz);
		_drawNormals[boneVert].set(qx, qy, qz);
	}

	for (int i = 0; i < _numVertices; i++) {
		_drawNormals[i].normalize();
	}

	g_driver->updateEMIModel(this);
}

void EMIModel::prepareTextures() {
	_mats = new Material*[_numTextures];
	for (uint32 i = 0; i < _numTextures; i++) {
		_mats[i] = _costume->loadMaterial(_texNames[i], false);
	}
}

void EMIModel::draw() {
	prepareForRender();

	Actor *actor = _costume->getOwner();
	Math::Matrix4 modelToWorld = actor->getFinalMatrix();

	if (!actor->isInOverworld()) {
		Math::AABB bounds = calculateWorldBounds(modelToWorld);
		if (bounds.isValid() && !g_grim->getCurrSet()->getFrustum().isInside(bounds))
			return;
	}

	if (!g_driver->supportsShaders()) {
		// If shaders are not available, we calculate lighting in software.
		Actor::LightMode lightMode = actor->getLightMode();
		if (lightMode != Actor::LightNone) {
			if (lightMode != Actor::LightStatic)
				_lightingDirty = true;

			if (_lightingDirty) {
				updateLighting(modelToWorld);
				_lightingDirty = false;
			}
		}
	} else {
		if (actor->getLightMode() == Actor::LightNone) {
			g_driver->disableLights();
		}
	}
	// We will need to add a call to the skeleton, to get the modified vertices, but for now,
	// I'll be happy with just static drawing
	for (uint32 i = 0; i < _numFaces; i++) {
		setTex(_faces[i]._texID);
		g_driver->drawEMIModelFace(this, &_faces[i]);
	}

	if (g_driver->supportsShaders() && actor->getLightMode() == Actor::LightNone) {
		g_driver->enableLights();
	}
}

void EMIModel::updateLighting(const Math::Matrix4 &modelToWorld) {
	// Current lighting implementation mimics the NormDyn mode of the original game, even if
	// FastDyn is requested. We assume that FastDyn mode was used only for the purpose of
	// performance optimization, but NormDyn mode is visually superior in all cases.


	Common::Array<ActiveLight> activeLights;
	bool hasAmbient = false;

	Actor *actor = _costume->getOwner();

	{ auto &rfRange326 = g_grim->getCurrSet()->getLights(actor->isInOverworld()); for (auto rfIt326 = rfRange326.begin(), rfEnd326 = rfRange326.end(); rfIt326 != rfEnd326; ++rfIt326) {
		Light *l = *rfIt326;
		if (l->_enabled) {
			ActiveLight a;
			a.type = l->_type;
			a.color[0] = l->_color.getRed() / 255.0f * l->_intensity;
			a.color[1] = l->_color.getGreen() / 255.0f * l->_intensity;
			a.color[2] = l->_color.getBlue() / 255.0f * l->_intensity;
			for (int k = 0; k < 3; k++) {
				a.pos[k] = l->_pos.getData()[k];
				a.dir[k] = l->_dir.getData()[k];
			}
			a.falloffNear = l->_falloffNear;
			a.falloffNearSq = l->_falloffNear * l->_falloffNear;
			a.falloffFarSq = l->_falloffFar * l->_falloffFar;
			a.falloffScale = l->_falloffFar != l->_falloffNear ? 1.0f / (l->_falloffFar - l->_falloffNear) : 0.0f;
			a.umbra = l->_umbraangle;
			a.penumbra = l->_penumbraangle;
			a.penumbraScale = l->_penumbraangle != l->_umbraangle ? 1.0f / (l->_penumbraangle - l->_umbraangle) : 0.0f;
			activeLights.push_back(a);
			if (l->_type == Light::Ambient)
				hasAmbient = true;
		}
	} }

	const float *m = modelToWorld.getData();
	const int numLights = (int)activeLights.size();

	for (int i = 0; i < _numVertices; i++) {
		const float *v = _drawVertices[i].getData();
		const float *n = _drawNormals[i].getData();
		const float x = m[0] * v[0] + m[1] * v[1] + m[2] * v[2] + m[3];
		const float y = m[4] * v[0] + m[5] * v[1] + m[6] * v[2] + m[7];
		const float z = m[8] * v[0] + m[9] * v[1] + m[10] * v[2] + m[11];
		const float nx = m[0] * n[0] + m[1] * n[1] + m[2] * n[2];
		const float ny = m[4] * n[0] + m[5] * n[1] + m[6] * n[2];
		const float nz = m[8] * n[0] + m[9] * n[1] + m[10] * n[2];

		// If the set does not specify an ambient light, a default ambient light is used
		// instead. The effect of this is visible for example in the set gmi.
		float r = hasAmbient ? 0.0f : 0.5f;
		float g = r, b = r;

		for (int j = 0; j < numLights; ++j) {
			const ActiveLight &l = activeLights[j];
			float shade = 1.0f;

			if (l.type != Light::Ambient) {
				// Direction of incident light
				float dx = l.dir[0], dy = l.dir[1], dz = l.dir[2];

				if (l.type != Light::Direct) {
					dx = l.pos[0] - x;
					dy = l.pos[1] - y;
					dz = l.pos[2] - z;
					const float distSq = dx * dx + dy * dy + dz * dz;
					if (distSq > l.falloffFarSq)
						continue;

					const float dist = sqrtf(distSq);
					if (dist > 0.0f) {
						const float inv = 1.0f / dist;
						dx *= inv;
						dy *= inv;
						dz *= inv;
					}

					if (distSq > l.falloffNearSq)
						shade = 1.0f - (dist - l.falloffNear) * l.falloffScale;
				}

				const float dot = nx * dx + ny * dy + nz * dz;
				if (dot <= 0.0f)
					continue;

				if (l.type == Light::Spot) {
					const float cosAngle = l.dir[0] * dx + l.dir[1] * dy + l.dir[2] * dz;
					if (cosAngle < 0.0f)
						continue;

					const float angle = acosf(MIN(cosAngle, 1.0f));
					if (angle > l.penumbra)
						continue;

					if (angle > l.umbra)
						shade *= 1.0f - (angle - l.umbra) * l.penumbraScale;
				}

				shade *= dot;
			}

			r += l.color[0] * shade;
			g += l.color[1] * shade;
			b += l.color[2] * shade;
		}

		const float max = MAX(MAX(r, g), b);
		if (max > 1.0f) {
			const float inv = 1.0f / max;
			r *= inv;
			g *= inv;
			b *= inv;
		}
		_lighting[i].set(r, g, b);
	}
}

void EMIModel::getBoundingBox(int *x1, int *y1, int *x2, int *y2) const {
	int winX1, winY1, winX2, winY2;
	g_driver->getScreenBoundingBox(this, &winX1, &winY1, &winX2, &winY2);
	if (winX1 != -1 && winY1 != -1 && winX2 != -1 && winY2 != -1) {
		*x1 = MIN(*x1, winX1);
		*y1 = MIN(*y1, winY1);
		*x2 = MAX(*x2, winX2);
		*y2 = MAX(*y2, winY2);
	}
}

Math::AABB EMIModel::calculateWorldBounds(const Math::Matrix4 &matrix) const {
	Math::AABB bounds;
	for (int i = 0; i < _numVertices; i++) {
		bounds.expand(_drawVertices[i]);
	}
	bounds.transform(matrix);
	return bounds;
}

EMIModel::EMIModel(const Common::String &filename, Common::SeekableReadStream *data, EMICostume *costume) :
		_fname(filename), _costume(costume) {
	_meshAlphaMode = Actor::AlphaOff;
	_meshAlpha = 1.0;
	_numVertices = 0;
	_vertices = nullptr;
	_drawVertices = nullptr;
	_normals = nullptr;
	_drawNormals = nullptr;
	_colorMap = nullptr;
	_texVerts = nullptr;
	_numFaces = 0;
	_faces = nullptr;
	_numTextures = 0;
	_texNames = nullptr;
	_mats = nullptr;
	_numBones = 0;
	_boneInfos = nullptr;
	_numBoneInfos = 0;
	_vertexBoneInfo = nullptr;
	_skeleton = nullptr;
	_radius = 0;
	_center = new Math::Vector3d();
	_boxData = new Math::Vector3d();
	_boxData2 = new Math::Vector3d();
	_numTexSets = 0;
	_setType = 0;
	_boneNames = nullptr;
	_lighting = nullptr;
	_lightingDirty = true;
	_texFlags = nullptr;

	loadMesh(data);
	g_driver->createEMIModel(this);
}

EMIModel::~EMIModel() {
	g_driver->destroyEMIModel(this);

	delete[] _vertices;
	delete[] _drawVertices;
	delete[] _normals;
	delete[] _drawNormals;
	delete[] _colorMap;
	delete[] _texVerts;
	delete[] _faces;
	delete[] _texNames;
	delete[] _mats;
	delete[] _boneInfos;
	delete[] _vertexBoneInfo;
	delete[] _boneNames;
	delete[] _lighting;
	delete[] _texFlags;
	delete _center;
	delete _boxData;
	delete _boxData2;
}

} // end of namespace Grim
