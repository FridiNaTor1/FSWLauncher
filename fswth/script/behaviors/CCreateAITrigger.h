#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class LookAhead {
public:
    LookAhead();

    char _buf[256];
    int _age;
};

class CCreateAITrigger : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateAITrigger();
    bool OnDetectStateTrue();
    bool OnDetectStateFalse();
    static bool GetLookAhead();
    static void AddLookAhead(void *buf, int size);
    static void Update(float fDelta);
    static void Cleanup();
    static void ForceUpdate();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    void SetManualTrigger(bool bValue);
    bool DetectAIState();
    bool CheckLookAhead();
    void ResolveCore(bool bForceUpdate);

    CRC _cManualTriggerName;
    CRC _cAIAction;
    CRC _cCharacter;
    CTrigger _tAlways;
    CCore *_pCore;
    int _framesWaitingForNetwork;
    static ZeroList<LookAhead *> s_LookAheadActions;
    static bool s_bLookAhead;
    static ZeroList<CCreateAITrigger *> s_AllBehaviors;
};

}  // namespace fswth
