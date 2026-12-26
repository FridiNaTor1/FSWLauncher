#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIScanner {
public:
    void Update(float dt);
    void Setup(CAISoldier *pParent);
    ZeroVector3 GetScanVector(bool bGunVectorOnly);
    ZeroVector3 GetVisualScanVector();
    bool Scan(ZeroVector3 *pV, bool bHeadOnly, bool bAllowBodyTurn, bool bForceBodyTurn, bool bErrorIntoWall,
            bool bAllowBodyIntoWall);
    void Abort();
    void Disable();
    void Enable();
    void TrackObject(ZeroObject *);
    void TrackPoint(const ZeroVector3 &vPos);
    void SetTrackOptions(bool, bool, bool);
    ZeroObject *GetTrackObject();
    void SetLimitArc(float l, float r);
    void ClearLimitArc();
    float GetFOVDistance();
    void SetFOVDistance(float f);
    virtual const char *GetDebugName() const;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();
    static void Cleanup();
    bool TrackTarget(ZeroVector3 &outTarget);
    bool LookAtCursor(ZeroVector3 &outCursor);
    bool LookAtCrosshair(ZeroVector3 &outCrosshair);
    bool LookAtCamera(ZeroVector3 &outCamera);
    bool LookWithCamera(ZeroVector3 &outCamera);
    bool WallAway(ZeroVector3 &outAway);
    bool TrackCuriosity(ZeroVector3 &outCuriosity);
    bool ScanningAllowed();
    bool ChooseScanArc(float &outMinAngle, float &outMaxAngle);
    float CalculateAngularWidth(CAISoldier *pSoldier, bool bLeft);

    ZeroVector3 _CurScanVector;
    ZeroVector3 _CurVisualScanVector;
    ZeroVector3 _LastKnownFacing;
    float _ScanTime;
    float _IdleTime;
    CAISoldier *_pParent;
    ZeroObject *_pTrackObject;
    ZeroObject _DummyObject;
    float _LScanAngle;
    float _RScanAngle;
    float _CurMinAngle;
    float _CurMaxAngle;
    float _FOVDistance;
    union {
        struct {
            unsigned int _bScanning : 1;
            unsigned int _bDoingGunScan : 1;
            unsigned int _bWentLeft : 1;
            unsigned int _bDisable : 1;
            unsigned int _bTrackObjectFeet : 1;
            unsigned int _bTrackObjectForceFeet : 1;
            unsigned int _bTrackObjectGun : 1;
        };
        unsigned int _Flags;
    };
};

}  // namespace fswth
