#include "managers/cheat_code_manager.h"
#include "game/inven.h"

#include <algorithm>

#include "utility/zero_file.h"

namespace fsw::game {

// 0x13abc0
void CInven::Remove(int item, int n) {
    if (unsigned(item) >= 8u || n < 0) return;
    m_q[item] = m_q[item] < n ? 0 : m_q[item] - n;
}

// 0x13abf8
void CInven::Insert(int item, int n) {
    if (unsigned(item) < 8u && n >= 0) m_q[item] += n;
}

// 0x13ac28
void CInven::CopyFrom(const CInven& o) {
    for (int i = 0; i < 8; ++i) m_q[i] = o.m_q[i];
}

// 0x13ac50: something to move (the source's count, at most the room below the cap)
bool CInven::CanRefillFrom(const CInven* src, int item, int cap) const {
    if (!src || item < 0 || item > 7 || cap < 0) return false;
    return std::min(src->m_q[item], cap - m_q[item]) > 0;
}

// 0x13aca0
bool CInven::CanRefillFrom(const CInven* src, const CInven* caps) const {
    if (!src || !caps) return false;
    for (int i = 0; i < 8; ++i)
        if (CanRefillFrom(src, i, caps->m_q[i])) return true;
    return false;
}

// 0x13ad20
int CInven::GetRefillQuantity(const CInven* src, int item, const CInven* caps) const {
    if (!src || item < 0 || item > 7 || !caps || caps->m_q[item] < 0) return 0;
    return std::max(std::min(src->m_q[item], caps->m_q[item] - m_q[item]), 0);
}

// 0x13ad78
void CInven::RefillFrom(CInven* src, int item, int cap) {
    if (!src || item < 0 || item > 7 || cap < 0) return;
    const int n = std::min(src->m_q[item], cap - m_q[item]);
    if (n <= 0) return;
    src->Remove(item, n);
    Insert(item, n);
}

// 0x13ae08
void CInven::RefillFrom(CInven* src, const CInven* caps) {
    if (!src || !caps) return;
    for (int i = 0; i < 8; ++i) RefillFrom(src, i, caps->m_q[i]);
}

// 0x13ae78: as 0x13ad78, at most `most`
void CInven::RefillFrom(CInven* src, const CInven* caps, int item, int most) {
    if (!src || !caps || item < 0 || item > 7 || caps->m_q[item] < 0) return;
    const int n = std::min({src->m_q[item] < most ? src->m_q[item] : most, caps->m_q[item] - m_q[item]});
    if (n <= 0) return;
    src->Remove(item, n);
    Insert(item, n);
}

// CRulesManager::Load 0x19bab8: ZeroFile("rules.ini"), the tokens in its order; a token not read stays 0
RulesAmmo LoadRulesAmmo() {
    RulesAmmo r;
    ZeroFile f("rules.ini", "rb");
    if (!f.IsOpen()) return r;
    const struct {
        const char* name;
        int* v;
    } kTokens[] = {
        {"AMMO_M4_EASY", &r.m4[0]},
        {"AMMO_M4_HARD", &r.m4[1]},
        {"AMMO_SAW_EASY", &r.saw[0]},
        {"AMMO_SAW_HARD", &r.saw[1]},
        {"AMMO_M203_EASY", &r.m203[0]},
        {"AMMO_M203_HARD", &r.m203[1]},
        {"AMMO_HANDGRENADE_EASY", &r.handGrenade[0]},
        {"AMMO_HANDGRENADE_HARD", &r.handGrenade[1]},
        {"AMMO_SMOKEGRENADE_EASY", &r.smokeGrenade[0]},
        {"AMMO_SMOKEGRENADE_HARD", &r.smokeGrenade[1]},
    };
    for (const auto& t : kTokens)
        if (f.ReadSectionToken("[Rules]", t.name, " = %d", t.v) == 0) *t.v = 0;
    return r;
}

// 0x13af18 (the constructor: the inventories zero)
CInvenManager* CInvenManager::Get() {
    static CInvenManager m;
    return &m;
}

// 0x13afb0: once per run (the pool memory _pInvenPoolMem stays: only Setup's own failure path calls Cleanup), so
// the inventories carry from mission to mission and ApplyRules refills them (the pool of 0x40 soldier
// inventories: not used by the port's callers)
void CInvenManager::Setup() {
    if (m_setup) return;
    m_setup = true;
    m_template.SetQuantity(0, 0x528);
    m_template.SetQuantity(1, 4);
    m_template.SetQuantity(2, 4);
    m_template.SetQuantity(3, 4);
    m_template.SetQuantity(4, 2);
    m_template.SetQuantity(5, 0);
    m_team[1].CopyFrom(m_template);
    m_team[2].CopyFrom(m_template);
    m_team[3].SetQuantity(0, m_template.GetQuantity(0));
}

// 0x13b100
void CInvenManager::ApplyRules(const RulesAmmo& r, bool hard) {
    const int d = hard ? 1 : 0;
    m_template.SetQuantity(0, r.m4[d] * 3 + r.saw[d]);
    m_template.SetQuantity(1, r.handGrenade[d]);
    m_template.SetQuantity(2, r.smokeGrenade[d]);
    m_template.SetQuantity(3, 0);
    m_template.SetQuantity(4, r.m203[d]);
    m_template.SetQuantity(5, 0);
    m_team[1].CopyFrom(m_template);
    m_team[2].CopyFrom(m_template);
    m_team[3].SetQuantity(0, m_template.GetQuantity(0));
    const auto* cheats = CCheatCodeManager::Get();
    for (int team = 1; team <= 3; ++team) {
        if (cheats->IsCheatSet(CCheatCodeManager::InfiniteRounds)) m_team[team].SetQuantity(0, 2000000000);
        if (cheats->IsCheatSet(CCheatCodeManager::RocketArena)) {
            m_team[team].SetQuantity(1, 2000000000);
            m_team[team].SetQuantity(4, 2000000000);
        }
    }
}

}  // namespace fsw::game
