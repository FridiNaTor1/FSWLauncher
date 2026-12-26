#include "fswth/ai/actions/CAISoldierEndFireAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierEndFireAction::CreateNewInstance, "CAISoldierEndFireAction");
CRC CAISoldierEndFireAction::_TypeName;

bool CAISoldierEndFireAction::Init(CAISoldierEndFireActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _Flags = 0;
    _State = WAITFORIDLE;
    return true;
}

bool CAISoldierEndFireAction::Begin() {
    return CAIAction::Begin();
}

bool CAISoldierEndFireAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    CHuman *pHuman = pSoldier->_pSoldier;
    switch (_State) {
    case WAITFORIDLE: {
        if (pSoldier->_bMoving || pHuman->IsMoving() || pSoldier->GetPathActionPtr())
            return true;
        CAISoldierFireAction *pFire = static_cast<CAISoldierFireAction *>(_Parent.GetPtr());
        if (!pFire) {
            End(AER_COMPLETED);
            return true;
        }
        if (pFire->_Data._bStanding) {
            ZeroVector3 vPos = pFire->ComputeStandingCornerRecoveryPos();
            if (!pSoldier->PointReachable(vPos, pSoldier->GetFeetPos(), true, nullptr, nullptr, 0.2f, false, true,
                        false, CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true)) {
                if (CAICellEdge *pEdge = pFire->_Data._pCoverEdge) {
                    vPos.x -= pFire->_CoverDir.x * 0.5f;
                    vPos.y -= pFire->_CoverDir.y * 0.5f;
                    vPos.z -= pFire->_CoverDir.z * 0.5f;
                    CAISoldierPathActionSetup setup(*pSoldier, vPos, -pEdge->GetNormal(), MOVE_RUN, IDLE_RECOVER,
                            false, nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
                    CAIActionHandle actionH =
                            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
                    pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
                }
                _State = RECOVERING;
                return true;
            }
        }
        pFire->CornerRecovery();
        _State = RECOVERING;
        return true;
    }
    case RECOVERING:
        if (!pSoldier->IsIdle(IDLE_KNL) && !pSoldier->IsIdle(IDLE_KNL_SIGHT)) {
            if (!pSoldier->IsIdle(IDLE_RECOVER))
                return true;
            pHuman->QueueCustomAnim(CRC("sld1_Rec_S_to_knlSight_S"), nullptr, IDLE_RECOVER, IDLE_KNL_SIGHT, false,
                    false, nullptr);
            pSoldier->SetStopPosture(IDLE_KNL_SIGHT, true, true);
        }
        _State = IDLING;
        return true;
    case IDLING:
        if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE)
            End(AER_COMPLETED);
        return true;
    default:
        return true;
    }
}

void CAISoldierEndFireActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags);
}

void CAISoldierEndFireAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _Flags);
}

CAISoldierEndFireAction *CAISoldierEndFireAction::GetSoldierEndFirePtr() {
    return this;
}

CAISoldierEndFireActionSetup::CAISoldierEndFireActionSetup(CAISoldier *pSoldier)
    : CAIActionSetup(pSoldier) {
    // inlined
}

CAISoldierEndFireActionSetup::CAISoldierEndFireActionSetup() {}

CRC CAISoldierEndFireAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierEndFireAction::GetDebugName() const {
    return "CAISoldierEndFireAction";
}

CAIAction *CAISoldierEndFireAction::CreateNewInstance() {
    return new CAISoldierEndFireAction;
}

}  // namespace fswth
