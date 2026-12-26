#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"

namespace fswth {

class CAITeamCoverWindowActionSetup : public CAIActionSetup {
public:
    CAITeamCoverWindowActionSetup(const CAITeamCoverWindowActionSetup &) = default;
    CAITeamCoverWindowActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData, const CFireSectorCone &kCone,
            bool bAutoAim, bool bAutoFire);
    CAITeamCoverWindowActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamCoverWindowActionSetup &operator=(const CAITeamCoverWindowActionSetup &) = default;

    CAITeamCoverWindowAction *_pType{};
    CAIManager::ActionData _ActionData{};
    CFireSectorCone _Cone{};
    union {
        struct {
            unsigned int _bAutoAim : 1;
            unsigned int _bAutoFire : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAITeamCoverWindowAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamCoverWindowActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual CAIFormation *GetTargetFormation() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CAITeamCoverWindowAction *GetCoverWindowPtr() override;
    CAITeam *GetRootTeam();
    CAITeam *GetWorkingTeam();

    CAITeamCoverWindowActionSetup _Data{};
    CAIFormation _TargetFormation{};
    CAIActionHandle _MoveActionH{};
    union {
        struct {
            unsigned int _bCovering : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
