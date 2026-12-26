#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/behaviors/COpforBehavior.h"

namespace fswth {

class CMoveAlongPath : public COpforBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CMoveAlongPath(CMoveAlongPath &) = default;
    CMoveAlongPath();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnSeeThreat();
    bool OnNextPoint();
    bool OnFire();
    bool OnFinished();
    bool OnArrived();
    bool OnChange();
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    int EnumFireType(const char *sFireType);
    TMovePosture EnumRunType(const char *sRunType);
    int increment();
    CMoveAlongPath &operator=(const CMoveAlongPath &) = default;

    int _index;
    int _max;
    CPath *_pPath;
    CRC _pathName;
    CTrigger _tTrigger;
    CRC _cReactionScript;
    CRC _cFinishedScript;
    CRC _cShootingType;
    ScriptID _FinishedScriptID;
    ScriptID _ReactionScriptID;
    bool _bWaitAndSee;
    bool _bLoop;
    bool _bReaction;
    float _delay;
    int _fireMode;
    TMovePosture _runType;
    char _sAnimation[32];
    bool _bAnimated;
};

}  // namespace fswth
