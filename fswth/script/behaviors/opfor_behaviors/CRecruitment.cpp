#include "fswth/script/behaviors/opfor_behaviors/CRecruitment.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/cinematics/CIdleCinematic.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CCoreActiveTrigger.h"
#include "fswth/script/triggers/CProximityTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CRecruitment> g_CRecruitment("[CRecruitmentDescriptor]");
CRC crcOnRecruiterActive = RegisterScriptAction<CRecruitment>(&CRecruitment::OnRecruiterActive,
        CRC("CRecruitment::OnRecruiterActive"));
CRC crcOnRecruiterInactive = RegisterScriptAction<CRecruitment>(&CRecruitment::OnRecruiterInactive,
        CRC("CRecruitment::OnRecruiterInactive"));
CRC crcOnRecruit = RegisterScriptAction<CRecruitment>(&CRecruitment::OnRecruit, CRC("CRecruitment::OnRecruit"));
CRC crcOnRecruitInactive = RegisterScriptAction<CRecruitment>(&CRecruitment::OnRecruitInactive,
        CRC("CRecruitment::OnRecruitInactive"));
ZeroList<CRecruitment *> CRecruitment::_RecruitmentList;

CRecruitment::Posse *CRecruitment::FindPosse(CCore *pCore) {
    for (auto *pNode = _PosseList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->_pRecruiter == pCore)
            return pNode->info;
        for (auto *pRecruit = pNode->info->_Recruits.GetFirst(); pRecruit; pRecruit = pRecruit->next) {
            if (pRecruit->info == pCore)
                return pNode->info;
        }
    }
    return nullptr;
}

void CRecruitment::SetHold(CCore *pRecruiter, ZeroVector3 *pPosition) {
    for (auto *pNode = _RecruitmentList.GetFirst(); pNode; pNode = pNode->next) {
        Posse *pPosse = pNode->info->FindPosse(pRecruiter);
        if (!pPosse)
            continue;
        pPosse->_bHold = pPosition != nullptr;
        if (pPosition)
            pPosse->_kHoldPos = *pPosition;
        for (auto *pRecruit = pPosse->_Recruits.GetFirst(); pRecruit; pRecruit = pRecruit->next) {
            if (CGroupMemberScript *pScript = pRecruit->info->GetGroupMemberScript())
                pScript->SetHold(pPosition, pRecruiter);
        }
    }
}

bool CRecruitment::HasPosse(CCore *pRecruiter) {
    for (auto *pNode = _RecruitmentList.GetFirst(); pNode; pNode = pNode->next) {
        const Posse *pPosse = pNode->info->FindPosse(pRecruiter);
        if (pPosse && pPosse->_Recruits.GetCount() > 0)
            return true;
    }
    return false;
}

CRecruitment::CRecruitment() {
    _MaxSize = 4;
    _fRecruitRadius = 4.0f;
    _fMinRadius = 2.0f;
    _fMaxRadius = 4.0f;
    _bHumanShield = false;
    _crcRecruitCinema = CRC();
    _crcRecruiterCinema = CRC();
    _RecruitmentList.Append(this);
}

CRecruitment::~CRecruitment() {
    for (auto *pNode = _PosseList.GetFirst(); pNode; pNode = pNode->next)
        delete pNode->info;
    _PosseList.RemoveAll();
    _RecruitmentList.Remove(this);
}

bool CRecruitment::Setup() {
    CGroupDefinition *pRecruiters = CGroupManager::Get().GetGroupDefinition(_crcRecruiters);
    if (!pRecruiters || !CGroupManager::Get().GetGroupDefinition(_crcPosse))
        return false;
    for (auto *pNode = pRecruiters->_coreList.GetFirst(); pNode; pNode = pNode->next) {
        Posse *pPosse = new Posse();
        pPosse->_pRecruiter = pNode->info;
        pPosse->_bHold = false;
        _PosseList.Append(pPosse);
    }
    return true;
}

void CRecruitment::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    CGroupDefinition *pRecruiters = CGroupManager::Get().GetGroupDefinition(_crcRecruiters);
    if (!pRecruiters || !CGroupManager::Get().GetGroupDefinition(_crcPosse) || !Activated)
        return;
    for (auto *pNode = pRecruiters->_coreList.GetFirst(); pNode; pNode = pNode->next) {
        CTrigger tActive = CCoreActiveTrigger::CreateTrigger(pNode->info, true);
        CreateScriptAction(this, crcOnRecruiterActive, CCondition(tActive), 0.0f)->_pParam = pNode->info;
    }
}

void CRecruitment::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass != LSP_SAVE && pass != LSP_LOAD)
        return;
    for (auto *pNode = _PosseList.GetFirst(); pNode; pNode = pNode->next) {
        Posse &posse = *pNode->info;
        if (pass == LSP_SAVE) {
            LoadSave_PtrList(posse._Recruits, pStream, LSP_LINK_SAVE);
            pStream->WriteBit(posse._bHold);
            if (posse._bHold) {
                pStream->WriteF32(posse._kHoldPos.x);
                pStream->WriteF32(posse._kHoldPos.y);
                pStream->WriteF32(posse._kHoldPos.z);
            }
        } else {
            LoadSave_PtrList(posse._Recruits, pStream, LSP_LINK_LOAD);
            posse._bHold = pStream->ReadBit();
            if (posse._bHold) {
                posse._kHoldPos.x = pStream->ReadF32();
                posse._kHoldPos.y = pStream->ReadF32();
                posse._kHoldPos.z = pStream->ReadF32();
            }
        }
    }
}

bool CRecruitment::OnRecruiterActive() {
    CCore *pCore = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    Posse *pPosse = FindPosse(pCore);
    if (!pPosse)
        return false;
    pPosse->_bHold = false;
    if (!CGroupManager::Get().GetGroupDefinition(_crcPosse))
        return false;
    CTrigger tProx = CProximityTrigger::CreateTrigger(pCore->_cCoreName, _fRecruitRadius, _crcPosse);
    CreateScriptAction(this, crcOnRecruit, CCondition(tProx), 0.0f)->_pParam = pCore;
    CTrigger tActive = CCoreActiveTrigger::CreateTrigger(pCore, true);
    CreateScriptAction(this, crcOnRecruiterInactive, !tActive, 0.0f)->_pParam = pCore;
    return false;
}

bool CRecruitment::OnRecruiterInactive() {
    CCore *pCore = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    Posse *pPosse = FindPosse(pCore);
    if (!pPosse)
        return false;
    KillScriptActionsWithParam(this, crcOnRecruit, pCore);
    for (auto *pNode = pPosse->_Recruits.GetFirst(); pNode; pNode = pNode->next) {
        if (CGroupMemberScript *pScript = pNode->info->GetGroupMemberScript()) {
            pScript->SetFollow(nullptr, false, CRC());
            KillScriptActionsWithParam(this, crcOnRecruitInactive, pNode->info);
        }
    }
    pPosse->_Recruits.RemoveAll();
    CTrigger tActive = CCoreActiveTrigger::CreateTrigger(pCore, true);
    CreateScriptAction(this, crcOnRecruiterActive, CCondition(tActive), 0.0f)->_pParam = pCore;
    return false;
}

bool CRecruitment::OnRecruit() {
    CCore *pRecruiter = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    CAISoldier *pAIRecruiter = pRecruiter && pRecruiter->_pActor ? pRecruiter->_pActor->GetSoldierPtr() : nullptr;
    if (!pAIRecruiter || pAIRecruiter->IsOut())
        return true;
    Posse *pPosse = FindPosse(pRecruiter);
    if (!pPosse || pPosse->_Recruits.GetCount() >= _MaxSize)
        return true;
    // The size is only checked once: all men near at that moment join.
    const ZeroList<CCore *> &kNear = CScriptManager::Get()._pLastExpression->GetCoreList();
    for (auto *pNode = kNear.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pRecruitable = pNode->info;
        CAISoldier *pAIRecruitable =
                pRecruitable && pRecruitable->_pActor ? pRecruitable->_pActor->GetSoldierPtr() : nullptr;
        if (!pAIRecruitable || pAIRecruitable->IsOut() || FindPosse(pRecruitable))
            continue;
        CGroupMemberScript *pMemberScript = pRecruitable->GetGroupMemberScript();
        if (!pMemberScript || pMemberScript->IsSpawning() || pMemberScript->IsInPosse())
            continue;
        if (!pAIRecruiter->IsBusy() && _crcRecruiterCinema != CRC()) {
            CCinematicManager::Get().StartIdleCinematic(
                    new CIncidentalCinematicSetup(pRecruiter, _crcRecruiterCinema, false, true, false, false, false, false,
                            false, false, false, false, false, -1.0f, false, 0, false),
                    0.0f, 0.0f, IDLE_CHOOSE_RANDOM_WITH_REPEATS, 1);
        }
        if (!pAIRecruitable->IsBusy() && _crcRecruitCinema != CRC()) {
            CCinematicManager::Get().StartIdleCinematic(
                    new CIncidentalCinematicSetup(pRecruitable, _crcRecruitCinema, false, true, false, false, false, false,
                            false, false, false, false, false, -1.0f, false, 0, false),
                    0.0f, 0.0f, IDLE_CHOOSE_RANDOM_WITH_REPEATS, 1);
        }
        pMemberScript->SetFollow(pRecruiter, _bHumanShield, _crcShieldCinema);
        if (pPosse->_bHold)
            pMemberScript->SetHold(&pPosse->_kHoldPos, pRecruiter);
        pPosse->_Recruits.Append(pRecruitable);
        CTrigger tActive = CCoreActiveTrigger::CreateTrigger(pRecruitable, true);
        CreateScriptAction(this, crcOnRecruitInactive, !tActive, 0.0f)->_pParam = pRecruitable;
        MVOMacroEvent vo;
        vo._Type = pAIRecruitable->_pSoldier->GetCivilian() ? VOMACROEVENT_RECRUITINGCIV : VOMACROEVENT_RECRUITINGSOLDIER;
        vo._pSoldier = pRecruiter;
        vo._Point = pAIRecruitable->GetEyePos(false, false);
        SendMsg(vo, CAIVOManager::Get().GetID(), _ID);
    }
    return true;
}

bool CRecruitment::OnRecruitInactive() {
    CCore *pRecruitable = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    if (Posse *pPosse = FindPosse(pRecruitable))
        pPosse->_Recruits.Remove(pRecruitable);
    return false;
}

void CRecruitment::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Posse", sToken)) {
        _crcPosse = GetCRC(buf);
    } else if (!str::CompareNoCase("Recruiters", sToken)) {
        _crcRecruiters = GetCRC(buf);
    } else if (!str::CompareNoCase("MaxSize", sToken)) {
        _MaxSize = GetInt(buf);
    } else if (!str::CompareNoCase("RecruitRadius", sToken)) {
        _fRecruitRadius = GetFloat(buf);
    } else if (!str::CompareNoCase("MinRadius", sToken)) {
        _fMinRadius = GetFloat(buf);
    } else if (!str::CompareNoCase("MaxRadius", sToken)) {
        _fMaxRadius = GetFloat(buf);
    } else if (!str::CompareNoCase("HumanShield", sToken)) {
        _bHumanShield = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("ShieldCinematic", sToken)) {
        _crcShieldCinema = GetCRC(buf);
        if (_crcShieldCinema == CRC("none"))
            _crcShieldCinema = CRC();
    } else if (!str::CompareNoCase("RecruitCinematic", sToken)) {
        _crcRecruitCinema = GetCRC(buf);
        if (_crcRecruitCinema == CRC("none"))
            _crcRecruitCinema = CRC();
    } else if (!str::CompareNoCase("RecruiterCinematic", sToken)) {
        _crcRecruiterCinema = GetCRC(buf);
        if (_crcRecruiterCinema == CRC("none"))
            _crcRecruiterCinema = CRC();
    }
}

CScriptAction *CRecruitment::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CRecruitment::GetDebugName() const {
    return "CRecruitment";
}

}  // namespace fswth
