// What the fights of a mission cost, step by step: who is hit where and by whom, how long the men stand in the open and in
// cover under fire, what their shields lose, who bleeds, is carried, treated and comes back, how much ammunition is left.
// It only looks. tools/th/fights.py counts the same in the running original.
#pragma once
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <string>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/pilot.h"

namespace fswth::pilot {

inline std::function<void(CAISoldier *)> g_OnDown;  // one of ours

struct Losses {
    enum Place { COVERED, PARTLY, OPEN, PLACES };
    static constexpr const char *PLACE[] = {"in cover", "partly covered", "in the open"};
    static constexpr const char *CAUSE[] = {"a bullet", "an aimed shot", "a grenade", "a rocket", "a tank's shell", "a tank", "an air strike", "?"};
    static constexpr const char *WOUND[] = {"none", "moderate", "serious", "severe", "unconscious"};

    struct Man {
        int damage = DMG_NONE, wound = 0;
        double shield = 1.0;
        uint32_t since = 0;       // on the ground
        uint32_t carrier = 0;
        int rounds = -1, reserve = -1;
        uint32_t weapon = 0;
        bool ours = false, playable = false, seen = false;
        ZeroVector3 pos;
    };
    std::map<uint32_t, Man> men;
    // for our own playable men, in seconds and numbers, by where they stood
    double underFire[PLACES] = {}, time[PLACES] = {}, lost[PLACES] = {};
    int downs[PLACES] = {};
    int down = 0, dead = 0, killedOutright = 0, picked = 0, back = 0, enemiesDown = 0, unconscious = 0, alliesDown = 0;
    int ourRounds = 0, theirRounds = 0, empty = 0, refills = 0;
    int suppressed = 0;
    int grenades = 0, fresh = 0;  // thrown and launched, by everybody; men who came in later
    std::map<const CInventory *, int> stocks;
    uint32_t last = 0;
    int spent = 0, longest = 0;

    static Place PlaceOf(const CAISoldier *pMan) {
        const TCoverage coverage = pMan->_RulesHelper._LastKnownCoverage;
        return coverage == COVERAGE_NONE ? OPEN : coverage == COVERAGE_PARTIAL || coverage == COVERAGE_PRONE ? PARTLY : COVERED;
    }

    void Update() {
        const uint32_t now = Now();
        if (now < last) {  // a save was loaded
            men.clear();
            last = now;
        }
        const double dt = (now - last) / 1000.0;
        last = now;
        CAISoldier *pViewed = Viewed();
        static int s_Side = -1;
        if (pViewed)
            s_Side = pViewed->_Side;
        if (s_Side < 0)
            return;
        const int hostile = CRulesManager::Get().GetThreatMask(s_Side);
        for (auto &[name, man] : men)
            man.seen = false;
        CountGrenades();
        for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext()) {
            CAISoldier *pMan = node->info->GetAISoldier();
            CSoldier *pBody = pMan && pMan->_pSoldier ? pMan->_pSoldier->GetSoldier() : nullptr;
            if (!pBody)
                continue;
            const uint32_t name = node->info->_cCoreName.crc;
            const bool bNew = !men.count(name);
            Man &man = men[name];
            fresh += bNew && now > 5000;
            const bool bHostile = hostile >> pMan->_Side & 1;
            man.seen = true;
            man.ours = pMan->_Side == s_Side;
            man.playable = man.ours && pMan->_bPlayable;
            man.pos = pMan->GetFeetPos();
            const CAIRulesHelper &rules = pMan->_RulesHelper;
            const Place place = PlaceOf(pMan);
            CWeapon *pWeapon = pMan->GetWeapon();
            const uint32_t weapon = pWeapon ? static_cast<uint32_t>(pWeapon->GetType()) + 1 : 0;
            const int rounds = pWeapon ? pWeapon->_Ammo[0] : -1;
            if (!bNew && weapon == man.weapon && rounds >= 0 && rounds < man.rounds)
                (bHostile ? theirRounds : man.ours ? ourRounds : spent) += man.rounds - rounds;
            man.weapon = weapon;
            man.rounds = rounds;
            const int damage = pBody->_DmgState;
            const bool bOut = damage >= DMG_IMMOBILE;
            if (man.playable && !bOut && !bNew) {
                time[place] += dt;
                if (pMan->_RulesHelper.IsUnderFire())
                    underFire[place] += dt;
                if (rules._Shield < man.shield)
                    lost[place] += man.shield - rules._Shield;
                const CInventory *pInventory = pBody->GetInventory();
                const AMMO_TYPE kind = pWeapon ? pWeapon->_pParams->bulletType : AMMO_NONE;
                const int reserve = pInventory && kind != AMMO_NONE ? pInventory->GetCount(kind) : -1;
                if (reserve == 0 && man.reserve > 0)
                    empty++, Tell("%s has no more magazines", Describe(name).c_str());
                if (man.reserve >= 0 && reserve > man.reserve)
                    refills++, Tell("%s has %d rounds again, %d before", Describe(name).c_str(), reserve, man.reserve);
                man.reserve = reserve;
            }
            man.shield = rules._Shield;
            if (damage != man.damage && !bNew)
                Changed(name, man, pMan, pBody, damage, place, bHostile, now);
            man.damage = damage;
            if (man.playable && bOut && pBody->_eWound != man.wound) {
                Tell("%s: wound %s after %.1f s on the ground, the next in %.1f s", Describe(name).c_str(), WOUND[std::clamp<int>(pBody->_eWound, 0, 4)],
                        (now - man.since) / 1000.0, pBody->_DeathTimer);
                unconscious += pBody->_eWound == CSoldier::WOUND_UNCONSCIOUS;
            }
            man.wound = pBody->_eWound;
            if (man.ours && pBody->_pCarriedBody) {
                Man &carried = men[pBody->_pCarriedBody->_cCoreName.crc];
                if (!carried.carrier)
                    picked++, Tell("%s is carried by %s, %.1f s after he fell", Describe(pBody->_pCarriedBody->_cCoreName.crc).c_str(),
                            Describe(name).c_str(), (now - carried.since) / 1000.0);
                carried.carrier = name;
            }
        }
        for (auto it = men.begin(); it != men.end();)
            it = it->second.seen ? std::next(it) : men.erase(it);
        for (auto &[name, man] : men)
            if (man.carrier) {
                const auto carrier = men.find(man.carrier);
                CCore *pCarrier = carrier == men.end() ? nullptr : CSpawnManager::Get().GetCore(CRC(static_cast<int>(man.carrier)));
                CSoldier *pBody = pCarrier ? pCarrier->GetSoldier() : nullptr;
                if (!pBody || !pBody->_pCarriedBody || static_cast<uint32_t>(pBody->_pCarriedBody->_cCoreName.crc) != name) {
                    man.carrier = 0;
                    Tell("%s is put down at %.1f %.1f", Describe(name).c_str(), man.pos.x, man.pos.z);
                }
            }
    }

    // What the teams have of them; a team that divides or comes together is another set of stocks
    void CountGrenades() {
        std::map<const CInventory *, int> stock;
        for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext())
            if (CAISoldier *pMan = node->info->GetAISoldier(); pMan && pMan->GetTeam())
                if (const CInventory *pInventory = pMan->GetTeam()->_pInventory)
                    stock[pInventory] = pInventory->_Count[AMMO_FRAGGRENADE] + pInventory->_Count[AMMO_SMOKEGRENADE] + pInventory->_Count[AMMO_M203] +
                            pInventory->_Count[AMMO_RPG7];
        const bool bSame = stock.size() == stocks.size() &&
                std::equal(stock.begin(), stock.end(), stocks.begin(), [](const auto &a, const auto &b) { return a.first == b.first; });
        for (const auto &[pInventory, count] : stock)
            if (bSame && count < stocks[pInventory])
                grenades += stocks[pInventory] - count;
        stocks = std::move(stock);
    }

    static std::string Describe(uint32_t name) {
        char text[40];
        std::snprintf(text, sizeof text, "%08x", name);
        std::string result = text;
        if (CCore *pCore = CSpawnManager::Get().GetCore(CRC(static_cast<int>(name))); pCore && pCore->GetAISoldier() && pCore->GetAISoldier()->_pSoldier)
            result += std::string(" (") + static_cast<const char *>(pCore->GetAISoldier()->_pSoldier->_DisplayName) + ")";
        return result;
    }

    void Changed(uint32_t name, Man &man, CAISoldier *pMan, CSoldier *pBody, int damage, Place place, bool bHostile, uint32_t now) {
        static constexpr const char *STATE[] = {"well", "scratched", "down", "bandaged", "dead"};
        CCore *pShooter = pMan->_pShooterQueue;
        CAIActor *pBy = pShooter ? pShooter->_pActor : nullptr;
        if (bHostile) {
            enemiesDown += damage >= DMG_IMMOBILE && man.damage < DMG_IMMOBILE;
            return;
        }
        char by[160] = "";
        if (pShooter && damage >= DMG_IMMOBILE)
            std::snprintf(by, sizeof by, " by %08x%s with %s from %.1f m", pShooter->_cCoreName.crc, pBy && pBy->GetVehiclePtr() ? " (vehicle)" : "",
                    CAUSE[std::clamp<int>(pMan->_CauseOfDeath, 0, 7)], pBy ? Flat(pBy->GetWorldPos(), man.pos) : -1.0f);
        Tell("%s%s is %s at %.1f %.1f %.1f, %s%s%s", man.playable ? "" : man.ours ? "friend " : "bystander ", Describe(name).c_str(), STATE[damage],
                man.pos.x, man.pos.y, man.pos.z, PLACE[place], pMan->_bMoving ? ", moving" : "", by);
        if (!man.playable) {
            alliesDown += man.ours && damage >= DMG_IMMOBILE && man.damage < DMG_IMMOBILE;
            if (damage >= DMG_IMMOBILE && man.damage < DMG_IMMOBILE)
                man.since = now;
            return;
        }
        if (damage >= DMG_IMMOBILE && man.damage < DMG_IMMOBILE) {
            man.since = now;
            if (g_OnDown)
                g_OnDown(pMan);
            downs[place]++;
            down++;
            killedOutright += damage == DMG_DEAD;
        }
        if (damage == DMG_DEAD)
            dead++;
        if (damage == DMG_NONE) {
            back++;
            Tell("  %.1f s after he fell", (now - man.since) / 1000.0);
        }
    }

    void Sum() const {
        for (int i = 0; i < PLACES; i++)
            Tell("SUM %s: %.0f man-seconds, %.0f under fire, shields lost %.1f, %d down", PLACE[i], time[i], underFire[i], lost[i], downs[i]);
        Tell("SUM %d down (%d dead at once, %d dead in all, %d unconscious), %d picked up, %d back, %d friends down, %d enemies down", down,
                killedOutright, dead, unconscious, picked, back, alliesDown, enemiesDown);
        Tell("SUM rounds: ours %d, theirs %d, others %d; %d times without magazines, %d refills; %d grenades and rockets, %d men came in", ourRounds,
                theirRounds, spent, empty, refills, grenades, fresh);
    }
};

inline Losses g_Losses;

// Against each other: who fell, died and came back on each side, step by step, and whether the round's score has counted the same
struct Sides {
    struct Side {
        int down = 0, dead = 0, back = 0;
    };
    std::map<uint32_t, Side> sides;
    std::map<uint32_t, std::pair<const CAISoldier *, int>> men;

    void Update() {
        for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext()) {
            const CAISoldier *pMan = node->info->GetAISoldier();
            if (!pMan || !pMan->_pSoldier || !pMan->_pSoldier->GetSoldier())
                continue;
            const uint32_t name = node->info->_cCoreName.crc;
            const int damage = pMan->_pSoldier->_DmgState;
            const auto it = men.find(name);
            if (it != men.end() && (it->second.first != pMan || it->second.second != damage)) {
                Side &side = sides[node->info->_cFaction.crc];
                const bool bNew = it->second.first != pMan;
                side.back += it->second.second >= DMG_IMMOBILE && damage < DMG_IMMOBILE;
                side.down += damage == DMG_IMMOBILE && (bNew || it->second.second < DMG_IMMOBILE);
                side.dead += damage == DMG_DEAD;
            }
            men[name] = {pMan, damage};
        }
    }

    bool Sum() const {
        CScoreManager &scores = CScoreManager::Get();
        bool bSame = true;
        for (const auto &[name, side] : sides) {
            const CRC faction(static_cast<int>(name));
            const int down = scores.GetScore(24, faction), dead = scores.GetScore(25, faction);
            Tell("SIDE %08x: %d down, %d dead, %d came back; the score has %d and %d, and %d and %d of the enemy's, %d and %d of its own", name,
                    side.down, side.dead, side.back, down, dead, scores.GetScore(1, faction), scores.GetScore(2, faction),
                    scores.GetScore(4, faction), scores.GetScore(5, faction));
            bSame &= down == side.down && dead == side.dead;
        }
        return bSame;
    }
};

inline Sides g_Sides;

}  // namespace fswth::pilot
