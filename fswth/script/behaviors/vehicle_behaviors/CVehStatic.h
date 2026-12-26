#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehaviorVehicle.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CVehStatic : public CBehaviorVehicle {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CVehStatic(CVehStatic &) = default;
    CVehStatic();
    virtual void OnActivate(bool Activated) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnFireAtNextPoint();
    virtual bool Setup() override;
    bool OnAttack();
    bool OnEnemyDown();
    CVehStatic &operator=(const CVehStatic &) = default;

    CRC _cTarget;
    CPath *_pPath;
    CLocator *_pPoint;
    int _nCurrentPoint;
    bool _bCeaseFire;
    bool _bUseCannon;
    CTrigger _tEnemyDown;
    CTrigger _tEnemySighted;
    CTrigger _tTimer;
};

}  // namespace fswth
