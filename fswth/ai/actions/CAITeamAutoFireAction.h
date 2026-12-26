#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"

namespace fswth {

class CAITeamAutoFireActionSetup : public CAIActionSetup {
public:
    CAITeamAutoFireActionSetup(const CAITeamAutoFireActionSetup &) = default;
    CAITeamAutoFireActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData, MFireOrder::TFireType eFireType,
            MFireOrder::SectorsUsage eSectors, CAIActor *pPriorityTarget, MFireOrderSoldierInfo *pSoldierInfo,
            bool bAutoDefenders, ZeroVector3 *pFromPoint, bool bHotMove, bool bWasSplit);
    CAITeamAutoFireActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAITeamAutoFireActionSetup &operator=(const CAITeamAutoFireActionSetup &) = default;

    CAITeamAutoFireAction *_pType{};
    CAIManager::ActionData _ActionData{};
    MFireOrder::TFireType _eFireType{};
    MFireOrder::SectorsUsage _eSectors{};
    CAIActor *_pPriorityTarget{};
    MFireOrderSoldierInfo _SoldierInfo[5]{};
    ZeroVector3 _FromPoint{};
    union {
        struct {
            unsigned int _bAutoDefenders : 1;
            unsigned int _bFromPoint : 1;
            unsigned int _bHotMove : 1;
            unsigned int _bWasSplit : 1;
        };
        uint32_t _Flags;
    };
};

class CAITeamAutoFireAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAITeamAutoFireActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldier *ChoosePickupShooter(const ZeroVector3 &vOrigin, const ZeroVector3 &vDir);

    CAITeamAutoFireActionSetup _Data{};
    static CRC _TypeName;
};

}  // namespace fswth
