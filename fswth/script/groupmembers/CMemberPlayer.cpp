#include "fswth/script/groupmembers/CMemberPlayer.h"

#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CScript,CScriptDescriptor,CMemberPlayer> g_CMemberPlayer("Player");
const int CMemberPlayer::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMemberPlayer::LoadSaveCreateInstance, "CMemberPlayer");

CMemberPlayer::CMemberPlayer() {}

bool CMemberPlayer::Idle() {
    if (_bIsSpawning)
        HUDFacade::SoldierSpawned(GetCore(), false);
    ClearSpawningFlags();
    SetController(CONTROLLER_HUMAN);
    KillAllScriptActions(this);
    ResetLDRTrigger();
    return false;
}

bool CMemberPlayer::UpdateGoal() {
    return Idle();
}

bool CMemberPlayer::Spawn() {
    CGroupMemberScript::Spawn();
    SetController(CONTROLLER_HUMAN);
    KillAllScriptActions(this);
    ResetLDRTrigger();
    return false;
}

bool CMemberPlayer::SetController(CEntityScript::ControllerType newType) {
    _eController = CONTROLLER_HUMAN;
    ClearSpawningFlags();
    return true;
}

bool CMemberPlayer::EnemyClose() {
    CCore *pEnemy = _tEnemyProximity._pExp->GetCore();
    _bIsDespawning = false;
    _bIsSpawning = false;
    if (CAISoldier *pSoldier = GetSoldierPtr()) {
        if (pSoldier->_bAllowLDR || pSoldier->IsBusyAtomic(true) || pSoldier->GetTeam()->IsBusyAtomic(true)) {
            ResetIdleTrigger(0.5f);
            return false;
        }
    }
    const ZeroVector3 vEnemyPosition = pEnemy->_pActor->GetWorldPos();
    KillAllScriptActions(this);
    if (_pActor)
        _pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    PointFire(vEnemyPosition, false, false, 0, nullptr, -1, false, false);
    CTrigger wait = CTimerTrigger::CreateTrigger(4.0f, false, true, false);
    CreateScriptAction(this, crcOnIdle, wait, 0.0f);
    return false;
}

CScriptAction *CMemberPlayer::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CMemberPlayer::SetFollow(CCore *pTarget, bool bHumanShield, CRC) {}

void CMemberPlayer::SetHold(ZeroVector3 *pTarget, CCore *pLeader) {}

bool CMemberPlayer::KeepMoving(bool bCheckGuts) {
    return Idle();
}

bool CMemberPlayer::Flanked() {
    return Idle();
}

bool CMemberPlayer::GrenadeDetected() {
    return Idle();
}

bool CMemberPlayer::MemberDown() {
    return Idle();
}

CLoadSave *CMemberPlayer::LoadSaveCreateInstance() {
    return new CMemberPlayer;
}

int CMemberPlayer::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

}  // namespace fswth
