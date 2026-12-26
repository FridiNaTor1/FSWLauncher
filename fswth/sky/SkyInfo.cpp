#include "fswth/sky/SkyInfo.h"

#include "fswth/effects/FScope.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/libraries/zero/ZeroVideo.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdio>

namespace fswth {

SKY_INFO skyInfo = {ZeroColor(0x00000000), 0.0f, 0.0f, 0.0f, FOG_LINEAR, 0.0f, false, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
        {0.0f, 0.0f, 0.0f, 0.0f}, false, 0.0f, 0.0f, ZeroColor(0x00000000), 0.0f, ZeroColor(0x00000000), 0.0f, 0.0f,
        ZeroColor(0x00000000), ZeroColor(0x00000000), {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
SKY_INFO skyOriginalInfo = {ZeroColor(0x00000000), 0.0f, 0.0f, 0.0f, FOG_LINEAR, 0.0f, false, 0.0f, 0.0f, 0.0f,
        0.0f, 0.0f, {0.0f, 0.0f, 0.0f, 0.0f}, false, 0.0f, 0.0f, ZeroColor(0x00000000), 0.0f, ZeroColor(0x00000000),
        0.0f, 0.0f, ZeroColor(0x00000000), ZeroColor(0x00000000), {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}, 0, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};

void SetTerrainVisibilityRange(float range) {
    ZeroCamera *camera = ZeroVideo::GetVideo()->GetCamera();
    camera->SetZoom(camera->viewport.fov, camera->viewport.nearPlane, range, camera->viewport.zoomFactor);
    skyInfo.visibilityRange = range;
}

void SetTerrainFogRange(float minR, float maxR) {
    ZeroVideo *video = ZeroVideo::GetVideo();
    video->OverrideState(ZERO_RENDERSTATE_FOGSTART, std::bit_cast<int>(minR));
    video->OverrideState(ZERO_RENDERSTATE_FOGEND, std::bit_cast<int>(maxR));
    skyInfo.fogStart = minR;
    skyInfo.fogEnd = maxR;
}

void SetTerrainFogType(FOG_TYPE fogType) {
    static const int modes[FOG_MAX] = {3, 1, 2};
    ZeroVideo::GetVideo()->OverrideState(ZERO_RENDERSTATE_FOGTABLEMODE,
            fogType >= FOG_LINEAR && fogType < FOG_MAX ? modes[fogType] : 0);
    skyInfo.fogType = fogType;
}

void SetTerrainFogDensity(float fogDensity) {
    ZeroVideo::GetVideo()->OverrideState(ZERO_RENDERSTATE_FOGDENSITY, std::bit_cast<int>(fogDensity));
    skyInfo.fogDensity = fogDensity;
}

void SetTerrainFogColor(ZeroColor color) {
    ZeroVideo::GetVideo()->OverrideState(ZERO_RENDERSTATE_FOGCOLOR, static_cast<int>(static_cast<uint32_t>(color)));
    skyInfo.fogColor = color;
}

void SetTerrainFogColorValue(ZeroColorValue color) {
    const auto channel = [](float v) { return static_cast<unsigned char>(std::lrint(v * 255.0f)); };
    SetTerrainFogColor(ZeroColor(channel(color.r), channel(color.g), channel(color.b), 255));
}

void GetTerrainVisibilityRange(float &range) {
    range = skyInfo.visibilityRange;
}

void GetTerrainFogRange(float &minR, float &maxR) {
    minR = skyInfo.fogStart;
    maxR = skyInfo.fogEnd;
}

void GetTerrainFogColor(ZeroColor &color) {
    color = skyInfo.fogColor;
}

void GetTerrainFogColorValue(ZeroColorValue &color) {
    color = ZeroColorValue(skyInfo.fogColor);
    color.a = 1.0f;
}

static unsigned char NextChannel(FScope *fScope) {
    return static_cast<unsigned char>(std::clamp(fScope->NextArgInteger(), 0, 255));
}

static ZeroColor NextColor(FScope *fScope) {
    const unsigned char r = NextChannel(fScope), g = NextChannel(fScope), b = NextChannel(fScope);
    return ZeroColor(r, g, b, 255);
}

void ProcessSkyInfo(FScope *fScope) {
    switch (fScope->nameCrc.crc) {
    case CRC("FogType").crc: skyInfo.fogType = static_cast<FOG_TYPE>(fScope->NextArgInteger()); break;
    case CRC("FogColor").crc: skyInfo.fogColor = NextColor(fScope); break;
    case CRC("FogDensity").crc: skyInfo.fogDensity = fScope->NextArgFloat(); break;
    case CRC("FogRange").crc:
        skyInfo.fogStart = fScope->NextArgFloat();
        skyInfo.fogEnd = fScope->NextArgFloat();
        break;
    case CRC("VisibilityRange").crc: skyInfo.visibilityRange = fScope->NextArgFloat(); break;
    case CRC("AmbientColor").crc: skyInfo.ambientColor = NextColor(fScope); break;
    case CRC("Enable").crc: skyInfo.skyFlags = fScope->NextArgInteger(); break;
    case CRC("Antialias").crc: skyInfo.antialias = fScope->NextArgInteger() != 0; break;
    case CRC("AntialiasFactor").crc: skyInfo.antialiasFactor = fScope->NextArgFloat(); break;
    case CRC("HeatShimmer").crc: skyInfo.heatShimmer = fScope->NextArgInteger() != 0; break;
    case CRC("HeatDistort").crc: skyInfo.heatDistort = fScope->NextArgFloat(); break;
    case CRC("HeatSpeed").crc: skyInfo.heatSpeed = fScope->NextArgFloat(); break;
    case CRC("HeatDist").crc: skyInfo.heatDist = fScope->NextArgFloat(); break;
    case CRC("HeatUVScale").crc:
        skyInfo.heatUScale = fScope->NextArgFloat();
        skyInfo.heatVScale = fScope->NextArgFloat();
        break;
    case CRC("HeatHeights").crc:
        for (float &height : skyInfo.heatHeights)
            height = fScope->NextArgFloat();
        break;
    case CRC("WindDirection").crc: skyInfo.windDirection = fScope->NextArgFloat(); break;
    case CRC("WindDirectionChangeSpeed").crc: skyInfo.windDirectionChangeSpeed = fScope->NextArgFloat(); break;
    case CRC("WindMinSpeed").crc: skyInfo.windMinSpeed = fScope->NextArgFloat(); break;
    case CRC("WindMaxSpeed").crc: skyInfo.windMaxSpeed = fScope->NextArgFloat(); break;
    case CRC("WindMaxAcceleration").crc: skyInfo.windMaxAcceleration = fScope->NextArgFloat(); break;
    case CRC("WindGustFrequency").crc: skyInfo.windGustFrequency = fScope->NextArgFloat(); break;
    }
}

void ProcessSunInfo(FScope *fScope) {
    switch (fScope->nameCrc.crc) {
    case CRC("Angle").crc: skyInfo.sunAngle = fScope->NextArgFloat() * DEG2RAD; break;
    case CRC("SunShadowScale").crc:
        skyInfo.sunShadowScale = std::clamp(fScope->NextArgFloat(), 0.0f, 1.0f);
        ZeroVideo::GetVideo()->SetInShadowScale(skyInfo.sunShadowScale);
        break;
    case CRC("Texture").crc:
        if (const char *name = fScope->NextArgString())
            std::snprintf(skyInfo.sunTextureName, sizeof(skyInfo.sunTextureName), "%s", name);
        break;
    case CRC("SunAmbient").crc: skyInfo.sunAmbient = NextColor(fScope); break;
    case CRC("Color").crc: skyInfo.sunColor = NextColor(fScope); break;
    case CRC("SunPosition").crc:
        skyInfo.sunAzimuth = fScope->NextArgFloat();
        skyInfo.sunElevation = fScope->NextArgFloat();
        break;
    }
}

}  // namespace fswth
