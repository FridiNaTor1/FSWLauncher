#include "fswth/runtime/course_log.h"

#include <cinttypes>
#include <cstdio>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraAfterEffects.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/frame.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth::course_log {

static std::FILE *g_File;
static uint32_t g_SeedAt;
static unsigned int g_Seed;

bool Open(const std::filesystem::path &file) {
    Close();
    g_File = std::fopen(file.string().c_str(), "wb");
    return g_File != nullptr;
}

void Close() {
    if (g_File)
        std::fclose(g_File);
    g_File = nullptr;
}

void SeedAt(uint32_t ms, unsigned int seed) {
    g_SeedAt = ms;
    g_Seed = seed;
}

void Write() {
    const uint32_t now = static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
    CRandomManager &random = CRandomManager::Get();
    if (g_SeedAt && now >= g_SeedAt) {
        random.SetSeeds(g_Seed);
        g_SeedAt = 0;
    }
    if (!g_File)
        return;
    const CMovementCursor &cursor = MovementCursor();
    const CameraMain &camera = g_CameraManager->_CameraMain;
    const ZeroVector3 &at = cursor._PresentLocationData._WorldPos;
    std::fprintf(g_File, "{\"time\": %" PRIu32 ", \"frame\": %" PRIu32 ", \"cursor\": [%d, %.9g, %.9g], \"camera\": [%.9g, %.9g], ",
            now, frame::Count(), static_cast<int>(cursor._State), at.x,
            at.z, camera._Azimuth, camera._Inclination);
    const CameraAfterEffects &shake = *g_CameraAfterEffects;
    std::fprintf(g_File, "\"shake\": [%" PRIu32 ", %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g, %.9g], \"men\": {",
            random._cameraRand._seed, shake._ExplosionMag, shake._SteadyCamOffset.x,
            shake._SteadyCamOffset.y, shake._SteadyCamOffset.z, shake._SteadyCamVel.x, shake._SteadyCamVel.y,
            shake._SteadyCamVel.z, shake._SteadyCamForceVec.x, shake._SteadyCamForceVec.y, shake._SteadyCamForceVec.z,
            shake._SteadyCamTimer);
    const char *comma = "";
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (const CAISoldier *pMan = node->info->GetAISoldier(); pMan && pMan->_pSoldier) {
            const CHuman &man = *pMan->_pSoldier;
            std::fprintf(g_File, "%s\"%08x\": [%.9g, %.9g]", comma, node->info->_cCoreName.crc, man._CurPos.x, man._CurPos.z);
            comma = ", ";
        }
    std::fprintf(g_File, "}, \"seeds\": [%" PRIu32 ", %" PRIu32 ", %" PRIu32 ", %" PRIu32 ", %" PRIu32 ", %" PRIu32 ", %" PRIu32 ", %" PRIu32 "]%s}\n",
            random._missionRand._seed, random._aiRand._seed, random._propRand._seed, random._projectileRand._seed,
            random._soundRand._seed, random._cameraRand._seed, random._effectsRand._seed, random._skyRand._seed,
            AsOriginal() ? ", \"as_original\": true" : "");
}

}  // namespace fswth::course_log
