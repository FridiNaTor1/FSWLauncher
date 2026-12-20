#pragma once
// The inventories (FSW/Objects/Props, SLES_531.14): the teams' ammunition and grenades.
//   CInven (0x20)                      eight item counts (TInvenItem 0..7: 0 the rifle rounds, 1 the frag grenades,
//                                      2 the smoke grenades, 3 the indirect grenades, 4 the M203 grenades, 5..7: the
//                                      D-pad's grenade panels and CHUDDPad::SetSelectedGrenade)
//     GetQuantity 0x13ab78             0 for an item past 7
//     SetQuantity 0x13ab98             only items 0..7 and counts >= 0
//     Remove 0x13abc0 / Insert 0x13abf8 / CopyFrom 0x13ac28
//   CInvenManager (200 bytes, gp-0x5750) Get 0x13af18: +0x28 four inventories (index 0 the fallback, 1..3 the UI
//                                      teams), +0x10 a ZeroPool<CInven> of 0x40 (the soldiers' own: not used by the
//                                      port's callers), +0xa8 the template
//     Setup 0x13afb0 (PerMissionInit, first; once per run): the template 0x528 rounds, 4 / 4 / 4 / 2 / 0 grenades; teams 1 and 2
//                                      take a copy; team 3's (+0x88) only the rounds
//     ApplyRules 0x13b100 (PerMissionInit after CRulesManager::Setup): the template from the rules (CRulesManager::
//                                      GetAmmoCount 0x19ed68: rules.ini [Rules] AMMO_*_EASY / _HARD by CRulesManager
//                                      +0x34): rounds 3 x M4 + SAW, frag = hand grenades, smoke, 0 indirect,
//                                      M203; teams 1 and 2 copied again, team 3 the rounds; the cheats 0x80 (infinite
//                                      rounds) / 0x100 (infinite grenades) give the teams 2000000000
//     GetTeamInven 0x13b358            UI team 1..3, any other the fallback (+0x28)
#include <cstdint>

namespace fsw::game {

class CInven {
public:
    int GetQuantity(int item) const { return unsigned(item) < 8u ? m_q[item] : 0; }
    void SetQuantity(int item, int n) {
        if (unsigned(item) < 8u && n >= 0) m_q[item] = n;
    }
    void Remove(int item, int n);
    void Insert(int item, int n);
    void CopyFrom(const CInven& o);
    // The station refills (CHUDCASEVACInfo): `caps` holds each item's maximum (the template; -1 or below: no cap
    // test, the item is skipped)
    bool CanRefillFrom(const CInven* src, int item, int cap) const;            // 0x13ac50
    bool CanRefillFrom(const CInven* src, const CInven* caps) const;           // 0x13aca0
    int GetRefillQuantity(const CInven* src, int item, const CInven* caps) const;  // 0x13ad20
    void RefillFrom(CInven* src, int item, int cap);                           // 0x13ad78
    void RefillFrom(CInven* src, const CInven* caps);                          // 0x13ae08
    void RefillFrom(CInven* src, const CInven* caps, int item, int most);      // 0x13ae78

private:
    int m_q[8] = {};
};

// CRulesManager::Load 0x19bab8's [Rules] ammunition tokens of rules.ini (not read: 0)
struct RulesAmmo {
    int m4[2] = {}, saw[2] = {}, m203[2] = {}, handGrenade[2] = {}, smokeGrenade[2] = {};  // [0] _EASY, [1] _HARD
};
RulesAmmo LoadRulesAmmo();

class CInvenManager {
public:
    static CInvenManager* Get();
    void Setup();
    // `hard`: CRulesManager +0x34 != 0
    void ApplyRules(const RulesAmmo& r, bool hard);
    CInven* GetTeamInven(int team) { return unsigned(team - 1) <= 2u ? &m_team[team] : &m_team[0]; }
    const CInven& Template() const { return m_template; }

private:
    CInven m_team[4];    // +0x28
    CInven m_template;   // +0xa8
    bool m_setup = false;  // _pInvenPoolMem 0x7119fc
};

}  // namespace fsw::game
