#include "fswth/script/behaviors/scriptbehaviors/CSetCamera.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

local_players::PerPlayer<CSetCamera::Current> CSetCamera::s_Current;
[[maybe_unused]] static CBehaviorFactoryT<CSetCamera> g_CSetCamera("[CSetCameraDescriptor]");
[[maybe_unused]] static CRC crcOnRestore = RegisterScriptAction<CSetCamera>(&CSetCamera::OnRestore,
        CRC("CSetCamera::OnRestore"));

CSetCamera::CSetCamera() {
    _fBlendFactor = 1.0f;
    _fPriority = 0.0f;
}

void CSetCamera::Cleanup() {
    for (int i = 0; i < local_players::kMax; i++)
        s_Current[i] = Current();
}

void CSetCamera::Show() {
    const bool bSpectator = g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_PERMANENT;
    const CSlot *pSpectatorSlot = nullptr;
    if (CHUDCmd::Get()._pViewedCore && bSpectator)
        pSpectatorSlot = CFactionManager::Get().GetSlot(CHUDCmd::Get()._pViewedCore);
    const CPlayer *pLocalPlayer = CPlayerManager::Get().GetLocalPlayer();
    // Only for the players of the slots in the list, and those who watch them.
    bool bOk_is_not_sync_safe = false;
    for (auto *node = _cSlotList.GetFirst(); node; node = node->next) {
        CSlot *pSlot = CFactionManager::Get().GetSlot(node->info);
        const CPlayer *pOwner = nullptr;
        for (auto *player = CPlayerManager::Get()._PlayerList.GetFirst(); player && !pOwner; player = player->next)
            if (player->info->_slotList.Find(pSlot))
                pOwner = player->info;
        if (pOwner == pLocalPlayer || (bSpectator && pSlot == pSpectatorSlot))
            bOk_is_not_sync_safe = true;
    }
    if (bOk_is_not_sync_safe && _fPriority > s_Current->_fMaxPriority) {
        s_Current->_fMaxPriority = _fPriority;
        const CLocator *pLocation = CScriptManager::Get().GetLocator(_cLocation);
        const CLocator *pDirection = CScriptManager::Get().GetLocator(_cDirection);
        g_CameraManager->BlendCamMoveTo(pLocation->GetPosition(), pDirection->GetPosition(), _fBlendFactor, -1.0f, 0.0f);
        *g_bDoNotUseCameraDT = true;
        s_Current->_pSetCamera = this;
        // Above 100 the original can black the screen out for the cut; it never switches that on.
    }
}

void CSetCamera::OnActivate(bool) {
    local_players::ForEach([&] { Show(); });
    CreateScriptAction(this, crcOnRestore, CScriptManager::Get().CreateTrigger(_cEndOnTrigger), 0.0f);
}

bool CSetCamera::OnRestore() {
    local_players::ForEach([&] { Restore(); });
    return false;
}

void CSetCamera::Restore() {
    if (s_Current->_pSetCamera != this)
        return;
    s_Current->_pSetCamera = nullptr;
    *g_bDoNotUseCameraDT = false;
    s_Current->_fMaxPriority = -1.0f;
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *pSoldier = pViewed && pViewed->_pActor ? pViewed->_pActor->GetSoldierPtr() : nullptr;
    if (pSoldier && pSoldier->_pSoldier)
        g_CameraManager->SwitchGameplayViewTo(pSoldier->_pSoldier, 0.0f);
    else if (CVehicle *pVehicle = pViewed ? pViewed->GetVehicle() : nullptr)
        g_CameraManager->SwitchViewToVehicle(pVehicle);
    else
        g_CameraManager->SwitchGameplayViewTo(nullptr, 0.0f);
    CameraMain &camera = g_CameraManager->_CameraMain;
    camera._pFollowObject = nullptr;
    camera._FollowFactor = 0.0f;
    camera._CinematicZoomSpeed = 0.0f;
    camera._CinematicZoomTarget = 0.0f;
    if (camera._bOffsetsSaved) {
        g_CameraTune._LookatVertOffset = camera._SavedLookatVertOffset;
        g_CameraTune._TiltOffset = camera._SavedTiltOffset;
        camera._bOffsetsSaved = false;
    }
    camera._VerticalOffsetTarget = 0.0f;
    camera._VerticalOffsetSpeed = 0.0f - camera._VerticalOffset;
    g_CameraManager->_CameraStack[4] = CAMERA_ID_NONE;
    g_CameraManager->DetermineStackIndex();
}

void CSetCamera::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("EndOnTrigger", sToken))
        _cEndOnTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Location", sToken))
        _cLocation = GetCRC(buf);
    else if (!str::CompareNoCase("Direction", sToken))
        _cDirection = GetCRC(buf);
    else if (!str::CompareNoCase("BlendFactor", sToken))
        _fBlendFactor = GetFloat(buf);
    else if (!str::CompareNoCase("Priority", sToken))
        _fPriority = GetFloat(buf);
    else if (!str::CompareNoCase("GenericString", sToken))
        _cSlotList.Append(GetCRC(buf));
}

void CSetCamera::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(s_Current->_pSetCamera == this);
    } else if (pass == LSP_LOAD) {
        if (pStream->ReadBit()) {
            s_Current->_pSetCamera = this;
            *g_bDoNotUseCameraDT = true;
            s_Current->_fMaxPriority = _fPriority;
        }
    }
}

CScriptAction *CSetCamera::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetCamera::GetDebugName() const {
    return "CSetCamera";
}

}  // namespace fswth
