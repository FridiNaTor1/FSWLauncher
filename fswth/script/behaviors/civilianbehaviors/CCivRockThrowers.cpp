#include "fswth/script/behaviors/civilianbehaviors/CCivRockThrowers.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAICivilianThrowAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CActionTrigger.h"
#include "fswth/script/triggers/CIdleTrigger.h"
#include "fswth/script/triggers/CSeeTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static char *s_ThrowAnims[4] = {const_cast<char *>("civ_std_throw001"),
        const_cast<char *>("civ_std_throw002"), const_cast<char *>("civ_std_throw003"),
        const_cast<char *>("civ_std_throw004")};
static const int THROW_ANIM = 3;  // the original's index, never changed
[[maybe_unused]] static CBehaviorFactoryT<CCivRockThrowers> g_CCivRockThrowers("[CCivRockThrowersDescriptor]");
[[maybe_unused]] static CRC crcOnSee = RegisterScriptAction<CCivRockThrowers>(&CCivRockThrowers::OnSee,
        CRC("CCivRockThrowers::OnSee"));
[[maybe_unused]] static CRC crcOnThrow = RegisterScriptAction<CCivRockThrowers>(&CCivRockThrowers::OnThrow,
        CRC("CCivRockThrowers::OnThrow"));
[[maybe_unused]] static CRC crcOnRelease = RegisterScriptAction<CCivRockThrowers>(&CCivRockThrowers::OnRelease,
        CRC("CCivRockThrowers::OnRelease"));
[[maybe_unused]] static CRC crcOnIdle = RegisterScriptAction<CCivRockThrowers>(&CCivRockThrowers::OnIdle,
        CRC("CCivRockThrowers::OnIdle"));

CCivRockThrowers::CCivRockThrowers() {
    _EventAnimSet._uniqueID = -1;
    _EventAnimSetRef = 0;
    _bReactions = false;
    _bEmotions = false;
}

void CCivRockThrowers::ParseLine(const char *sToken, char *buf) {
    CCivBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Targets", sToken))
        _cTargetsGroup = GetCRC(buf);
}

void CCivRockThrowers::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
}

bool CCivRockThrowers::Setup() {
    CCivBehavior::Setup();
    return true;
}

void CCivRockThrowers::OnActivate(bool bActivated) {
    CCivBehavior::OnActivate(bActivated);
    if (bActivated)
        Start();
}

void CCivRockThrowers::AttachCivilian(CCore *pCore) {
    CTrigger tThreat = CSeeTrigger::CreateTrigger(pCore, CGroupManager::Get().GetGroupDefinition(_cTargetsGroup),
            -1.0f, false);
    CreateScriptAction(this, crcOnSee, tThreat, 0.0f)->_pParam = pCore;
    if (!_EventAnimSet.Get())
        _EventAnimSet = CEventAnimSet::Create(CRC("EVENT_Throw"));
    _EventAnimSetRef++;
}

void CCivRockThrowers::DetachCivilian(CCore *pCore) {
    KillScriptActionsWithParam(this, crcOnSee, pCore);
    KillScriptActionsWithParam(this, crcOnThrow, pCore);
    KillScriptActionsWithParam(this, crcOnIdle, pCore);
    if (--_EventAnimSetRef < 1) {
        _EventAnimSetRef = 0;
        _EventAnimSet = static_cast<CEventAnimSet *>(nullptr);
    }
}

bool CCivRockThrowers::OnSee() {
    CCore *pThrower = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    const ZeroList<CCore *> &targets = CScriptManager::Get()._pLastExpression->GetCoreList();
    const auto *pTarget = targets.GetNth(CRandomManager::Get()._missionRand.GetRand(targets.GetCount()));
    CAISoldier *pTargetSoldier = pTarget && pTarget->info->_pActor ? pTarget->info->_pActor->GetSoldierPtr() : nullptr;
    CAISoldier *pSoldier = pThrower->_pActor ? pThrower->_pActor->GetSoldierPtr() : nullptr;
    if (!pTargetSoldier || !pSoldier)
        return false;
    CAICivilianThrowActionSetup setup(pSoldier, pTargetSoldier);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAICivilianThrowAction *>(nullptr), &setup);
    pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CreateScriptAction(this, crcOnIdle, CActionTrigger::CreateTrigger(actionH), 0.0f)->_pParam = pThrower;
    return false;
}

bool CCivRockThrowers::OnThrow() {
    CCore *pCore = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    CAISoldier *pSoldier = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    if (!pSoldier)
        return false;
    CHuman *pHuman = pSoldier->_pSoldier;
    CEventAnimSet *pCinematic = _EventAnimSet.Get();
    AnimationSet *pAnims = !pCinematic ? nullptr :
            pHuman->GetSoldier() ? pCinematic->GetCustomSoldierAnimSet() : pCinematic->GetCustomCivAnimSet();
    pHuman->QueueCustomAnim(CRC(s_ThrowAnims[THROW_ANIM]), pAnims, IDLE_STD, IDLE_STD, false, false, nullptr);
    ZeroVector3 Facing;
    pSoldier->GetCurrFacing(&Facing);
    Facing.y += 0.2f;
    const float fSpeed = CRandomManager::Get()._missionRand.GetRandFloat() * 4.0f + 5.0f;
    Facing.x *= fSpeed;
    Facing.y *= fSpeed;
    Facing.z *= fSpeed;
    CProjectile *pRock = CProjectileManager::Get().GrabRock(pCore, pHuman->_pCtRightHand, Facing);
    CTrigger tTimer = CTimerTrigger::CreateTrigger(0.8f, false, true, false);
    CreateScriptAction(this, crcOnRelease, tTimer, 0.0f)->_pParam = pRock;
    CTrigger tIdle = CIdleTrigger::CreateTrigger(pCore, true);
    const float fDelay = CRandomManager::Get()._missionRand.GetRandFloat();
    CreateScriptAction(this, crcOnIdle, tIdle, fDelay)->_pParam = pCore;
    return false;
}

bool CCivRockThrowers::OnRelease() {
    CProjectile *pGrenade = static_cast<CProjectile *>(CScriptManager::Get()._pLastAction->_pParam);
    if (!pGrenade)
        return false;
    CAIActor *pOwner = pGrenade->_pOwner->_pActor;
    CAISoldier *pSoldier = pOwner ? pOwner->GetSoldierPtr() : nullptr;
    if (pSoldier && pSoldier->_pSoldier)
        CProjectileManager::Get().ReleaseRock(pGrenade);
    pGrenade->Release();
    return false;
}

bool CCivRockThrowers::OnIdle() {
    CCore *pObserver = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    CTrigger tThreat = CSeeTrigger::CreateTrigger(pObserver,
            CGroupManager::Get().GetGroupDefinition(_cTargetsGroup), -1.0f, false);
    CreateScriptAction(this, crcOnSee, tThreat, 0.0f)->_pParam = pObserver;
    return false;
}

CScriptAction *CCivRockThrowers::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool CCivRockThrowers::HasCustomThreatMask() {
    return true;
}

}  // namespace fswth
