#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/physics/World.h"
#include "fswth/camera/Camera.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector2.h"

namespace fswth {

struct DropStruct {
    ZeroVector2 _Pos;
    ZeroVector2 _Vel;
    float _Size;
    float _Edge;
};

class ScreenCrackSeg {
public:
    ScreenCrackSeg(const ZeroPoint<float> &vOrigin, const ZeroPoint<float> &vDir, bool bNegative, bool bFirst);
    ScreenCrackSeg();

    ZeroPoint<float> _v1;
    ZeroPoint<float> _v2;
};

class ScreenCrack {
public:
    ScreenCrack(const ZeroPoint<float> &vOrigin);
    ScreenCrack(const ScreenCrack &kCopyFrom);
    ScreenCrack();
    bool operator==(const ScreenCrack &) const;
    bool Extend();
    void Render(ZeroCamera *pCam);
    ScreenCrack &operator=(const ScreenCrack &) = default;

    ZeroList<ScreenCrackSeg> _Segs;
    bool _bWentNeg;
};

class CameraDeath : public Camera {
public:
    CameraDeath(const CameraDeath &) = default;
    CameraDeath();
    virtual ~CameraDeath();
    virtual void Cleanup() override;
    void Begin(CCore *pDeadGuy, const ZeroMatrix &kInitialMat);
    void BeginCracking();
    virtual void Update(float dt) override;
    void End();
    void Render(ZeroCamera *pCam);
    void EnableDrops(bool);
    bool DropsEnabled();
    virtual void Clear() override;
    CameraDeath &operator=(const CameraDeath &) = default;

    CHavokBody *_pBox;
    CameraDeathCollisionListener *_pListener;
    ZeroList<ScreenCrack> _Cracks;
    ZeroList<ScreenCrack> _FinishedCracks;
    float _CrackTime;
    ZeroPoint<float> _CrackOrigin;
    bool _bCracking : 1;
    bool _bDrops : 1;
};

class CameraDeathCollisionListener : public hkCollisionListener {
public:
    CameraDeathCollisionListener(const CameraDeathCollisionListener &) = default;
    CameraDeathCollisionListener(CameraDeath *);
    virtual void contactPointAddedCallback(hkContactPointAddedEvent &kEvent);
    virtual void contactPointConfirmedCallback(hkContactPointConfirmedEvent &);
    virtual void contactPointRemovedCallback(hkContactPointRemovedEvent &);
    CameraDeathCollisionListener &operator=(const CameraDeathCollisionListener &) = default;

    CameraDeath *_pCamera;
};

float GetNoise(int x, int y);

}  // namespace fswth
