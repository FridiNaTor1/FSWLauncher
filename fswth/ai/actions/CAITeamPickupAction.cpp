#include "fswth/ai/actions/CAITeamPickupAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Messages.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamPickupAction::CreateNewInstance, "CAITeamPickupAction");
CRC CAITeamPickupAction::_TypeName;

bool CAITeamPickupAction::Init(CAITeamPickupActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _bCinematicStarted = false;
    CAITeam *const pTeam = GetTeam();
    _DirectionIndex = 0;
    _SecureTime = 0.0f;
    _State = _Data._bDrop ? STATE_DROPBODY : STATE_INIT;
    const bool bLive = _Data._ActionData.bLiveForm;
    CCore *const pBody = _Data._ActionData.pSoldierCore;
    CAISoldier *const pBodyAI = pBody->_pActor ? pBody->_pActor->GetSoldierPtr() : nullptr;
    if (!pBodyAI)
        return false;
    if (!bLive && !_Data._bDrop && pBodyAI->_bSecure)
        return false;
    _pCarrier = ChooseCarrier(pTeam, bLive ? -1 : _Data._ActionData.kBuddyTeam, _Data._bDrop);
    if (!_pCarrier || !pBodyAI->_pSoldier->GetSoldier()->IsInPickUpPosition())
        return false;
    if (bLive) {
        const bool bFound = SetupFormation();
        End(AER_COMPLETED);
        return bFound;
    }
    _pCarrier->GetAISoldier()->_bSelfPreservationLockout = true;
    pTeam->_MoveActionDepth++;
    pBody->GetAISoldier()->Secure();
    return true;
}

CCore *CAITeamPickupAction::ChooseCarrier(CAITeam *pTeam, int kBuddyTeam, bool bDrop) {
    CAITeam *const pMembers = kBuddyTeam >= 0 ? pTeam->GetRoot()->_pBuddyTeams[kBuddyTeam] : pTeam;
    for (int i = 1; i <= 4; i++) {
        CAISoldier *const pSoldier = pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(i), pTeam->_bSplit);
        if (!pSoldier)
            continue;
        CCore *const pCore = pSoldier->_pCore;
        if (kBuddyTeam != -1 && !pMembers->_Soldiers.Find(pCore))
            continue;
        CSoldier *const pMan = pSoldier->_pSoldier->GetSoldier();
        if (bDrop ? pMan && pMan->_pCarriedBody : !pMan || !pMan->_pCarriedBody)
            return pCore;
    }
    return nullptr;
}

bool CAITeamPickupAction::Begin() {
    CAIAction::Begin();
    const auto Say = [&](TVOMacroEventType kType) {
        MVOMacroEvent vo;
        vo._Type = kType;
        vo._TeamHandle = _TeamHandle;
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    };
    if (!_Data._bDrop && !SetupFormation()) {
        if (!_Data._ActionData.bLiveForm)
            Say(VOMACROEVENT_NEGATIVE);
        if (!_bFinished)
            End(AER_ABORTED);
        return true;
    }
    if (!_Data._ActionData.bLiveForm) {
        _pCarrier->GetAISoldier()->_bCanFaceWall = true;
        _pCarrier->GetAISoldier()->_bNoSighted = true;
    }
    if (!_bFinished && !_Data._ActionData.bLiveForm)
        Say(VOMACROEVENT_AFFIRMATIVE);
    return true;
}

void CAITeamPickupAction::ChildDied(CAIAction *pAction, TActionEndReason kReason) {
    if (kReason == AER_ABORTED && _State <= STATE_CHECKANDGATHERBODY)
        End(AER_ABORTED);
}

bool CAITeamPickupAction::End(TActionEndReason kReason) {
    CAITeam *const pTeam = GetTeam();
    if (pTeam) {
        if (!_Data._ActionData.bLiveForm) {
            CAISoldier *const pCarrier = _pCarrier ? _pCarrier->GetAISoldier() : nullptr;
            if (kReason > AER_COMPLETED)
                if (CAISoldier *const pBody = _Data._ActionData.pSoldierCore->GetAISoldier())
                    pBody->Unsecure();
            if (pCarrier) {
                pCarrier->_bNoSighted = false;
                pCarrier->_bCanFaceWall = false;
                pCarrier->_bSelfPreservationLockout = false;
                pCarrier->_bCantEngage = false;
                pCarrier->_bCanCarryComment = true;
            }
            pTeam->_MoveActionDepth--;
            _EventAnimSet = nullptr;
        }
        CAIAction::End(kReason);
    }
    return true;
}

bool CAITeamPickupAction::FindPickupPosition(CAISoldier *pCarrier, CAISoldier *pBody, ZeroVector3 &outA,
        ZeroVector3 &outDir, int &outDirectionIndex) {
    const ZeroVector3 bodyF = pBody->GetFeetPos();
    const ZeroVector3 bodyH = pBody->_pSoldier->GetHeadPos();
    ZeroVector3 bodyAxis(bodyH.x - bodyF.x, 0.0f, bodyH.z - bodyF.z);
    bodyAxis.NormalizeXZ();
    const ZeroVector3 feet = pCarrier->GetFeetPos();
    const ZeroVector3 body = pBody->GetWorldPos();
    ZeroList<ZeroVector3> options;
    ZeroList<int> directions;
    const auto Free = [&](const ZeroVector3 &kPos) {
        CAICellmap &cellmap = CAICellmap::Get();
        CAICell *const pCell = cellmap.GetCell(kPos, nullptr, 2.0f);
        if (!pCell || pCell->IsBlocked() || pCell->IsStairs())
            return false;
        if (Zero_abs(kPos.x - feet.x) <= 0.001f && Zero_abs(kPos.y - feet.y) <= 0.001f &&
                Zero_abs(kPos.z - feet.z) <= 0.001f)
            return true;
        float fDistance;
        if (cellmap.GetEdgeDataNearPoint(kPos, nullptr, pCell, nullptr, nullptr, nullptr, &fDistance, nullptr, nullptr,
                    nullptr, nullptr) && fDistance < 0.8f)
            return false;
        CAICell *const pFeetCell = cellmap.GetCell(feet, nullptr, 2.0f);
        return !pFeetCell || pFeetCell->IsIndoor() == pCell->IsIndoor();
    };
    const auto Try = [&](const ZeroVector3 &kPos, int iDirection) {
        outA = kPos;
        if (Free(outA)) {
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

bool CAITeamPickupAction::SetupFormation() {
    CAITeam *const pTeam = GetTeam();
    CAISoldier *const pBody = _Data._ActionData.pSoldierCore->GetAISoldier();
    CAISoldier *const pCarrier = _pCarrier->GetAISoldier();
    const bool bLive = _Data._ActionData.bLiveForm;
    if (ComputeBodyFormation(pTeam, _Data._ActionData.kBuddyTeam, bLive, pCarrier, pBody, _Data._ActionData.Target,
                _TargetFormation, _DirectionIndex))
        return true;
    if (!bLive) {
        MVOMacroEvent vo;
        vo._Type = VOMACROEVENT_NEGATIVE;
        vo._TeamHandle = _TeamHandle;
        SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        MActionSetupFailed msg;
        msg._Team = pTeam->_Label;
        msg._BuddyTeam = static_cast<BuddyTeam>(_Data._ActionData.kBuddyTeam);
        // The original leaves the rest unset: always what the voice line had in its place
        msg._bNoGoZone = true;
        msg._crcCinematic = CRC();
        msg._bCommonCinematic = false;
        msg._CID = 0;
        DispatchMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
    }
    End(AER_ABORTED);
    return false;
}

bool CAITeamPickupAction::ComputeBodyFormation(CAITeam *pTeam, int kBuddyTeam, bool bLiveForm, CAISoldier *pCarrier,
        CAISoldier *pBody, const ZeroVector3 &vOrigin, CAIFormation &outFormation, int &outDirectionIndex) {
    const bool bHaveSplit = pTeam->_bSplit;
    CAITeam *pMembers = pTeam;
    if (bHaveSplit && kBuddyTeam >= 0)
        pMembers = pTeam->_pBuddyTeams[kBuddyTeam];
    // While the player moves the cursor the same question comes every frame.
    static ZeroVector3 sBodyPosCache(0.0f, 0.0f, 0.0f), sCarrierPosCache(0.0f, 0.0f, 0.0f), sPosCache(0.0f, 0.0f, 0.0f);
    static ZeroVector3 sDirCache(0.0f, 0.0f, 0.0f);
    static int sDirIndexCache;
    const auto Near = [](const ZeroVector3 &a, const ZeroVector3 &b) {
        return Zero_abs(a.x - b.x) <= 0.05f && Zero_abs(a.y - b.y) <= 0.05f && Zero_abs(a.z - b.z) <= 0.05f;
    };
    ZeroVector3 posA, dirA;
    if (bLiveForm && Near(sBodyPosCache, pBody->GetWorldPos()) && Near(sCarrierPosCache, pCarrier->GetFeetPos())) {
        posA = sPosCache;
        outDirectionIndex = sDirIndexCache;
    } else {
        if (!FindPickupPosition(pCarrier, pBody, posA, dirA, outDirectionIndex))
            return false;
        sBodyPosCache = pBody->GetWorldPos();
        sCarrierPosCache = pCarrier->GetFeetPos();
        sPosCache = posA;
        sDirCache = dirA;
        sDirIndexCache = outDirectionIndex;
    }
    dirA = (sBodyPosCache - posA).GetNormalizeXZ();
    ZeroList<ZeroVector3> pickupAreaList;
    pickupAreaList.Prepend(posA);
    posA = posA - vOrigin;
    outFormation.Setup(pMembers->FindHandle(), CAIFormationManager::BODY, dirA, dirA, bLiveForm, false);
    const unsigned short iPos = pCarrier->_FormationPos;
    outFormation._Offsets[iPos] = posA;
    outFormation._Facings[iPos] = dirA;
    outFormation._Included[iPos] = false;
    outFormation.FitToBody(dirA, vOrigin, &pickupAreaList);
    outFormation._Included[iPos] = true;
    if (!bHaveSplit && kBuddyTeam >= 0)
        outFormation.ExcludeForTeamSize(pTeam->ComputeBuddyTeamSize(kBuddyTeam));
    return true;
}

bool CAITeamPickupAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAITeam *pTeam = GetTeam();
    if (_Data._ActionData.kBuddyTeam >= 0)
        pTeam = pTeam->_pBuddyTeams[_Data._ActionData.kBuddyTeam];
    CAISoldier *const pCarrier = _pCarrier ? _pCarrier->GetAISoldier() : nullptr;
    CCore *const pBody = _Data._ActionData.pSoldierCore;
    if (!pCarrier || pCarrier->IsOut() || !pBody->GetAISoldier()) {
        End(AER_ABORTED);
        return true;
    }
    CHuman *const pHuman = pCarrier->_pSoldier;
    const TIdlePosture kAny = IDLE_NONE;
    switch (_State) {
    case STATE_INIT:
        _State = STATE_MOVETOBODY;
        break;
    case STATE_MOVETOBODY: {
        CAITeamMoveFormationActionSetup setup(*pTeam, &_Data._ActionData, CAIFormationManager::VEE, true, false, false,
                nullptr, true, false, true, false, &_TargetFormation, false, nullptr, false, true, false, 0.0f, true,
                false, IDLE_NONE, false, false);
        CAIActionHandle h = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
        pTeam->QueueAction(h, AQT_DEFAULT, nullptr, false);
        AddLightweightChild(h);
        _EventAnimSet = CEventAnimSet::Create(CRC("EVENT_Pickup"));
        _State = STATE_CHECKANDGATHERBODY;
        break;
    }
    case STATE_CHECKANDGATHERBODY: {
        const ZeroVector3 dest = _TargetFormation._Offsets[pCarrier->_FormationPos] + _TargetFormation._Origin;
        const ZeroVector3 feet = pCarrier->GetFeetPos();
        if (!pCarrier->IsFinished(nullptr, AQT_DEFAULT) || !CAISoldier::CloseToPoint(feet, dest, 0.2f) ||
                !_EventAnimSet->_pCinData->_bDone)
            break;
        _bAtomic = true;
        pCarrier->_bCantEngage = true;
        static const char *const kPickups[] = {"sld1_stdN_toCarrySecure", "sld1_stdE_toCarrySecure",
                "sld1_stdS_toCarrySecure", "sld1_stdW_toCarrySecure"};
        pHuman->GetSoldier()->SetCarriedBody(pBody);
        AnimationSet *const pSet = _EventAnimSet->GetCustomAnimSet(pHuman);
        pHuman->QueueCustomAnim(CRC(kPickups[_DirectionIndex]), pSet, IDLE_STD, kAny, false, false, nullptr);
        // Face up or face down
        const bool bFlip = pBody->GetSoldier()->_pCtHead->_WorldMtx.front___.y > 0.0f;
        pHuman->QueueCustomAnim(bFlip ? CRC("sld1_carrySecure_flip") : CRC("sld1_carrySecure_toAid"), pSet, kAny, kAny,
                false, false, nullptr);
        pHuman->QueueCustomAnim(CRC("sld1_aid_toCarryKnl"), pSet, kAny, IDLE_KNL_CARRY, false, false, nullptr);
        pCarrier->SetStopPosture(IDLE_KNL_CARRY, true, true);
        MPickedUpMessage msg;
        msg._pCore = pBody;
        SendMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get().GetID());
        _SecureTime = 0.0f;
        pCarrier->_bCanCarryComment = false;
        _State = STATE_SECURING;
        break;
    }
    case STATE_SECURING:
        _SecureTime += dt;
        _State = STATE_PICKINGUP;
        break;
    case STATE_PICKINGUP:
        if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE)
            End(AER_COMPLETED);
        break;
    case STATE_DROPBODY: {
        if (!pCarrier->IsFinished(nullptr, AQT_DEFAULT))
            break;
        pHuman->GetSoldier()->_bDropping = true;
        _EventAnimSet = CEventAnimSet::Create(CRC("EVENT_CarryDrop"));
        AnimationSet *const pSet = _EventAnimSet->GetCustomAnimSet(pHuman);
        pHuman->QueueCustomAnim(CRC("sld1_carryKnl_toCarrySecure"), pSet, IDLE_KNL_CARRY, kAny, false, false, nullptr);
        pHuman->QueueCustomAnim(CRC("sld1_carrySecure_toStd_W"), pSet, kAny, IDLE_STD, false, false, nullptr);
        pCarrier->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(IDLE_STD);
        _State = STATE_DROPPINGBODY;
        break;
    }
    case STATE_DROPPINGBODY: {
        if (pHuman->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        CAISoldier *const pDown = pBody->GetAISoldier();
        if (pDown->GetTeam() && pDown->IsOut())
            pDown->_bSecure = false;
        pHuman->GetSoldier()->SetCarriedBody(nullptr);
        End(AER_COMPLETED);
        break;
    }
    default:
        break;
    }
    return true;
}

void CAITeamPickupActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Flags);
}

void CAITeamPickupAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pCarrier);
    LoadSave_Values(pStream, pass, _State, _DirectionIndex, _SecureTime, _Flags, _EventAnimSet);
}

CAITeamPickupAction *CAITeamPickupAction::GetTeamPickupPtr() {
    return this;
}

CAITeamPickupActionSetup::CAITeamPickupActionSetup() {}

CAITeamPickupActionSetup::CAITeamPickupActionSetup(CAITeam *pTeam, CAIManager::ActionData *pActionData, bool bDrop)
    : CAIActionSetup(pTeam) {
    _ActionData = *pActionData;
    _bDrop = bDrop;
    if (_ActionData.bLiveForm)
        _bVirtual = true;
}

CRC CAITeamPickupAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamPickupAction::GetDebugName() const {
    return "CAITeamPickupAction";
}

CAIAction *CAITeamPickupAction::CreateNewInstance() {
    return new CAITeamPickupAction;
}

CAIFormation *CAITeamPickupAction::GetTargetFormation() {
    return &_TargetFormation;
}

}  // namespace fswth
