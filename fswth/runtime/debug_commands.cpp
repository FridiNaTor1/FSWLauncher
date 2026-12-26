#include "fswth/runtime/debug_commands.h"

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <sstream>

#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/debug_console.h"
#include "fswth/runtime/debug_names.h"
#include "fswth/runtime/debug_overlays.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported_list.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivatePopup.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/ui/manager/CPlayerManager.h"

namespace fswth {

extern bool g_bAIAllowScanning, g_AIAllowSelfPreservation, g_AIAllowThreatTracking, g_AIAllowDeath, g_AIThreatSharing,
        g_AIUSFriendlyFire, g_bAIPanic, g_bAIFogOfWar, g_AIUseHandSignals, g_bNoUSDamage, g_bNoUSCER, g_AIAllSuppress;

namespace debug_commands {

static std::string Form(const char *pFormat, ...) {
    char text[512];
    va_list args;
    va_start(args, pFormat);
    std::vsnprintf(text, sizeof text, pFormat, args);
    va_end(args);
    return text;
}

static std::string Place(const ZeroVector3 &pos) {
    return Form("%.1f %.1f %.1f", pos.x, pos.y, pos.z);
}

template <size_t N>
static const char *NameOf(const char *const (&names)[N], int value) {
    return value >= 0 && value < static_cast<int>(N) ? names[value] : "?";
}

static const char *const STATES[] = {"inactive", "queued", "active"};
static const char *const TYPES[] = {"unknown", "civilian", "soldier", "vehicle"};
static const char *const DAMAGES[] = {"unhurt", "flesh wound", "immobile", "aided", "dead"};
static const char *const ROLES[] = {"none", "rifleman", "grenadier", "automatic rifleman", "team leader", "squad leader"};
static const char *const ORDERS[] = {"hold", "follow", "hold steal", "despawn", "strict hold", "form follow",
        "current hold", "current solo"};
static const char *const QUEUES[] = {"queue 0", "queue 1", "queue 2", "queue 3", "queue 4", "queue 5"};

// ---- what may be changed ----

bool MayChange() {
    return !CNetState::Get().IsMultiplayer() && !CReplayManager::Get().GetPlaybackStream();
}

void MarkUsed() {
    CScoreManager::Get()._bDebugUsed = true;
}

bool WasUsed() {
    return CScoreManager::Get()._bDebugUsed;
}

std::vector<Switch> &Switches() {
    static std::vector<Switch> s_Switches = {
        {"NoUSDamage", &g_bNoUSDamage, true, "our men take no damage", false},
        {"UnlimitedAmmo", &CGameWorld::_bUnlimitedAmmo, true, "rounds do not run out", false},
        {"UnlimitedGrenades", &CGameWorld::_bUnlimitedGrenades, true, "grenades do not run out", false},
        {"AllowDeath", &g_AIAllowDeath, true, "men can die", true},
        {"AllowScanning", &g_bAIAllowScanning, true, "men look around", true},
        {"AllowThreatTracking", &g_AIAllowThreatTracking, true, "men notice their enemies", true},
        {"ThreatSharing", &g_AIThreatSharing, true, "men tell each other of enemies", true},
        {"AllowSelfPreservation", &g_AIAllowSelfPreservation, true, "men look for cover on their own", true},
        {"Panic", &g_bAIPanic, true, "men can panic", true},
        {"FogOfWar", &g_bAIFogOfWar, true, "enemies out of sight are hidden", true},
        {"USFriendlyFire", &g_AIUSFriendlyFire, true, "our men can hit each other", true},
        {"AllSuppress", &g_AIAllSuppress, true, "all fire is suppressing fire", false},
        {"UseHandSignals", &g_AIUseHandSignals, true, "leaders give hand signals", true},
        {"NoUSCER", &g_bNoUSCER, true, "our men hit without the random error", false},
    };
    return s_Switches;
}

void SetSwitch(Switch &s, bool bOn) {
    if (*s.value == bOn || (s.changesGame && !MayChange()))
        return;
    *s.value = bOn;
    if (s.changesGame)
        MarkUsed();
}

void CheckSwitches() {
    for (Switch &s : Switches()) {
        if (!s.changesGame || *s.value == s.normal)
            continue;
        if (MayChange())
            MarkUsed();
        else
            *s.value = s.normal;
    }
}

// ---- whom ----

static void Add(std::vector<CCore *> &to, const ZeroList<CCore *> &cores) {
    for (auto *pNode = cores.GetFirst(); pNode; pNode = pNode->next)
        to.push_back(pNode->info);
}

static void AddTeam(std::vector<CCore *> &to, CAITeam *pTeam) {
    ZeroList<CCore *> men;
    if (pTeam)
        pTeam->GetSoldiersDeep(men, false);
    Add(to, men);
}

// "viewed", "team" (the one in view), "alpha" to "delta", "all", or the name of a man, a group or a faction
static std::vector<CCore *> Find(const std::string &who) {
    std::vector<CCore *> found;
    CFactionManager &factions = CFactionManager::Get();
    const ZeroList<CCore *> &all = CSpawnManager::Get()._CoreList;
    const auto is = [&](const char *pName) { return !str::CompareNoCase(who.c_str(), pName); };
    CRC name = debug_names::Value(who.c_str());
    if (is("viewed")) {
        if (CCore *pCore = CHUDCmd::Get()._pViewedCore)
            found.push_back(pCore);
        return found;
    }
    if (is("team")) {
        AddTeam(found, g_HUD->GetTeam());
        return found;
    }
    if (is("all")) {
        Add(found, all);
        return found;
    }
    if (is("alpha"))
        name = factions.GetLocalAlpha();
    else if (is("bravo"))
        name = factions.GetLocalBravo();
    else if (is("charlie"))
        name = factions.GetLocalCharlie();
    else if (is("delta"))
        name = factions.GetLocalDelta();
    if (name == CRC(0))
        return found;
    if (CCore *pCore = CSpawnManager::Get().GetCore(name))
        found.push_back(pCore);
    else if (const CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(name))
        Add(found, pGroup->_coreList);
    else
        for (auto *pNode = all.GetFirst(); pNode; pNode = pNode->next)
            if (pNode->info->_cFaction == name)
                found.push_back(pNode->info);
    return found;
}

static CVehicle *VehicleOf(CCore *pCore) {
    return pCore->_eType == CCore::CT_VEHICLE && pCore->_pActor ? pCore->GetVehicle() : nullptr;
}

static ZeroVector3 PlaceOf(CCore *pCore) {
    if (pCore->_pActor)
        return pCore->_pActor->GetFeetPos();
    return ZeroVector3(pCore->_mSpawnMatrix.posit___);
}

// ---- the original's commands ----

void ExecuteOnCore(CCore *pCore, const char *pCommand) {
    if (!MayChange())
        return;
    MarkUsed();
    const auto is = [pCommand](const char *pName) { return !str::Compare(pCommand, pName); };
    CGroupMemberScript *pMember = pCore->_pScript ? pCore->GetGroupMemberScript() : nullptr;
    CAISoldier *pSoldier = pCore->GetAISoldier();
    CVehicle *pVehicle = VehicleOf(pCore);
    if (is("Restart Order")) {
        if (pMember)
            pMember->FollowOrder();
    } else if (is("KillAIActions")) {
        if (pCore->_pActor)
            pCore->_pActor->KillActions(true, nullptr, false, false, AER_ABORTED);
    } else if (is("KillScriptActions")) {
        if (pCore->_pScript)
            KillAllScriptActions(pCore->_pScript);
    } else if (is("SetViewedCore")) {
        CHUDCmd::Get().SetViewedCore(pCore, false, true, true, false);
    } else if (is("InstDespawnCore")) {
        CSpawnManager::Get().DespawnCore(pCore);
    } else if (is("Run to Despawn")) {
        if (pMember)
            pMember->BeginDespawn();
    } else if (is("Spawn")) {
        if (pCore->_coreState == CCore::CSTATE_INACTIVE)
            CSpawnManager::Get().SpawnCore(pCore);
    } else if (is("Immobilize")) {
        if (pSoldier)
            pSoldier->SetDamageState(DMG_IMMOBILE, nullptr, true, DAMAGE_ST_UNKNOWN);
    } else if (is("Heal")) {
        if (pSoldier)
            pSoldier->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
        else if (pVehicle)  // ours
            pVehicle->_lCurrentHealth = pVehicle->_lMaxHealth;
    } else if (is("Kill")) {
        // The original does not ask what it is and ends here with a vehicle
        if (pSoldier)
            pSoldier->SetDamageState(DMG_DEAD, nullptr, true, DAMAGE_ST_UNKNOWN);
        else if (pVehicle)
            pVehicle->Kill();
    } else if (is("Teleport to Cursor")) {
        if (CHumanScript *pHuman = pCore->_pActor && pCore->_pScript ? pCore->GetHumanScript() : nullptr)
            pHuman->SetPosition(MovementCursor()._PresentLocationData._LogicalPos, 0.0f, IDLE_STD);
    }
}

static const struct {
    const char *name, *original;
} ON_CORES[] = {
    {"kill", "Kill"}, {"immobilize", "Immobilize"}, {"heal", "Heal"}, {"spawn", "Spawn"},
    {"run-to-despawn", "Run to Despawn"}, {"despawn", "InstDespawnCore"}, {"view", "SetViewedCore"},
    {"kill-script-actions", "KillScriptActions"}, {"kill-ai-actions", "KillAIActions"},
    {"restart-order", "Restart Order"},
};

// ---- looking ----

std::string DescribeTrigger(CExpression *pTrigger) {
    if (!pTrigger)
        return "?";
    const std::string state = pTrigger->IsFlaged() ? "+" : "-";
    if (const auto *pAnd = dynamic_cast<CExpAnd *>(pTrigger))
        return state + "(" + DescribeTrigger(pAnd->_pLeft) + " and " + DescribeTrigger(pAnd->_pRight) + ")";
    if (const auto *pOr = dynamic_cast<CExpOr *>(pTrigger))
        return state + "(" + DescribeTrigger(pOr->_pLeft) + " or " + DescribeTrigger(pOr->_pRight) + ")";
    if (const auto *pNot = dynamic_cast<CExpNot *>(pTrigger))
        return state + "not " + DescribeTrigger(pNot->_pArg);
    if (const auto *pManual = dynamic_cast<CManualTrigger *>(pTrigger))
        return state + debug_names::Text(pManual->_crcName);
    for (auto *pNode = CScriptManager::Get()._ScriptTriggerList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_pTrigger == pTrigger)
            return state + debug_names::Text(pNode->info->_cName);
    return state + pTrigger->GetDebugName();
}

static std::string Actions(CAIActor *pActor) {
    std::string text;
    for (int queue = 0; queue < 6; queue++) {
        for (auto *pNode = pActor->_ActionQueues[queue].GetFirst(); pNode; pNode = pNode->next)
            if (CAIAction *pAction = pNode->info.GetPtr()) {
                std::string name = pAction->GetDebugName();
                if (name.starts_with("CAI"))
                    name.erase(0, 3);
                text += (text.empty() ? "" : ", ") + name;
            }
    }
    return text.empty() ? "none" : text;
}

static const char *WeaponName(const CWeapon *pWeapon) {
    return pWeapon && pWeapon->_pParams ? debug_names::Text(pWeapon->_pParams->name) : "none";
}

Rows CoreData(CCore *pCore) {
    Rows rows;
    if (!pCore)
        return rows;
    const auto add = [&rows](const char *pName, std::string text) { rows.emplace_back(pName, std::move(text)); };
    add("name", debug_names::Text(pCore));
    if (const char *pShown = pCore->GetDisplayName(); pShown && *pShown)
        add("shown as", pShown);
    add("kind", Form("%s, %s", NameOf(TYPES, pCore->_eType), NameOf(STATES, pCore->_coreState)));
    add("faction", debug_names::Text(pCore->_cFaction));
    add("group", pCore->_pCurrentGroup ? debug_names::Text(pCore->_pCurrentGroup->GetGroupName()) : "-");
    if (pCore->_cEncounterName != CRC(0))
        add("encounter", debug_names::Text(pCore->_cEncounterName));
    add("order", Form("%s%s%s", NameOf(ORDERS, pCore->_currentOrder._eOrderType),
            pCore->_currentOrder._cOrderName == CRC(0) ? "" : ", ",
            pCore->_currentOrder._cOrderName == CRC(0) ? "" : debug_names::Text(pCore->_currentOrder._cOrderName)));
    add("position", Place(PlaceOf(pCore)));
    if (pCore->_iNumberOfDeaths)
        add("deaths", std::to_string(pCore->_iNumberOfDeaths));
    if (pCore->_pScript)
        add("script", pCore->_pScript->GetDebugName());
    CAIActor *pActor = pCore->_pActor;
    if (!pActor)
        return rows;
    add("side", std::to_string(pActor->_Side));
    add("actions", Actions(pActor));
    int threats = 0, known = 0;
    for (auto *pNode = pActor->_ThreatTracker._Threats.GetFirst(); pNode; pNode = pNode->next) {
        threats++;
        known += pNode->info.IsKnown();
    }
    add("threats", Form("%d, %d known", threats, known));
    if (CAISoldier *pMan = pCore->GetAISoldier()) {
        add("health", NameOf(DAMAGES, pMan->GetDamageState()));
        add("role", NameOf(ROLES, pMan->_Role));
        CAITeam *pTeam = pMan->_TeamHandle.GetAITeam();
        add("team", pTeam ? debug_names::Text(pTeam->_Label) : "-");
        if (const CWeapon *pWeapon = pMan->GetWeapon()) {
            const AMMO_TYPE type = CInventory::FindWeaponAmmo(pWeapon->_Type, false);
            const CInventory *pInventory = pWeapon->_pInventory;
            add("weapon", Form("%s, %d in the magazine%s", WeaponName(pWeapon), pWeapon->_Ammo[AMMO_BULLETS],
                    pInventory && type != AMMO_NONE ? Form(", %d more", pInventory->GetCount(type)).c_str() : ""));
        }
        add("panic", Form("%.2f, stress %.2f", pMan->_PanicLevel, pMan->_VOStress));
        std::string flags;
        const auto flag = [&flags](bool bSet, const char *pName) {
            if (bSet)
                flags += (flags.empty() ? "" : ", ") + std::string(pName);
        };
        flag(pMan->_bMoving, "moving");
        flag(pMan->_bTakingFire, "under fire");
        flag(pMan->_bVirtualCover, "in cover");
        flag(pMan->_bPlayable, "playable");
        flag(pMan->_bTempInvincible, "invincible");
        flag(pMan->_bStunned, "stunned");
        flag(pMan->_bCantEngage, "can't engage");
        flag(pMan->_bInFireSector, "in a fire sector");
        flag(pMan->_bActingInCinematic, "in a film");
        add("flags", flags.empty() ? "none" : flags);
    }
    if (CVehicle *pVehicle = VehicleOf(pCore)) {
        add("health", Form("%d of %d%s%s", pVehicle->_lCurrentHealth, pVehicle->_lMaxHealth,
                pVehicle->_bInvincible ? ", invincible" : "", pVehicle->IsDead() ? ", destroyed" : ""));
        CCore *pGunner = pVehicle->GetGunner();
        add("gunner", pGunner ? debug_names::Text(pGunner) : "none");
        add("passengers", Form("%d of %d", pVehicle->GetPassengerCount(), pVehicle->GetMaxPassengers()));
        add("controllable", pVehicle->IsControllable() ? "yes" : "no");
    }
    return rows;
}

static std::string CoreLine(CCore *pCore) {
    CAISoldier *pMan = pCore->GetAISoldier();
    CVehicle *pVehicle = VehicleOf(pCore);
    std::string health = "-";
    if (pMan)
        health = NameOf(DAMAGES, pMan->GetDamageState());
    else if (pVehicle)
        health = pVehicle->IsDead() ? "destroyed" : Form("%d/%d", pVehicle->_lCurrentHealth, pVehicle->_lMaxHealth);
    return Form("%-28s %-8s %-8s %-16s %-20s %-12s %s", debug_names::Text(pCore), NameOf(TYPES, pCore->_eType),
            NameOf(STATES, pCore->_coreState), debug_names::Text(pCore->_cFaction),
            pCore->_pCurrentGroup ? debug_names::Text(pCore->_pCurrentGroup->GetGroupName()) : "-", health.c_str(),
            Place(PlaceOf(pCore)).c_str());
}

static std::string Threats(CCore *pCore) {
    std::string text;
    CAIActor *pActor = pCore->_pActor;
    for (auto *pNode = pActor ? pActor->_ThreatTracker._Threats.GetFirst() : nullptr; pNode; pNode = pNode->next) {
        CAIThreat &threat = pNode->info;
        if (!threat.GetCore() || !threat.GetActor())
            continue;
        const ZeroVector3 pos = threat.GetActor()->GetFeetPos();
        ZeroVector3 away = pos;
        away -= pActor->GetFeetPos();
        text += Form("%-28s of %-28s at %s, %.1f m, %s%s%s%s%s\n", debug_names::Text(threat.GetCore()),
                debug_names::Text(pCore), Place(pos).c_str(), std::hypot(away.x, away.z), threat.IsKnown() ? "known" : "not known",
                threat.IsGone() ? ", gone" : "", threat.IsCuriosity() ? ", only curious" : "",
                threat.GetCore()->_eType == CCore::CT_VEHICLE ? ", vehicle" : "",
                threat._bVisibleFromPosCache ? ", visible" : "");
    }
    return text;
}

static std::string Objectives() {
    std::string text;
    for (auto *pNode = CObjectiveManager::Get().GetObjectiveList().GetFirst(); pNode; pNode = pNode->next) {
        CObjectiveManager::CObjective *p = pNode->info;
        text += Form("%-32s %-8s %-9s at %s, group %s\n", debug_names::Text(p->GetObjectiveID()),
                p->IsObjectiveActive() ? "active" : "inactive", p->IsObjectiveSecondary() ? "secondary" : "primary",
                Place(p->GetObjectivePos()).c_str(), debug_names::Text(p->GetObjectiveGroup()));
    }
    return text;
}

static std::string Triggers(const std::string &part) {
    std::string text;
    for (auto *pNode = CScriptManager::Get()._ScriptTriggerList.GetFirst(); pNode; pNode = pNode->next) {
        CTriggerParser *pParser = pNode->info;
        const std::string name = debug_names::Text(pParser->_cName);
        if (!part.empty() && !str::Find(name.c_str(), part.c_str()))
            continue;
        CExpression *pTrigger = pParser->_pTrigger;
        text += Form("%-36s %s", name.c_str(), !pTrigger ? "not used yet" : pTrigger->IsFlaged() ? "set" : "not set");
        if (pTrigger && pTrigger->GetActiveRef() > 0)
            text += Form(", %d wait for it", pTrigger->GetActiveRef());
        if (const auto *pBox = dynamic_cast<CBoxTriggerParser *>(pParser))
            text += Form(", area at %s for %s", Place(ZeroVector3(pBox->_Matrix.posit___)).c_str(),
                    debug_names::Text(pBox->_cTargetName));
        text += "\n";
    }
    return text;
}

static std::string List(const std::string &what, const std::string &part) {
    std::string text;
    const auto line = [&text](const std::string &s) { text += s + "\n"; };
    const auto wanted = [&part](const char *pName) { return part.empty() || str::Find(pName, part.c_str()); };
    CFactionManager &factions = CFactionManager::Get();
    if (what == "factions") {
        for (auto *pNode = factions._factionList.GetFirst(); pNode; pNode = pNode->next)
            line(debug_names::Text(pNode->info->_crcFactionName));
    } else if (what == "slots") {
        for (auto *pNode = factions._slotList.GetFirst(); pNode; pNode = pNode->next)
            line(debug_names::Text(pNode->info->_crcSlotName));
    } else if (what == "groups") {
        for (auto *pNode = CGroupManager::Get()._groupDefList.GetFirst(); pNode; pNode = pNode->next)
            line(Form("%-28s %d", debug_names::Text(pNode->info->_crcGroupName), pNode->info->_coreList.GetCount()));
    } else if (what == "players") {
        for (auto *pNode = CPlayerManager::Get()._PlayerList.GetFirst(); pNode; pNode = pNode->next) {
            char name[32];
            str::Copy(name, pNode->info->_playerName, sizeof name);
            line(name);
        }
    } else if (what == "cores" || what == "vehicles") {
        for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next)
            if ((what == "cores" || pNode->info->_eType == CCore::CT_VEHICLE) &&
                    (wanted(debug_names::Text(pNode->info)) || wanted(debug_names::Text(pNode->info->_cFaction))))
                line(CoreLine(pNode->info));
    } else if (what == "threats") {
        for (CCore *pCore : Find(part.empty() ? "team" : part))
            text += Threats(pCore);
    } else if (what == "objectives") {
        text = Objectives();
    } else if (what == "triggers") {
        text = Triggers(part);
    } else if (what == "switches") {
        for (const Switch &s : Switches())
            line(Form("%-24s %-4s %s", s.name, *s.value ? "on" : "off", s.what));
    } else if (what == "overlays") {
        for (const debug_overlays::Overlay &o : debug_overlays::All())
            line(Form("%-24s %-4s %s", o.name, *o.value ? "on" : "off", o.what));
    } else if (what == "unported") {
        for (const char *pName : GetUnportedCalls())
            line(pName);
    } else {
        return "list factions|slots|groups|players|cores|vehicles|threats|objectives|triggers|switches|overlays|unported [PART OF THE NAME]";
    }
    return text.empty() ? "none" : text;
}

// ---- ours ----

static void RefillInventory(CInventory *pInventory) {
    for (int i = 0; pInventory && i < AMMO_COUNT; i++)
        pInventory->_Count[i] = std::max(pInventory->_Count[i], pInventory->_MaxCount[i]);
}

static void Refill(CCore *pCore) {
    if (CAISoldier *pMan = pCore->GetAISoldier()) {
        if (CAITeam *pTeam = pMan->_TeamHandle.GetAITeam())
            RefillInventory(pTeam->GetInventory());
        if (CWeapon *pWeapon = pMan->GetWeapon()) {
            RefillInventory(pWeapon->_pInventory);
            pWeapon->RefillClip();
        }
    }
    if (CVehicle *pVehicle = VehicleOf(pCore))
        RefillInventory(pVehicle->_pInventory);
}

// As CAITeamCASEVACAction::Heal, also for the dead: he stands up and goes back to the team of his group
static void Revive(CCore *pCore) {
    CAISoldier *pMan = pCore->GetAISoldier();
    if (!pMan || !pMan->IsOut())
        return;
    pMan->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
    if (pMan->IsOut())
        return;
    CSoldier *pBody = static_cast<CSoldier *>(pMan->_pSoldier);
    if (!pBody->_pPrimaryWeapon) {
        // The dead drop their gun: he gets the one he came with
        pBody->SetupWeapon(static_cast<CSoldierCore *>(pCore)->_cPriWeapon, pCore);
        if (pBody->_pPrimaryWeapon) {
            pBody->_pPrimaryWeapon->_pInventory = pBody->GetInventory();
            pBody->_pPrimaryWeapon->RefillClip();
        }
    }
    pBody->QueueCustomAnim(CRC("sld1_aided_toStd"), nullptr, IDLE_NONE, IDLE_STD, false, true, nullptr);
    pMan->SetStopPosture(IDLE_STD, true, true);
    if (const CGroup *pGroup = pMan->GetTeam() ? nullptr : pCore->_pCurrentGroup)
        if (CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(pGroup->_crcGroupName, false))
            CAIManager::Get().AddSoldier(pMan, pTeam->GetRoot()->_Label, false, false, true, false);
}

// Several men stand beside each other, where the map has a place for them
static std::string Teleport(const std::vector<CCore *> &cores, const ZeroVector3 &target) {
    int moved = 0;
    for (CCore *pCore : cores) {
        CHumanScript *pHuman = pCore->_pActor && pCore->_pScript ? pCore->GetHumanScript() : nullptr;
        if (!pHuman)
            continue;
        ZeroVector3 place = target;
        if (moved) {
            const float angle = static_cast<float>(moved - 1) * 1.0472f;
            const ZeroVector3 beside(target.x + std::cos(angle) * 0.9f, target.y, target.z + std::sin(angle) * 0.9f);
            const CAICell *pCell = CAICellmap::Get().GetCell(beside, nullptr, 1.0f);
            if (pCell && pCell == CAICellmap::Get().GetCell(target, nullptr, 1.0f))
                place = beside;
        }
        pHuman->KillAIActions();
        pHuman->SetPosition(place, 0.0f, IDLE_STD);
        moved++;
    }
    return Form("%d to %s", moved, Place(target).c_str());
}

// The team in view fetches a man, drags him or brings the one it carries to the nearest casualty place, as by the pad
static std::string OrderTeam(const std::string &order, CCore *pBody) {
    CAITeam *pTeam = g_HUD->GetTeam() ? g_HUD->GetTeam()->GetRoot() : nullptr;
    CAISoldier *pLeader = pTeam ? pTeam->GetLeader() : nullptr;
    if (!pLeader)
        return "no team in view";
    CAIManager::ActionData data;
    data.Mode = order == "drag" ? CAIManager::MODE_SPECIAL : CAIManager::MODE_MOVEMENT;
    data.kBuddyTeam = -1;
    data.pIndividual = pTeam->_pLeaderAI;
    data.bCASEVAC = order == "treat";
    data.bAllowSnapping = !data.bCASEVAC;
    if (data.bCASEVAC) {
        CCASEVAC *pBest = nullptr;
        const auto away = [&](CCASEVAC *p) { return (p->GetPosition() - pLeader->GetFeetPos()).GetLengthSq(); };
        for (auto it = CCASEVACManager::Get().GetFirst(); it; ++it)
            if ((*it)->IsEnabled() && (*it)->TakesCasualties() && (!pBest || away(*it) < away(pBest)))
                pBest = *it;
        if (!pBest)
            return "no casualty place";
        data.Target = pBest->GetPosition();
    } else {
        if (!pBody || !pBody->GetAISoldier())
            return order + " WHO";
        data.Target = pBody->GetAISoldier()->GetFeetPos();
        data.pSoldierCore = pBody;
    }
    const bool bDone = CAIManager::Get().SetupAction(pTeam->FindHandle(), &data);
    return Form("%s at %s: %s", order.c_str(), Place(data.Target).c_str(), bDone ? "ordered" : "refused");
}

static const struct {
    const char *name;
    CExplosion::TYPE type;
} EXPLOSIONS[] = {{"grenade", CExplosion::TYPE_M67GRENADE}, {"launcher", CExplosion::TYPE_M203GRENADE},
        {"tank", CExplosion::TYPE_T72SHELL}, {"bradley", CExplosion::TYPE_BRADLEYSHELL}, {"mortar", CExplosion::TYPE_MORTAR},
        {"rocket", CExplosion::TYPE_RPGGRENADE}, {"airstrike", CExplosion::TYPE_AIRSTRIKE}};

static std::string Explode(const std::string &kind, const ZeroVector3 &at) {
    for (const auto &e : EXPLOSIONS)
        if (kind == e.name)
            return CExplosion::CreateExplosion(at, e.type, CExplosion::FLAG_ALL, nullptr, ZeroVector3(0.0f, -1.0f, 0.0f), CRC(), CRC())
                           ? kind + " at " + Place(at) : "none";
    return "explosion grenade|launcher|tank|bradley|mortar|rocket|airstrike X Y Z";
}

static std::string Help() {
    std::string text =
        "WHO: viewed, team (the one in view), alpha, bravo, charlie, delta, all, or the name or #CRC of a man, a group or a faction\n"
        "list WHAT [PART OF THE NAME]   WHAT: factions slots groups players cores vehicles threats objectives triggers switches overlays unported\n"
        "core WHO                       everything about a man or a vehicle\n"
        "trigger NAME                   a trigger with the state of its parts\n"
        "draw NAME [on|off]             an overlay, see list overlays\n"
        "time                           frame and time of the mission\n"
        "picture SAMPLES ANISOTROPY SCALE [WIDTH HEIGHT]   as the page Display sets them; the size only without a window\n"
        "These change the game (single player only; the mission's medals, scores and replays are not kept):\n"
        "teleport WHO [X Y Z]           to the place, or to the movement cursor\n"
        "refill WHO                     ammunition\n"
        "revive WHO                     a man who is down stands up and is in his team again\n"
        "invincible WHO [on|off]        as the scripts do it\n"
        "pick-up WHO, drag WHO, treat   the team in view fetches a man who is down, brings the one it carries to the casualty place\n"
        "explosion KIND X Y Z           grenade, launcher, tank, bradley, mortar, rocket or airstrike\n"
        "seed N                         all random numbers go on from this one\n"
        "set-trigger NAME [on|off]\n"
        "switch NAME [on|off]\n"
        "restart                        the mission from its start\n"
        "hint TEXT [PICTURE]            shows a text as the lessons do, PR_script.tutorial.move_press_a; none: takes it away\n";
    for (const auto &command : ON_CORES)
        text += Form("%s WHO\n", command.name);
    text += "The original's own, and every overlay and switch as a word: Game.Restart, decal.removeall, cinematic.enablekillcam,\n"
            "cinematic.animations [true|false], vehicle.physdisplay true, switch.NoUSDamage true ...; tab completes them\n";
    return text;
}

std::string Run(const std::string &line) {
    std::istringstream words(line);
    std::string command, a, b;
    words >> command;
    if (command.empty() || command[0] == '#')
        return "";
    debug_names::LearnLevel(CSettings::Get().GetPakFilePath().GetString());
    if (command == "help")
        return Help();
    words >> a;
    if (command == "list") {
        words >> b;
        return List(a, b);
    }
    if (command == "core") {
        std::string text;
        for (CCore *pCore : Find(a)) {
            for (const auto &[name, value] : CoreData(pCore))
                text += Form("%-12s ", name.c_str()) + value + "\n";
            text += "\n";
        }
        return text.empty() ? "nobody is called " + a : text;
    }
    if (command == "time")
        return Form("frame %u, %.2f s", frame::Count(), static_cast<double>(ZeroTime::GetSimTime().GetTimeMs()) / 1000.0);
    if (command == "draw") {
        words >> b;
        for (debug_overlays::Overlay &o : debug_overlays::All())
            if (!str::CompareNoCase(o.name, a.c_str())) {
                *o.value = b.empty() ? !*o.value : b == "on" || b == "1";
                return Form("%s is %s: %s", o.name, *o.value ? "on" : "off", o.what);
            }
        return "no overlay is called " + a;
    }
    if (command == "hint") {  // only drawn
        static CActivatePopup hint;
        std::string picture;
        words >> picture;
        hint._cText = CRC(a.c_str());
        hint._cImage = CRC(picture.empty() ? "none" : picture.c_str());
        CActivatePopup::pCurrent = a.empty() || a == "none" ? nullptr : &hint;
        return CActivatePopup::pCurrent ? "shown" : "none";
    }
    CTriggerParser *pParser = nullptr;
    if (command == "trigger" || command == "set-trigger") {
        pParser = CScriptManager::Get().GetScriptTrigger(debug_names::Value(a.c_str()));
        if (!pParser)
            return "no trigger is called " + a;
        if (command == "trigger")
            return a + ": " + (pParser->_pTrigger ? DescribeTrigger(pParser->_pTrigger) : "not used yet");
    }

    const auto *pOnCores = std::find_if(std::begin(ON_CORES), std::end(ON_CORES), [&](const auto &c) { return command == c.name; });
    const bool bOnCores = pOnCores != std::end(ON_CORES);
    const bool bOrder = command == "pick-up" || command == "drag" || command == "treat";
    if (!bOnCores && !pParser && !bOrder && command != "explosion" && command != "seed" && command != "invincible" && command != "teleport" && command != "refill" && command != "revive" && command != "switch" && command != "restart")
        return debug_console::Knows(command) ? debug_console::Run(line) : "unknown command " + command + ", see help";
    if (!MayChange())
        return "not online and not in a replay";
    words >> b;
    if (command == "switch") {
        for (Switch &s : Switches())
            if (!str::CompareNoCase(s.name, a.c_str())) {
                SetSwitch(s, b.empty() ? !*s.value : b == "on" || b == "1");
                return Form("%s is %s: %s", s.name, *s.value ? "on" : "off", s.what);
            }
        return "no switch is called " + a;
    }
    if (command == "restart") {
        MarkUsed();
        CApplicationManager::Get()._bContextShouldRestart = true;
        return "the mission starts again";
    }
    if (command == "seed" || command == "explosion") {
        MarkUsed();
        if (command == "seed") {
            CRandomManager::Get().SetSeeds(static_cast<unsigned>(std::strtoul(a.c_str(), nullptr, 10)));
            return "random numbers from " + a;
        }
        ZeroVector3 at(std::strtof(b.c_str(), nullptr), 0.0f, 0.0f);
        words >> at.y >> at.z;
        return words ? Explode(a, at) : Explode("", at);
    }
    if (command == "treat") {
        MarkUsed();
        return OrderTeam(command, nullptr);
    }
    if (pParser) {
        if (!pParser->_pTrigger)
            return a + ": not used yet";
        MarkUsed();
        pParser->_pTrigger->Set(b != "off" && b != "0");
        return a + ": " + DescribeTrigger(pParser->_pTrigger);
    }
    const std::vector<CCore *> cores = Find(a);
    if (cores.empty())
        return "nobody is called " + a;
    MarkUsed();
    if (bOrder)
        return OrderTeam(command, cores.front());
    if (command == "invincible") {
        const bool bOn = b != "off" && b != "0";
        for (CCore *pCore : cores)
            if (CHuman *pHuman = pCore->GetHuman())
                pHuman->SetInvincibility(bOn);
        return Form("%s is %s: %d", command.c_str(), bOn ? "on" : "off", static_cast<int>(cores.size()));
    }
    if (command == "teleport") {
        ZeroVector3 target = MovementCursor()._PresentLocationData._LogicalPos;
        if (!b.empty()) {
            target.x = std::strtof(b.c_str(), nullptr);
            words >> target.y >> target.z;
            if (!words)
                return "teleport WHO [X Y Z]";
        }
        return Teleport(cores, target);
    }
    for (CCore *pCore : cores)
        bOnCores ? ExecuteOnCore(pCore, pOnCores->original) : command == "revive" ? Revive(pCore) : Refill(pCore);
    return Form("%s: %d", command.c_str(), static_cast<int>(cores.size()));
}

// ---- a file of commands ----

struct Timed {
    uint32_t first, last, every;
    std::string line;
    bool started;
};
static std::vector<Timed> g_File;

bool ReadFile(const std::filesystem::path &path) {
    std::ifstream file(path);
    if (!file)
        return false;
    g_File.clear();
    int number = 0;
    for (std::string line; std::getline(file, line);) {
        number++;
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        const size_t start = line.find_first_not_of(" \t");
        if (start == std::string::npos || line[start] == '#')
            continue;
        Timed timed{0, 0, 1, "", false};
        char *p = nullptr;
        const char *text = line.c_str() + start;
        timed.first = timed.last = static_cast<uint32_t>(std::strtoul(text, &p, 10));
        if (p != text && *p == '-')
            timed.last = static_cast<uint32_t>(std::strtoul(p + 1, &p, 10));
        if (p != text && *p == '/')
            timed.every = std::max(1u, static_cast<uint32_t>(std::strtoul(p + 1, &p, 10)));
        if (p == text || (*p != ' ' && *p != '\t')) {
            std::fprintf(stderr, "debug commands, line %d: FRAME[-LAST[/EVERY]] COMMAND\n", number);
            return false;
        }
        timed.line = p + std::string(p).find_first_not_of(" \t");
        g_File.push_back(std::move(timed));
    }
    return true;
}

void RunFile(std::string (*run)(const std::string &line)) {
    if (g_File.empty())
        return;
    const uint32_t now = frame::Count();
    for (Timed &timed : g_File) {
        // The first step of a run can be later than frame 1: nothing is left out for that
        const bool bLate = !timed.started && now > timed.first;
        if (now < timed.first || (!bLate && (now > timed.last || (now - timed.first) % timed.every)))
            continue;
        timed.started = true;
        const std::string said = run(timed.line);
        std::printf("%u> %s\n%s%s", now, timed.line.c_str(), said.c_str(), said.empty() || said.back() == '\n' ? "" : "\n");
    }
    std::fflush(stdout);
}

}  // namespace debug_commands
}  // namespace fswth
