#include "fswth/runtime/trace.h"

#include <cinttypes>
#include <cstdio>
#include <type_traits>
#include <utility>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/frame.h"

namespace fswth::trace {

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

void Call(const char *function, const char *parameter, std::int64_t value) {
    if (!g_File)
        return;
    std::fprintf(g_File, "{\"frame\": %" PRIu32 ", \"function\": \"%s\", \"%s\": %" PRId64 "}\n", frame::Count(), function,
            parameter, value);
    std::fflush(g_File);
}

void Call(const char *function, const char *parameter, CRC value) {
    if (!g_File)
        return;
    std::fprintf(g_File, "{\"frame\": %" PRIu32 ", \"function\": \"%s\", \"%s\": \"CRC 0x%08x\"}\n", frame::Count(), function,
            parameter, value.crc);
    std::fflush(g_File);
}

static void Field(const char *name, float value) { std::fprintf(g_File, ", \"%s\": %.9g", name, value); }

static void Field(const char *name, const ZeroVector3 &value) {
    std::fprintf(g_File, ", \"%s\": {\"x\": %.9g, \"y\": %.9g, \"z\": %.9g}", name, value.x, value.y, value.z);
}

static void Field(const char *name, const char *value) { std::fprintf(g_File, ", \"%s\": \"%s\"", name, value); }

template <typename T>
    requires std::is_integral_v<T> || std::is_enum_v<T>
static void Field(const char *name, T value) {
    if constexpr (std::is_enum_v<T>)
        std::fprintf(g_File, ", \"%s\": %d", name, static_cast<int>(value));
    else if constexpr (std::is_signed_v<T>)
        std::fprintf(g_File, ", \"%s\": %" PRId64, name, static_cast<std::int64_t>(value));
    else
        std::fprintf(g_File, ", \"%s\": %" PRIu64, name, static_cast<std::uint64_t>(value));
}

template <typename T>
static void Field(const char *name, const T *value) {
    if (value)
        Field(name, *value);
    else
        std::fprintf(g_File, ", \"%s\": null", name);
}

void Man(const char *function, const CAISoldier &man) {
    if (!g_File)
        return;
    std::fprintf(g_File, "{\"frame\": %" PRIu32 ", \"function\": \"%s\"", frame::Count(), function);
    Field("this->_pSoldier->_DisplayName", man._pSoldier->_DisplayName.GetString());
    Field("this->_pSoldier->_CurPos", man._pSoldier->_CurPos);
    Field("this->_pSoldier->_CurAngle", man._pSoldier->_CurAngle);
    Field("this->_pSoldier->_IdleReq", man._pSoldier->_IdleReq);
    Field("this->_pSoldier->_MoveReq", man._pSoldier->_MoveReq);
    Field("this->_pSoldier->_DmgState", man._pSoldier->_DmgState);
    Field("this->_Label.crc", man._Label.crc);
    Field("this->_Side", man._Side);
    Field("this->_fHostilityLevel", man._fHostilityLevel);
    Field("this->_CurFOVDot", man._CurFOVDot);
    Field("this->_ActorFlags", man._ActorFlags);
    Field("this->_Flags", man._Flags);
    Field("this->_Pos", man._Pos);
    Field("this->_pCell->_Name.crc", man._pCell ? &man._pCell->_Name.crc : nullptr);
    Field("this->_pCellEdge->_Name.crc", man._pCellEdge ? &man._pCellEdge->_Name.crc : nullptr);
    Field("this->_EdgeDistance", man._EdgeDistance);
    Field("this->_CornerDistance", man._CornerDistance);
    Field("this->_Facing", man._Facing);
    Field("this->_PositionCode", man._PositionCode);
    Field("this->_FormationPos", man._FormationPos);
    Field("this->_CurTarget", man._CurTarget);
    Field("this->_LastRequestedFacing", man._LastRequestedFacing);
    Field("this->_ForcedCoverage", man._ForcedCoverage);
    Field("this->_CoverBonus", man._CoverBonus);
    Field("this->_TargetShift", man._TargetShift);
    Field("this->_RequestedPosture", man._RequestedPosture);
    Field("this->_PrePosture", man._PrePosture);
    Field("this->_Role", man._Role);
    Field("this->_IdleCoverTime", man._IdleCoverTime);
    Field("this->_LazyTime", man._LazyTime);
    Field("this->_VOStress", man._VOStress);
    Field("this->_ReloadTime", man._ReloadTime);
    Field("this->_PanicLevel", man._PanicLevel);
    Field("this->_TeamTime", man._TeamTime);
    Field("this->_BoredTime", man._BoredTime);
    Field("this->_IdleTime", man._IdleTime);
    Field("this->_DeathTime", man._DeathTime);
    Field("this->_CorpseTime", man._CorpseTime);
    Field("this->_GrenadeDetected", man._GrenadeDetected);
    Field("this->_SelfPreservationID", man._SelfPreservationID);
    Field("this->_UnderFireID", man._UnderFireID);
    Field("this->_FireSectorID", man._FireSectorID);
    Field("this->_ActionQueues[0].count", man._ActionQueues[0].count);
    Field("this->_ActionQueues[1].count", man._ActionQueues[1].count);
    Field("this->_ActionQueues[2].count", man._ActionQueues[2].count);
    Field("this->_ActionQueues[3].count", man._ActionQueues[3].count);
    Field("this->_ActionQueues[4].count", man._ActionQueues[4].count);
    Field("this->_ActionQueues[5].count", man._ActionQueues[5].count);
    Field("this->_ThreatTracker._Threats.count", man._ThreatTracker._Threats.count);
    Field("this->_ThreatTracker._LastShooterTime", man._ThreatTracker._LastShooterTime);
    Field("this->_ThreatTracker._Flags", man._ThreatTracker._Flags);
    Field("this->_RulesHelper._State", man._RulesHelper._State);
    Field("this->_RulesHelper._StateTime", man._RulesHelper._StateTime);
    Field("this->_RulesHelper._UnderFireTime", man._RulesHelper._UnderFireTime);
    Field("this->_RulesHelper._EngageTime", man._RulesHelper._EngageTime);
    Field("this->_RulesHelper._Shield", man._RulesHelper._Shield);
    Field("this->_RulesHelper._LastKnownCoverage", man._RulesHelper._LastKnownCoverage);
    Field("this->_RulesHelper._Flags", man._RulesHelper._Flags);
    Field("this->_Scanner._CurScanVector", man._Scanner._CurScanVector);
    Field("this->_Scanner._ScanTime", man._Scanner._ScanTime);
    Field("this->_Scanner._IdleTime", man._Scanner._IdleTime);
    Field("this->_Scanner._CurMinAngle", man._Scanner._CurMinAngle);
    Field("this->_Scanner._CurMaxAngle", man._Scanner._CurMaxAngle);
    Field("this->_Scanner._Flags", man._Scanner._Flags);
    Field("this->_Gesticulator._State", man._Gesticulator._State);
    Field("this->_Gesticulator._GestList.count", man._Gesticulator._GestList.count);
    Field("this->_Orator._OratList.count", man._Orator._OratList.count);
    Field("this->_bPlayable", static_cast<int>(man._bPlayable));
    const CSoldier *pBody = man._pSoldier->GetSoldier();
    Field("((CSoldier *)this->_pSoldier)->_eWound", pBody ? static_cast<int>(pBody->_eWound) : 0);
    Field("((CSoldier *)this->_pSoldier)->_DeathTimer", pBody ? pBody->_DeathTimer : 0.0f);
    Field("this->_pSoldier->_pCurrentWeapon->_Ammo[0]", man._pSoldier->_pCurrentWeapon ? &man._pSoldier->_pCurrentWeapon->_Ammo[0] : nullptr);
    std::fprintf(g_File, "}\n");
}

void Seeds(const char *function) {
    if (!g_File)
        return;
    const CRandomManager &random = CRandomManager::Get();
    const std::pair<const char *, uint32_t> seeds[] = {{"mission", random._missionRand._seed}, {"ai", random._aiRand._seed},
            {"prop", random._propRand._seed}, {"projectile", random._projectileRand._seed}, {"sound", random._soundRand._seed},
            {"camera", random._cameraRand._seed}, {"effects", random._effectsRand._seed}, {"sky", random._skyRand._seed}};
    std::fprintf(g_File, "{\"frame\": %" PRIu32 ", \"function\": \"%s\"", frame::Count(), function);
    for (const auto &[name, seed] : seeds)
        std::fprintf(g_File, ", \"CRandomManager::manager._%sRand._seed\": %" PRIu32, name, seed);
    std::fprintf(g_File, "}\n");
}

}  // namespace fswth::trace
