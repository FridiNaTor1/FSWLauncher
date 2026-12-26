#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSetCamera : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CSetCamera();
    virtual void OnActivate(bool Activated) override;
    bool OnRestore();
    void Show();     // for the player whose turn it is
    void Restore();
    static void Cleanup();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CRC _cEndOnTrigger;
    CRC _cLocation;
    CRC _cDirection;
    float _fBlendFactor;
    ZeroList<CRC> _cSlotList;
    float _fPriority;
    struct Current {
        float _fMaxPriority = -1.0f;
        CSetCamera *_pSetCamera = nullptr;
    };
    static local_players::PerPlayer<Current> s_Current;  // the original has one player to a machine
};

}  // namespace fswth
