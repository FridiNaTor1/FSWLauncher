#include "fswth/main/CleanupHandler.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/CDeadGuy.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/gps/CHUDGPS.h"
#include "fswth/hud/hud_misc/HUDManager.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterialVolumetric.h"
#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/GameWorld.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/CSubtitleManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/objects/foliage/CBillboardTree.h"
#include "fswth/objects/props/CGateManager.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CDisableUI.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/sky/SkyHorizon.h"
#include "fswth/sound/CAmbientSound.h"
#include "fswth/sound/CInteractiveMusic.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CRealtimeTuner.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

void PerMissionCleanup() {
    CLoadSave::s_StaticIDs = 0;
    CDeadGuy::ClearData();
    local_players::ForEach([] { g_CameraManager->Cleanup(); });
    CSubtitleManager::Get().Cleanup();
    CDecalManager::Get().Shutdown();
    CBillboardTree::Shutdown();
    CGateManager::Get().Cleanup();
    CSpawnManager::Get().ClearData();
    CAIManager::Get().Cleanup();
    CRulesManager::Get().Cleanup();
    CRulesCache::FlushAll();
    ShortRangeCleanCache();
    CGroupManager::Get().ClearData();
    CFactionManager::Get().Cleanup();
    CFlagManager::Get().Cleanup();
    CRealtimeTuner::Get().Cleanup();
    CPropManager::Get().Cleanup();
    CBulletManager::Get().Cleanup();
    CAirstrikeChopper::Get().Cleanup();
    CEffectsManager::Get().CleanUp();
    HUDManager::Cleanup();
    CReportingManager::Get().Cleanup();
    CObjectiveManager &objectives = CObjectiveManager::Get();
    objectives._ObjectiveList.RemoveAll();
    local_players::ForEach([] {
        CObjectiveManager::View &view = *CObjectiveManager::_View;
        view._bObjectiveMode = view._bSeenRequest = view._bSeen = false;
    });
    CCinematicManager::Get().Cleanup();
    CScriptManager::Get().Cleanup();
    CInteractiveMusic::Get().Cleanup();
    CAmbientSound::Cleanup();
    CGameWorld::Reset();
    CSceneManager::Get().Cleanup();
    CSceneManager::Get().ClearData();
    CProjectileManager::Get().Cleanup();
    CHavokManager::Get().Cleanup();
    CHUDGPS::MissionCleanup();
    CActivatePopup::pCurrent = nullptr;
    CScoreManager::Get().Cleanup();
    CPlayerManager::Get().Cleanup();
    CNetState::Get().ClearGameCopy();
    CDisableUI::Cleanup();
    LocationCleanup();
    ZeroVideo::GetVideo()->Cleanup();
    MovementCursor().Destroy();
    Close_Sky();
    ZeroConsole::Get().Cleanup();
    MsgManager().Cleanup();
    Debug::Cleanup();
    XBWaterManager::Get().reset();
    XBVoxelManager::Get().reset();
    g__lpDefaultVoxelStates = nullptr;
}

}  // namespace fswth
