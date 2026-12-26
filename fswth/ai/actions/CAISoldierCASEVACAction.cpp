#include "fswth/ai/actions/CAISoldierCASEVACAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

// What a man on his way to the medic does not do.
static void SetBusyWithAid(CAISoldier *pSoldier, bool bBusy) {
    pSoldier->_bNoSighted = bBusy;
    pSoldier->_bSelfPreservationLockout = bBusy;
    pSoldier->_bCantEngage = bBusy;
}

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierCASEVACAction::CreateNewInstance, "CAISoldierCASEVACAction");
CRC CAISoldierCASEVACAction::_TypeName;

bool CAISoldierCASEVACAction::Init(CAISoldierCASEVACActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _bCASEVACRef = false;
    _bPlayedCinematic = false;
    CCASEVAC *pCasevac = CCASEVACManager::Get().GetCasevac(_Data._CasevacID);
    if (!pCasevac)
        return false;
    if (!_Data._bTarget)
        _Data._Target = pCasevac->_Position;
    CAISoldier *pSoldier = GetSoldier();
    if (!pSoldier || !pSoldier->FindReachablePoint(_Data._Target, 2.0f, 0.4f, false, nullptr))
        return false;
    _bCarrying = pSoldier->IsCarrying();
    if (_bCarrying) {
        CAISoldier *pMedic = pCasevac->GetMedicAI();
        if (!pMedic || pMedic->IsOut())
            return false;
    }
    _bCanRefill = true;
    if (_Data._bLiveForm)
        End(AER_COMPLETED);
    return true;
}

bool CAISoldierCASEVACAction::Begin() {
    CAIAction::Begin();
    if (_Data._bLiveForm)
        return true;
    CCASEVAC *pCasevac = CCASEVACManager::Get().GetCasevac(_Data._CasevacID);
    if (!pCasevac) {
        _State = STATE_FINISHED;
        End(AER_ABORTED);
        return true;
    }
    _bCASEVACRef = true;
    pCasevac->AddRef();
    _State = STATE_INIT;
    return true;
}

bool CAISoldierCASEVACAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    CCASEVAC *pCasevac = CCASEVACManager::Get().GetCasevac(_Data._CasevacID);
    if (!pCasevac) {
        End(AER_ABORTED);
        return true;
    }
    const auto Walk = [&](const ZeroVector3 &target, const ZeroVector3 &dir, TMovePosture posture) {
        CAISoldierPathActionSetup setup(*pSoldier, target, dir, posture, IDLE_STD, false, nullptr, nullptr, false, false,
                false, false, false, false, nullptr, 0.0f);
        CAIActionHandle actionH =
                CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
        pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    };
    const auto AfterDrop = [&]() { return _bCanRefill ? STATE_MOVETOAMMOBOX : STATE_FINISHED; };
    switch (_State) {
    case STATE_INIT:
        if (!_bCarrying) {
            _State = STATE_MOVETOAMMOBOX;
            break;
        }
        Walk(_Data._Target, (_Data._Target - pSoldier->GetFeetPos()).GetNormalizeXZ(), _Data._MovePosture);
        _State = STATE_CASEVACCHECK;
        break;
    case STATE_CASEVACCHECK: {
        if (!pSoldier->IsFinished(this, AQT_DEFAULT))
            break;
        CAISoldier *pMedic = pCasevac->GetMedicAI();
        const bool bMedic = pMedic && !pMedic->IsOut();
        if (!bMedic && !pCasevac->_bAutoHeal) {
            _State = STATE_FINISHED;
            break;
        }
        if (pSoldier->_pSoldier->_DmgState != DMG_NONE)
            pSoldier->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
        _State = bMedic ? STATE_DROP : STATE_FINISHED;
        break;
    }
    case STATE_DROP: {
        if (!pSoldier->IsFinished(this, AQT_DEFAULT))
            break;
        SetBusyWithAid(pSoldier, true);
        CSoldier *pHuman = pSoldier->_pSoldier->GetSoldier();
        if (!pHuman->_pCarriedBody || !pHuman->_pCarriedBody->GetSoldier()) {
            _State = AfterDrop();
            break;
        }
        pHuman->_bDropping = true;
        pHuman->QueueCustomAnim(CRC("sld1_carryKnl_toCarrySecure"), nullptr, IDLE_KNL_CARRY, IDLE_NONE, false, false,
                nullptr);
        pHuman->QueueCustomAnim(CRC("sld1_carrySecure_toStd_S"), nullptr, IDLE_NONE, IDLE_STD, false, false, nullptr);
        ZeroVector3 dir;
        pSoldier->GetCurrFacing(&dir);
        pSoldier->SetStopPosture(IDLE_STD, true, false);
        pSoldier->SetStopFacing(dir);
        _State = STATE_DROPPINGBODY;
        break;
    }
    case STATE_DROPPINGBODY: {
        CSoldier *pHuman = pSoldier->_pSoldier->GetSoldier();
        if (pHuman->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        CSoldier *pBody = pHuman->_pCarriedBody ? pHuman->_pCarriedBody->GetSoldier() : nullptr;
        if (pBody) {
            CAISoldier *pInjured = pBody->_pAISoldier;
            if (pInjured->GetTeam() && pInjured->IsKOd()) {
                pInjured->_bSecure = 0;
                _pKOd = pInjured->_pCore;
                pCasevac->AddInjured(_pKOd);
            }
            pHuman->SetCarriedBody(nullptr);
            SetBusyWithAid(pSoldier, false);
        }
        _State = AfterDrop();
        break;
    }
    case STATE_MOVETOAMMOBOX: {
        if (pCasevac->_bGettingAmmo)
            break;
        ZeroVector3 DestPos, DestDir;
        if (pCasevac->_pAmmoProp) {
            ZeroObject *pLocator = pCasevac->_pAmmoProp->Find("Restocking_locator");
            if (!pLocator) {
                _State = STATE_FINISHED;
                break;
            }
            const ZeroMatrix &world = pLocator->_WorldMtx;
            DestPos = ZeroVector3(world.posit___.x, 0.0f, world.posit___.z);
            DestDir = ZeroVector3(0.0f - world.front___.z, 0.0f, world.front___.x);
        } else {
            CAISoldier *pSupplier = pCasevac->GetAmmoCharacterAI();
            if (!pSupplier) {
                _State = STATE_FINISHED;
                break;
            }
            ZeroVector3 kAmmoSupplierPos = pSupplier->GetFeetPos();
            DestPos = pSoldier->FindTarget(kAmmoSupplierPos, 1.45f, false, nullptr);
            DestDir = (kAmmoSupplierPos - DestPos).GetNormalizeXZ();
        }
        pCasevac->_bGettingAmmo = true;
        Walk(DestPos, DestDir, Distance(pSoldier->GetFeetPos(), DestPos) > 2.5f ? MOVE_RUN : MOVE_WLK);
        if (!pCasevac->_pAmmoProp) {
            if (CAISoldier *pSupplier = pCasevac->GetAmmoCharacterAI()) {
                pSupplier->SetStopFacing(-DestDir);
                pSupplier->SetStopPosture(IDLE_STD, true, true);
            }
        }
        _State = STATE_LOADUPAMMO;
        break;
    }
    case STATE_LOADUPAMMO:
        if (!pSoldier->IsFinished(this, AQT_DEFAULT))
            break;
        SetBusyWithAid(pSoldier, true);
        if (pCasevac->_pAmmoProp) {
            pSoldier->_pSoldier->_crcProp = pCasevac->_pAmmoProp->id;
            pSoldier->_pSoldier->QueueCustomAnim(CRC("sld1_casevac_restock"), nullptr, IDLE_STD, IDLE_STD, false, false,
                    nullptr);
            pSoldier->SetStopPosture(IDLE_STD, true, true);
            if (ZeroObject *pDoor = pCasevac->_pAmmoProp->Find(CRC("door_back")))
                _DoorMat = pDoor->_LocalMtx;
        } else if (pCasevac->_pAmmoCharacter) {
            pSoldier->_pSoldier->QueueCustomAnim(CRC("sld1_ammoExchange_Recieving"), nullptr, IDLE_STD, IDLE_STD, false,
                    false, nullptr);
            pSoldier->SetStopPosture(IDLE_STD, true, true);
            CAISoldier *pSupplier = pCasevac->GetAmmoCharacterAI();
            pSupplier->_pSoldier->QueueCustomAnim(CRC("sld1_ammoExchange_Giving"), nullptr, IDLE_STD, IDLE_STD, false,
                    false, nullptr);
            pSupplier->SetStopPosture(IDLE_STD, true, true);
        }
        _State = STATE_LOADINGUPAMMO;
        break;
    case STATE_LOADINGUPAMMO:
        // (every step of it counts, as in the original)
        CScoreManager::s_pMe->Increment(0x13, pSoldier->_pCore->_cFaction, 1);
        if (pSoldier->_pSoldier->_pAnim->_Mode == CHuman::MODE_IDLE) {
            SetBusyWithAid(pSoldier, false);
            pCasevac->_bGettingAmmo = false;
            _State = STATE_FINISHED;
        }
        break;
    default:
        break;
    }
    if (_State == STATE_FINISHED)
        End(AER_COMPLETED);
    return true;
}

bool CAISoldierCASEVACAction::End(TActionEndReason reason) {
    CAIAction::End(reason);
    if (_Data._bLiveForm)
        return true;
    CAISoldier *pSoldier = GetSoldier();
    CCASEVAC *pCasevac = CCASEVACManager::Get().GetCasevac(_Data._CasevacID);
    if (reason > AER_COMPLETED) {
        if (_State == STATE_LOADUPAMMO) {
            if (pCasevac)
                pCasevac->_bGettingAmmo = false;
        } else if (_State == STATE_LOADINGUPAMMO) {
            if (pCasevac) {
                CAISoldier *pSupplier = pCasevac->GetAmmoCharacterAI();
                if (pSupplier && !pSupplier->IsOut())
                    pSupplier->_pSoldier->ResetIdle();
                pCasevac->_bGettingAmmo = false;
            }
            SetBusyWithAid(pSoldier, false);
        }
    }
    if (_bCASEVACRef && pCasevac)
        pCasevac->RemRef();
    return true;
}

void CAISoldierCASEVACActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _bLiveForm, _bTarget, _Target, _MovePosture, _CasevacID);
}

void CAISoldierCASEVACAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pKOd);
    LoadSave_Values(pStream, pass, _State, _bCarrying, _DoorMat, _bCanRefill, _RefillRate, _bPlayedCinematic,
            _bCASEVACRef);
}

TAIActionQueueType CAISoldierCASEVACAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

bool CAISoldierCASEVACAction::CarryingWounded(CAITeam *) {
    UNPORTED_RETURN("CAISoldierCASEVACAction::CarryingWounded", bool);  // inlined
}

CAISoldier *CAISoldierCASEVACAction::ChooseResupplier(CAITeam *, bool) {
    UNPORTED_RETURN("CAISoldierCASEVACAction::ChooseResupplier", CAISoldier *);  // inlined
}

CAISoldierCASEVACActionSetup::CAISoldierCASEVACActionSetup(CAISoldier &Soldier, TMovePosture MovePosture, int
        CasevacID, ZeroVector3 *pTarget)
    : CAIActionSetup(&Soldier) {
    _bLiveForm = false;  // inlined
    _bTarget = pTarget != nullptr;
    if (pTarget)
        _Target = *pTarget;
    _MovePosture = MovePosture;
    _CasevacID = CasevacID;
}

CAISoldierCASEVACActionSetup::CAISoldierCASEVACActionSetup(CAISoldier &Soldier, CAIManager::ActionData *, TMovePosture,
        int)
    : CAIActionSetup(&Soldier) {
    UNPORTED("CAISoldierCASEVACActionSetup::CAISoldierCASEVACActionSetup");  // inlined
}

CAISoldierCASEVACActionSetup::CAISoldierCASEVACActionSetup() {}

CRC CAISoldierCASEVACAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierCASEVACAction::GetDebugName() const {
    return "CAISoldierCASEVACAction";
}

CAIAction *CAISoldierCASEVACAction::CreateNewInstance() {
    return new CAISoldierCASEVACAction;
}

}  // namespace fswth
