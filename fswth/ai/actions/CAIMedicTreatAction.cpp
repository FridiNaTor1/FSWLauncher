#include "fswth/ai/actions/CAIMedicTreatAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/medic_carry.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Messages.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAIMedicTreatAction::CreateNewInstance, "CAIMedicTreatAction");
CRC CAIMedicTreatAction::_TypeName;
[[maybe_unused]] static CRC crcEVENT_MedicAid("EVENT_MedicAid");
[[maybe_unused]] static CRC crcEVENT_MedicCarryAway("EVENT_MedicCarryAway");

bool CAIMedicTreatAction::Init(CAIMedicTreatActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    return true;
}

bool CAIMedicTreatAction::FindAidPosition(CAISoldier *pMedic, CAISoldier *pPatient, ZeroVector3 &outA,
        ZeroVector3 &outDir) {
    medic::AidPosition(pPatient, outA, outDir);
    const ZeroVector3 medicfeet = pMedic->GetFeetPos();
    ZeroList<ZeroVector3> TakenList;
    if (!pPatient->PointReachable(outA, medicfeet, false, nullptr, &TakenList, 0.8f, true, false, false,
                CAITuning::Get().FORMATION_LINEFORMATIONSPACING, true)) {
        ZeroVector3 center(pPatient->_pSoldier->GetWorldMatrixSlow().posit___);
        outA = pMedic->FindTarget(center, 1.1f, false, &TakenList);
        outDir = (center - medicfeet).GetNormalizeXZ();
    }
    return true;
}

bool CAIMedicTreatAction::Begin() {
    CAIAction::Begin();
    _StartPos = GetSoldier()->GetFeetPos();
    CAISoldier *const pPatient = _Data._pPatient->GetAISoldier();
    if (!pPatient) {
        End(AER_COMPLETED);
        return true;
    }
    pPatient->Secure();
    CSoldier *const pMan = _Data._pPatient->GetSoldier();
    pMan->_bNeedOnBack = true;
    if (pMan->_eDownAndScreamingState == CSoldier::DOWN_AND_SCREAMING_IDLE && !static_cast<int>(pMan->_eDownPose))
        pMan->_eDownAndScreamingState = CSoldier::DOWN_AND_SCREAMING_ON_BACK;
    _State = STATE_INIT;
    _Time = 0.0f;
    return true;
}

bool CAIMedicTreatAction::CanReachNextWaypoint() {
    const ZeroVector3 curWaypoint(_DestPos.x, _DestPos.y + 0.5f, _DestPos.z);
    const ZeroVector3 feetPos = GetSoldier()->GetFeetPos();
    CAICellmap &cellmap = CAICellmap::Get();
    CAICell *const pCell = cellmap.GetCell(feetPos, nullptr, 2.0f);
    return !pCell || !cellmap.LineCellCollides(pCell, &feetPos, &curWaypoint, nullptr, nullptr, nullptr, true, nullptr,
            nullptr, _pCore, false);
}

bool CAIMedicTreatAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pMedic = GetSoldier();
    CAISoldier *const pPatient = _Data._pPatient ? _Data._pPatient->GetAISoldier() : nullptr;
    if (!pMedic || pMedic->IsOut() || !pPatient) {
        End(AER_COMPLETED);
        return true;
    }
    CHuman *const pCarrier = pMedic->_pSoldier;
    CHuman *const pBody = pPatient->_pSoldier;
    switch (_State) {
    case STATE_INIT: {
        if (!pBody->GetSoldier()->IsInPickUpPosition())
            return false;
        _Time += dt;
        if (_Time < 0.5f || !FindAidPosition(pMedic, pPatient, _DestPos, _DestDir))
            return false;
        CAISoldierPathActionSetup setup(*pMedic, _DestPos, _DestDir,
                2.5f < Distance(pMedic->GetFeetPos(), _DestPos) ? MOVE_RUN : MOVE_WLK, IDLE_STD, false, nullptr, nullptr,
                false, false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle h = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
        pMedic->QueueAction(h, AQT_DEFAULT, nullptr, false);
        if (!_pEventAnimSet)
            _pEventAnimSet = CEventAnimSet::Create(crcEVENT_MedicCarryAway);
        _State = STATE_MOVINGTOBODY;
        break;
    }
    case STATE_MOVINGTOBODY: {
        if (!pMedic->IsFinished(this, AQT_DEFAULT) || !_pEventAnimSet->_pCinData->_bDone ||
                !_Data._pPatient->GetSoldier()->IsOnBack())
            break;
        const ZeroVector3 pos = pMedic->GetFeetPos();
        if (!CAISoldier::CloseToPoint(pos, _DestPos, 0.2f)) {
            _State = STATE_INIT;
            break;
        }
        if (!medic::FindWay(pos, _Data._DespawnPos, _pCore, true, _Path))
            break;
        ZeroVector3 facing;
        pMedic->GetCurrFacing(&facing);
        pBody->SetInitialPosition(pos + facing * 1.1f);
        pBody->SetInitialOrientation(facing);
        _DestPos = _Path.first->info;
        _DestDir = (_DestPos - pos).GetNormalizeXZ();
        _Time = 0.0f;
        medic::QueueCarry(pMedic, pPatient, _pEventAnimSet, _DestDir, medic::Length(_Path, pos), _Duration);
        _StuckTime = 0.0f;
        medic::Say(pMedic, VOMACROEVENT_MEDICCONCERNED);
        _State = STATE_CHECKINGBODY;
        break;
    }
    case STATE_CHECKINGBODY:
        _Time += dt;
        if (_Time < _Duration)
            break;
        medic::Say(pMedic, VOMACROEVENT_MEDICHELPING);
        ReplaceSoldier(pPatient);
        _Time = 0.0f;
        _State = STATE_MOVINGBODY;
        break;
    case STATE_MOVINGBODY: {
        medic::Say(pMedic, VOMACROEVENT_MEDICDRAGGING);
        const auto IfStuck = [&] {
            if (CanReachNextWaypoint()) {
                _StuckTime = 0.0f;
                return true;
            }
            _StuckTime += dt;
            if (_StuckTime <= 0.5f)
                return true;
            _StuckTime = 0.0f;
            const ZeroVector3 src = pMedic->GetFeetPos();
            if (!medic::FindWay(src, _Data._DespawnPos, _pCore, false, _Path))
                return false;
            _DestPos = _Path.first->info;
            _DestDir = (_DestPos - src).GetNormalizeXZ();
            const float dist = medic::Length(_Path, src);
            AnimationSet *const pMedicAnim = _pEventAnimSet->GetCustomAnimSet(pCarrier);
            AnimationSet *const pPatientAnim = _pEventAnimSet->GetCustomAnimSet(pBody);
            pCarrier->ClearTail();
            pBody->ClearTail();
            const TIdlePosture kAny = IDLE_NONE;
            for (float posi = medic::STEP; dist > posi; posi += medic::STEP) {
                pCarrier->QueueCustomAnim(CRC("civ_medicCarry"), pMedicAnim, kAny, kAny, false, false, nullptr);
                pBody->QueueCustomAnim(CRC("sld1_medicCarry"), pPatientAnim, kAny, kAny, false, false, nullptr);
            }
            pCarrier->QueueCustomAnim(CRC("civ_medicCarry"), pMedicAnim, kAny, IDLE_STD, false, true, nullptr);
            pBody->QueueCustomAnim(CRC("sld1_medicCarry"), pPatientAnim, kAny, IDLE_STD, false, true, nullptr);
            _Time = 0.0f;
            return true;
        };
        if (!medic::Carry(pMedic, pPatient, _Path, _DestPos, _DestDir, _Time, dt, IfStuck))
            return true;
        if (pCarrier->_pAnim->_Mode == CHuman::MODE_IDLE) {
            CSpawnManager::Get().KillCore(pPatient->_pCore, false);
            End(AER_COMPLETED);
        }
        break;
    }
    default:
        break;
    }
    return true;
}

bool CAIMedicTreatAction::End(TActionEndReason reason) {
    CAISoldier *const pPatient = _Data._pPatient->GetAISoldier();
    if (reason > AER_COMPLETED && pPatient && pPatient->IsOut()) {
        if (_State < STATE_CHECKINGBODY) {
            pPatient->_bSecure = false;
            CSoldier *const pMan = _Data._pPatient->GetSoldier();
            pMan->_bNeedOnBack = false;
            if (pMan->_eDownAndScreamingState == CSoldier::DOWN_AND_SCREAMING_ON_BACK)
                pMan->_eDownAndScreamingState = CSoldier::DOWN_AND_SCREAMING_IDLE;
        } else if (_State == STATE_CHECKINGBODY) {
            ReplaceSoldier(pPatient);
        }
    }
    CAIAction::End(reason);
    return true;
}

void CAIMedicTreatActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pPatient);
    LoadSave_Values(pStream, pass, _DespawnPos);
}

void CAIMedicTreatAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _State, _DestPos, _DestDir, _StartPos, _pEventAnimSet, _Time, _Duration);
    if (pass == LSP_SAVE || pass == LSP_LOAD)
        LoadSave_VectorList(_Path, pStream, pass);
}

void CAIMedicTreatAction::ReplaceSoldier(CAISoldier *pPatient) {
    CScoreManager::s_pMe->RecordCASEVAC(pPatient->_pCore);
    CGroup *const pGroup = pPatient->_pCore->_pCurrentGroup;
    if (!pGroup)
        return;
    const CRC crcGroup = pGroup->_crcGroupName;
    if (!CCampaignManager::_pCampaignManager->GetCampaign(CSettings::_pSettings->_currentCampaign)._bMultiplayer &&
            CFactionManager::Get().GetUSAlpha() != crcGroup && CFactionManager::Get().GetUSBravo() != crcGroup)
        return;
    CLocator Start(_Data._DespawnPos, ZeroVector3(0.0f, 0.0f, 1.0f), CRC());
    ZeroVector3 dest = _Data._ReplacementDest;
    pPatient->FindReachablePoint(dest, 2.0f, 0.4f, false, nullptr);
    CLocator End(dest, ZeroVector3(0.0f, 0.0f, 1.0f), CRC());
    // The new man joins the whole team.
    CAITeam *pTeam = pGroup->GetTeam();
    bool bSplit = false;
    if (pTeam) {
        pTeam = pTeam->GetRoot();
        bSplit = pTeam->_bSplit;
        if (bSplit)
            pTeam->Regroup();
    }
    CSpawnManager::Get().ReplaceSoldier(pPatient->_pCore, &Start, &End);
    if (bSplit)
        pTeam->Split(false);
}

CCore *CAIMedicTreatAction::FindNearestDowned(const ZeroVector3 &, float, int) {
    UNPORTED_RETURN("CAIMedicTreatAction::FindNearestDowned", CCore *);  // inlined
}

TAIActionQueueType CAIMedicTreatAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAIMedicTreatActionSetup::CAIMedicTreatActionSetup() {}

CAIMedicTreatActionSetup::CAIMedicTreatActionSetup(CAISoldier *Medic, CCore *Patient, const ZeroVector3 &DespawnPos,
        const ZeroVector3 &ReplacementDest)
    : CAIActionSetup(Medic) {
    _pPatient = Patient;
    _DespawnPos = DespawnPos;
    _ReplacementDest = ReplacementDest;
}

CRC CAIMedicTreatAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAIMedicTreatAction::GetDebugName() const {
    return "CAIMedicTreatAction";
}

CAIAction *CAIMedicTreatAction::CreateNewInstance() {
    return new CAIMedicTreatAction;
}

}  // namespace fswth
