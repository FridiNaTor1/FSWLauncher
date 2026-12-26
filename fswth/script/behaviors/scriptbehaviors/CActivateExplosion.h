#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CActivateExplosion : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateExplosion();
    virtual void OnActivate(bool Activated) override;
    bool OnExplode();
    bool OnKill();
    virtual bool Setup() override;
    virtual void ParseLine(const char *token, char *buf) override;
    void ConvertType();

    CRC _crcPosition;
    CRC _crcStartPosition;
    CRC _crcType;
    CExplosion::TYPE _type;
    CRC _crcKillTrigger;
    bool _bRandomize;
    int _nNumExplosions;
    int _nCurrentExplosion;
    float _fTimeBetween;
    CCore *_pTargetCore;
    CLocator *_pPosition;
    CLocator *_pStartPosition;
    CPath *_pPositions;
};

}  // namespace fswth
