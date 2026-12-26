#include "fswth/runtime/step_log.h"

#include <algorithm>
#include <bit>
#include <cinttypes>
#include <cstdio>
#include <deque>
#include <string>
#include <unordered_map>
#include <vector>

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth::step_log {

static std::FILE *g_File;
static std::deque<Step> g_Kept;
static size_t g_nKept;
static Step *g_pStep;  // the one that is being filled
static std::unordered_map<uint32_t, std::string> g_Names;  // by the man's number

bool Open(const std::filesystem::path &file, size_t nKept) {
    if (g_File)
        std::fclose(g_File);
    g_File = std::fopen(file.string().c_str(), "wb");
    g_Kept.clear();
    g_nKept = nKept;
    return g_File != nullptr;
}

void Flush() {
    if (!g_File)
        return;
    for (const Step &step : g_Kept) {
        std::fprintf(g_File, "%" PRIu32, step.time);
        for (const Part &part : step.parts) {
            if (part.pMan)
                std::fprintf(g_File, " %s.%s:%" PRIx32, part.pMan->c_str(), part.what, part.value);
            else if (part.index >= 0)
                std::fprintf(g_File, " %s%d.%08" PRIx32 ":%" PRIx32, part.what, part.index, part.id, part.value);
            else
                std::fprintf(g_File, " %s:%" PRIx32, part.what, part.value);
        }
        std::fputc('\n', g_File);
    }
    g_Kept.clear();
    std::fflush(g_File);
}

template <typename... T>
static uint32_t Mix(const T &...values) {
    uint32_t hash = 0;
    const auto mix = [&](uint32_t value) { hash = std::rotl(hash, 5) * 0x01000193 ^ value; };
    const auto put = [&](const auto &value) {
        if constexpr (requires { value.x; value.y; value.z; })
            mix(std::bit_cast<uint32_t>(value.x)), mix(std::bit_cast<uint32_t>(value.y)), mix(std::bit_cast<uint32_t>(value.z));
        else if constexpr (std::is_same_v<std::remove_cvref_t<decltype(value)>, float>)
            mix(std::bit_cast<uint32_t>(value));
        else
            mix(static_cast<uint32_t>(value));
    };
    (put(values), ...);
    return hash;
}

static uint32_t Place(const ZeroMatrix &m) {
    return Mix(m.right___, m.up___, m.front___, m.posit___);
}

static void Put(const char *what, uint32_t value, int index = -1, uint32_t id = 0) {
    g_pStep->parts.push_back({what, nullptr, index, id, value});
}

static void PutMan(CAISoldier &man) {
    CHuman &body = *man._pSoldier;
    std::string &name = g_Names[man.GetID()];
    if (name.empty()) {
        name = static_cast<const char *>(body._DisplayName);
        std::replace_if(name.begin(), name.end(), [](char c) { return c == ' ' || c == ':'; }, '_');
    }
    const auto part = [&](const char *what, uint32_t value) { g_pStep->parts.push_back({what, &name, -1, 0, value}); };
    part("actor", man.CAIActor::HashState());
    part("ai", man.HashState());
    part("scanner", man._Scanner.HashState());
    part("gestures", man._Gesticulator.HashState());
    part("orator", man._Orator.HashState());
    part("pos", Mix(body._CurPos));
    part("place", Place(body._LocalMtx));
    part("headpos", Mix(body._HeadPos, body._HeadIdle));
    part("head", Place(body._pCtHead->_WorldMtx));
    part("anim", Mix(body._pAnim->_Mode, body._pAnim->_Idle, body._pAnim->_Time, body._pAnim->_Blend));
    if (body._pRagdoll)
        part("ragdoll", body._pRagdoll->HashState());
}

Step Collect() {
    Step step{static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs()), {}};
    g_pStep = &step;
    const CRandomManager &random = CRandomManager::Get();
    Put("rand.mission", random._missionRand._seed);
    Put("rand.ai", random._aiRand._seed);
    Put("rand.prop", random._propRand._seed);
    Put("rand.projectile", random._projectileRand._seed);
    Put("projectiles", CProjectileManager::Get().HashState());
    for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
        if (CAISoldier *pMan = node->info->GetAISoldier(); pMan && pMan->_pSoldier)
            PutMan(*pMan);
    CScriptManager &scripts = CScriptManager::Get();
    int i = 0;
    for (auto *node = scripts._kActions.GetFirst(); node; node = node->next)
        Put("action", node->info->HashState(), i++, node->info->_pCallback ? node->info->_pCallback->GetFuncCRC().GetCRC() : 0);
    for (i = 0; i < scripts._kExpressionsArray.GetCount(); i++)
        Put("expression", scripts._kExpressionsArray[i]->HashState(), i, scripts._kExpressionsArray[i]->GetTypeID().GetCRC());
    uint32_t vehicles = 0;
    for (auto *node = CPropManager::Get().GetVehicleTree().Minimum(); node; node = node->Next())
        vehicles = Mix(vehicles, Place(node->info->_WorldMtx));
    Put("vehicles", vehicles);
    uint32_t props = 0, destinations = 0;
    for (auto *node = CPropManager::Get().GetPropTree().Minimum(); node; node = node->Next())
        props = Mix(props, Place(node->info->_WorldMtx));
    for (auto *node = CPropManager::Get().GetAnimPropTree().Minimum(); node; node = node->Next())
        props = Mix(props, Place(node->info->_WorldMtx));
    Put("props", props);
    for (auto *node = CAIManager::Get()._Squads.first; node; node = node->next) {
        ZeroList<ZeroVector3> list;
        node->info->GetDestinationList(list);
        for (auto it = list.GetHead(); it; it++)
            destinations = Mix(destinations, *it);
    }
    Put("destinations", destinations);
    Put("covercache", CRulesCache::Get().HashState());
    Put("rangecache", ShortRangeHashState());
    Put("formationcaches", CAIFormationCache::HashState());
    return step;
}

void Write() {
    if (!g_File)
        return;
    if (g_nKept && g_Kept.size() >= g_nKept)
        g_Kept.pop_front();
    g_Kept.push_back(Collect());
    if (!g_nKept)
        Flush();
}

}  // namespace fswth::step_log
