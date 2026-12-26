#include "fswth/main/CApplicationManager.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOReportmanager.h"
#include "fswth/debug/CInitSyncManager.h"
#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/CCameraGFX.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CFly.h"
#include "fswth/effects/CFogOfWar.h"
#include "fswth/effects/CGnat.h"
#include "fswth/effects/CLaserAim.h"
#include "fswth/effects/CParticleStorm.h"
#include "fswth/effects/CScreenBloom.h"
#include "fswth/effects/CSimpleShadow.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/CParticleMaterial.h"
#include "fswth/effects/xbeffects/HeatEffect.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/CHUDCompass.h"
#include "fswth/hud/hud_indicators/CHUDIncomingFireIndicator.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveIndicator.h"
#include "fswth/hud/hud_misc/CHUDActorDataManager.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/hud/hud_util/CHUDLaserTrail.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/libraries/animation/AnimationDatabase.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/CApplicationContext.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/CSubtitleManager.h"
#include "fswth/managers/CVoxelManager.h"
#include "fswth/managers/CacheManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetObject.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/CLODObject.h"
#include "fswth/objects/props/CGateManager.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/soldiers/CDownPoseManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/runtime/large_blocks.h"
#include "fswth/runtime/small_blocks.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateCellEdge.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/sky/SkyDome.h"
#include "fswth/sky/SkyFlat.h"
#include "fswth/sky/SkyPlanet.h"
#include "fswth/sound/CInteractiveMusic.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundMap.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/ui/UICompass.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/ui/menusystem/CStateUpdate.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/ui/video/BinkTextures.h"
#include "fswth/ui/video/VideoManager.h"

namespace fswth {

CApplicationManager::CApplicationManager()
    : _pCurrentContext(nullptr), _pNextContext(nullptr), _apContexts(), _numContexts(0), _bContextShouldRestart(false),
      _bAppQuit(false) {
}

CApplicationManager &CApplicationManager::Get() {
    static CApplicationManager singleton;
    return singleton;
}

bool CApplicationManager::Run() {
    if (_bAppQuit) {
        if (_pCurrentContext)
            _pCurrentContext->Shutdown();
        Cleanup(true);
        _pCurrentContext = nullptr;
        _pNextContext = nullptr;
        return false;
    }
    while (_pNextContext) {
        const large_blocks::Level level;
        if (_pCurrentContext)
            _pCurrentContext->Shutdown();
        Cleanup(false);
        small_blocks::GiveBack();
        _pCurrentContext = _pNextContext;
        _pNextContext = nullptr;
        _pCurrentContext->Setup();
    }
    if (_pCurrentContext) {
        if (_bContextShouldRestart) {
            const large_blocks::Level level;
            _pCurrentContext->Restart();
            _bContextShouldRestart = false;
        }
        _pCurrentContext->Update();
    }
    return _pCurrentContext != nullptr;
}

void CApplicationManager::ContextSwitch(CRC nextContextName) {
    for (CApplicationContext *pContext : _apContexts)
        if (pContext && pContext->GetName() == nextContextName) {
            _pNextContext = pContext;
            return;
        }
}

void CApplicationManager::RestartCurrentContext() {
    _bContextShouldRestart = true;
}

void CApplicationManager::Shutdown() {
    _bAppQuit = true;
}

void CApplicationManager::RegisterContext(CApplicationContext *pContext) {
    _apContexts[_numContexts++] = pContext;
}

// Makes every manager that is created on first use, so that none of them lands in a level's memory.
void CApplicationManager::Init() {
    g_InputSysManager->Init();
    CNetState::Get();
    CRandomManager::Get();
    CCinematicManager::Get();
    CFogOfWar::Get();
    CScreenBloom::Get();
    CParticleStorm::Get();
    CAIVOManager::Get();
    CAIManager::Get();
    CHUDDPad::Get();
    CHUDIncomingFireIndMgr::Get();
    CDecalManager::Get().InitShaders();
    CSkyDomeEnvironment::Get();
    CSkyFlatEnvironment::Get();
    CSkyPlanetEnvironment::Get();
    XBHeatEffect::Get();
    XBMovieEffect::Get();
    CUICompass::Get();
    CReplayDisplay::Get();
    CSceneManager::Get();
    CDownPoseManager::Get();
    CSoundMap::Get();
    CVideoManager::Get();
    CProjectileManager::Get();
    CParticleManager::Get();
    CEffectsManager::Get();
    CCameraGFX::Get();
    CSimpleShadow::Get();
    CPhysicsManager::Get();
    CGrenadeCursor::Get();
    CHUDCompass::Get();
    CHUDDesignatorManager::Get();
    CReplayManager::Get();
    CVoxelManager::Get();
    CFactionManager::Get();
    CStateUpdate::Get();
    CInteractiveMusic::Get();
    CHavokManager::Get();
    CInitSyncManager::Get();
    CHUDCmd::Get();
    CTargetCursor::Get();
    CPropManager::Get();
    CAICellmap::Get();
    CSpawnManager::Get();
    CAIRSPManager::Get();
    CNetObject::Get();
    CHUDGPSManager::Get();
    CAirstrikeChopper::Get();
    CBulletManager::Get();
    CGateManager::Get();
    CSubtitleManager::Get();
    CAIPathfinder::Get();
    CAIVOReportManager::Get();
    CHUDTexGroups::Get();
    MovementCursor();
    CHUDActorDataManager::Get();
    CHUDObjectiveIndicator::Get();
    CCacheManager::Get();
    CHUDIncomingFireIndMgr::Get();
    CUIFont::InitShaders();
    XBWarmEffect::Get();
    XBVoxelManager::Get();
    XBWaterManager::Get();
    BinkTextureSet::Init();
    CUIInputSystem::Init();
    MsgManager().UpdateHandlers();
    // The memory manager's own heap (ZeroMemoryManager::Init, the online heap) has no counterpart here.
    ZeroTexGroup::_bUseGroup2 = true;
    ZeroStateGroup::_bUseGroup2 = true;
    XBSurface::MarkMemory();
}

void CApplicationManager::Cleanup(bool) {
    CNetManager::Get().Cleanup();
    globals._video.Cleanup();
    CCinematicManager::Get().Cleanup();
    ZeroStateGroup::Cleanup();
    ZeroTexGroup::Cleanup();
    CLODObject::Cleanup();
    CParticleManager::Get().Cleanup();
    CParticleMeshRenderer::Cleanup();
    CParticleTextureRenderer::Cleanup();
    CParticleHeatTextureRenderer::Cleanup();
    ZeroVideo::PurgeTempObjects();
    AnimDatabaseManager::Get().Cleanup();
    CSoldier::FreeTables();
    CCivilian::FreeTables();
    CAnimHead::FreeTables();
    CScreenBloom::Get().Cleanup();
    CFogOfWar::Get().Cleanup();
    CPhysicsManager::Get().Cleanup();
    CUICompass::Get().Cleanup();
    CReplayDisplay::Get().Cleanup();
    CReplayManager::Get().Cleanup();
    ZeroTime::GetSimTime()._bPaused = false;
    CVideoManager::Get().Cleanup();
    CleanupZeroLine();
    CHUDLaserTrail::Cleanup();
    g_HUDSubtitleManager.Cleanup();
    g_TopMovieSubtitleManager.Cleanup();
    g_BottomMovieSubtitleManager.Cleanup();
    g_BriefingSubtitleManager.Cleanup();
    CActivateCellEdge::Cleanup();
    CGrenadeCursor::Get().Cleanup();
    CScoreManager::Get().Cleanup();
    CExplosionTrigger::Cleanup();
    CFly::Cleanup();
    CGnat::Cleanup();
    CLaserAim::Cleanup();
    CHUDCompass::Get().Cleanup();
    CHUDDesignatorManager::Get().Cleanup();
    UILineCleanup();
    CSoundEngine::Get().Shutdown();
    CSoundMap::Get().Cleanup();
    FreeLevel();
    CParticle::Cleanup();
    CVoxelManager::Get().Cleanup();
    XBWaterManager::Get().reset();
    ZeroVideo::GetVideo()->Cleanup();
    ZeroVideo::GetVideo()->ClearSurfaces();
    XBSurface::Cleanup();
    XBMaterial::Cleanup();
    Debug::Cleanup();
    g_InputSysManager->Cleanup();
    CLoadSaveManager::Get().Cleanup();
}

CApplicationManager::~CApplicationManager() {
}

}  // namespace fswth
