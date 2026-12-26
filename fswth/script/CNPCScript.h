#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CHumanScript.h"

namespace fswth {

class CNPCScript : public CHumanScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CNPCScript();
    virtual ~CNPCScript();
    virtual void OnActivate(bool Activated) override;
    void AddBehavior(CNPCBehavior *);
    int GetAnger();
    void SetAnger(int);
    virtual bool IsNPCScript() override;
    virtual CNPCBehavior *GetNPCBehavior() override;
    virtual void SetBehavior(CNPCBehavior *pNewBehavior) override;
    virtual void ChangeBehavior(CNPCBehavior *pNew);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Setup();
    void KillBehavior();

    CNPCBehavior *_pBehavior;
};

}  // namespace fswth
