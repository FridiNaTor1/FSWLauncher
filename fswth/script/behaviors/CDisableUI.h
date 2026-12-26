#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CDisableUI : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CDisableUI();
    bool OnDetectStateTrue();
    bool OnDetectStateFalse();
    static void Cleanup();
    static void LoadSaveUI(CBitStream *pStream, TLoadSavePass pass);
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    void DisableControls(bool bDisable);
    void DisablePlayerControls(bool bDisable);
    static void ReloadUI();
    static void ReloadPlayerUI();
    void StoreState(bool bState);
    int GetStateBit();

    CRC _cUI;
    CTrigger _tCondition;
    bool _bTap;
    bool _bHold;
    bool _bDisable;
    bool _bUpdate;
    static int _HUDStates;
};

}  // namespace fswth
