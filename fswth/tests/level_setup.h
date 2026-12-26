#pragma once
// A level's objects loaded the way the game does it, without the mission around them (props, physics, the AI's map)
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/import/records.h"
#include "fswth/import/wld.h"
#include "fswth/import/world.h"
#include "fswth/libraries/animation/AnimationDatabase.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/buildings/Building.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/objects/foliage/CBillboardTree.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/sky/SkyHorizon.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/tests/installed.h"

namespace fswth::test {

template <typename T>
T WorldRecord(const import::WorldChunk &chunk) {
    T record{};
    std::memcpy(static_cast<void *>(&record), chunk.data.data(), std::min(sizeof(T), chunk.data.size()));
    return record;
}

struct LevelSetup {
    import::MainTex shared;
    std::vector<uint8_t> tex, file;
    std::vector<unsigned char> worldData;
    import::World world;

    // Once for the program: what stands before any level
    bool Begin(const std::filesystem::path &install, std::string &error) {
        (new XBVideo)->Create(ZeroVideoDesc(nullptr), true, false);
        ZeroVideo::GetVideo()->_pCamera = ZeroVideo::GetVideo()->CreateCamera(1.0f, 1000.0f, 1.4f, 1.0f);
        CSoundEngineXACT::Get();
        CScoreManager::Create();
        CSettings::Init();
        CCampaignManager::_pCampaignManager = new CCampaignManager;
        return LoadSharedTextures(install, tex, shared, error);
    }

    bool Load(const std::filesystem::path &path, std::string &error) {
        file = ReadInstalledFile(path);
        auto pak = std::make_unique<import::WldPak>();
        if (!pak->load(file, &error) || !TakeSharedTextures(*pak, shared, error))
            return false;
        CRC worldName;
        for (const auto &temp : pak->tempFiles()) {
            import::World candidate;
            if (temp.data.size() > 4 && temp.data[0] == import::World::kVersion && candidate.read(temp.data)) {
                worldName = CRC(static_cast<int>(temp.crc));
                worldData.assign(temp.data.begin(), temp.data.end());
            }
        }
        world = {};
        if (!world.read(worldData, &error))
            return false;
        UsePAK(std::move(pak));
        InitLevel();
        CPropManager::Get().Setup();
        // The level's own pieces stand where their building puts them
        for (const import::WorldChunk &chunk : world.chunks)
            if (chunk.tag == import::WorldTag("WRLD"))
                for (ZeroObject *part = FindMesh(CRC(static_cast<int>(WorldRecord<import::WLDWorld>(chunk).mesh))); part; part = part->GetSibling())
                    part->UpdateWorldMatrix(true);
        CHavokManager::Get().Setup();
        CPhysicsManager::Get().Setup();
        CAITuning::Get().Setup();
        CAIResourceManager::Get().Setup();
        CScriptManager::Get().Setup();
        char cells[] = "level.cell";
        if (CAICellmap::Get().Load(cells) != CAICellmap::ERR_NONE || LoadWLD(worldName) != 1) {
            error = "level.cell or the world file";
            return false;
        }
        CAICellmap::Get().Setup();
        return true;
    }

    void Unload() {
        CSoundEngine::_pInstance->UpdateSources(0.0f);  // nobody updates the sound here
        CEffectsManager::Get().CleanUp();
        CParticleManager::Get().Cleanup();
        CSpawnManager::Get().ClearData();
        CGroupManager::Get().ClearData();
        CFactionManager::Get().Cleanup();
        CFlagManager::Get().Cleanup();
        CPropManager::Get().Cleanup();
        CScriptManager::Get().Cleanup();
        CPhysicsManager::Get().Cleanup();
        CAICellmap::Get().Cleanup();
        CAIResourceManager::Get().Cleanup();
        CHavokManager::Get().Cleanup();
        CGameWorld::_pBuilding->Release();
        CGameWorld::_pBuilding = nullptr;
        AnimDatabaseManager::Get().Cleanup();
        // As PerMissionCleanup does: the trees, the waters and the sky hold materials and objects of the level,
        // the scene the animated ones
        CBillboardTree::Shutdown();
        CSceneManager::Get().Cleanup();
        CSceneManager::Get().ClearData();
        XBWaterManager::Get().reset();
        Close_Sky();
        FreeLevel();
    }
};

}  // namespace fswth::test
