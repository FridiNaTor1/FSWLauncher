#include "fswth/ui/UIConfig.h"

#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/runtime/unported.h"

namespace fswth {

int s_UIOpt = 8361;
bool s_bShowArrow = true;
float s_Size = 2.0f;
float s_MinHorizSpeed = 0.5f;
float s_HorizSpeedFactor = 4.0f;
float s_MinVertSpeed = 0.5f;
float s_VertSpeedFactor = 2.0f;
float s_MaxCursorDist = 50.0f;
float s_MaxFloodfillDist = 15.0f;
float s_OutOfSightDist = 2.5f;
float s_DeadOrInjuredRadius = 2.0f;
float s_CursorInteractDist = 1.5f;
float s_MinCamDist = 1.0f;
float s_CursorBoundary = 0.8f;
float s_CursorFactor = 1.0f;
float s_CursorMaxPush = 6.0f;
float s_OffscreenBoundary = 0.8f;
float s_StickyCursorScale = 0.5f;
float s_CursorWidth = 0.5f;
float s_CursorRotSpeed = 9.0f;
float s_CursorFadeInSpeed = 2.0f;
float s_CursorFadeOutSpeed = 2.0f;
float s_CursorInactiveAlpha = 0.3f;
float s_CursorTrailDecay = 10.0f;
float s_CursorForwardDist = 5.0f;
float s_CursorZoomForwardDist = 10.0f;
float s_ArrowWidth = 2.0f;
float s_ArrowHeight = 2.0f;
float s_ArrowHoverDist = 0.5f;
float s_LeaveBehindWidth = 1.0f;
float s_LeaveBehindHeight = 1.25f;
float s_LiveMarkWidth = 1.0f;
float s_LiveMarkHeight = 1.0f;
float s_IconWidth = 0.25f;
float s_IconHeight = 0.25f;
float s_IconXOffset = 0.25f;
float s_IconYOffset = 0.25f;
float s_IconHysteresis = 0.25f;
int s_FadeInSpeed = 10;
int s_FadeOutSpeed = 10;
float s_IconCornerX = 0.6f;
float s_IconCornerY = 0.75f;
float s_MeshIconSize = 3.0f;
float s_MeshIconFadeSpeed = 2.0f;
int s_TeamTextPosX = 550;
int s_TeamTextPosY = 400;
float s_UIMsgDur = 8.0f;
float s_UIMsgFadeSpeed = 0.25f;
int s_UIMsgPosX = 70;
int s_UIMsgPosY = 50;
float s_TargetWidth = 0.3f;
float s_TargetHeight = 0.3f;
float s_MinTargetSize = 0.2f;
float s_CrosshairHeight = 0.1f;
float s_CrosshairSpeed = 1.0f;
float s_TargetDist = 50.0f;
float s_TargetImageSize = 1.0f;
float s_TargetBottomLimit = 0.95f;
float s_TargetRenderDist = 7.0f;
float s_MiniTargScale = 0.7f;
float s_MiniTargPosRatio = 0.5f;
float s_MiniTargCenterX = 0.5f;
float s_MiniTargCenterY = 0.7f;
float s_HUDFreeFireLockTime = 0.5f;
float s_NudgeTargetWidth = 0.2f;
float s_NudgeTargetHeight = 0.3f;
float s_RIOffset = 1.7f;
float s_RINameOffset = 0.5f;
int s_RITriHeight = 8;
int s_RITriHalfWidth = 8;
int s_RISeparation = 4;
int s_AMMOAlphaXPos = 60;
int s_AMMOAlphaYPos = 380;
int s_AMMOBravoXPos = 500;
int s_AMMOBravoYPos = 380;
int s_AMMORectWidth = 6;
int s_AMMORectHeight = 9;
int s_AMMOHorizSep = 3;
int s_AMMOVertSep = 4;
float s_AMMOSize = 1.0f;
float s_AMMOSpeed = 1.0f;
float s_AMMOOrientFactor = 4.0f;
float s_BreachEdIconSize = 1.0f;
float s_BreachEdSpeed = 15.0f;
float s_BreachEdInitOffset = 1.0f;
int s_NudgeTextPosX = 60;
int s_NudgeTextPosY = 380;
float s_NudgeGuidePosX = 0.8f;
float s_NudgeGuidePosY = 0.2f;
float s_NudgeGuideWidth = 0.1f;
float s_NudgeGuideHeight = 0.1f;
float s_NudgeGuideIconWidth = 0.05f;
float s_NudgeGuideIconHeight = 0.05f;
float s_NudgeWindSize = 0.1f;
float s_NudgeWindPosX = 0.5f;
float s_NudgeWindPosY = 0.9f;
float s_NudgeMshScale = 10.0f;
float s_NudgeMshFactor = 2.0f;
float s_NudgeOrientFactor = 5.0f;
float s_MaxSeparationLimit = 30.0f;
float s_MaxInvenSwapLimit = 10.0f;
float s_NudgeStartupDelay = 1.0f;
float s_NudgeInputDelay = 1.0f;
float s_BusySize = 1.0f;
float s_BusyFadeSpeed = 2.0f;
float s_HUDFallBackSize = 1.5f;
float s_HUDFallBackVertOffset = 1.0f;
float s_HUDFormOrientSize = 3.0f;
float s_HUDFormOrientVertOffset = 0.25f;
float s_HUDFormOrientFrontOffset = 2.0f;
float s_CameraZoom = 4.0f;
float s_ZoomRotSpeed = 0.5f;
float s_TVScaleDown = 0.75f;
float s_BubbleSize = 0.2f;
float s_BubbleOffset = 0.15f;
float s_ScanScrollSpeed = 100.0f;
float s_ScanAreaSize = 50.0f;
float s_ScanTimer = 30.0f;
float s_ScanFlashTimer = 5.0f;
float s_ScanFlashFreq = 2.0f;
float s_CompassSize = 260.0f;
float s_CompassAngle = 90.0f;
float s_CompassY0 = 32.0f;
float s_HUDIconPulseTime = 1.0f;
int s_HUDIconPulseCount = 5;
float s_HUDTeamSwitchFadeOutTime = 0.5f;
float s_HUDTeamSwitchFadeUpTime = 0.5f;
float s_HUDBuddyTeamNestTime = 1.0f;
float s_RadarScreenVisibleRadius = 0.4f;
float s_RadarScreenBackdropRadius = 0.5f;
float s_RadarWorldRadiusMin = 75.0f;
float s_PrecisionDistanceSoldier = 1.75f;
float s_PrecisionDistanceVehicle = 5.0f;
float s_PrecisionGrowthSpeed = 0.4f;
float s_PrecisionRealignCos = 0.97f;
float s_PrecisionTimeout = 30.0f;
float s_PrecisionTimeoutFadeTime = 10.0f;
float s_PrecisionFinalViewTimeout = 10.0f;
float s_PrecisionLaserDotSize = 0.003f;
float s_HUD_CE_GunCountPercent[5] = {0.0f, 0.146f, 0.302f, 0.458f, 0.564f};
float s_HUDCSDIconSize = 64.0f;
float s_HUDFormationObjectSize = 64.0f;
float s_HUDFormationIconSize = 24.0f;
float s_HUDFormationPelsPerMeter = 20.0f;
ZeroColor s_CursorFgColor = ZeroColor(0xffe28a0c);
ZeroColor s_CursorBgColor = ZeroColor(0xc8c8c8c8);
ZeroColor s_CursorHitColor = ZeroColor(0xffe20c0c);
ZeroColor s_CursorErrColor = ZeroColor(0xffe20c0c);
ZeroColor s_CursorMeshFgColor = ZeroColor(0xff00ff00);
ZeroColor s_TargetYesColor = ZeroColor(0xff00ff00);
ZeroColor s_TargetNoColor = ZeroColor(0xffff0000);
ZeroColor s_ExitYesColor = ZeroColor(0xff00ff00);
ZeroColor s_ExitNoColor = ZeroColor(0xffff0000);
ZeroColor s_TempNoGoColor = ZeroColor(0xffff0000);
ZeroColor s_PermNoGoColor = ZeroColor(0xffff0000);
ZeroColor s_CursorMeshBgColor = ZeroColor(0xc8c8c8c8);
ZeroColor s_LiveMarkColor = ZeroColor(0xffffff00);
ZeroColor s_LiveMarkTLColor = ZeroColor(0xffff0000);
ZeroColor s_IconLineColor = ZeroColor(0xff00ff00);
ZeroVector3 s_MeshIconPos = ZeroVector3(1.0f, -0.25f, -0.3f);
ZeroColor s_DistanceColor = ZeroColor(0xffffffff);
ZeroColor s_UIMessageColor = ZeroColor(0xffff0000);
ZeroColor s_UIReportColor = ZeroColor(0xff808000);
ZeroColor s_TargetOutlineCol = ZeroColor(0x80ffffff);
ZeroColor s_CrosshairColor = ZeroColor(0x8000ff80);
ZeroColor s_TargetColor = ZeroColor(0xffffffff);
ZeroColor s_TargetOccludedColor = ZeroColor(0x40000000);
ZeroColor s_MiniTargColor = ZeroColor(0xffffffff);
ZeroColor s_NudgeTargetColor = ZeroColor(0xffffffff);
ZeroColor s_RINameColor = ZeroColor(0xffffffff);
ZeroColor s_AMMOColor = ZeroColor(0x60e28a0c);
ZeroVector3 s_AMMOPos = ZeroVector3(1.0f, -0.4f, -0.5f);
ZeroVector3 s_AMMOAngles = ZeroVector3(0.0f, 0.75f, 0.0f);
ZeroColor s_BENormInvalidColor = ZeroColor(0x80ff2020);
ZeroColor s_BENormValidColor = ZeroColor(0xffe28a0c);
ZeroColor s_BESelInvalidColor = ZeroColor(0x80ffffff);
ZeroColor s_BESelValidColor = ZeroColor(0xffffffff);
ZeroVector3 s_NudgeMshPos = ZeroVector3(2.0f, -1.0f, 1.0f);
ZeroVector3 s_NudgeMshOffscreen = ZeroVector3(0.0f, -1.0f, 2.0f);
ZeroVector3 s_BusyPos = ZeroVector3(1.0f, -0.1f, -0.55f);
ZeroColor s_AlphaColor = ZeroColor(0xffe28a0c);
ZeroColor s_BravoColor = ZeroColor(0xffe28a0c);
ZeroColor s_ScanIconColor = ZeroColor(0xffffffff);
ZeroColor s_ScanAxisColor = ZeroColor(0xffffffff);
ZeroColor s_CompassColor = ZeroColor(0xffe28a0c);
ZeroColor s_HUDGroup1Color = ZeroColor(0xffffffff);
ZeroColor s_HUDGroup2Color = ZeroColor(0xffffffff);
ZeroColor s_HUDGroup3Color = ZeroColor(0xffffffff);
ZeroColor s_HUDGroup4Color = ZeroColor(0xffffffff);
ZeroColor s_HUDGroup5Color = ZeroColor(0xffffffff);
ZeroColor s_HUDBuddy1Color = ZeroColor(0xffffffff);
ZeroColor s_HUDBuddy1TextColor = ZeroColor(0xffffffff);
ZeroColor s_HUDBuddy2Color = ZeroColor(0xffffffff);
ZeroColor s_HUDBuddy2TextColor = ZeroColor(0xffffffff);
ZeroColor s_HUDSelectedColor = ZeroColor(0xffffffff);
ZeroColor s_HUDDangerColor = ZeroColor(0xffffffff);
ZeroPoint<float> s_HUDC4Size = ZeroPoint<float>(256.0f, 256.0f);
ZeroPoint<float> s_HUDAirStrikeSize = ZeroPoint<float>(256.0f, 256.0f);
ZeroPoint<float> s_HUDRadioSize = ZeroPoint<float>(256.0f, 256.0f);
ZeroPoint<float> s_HUDWeaponSize = ZeroPoint<float>(256.0f, 256.0f);
ZeroPoint<float> s_HUDDPadSize = ZeroPoint<float>(256.0f, 256.0f);
ZeroPoint<float> s_HUDDirLocSize = ZeroPoint<float>(256.0f, 256.0f);
ZeroPoint<float> s_HUDBuddyTeamSize = ZeroPoint<float>(256.0f, 256.0f);
ZeroColor s_PrecisionInitialColor = ZeroColor(0x80808080);
ZeroColor s_PrecisionLockOnColor = ZeroColor(0xffff0000);
ZeroColor s_PrecisionOccludedColor = ZeroColor(0x60000000);
ZeroColor s_PrecisionLaserDotColor = ZeroColor(0xffff0000);
ZeroVector2 s_HUD_CE_uv0;
ZeroVector2 s_HUD_CE_uvStart;
ZeroVector2 s_HUD_CE_uvEnd;
ZeroVector2 s_HUD_CE_pos0;
ZeroVector2 s_HUD_CE_posStart;
ZeroVector2 s_HUD_CE_posEnd;
ZeroColor s_HUD_SubtitleTickerColor = ZeroColor(0xffffffff);
ZeroColor s_HUD_MessageTickerColor = ZeroColor(0xffffffff);
ZeroColor s_HUDCSDObjectColor = ZeroColor(0x60dd922d);
ZeroPoint<float> s_HUDCSDPos = ZeroPoint<float>(544.0f, 408.0f);
ZeroColor s_HUDFormationTLColor = ZeroColor(0x60ffff00);
ZeroColor s_HUDFormationPeonColor = ZeroColor(0x60dd922d);
bool s_bShowRayhitVectors;
bool s_bFreeRoaming;
float s_LiveMarkHoverDist;
bool s_bDisplayActualSize;
bool s_bInvertSizing;
float s_TargetImageOffset;
float s_BusyRotation;
float s_HUD_SubtitleTickerSpeed;
float s_HUD_SubtitleTickerPos;
float s_HUD_SubtitleTickerSpace;
float s_HUD_MessageTickerSpeed;
float s_HUD_MessageTickerPos;
float s_HUD_MessageTickerSpace;
ZeroVector3 s_MeshIconAngles = ZeroVector3(0.0f, 0.0f, 0.0f);
ZeroVector3 s_AMMOBeginAngles = ZeroVector3(0.0f, 0.0f, 0.0f);
ZeroVector3 s_AMMOEndAngles = ZeroVector3(0.0f, 0.0f, 0.0f);
ZeroVector3 s_NudgeMshAngles[5] = {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f,
        0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f)};
ZeroVector3 s_BusyAngles = ZeroVector3(0.0f, 0.0f, 0.0f);
ZeroPoint<float> s_HUDC4Offset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDAirStrikeOffset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDRadioOffset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDWeaponOffset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDBulletsSize = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDInfoBarLoc = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDInfoBarCapSize = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDDPadLoc = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDLinkDims = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDBuddyTeam1Offset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDBuddyTeam1NestedOffset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDBuddyTeam2Offset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDBuddyTeam2NestedOffset = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_ActionIconDims = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_ActionIconPos = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_LeftBracketDims = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_LeftBracketPos = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_RightBracketDims = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_RightBracketPos = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_BackgroundDims = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUD_CE_BackgroundPos = ZeroPoint<float>(0.0f, 0.0f);
ZeroPoint<float> s_HUDWholeTeamSoldierOffset[4] = {ZeroPoint<float>(0.0f, 0.0f), ZeroPoint<float>(0.0f, 0.0f),
        ZeroPoint<float>(0.0f, 0.0f), ZeroPoint<float>(0.0f, 0.0f)};
ZeroPoint<float> s_HUDBuddyTeamBuddyOffset[4] = {ZeroPoint<float>(0.0f, 0.0f), ZeroPoint<float>(0.0f, 0.0f),
        ZeroPoint<float>(0.0f, 0.0f), ZeroPoint<float>(0.0f, 0.0f)};
ZeroColor s_HUD_CE_BackgroundColor = ZeroColor(0x00000000);
ZeroColor s_HUD_CE_MeterColor = ZeroColor(0x00000000);

bool IsUIOpt(TUIOptions Opt) {
    return (s_UIOpt & Opt) != 0;
}

void SetE3WaitForButton() {
    s_UIOpt |= 0x1000;
}

namespace {

enum TConfigType {
    CFG_FLOAT, CFG_FLOAT2, CFG_FLOAT3, CFG_ANGLES, CFG_INT, CFG_BOOL, CFG_COLOR, CFG_COLOR_OPAQUE, CFG_LOADING_BAR,
};

struct TConfigEntry {
    const char *section;
    const char *token;
    TConfigType type;
    void *value;
    bool required = false;  // reading ends without it
    float loadingBar = 0.0f;
};

}  // namespace

// In the original's order. Angles are degrees in the file.
static const TConfigEntry s_ConfigEntries[] = {
    {"[Cursor]", "ShowRayhitVectors", CFG_BOOL, &s_bShowRayhitVectors, true},
    {"[Cursor]", "FreeRoaming", CFG_BOOL, &s_bFreeRoaming, true},
    {"[Cursor]", "MinHorizSpeed", CFG_FLOAT, &s_MinHorizSpeed, true},
    {"[Cursor]", "HorizSpeedFactor", CFG_FLOAT, &s_HorizSpeedFactor, true},
    {"[Cursor]", "MinVertSpeed", CFG_FLOAT, &s_MinVertSpeed, true},
    {"[Cursor]", "VertSpeedFactor", CFG_FLOAT, &s_VertSpeedFactor, true},
    {"[Cursor]", "Size", CFG_FLOAT, &s_Size, true},
    {"[Cursor]", "MaxCursorDist", CFG_FLOAT, &s_MaxCursorDist},
    {"[Cursor]", "MaxFloodfillDist", CFG_FLOAT, &s_MaxFloodfillDist},
    {"[Cursor]", "OutOfSightDist", CFG_FLOAT, &s_OutOfSightDist},
    {"[Cursor]", "FgColor", CFG_COLOR, &s_CursorFgColor},
    {"[Cursor]", "BgColor", CFG_COLOR, &s_CursorBgColor},
    {"[Cursor]", "HitColor", CFG_COLOR, &s_CursorHitColor},
    {"[Cursor]", "ErrColor", CFG_COLOR, &s_CursorErrColor},
    {"[Cursor]", "DeadOrInjuredRadius", CFG_FLOAT, &s_DeadOrInjuredRadius},
    {"[Cursor]", "CursorInteractDist", CFG_FLOAT, &s_CursorInteractDist},
    {"[Cursor]", "MinCamDist", CFG_FLOAT, &s_MinCamDist},
    {"[Cursor]", "CursorBoundary", CFG_FLOAT, &s_CursorBoundary},
    {"[Cursor]", "CursorFactor", CFG_FLOAT, &s_CursorFactor},
    {"[Cursor]", "CursorMaxPush", CFG_FLOAT, &s_CursorMaxPush},
    {"[Cursor]", "OffscreenBoundary", CFG_FLOAT, &s_OffscreenBoundary},
    {"[Cursor]", "StickyCursorScale", CFG_FLOAT, &s_StickyCursorScale},
    {"[Cursor]", "CursorWidth", CFG_FLOAT, &s_CursorWidth},
    {"[Cursor]", "CursorRotSpeed", CFG_FLOAT, &s_CursorRotSpeed},
    {"[Cursor]", "CursorFadeInSpeed", CFG_FLOAT, &s_CursorFadeInSpeed},
    {"[Cursor]", "CursorInactiveAlpha", CFG_FLOAT, &s_CursorInactiveAlpha},
    {"[Cursor]", "CursorFadeOutSpeed", CFG_FLOAT, &s_CursorFadeOutSpeed},
    {"[Cursor]", "CursorMeshFgColor", CFG_COLOR, &s_CursorMeshFgColor},
    {"[Cursor]", "TargetYesColor", CFG_COLOR, &s_TargetYesColor},
    {"[Cursor]", "TargetNoColor", CFG_COLOR, &s_TargetNoColor},
    {"[Cursor]", "ExitYesColor", CFG_COLOR, &s_ExitYesColor},
    {"[Cursor]", "ExitNoColor", CFG_COLOR, &s_ExitNoColor},
    {"[Cursor]", "CursorMeshBgColor", CFG_COLOR, &s_CursorMeshBgColor},
    {"[Cursor]", "CursorTrailDecay", CFG_FLOAT, &s_CursorTrailDecay},
    {"[Cursor]", "CursorForwardDist", CFG_FLOAT, &s_CursorForwardDist},
    {"[Cursor]", "CursorZoomForwardDist", CFG_FLOAT, &s_CursorZoomForwardDist},
    {nullptr, nullptr, CFG_LOADING_BAR, nullptr, false, 67.0f},
    {"[Arrow]", "ArrowWidth", CFG_FLOAT, &s_ArrowWidth, true},
    {"[Arrow]", "ArrowHeight", CFG_FLOAT, &s_ArrowHeight, true},
    {"[Arrow]", "ArrowHoverDist", CFG_FLOAT, &s_ArrowHoverDist, true},
    {"[Arrow]", "LeaveBehindWidth", CFG_FLOAT, &s_LeaveBehindWidth},
    {"[Arrow]", "LeaveBehindHeight", CFG_FLOAT, &s_LeaveBehindHeight},
    {"[LiveMarkers]", "LiveMarkWidth", CFG_FLOAT, &s_LiveMarkWidth},
    {"[LiveMarkers]", "LiveMarkHeight", CFG_FLOAT, &s_LiveMarkHeight},
    {"[LiveMarkers]", "LiveMarkHoverDist", CFG_FLOAT, &s_LiveMarkHoverDist},
    {"[LiveMarkers]", "LiveMarkColor", CFG_COLOR, &s_LiveMarkColor},
    {"[LiveMarkers]", "LiveMarkTLColor", CFG_COLOR, &s_LiveMarkTLColor},
    {"[Icon]", "IconWidth", CFG_FLOAT, &s_IconWidth, true},
    {"[Icon]", "IconHeight", CFG_FLOAT, &s_IconHeight, true},
    {"[Icon]", "IconXOffset", CFG_FLOAT, &s_IconXOffset, true},
    {"[Icon]", "IconYOffset", CFG_FLOAT, &s_IconYOffset, true},
    {"[Icon]", "IconHysteresis", CFG_FLOAT, &s_IconHysteresis, true},
    {"[Icon]", "LineColor", CFG_COLOR_OPAQUE, &s_IconLineColor, true},
    {"[Icon]", "DisplayActualSize", CFG_BOOL, &s_bDisplayActualSize},
    {"[Icon]", "MeshIconSize", CFG_FLOAT, &s_MeshIconSize},
    {"[Icon]", "MeshIconFadeSpeed", CFG_FLOAT, &s_MeshIconFadeSpeed},
    {"[Icon]", "MeshIconPos", CFG_FLOAT3, &s_MeshIconPos},
    {"[Icon]", "MeshIconAngles", CFG_ANGLES, &s_MeshIconAngles},
    {"[Icon]", "FadeInSpeed", CFG_INT, &s_FadeInSpeed},
    {"[Icon]", "FadeOutSpeed", CFG_INT, &s_FadeOutSpeed},
    {"[Icon]", "IconCornerX", CFG_FLOAT, &s_IconCornerX},
    {"[Icon]", "IconCornerY", CFG_FLOAT, &s_IconCornerY},
    {nullptr, nullptr, CFG_LOADING_BAR, nullptr, false, 68.0f},
    {"[Text]", "DistanceColor", CFG_COLOR, &s_DistanceColor},
    {"[Text]", "UIMessageColor", CFG_COLOR, &s_UIMessageColor},
    {"[Text]", "UIReportColor", CFG_COLOR, &s_UIReportColor},
    {"[Text]", "TeamTextPosX", CFG_INT, &s_TeamTextPosX},
    {"[Text]", "TeamTextPosY", CFG_INT, &s_TeamTextPosY},
    {"[Text]", "UIMsgDur", CFG_FLOAT, &s_UIMsgDur},
    {"[Text]", "UIMsgFadeSpeed", CFG_FLOAT, &s_UIMsgFadeSpeed},
    {"[Text]", "UIMsgPosX", CFG_INT, &s_UIMsgPosX},
    {"[Text]", "UIMsgPosY", CFG_INT, &s_UIMsgPosY},
    {"[Targeting]", "TargetWidth", CFG_FLOAT, &s_TargetWidth, true},
    {"[Targeting]", "TargetHeight", CFG_FLOAT, &s_TargetHeight, true},
    {"[Targeting]", "MinTargetSize", CFG_FLOAT, &s_MinTargetSize, true},
    {"[Targeting]", "TargetOutlineCol", CFG_COLOR, &s_TargetOutlineCol, true},
    {"[Targeting]", "CrosshairHeight", CFG_FLOAT, &s_CrosshairHeight, true},
    {"[Targeting]", "CrosshairSpeed", CFG_FLOAT, &s_CrosshairSpeed, true},
    {"[Targeting]", "CrosshairColor", CFG_COLOR, &s_CrosshairColor},
    {"[Targeting]", "TargetDist", CFG_FLOAT, &s_TargetDist},
    {"[Targeting]", "TargetImageSize", CFG_FLOAT, &s_TargetImageSize},
    {"[Targeting]", "TargetImageOffset", CFG_FLOAT, &s_TargetImageOffset},
    {"[Targeting]", "TargetBottomLimit", CFG_FLOAT, &s_TargetBottomLimit},
    {"[Targeting]", "RenderDist", CFG_FLOAT, &s_TargetRenderDist},
    {"[Targeting]", "InvertSizing", CFG_BOOL, &s_bInvertSizing},
    {"[Targeting]", "TargetColor", CFG_COLOR, &s_TargetColor},
    {"[Targeting]", "OccludedColor", CFG_COLOR, &s_TargetOccludedColor},
    {"[Targeting]", "MiniTargScale", CFG_FLOAT, &s_MiniTargScale},
    {"[Targeting]", "MiniTargPosRatio", CFG_FLOAT, &s_MiniTargPosRatio},
    {"[Targeting]", "MiniTargCenterX", CFG_FLOAT, &s_MiniTargCenterX},
    {"[Targeting]", "MiniTargCenterY", CFG_FLOAT, &s_MiniTargCenterY},
    {"[Targeting]", "MiniTargColor", CFG_COLOR, &s_MiniTargColor},
    {"[Targeting]", "HUDFreeFireLockTime", CFG_FLOAT, &s_HUDFreeFireLockTime},
    {"[Targeting]", "NudgeTargetWidth", CFG_FLOAT, &s_NudgeTargetWidth},
    {"[Targeting]", "NudgeTargetHeight", CFG_FLOAT, &s_NudgeTargetHeight},
    {"[Targeting]", "NudgeTargetColor", CFG_COLOR, &s_NudgeTargetColor},
    {"[RoleIndicators]", "RIOffset", CFG_FLOAT, &s_RIOffset},
    {"[RoleIndicators]", "RINameOffset", CFG_FLOAT, &s_RINameOffset},
    {"[RoleIndicators]", "RINameColor", CFG_COLOR, &s_RINameColor},
    {"[RoleIndicators]", "RITriHeight", CFG_INT, &s_RITriHeight},
    {"[RoleIndicators]", "RITriHalfWidth", CFG_INT, &s_RITriHalfWidth},
    {"[RoleIndicators]", "RISeparation", CFG_INT, &s_RISeparation},
    {"[AMMOIndicators]", "AMMOAlphaXPos", CFG_INT, &s_AMMOAlphaXPos},
    {"[AMMOIndicators]", "AMMOAlphaYPos", CFG_INT, &s_AMMOAlphaYPos},
    {"[AMMOIndicators]", "AMMOBravoXPos", CFG_INT, &s_AMMOBravoXPos},
    {"[AMMOIndicators]", "AMMOBravoYPos", CFG_INT, &s_AMMOBravoYPos},
    {"[AMMOIndicators]", "AMMORectWidth", CFG_INT, &s_AMMORectWidth},
    {"[AMMOIndicators]", "AMMORectHeight", CFG_INT, &s_AMMORectHeight},
    {"[AMMOIndicators]", "AMMOHorizSep", CFG_INT, &s_AMMOHorizSep},
    {"[AMMOIndicators]", "AMMOVertSep", CFG_INT, &s_AMMOVertSep},
    {"[AMMOIndicators]", "AMMOColor", CFG_COLOR, &s_AMMOColor},
    {"[AMMOIndicators]", "AMMOSize", CFG_FLOAT, &s_AMMOSize},
    {"[AMMOIndicators]", "AMMOSpeed", CFG_FLOAT, &s_AMMOSpeed},
    {"[AMMOIndicators]", "AMMOPos", CFG_FLOAT3, &s_AMMOPos},
    {"[AMMOIndicators]", "AMMOAngles", CFG_ANGLES, &s_AMMOAngles},
    {"[AMMOIndicators]", "AMMOOrientFactor", CFG_FLOAT, &s_AMMOOrientFactor},
    {"[AMMOIndicators]", "AMMOBeginAngles", CFG_ANGLES, &s_AMMOBeginAngles},
    {"[AMMOIndicators]", "AMMOEndAngles", CFG_ANGLES, &s_AMMOEndAngles},
    {nullptr, nullptr, CFG_LOADING_BAR, nullptr, false, 69.0f},
    {"[BreachEditor]", "IconSize", CFG_FLOAT, &s_BreachEdIconSize},
    {"[BreachEditor]", "Speed", CFG_FLOAT, &s_BreachEdSpeed},
    {"[BreachEditor]", "InitOffset", CFG_FLOAT, &s_BreachEdInitOffset},
    {"[AMMOIndicators]", "BENormInvalidColor", CFG_COLOR, &s_BENormInvalidColor},
    {"[AMMOIndicators]", "BENormValidColor", CFG_COLOR, &s_BENormValidColor},
    {"[AMMOIndicators]", "BESelInvalidColor", CFG_COLOR, &s_BESelInvalidColor},
    {"[AMMOIndicators]", "BESelValidColor", CFG_COLOR, &s_BESelValidColor},
    {"[NudgeDisplay]", "NudgeTextPosX", CFG_INT, &s_NudgeTextPosX},
    {"[NudgeDisplay]", "NudgeTextPosY", CFG_INT, &s_NudgeTextPosY},
    {"[NudgeDisplay]", "NudgeGuidePosX", CFG_FLOAT, &s_NudgeGuidePosX},
    {"[NudgeDisplay]", "NudgeGuidePosY", CFG_FLOAT, &s_NudgeGuidePosY},
    {"[NudgeDisplay]", "NudgeGuideWidth", CFG_FLOAT, &s_NudgeGuideWidth},
    {"[NudgeDisplay]", "NudgeGuideHeight", CFG_FLOAT, &s_NudgeGuideHeight},
    {"[NudgeDisplay]", "NudgeGuideIconWidth", CFG_FLOAT, &s_NudgeGuideIconWidth},
    {"[NudgeDisplay]", "NudgeWindSize", CFG_FLOAT, &s_NudgeWindSize},
    {"[NudgeDisplay]", "NudgeWindPosX", CFG_FLOAT, &s_NudgeWindPosX},
    {"[NudgeDisplay]", "NudgeWindPosY", CFG_FLOAT, &s_NudgeWindPosY},
    {"[NudgeDisplay]", "NudgeMshScale", CFG_FLOAT, &s_NudgeMshScale},
    {"[NudgeDisplay]", "NudgeMshFactor", CFG_FLOAT, &s_NudgeMshFactor},
    {"[NudgeDisplay]", "NudgeMshPos", CFG_FLOAT3, &s_NudgeMshPos},
    {"[NudgeDisplay]", "NudgeMshOffscreen", CFG_FLOAT3, &s_NudgeMshOffscreen},
    {"[NudgeDisplay]", "NudgeMshAngles", CFG_ANGLES, &s_NudgeMshAngles[0]},
    {"[NudgeDisplay]", "NudgeTLAngles", CFG_ANGLES, &s_NudgeMshAngles[4]},
    {"[NudgeDisplay]", "NudgeARAngles", CFG_ANGLES, &s_NudgeMshAngles[3]},
    {"[NudgeDisplay]", "NudgeGAngles", CFG_ANGLES, &s_NudgeMshAngles[2]},
    {"[NudgeDisplay]", "NudgeRAngles", CFG_ANGLES, &s_NudgeMshAngles[1]},
    {"[NudgeDisplay]", "NudgeOrientFactor", CFG_FLOAT, &s_NudgeOrientFactor},
    {"[UICommand]", "MaxSeparationLimit", CFG_FLOAT, &s_MaxSeparationLimit},
    {"[UICommand]", "MaxInvenSwapLimit", CFG_FLOAT, &s_MaxInvenSwapLimit},
    {"[UICommand]", "NudgeStartupDelay", CFG_FLOAT, &s_NudgeStartupDelay},
    {"[UICommand]", "NudgeInputDelay", CFG_FLOAT, &s_NudgeInputDelay},
    {"[BusyIndicator]", "BusySize", CFG_FLOAT, &s_BusySize},
    {"[BusyIndicator]", "BusyRotation", CFG_FLOAT, &s_BusyRotation},
    {"[BusyIndicator]", "BusyFadeSpeed", CFG_FLOAT, &s_BusyFadeSpeed},
    {"[BusyIndicator]", "BusyPos", CFG_FLOAT3, &s_BusyPos},
    {"[BusyIndicator]", "BusyAngles", CFG_ANGLES, &s_BusyAngles},
    {"[FallBackIndicator]", "HUDFallBackSize", CFG_FLOAT, &s_HUDFallBackSize},
    {"[FallBackIndicator]", "HUDFallBackVertOffset", CFG_FLOAT, &s_HUDFallBackVertOffset},
    {"[FormOrientIndicator]", "HUDFormOrientSize", CFG_FLOAT, &s_HUDFormOrientSize},
    {"[FormOrientIndicator]", "HUDFormOrientVertOffset", CFG_FLOAT, &s_HUDFormOrientVertOffset},
    {"[FormOrientIndicator]", "HUDFormOrientFrontOffset", CFG_FLOAT, &s_HUDFormOrientFrontOffset},
    {"[Misc]", "AlphaColor", CFG_COLOR, &s_AlphaColor},
    {"[Misc]", "BravoColor", CFG_COLOR, &s_BravoColor},
    {"[Misc]", "CameraZoom", CFG_FLOAT, &s_CameraZoom},
    {"[Misc]", "ZoomRotSpeed", CFG_FLOAT, &s_ZoomRotSpeed},
    {"[Misc]", "BubbleSize", CFG_FLOAT, &s_BubbleSize},
    {"[Misc]", "BubbleOffset", CFG_FLOAT, &s_BubbleOffset},
    {nullptr, nullptr, CFG_LOADING_BAR, nullptr, false, 70.0f},
    {"[Scan]", "ScanIconColor", CFG_COLOR, &s_ScanIconColor},
    {"[Scan]", "ScanAxisColor", CFG_COLOR, &s_ScanAxisColor},
    {"[Scan]", "ScanScrollSpeed", CFG_FLOAT, &s_ScanScrollSpeed},
    {"[Scan]", "ScanAreaSize", CFG_FLOAT, &s_ScanAreaSize},
    {"[Scan]", "ScanTimer", CFG_FLOAT, &s_ScanTimer},
    {"[Scan]", "ScanFlashTimer", CFG_FLOAT, &s_ScanFlashTimer},
    {"[Scan]", "ScanFlashFreq", CFG_FLOAT, &s_ScanFlashFreq},
    {"[Compass]", "CompassSize", CFG_FLOAT, &s_CompassSize},
    {"[Compass]", "CompassAngle", CFG_FLOAT, &s_CompassAngle},
    {"[Compass]", "CompassY0", CFG_FLOAT, &s_CompassY0},
    {"[Compass]", "CompassColor", CFG_COLOR, &s_CompassColor},
    {"[HUD]", "Group1Color", CFG_COLOR, &s_HUDGroup1Color},
    {"[HUD]", "Group2Color", CFG_COLOR, &s_HUDGroup2Color},
    {"[HUD]", "Group3Color", CFG_COLOR, &s_HUDGroup3Color},
    {"[HUD]", "Group4Color", CFG_COLOR, &s_HUDGroup4Color},
    {"[HUD]", "Group5Color", CFG_COLOR, &s_HUDGroup5Color},
    {"[HUD]", "Buddy1Color", CFG_COLOR, &s_HUDBuddy1Color},
    {"[HUD]", "Buddy1TextColor", CFG_COLOR, &s_HUDBuddy1TextColor},
    {"[HUD]", "Buddy2Color", CFG_COLOR, &s_HUDBuddy2Color},
    {"[HUD]", "Buddy2TextColor", CFG_COLOR, &s_HUDBuddy2TextColor},
    {"[HUD]", "SelectedColor", CFG_COLOR, &s_HUDSelectedColor},
    {"[HUD]", "DangerColor", CFG_COLOR, &s_HUDDangerColor},
    {"[HUD]", "SinglePulseTime", CFG_FLOAT, &s_HUDIconPulseTime},
    {"[HUD]", "PulseCount", CFG_INT, &s_HUDIconPulseCount},
    {"[HUD]", "RadioOffset", CFG_FLOAT2, &s_HUDRadioOffset},
    {"[HUD]", "RadioSize", CFG_FLOAT2, &s_HUDRadioSize},
    {"[HUD]", "AirStrikeOffset", CFG_FLOAT2, &s_HUDAirStrikeOffset},
    {"[HUD]", "AirStrikeSize", CFG_FLOAT2, &s_HUDAirStrikeSize},
    {"[HUD]", "C4Offset", CFG_FLOAT2, &s_HUDC4Offset},
    {"[HUD]", "C4Size", CFG_FLOAT2, &s_HUDC4Size},
    {"[HUD]", "WeaponOffset", CFG_FLOAT2, &s_HUDWeaponOffset},
    {"[HUD]", "WeaponSize", CFG_FLOAT2, &s_HUDWeaponSize},
    {"[HUD]", "InfoBarLoc", CFG_FLOAT2, &s_HUDInfoBarLoc},
    {"[HUD]", "InfoBarCapSize", CFG_FLOAT2, &s_HUDInfoBarCapSize},
    {"[HUD]", "InfoBarBulletsSize", CFG_FLOAT2, &s_HUDBulletsSize},
    {"[HUD]", "TeamNameFadeOutTime", CFG_FLOAT, &s_HUDTeamSwitchFadeOutTime},
    {"[HUD]", "TeamNameFadeUpTime", CFG_FLOAT, &s_HUDTeamSwitchFadeUpTime},
    {"[HUD_DPad]", "DPadLoc", CFG_FLOAT2, &s_HUDDPadLoc},
    {"[HUD_DPad]", "DPadSize", CFG_FLOAT2, &s_HUDDPadSize},
    {"[HUD_DPad]", "DirLocSize", CFG_FLOAT2, &s_HUDDirLocSize},
    {"[HUD_DPad]", "LinkDims", CFG_FLOAT2, &s_HUDLinkDims},
    {"[HUD_DPad]", "WholeTeamSoldier1Offset", CFG_FLOAT2, &s_HUDWholeTeamSoldierOffset[0]},
    {"[HUD_DPad]", "WholeTeamSoldier2Offset", CFG_FLOAT2, &s_HUDWholeTeamSoldierOffset[1]},
    {"[HUD_DPad]", "WholeTeamSoldier3Offset", CFG_FLOAT2, &s_HUDWholeTeamSoldierOffset[3]},
    {"[HUD_DPad]", "WholeTeamSoldier4Offset", CFG_FLOAT2, &s_HUDWholeTeamSoldierOffset[2]},
    {"[HUD_DPad]", "BuddyTeamSize", CFG_FLOAT2, &s_HUDBuddyTeamSize},
    {"[HUD_DPad]", "BuddyTeam1Offset", CFG_FLOAT2, &s_HUDBuddyTeam1Offset},
    {"[HUD_DPad]", "BuddyTeam1NestedOffset", CFG_FLOAT2, &s_HUDBuddyTeam1NestedOffset},
    {"[HUD_DPad]", "BuddyTeam1Buddy1Offset", CFG_FLOAT2, &s_HUDBuddyTeamBuddyOffset[0]},
    {"[HUD_DPad]", "BuddyTeam1Buddy2Offset", CFG_FLOAT2, &s_HUDBuddyTeamBuddyOffset[1]},
    {"[HUD_DPad]", "BuddyTeam2Offset", CFG_FLOAT2, &s_HUDBuddyTeam2Offset},
    {"[HUD_DPad]", "BuddyTeam2NestedOffset", CFG_FLOAT2, &s_HUDBuddyTeam2NestedOffset},
    {"[HUD_DPad]", "BuddyTeam2Buddy1Offset", CFG_FLOAT2, &s_HUDBuddyTeamBuddyOffset[3]},
    {"[HUD_DPad]", "BuddyTeam2Buddy2Offset", CFG_FLOAT2, &s_HUDBuddyTeamBuddyOffset[2]},
    {"[HUD_DPad]", "BuddyTeamSwitchAnimTime", CFG_FLOAT, &s_HUDBuddyTeamNestTime},
    {"[HUD_Radar]", "RadarScreenVisibleRadius", CFG_FLOAT, &s_RadarScreenVisibleRadius},
    {"[HUD_Radar]", "RadarScreenBackdropRadius", CFG_FLOAT, &s_RadarScreenBackdropRadius},
    {"[HUD_Radar]", "RadarWorldRadiusMin", CFG_FLOAT, &s_RadarWorldRadiusMin},
    {"[HUD_PrecisionFire]", "PrecisionDistanceSoldier", CFG_FLOAT, &s_PrecisionDistanceSoldier},
    {"[HUD_PrecisionFire]", "PrecisionDistanceVehicle", CFG_FLOAT, &s_PrecisionDistanceVehicle},
    {"[HUD_PrecisionFire]", "PrecisionGrowthSpeed", CFG_FLOAT, &s_PrecisionGrowthSpeed},
    {"[HUD_PrecisionFire]", "PrecisionRealignCos", CFG_FLOAT, &s_PrecisionRealignCos},
    {"[HUD_PrecisionFire]", "PrecisionTimeout", CFG_FLOAT, &s_PrecisionTimeout},
    {"[HUD_PrecisionFire]", "PrecisionLaserDotSize", CFG_FLOAT, &s_PrecisionLaserDotSize},
    {"[HUD_PrecisionFire]", "PrecisionTimeoutFadeTime", CFG_FLOAT, &s_PrecisionTimeoutFadeTime},
    {"[HUD_PrecisionFire]", "PrecisionFinalViewTimeout", CFG_FLOAT, &s_PrecisionFinalViewTimeout},
    {"[HUD_PrecisionFire]", "PrecisionInitialColor", CFG_COLOR, &s_PrecisionInitialColor},
    {"[HUD_PrecisionFire]", "PrecisionLockOnColor", CFG_COLOR, &s_PrecisionLockOnColor},
    {"[HUD_PrecisionFire]", "PrecisionOccludedColor", CFG_COLOR, &s_PrecisionOccludedColor},
    {"[HUD_PrecisionFire]", "PrecisionLaserDotColor", CFG_COLOR, &s_PrecisionLaserDotColor},
    {nullptr, nullptr, CFG_LOADING_BAR, nullptr, false, 71.0f},
    {"[HUD_CE]", "ActionIconDims", CFG_FLOAT2, &s_HUD_CE_ActionIconDims},
    {"[HUD_CE]", "ActionIconPos", CFG_FLOAT2, &s_HUD_CE_ActionIconPos},
    {"[HUD_CE]", "LeftBracketDims", CFG_FLOAT2, &s_HUD_CE_LeftBracketDims},
    {"[HUD_CE]", "LeftBracketPos", CFG_FLOAT2, &s_HUD_CE_LeftBracketPos},
    {"[HUD_CE]", "RightBracketDims", CFG_FLOAT2, &s_HUD_CE_RightBracketDims},
    {"[HUD_CE]", "RightBracketPos", CFG_FLOAT2, &s_HUD_CE_RightBracketPos},
    {"[HUD_CE]", "BackgroundDims", CFG_FLOAT2, &s_HUD_CE_BackgroundDims},
    {"[HUD_CE]", "BackgroundPos", CFG_FLOAT2, &s_HUD_CE_BackgroundPos},
    {"[HUD_CE]", "BackgroundColor", CFG_COLOR, &s_HUD_CE_BackgroundColor},
    {"[HUD_CE]", "MeterColor", CFG_COLOR, &s_HUD_CE_MeterColor},
    {"[HUD_CE]", "MeterUVAnchor", CFG_FLOAT2, &s_HUD_CE_uv0},
    {"[HUD_CE]", "MeterUVStart", CFG_FLOAT2, &s_HUD_CE_uvStart},
    {"[HUD_CE]", "MeterUVEnd", CFG_FLOAT2, &s_HUD_CE_uvEnd},
    {"[HUD_CE]", "MeterPosAnchor", CFG_FLOAT2, &s_HUD_CE_pos0},
    {"[HUD_CE]", "MeterPosStart", CFG_FLOAT2, &s_HUD_CE_posStart},
    {"[HUD_CE]", "MeterPosEnd", CFG_FLOAT2, &s_HUD_CE_posEnd},
    {"[HUD_SubtitleTicker]", "Color", CFG_COLOR, &s_HUD_SubtitleTickerColor},
    {"[HUD_SubtitleTicker]", "Speed", CFG_FLOAT, &s_HUD_SubtitleTickerSpeed},
    {"[HUD_SubtitleTicker]", "Pos", CFG_FLOAT, &s_HUD_SubtitleTickerPos},
    {"[HUD_SubtitleTicker]", "Space", CFG_FLOAT, &s_HUD_SubtitleTickerSpace},
    {"[HUD_MessageTicker]", "Color", CFG_COLOR, &s_HUD_MessageTickerColor},
    {"[HUD_MessageTicker]", "Speed", CFG_FLOAT, &s_HUD_MessageTickerSpeed},
    {"[HUD_MessageTicker]", "Pos", CFG_FLOAT, &s_HUD_MessageTickerPos},
    {"[HUD_MessageTicker]", "Space", CFG_FLOAT, &s_HUD_MessageTickerSpace},
    {"[HUD_ConextSensitiveDisplay]", "CSDObjectColor", CFG_COLOR, &s_HUDCSDObjectColor},
    {"[HUD_ConextSensitiveDisplay]", "CSDIconSize", CFG_FLOAT, &s_HUDCSDIconSize},
    {"[HUD_ConextSensitiveDisplay]", "CSDPos", CFG_FLOAT2, &s_HUDCSDPos},
    {"[HUD_ConextSensitiveDisplay]", "FormationTLColor", CFG_COLOR, &s_HUDFormationTLColor},
    {"[HUD_ConextSensitiveDisplay]", "FormationPeonColor", CFG_COLOR, &s_HUDFormationPeonColor},
    {"[HUD_ConextSensitiveDisplay]", "FormationObjectSize", CFG_FLOAT, &s_HUDFormationObjectSize},
    {"[HUD_ConextSensitiveDisplay]", "FormationIconSize", CFG_FLOAT, &s_HUDFormationIconSize},
    {"[HUD_ConextSensitiveDisplay]", "FormationPelsPerMeter", CFG_FLOAT, &s_HUDFormationPelsPerMeter},
};

static bool LoadConfigIni() {
    ZeroFile file;
    file.OpenFile("ui.ini", "rb");
    if (!file)
        return false;
    // Numbers missing in a line keep those of the line before, as in the original
    float f[3] = {};
    int i[4] = {};
    for (const TConfigEntry &entry : s_ConfigEntries) {
        const char *section = entry.section, *token = entry.token;
        bool found = false;
        switch (entry.type) {
        case CFG_FLOAT:
            if ((found = file.ReadSectionToken(section, token, " = %f", &f[0])))
                *static_cast<float *>(entry.value) = f[0];
            break;
        case CFG_FLOAT2:
            if ((found = file.ReadSectionToken(section, token, " = %f, %f", &f[0], &f[1]))) {
                static_cast<float *>(entry.value)[0] = f[0];
                static_cast<float *>(entry.value)[1] = f[1];
            }
            break;
        case CFG_FLOAT3:
        case CFG_ANGLES:
            if ((found = file.ReadSectionToken(section, token, " = %f, %f, %f", &f[0], &f[1], &f[2]))) {
                const float scale = entry.type == CFG_ANGLES ? 0.017453292f : 1.0f;
                *static_cast<ZeroVector3 *>(entry.value) = ZeroVector3(f[0] * scale, f[1] * scale, f[2] * scale);
            }
            break;
        case CFG_INT:
            if ((found = file.ReadSectionToken(section, token, " = %d", &i[0])))
                *static_cast<int *>(entry.value) = i[0];
            break;
        case CFG_BOOL:
            if ((found = file.ReadSectionToken(section, token, " = %d", &i[0])))
                *static_cast<bool *>(entry.value) = i[0] != 0;
            break;
        case CFG_COLOR:
            if ((found = file.ReadSectionToken(section, token, " = %d, %d, %d, %d", &i[0], &i[1], &i[2], &i[3])))
                *static_cast<ZeroColor *>(entry.value) = ZeroColor(static_cast<unsigned char>(i[0]),
                        static_cast<unsigned char>(i[1]), static_cast<unsigned char>(i[2]),
                        static_cast<unsigned char>(i[3]));
            break;
        case CFG_COLOR_OPAQUE:
            if ((found = file.ReadSectionToken(section, token, " = %d, %d, %d", &i[0], &i[1], &i[2])))
                *static_cast<ZeroColor *>(entry.value) = ZeroColor(static_cast<unsigned char>(i[0]),
                        static_cast<unsigned char>(i[1]), static_cast<unsigned char>(i[2]), 0xff);
            break;
        case CFG_LOADING_BAR:
            UpdateLoadingBar(entry.loadingBar, -1.0f);
            break;
        }
        if (entry.required && !found)
            return false;
    }
    return true;
}

void UIConfigSetup() {
    static const bool bFirstResult = LoadConfigIni();
    static_cast<void>(bFirstResult);
}

}  // namespace fswth
