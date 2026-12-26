#include "fswth/sky/SkyPlanet.h"

#include "fswth/effects/FScope.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"
#include "fswth/sky/SkyInfo.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

[[maybe_unused]] static ZeroRenderState g__renderStates[11] = {ZeroRenderState(ZERO_RENDERSTATE_TEXTUREFACTOR, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 1),
        ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 2304),
        ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 1), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_NORMALIZENORMALS, 1), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages0[7] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages1[7] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages2[7] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages3[6] = {ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 0),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__defaultSurfaceStages[3] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};

static const VertexProgram g__vertexProgram = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_NONE},
        {SLOT_UV + 0, SLOT_UV + 1, SLOT_NONE, SLOT_NONE}, 0};
static const PixelProgram g__pixelProgram = {GPU_SHADER_ZERO, PIXEL_SKY_PLANET, 0};

CSkyPlanetEnvironment::CSkyPlanetEnvironment()
    : _lpszTextureNames(), _azim(0.0f), _elev(0.0f), _pitch(0.0f), _yaw(0.0f), _roll(0.0f), _angularSize(0.0f),
      _lpObj(nullptr), _lpMesh(nullptr), _lpVertexShader(nullptr), _lpShader(nullptr), _lpMaterial(nullptr),
      _lpDesc(nullptr) {}

CSkyPlanetEnvironment::~CSkyPlanetEnvironment() {}

CSkyPlanetEnvironment &CSkyPlanetEnvironment::Get() {
    static CSkyPlanetEnvironment unique;
    return unique;
}

// A sphere: 17 rows of 33 corners
static void FillSphere(ZeroRenderDescriptor *lpDesc) {
    ZeroVertexRecord record;
    if (!lpDesc->Lock(0, record))
        return;
    for (int i = 0; i < 17; i++) {
        const float v = static_cast<float>(i) / 16.0f, row = v * 3.1415927f;
        for (int j = 0; j < 33; j++) {
            const float u = static_cast<float>(j) / 32.0f, column = u * 6.2831855f;
            record.AddVertexPos(std::sin(column) * std::sin(row), std::cos(row), std::cos(column) * std::sin(row));
            record.AddVertexUVCompressed(0, u, v);
            record.AddVertexUVCompressed(1, u, v);
        }
    }
    unsigned short *index = record.indexArray;
    const auto triangle = [&index](int a, int b, int c) {
        *index++ = static_cast<unsigned short>(a);
        *index++ = static_cast<unsigned short>(b);
        *index++ = static_cast<unsigned short>(c);
    };
    for (int j = 0; j < 32; j++)  // the original's cap has no size: all three corners are the pole
        triangle(j, j + 1, j + 2);
    for (int i = 1; i < 15; i++)
        for (int j = 0; j < 32; j++) {
            const int n = i * 33 + j;
            triangle(n, n + 33, n + 1);
            triangle(n + 1, n + 33, n + 34);
        }
    for (int j = 0; j < 32; j++)
        triangle(15 * 33 + j + 1, 15 * 33 + j, 16 * 33);
    lpDesc->Unlock();
}

void SkyPlanet::Build() {
    CSkyPlanetEnvironment &sky = CSkyPlanetEnvironment::Get();
    ZeroVideo *video = ZeroVideo::GetVideo();
    ZeroSurface *textures[2];
    for (unsigned int i = 0; i < 2; i++)
        textures[i] = sky.getTextureName(i)[0] ? video->UseSurface(CRC(sky.getTextureName(i))) : nullptr;
    auto *material = static_cast<XBCustomMaterial *>(
            video->CreateMaterial(ZeroMaterialDesc(CRC("planet"), AttribData(0x1208u), 0, textures, 2)));
    for (ZeroSurface *texture : textures)
        if (texture)
            texture->Release();
    material->AttachShader(&g__vertexProgram, &g__pixelProgram, 0x1000210);
    material->SetStateGroup(ZeroStateGroup::Create(0x8, g__renderStates, g__surfaceStages0, g__surfaceStages1, nullptr,
            nullptr));
    sky.setMaterial(material);
    auto *object = new ZeroObject;
    auto *mesh = new ZeroMesh;
    auto *desc = new ZeroRenderDescriptor;
    desc->format = 0x1000210;
    desc->_Codec = 0x50001;
    desc->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    desc->vertexCount = 17 * 33;
    desc->indexCount = 0xb40;
    FillSphere(desc);
    mesh->AttachPrimitive(material, desc);
    object->AttachMesh(mesh);
    material->Release();
    desc->Release();
    mesh->Release();
    sky.setDescriptor(desc);
    sky.setMesh(mesh);
    if (sky.getObject())
        sky.getObject()->Release();
    sky.setObject(object);
}

void SkyPlanet::Close() {
    CSkyPlanetEnvironment &sky = CSkyPlanetEnvironment::Get();
    if (sky.getObject())
        sky.getObject()->Release();
    sky.setObject(nullptr);
}

void SkyPlanet::Submit(ZeroCamera *lpCamera) {
    CSkyPlanetEnvironment &sky = CSkyPlanetEnvironment::Get();
    const float size = sky.getAngularSize() * lpCamera->viewport.farPlane;
    ZeroMatrix local = GetIdentityMatrix();
    for (int i = 0; i < 3; i++)
        local[i][i] = size;
    const float down = 1.5707964f - sky.getElev();
    const ZeroVector3 way(std::cos(sky.getAzim()) * std::sin(down), std::cos(down),
            std::sin(sky.getAzim()) * std::sin(down));
    const ZeroVector4 &eye = lpCamera->GetWorldMatrixFast().posit___;
    local.posit___ = ZeroVector4(eye.x + way.x * skyInfo.visibilityRange, eye.y + way.y * skyInfo.visibilityRange,
            eye.z + way.z * skyInfo.visibilityRange, 1.0f);
    if (skyInfo.skyFlags & 0x1000)  // the mirror of the water
        local.up___.y = -local.up___.y;
    sky.getObject()->SetLocalMatrix(local);
    sky.getObject()->UpdateWorldMatrix(true);
    sky.getObject()->Render(4);
}

void ProcessPlanetInfo(FScope *fScope) {
    CSkyPlanetEnvironment &sky = CSkyPlanetEnvironment::Get();
    switch (fScope->nameCrc.crc) {
    case CRC("Texture").crc:
        for (unsigned int i = 0; i < 3; i++)
            if (const char *name = fScope->NextArgString()) {
                char cut[256];
                const char *dot = std::strchr(name, '.');
                std::snprintf(cut, sizeof(cut), "%.*s", static_cast<int>(dot ? dot - name : std::strlen(name)), name);
                sky.setTextureName(cut, i);
            }
        break;
    case CRC("Position").crc:
        sky.setAzim(fScope->NextArgFloat() * DEG2RAD);
        sky.setElev(fScope->NextArgFloat() * DEG2RAD);
        break;
    case CRC("Size").crc: sky.setAngularSize(fScope->NextArgFloat() * DEG2RAD); break;
    case CRC("Rotation").crc:
        sky.setPitch(fScope->NextArgFloat() * DEG2RAD);
        sky.setYaw(fScope->NextArgFloat() * DEG2RAD);
        sky.setRoll(fScope->NextArgFloat() * DEG2RAD);
        break;
    case CRC("Enable").crc:
        if (fScope->NextArgInteger())
            skyInfo.skyFlags |= 0x800;
        else
            skyInfo.skyFlags &= ~0x800;
        break;
    }
}

void SavePlanetInfo(ZeroFile &file) {
    UNPORTED("SavePlanetInfo");  // no caller in the original
}

char *CSkyPlanetEnvironment::getTextureName(unsigned int n) {
    return _lpszTextureNames[n];  // inlined
}

float CSkyPlanetEnvironment::getAzim() {
    return _azim;  // inlined
}

void CSkyPlanetEnvironment::setAzim(float value) {
    _azim = value;  // inlined
}

float CSkyPlanetEnvironment::getElev() {
    return _elev;  // inlined
}

void CSkyPlanetEnvironment::setElev(float value) {
    _elev = value;  // inlined
}

float CSkyPlanetEnvironment::getPitch() {
    return _pitch;  // inlined
}

void CSkyPlanetEnvironment::setPitch(float value) {
    _pitch = value;  // inlined
}

float CSkyPlanetEnvironment::getYaw() {
    return _yaw;  // inlined
}

void CSkyPlanetEnvironment::setYaw(float value) {
    _yaw = value;  // inlined
}

float CSkyPlanetEnvironment::getRoll() {
    return _roll;  // inlined
}

void CSkyPlanetEnvironment::setRoll(float value) {
    _roll = value;  // inlined
}

float CSkyPlanetEnvironment::getAngularSize() {
    return _angularSize;  // inlined
}

void CSkyPlanetEnvironment::setAngularSize(float value) {
    _angularSize = value;  // inlined
}

ZeroMesh *CSkyPlanetEnvironment::getMesh() {
    return _lpMesh;  // inlined
}

void CSkyPlanetEnvironment::setMesh(ZeroMesh *value) {
    _lpMesh = value;  // inlined
}

XBVertexShader *CSkyPlanetEnvironment::getVertexShader() {
    return _lpVertexShader;  // inlined
}

void CSkyPlanetEnvironment::setVertexShader(XBVertexShader *value) {
    _lpVertexShader = value;  // inlined
}

XBShader *CSkyPlanetEnvironment::getShader() {
    return _lpShader;  // inlined
}

void CSkyPlanetEnvironment::setShader(XBShader *value) {
    _lpShader = value;  // inlined
}

XBCustomMaterial *CSkyPlanetEnvironment::getMaterial() {
    return _lpMaterial;  // inlined
}

void CSkyPlanetEnvironment::setMaterial(XBCustomMaterial *value) {
    _lpMaterial = value;  // inlined
}

ZeroRenderDescriptor *CSkyPlanetEnvironment::getDescriptor() {
    return _lpDesc;  // inlined
}

void CSkyPlanetEnvironment::setDescriptor(ZeroRenderDescriptor *value) {
    _lpDesc = value;  // inlined
}

ZeroObject *CSkyPlanetEnvironment::getObject() {
    return _lpObj;  // inlined
}

void CSkyPlanetEnvironment::setObject(ZeroObject *value) {
    _lpObj = value;  // inlined
}

void CSkyPlanetEnvironment::setTextureName(const char *name, unsigned int n) {
    setString(_lpszTextureNames[n], name, 32);  // inlined
}

void SkyPlanet::Init() {}

void CSkyPlanetEnvironment::setString(char *lpszDest, const char *lpszSrc, unsigned int len) {
    std::snprintf(lpszDest, len + 1, "%.*s", static_cast<int>(len), lpszSrc);
}

}  // namespace fswth
