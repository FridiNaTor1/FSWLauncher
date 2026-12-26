#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum THUDAxes : int {
    HUD_AXES_NONE, HUD_AXES_STICK_ACTION, HUD_AXES_STICK_CAMERA, HUD_AXES_TRIGGER_PRIMARY, HUD_AXES_TRIGGER_SECONDARY,
    HUD_AXES_COUNT,
};

struct WLDBoxTrigger {
    ZeroMatrix matrix;
    CRC name;
    CRC observer;
    float scaleX;
    float scaleZ;
    CRC targetType;
    CRC target;
    bool sticky;
};

class CHUDGPSManager {
public:
    static CHUDGPSManager &Get();
    bool Setup();
    void SetupMapArea(WLDBoxTrigger *pTrigger);
    void Cleanup();
    bool IsValid() const;
    bool IsGPSCameraEnabled();
    void Submit(ZeroCamera *pCam);
    void Update(float dt);
    void GrabGPS(CSoldier *pSoldier);
    void ReleaseGPS(CSoldier *pSoldier);
    void HandleMouseAxes(CHUDCmd &cmd, THUDAxes Axes, float x, float y, float dt);
    void HandleStickAxes(CHUDCmd &cmd, THUDAxes Axes, float x, float y, float dt);
    ZeroMaterial *GetVertexColorMaterial();
    const ZeroVector3 &GetNorthVec() const;
    const ZeroVector3 &GetEastVec() const;
    const ZeroVector3 &GetMapCenter() const;
    const ZeroVector3 &GetMapExtents() const;
    ZeroObject *GetLocatorNW() const;
    ZeroObject *GetLocatorNE() const;
    ZeroObject *GetLocatorSE() const;
    CHUDGPSManager(const CHUDGPSManager &) = default;
    CHUDGPSManager();
    ~CHUDGPSManager();
    void Clear();
    ZeroObject *CloneAsset();
    CHUDGPSManager &operator=(const CHUDGPSManager &) = default;

    ZeroObject _GPSAsset;
    ZeroVector3 _NorthVec;
    ZeroVector3 _EastVec;
    ZeroVector3 _MapCenter;
    ZeroVector3 _MapExtents;
    ZeroObject *_pLocatorNW;
    ZeroObject *_pLocatorNE;
    ZeroObject *_pLocatorSE;
    ZeroMaterial *_pVertexColorMaterial;
    CUIFont *_pFont;
    bool _bInitialized;
};

}  // namespace fswth
