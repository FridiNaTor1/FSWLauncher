#include "fswth/ai/CAIActor.h"

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAIBuddyTeamMoveAction.h"
#include "fswth/ai/actions/CAISoldierGrenadeAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/network/CNetObject.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

// The first action in the queues that is there and answers the question. The action itself is the answer, not what
// its Get...Ptr returned.
template <typename Test>
CAIAction *FirstAction(ZeroList<CAIActionHandle> (&queues)[6], Test test) {
    for (ZeroList<CAIActionHandle> &queue : queues)
        for (auto it = queue.GetHead(); it.ptr; it.ptr = it.ptr->next)
            if (CAIAction *pAction = it.ptr->info.GetPtr())
                if (test(pAction))
                    return pAction;
    return nullptr;
}

CAIRulesHelper &TeamHelper(CAIRulesHelper &helper) {
    CAITeam *pTeam = helper._pParent->GetTeam();
    return pTeam ? pTeam->_RulesHelper : helper;
}

}  // namespace

[[maybe_unused]] static const float GUTS_CONSTANT = 5.0f;
[[maybe_unused]] static const float MAX_SAFE_MOVE = 20.0f;

CAIActor::CAIActor(const char *sLabel) : CAIActor(CRC(sLabel)) {

}

CAIActor::CAIActor(CRC Label) {
    _fHostilityLevel = 0.0f;
    _ActorFlags = 0;
    _Label = Label;
    _t = 0.0f;
    _pCore = nullptr;
    _zID = ZeroID::Create();
    CNetObject::Get().AddActor(this);
}

CAIActor::~CAIActor() {
    CNetObject::Get().DelActor(this);
}

void CAIActor::Setup(unsigned short TeamNum) {
    _bSetupPerformed = 1;
    _bActive = 1;
    _bAfraidOfVehicles = 1;
    _bVirtual = 0;
    _bInvisible = 0;
    _Side = TeamNum;
    _CurFOVDot = CAITuning::Get().SCANNING_FOVDOT;
    _ThreatTracker.Setup(this, nullptr);
    _RulesHelper.Setup(this);
    for (TAIActionTransitionState &transition : _Transition)
        transition = ATS_BEGINNING;
}

bool CAIActor::QueueIsVirtual(TAIActionQueueType kQueue) {
    for (auto it = _ActionQueues[kQueue].GetHead(); it.ptr; it.ptr = it.ptr->next) {
        CAIAction *pAction = it.ptr->info.GetPtr();
        if (pAction && !pAction->_bVirtual && !pAction->_bLateKillDoomed && !pAction->_bFinished)
            return false;
    }
    return true;
}

TAIActionQueueType CAIActor::FindAction(CAIAction *pAction) {
    for (int i = 0; i < AQT_COUNT; i++)
        for (auto it = _ActionQueues[i].GetHead(); it.ptr; it.ptr = it.ptr->next) {
            CAIAction *p = it.ptr->info.GetPtr();
            if (p && p == pAction)
                return static_cast<TAIActionQueueType>(i);
        }
    return AQT_DEFAULT;
}

TAIActionQueueType CAIActor::FindQueue(TAIActionQueueType queueType) {
    int first = AQT_FIRSTMOVE, last = AQT_FIRSTMOVE;
    switch (queueType) {
    case AQT_ANY:
        last = AQT_LASTMISC;
        break;
    case AQT_ANYMISC:
        first = AQT_FIRSTMISC;
        last = AQT_LASTMISC;
        break;
    case AQT_ANYMOVE:
        last = AQT_LASTMOVE;
        break;
    case AQT_ANYFIRE:
        first = AQT_FIRSTFIRE;
        last = AQT_LASTFIRE;
        break;
    default:
        break;
    }
    // Without a free queue the last one is taken.
    for (int i = first; i <= last; i++)
        if (QueueIsVirtual(static_cast<TAIActionQueueType>(i)))
            return static_cast<TAIActionQueueType>(i);
    return static_cast<TAIActionQueueType>(last);
}

TAIActionQueueType CAIActor::QueueAction(CAIActionHandle &actionH, TAIActionQueueType queue, CAIAction *pDependency,
        bool bPreQueue) {
    CAIAction *pAction = actionH.GetPtr();
    if (!pAction)
        return AQT_DEFAULT;
    if (queue == AQT_DEFAULT)
        queue = pAction->GetDefaultQueue();
    if (queue == AQT_ANY || queue == AQT_ANYMOVE || queue == AQT_ANYFIRE || queue == AQT_ANYMISC)
        queue = FindQueue(queue);
    if (bPreQueue) {
        if (auto it = _ActionQueues[queue].GetHead(); it.ptr) {
            CAIAction *pCurrent = it.ptr->info.GetPtr();
            if (pCurrent && !pCurrent->_bFinished)
                pCurrent->Suspend();
        }
        _ActionQueues[queue].Prepend(actionH);
        _Transition[queue] = ATS_BEGINNING;
    } else {
        _ActionQueues[queue].Append(actionH);
    }
    pAction->_RefCount++;
    pAction->_bPreQueued = bPreQueue;
    if (pDependency)
        pDependency->AddDependency(actionH);
    return queue;
}

void CAIActor::PopAction(TAIActionQueueType queue) {
    auto it = _ActionQueues[queue].GetHead();
    CAIAction *pAction = it.ptr->info.GetPtr();
    _ActionQueues[queue].Remove(it);
    if (pAction)
        pAction->RemoveRef();
}

CAIActionHandle CAIActor::GetAction(TAIActionQueueType queue) {
    if (_ActionQueues[queue].GetCount() == 0)
        return CAIActionHandle();
    return _ActionQueues[queue].GetHead().ptr->info;
}

void CAIActor::Update(float dt) {
    UpdateHostilityLevel(dt);
    if (!IsOut()) {
        _ThreatTracker.Update(dt, false, false);
        _RulesHelper.Update(dt);
    }
    for (int i = 0; i < AQT_COUNT; i++) {
        ZeroList<CAIActionHandle> &queue = _ActionQueues[i];
        if (queue.GetCount() == 0)
            continue;
        CAIAction *pAction = queue.GetHead().ptr->info.GetPtr();
        if (pAction) {
            if (IsOut())
                pAction->End(AER_ABORTED);
            if (pAction->_bFinished)
                _Transition[i] = ATS_DONE;
            else if (pAction->_bLateKillDoomed && queue.GetCount() > 1)
                FinishLateKillActions();
        } else {
            _Transition[i] = ATS_DONE;
        }
        switch (_Transition[i]) {
        case ATS_BEGINNING:
            if (pAction->Begin())
                _Transition[i] = ATS_PROCESSING;
            break;
        case ATS_PROCESSING:
            if (pAction->_bFinished)
                _Transition[i] = ATS_ENDING;
            else
                pAction->Process(dt);
            break;
        case ATS_ENDING:
            if (pAction->End(AER_COMPLETED))
                _Transition[i] = ATS_DONE;
            break;
        case ATS_DONE:
            _Transition[i] = ATS_BEGINNING;
            PopAction(static_cast<TAIActionQueueType>(i));
            if (auto it = queue.GetHead(); it.ptr)
                if (CAIAction *pNext = it.ptr->info.GetPtr())
                    if (pNext->_bStarted)
                        pNext->Resume();
            break;
        default:
            break;
        }
    }
    UpdateStats(dt);
}

void CAIActor::UpdateStats(float dt) {
    if (!_pCore)
        return;
    CCoreStats &stats = _pCore->_coreStats;
    const bool bThreat = _ThreatTracker.ChooseThreat() != nullptr;
    stats._fTimeAlive += dt;
    if (!stats._bFirstContactMade)
        stats._fTimeUntilFirstContact += dt;
    if (bThreat) {
        stats._fTimeWithActiveThreats += dt;
        stats._bFirstContactMade = true;
    }
    if (IsBusy())
        stats._fTimeBusy += dt;
    CAIRulesHelper &root = TeamHelper(_RulesHelper);
    if (root._State == CAIRulesHelper::STATE_SUPPRESSED)
        stats._fTimeSuppressed += dt;
    if (root.IsEngaged()) {
        stats._fTimeEngaged += dt;
        if (_RulesHelper._bShieldActive)
            stats._fTimeEngagedWhileVulnerable += dt;
    }
    if (!root._bEngaging)
        return;
    stats._fTimeEngaging += dt;
    CAIThreat *pThreat = _ThreatTracker.ChooseThreat();
    CAIActor *pTarget = pThreat ? pThreat->_pActor->_pActor : nullptr;
    CAISoldier *pSoldier = pTarget ? pTarget->GetSoldierPtr() : nullptr;
    if (pSoldier && CRulesManager::Get().GetCoverage(pSoldier, this, nullptr, false, false) != COVERAGE_FULL)
        stats._fTimeEngagingVulnerableTarget += dt;
}

void CAIActor::FinishLateKillActions() {
    FirstAction(_ActionQueues, [](CAIAction *p) {
        if (p->_bLateKillDoomed)
            p->End(AER_ABORTED);
        return false;
    });
}

bool CAIActor::KillActions(bool bRespectAtomic, CAIAction *pSkipAction, bool bRespectLateKill, bool bAllowSP,
        TActionEndReason eAER) {
    if (bRespectAtomic && IsBusyAtomic(true))
        return false;
    TeamHelper(_RulesHelper).FlushFireBuffer();
    FirstAction(_ActionQueues, [=](CAIAction *p) {
        if (p == pSkipAction)
            return false;
        if (bRespectLateKill && p->_bLateKill) {
            p->_bLateKillDoomed = 1;
        } else if (!p->_bFinished) {
            p->End(eAER);
            p->CAIAction::End(eAER);
        }
        return false;
    });
    MActionsKilled msg;
    msg._pAIActor = this;
    DispatchMsg(msg, CAIManager::Get()._MsgGroup.GetID(), CAIManager::Get()._MsgGroup.GetID());
    return true;
}

bool CAIActor::IsHostileTo(CAIActor &Actor) {
    return _Side < 32 && (Actor._ThreatTracker._ThreatMask & (1 << _Side));
}

bool CAIActor::IsHostileTo(int iSide) {
    return iSide >= 0 && iSide < 32 && (_ThreatTracker._ThreatMask & (1 << iSide));
}

bool CAIActor::IsCuriousTo(CAIActor &Actor) {
    return _Side < 32 && (Actor._ThreatTracker._CuriousMask & (1 << _Side));
}

void CAIActor::InActive() {
    KillActions(true, nullptr, true, false, AER_ABORTED);
    CAIActor::Update(0.0f);
    _bActive = 0;
}

bool CAIActor::IsFinished(CAIAction *pSkip, TAIActionQueueType queue) {
    for (int i = 0; i < AQT_COUNT; i++) {
        if (queue == AQT_ANYMISC ? i < AQT_FIRSTMISC || i > AQT_LASTMISC
                                 : queue == AQT_ANYMOVE ? i > AQT_LASTMOVE : queue != AQT_DEFAULT && queue != i)
            continue;
        for (auto it = _ActionQueues[i].GetHead(); it.ptr; it.ptr = it.ptr->next) {
            CAIAction *pAction = it.ptr->info.GetPtr();
            if (pAction && pAction != pSkip && !pAction->_bFinished)
                return false;
        }
    }
    return true;
}

bool CAIActor::IsSuspended(CAIAction *pSkip) {
    return false;
}

bool CAIActor::IsBusy() {
    return FirstAction(_ActionQueues, [](CAIAction *p) {
        return !p->_bVirtual && !(p->_bLateKill && p->_bLateKillDoomed);
    }) != nullptr;
}

bool CAIActor::IsBusyAtomic(bool bRecursive) {
    return FirstAction(_ActionQueues, [](CAIAction *p) {
        return !p->_bFinished && !p->_bVirtual && p->_bAtomic;
    }) != nullptr;
}

void CAIActor::Render(ZeroCamera *pCamera) {
    FirstAction(_ActionQueues, [pCamera](CAIAction *p) {
        p->Render(pCamera);
        return false;
    });
}

void CAIActor::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pCore);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteF32(_fHostilityLevel);
        pStream->WriteBits(_Label.crc, 32);
        pStream->WriteF32(_t);
        pStream->WriteBits(_Side, 16);
        pStream->WriteF32(_CurFOVDot);
        pStream->WriteBits(_ActorFlags, 32);
        for (const TAIActionTransitionState transition : _Transition)
            pStream->WriteBits(transition, 32);
        break;
    case LSP_LOAD:
        _fHostilityLevel = pStream->ReadF32();
        _Label.crc = pStream->ReadBits(32);
        _t = pStream->ReadF32();
        _Side = pStream->ReadBits(16);
        _CurFOVDot = pStream->ReadF32();
        _ActorFlags = pStream->ReadBits(32);
        for (TAIActionTransitionState &transition : _Transition)
            transition = static_cast<TAIActionTransitionState>(pStream->ReadBits(32));
        break;
    default:
        break;
    }
    for (ZeroList<CAIActionHandle> &queue : _ActionQueues)
        LoadSave_List(queue, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
    _ThreatTracker.LoadSave(pStream, pass);
    _RulesHelper.LoadSave(pStream, pass);
}

CAIRulesHelper &CAIActor::GetRulesHelper() {
    return _RulesHelper;
}

CAIRulesHelper &CAIActor::GetRulesHelperRoot() {
    return TeamHelper(_RulesHelper);
}

bool CAIActor::PlanningToMove() {
    return FirstAction(_ActionQueues, [](CAIAction *p) {
        return !p->_bFinished && !p->_bLateKillDoomed && p->PlanningToMove();
    }) != nullptr;
}

CAIActionHandle CAIActor::GetClearAction() {
    // As in the original every queue is searched to its first match and the last handle looked at is the answer,
    // whether it matched or not.
    CAIActionHandle actionH;
    for (ZeroList<CAIActionHandle> &queue : _ActionQueues)
        for (auto it = queue.GetHead(); it.ptr; it.ptr = it.ptr->next) {
            actionH = it.ptr->info;
            CAIAction *pAction = actionH.GetPtr();
            if (pAction && pAction->GetClearActionPtr() && !pAction->_bFinished)
                break;
        }
    return actionH;
}

CAIAction *CAIActor::GetClearActionPtr() {
    return FirstAction(_ActionQueues, [](CAIAction *p) { return p->GetClearActionPtr() && !p->_bFinished; });
}

CAIBuddyTeamMoveAction *CAIActor::GetBuddyTeamMovePtr() {
    return static_cast<CAIBuddyTeamMoveAction *>(FirstAction(
            _ActionQueues, [](CAIAction *p) { return p->GetBuddyTeamMovePtr() && !p->_bFinished; }));
}

CAIBuddyTeamDragAction *CAIActor::GetBuddyTeamDragPtr() {
    return static_cast<CAIBuddyTeamDragAction *>(FirstAction(
            _ActionQueues, [](CAIAction *p) { return p->GetBuddyTeamDragPtr() && !p->_bFinished; }));
}

CAISoldierGrenadeAction *CAIActor::GetSoldierGrenadePtr() {
    return static_cast<CAISoldierGrenadeAction *>(FirstAction(
            _ActionQueues, [](CAIAction *p) { return p->GetSoldierGrenadePtr() && !p->_bFinished; }));
}

void CAIActor::BeginFrame() {
    _RulesHelper.BeginFrame();
}

void CAIActor::EndFrame() {
    _RulesHelper.EndFrame();
}

float CAIActor::CalculateFirepower() {
    return 0.0f;
}

uint32_t CAIActor::HashState() {
    uint32_t hh = _ActorFlags ^ _Side ^ _Label.crc ^ FloatBits(_t) ^ FloatBits(_CurFOVDot);
    FirstAction(_ActionQueues, [&hh](CAIAction *p) {
        if (!p->_bVirtual)
            hh ^= p->HashState();
        return false;
    });
    return _ThreatTracker.HashState() ^ _RulesHelper.HashState() ^ hh;
}

void CAIActor::SetCore(CCore *pCore) {
    _pCore = pCore;
}

CCore *CAIActor::GetCore() const {
    return _pCore;
}

bool SortCompareCAIActors(CAIActor *const &a, CAIActor *const &b) {
    return a->_t > b->_t;
}

bool SortCompareCAIActors(CCore *const &a, CCore *const &b) {
    return a->_pActor->_t > b->_pActor->_t;
}

float CAIActor::CalcGuts(const ZeroVector3 &vStart, const ZeroVector3 &vEnd) {
    if (!_ThreatTracker.ChooseThreat())
        return 0.0f;
    const float x = vStart.x - vEnd.x, y = vStart.y - vEnd.y, z = vStart.z - vEnd.z;
    const float fDistance = Zero_sqrt(z * z + x * x + y * y);
    if (fDistance > MAX_SAFE_MOVE || _RulesHelper._Shield <= 0.0f)
        return 1000.0f;
    return _fHostilityLevel * fDistance * (1.0f / GUTS_CONSTANT) / _RulesHelper._Shield;
}

float CAIActor::CalcSafeDistance(float fMaxGuts) {
    if (_fHostilityLevel == 0.0f)
        return MAX_SAFE_MOVE * _RulesHelper._Shield;
    float fDistance = fMaxGuts * GUTS_CONSTANT / _fHostilityLevel;
    if (fDistance > MAX_SAFE_MOVE)
        fDistance = MAX_SAFE_MOVE;
    return fDistance * _RulesHelper._Shield;
}

void CAIActor::UpdateHostilityLevel(float fElapsedTime) {
    const CRulesManager &rules = CRulesManager::Get();
    const CAIRulesHelper &root = TeamHelper(_RulesHelper);
    float fCurrentHostility;
    switch (root._InTeamSectorCount) {
    case 0:
    case 1:
        fCurrentHostility = rules.SHIELD_DAMAGE_MULT_ENGAGED1;
        break;
    case 2:
        fCurrentHostility = rules.SHIELD_DAMAGE_MULT_ENGAGED2;
        break;
    case 3:
        fCurrentHostility = rules.SHIELD_DAMAGE_MULT_ENGAGED3;
        break;
    case 4:
        fCurrentHostility = rules.SHIELD_DAMAGE_MULT_ENGAGED4;
        break;
    default:
        fCurrentHostility = rules.SHIELD_DAMAGE_MULT_SUPPRESSED;
        break;
    }
    if (root._State == CAIRulesHelper::STATE_SUPPRESSED)
        fCurrentHostility = rules.SHIELD_DAMAGE_MULT_SUPPRESSED;
    if (_fHostilityLevel > fCurrentHostility)
        _fHostilityLevel -= fElapsedTime * 0.1f;
    if (_fHostilityLevel < fCurrentHostility)
        _fHostilityLevel = fCurrentHostility;
    if (_fHostilityLevel < 0.0f)
        _fHostilityLevel = 0.0f;
    else if (_fHostilityLevel > 10.0f)
        _fHostilityLevel = 10.0f;
}

bool CAIActor::UsesSquadControls() {
    CFaction *pFaction = CFactionManager::Get().GetFaction(_pCore->_cFaction);
    return pFaction && pFaction->_bUseSquadInterface;
}

CRC CAIActor::GetLabel() {
    return _Label;  // inlined
}

void CAIActor::SetLabel(CRC value) {
    _Label = value;  // inlined
}

ZeroVector3 CAIActor::GetWorldPos() {
    return {0.0f, 0.0f, 0.0f};
}

ZeroVector3 CAIActor::GetFeetPos() {
    return {0.0f, 0.0f, 0.0f};
}

float CAIActor::GetFOVDistance() {
    return 0.0f;
}

void CAIActor::SetHidden(bool h) {}

bool CAIActor::IsHidden() {
    return false;
}

bool CAIActor::HasVirtualCover() {
    return false;
}

void CAIActor::TweakShootPos(ZeroVector3 &ioTarget, CAIActor *pShooter) {}

void CAIActor::VehicleForecast(CVehicle *pVehicle, const ZeroVector3 &areaExtents, const ZeroMatrix &areaMatrix) {}

CAISoldier *CAIActor::GetSoldierPtr() {
    return nullptr;
}

CAITeam *CAIActor::GetTeamPtr() {
    return nullptr;
}

CAIVehicle *CAIActor::GetVehiclePtr() {
    return nullptr;
}

CAIProp *CAIActor::GetPropPtr() {
    return nullptr;
}

CAISquad *CAIActor::GetSquadPtr() {
    return nullptr;
}

ZeroVector3 CAIActor::GetTargetPos(ZeroVector3 *pFrom) {
    return {0.0f, 0.0f, 0.0f};
}

void CAIActor::SkipTargetPos(ZeroVector3 *pFrom) {}

int CAIActor::GetActionCount(TAIActionQueueType queue) {
    return _ActionQueues[queue].GetCount();  // inlined
}

bool CAIActor::IsDead() {
    return false;
}

bool CAIActor::IsKOd() {
    return false;
}

bool CAIActor::IsSurrendered() {
    return false;
}

CAITeam *CAIActor::GetTeam() {
    return nullptr;
}

CWeapon *CAIActor::GetWeapon() {
    return nullptr;
}

bool CAIActor::IsGroup() {
    return GetTeamPtr() || GetSquadPtr();  // inlined
}

unsigned short CAIActor::GetSide() {
    return _Side;  // inlined
}

void CAIActor::SetSide(unsigned short value) {
    _Side = value;  // inlined
}

bool CAIActor::IsActive() {
    return _bActive != 0;  // inlined
}

void CAIActor::Active() {
    _bActive = 1;  // inlined
}

void CAIActor::SetT(float value) {
    _t = value;  // inlined
}

float CAIActor::GetT() const {
    return _t;  // inlined
}

float CAIActor::GetFOVDot() {
    return _CurFOVDot;  // inlined
}

void CAIActor::SetFOVDot(float value) {
    _CurFOVDot = value;  // inlined
}

void CAIActor::SetInvisible(bool value) {
    _bInvisible = value;  // inlined
}

CAIThreatTracker &CAIActor::GetThreatTracker() {
    return _ThreatTracker;  // inlined
}

void CAIActor::SetUserFlag(bool value) {
    _bUserFlag = value;  // inlined
}

bool CAIActor::GetUserFlag() const {
    return _bUserFlag != 0;  // inlined
}

void CAIActor::SetAfraidOfVehicles(bool value) {
    _bAfraidOfVehicles = value;  // inlined
}

bool CAIActor::IsAfraidOfVehicles() const {
    return _bAfraidOfVehicles != 0;  // inlined
}

ZeroID CAIActor::GetID() {
    return _zID;
}

bool CAIActor::TakesFireFrom(CAIActor &Actor, TBulletType bulletType) {
    return false;
}

ZeroVector3 CAIActor::GetEyePos(bool bApplyShifting, const bool bDontChangeAnything) {
    return {0.0f, 0.0f, 0.0f};
}

void CAIActor::SetVirtual(bool bVirtual, ZeroVector3 *pPos, ZeroVector3 *pV) {
    _bVirtual = bVirtual;
}

bool CAIActor::PointIsForward(const ZeroVector3 &point, float dotArc, bool bIncludeScanning, bool bGunOnly,
        ZeroVector3 *pRefVec) {
    return false;
}

bool CAIActor::HaveLOS(ZeroVector3 &point, const ZeroVector3 *pSourcePos, bool bFat, bool bApplyShifting,
        bool bCheckSmoke) {
    return false;
}

const char *CAIActor::GetDebugName() const {
    return "CAIActor";
}

bool CAIActor::IsOut() {
    return IsDead() || IsKOd();
}

CAITeamHandle CAIActor::GetTeamHandle() {
    return CAITeamHandle();
}

}  // namespace fswth
