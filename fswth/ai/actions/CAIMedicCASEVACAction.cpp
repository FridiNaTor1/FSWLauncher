#include "fswth/ai/actions/CAIMedicCASEVACAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/medic_carry.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAIMedicCASEVACAction::CreateNewInstance, "CAIMedicCASEVACAction");
CRC CAIMedicCASEVACAction::_TypeName;
[[maybe_unused]] static CRC crcEVENT_MedicAid("EVENT_MedicAid");
[[maybe_unused]] static CRC crcEVENT_MedicCarryAway("EVENT_MedicCarryAway");

bool CAIMedicCASEVACAction::Init(CAIMedicCASEVACActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _pReplacement = nullptr;
    _bCASEVACRef = false;
    return true;
}

bool CAIMedicCASEVACAction::FindAidPosition(CAISoldier *pPatient, ZeroVector3 &outA, ZeroVector3 &outDir) {
    medic::AidPosition(pPatient, outA, outDir);
    return true;
}

CCore *CAIMedicCASEVACAction::FindNearestDowned(const ZeroVector3 &vPos, float fRadius, int CASEVACID) {
    CCASEVAC *const pCASEVAC = CCASEVACManager::Get().GetCasevac(CASEVACID);
    if (!pCASEVAC)
        return nullptr;
    CCore *pCore;
    while ((pCore = pCASEVAC->GetNearestInjured(vPos)) != nullptr) {
        CAISoldier *const pMan = pCore->GetAISoldier();
        if (pMan && !pMan->_bSecure && pMan->IsKOd()) {
            const CSoldier *const pSoldier = pMan->_pSoldier->GetSoldier();
            if (!pSoldier || !pSoldier->_bBody)
                return pCore;
        }
        pCASEVAC->_InjuredList.Remove(pCore);
    }
    return nullptr;
}

bool CAIMedicCASEVACAction::Begin() {
    CAIAction::Begin();
    _StartPos = GetSoldier()->GetFeetPos();
    CCASEVAC *const pCASEVAC = CCASEVACManager::Get().GetCasevac(_Data._CASEVACID);
    if (pCASEVAC)
        _pPatient = FindNearestDowned(_StartPos, 0.0f, _Data._CASEVACID);
    if (!pCASEVAC || !_pPatient || !_pPatient->GetAISoldier()) {
        End(AER_COMPLETED);
        return true;
    }
    pCASEVAC->_bMedicActive = true;
    _pPatient->GetAISoldier()->Secure();
    _State = STATE_INIT;
    return true;
}

bool CAIMedicCASEVACAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pMedic = GetSoldier();
    CCASEVAC *const pCASEVAC = CCASEVACManager::Get().GetCasevac(_Data._CASEVACID);
    CAISoldier *const pPatient = _pPatient ? _pPatient->GetAISoldier() : nullptr;
    if (!pCASEVAC || !pMedic || pMedic->IsOut()) {
        End(AER_COMPLETED);
        return true;
    }
    CHuman *const pCarrier = pMedic->_pSoldier;
    switch (_State) {
    case STATE_INIT: {
        if (!FindAidPosition(pPatient, _DestPos, _DestDir))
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
        if (!pMedic->IsFinished(this, AQT_DEFAULT) || !_pEventAnimSet->_pCinData->_bDone)
            break;
        const ZeroVector3 pos = pMedic->GetFeetPos();
        if (!medic::FindWay(pos, pCASEVAC->_CasualtyDest, _pCore, true, _Path)) {
            GetNextPatient(pCASEVAC, pMedic);
            break;
        }
        _DestPos = _Path.first->info;
        _DestDir = (_DestPos - pos).GetNormalizeXZ();
        _Time = 0.0f;
        medic::QueueCarry(pMedic, pPatient, _pEventAnimSet, _DestDir, medic::Length(_Path, pos), _Duration);
        medic::Say(pMedic, VOMACROEVENT_MEDICCONCERNED);
        _State = STATE_CHECKINGBODY;
        break;
    }
    case STATE_CHECKINGBODY: {
        _Time += dt;
        if (_Time < _Duration)
            break;
        medic::Say(pMedic, VOMACROEVENT_MEDICHELPING);
        CGroup *const pGroup = pPatient->_pCore->_pCurrentGroup;
        if (pCASEVAC->_bSpawnLocation && pGroup && medic::IsReplaceable(pGroup->_crcGroupName)) {
            CLocator Start(pCASEVAC->_SpawnLocation, ZeroVector3(0.0f, 0.0f, 1.0f), CRC());
            ZeroVector3 dest = pCASEVAC->_Position;
            pPatient->FindReachablePoint(dest, 2.0f, 0.4f, false, nullptr);
            CLocator End(dest, ZeroVector3(0.0f, 0.0f, 1.0f), CRC());
            CAITeam *pTeam = pGroup->GetTeam();
            bool bSplit = false;
            if (pTeam) {
                pTeam = pTeam->GetRoot();
                bSplit = pTeam->_bSplit;
                if (bSplit)
                    pTeam->Regroup();
            }
            _pReplacement = CSpawnManager::Get().ReplaceSoldier(pPatient->_pCore, &Start, &End);
            if (bSplit)
                pTeam->Split(false);
        }
        _Time = 0.0f;
        _State = STATE_MOVINGBODY;
        break;
    }
    case STATE_MOVINGBODY:
        medic::Say(pMedic, VOMACROEVENT_MEDICDRAGGING);
        medic::Carry(pMedic, pPatient, _Path, _DestPos, _DestDir, _Time, dt, [] { return true; });
        if (pCarrier->_pAnim->_Mode == CHuman::MODE_IDLE) {
            GetNextPatient(pCASEVAC, pMedic);
            CSpawnManager::Get().KillCore(pPatient->_pCore, false);
        }
        break;
    case STATE_TREATING: {
        if (_bPlayFeelBetterNow) {
            if (_Time >= 6.3f)
                _bPlayFeelBetterNow = false;
            else
                _Time += dt;
        }
        if (pCarrier->_pAnim->_Mode != CHuman::MODE_IDLE || pPatient->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        if (CAITeam *const pTeam = pPatient->GetTeam()) {
            const ZeroVector3 leaderfeetpos = pTeam->GetRoot()->GetLeader()->GetFeetPos();
            const ZeroVector3 feetpos = pPatient->GetFeetPos();
            const float dx = feetpos.x - leaderfeetpos.x, dz = feetpos.z - leaderfeetpos.z;
            if (Zero_sqrt(dx * dx + dz * dz) < 15.0f)
                CAIManager::Get().AddSoldier(pPatient, pTeam->GetRoot()->_Label, false, false, true, false);
            else
                pPatient->_bRejoinTeam = true;
        }
        GetNextPatient(pCASEVAC, pMedic);
        break;
    }
    case STATE_MOVINGBACK:
        if (pMedic->IsFinished(this, AQT_DEFAULT)) {
            medic::Say(pMedic, VOMACROEVENT_MEDICDONE);
            End(AER_COMPLETED);
        }
        break;
    }
    // The new man says something when he has come.
    if (_pReplacement && _pReplacement->GetGroupMemberScript() && !_pReplacement->GetGroupMemberScript()->IsSpawning()) {
        if (pCASEVAC->_AlphaCinema.crc)
            medic::StartCinema(_pReplacement, pCASEVAC->_AlphaCinema);
        _pReplacement = nullptr;
    }
    return true;
}

bool CAIMedicCASEVACAction::End(TActionEndReason reason) {
    if (reason > AER_COMPLETED) {
        CAISoldier *const pPatient = _pPatient ? _pPatient->GetAISoldier() : nullptr;
        if (_State < STATE_TREATING && pPatient && pPatient->IsOut()) {
            // Nobody comes for him any more.
            pPatient->_bSecure = false;
            pPatient->_pSoldier->ResetIdle();
            pPatient->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
            pPatient->SetDamageState(DMG_DEAD, nullptr, true, DAMAGE_ST_UNKNOWN);
        } else if (_State == STATE_TREATING) {
            return false;
        }
    }
    CAIAction::End(reason);
    return true;
}

void CAIMedicCASEVACAction::GetNextPatient(CCASEVAC *pCASEVAC, CAISoldier *pMedic) {
    if (_pPatient)
        pCASEVAC->_InjuredList.Remove(_pPatient);
    _pPatient = FindNearestDowned(pMedic->GetFeetPos(), 0.0f, _Data._CASEVACID);
    if (!_pPatient) {
        MoveBack(pCASEVAC, pMedic);
        return;
    }
    _pPatient->GetAISoldier()->Secure();
    _State = STATE_INIT;
}

void CAIMedicCASEVACAction::MoveBack(CCASEVAC *pCASEVAC, CAISoldier *pMedic) {
    pCASEVAC->_bMedicActive = false;
    const ZeroVector3 v = pMedic->GetFeetPos() - _StartPos;
    CAISoldierPathActionSetup setup(*pMedic, _StartPos, _DestDir,
            2.5f < Zero_sqrt(v.x * v.x + v.y * v.y + v.z * v.z) ? MOVE_RUN : MOVE_WLK, IDLE_STD, false, nullptr, nullptr,
            false, false, false, false, false, false, nullptr, 0.0f);
    CAIActionHandle h = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pMedic->QueueAction(h, AQT_DEFAULT, nullptr, false);
    _State = STATE_MOVINGBACK;
}

void CAIMedicCASEVACActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _CASEVACID);
}

void CAIMedicCASEVACAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pPatient, _pReplacement);
    LoadSave_Values(pStream, pass, _bCASEVACRef, _State, _DestPos, _DestDir, _StartPos, _pEventAnimSet,
            _bPlayFeelBetterNow, _Time, _Duration);
    if (pass == LSP_SAVE || pass == LSP_LOAD)
        LoadSave_VectorList(_Path, pStream, pass);
}

TAIActionQueueType CAIMedicCASEVACAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAIMedicCASEVACActionSetup::CAIMedicCASEVACActionSetup(CAISoldier *pSoldier, int kCASEVACID)
    : CAIActionSetup(pSoldier) {
    // inlined
    _CASEVACID = kCASEVACID;
}

CAIMedicCASEVACActionSetup::CAIMedicCASEVACActionSetup() {}

CRC CAIMedicCASEVACAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAIMedicCASEVACAction::GetDebugName() const {
    return "CAIMedicCASEVACAction";
}

CAIAction *CAIMedicCASEVACAction::CreateNewInstance() {
    return new CAIMedicCASEVACAction;
}

}  // namespace fswth
