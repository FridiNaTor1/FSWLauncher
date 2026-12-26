// Weapons and damage against the original's answers (tools/th/damage.py): the tables of the weapons after a level's file, men under
// fire in made-up places and states, times and parts of the body by the AI's random numbers. Needs the installed game.
//   th_damage_tests [LEVEL ANSWERS [DIFFERENCES TO SHOW]]
#include <bit>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <map>
#include <sstream>
#include <string>
#include <vector>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/import/animation.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "level_setup.h"

using namespace fswth;

static int failures;

using Words = std::vector<std::string>;

struct Reader {
    const Words &words;
    size_t at = 1;
    int Int() { return std::stoi(words[at++]); }
    uint32_t Bits() { return uint32_t(std::stoul(words[at++], nullptr, 16)); }
    float Real() { return std::bit_cast<float>(Bits()); }
    ZeroVector3 Vector() {
        const float x = Real(), y = Real(), z = Real();
        return ZeroVector3(x, y, z);
    }
};

static CAICell *Cell(const std::string &name) {
    CAICellmap &cells = CAICellmap::Get();
    if (name == "-")
        return nullptr;
    if (name[0] != 'd')
        return &cells._pCells[std::stoul(name)];
    auto it = cells._DynamicCellList.GetHead();
    for (unsigned long i = std::stoul(name.substr(1)); i; i--)
        it++;
    return static_cast<CAICell *>(*it);
}

static std::string Hex(uint32_t v) {
    char text[16];
    std::snprintf(text, sizeof(text), " %x", v);
    return text;
}

struct StandingSoldier : CSoldier {
    void Update(float) override {}
};

// A man of the AI without a figure: where he is and what he holds
struct Man {
    CAISoldier *actor = new (std::calloc(1, sizeof(CAISoldier))) CAISoldier;
    CSoldier *soldier = new StandingSoldier;
    Man() {
        actor->_pSoldier = soldier;
        actor->_pCore = new (std::calloc(1, sizeof(CSoldierCore))) CSoldierCore;  // of no faction
        actor->_RulesHelper.Setup(actor);
        actor->_bVirtual = true;
    }
};

static std::string Shield(Man &us, Man &them, Reader &in) {
    for (Man *man : {&us, &them}) {
        man->soldier->_CurPos = in.Vector();
        man->soldier->_GroinPos = in.Vector();
        man->actor->_VirtualEyePos = in.Vector();
    }
    us.actor->_pCell = Cell(in.words[in.at++]);
    them.actor->_pCell = Cell(in.words[in.at++]);
    CProfileManager::_pProfileManager->_currentProfile._difficulty = TProfileDifficulty(in.Int());
    us.actor->_ForcedCoverage = in.Int();
    const bool window = in.Int();
    us.actor->_PositionCode = window ? CAICellmap::POS_WINDOW : CAICellmap::POS_WALL;
    us.actor->_pCellEdge = window ? us.actor->_pCell->GetEdge(0) : nullptr;
    us.actor->_bVirtualCover = in.Int() != 0;
    us.actor->_VirtualFacing = ZeroVector3(0.6f, 0.0f, 0.8f);
    us.actor->_CoverBonus = in.Real();
    CAIRulesHelper &helper = us.actor->_RulesHelper, &theirs = them.actor->_RulesHelper;
    helper._State = CAIRulesHelper::TState(in.Int());
    helper._InTeamSectorCount = in.Int();
    helper._Flags = 0;
    helper._bShieldActive = in.Int() != 0;
    helper._Shield = in.Real();
    helper._ShieldBonus = in.Real();
    helper._ShieldDelta = helper._fCurrentShieldDelta = 0.0f;
    theirs._State = CAIRulesHelper::TState(in.Int());
    theirs._bPotShot = in.Int() != 0;
    them.actor->_bCoward = in.Int() != 0;
    static std::map<int, CWeapon *> weapons;
    CWeapon *&weapon = weapons[in.Int()];
    if (!weapon)
        weapon = new CWeapon(WEAPON_TYPE(std::stoi(in.words[in.at - 1])));
    them.soldier->_pCurrentWeapon = weapon;
    const float power = in.Real();
    helper.AttackShield(power, them.actor, in.Int() != 0);
    std::string ours = Hex(FloatBits(helper._ShieldDelta)) + Hex(FloatBits(helper._fCurrentShieldDelta)) + Hex(helper._Flags);
    helper.EndFrame();
    return ours + Hex(FloatBits(helper._Shield)) + Hex(helper._Flags);
}

static std::string Draw(Man &us, Reader &in) {
    CRulesManager &rules = CRulesManager::Get();
    ZeroRandom &random = CRandomManager::Get().GetAIRand();
    const uint32_t seed = uint32_t(std::stoul(in.words[in.at++]));
    us.actor->_RulesHelper._InTeamSectorCount = in.Int();
    us.actor->_RulesHelper._bPotShot = in.Int() != 0;
    rules._Difficulty = TDifficulty(in.Int());
    std::string ours;
    for (in.at++; in.at < in.words.size(); in.at += 4) {  // after the colon
        const std::string &name = in.words[in.at];
        random._seed = seed;
        ours += " " + name + " " + in.words[in.at + 1] + " ";
        char text[16];
        if (name == "ChooseBodypart")
            std::snprintf(text, sizeof(text), "%d", int(rules.ChooseBodypart(us.actor, TDamageState(std::stoi(in.words[in.at + 1])))));
        else
            std::snprintf(text, sizeof(text), "%08x", FloatBits(name == "GetDuckTime" ? rules.GetDuckTime(us.actor)
                    : name == "GetAttackTime" ? rules.GetAttackTime(us.actor) : rules.GetSecureTime()));
        ours += text + Hex(random._seed);
    }
    return ours;
}

static std::string Burst(Reader &in) {
    ZeroRandom &random = CRandomManager::Get().GetProjectileRand();
    random._seed = uint32_t(std::stoul(in.words[in.at++]));
    CWeapon weapon{WEAPON_TYPE(in.Int())};
    weapon._FiringMode = FIRING_MODE(in.Int());
    weapon.FireGun(ZeroVector3(0.0f, 0.0f, 0.0f), nullptr, nullptr);
    return Hex(uint32_t(weapon._BulletCount)) + Hex(FloatBits(weapon._BurstDelay)) + Hex(FloatBits(weapon._BurstTime)) +
            Hex(FloatBits(weapon._BulletTime)) + Hex(random._seed);
}

static std::string Spread(Reader &in) {
    CRandomManager::Get().GetProjectileRand()._seed = uint32_t(std::stoul(in.words[in.at++]));
    const ZeroVector3 from = in.Vector();
    ZeroVector3 to = in.Vector();
    CWeapon::DistortBullet(from, to, in.Real(), false);
    char text[40];
    std::snprintf(text, sizeof(text), " %08x %08x %08x", FloatBits(to.x), FloatBits(to.y), FloatBits(to.z));
    return text;
}

static std::string Walk(Man &us, Reader &in) {
    static ZeroObject head;
    static CPhysicalCharacter body(us.soldier, 0.3f, ZeroVector3(0.0f, 0.0f, 0.0f), 70.0f);
    static CHuman::CAnim anim{};
    CSoldier &man = *us.soldier;
    if (!man._pAnim) {
        import::AnimationSetFile set;
        std::string error;
        set.read(*GetPAK(), 0, &error);
        man._Animations = AnimDatabaseManager::Get().GetAnimationSet(CRC(int(set.nameCrc)));
        anim._pAnim = &man._Animations->_pAnimations[0];
        anim._Duration = 1.0f;
        man._pAnim = &anim;
    }
    man._pPhysics = &body;
    man._pCtHead = &head;
    man._pAISoldier = us.actor;
    man._bPhysical = true;
    man._CurPos = in.Vector();
    head.ChangeWorld().posit___ = ZeroVector4(in.Vector(), 1.0f);
    us.actor->_pCell = Cell(in.words[in.at++]);
    body.Reset();
    body._lastFramePosition = ZeroVector3(1e3f, 0.0f, 0.0f);
    body._bIsOnGround = in.Int() != 0;
    body._nFramesInAir = in.Int();
    body._linearMomentum.y = in.Real();
    body.Evolve(0.033f);
    std::string ours;
    for (const ZeroVector3 &v : {body._position, man._CurPos, body._linearMomentum}) {
        char text[40];
        std::snprintf(text, sizeof(text), " %08x %08x %08x", FloatBits(v.x), FloatBits(v.y), FloatBits(v.z));
        ours += text;
    }
    return ours + (body._bIsOnGround ? " 1 " : " 0 ") + std::to_string(body._nFramesInAir);
}

static std::string Flight(Reader &in) {
    const ZeroVector3 at = in.Vector(), way = in.Vector();
    CProjectile shell(nullptr, at, CRC(0), CProjectile::TYPE(in.Int()), true, 0);
    shell._kDir = way;
    shell._bBounce = in.Int() != 0;
    shell._fDetonation = 5.0f;
    shell._bThroughWindows = shell._bCharactersCollide = 0;
    CRandomManager::Get().GetProjectileRand()._seed = 1;
    std::string ours;
    int step = 0;
    for (; step < 40; step++) {
        const bool alive = shell.Update(0.033f);
        if (step % 4 == 3 || !alive) {
            char text[80];
            const ZeroVector3 &p = shell._kPos, &d = shell._kDir;
            std::snprintf(text, sizeof(text), " %08x %08x %08x %08x %08x %08x", FloatBits(p.x), FloatBits(p.y), FloatBits(p.z), FloatBits(d.x),
                    FloatBits(d.y), FloatBits(d.z));
            ours += text;
        }
        if (!alive)
            break;
    }
    return ours + " " + std::to_string(std::min(step, 39));
}

static std::string Weapon(Reader &in) {
    const CWeaponParams *params = CWeapon::GetParams(WEAPON_TYPE(in.Int()));
    uint32_t raw[sizeof(CWeaponParams) / 4];
    std::memcpy(raw, params, sizeof(raw));
    std::string ours;
    for (uint32_t v : raw)
        ours += Hex(v);
    return ours;
}

int main(int argc, char **argv) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install || argc < 3) {
        std::puts("skipped: FSW_TEST_TH_INSTALL and the original's answers are needed");
        return 77;
    }
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    test::LevelSetup setup;
    std::string error;
    if (!setup.Begin(install, error) ||
            !setup.Load(std::filesystem::path(install) / "chapters" / (std::string(argv[1]) + ".pak"), error)) {
        std::puts(error.c_str());
        return 1;
    }
    CRulesManager::Get().Setup();
    CProfileManager::_pProfileManager = new CProfileManager;
    CProfileManager::_pProfileManager->_profileCount = 1;
    Man us, them;
    std::map<std::string, std::pair<int, int>> counts;  // asked, the same
    const int limit = argc > 3 ? std::atoi(argv[3]) : 6;
    std::ifstream file(argv[2]);
    for (std::string line; std::getline(file, line);) {
        std::istringstream text(line);
        const Words words{std::istream_iterator<std::string>(text), {}};
        Reader in{words};
        const std::string &kind = words[0];
        const std::string ours = kind == "weapon" ? Weapon(in) : kind == "shield" ? Shield(us, them, in)
                : kind == "burst" ? Burst(in) : kind == "spread" ? Spread(in) : kind == "walk" ? Walk(us, in)
                : kind == "flight" ? Flight(in) : Draw(us, in);
        auto &[asked, same] = counts[kind];
        asked++;
        if (line.ends_with(ours))
            same++;
        else if (asked - same < limit)
            std::printf("%s\n  here%s\n", line.c_str(), ours.c_str());
    }
    for (const auto &[kind, count] : counts) {
        std::printf("%s: %d of %d the same\n", kind.c_str(), count.second, count.first);
        failures += count.first - count.second;
    }
    std::printf("%d failures\n", failures);
    return failures != 0;
}
