#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScript.h"
#include "fswth/script/behaviors/CCivBehavior.h"

namespace fswth {

class CCivMoveToPoint : public CCivBehavior {
public:
    enum State : int {
        STATE_NONE, STATE_INIT, STATE_PREMOVE, STATE_MOVE, STATE_POSTMOVE,
    };

    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    virtual bool OnMove();
    virtual bool OnAnimate();
    virtual bool OnChange();
    virtual bool OnDeactivate();
    virtual bool OnPrefixAnimation();
    CCivMoveToPoint();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void AttachCivilian(CCore *pCore) override;
    virtual void DetachCivilian(CCore *pCore) override;

    CCivMoveToPoint::State _State;
    CLocator *_pPoint;
    CPath *_pPath;
    ScriptID _NewScript;
    CRC _cPointName;
    TMovePosture _MovePosture;
    CRC _cNewScript;
    CRC _cSetTrigger;
    char _sAnimation[80];
    bool _bStayActiveOnDestination;
    char _sPrefixAnimation[80];
};

}  // namespace fswth
