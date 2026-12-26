#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIActor.h"

namespace fswth {

class CAIVehicle : public CAIActor {
public:
    CAIVehicle(const CAIVehicle &) = default;
    CAIVehicle(CRC);
    CAIVehicle(const char *sLabel);
    virtual ~CAIVehicle();
    bool Setup(CVehicle *pVehicle, unsigned short TeamNum);
    virtual void Update(float dt) override;
    virtual bool Threat(CAIThreat &ioThreat) override;
    virtual ZeroVector3 GetTargetPos(ZeroVector3 *pFrom) override;
    virtual CAIThreatTracker &GetThreatTracker();
    virtual CAIVehicle *GetVehiclePtr() override;
    virtual bool TakesFireFrom(CAIActor &Actor, TBulletType bulletType) override;
    virtual ZeroVector3 GetWorldPos() override;
    virtual ZeroVector3 GetEyePos(bool bApplyShifting, const bool bDontChangeAnything) override;
    virtual ZeroVector3 GetFeetPos() override;
    virtual bool PointIsForward(const ZeroVector3 &point, float dotArc, bool bIncludeScanning, bool bGunOnly,
            ZeroVector3 *pRefVec) override;
    virtual bool HaveLOS(ZeroVector3 &point, ZeroVector3 *pSourcePos, bool bFat, bool bApplyShifting,
            bool bCheckSmoke);
    virtual float GetFOVDistance() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CWeapon *GetWeapon() override;
    virtual void TweakShootPos(ZeroVector3 &ioTarget, CAIActor *pShooter) override;
    void ResetOffensiveHitPoints();
    int AddOffensiveHitPoints(int);
    int GetOffensiveHitPoints();
    void ResetDefensiveHitPoints();
    void SetDefensiveHitPoints(int);
    int GetDefensiveHitPoints();
    CAIVehiclePointFireAction *GetVehicleFireActionPtr();
    CAIVehiclePathAction *GetVehiclePathActionPtr();
    bool IsFiring();
    virtual bool IsKOd() override;
    virtual bool IsDead() override;
    void Kill();
    virtual CVehicle *GetVehicle();
    ZeroVector3 GetGroundPos();
    void ShowCell(bool);
    ZeroVector3 GetFacing();
    ZeroVector3 FindTarget(ZeroVector3 &Target, float Distance);
    bool PointReachable(ZeroVector3 &Point, ZeroVector3 &From, float allowedEdgeDistance);
    CAIVehicle &operator=(const CAIVehicle &) = default;

    CVehicle *_pVehicle;
    bool _bIsDead;
    int _OffensiveHitPoints;
    int _DefensiveHitPoints;
};

}  // namespace fswth
