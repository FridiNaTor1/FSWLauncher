#include "fswth/sky/SkyHorizon.h"

#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/effects/CParticleStorm.h"
#include "fswth/effects/CScreenBloom.h"
#include "fswth/effects/CVoxel.h"
#include "fswth/effects/CWater.h"
#include "fswth/effects/FScope.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/sky/ProcessConfig.h"
#include "fswth/sky/SkyDome.h"
#include "fswth/sky/SkyFlat.h"
#include "fswth/sky/SkyInfo.h"
#include "fswth/sky/SkyPlanet.h"

#include <cmath>
#include <cstdio>
#include <cstring>

namespace fswth {

ZeroRttiInfo ZeroLight::rtti("ZeroLight");
static ZeroRenderState renderStates[9] = {ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1),
        ZeroRenderState(ZERO_RENDERSTATE_SRCBLEND, 770), ZeroRenderState(ZERO_RENDERSTATE_DESTBLEND, 771),
        ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0), ZeroRenderState(ZERO_RENDERSTATE_LIGHTING, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage surfaceStages[14] = {
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXTURETRANSFORMFLAGS, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_TEXCOORDINDEX, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 1),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG1, 0),
    ZeroTextureStage(ZERO_TEXTURESTAGE_COLORARG2, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_COLOROP, 4),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG1, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAARG2, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAOP, 4), ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 2), ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 2),
    ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};
char envBitmapName[32];
ZeroSurface *envTexture;
ZeroLight *Sun_Light;
static ZeroMaterial *sunMaterial;
static ZeroSurface *sunTexture;
char skyName[16];
ZeroVector3 Sun_Vector = ZeroVector3(0.0f, 0.0f, 0.0f);

void Init_Sky() {
    skyInfo.sunAngle = 3.1415927f;
    skyInfo.fogStart = 50.0f;
    skyInfo.fogEnd = 200.0f;
    skyInfo.visibilityRange = 500.0f;
    skyInfo.fogDensity = 0.03f;
    skyInfo.fogType = FOG_EXP;
    skyInfo.fogColor = ZeroColor(100, 80, 55, 255);
    skyInfo.sunColor = ZeroColor(0x80, 0x80, 0x80, 255);
    skyInfo.skyColor = ZeroColor(0x80, 0x80, 0x80, 255);
    skyInfo.ambientColor = ZeroColor(0x1e, 0x1e, 0x1e, 255);
    skyInfo.antialias = false;
    skyInfo.antialiasFactor = 0.15f;
    skyInfo.heatShimmer = true;
    skyInfo.heatDistort = 5.0f;
    skyInfo.heatSpeed = 0.3f;
    skyInfo.heatUScale = 1.5f;
    skyInfo.heatVScale = 0.5f;
    skyInfo.heatDist = 26.0f;
    static const float heights[4] = {0.0f, 0.3f, 0.5f, 2.0f};
    std::memcpy(skyInfo.heatHeights, heights, sizeof(heights));
    skyInfo.windDirection = 0.0f;
    skyInfo.windDirectionChangeSpeed = 0.1f;
    skyInfo.windMinSpeed = 0.0f;
    skyInfo.windMaxSpeed = 2.0f;
    skyInfo.windMaxAcceleration = 0.1f;
    skyInfo.windGustFrequency = 15.0f;
    envBitmapName[0] = '\0';
    envTexture = nullptr;
    sunMaterial = nullptr;
    CSkyDomeEnvironment::Get().patchScatterObjects();
    skyInfo.skyFlags = 1;
}

void Build_Sky() {
    ZeroVideo *video = ZeroVideo::GetVideo();
    const CRC sunName(skyInfo.sunTextureName);
    sunTexture = skyInfo.sunTextureName[0] ? video->UseSurface(sunName) : nullptr;
    sunMaterial = video->CreateMaterial(ZeroMaterialDesc(sunName, AttribData(0x30u), 0, &sunTexture, 1));
    sunMaterial->SetStateGroup(ZeroStateGroup::Create(0x30, renderStates, surfaceStages, nullptr, nullptr, nullptr));
    envTexture = envBitmapName[0] ? video->UseSurface(CRC(envBitmapName)) : nullptr;
    Sun_Vector = ZeroVector3(-std::sin(skyInfo.sunAngle), std::cos(skyInfo.sunAngle), 0.0f);
    if (Sun_Light) {
        Sun_Light->Release();
        Sun_Light = nullptr;
    }
    video->OverrideState(ZERO_RENDERSTATE_AMBIENT, static_cast<int>(static_cast<uint32_t>(skyInfo.ambientColor)));
    SetTerrainVisibilityRange(skyInfo.visibilityRange);
    SetTerrainFogRange(skyInfo.fogStart, skyInfo.fogEnd);
    SetTerrainFogColor(skyInfo.fogColor);
    SetTerrainFogDensity(skyInfo.fogDensity);
    SetTerrainFogType(skyInfo.fogType);
    skyOriginalInfo = skyInfo;
}

// The name of the file without its folders and its ending
static void SetSkyName(const char *name) {
    const char *base = name;
    for (const char *c = name; *c; c++)
        if (*c == '\\' || *c == '/')
            base = c + 1;
    const char *dot = std::strrchr(base, '.');
    std::snprintf(skyName, sizeof(skyName), "%.*s.sky", static_cast<int>(dot ? dot - base : std::strlen(base)), base);
}

void Import_Sky(const char *name) {
    SetSkyName(name);
}

const char *Import_SkyFile() {
    return nullptr;
}

void Export_Sky(const char *name) {
    SetSkyName(name);
}

const char *Export_SkyFile() {
    return nullptr;
}

static void ProcessSky(FScope *fScope) {
    switch (fScope->nameCrc.crc) {
    case CRC("SkyInfo").crc: ProcessScope(fScope, ProcessSkyInfo); break;
    case CRC("EnvTexture").crc:
        if (const char *name = fScope->NextArgString())
            std::snprintf(envBitmapName, sizeof(envBitmapName), "%s", name);
        break;
    case CRC("BloomInfo").crc: ProcessScope(fScope, ProcessBloomInfo); break;
    case 0x3898c08a: fScope->NextArgument(); break;  // not used any more
    case CRC("WaterInfo").crc: {
        XBWaterManager &water = XBWaterManager::Get();
        water.uninitElements();
        ProcessScope(fScope, ProcessWaterInfo);
        water.patchElements();
        water.patchShaders();
        break;
    }
    case CRC("MinnaertExp").crc: XBVideo::GetVideo()->RecalcMinnaertMap(fScope->NextArgFloat()); break;
    case CRC("VoxelInfo").crc: {
        XBVoxelManager &voxels = XBVoxelManager::Get();
        voxels.uninitVoxels();
        ProcessScope(fScope, ProcessVoxelInfo);
        voxels.patchVoxels();
        break;
    }
    case CRC("SunInfo").crc: ProcessScope(fScope, ProcessSunInfo); break;
    case CRC("ParticleStormInfo").crc: ProcessScope(fScope, ProcessParticleStormInfo); break;
    case CRC("ScatterInfo").crc: ProcessScope(fScope, ProcessScatterInfo); break;
    case CRC("PlanetInfo").crc: ProcessScope(fScope, ProcessPlanetInfo); break;
    case CRC("DomeInfo").crc: ProcessScope(fScope, ProcessDomeInfo); break;
    case CRC("FlatInfo").crc: ProcessScope(fScope, ProcessFlatInfo); break;
    }
}

void Load_Sky(const char *name) {
    SetSkyName(name);
    CSkyDomeEnvironment::Get().patchScatterObjects();
    ProcessConfig(name, ProcessSky, true);
    SkyFlat::Build();
    SkyDome::Build();
    SkyPlanet::Build();
}

const char *Load_SkyFile() {
    return nullptr;
}

template<typename T> static void Drop(T *&object) {
    if (object)
        object->Release();
    object = nullptr;
}

void Close_Sky() {
    Drop(Sun_Light);
    SkyFlat::Close();
    SkyDome::Close();
    SkyPlanet::Close();
    Drop(sunTexture);
    Drop(sunMaterial);
    Drop(envTexture);
}

void Draw_Sky(bool bOnlyGlow) {
    ZeroCamera *camera = ZeroVideo::GetVideo()->GetCamera();
    const float farPlane = camera->viewport.farPlane;
    if (!(skyInfo.skyFlags & 0x2000))
        SetTerrainVisibilityRange(1500.0f);
    if (skyInfo.skyFlags & 1)
        SkyDome::Submit(camera, bOnlyGlow);
    if (skyInfo.skyFlags & 0x800)
        SkyPlanet::Submit(camera);
    if (skyInfo.skyFlags & 4)
        SkyFlat::Submit(camera);
    SetTerrainVisibilityRange(farPlane);
}

bool ZeroLight::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroObject::IsTypeID(idcrc);  // inlined
}

CRC ZeroLight::GetTypeID() const {
    return rtti.GetTypeID();  // inlined
}

CRC ZeroLight::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

ZeroLight::ZeroLight(const ZeroLightDescriptor &desc) : desc(desc) {}  // inlined

ZeroUnknown *ZeroLight::CreateClone() {
    return new ZeroLight(*this);  // inlined
}

void ZeroLight::PostProcess(ZeroBaseNode *) {}  // inlined

void ZeroLight::SetProperties(const ZeroLightDescriptor &value) {
    desc = value;  // inlined
}

void ZeroLight::SetProperties() {}  // inlined

const ZeroLightDescriptor &ZeroLight::GetProperties() const {
    return desc;  // inlined
}

void ZeroLight::SetEnable(bool) {}  // inlined

bool ZeroLight::GetEnable() {
    return false;  // inlined
}

void ZeroLight::SetActive(ZeroVideo *, bool) {}  // inlined

void ZeroLight::SetActive(bool) {}  // inlined

bool ZeroLight::GetActive() {
    return false;  // inlined
}

}  // namespace fswth
