#include "fswth/runtime/hash_log.h"

#include <cinttypes>
#include <cstdio>

#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/frame.h"

namespace fswth::hash_log {

static std::FILE *g_File;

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

bool IsOpen() {
    return g_File;
}

void Write(uint32_t ragdoll, uint32_t script, uint32_t projectile, uint32_t ai, uint32_t hash) {
    if (!g_File)
        return;
    const CRandomManager &random = CRandomManager::Get();
    const uint32_t seeds[8] = {random._missionRand._seed, random._aiRand._seed, random._propRand._seed,
            random._projectileRand._seed, random._soundRand._seed, random._cameraRand._seed, random._effectsRand._seed,
            random._skyRand._seed};
    std::fprintf(g_File, "{\"ragdoll\": %" PRIu32 ", \"frame\": %" PRIu32 ", \"seeds\": [", ragdoll, frame::Count());
    for (int i = 0; i < 8; i++)
        std::fprintf(g_File, i ? ", %" PRIu32 : "%" PRIu32, seeds[i]);
    std::fprintf(g_File,
            "], \"random\": %" PRIu32 ", \"time\": %" PRIu32 ", \"script\": %" PRIu32 ", \"projectile\": %" PRIu32
            ", \"ai\": %" PRIu32 ", \"hash\": %" PRIu32 "}\n",
            seeds[0] ^ seeds[1] ^ seeds[2] ^ seeds[3], static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs()), script,
            projectile, ai, hash);
    std::fflush(g_File);
}

}  // namespace fswth::hash_log
