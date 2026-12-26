#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/gps/CHUDGPSVis.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum THUDGPSIcon : int {
    HUD_GPS_ICON_NONE, HUD_GPS_BUDDYTEAM, HUD_GPS_CASEVAC, HUD_GPS_FIRETEAM, HUD_GPS_OBJECTIVE,
    HUD_GPS_PERSONNELCARRIER, HUD_GPS_SINGLESOLDIER, HUD_GPS_SMALLARMS, HUD_GPS_BMP, HUD_GPS_APC, HUD_GPS_CUBBYHOLE,
    HUD_GPS_LABELA, HUD_GPS_LABELB, HUD_GPS_LABELC, HUD_GPS_LABELD, HUD_GPS_OPFORA, HUD_GPS_OPFORB, HUD_GPS_OPFORC,
    HUD_GPS_OPFORD, HUD_GPS_CCP, HUD_GPS_LARGECIRCLE, HUD_GPS_CROSSOUT, HUD_GPS_RADIO, HUD_GPS_SOLID,
    HUD_GPS_ICON_COUNT,
};

struct CHUDGPSIconInfo {
    CHUDGPSIconInfo();
    ~CHUDGPSIconInfo() = default;
    ZeroPoint<float> GetScreenPos(float ZoomLevel);
    ZeroPoint<float> GetScreenDims(float ZoomLevel);

    THUDGPSIcon _Icon;
    ZeroVector3 _Pos;
    ZeroPoint<float> _Dims;
    ZeroColor _Color;
    uint32_t _JustifyFlags;
    CHUDGPSIconInfo *_pParent;
};

class CHUDGPS {
public:
    typedef ZeroPoint<float> Point;
    typedef ZeroArea<float> Area;

    CHUDGPS(const CHUDGPS &) = default;
    CHUDGPS();
    ~CHUDGPS() = default;
    bool Setup();
    void Cleanup();
    static void MissionCleanup();
    void Submit(ZeroCamera *pCam, ZeroObject *pGPSAsset, ZeroMaterial *pMaterial, CUIFont *pFont,
            HUDTeamData *pHUDTeamData);
    void Update(float dt);
    void UpdateDynamicIcons();
    ZeroMatrix CalcMat();
    ZeroMatrix CalcTextMat(const ZeroMatrix &Reference, ZeroPoint<float>);
    void AttachToSoldier(CHuman *pHuman);
    const CHuman *GetSoldier() const;
    void CenterOnLocation(ZeroVector3 &vec);
    CHUDGPSVis &GetVis();
    void ZoomControl(float analog);
    void PanControl(float x, float y);
    void SubmitMap(ZeroCamera *pCam, ZeroMaterial *pMaterial, HUDTeamData *pHUDTeamData);
    void InitializeIcons();
    CHUDGPSIconInfo *CreateIcon(THUDGPSIcon icon, ZeroVector3, ZeroColor, ZeroPoint<float>, int, CHUDGPSIconInfo *,
            bool);
    void InitializeFriendlySoldiers(ZeroColor &color);
    void InitializeDeadFriendlies(ZeroColor &color);
    void InitializeFriendlyVehicles(ZeroColor &color);
    void InitializeTeamIcon(ZeroColor &color, CAITeam *pAITeam);
    void InitializeNonPlayerIcons();
    void InitializeObjectives(ZeroColor &color);
    void InitializeSavePoints(ZeroColor &color);
    void InitializeCasevac(ZeroColor &color);
    void InitializeSpawnPoints(ZeroColor &color);
    void InitializeReporting(ZeroColor &color);
    CHUDGPS &operator=(const CHUDGPS &) = default;

    CHUDGPSVis _Vis;
    ZeroObject *_pGPSAsset;
    float _cameraAngle;
    ZeroObject *_pParent;
    CHuman *_pHuman;
    float _ZoomLevel;
    float _DesiredZoomLevel;
    float _ZoomLevelVel;
    ZeroVector2 _CamPosOffset;
    ZeroVector2 _DesiredCamPosOffset;
    ZeroVector2 _CamPosOffsetVel;
    bool _bReportingMode;
    bool _bGPSInitialized;
    static ZeroColor HUDFriendlyColor;
    static ZeroColor HUDEnemyColor;
    static ZeroColor HUDNeutralColor;
    static ZeroColor HUDObjectiveColor;
    static ZeroColor HUDCasevacColor;
    static ZeroColor HUDSoldierDownColor;
    static ZeroColor HUDSavePointColor;
    static ZeroColor HUDLargeCircleColor;
};

extern float HUDGPS_ZOOM_SCALE_MIN;
extern float HUDGPS_ZOOM_SCALE_MAX;
extern float HUDGPS_PAN_X_MIN;
extern float HUDGPS_PAN_X_MAX;
extern float HUDGPS_PAN_Y_MIN;
extern float HUDGPS_PAN_Y_MAX;
extern bool g_HACKGPSNoBravo;
extern bool g_GPSScalableIcons;
extern ZeroPoint<float> HUD_GPS_IconDims[24];

}  // namespace fswth
