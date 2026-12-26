#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CBehaviorVehicle.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehBMP : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehBMP(CVehBMP &) = default;
    CVehBMP();
    virtual bool Setup() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnRotateTurret();
    bool OnExplosion();
    bool OnRecover();
    void ResetMe();
    bool OnAttackTriggerChange();
    void SetSeeSoldiers();
    void SetDontSeeSoldiers();
    bool OnSeeSoldiers();
    bool OnSoldiersStopped();
    bool OnAimed();
    bool OnFire();
    bool OnDontSeeSoldiers();
    CVehBMP &operator=(const CVehBMP &) = default;

    CTrigger _tExplosion;
    CTrigger _tRecoverTime;
    CTrigger _tRotateTimer;
    float _fDownTime;
    float _fFOVDot;
    CCore *_pFocus;
    ZeroVector3 _vTarget;
    ZeroList<CExpression *> _trigList;
    CExpression *_pLastExpression;
};

}  // namespace fswth
