#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierCoverWindowActionSetup : public CAIActionSetup {
public:
    CAISoldierCoverWindowActionSetup(const CAISoldierCoverWindowActionSetup &) = default;
    CAISoldierCoverWindowActionSetup(CAISoldier *, CAIManager::ActionData *);
    CAISoldierCoverWindowActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierCoverWindowActionSetup &operator=(const CAISoldierCoverWindowActionSetup &) = default;

    CAISoldierCoverWindowAction *_pType{};
    CAIManager::ActionData _ActionData{};
};

class CAISoldierCoverWindowAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierCoverWindowActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual CAIFormation *GetTargetFormation() override;
    virtual CAISoldierCoverWindowAction *GetSoldierCoverWindowPtr() override;
    bool InPosition();
    static ZeroVector3 FindRunBackPos(CAISoldier *pSoldier, CAICellEdge **ppOutEdge);
    static void KillIndoorMove(CAISoldier *pSoldier, bool bAllowSP);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CAISoldierCoverWindowActionSetup _Data{};
    CAIFormation _TargetFormation{};
    ZeroVector3 _StartPos{};
    CAICellEdge *_pStartEdge{};
    CCore *_pSwapper{};
    CAIActionHandle _MoveToWindow{};
    union {
        struct {
            unsigned int _bKillProof : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
