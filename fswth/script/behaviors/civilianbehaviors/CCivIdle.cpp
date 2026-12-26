#include "fswth/script/behaviors/civilianbehaviors/CCivIdle.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CCreateSpawnEncounter.h"
#include "fswth/script/triggers/CBulletSoundTrigger.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCivIdle> g_CCivIdle("[CCivIdleDescriptor]");
[[maybe_unused]] static CRC crcOnSpawningDone = RegisterScriptAction<CCivIdle>(&CCivIdle::OnSpawningDone,
        CRC("CCivIdle::OnSpawningDone"));
[[maybe_unused]] static CRC crcOnWaitForCalm = RegisterScriptAction<CCivIdle>(&CCivIdle::OnWaitForCalm,
        CRC("CCivIdle::OnWaitForCalm"));
[[maybe_unused]] static CRC crcOnWaitForRespawn = RegisterScriptAction<CCivIdle>(&CCivIdle::OnWaitForRespawn,
        CRC("CCivIdle::OnWaitForRespawn"));
[[maybe_unused]] static CRC crcOnRespawn = RegisterScriptAction<CCivIdle>(&CCivIdle::OnRespawn,
        CRC("CCivIdle::OnRespawn"));
[[maybe_unused]] static CRC crcOnEndRespawning = RegisterScriptAction<CCivIdle>(&CCivIdle::OnEndRespawning,
        CRC("CCivIdle::OnEndRespawning"));
[[maybe_unused]] static CRC crcOnDespawn = RegisterScriptAction<CCivIdle>(&CCivIdle::OnDespawn,
        CRC("CCivIdle::OnDespawn"));

CCivIdle::CCivIdle() {
    _FriendlyTo = 0;
    _bHaveConversations = false;
    _bUseCellphones = false;
    _bNoIdleSpeech = false;
    _bIdleCinematic = false;
    _bRespawn = false;
    _fThreatDistance = 15.0f;
    _fRunWalkRatio = 0.0f;
    // Unset in the original
    _pPointIdle = nullptr;
    _pPathIdle = nullptr;
    _pPointHide = nullptr;
    _pPathHide = nullptr;
}

void CCivIdle::ParseLine(const char *sToken, char *buf) {
    CCivBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("IdleArea", sToken))
        _cIdleArea = GetCRC(buf);
    else if (!str::CompareNoCase("ThreatDistance", sToken))
        _fThreatDistance = GetFloat(buf);
    else if (!str::CompareNoCase("IdlePath", sToken))
        _cIdlePath = GetCRC(buf);
    else if (!str::CompareNoCase("HidePath", sToken))
        _cHidePath = GetCRC(buf);
    else if (!str::CompareNoCase("FriendlyTo", sToken))
        _FriendlyTo = GetInt(buf);
    else if (!str::CompareNoCase("HaveConversation", sToken))
        _bHaveConversations = GetInt(buf) == 1;
    else if (!str::CompareNoCase("UseCellphones", sToken))
        _bUseCellphones = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Respawn", sToken))
        _bRespawn = GetInt(buf) == 1;
    else if (!str::CompareNoCase("DeactivateTrigger", sToken))
        _cDeactivateTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("DespawnTrigger", sToken))
        _cDespawnTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("RunWalk", sToken))
        _fRunWalkRatio = GetFloat(buf);
}

bool CCivIdle::Setup() {
    if (!CCivBehavior::Setup())
        return false;
    _pPathIdle = CScriptManager::Get().GetPath(_cIdlePath);
    if (!_pPathIdle)
        _pPointIdle = CScriptManager::Get().GetLocator(_cIdlePath);
    _pPathHide = CScriptManager::Get().GetPath(_cHidePath);
    if (!_pPathHide)
        _pPointHide = CScriptManager::Get().GetLocator(_cHidePath);
    return true;
}

void CCivIdle::OnActivate(bool bActivated) {
    CCivBehavior::OnActivate(bActivated);
    Start();
    if (_bRespawn && _cDeactivateTrigger != CRC())
        CreateScriptAction(this, crcOnEndRespawning, CScriptManager::Get().CreateTrigger(_cDeactivateTrigger), 0.0f);
    if (_cDespawnTrigger != CRC())
        CreateScriptAction(this, crcOnDespawn, CScriptManager::Get().CreateTrigger(_cDespawnTrigger), 0.0f);
}

void CCivIdle::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteI32(_RespawnList.GetCount());
        for (auto *n = _RespawnList.GetFirst(); n; n = n->next) {
            const Respawn *pRespawn = n->info;
            CLoadSave::SavePtr(pStream, pRespawn->_pCore);
            pStream->WriteVector3(pRespawn->_vSpawn);
            pStream->WriteBit(pRespawn->_bHiding);
        }
        pStream->WriteI32(_ConversationList.GetCount());
        for (auto *n = _ConversationList.GetFirst(); n; n = n->next) {
            const Conversation *pConversation = n->info;
            pStream->WriteI8(static_cast<unsigned char>(pConversation->_CoreList.GetCount()));
            for (auto *c = pConversation->_CoreList.GetFirst(); c; c = c->next)
                CLoadSave::SavePtr(pStream, c->info);
            pStream->WriteVector3(pConversation->_vCenter);
            CEventAnimSet::Save(pStream, pConversation->_EventAnimSet);
        }
    } else if (pass == LSP_LOAD) {
        for (int count = pStream->ReadI32(); count > 0; count--) {
            Respawn *pRespawn = new Respawn;
            pRespawn->_pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
            pRespawn->_vSpawn = pStream->ReadVector3();
            pRespawn->_bHiding = pStream->ReadBit();
            _RespawnList.Append(pRespawn);
        }
        for (int count = pStream->ReadI32(); count > 0; count--) {
            Conversation *pConversation = new Conversation;
            for (int cores = pStream->ReadI8(); cores > 0; cores--)
                pConversation->_CoreList.Append(static_cast<CCore *>(CLoadSave::LoadPtr(pStream)));
            pConversation->_vCenter = pStream->ReadVector3();
            // The original calls Save here and so loses its place in the stream.
            CEventAnimSet::Load(pStream, pConversation->_EventAnimSet);
            _ConversationList.Append(pConversation);
        }
    }
}

int CCivIdle::GetCustomThreatMask() {
    return CRulesManager::Get().GetThreatMask(_FriendlyTo);
}

CGroupDefinition *CCivIdle::GetGroup() {
    CCreateSpawnEncounter *pEncounter = dynamic_cast<CCreateSpawnEncounter *>(CScriptManager::Get().GetScript(_crcName));
    return pEncounter ? CGroupManager::Get().GetGroupDefinition(pEncounter->_cGroupName) : nullptr;
}

CCivIdle::IDLE_TYPE CCivIdle::GetRandomIdle() {
    float rand = CRandomManager::Get()._missionRand.GetRandFloat();
    if (rand < 0.5f)
        return IDLE_MOVE;
    int count = 1;
    if (_bHaveConversations)
        count = 2;
    if (_bUseCellphones)
        count++;
    if (_bIdleCinematic)
        count++;
    const float step = 0.5f / static_cast<float>(count);
    if (_bHaveConversations) {
        rand = rand - step;
        if (rand <= 0.5f)
            return IDLE_CONV;
    }
    if (_bUseCellphones) {
        rand = rand - step;
        if (rand <= 0.5f)
            return IDLE_CELL;
    }
    return _bIdleCinematic && rand - step <= 0.5f ? IDLE_CINE : IDLE_ANIM;
}

bool CCivIdle::GetRandomDestination(ZeroVector3 &dest, ZeroVector3 &dir, bool &bRun) {
    if (_pPathIdle) {
        ZeroRandom &rand = CRandomManager::Get()._missionRand;
        _pPointIdle = _pPathIdle->GetLocator(rand.GetRand(_pPathIdle->GetNbLocators()));
        bRun = rand.GetRandFloat() < _fRunWalkRatio;
    }
    if (!_pPointIdle)
        return false;
    dest = _pPointIdle->_position;
    dir = _pPointIdle->_direction;
    return true;
}

bool CCivIdle::GetHidingPlace(ZeroVector3 &dest, ZeroVector3 &dir, CAISoldier *pSoldier,
        ZeroList<ZeroVector3> *pTakenList) {
    const CAITuning &tuning = CAITuning::Get();
    if (!_pPathHide) {
        if (!_pPointHide)
            return false;
        dest = _pPointHide->_position;
        dir = _pPointHide->_direction;
        return pSoldier->PointReachable(_pPointHide->_position, pSoldier->GetFeetPos(), false, pSoldier, pTakenList,
                tuning.FORMATION_EDGESELECTIONSNAPDISTANCE, true, false, false,
                tuning.FORMATION_LINEFORMATIONSPACING, true);
    }
    _pPointHide = nullptr;
    const int count = _pPathHide->GetNbLocators();
    for (int i = 0; i < count; i++) {
        _pPointHide = _pPathHide->GetLocator(i);
        if (pSoldier->PointReachable(_pPointHide->_position, pSoldier->GetFeetPos(), false, pSoldier, pTakenList,
                    tuning.FORMATION_EDGESELECTIONSNAPDISTANCE, true, false, false,
                    tuning.FORMATION_LINEFORMATIONSPACING, true)) {
            dest = _pPointHide->_position;
            dir = _pPointHide->_direction;
            return true;
        }
    }
    return false;
}

bool CCivIdle::GetDespawn(ZeroVector3 &dest, ZeroVector3 &dir) {
    CCreateSpawnEncounter *pEncounter = dynamic_cast<CCreateSpawnEncounter *>(CScriptManager::Get().GetScript(_crcName));
    if (!pEncounter)
        return false;
    const auto *pNode = pEncounter->_nodeList.GetNth(
            CRandomManager::Get()._missionRand.GetRand(pEncounter->_nodeList.GetCount()));
    if (!pNode)
        return false;
    const CPath *pPath = CScriptManager::Get().GetPath(pNode->info);
    const CLocator *pLocator = pPath ? pPath->GetLocator(0) : nullptr;
    if (!pLocator)
        return false;
    dest = pLocator->_position;
    dir = pLocator->_direction;
    return true;
}

void CCivIdle::AddConversation(CCore *pCore) {
    if (!pCore)
        return;
    Conversation *pConversation = new Conversation;
    _ConversationList.Append(pConversation);
    pConversation->_CoreList.Append(pCore);
    pConversation->_vCenter = pCore->_pActor->GetFeetPos();
    pConversation->_EventAnimSet = CEventAnimSet::Create(CRC("EVENT_Conversation1"));
}

CCivIdle::Conversation *CCivIdle::GetConversation(CCore *pCore) {
    for (auto *n = _ConversationList.GetFirst(); n; n = n->next) {
        for (auto *c = n->info->_CoreList.GetFirst(); c; c = c->next) {
            if (c->info == pCore)
                return n->info;
        }
    }
    return nullptr;
}

void CCivIdle::RemoveFromConversation(CCore *pCore) {
    Conversation *pConversation = GetConversation(pCore);
    if (!pConversation)
        return;
    pConversation->_CoreList.Remove(pCore);
    if (pConversation->_CoreList.GetCount() == 0) {
        _ConversationList.Remove(pConversation);
        delete pConversation;
    }
}

void CCivIdle::SetDespawned(CCore *pCore, ZeroVector3 &vDespawn, bool bHiding) {
    if (!_bRespawn || !pCore)
        return;
    Respawn *respawn = new Respawn;
    respawn->_pCore = pCore;
    respawn->_vSpawn = vDespawn;
    respawn->_bHiding = bHiding;
    _RespawnList.Append(respawn);
    CTrigger tBulletSound = CBulletSoundTrigger::CreateTrigger(respawn->_vSpawn, _fThreatDistance, nullptr);
    CTrigger tExplosion = CExplosionTrigger::CreateTrigger(respawn->_vSpawn, _fThreatDistance, CExplosion::NUM_TYPES);
    CreateScriptAction(this, crcOnWaitForRespawn, !tBulletSound && !tExplosion, 0.0f)->_pParam = pCore;
}

CCivIdle::Respawn *CCivIdle::FindRespawn(CCore *pCore) {
    for (auto *n = _RespawnList.GetFirst(); n; n = n->next) {
        if (n->info->_pCore == pCore)
            return n->info;
    }
    return nullptr;
}

bool CCivIdle::OnSpawningDone() {
    CCore *pCore = static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam);
    if (pCore) {
        if (CSpawnEncounter *pEncounter = CSpawnManager::Get().FindEncounter(_crcName))
            pEncounter->_characterList.Remove(pCore);
    }
    return false;
}

bool CCivIdle::OnWaitForCalm() {
    Respawn *respawn = FindRespawn(static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam));
    if (!respawn)
        return false;
    KillScriptActionsWithParam(this, crcOnRespawn, respawn->_pCore);
    CTrigger tBulletSound = CBulletSoundTrigger::CreateTrigger(respawn->_vSpawn, _fThreatDistance, nullptr);
    CTrigger tExplosion = CExplosionTrigger::CreateTrigger(respawn->_vSpawn, _fThreatDistance, CExplosion::NUM_TYPES);
    CreateScriptAction(this, crcOnWaitForRespawn, !tBulletSound && !tExplosion, 0.0f)->_pParam = respawn->_pCore;
    return false;
}

bool CCivIdle::OnWaitForRespawn() {
    Respawn *respawn = FindRespawn(static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam));
    if (!respawn)
        return false;
    CTrigger tTimer = CTimerTrigger::CreateTrigger(30.0f, false, true, false);
    CreateScriptAction(this, crcOnRespawn, tTimer, 0.0f)->_pParam = respawn->_pCore;
    CTrigger tBulletSound = CBulletSoundTrigger::CreateTrigger(respawn->_vSpawn, _fThreatDistance, nullptr);
    CTrigger tExplosion = CExplosionTrigger::CreateTrigger(respawn->_vSpawn, _fThreatDistance, CExplosion::NUM_TYPES);
    CreateScriptAction(this, crcOnWaitForCalm, tBulletSound || tExplosion, 0.0f)->_pParam = respawn->_pCore;
    return false;
}

bool CCivIdle::OnRespawn() {
    Respawn *respawn = FindRespawn(static_cast<CCore *>(CScriptManager::Get()._pLastAction->_pParam));
    if (!respawn)
        return false;
    KillScriptActionsWithParam(this, crcOnWaitForCalm, respawn->_pCore);
    const ZeroVector4 &facing = respawn->_pCore->_mSpawnMatrix.right___;
    CLocator spawnPos(respawn->_vSpawn, ZeroVector3(facing.x, 0.0f, facing.z), CRC("SpawnStart"));
    CSpawnManager::Get().SpawnCore(respawn->_pCore, &spawnPos, &spawnPos, false, false);
    _RespawnList.Remove(respawn);
    delete respawn;
    return false;
}

bool CCivIdle::OnEndRespawning() {
    _bRespawn = false;
    KillScriptAction(this, crcOnRespawn, true);
    KillScriptAction(this, crcOnWaitForCalm, true);
    KillScriptAction(this, crcOnWaitForRespawn, true);
    _RespawnList.DeleteAll();
    return false;
}

bool CCivIdle::OnDespawn() {
    OnEndRespawning();
    for (int i = 0; i < _EntityCount; i++) {
        CHumanScript *pHuman = _pEntity[i]->GetHumanScript();
        CCivilianScript *pScript = pHuman ? pHuman->GetCivilianScript() : nullptr;
        if (pScript && pScript->_StateData.u._pCivBehavior == this &&
                pScript->_StateData._State != CCivilianScript::STATE_IDLE_DESPAWN && pScript->IsCivIdle())
            pScript->EnterStateIdleDespawn(pScript->_StateData);
    }
    return false;
}

CScriptAction *CCivIdle::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

CCivIdle *CCivIdle::GetCivIdle() {
    return this;
}

bool CCivIdle::HasCustomThreatMask() {
    return true;
}

bool CCivIdle::HaveConversations() {
    return _bHaveConversations;  // inlined
}

}  // namespace fswth
