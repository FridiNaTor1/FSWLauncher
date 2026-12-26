#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"

namespace fswth {

enum FOG_TYPE : int {
    FOG_LINEAR, FOG_EXP, FOG_EXP2, FOG_MAX,
};

struct SKY_INFO {
    ZeroColor fogColor;
    float fogStart;
    float fogEnd;
    float fogDensity;
    FOG_TYPE fogType;
    float visibilityRange;
    bool heatShimmer;
    float heatDistort;
    float heatSpeed;
    float heatUScale;
    float heatVScale;
    float heatDist;
    float heatHeights[4];
    bool antialias;
    float antialiasFactor;
    float sunAngle;
    ZeroColor sunColor;
    float sunShadowScale;
    ZeroColor sunAmbient;
    float sunAzimuth;
    float sunElevation;
    ZeroColor ambientColor;
    ZeroColor skyColor;
    char sunTextureName[32];
    int skyFlags;
    float windDirection;
    float windDirectionChangeSpeed;
    float windMinSpeed;
    float windMaxSpeed;
    float windMaxAcceleration;
    float windGustFrequency;
};

void SetTerrainVisibilityRange(float range);
void SetTerrainFogRange(float minR, float maxR);
void SetTerrainFogType(FOG_TYPE fogType);
void SetTerrainFogDensity(float fogDensity);
void SetTerrainFogColor(ZeroColor);
void SetTerrainFogColorValue(ZeroColorValue);
void GetTerrainVisibilityRange(float &range);
void GetTerrainFogRange(float &minR, float &maxR);
void GetTerrainFogColor(ZeroColor &color);
void GetTerrainFogColorValue(ZeroColorValue &color);
void ProcessSkyInfo(FScope *fScope);
void SaveSkyInfo(ZeroFile &file);
void ProcessSunInfo(FScope *fScope);
void SaveSunInfo(ZeroFile &file);

extern SKY_INFO skyInfo;
extern SKY_INFO skyOriginalInfo;
inline const float METERS_PER_GRID = 8.0f;

}  // namespace fswth
