#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/CAIManager.h"

namespace fswth {

class CAIBuddyTeamMoveActionSetup : public CAIActionSetup {
public:
    CAIBuddyTeamMoveActionSetup(const CAIBuddyTeamMoveActionSetup &) = default;
    CAIBuddyTeamMoveActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData,
            CAIFormationManager::TFormationType kFormation, bool bScout, bool bShootEnRoute, float fExtraFitment,
            bool bAllowLocalFitment);
    CAIBuddyTeamMoveActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIBuddyTeamMoveActionSetup &operator=(const CAIBuddyTeamMoveActionSetup &) = default;

    CAIBuddyTeamMoveAction *_pType{};
    CAIManager::ActionData _ActionData{};
    CAIFormationManager::TFormationType _Formation{};
    float _ExtraFitment{};
    union {
        struct {
            unsigned int _bScout : 1;
            unsigned int _bShootEnRoute : 1;
            unsigned int _bAllowLocalFitment : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAIBuddyTeamMoveAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAIBuddyTeamMoveActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason reason) override;
    virtual CAIFormation *GetTargetFormation() override;
    virtual CAIBuddyTeamMoveAction *GetBuddyTeamMovePtr() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool IsScouting();
    CAISoldier *GetScout();

    CAIBuddyTeamMoveActionSetup _Data{};
    CAIFormation _TargetFormation{};
    CAIFormation _StartFormation{};
    float _OriginalFOV{};
    CCore *_pScout{};
    union {
        struct {
            unsigned int _bScoutingReturn : 1;
            unsigned int _bBeginScouting : 1;
            unsigned int _bToCorner : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
