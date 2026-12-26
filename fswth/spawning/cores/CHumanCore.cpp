#include "fswth/spawning/cores/CHumanCore.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_misc/CHUDActorData.h"
#include "fswth/hud/hud_misc/CHUDActorDataManager.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const int CHumanCore::MAX_NAME_SIZE = 60;

CHumanCore::CHumanCore() {
    _cMesh = CRC();
    _cHead = CRC();
    _iSide = 0xffff;
    _cScript = CRC();
    _szDisplayName[0] = 0;
    _szVoiceName[0] = 0;
}

CHumanCore::~CHumanCore() {}

void CHumanCore::ClearData() {
    CCore::ClearData();
    _cMesh = CRC();
    _cHead = CRC();
    _iSide = 0xffff;
    _cScript = CRC();
    _szDisplayName[0] = 0;
    _szVoiceName[0] = 0;
}

void CHumanCore::DestroyEntity() {
    UpdateData();
    CAISoldier *const pAISoldier = GetAISoldier();
    CHuman *const pHuman = GetHuman();
    CHumanScript *const pScript = GetHumanScript();
    pHuman->SetRidingInVehicle(false);
    CAIManager::Get().TrackObjectDeleted(pHuman);
    local_players::ForEach([&] {
        CameraMain &camera = g_CameraManager->_CameraMain;
        if (camera._pReference == pHuman) {
            camera._pReference = nullptr;
            camera._pReferenceHelmet = nullptr;
        }
        if (camera._pFollowObject == pHuman) {
            camera._pFollowObject = nullptr;
            camera._FollowFactor = 0.0f;
        }
        if (g_CameraManager->_CameraFlyby._pLookatObject == pHuman)
            g_CameraManager->_CameraFlyby._pLookatObject = nullptr;
    });
    pHuman->DeActivate();
    _coreState = CSTATE_INACTIVE;
    pAISoldier->KillActions(false, nullptr, false, false, AER_ABORTED);
    // The squads know a man by his address. What they kept of him would be another man's on a machine where that one gets it.
    for (auto *pNode = CAIManager::Get()._Squads.first; pNode; pNode = pNode->next)
        pNode->info->RemoveDestination(pAISoldier);
    HUDFacade::CoreIncapacitated(this, false);
    if (CAITeam *const pTeam = pAISoldier->GetTeam()) {
        pTeam->RemoveSoldier(pAISoldier, true, false, false);
        pAISoldier->_TeamHandle.Clear();
        pAISoldier->_ThreatTracker._pPool = nullptr;
    }
    KillAllScriptActions(pScript);
    CScriptManager::Get().DeleteScript(pScript);
    pScript->Release();
    local_players::ForEach([&] {
        CHUDActorDataManager &data = CHUDActorDataManager::Get();
        for (CHUDActorData *pData = data._pActorDataHead; pData; pData = pData->_pNext) {
            if (pData->_pCore == this) {
                data.RemoveActorData(pData);
                break;
            }
        }
    });
    CSceneManager::Get().RemoveObject(pHuman);
    pHuman->Release();
    CAIManager::Get()._MiscActors.Remove(pAISoldier->_pCore);
    delete pAISoldier;
    _pActor = nullptr;
    _pScript = nullptr;
}

void CHumanCore::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCore::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteI16(_iSide);
    else if (pass == LSP_LOAD)
        _iSide = (unsigned short)pStream->ReadI16();
}

void CHumanCore::AttachToGroup(CGroup *pGroup) {
    CCore::AttachToGroup(pGroup);
    if (CGroupMemberScript *const pScript = _pScript ? GetGroupMemberScript() : nullptr)
        pScript->SetFireteam(pScript->GetAutoFireteamCRC(), false);
}

void CHumanCore::DetachFromGroup() {
    CCore::DetachFromGroup();
    if (CGroupMemberScript *const pScript = _pScript ? GetGroupMemberScript() : nullptr)
        pScript->SetFireteam(pScript->GetAutoFireteamCRC(), false);
}

void CHumanCore::SetSide(unsigned short side) {
    _iSide = side;
    if (_pActor) {
        _pActor->_Side = side;
        _pActor->_ThreatTracker._ThreatMask = CRulesManager::Get().GetThreatMask(side);
        _pActor->_ThreatTracker._CuriousMask = CRulesManager::Get().GetCuriousMask(side);
    }
}

unsigned short CHumanCore::GetSide() {
    return _iSide;
}

const char *CHumanCore::GetDisplayName() {
    return _szDisplayName;
}

const char *CHumanCore::GetVoiceName() {
    return _szVoiceName;
}

}  // namespace fswth
