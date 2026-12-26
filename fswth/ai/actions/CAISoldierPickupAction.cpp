#include "fswth/ai/actions/CAISoldierPickupAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Messages.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierPickupAction::CreateNewInstance, "CAISoldierPickupAction");
CRC CAISoldierPickupAction::_TypeName;

bool CAISoldierPickupAction::Init(CAISoldierPickupActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    CAISoldier *const pSoldier = GetSoldier();
    _State = _Data._bDrop ? STATE_DROPBODY : STATE_INIT;
    _DirectionIndex = 0;
    _Flags = 0;
    _SecureTime = 0.0f;
    if (!_Data._bDrop) {
        if (!_Data._pBody || !_Data._pBody->GetSoldier() ||
                _Data._pBody->GetAISoldier()->_bSecure || !_Data._pBody->GetSoldier()->IsInPickUpPosition())
            return false;
    } else {
        CCore *const pCarried = pSoldier->_pSoldier->GetSoldier()->_pCarriedBody;
        if (!_Data._pBody || !_Data._pBody->GetSoldier() || _Data._pBody->GetSoldier() != pCarried->GetSoldier())
            _Data._pBody = pCarried;
    }
    pSoldier->_bSelfPreservationLockout = true;
    _Data._pBody->GetAISoldier()->Secure();
    return true;
}

bool CAISoldierPickupAction::Begin() {
    CAIAction::Begin();
    CAISoldier *const pCarrier = GetSoldier();
    if (!_Data._bDrop) {
        CAISoldier *const pBody = _Data._pBody->GetAISoldier();
        if (!FindPickupPosition(pCarrier, pBody, _DestPos, _DestDir, _DirectionIndex)) {
            if (!_bFinished)
                End(AER_ABORTED);
            return true;
        }
        _DestDir = (pBody->GetWorldPos() - _DestPos).GetNormalizeXZ();
    }
    pCarrier->_bNoSighted = true;
    pCarrier->_bCanFaceWall = true;
    return true;
}

bool CAISoldierPickupAction::End(TActionEndReason kReason) {
    CAISoldier *const pSoldier = GetSoldier();
    if (kReason > AER_COMPLETED) {
        // From the moment he takes hold of the body nothing stops him.
        if (pSoldier && pSoldier->_bCantEngage)
            return false;
        if (CAISoldier *const pBody = _Data._pBody ? _Data._pBody->GetAISoldier() : nullptr)
            pBody->Unsecure();
    }
    if (pSoldier) {
        pSoldier->_bNoSighted = false;
        pSoldier->_bCanFaceWall = false;
        pSoldier->_bSelfPreservationLockout = false;
        pSoldier->_bCantEngage = false;
        pSoldier->_bCanCarryComment = true;
    }
    CAIAction::End(kReason);
    return true;
}

bool CAISoldierPickupAction::FindPickupPosition(CAISoldier *pCarrier, CAISoldier *pBody, ZeroVector3 &outA,
        ZeroVector3 &outDir, int &outDirectionIndex) {
    const ZeroVector3 bodyF = pBody->GetFeetPos();
    const ZeroVector3 bodyH = pBody->_pSoldier->GetHeadPos();
    ZeroVector3 bodyAxis(bodyH.x - bodyF.x, 0.0f, bodyH.z - bodyF.z);
    bodyAxis.NormalizeXZ();
    const ZeroVector3 feet = pCarrier->GetFeetPos();
    const ZeroVector3 body = pBody->GetWorldPos();
    ZeroList<ZeroVector3> options;
    ZeroList<int> directions;
    const auto Try = [&](const ZeroVector3 &kPos, int iDirection) {
        outA = kPos;
        if (pCarrier->PointReachable(outA, feet, false, nullptr, nullptr, 0.8f, false, false, false,
                    CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true)) {
            options.Prepend(outA);
            directions.Prepend(iDirection);
        }
    };
    // Beside him, at his other side, at his head and at his feet; the distances belong to the animations.
    const ZeroVector3 side(0.0f - bodyAxis.z, 0.0f, bodyAxis.x);
    Try({body.x + side.x * 1.1423f, body.y, body.z + side.z * 1.1423f}, 1);
    Try({body.x + side.x * -1.09474f, body.y, body.z + side.z * -1.09474f}, 3);
    Try({body.x + bodyAxis.x * 1.32771f, body.y, body.z + bodyAxis.z * 1.32771f}, 0);
    Try({body.x + bodyAxis.x * -1.73495f, body.y, body.z + bodyAxis.z * -1.73495f}, 2);
    if (!options.GetCount()) {
        outDir = pCarrier->GetStopFacing();
        outA = pBody->GetWorldPos();
        return true;
    }
    float closest = 1.0e36f;
    auto oit = directions.GetHead();
    for (auto it = options.GetHead(); it; ++it, ++oit) {
        const ZeroVector3 v = *it - feet;
        const float d = Zero_sqrt(v.x * v.x + v.y * v.y + v.z * v.z);
        if (d < closest) {
            closest = d;
            outA = *it;
            outDirectionIndex = *oit;
        }
    }
    outDir = (body - feet).GetNormalizeXZ();
    return true;
}

bool CAISoldierPickupAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pSoldier = GetSoldier();
    CAISoldier *const pBody = _Data._pBody ? _Data._pBody->GetAISoldier() : nullptr;
    if ((pSoldier && pSoldier->IsOut()) || !pBody) {
        End(AER_ABORTED);
        return true;
    }
    CHuman *const pHuman = pSoldier->_pSoldier;
    const TIdlePosture kAny = IDLE_NONE;
    switch (_State) {
    case STATE_INIT:
        _State = STATE_MOVETOBODY;
        break;
    case STATE_MOVETOBODY: {
        CAISoldierPathActionSetup setup(*pSoldier, _DestPos, _DestDir,
                2.5f < Distance(pSoldier->GetFeetPos(), _DestPos) ? MOVE_RUN : MOVE_WLK, IDLE_STD, false, nullptr,
                nullptr, false, false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle h = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
        pSoldier->QueueAction(h, AQT_DEFAULT, nullptr, false);
        _State = STATE_CHECKANDGATHERBODY;
        break;
    }
    case STATE_CHECKANDGATHERBODY: {
        if (!pSoldier->IsFinished(this, AQT_DEFAULT))
            break;
        _bCinematicStarted = true;
        pSoldier->_bCantEngage = true;
        static const char *const kPickups[] = {"sld1_stdN_toCarrySecure", "sld1_stdE_toCarrySecure",
                "sld1_stdS_toCarrySecure", "sld1_stdW_toCarrySecure"};
        pHuman->GetSoldier()->SetCarriedBody(_Data._pBody);
        pHuman->QueueCustomAnim(CRC(kPickups[_DirectionIndex]), nullptr, IDLE_STD, kAny, false, false, nullptr);
        // Face up or face down
        const bool bFlip = pBody->_pSoldier->_pCtHead->_WorldMtx.front___.y > 0.0f;
        pHuman->QueueCustomAnim(bFlip ? CRC("sld1_carrySecure_flip") : CRC("sld1_carrySecure_toAid"), nullptr, kAny,
                kAny, false, false, nullptr);
        pHuman->QueueCustomAnim(pBody->IsDead() ? CRC("sld1_aid_death_toSecure") : CRC("sld1_aid_lives_toSecure"),
                nullptr, kAny, kAny, false, false, nullptr);
        pHuman->QueueCustomAnim(CRC("sld1_aid_toCarryKnl"), nullptr, kAny, IDLE_KNL_CARRY, false, false, nullptr);
        pSoldier->SetStopPosture(IDLE_KNL_CARRY, true, true);
        MPickedUpMessage msg;
        msg._pCore = _Data._pBody;
        SendMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
        _SecureTime = 0.0f;
        pSoldier->_bCanCarryComment = false;
        _State = STATE_SECURING;
        break;
    }
    case STATE_SECURING:
        _SecureTime += dt;
        if (_SecureTime > 11.0f)
            _State = STATE_PICKINGUP;
        break;
    case STATE_PICKINGUP:
        if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE)
            End(AER_COMPLETED);
        break;
    case STATE_DROPBODY:
        if (!pSoldier->IsFinished(this, AQT_DEFAULT))
            break;
        pHuman->GetSoldier()->_bDropping = true;
        pHuman->QueueCustomAnim(CRC("sld1_carryKnl_toCarrySecure"), nullptr, IDLE_KNL_CARRY, IDLE_NONE, false, false,
                nullptr);
        pHuman->QueueCustomAnim(CRC("sld1_carrySecure_toStd_W"), nullptr, IDLE_NONE, IDLE_STD, false, false, nullptr);
        pSoldier->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(IDLE_STD);
        _State = STATE_DROPPINGBODY;
        break;
    case STATE_DROPPINGBODY: {
        if (pHuman->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        if (pBody->IsOut()) {
            pBody->_bSecure = false;
            CAITeam *const pTeam = pBody->GetTeam();
            const auto *const pStation = CCASEVACManager::Get().Find(pTeam, pBody->GetWorldPos());
            if (pStation && pStation->_bAutoHeal && pBody->_pSoldier->_DmgState != DMG_DEAD) {
                // At an aid station that heals at once: back on his feet, and to his team if it is near.
                pBody->SetDamageState(DMG_NONE, nullptr, true, static_cast<DAMAGE_SCORE_TYPE>(7));
                pBody->_pSoldier->QueueCustomAnim(CRC("sld1_aided_toStd"), nullptr, IDLE_NONE, IDLE_STD, false, true,
                        nullptr);
                pBody->SetStopPosture(IDLE_STD, true, true);
                if (pTeam) {
                    const ZeroVector3 leaderfeetpos = pTeam->GetRoot()->GetLeader()->GetFeetPos();
                    const ZeroVector3 bodyfeetpos = pBody->GetFeetPos();
                    const float dx = bodyfeetpos.x - leaderfeetpos.x, dz = bodyfeetpos.z - leaderfeetpos.z;
                    if (!pTeam->GetRoot()->_bSplit && Zero_sqrt(dx * dx + dz * dz) < 15.0f)
                        CAIManager::Get().AddSoldier(pBody, pTeam->GetRoot()->_Label, false, false, true, false);
                    else
                        pBody->_bRejoinTeam = true;
                }
            }
        }
        pHuman->GetSoldier()->SetCarriedBody(nullptr);
        End(AER_COMPLETED);
        break;
    }
    default:
        break;
    }
    return true;
}

void CAISoldierPickupActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pBody);
    LoadSave_Values(pStream, pass, _Flags);
}

void CAISoldierPickupAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _DirectionIndex, _SecureTime, _DestPos, _DestDir, _Flags);
}

TAIActionQueueType CAISoldierPickupAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAISoldierPickupActionSetup::CAISoldierPickupActionSetup(CAISoldier *pSoldier, CCore *pBody, bool bDrop)
    : CAIActionSetup(pSoldier) {
    // inlined
    _pBody = pBody;
    _bDrop = bDrop;
}

CAISoldierPickupActionSetup::CAISoldierPickupActionSetup() {}

CRC CAISoldierPickupAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierPickupAction::GetDebugName() const {
    return "CAISoldierPickupAction";
}

CAIAction *CAISoldierPickupAction::CreateNewInstance() {
    return new CAISoldierPickupAction;
}

}  // namespace fswth
