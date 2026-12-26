#include "fswth/sky/SkyFlat.h"

#include "fswth/effects/FScope.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"
#include "fswth/sky/SkyInfo.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

[[maybe_unused]] static ZeroRenderState g__renderStatesFF[9] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE,
        1), ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0), ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FILLMODE, 6914), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages[12] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages0FF[14] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 131072),
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages1FF[14] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 131072),
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 13),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 7), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__surfaceStages2FF[14] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 131072),
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 3),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
[[maybe_unused]] static ZeroRenderState g__normalStates[9] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 65793), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroRenderState g__glowStates[9] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 65793), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
[[maybe_unused]] static ZeroTextureStage g__pointStages[6] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
static int g__currentLayer;

static const VertexProgram g__vertexProgram = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_NONE},
        {SLOT_GROUND + 0, SLOT_GROUND + 1, SLOT_NONE, SLOT_NONE}, 0};
static const PixelProgram g__pixelProgram = {GPU_SHADER_ZERO, PIXEL_SKY_FLAT, 0};

CSkyFlatEnvironment::CSkyFlatEnvironment()
    : _lpMaterial(nullptr), _lpVertexShader(nullptr), _lpShader(nullptr), _info(), _bFixedFunction(false) {
    for (_SkyFlatLayer_t &layer : _info.layerInfo) {
        std::strcpy(layer.lpszTextureName, "M4_sky_flat");
        layer.offset.Set(0.0f, 0.0f);
        layer.speed.Set(0.5f, 0.5f);
    }
    _info.heightCenter = _info.heightEdge = 40.0f;
    _info.tileSize = 200.0f;
    _info.skyModulate = 1;
    _info.bFade = true;
    _info.fadeRange[0] = 250.0f;
    _info.fadeRange[1] = 1000.0f;
}

CSkyFlatEnvironment::~CSkyFlatEnvironment() {}

CSkyFlatEnvironment &CSkyFlatEnvironment::Get() {
    static CSkyFlatEnvironment unique;
    return unique;
}

void SkyFlat::Build() {
    CSkyFlatEnvironment &sky = CSkyFlatEnvironment::Get();
    _SkyFlatInfo_t *info = sky.getInfo();
    ZeroVideo *video = ZeroVideo::GetVideo();
    for (int i = 0; i < 2; i++) {
        info->textures[i] = video->UseSurface(CRC(info->layerInfo[i].lpszTextureName));
        info->layerInfo[i].mtx = GetIdentityMatrix();
    }
    auto *material = static_cast<XBCustomMaterial *>(
            video->CreateMaterial(ZeroMaterialDesc(CRC("flat"), AttribData(0x1208u), 0, info->textures, 2)));
    material->AttachShader(&g__vertexProgram, &g__pixelProgram, 0);
    material->SetStateGroup(ZeroStateGroup::Create(0x8, info->skyModulate ? g__glowStates : g__normalStates,
            g__surfaceStages, g__surfaceStages, g__pointStages, nullptr));
    sky.setMaterial(material);
    g__currentLayer = 0;
}

// The sheet of clouds: a square lattice around the eye, bent upwards or downwards to its edge. The original makes its
// corners anew for each picture; here they stand still and the matrix has the turn, the width and the bend.
static ZeroRenderDescriptor *g__lpSheet;
static int g__sheetFront, g__sheetSide;

static void MakeSheet(int front, int side) {
    if (g__lpSheet && g__sheetFront == front && g__sheetSide == side)
        return;
    if (g__lpSheet)
        g__lpSheet->Release();
    g__sheetFront = front, g__sheetSide = side;
    const int row = 2 * side + 1;
    g__lpSheet = new ZeroRenderDescriptor;
    g__lpSheet->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    g__lpSheet->vertexCount = static_cast<unsigned int>((2 * front + 1) * row);
    g__lpSheet->indexCount = 2 * front * 2 * side * 6;
    ZeroVertexRecord record;
    if (!g__lpSheet->Lock(0, record))
        return;
    for (int i = -front; i <= front; i++)
        for (int j = -side; j <= side; j++)
            record.AddVertexPos(static_cast<float>(i), static_cast<float>(i * i + j * j), static_cast<float>(j));
    unsigned short *index = record.indexArray;
    for (int i = 0; i < 2 * front; i++)
        for (int j = 0; j < 2 * side; j++) {
            const int n = i * row + j;
            for (int corner : {n, n + 1, n + row, n + row + 1, n + row, n + 1})
                *index++ = static_cast<unsigned short>(corner);
        }
    g__lpSheet->Unlock();
}

void SkyFlat::Close() {
    CSkyFlatEnvironment &sky = CSkyFlatEnvironment::Get();
    for (int i = 0; i < 2; i++) {
        if (sky.getInfo()->textures[i])
            sky.getInfo()->textures[i]->Release();
        sky.getInfo()->textures[i] = nullptr;
    }
    if (sky.getMaterial())
        sky.getMaterial()->Release();
    sky.setMaterial(nullptr);
    if (g__lpSheet)
        g__lpSheet->Release();
    g__lpSheet = nullptr;
}

void SkyFlat::Submit(ZeroCamera *lpCamera) {
    static float time = 0.0f;  // of a clock that nobody advances: the clouds stand still
    CSkyFlatEnvironment &sky = CSkyFlatEnvironment::Get();
    _SkyFlatInfo_t *info = sky.getInfo();
    XBVideo *video = XBVideo::GetVideo();
    const float farPlane = lpCamera->viewport.farPlane, width = farPlane / lpCamera->viewport.homScalex;
    const ZeroMatrix &view = lpCamera->GetWorldMatrixFast();
    float height = info->heightCenter;
    if (skyInfo.skyFlags & 0x200)
        height += view.posit___.y;
    float x = view.front___.x, z = view.front___.z;
    const float square = x * x + z * z;
    if (square <= 1e-4f)
        x = 0.0f, z = 1.0f;
    else
        x /= std::sqrt(square), z /= std::sqrt(square);
    const int front = std::max(static_cast<int>(std::lrint(farPlane / 128.0f)), 1);
    const int side = std::max(static_cast<int>(std::lrint(width / 128.0f)), 1);
    MakeSheet(front, side);
    const float ahead = farPlane / static_cast<float>(front), beside = width / static_cast<float>(side);
    const float bend = (info->heightEdge - info->heightCenter) / static_cast<float>(front * front);
    ZeroMatrix world(ZeroVector4(x * ahead, 0.0f, z * ahead, 0.0f), ZeroVector4(0.0f, bend, 0.0f, 0.0f),
            ZeroVector4(z * beside, 0.0f, -x * beside, 0.0f),
                    ZeroVector4(view.posit___.x, height, view.posit___.z, 1.0f));
    if (skyInfo.skyFlags & 0x1000)  // the mirror of the water
        world.up___.y = -world.up___.y, world.posit___.y = -world.posit___.y;
    const float scale = 1.0f / info->tileSize;
    for (int i = 0; i < 2; i++) {
        _SkyFlatLayer_t &layer = info->layerInfo[i];
        layer.offset.Set(std::fmod(layer.speed.u * time * scale + layer.offset.u, 1.0f),
                std::fmod(layer.speed.v * time * scale + layer.offset.v, 1.0f));
        video->SetCustom(SKY_FLAT_LAYER + i, ZeroVector4(layer.offset.u, layer.offset.v, scale, 0.0f));
    }
    const float from = info->bFade ? info->fadeRange[0] : 0.0f, to = info->bFade ? info->fadeRange[1] : 100000.0f;
    video->SetCustom(SKY_FLAT_FADE, ZeroVector4(1.0f / (to - from), -from / (to - from), 0.0f, 0.0f));
    video->SetMatrices(&world, 1);
    video->Render(*g__lpSheet, sky.getMaterial());
}

// Whether the clouds can lie before a thing: it is higher than they are
bool SkyFlat::IsBefore(const ZeroVector4 &sphere, const ZeroVector4 &eye, int nSkyFlags) {
    if (!(nSkyFlags & 4))
        return false;
    const _SkyFlatInfo_t &info = *CSkyFlatEnvironment::Get().getInfo();
    const float height = nSkyFlags & 0x200 ? eye.y : 0.0f;
    return sphere.y + sphere.w > height + std::min(info.heightCenter, info.heightEdge);
}

void ProcessFlatInfo(FScope *fScope) {
    _SkyFlatInfo_t *info = CSkyFlatEnvironment::Get().getInfo();
    switch (fScope->nameCrc.crc) {
    case CRC("Texture").crc:
        if (const char *name = fScope->NextArgString(); name && g__currentLayer < 2) {
            const char *dot = std::strchr(name, '.');
            std::snprintf(info->layerInfo[g__currentLayer].lpszTextureName, sizeof(info->layerInfo[0].lpszTextureName),
                    "%.*s", static_cast<int>(dot ? dot - name : std::strlen(name)), name);
        }
        g__currentLayer++;
        break;
    case CRC("TextureSpeed").crc: {
        const float u = fScope->NextArgFloat(), v = fScope->NextArgFloat();
        if (g__currentLayer >= 1 && g__currentLayer <= 2)
            info->layerInfo[g__currentLayer - 1].speed.Set(u, v);
        break;
    }
    case CRC("Modulate").crc: info->skyModulate = fScope->NextArgInteger(); break;
    case CRC("FadeEnable").crc: info->bFade = fScope->NextArgInteger() != 0; break;
    case CRC("FadeRange").crc:
        info->fadeRange[0] = fScope->NextArgFloat();
        info->fadeRange[1] = fScope->NextArgFloat();
        break;
    case CRC("Height").crc: {
        const bool one = fScope->GetArgCount() == 1;
        info->heightCenter = fScope->NextArgFloat();
        info->heightEdge = one ? info->heightCenter : fScope->NextArgFloat();
        break;
    }
    case CRC("TileSize").crc: info->tileSize = fScope->NextArgFloat(); break;
    case CRC("Color").crc: {
        unsigned char c[4];
        for (unsigned char &channel : c)
            channel = static_cast<unsigned char>(std::clamp(fScope->NextArgInteger(), 0, 255));
        skyInfo.skyColor = ZeroColor(c[0], c[1], c[2], c[3]);
        break;
    }
    }
}

void SaveFlatInfo(ZeroFile &file) {
    UNPORTED("SaveFlatInfo");  // no caller in the original
}

_SkyFlatInfo_t *CSkyFlatEnvironment::getInfo() {
    return &_info;  // inlined
}

XBCustomMaterial *CSkyFlatEnvironment::getMaterial() {
    return _lpMaterial;  // inlined
}

XBVertexShader *CSkyFlatEnvironment::getVertexShader() {
    return _lpVertexShader;  // inlined
}

XBShader *CSkyFlatEnvironment::getShader() {
    return _lpShader;  // inlined
}

void CSkyFlatEnvironment::setMaterial(XBCustomMaterial *value) {
    _lpMaterial = value;  // inlined
}

void CSkyFlatEnvironment::setVertexShader(XBVertexShader *value) {
    _lpVertexShader = value;  // inlined
}

void CSkyFlatEnvironment::setShader(XBShader *value) {
    _lpShader = value;  // inlined
}

void CSkyFlatEnvironment::setFixedFunction(bool value) {
    _bFixedFunction = value;  // inlined
}

bool CSkyFlatEnvironment::useFixedFunction() {
    return _bFixedFunction;  // inlined
}

void SkyFlat::Init() {}

ZeroUV::ZeroUV(const float u, const float v) : u(u), v(v) {}  // inlined

ZeroUV::ZeroUV() {}

void ZeroUV::Set(float u_, float v_) {
    u = u_;  // inlined
    v = v_;
}

}  // namespace fswth
