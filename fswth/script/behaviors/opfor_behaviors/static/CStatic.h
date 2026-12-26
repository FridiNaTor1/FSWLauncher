#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/behaviors/COpforBehavior.h"

namespace fswth {

class CStatic : public COpforBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CStatic(CStatic &) = default;
    CStatic();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual bool Setup() override;
    bool OnStatic();
    bool OnLurk();
    bool OnOutOfAmmo();
    bool OnDontFire();
    int EnumFireType(const char *sFireType);
    virtual void OnActivate(bool bActivated) override;
    int increment();
    void GetTargetType();
    void SetThreatLock();
    void TakeCoverNoFire();
    void LowCoverFire(ZeroVector3, int);
    CStatic &operator=(const CStatic &) = default;

    CPath *_pPath;
    int _pathIndex;
    int _maxPath;
    CLocator *_pLocator;
    int _target;
    int _fireMode;
    float _fFireDelay;
    float _fActivateDelay;
    bool _bTargetLock;
    bool _bUseRPG;
    int _RPGAmmo;
    bool _bRPGAlreadyLoaded;
    bool _bFiniteShots;
    int _numShots;
    int _shotsLeft;
    bool _bDontFire;
    CRC _cDontFire;
    CTrigger _tFireTimer;
    CTrigger _tDontFire;
    CRC _cLocator;
    CRC _szOutOfAmmo;
    int _lFlags;
    int _nCurrentNode;
    bool _bSequential;
};

}  // namespace fswth
