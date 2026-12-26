// Soldiers and civilians of a level's world file, built and moved without the AI: every clip of their set, the postures and the ways
// between them, the ways of moving, wounds with the ragdoll, a save and back. Needs the installed game.
//   th_soldier_tests [LEVEL [RECORDING]]    a recording of the original's men (tools/th/soldiertrace.py): every step again
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>

#include "fswth/ai/CAIRSPManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/effects/CDeadGuy.h"
#include "fswth/effects/CFly.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/import/animation.h"
#include "level_setup.h"

using namespace fswth;

static int failures;
static bool verbose;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static constexpr float DT = 0.033f;

// The spawn manager's part. What the AI's side leaves open is 0
template <class T>
static T *Blank() {
    return new (std::calloc(1, sizeof(T))) T;
}

// The level's own cores have their places in the distance table, which holds 256
static CSoldierCore *MakeCore(CAISoldier *actor, CCore::CoreType type, CRC faction) {
    CSoldierCore *core = Blank<CSoldierCore>();
    CAIRSPManager::Get().UnregisterActor(core);
    core->_pActor = actor;
    core->_eType = type;
    core->_cFaction = faction;
    actor->_pCore = core;
    return core;
}

static CSoldier *Make(const WLDSoldier &desc, bool bLoadSave = false) {
    CAISoldier *actor = Blank<CAISoldier>();
    CSoldierCore *core = MakeCore(actor, CCore::CT_SOLDIER, CRC("US"));
    CSoldier *man = new CSoldier;
    actor->_pSoldier = man;
    man->InitInstance(&desc, true, "Man", "Voice", false, bLoadSave, core);
    man->SetAISoldier(actor);
    man->_bHumanActive = true;
    return man;
}

static CCivilian *Make(const WLDCivilian &desc, bool = false) {
    CAISoldier *actor = Blank<CAISoldier>();
    CCivilian *man = new CCivilian;
    MakeCore(actor, CCore::CT_CIVILIAN, CRC("CIV"));
    actor->_pSoldier = man;
    man->InitInstance(&desc, "Civilian", "Voice");
    man->SetAISoldier(actor);
    man->_bHumanActive = true;
    return man;
}

template <class Desc>
static std::vector<Desc> People(const import::World &world, const char (&tag)[5]) {
    std::vector<Desc> descs;
    for (const import::WorldChunk &chunk : world.chunks)
        if (chunk.tag == import::WorldTag(tag))
            descs.push_back(test::WorldRecord<Desc>(chunk));
    return descs;
}

static bool Sane(const CHuman &man) {
    for (int i = 0; i < man._Animations->_BoneCount; i++)
        if (const ZeroObject *bone = man._Objects[i]) {
            const ZeroVector4 &at = bone->_WorldMtx.posit___;
            if (!(std::fabs(at.x) < 1e4f && std::fabs(at.y) < 1e4f && std::fabs(at.z) < 1e4f))
                return false;
        }
    return true;
}

// The physics world updates the men, so nobody else does
static void Step(CHuman &man, bool bWorld = true) {
    if (CSoldier *soldier = man.GetSoldier())
        soldier->_bUpdateCalled = false;
    CPhysicsManager::Get().Update(DT);
    if (bWorld)
        CHavokManager::Get().Update(DT);
}

// Every clip on its own: in the middle of it, with nothing else in the queue, the bones have the clip's pose
template <class Man>
static void Clips(Man &man) {
    const AnimationSet &set = *man._Animations;
    int wrong = 0, played = 0;
    man._bSkipAllEvents = true;
    if constexpr (std::is_same_v<Man, CSoldier>)
        man._pCurrentWeapon = nullptr;
    for (int n = 0; n < set._AnimCount; n++) {
        const CRC name = set._pAnimations[n]._NameCRC;
        man.ClearQueue();
        man.CreateTransition(IDLE_STD, IDLE_STD, CHuman::TURN_NONE, CHuman::TURN_NONE, 0.0f, 0.0f);
        man.ResetIdle();
        float duration = 0;
        if (!man.QueueCustomAnim(name, nullptr, IDLE_NONE, IDLE_STD, true, false, &duration)) {
            wrong++;
            continue;
        }
        played++;
        // The clip counts as the posture it starts from, here none: a hit doesn't break it off (PlayDamage)
        for (CHuman::CAnim *anim = man._pAnim; anim; anim = anim->_Next) {
            wrong += anim->_Mode == CHuman::MODE_CUSTOM && anim->_Idle != IDLE_NONE;
            anim->_InBlend = anim->_OutBlend = 0.0f;
        }
        man.Update(duration * 0.5f);
        const CAnimation &anim = set._pAnimations[n];
        int off = 0;
        for (int i = 1; i < set._BoneCount; i++) {
            if constexpr (std::is_same_v<Man, CSoldier>)
                if (i == CSoldier::s_iShoulder || i == CSoldier::s_iElbow || CSoldier::s_LODBones[i])
                    continue;
            const ZeroVector3 pos = anim.Get(i)->GetPosition(0.5f, &set._pBones[i]._DefPos);
            const ZeroQuaternion rot = anim.Get(i)->GetRotation(0.5f, &set._pBones[i]._DefRot);
            const float dot = rot.s * man._Rot[i].s + rot.x * man._Rot[i].x + rot.y * man._Rot[i].y + rot.z * man._Rot[i].z;
            off += (pos - man._Pos[i]).GetLength() > 1e-3f || std::fabs(dot) < 0.9999f;
        }
        if ((off || !Sane(man)) && wrong++ < 10)
            std::printf("  clip %08x: %d bones elsewhere, mode %d\n", unsigned(name.crc), off, man._pAnim->_Mode);
        man.Update(duration * 0.6f);
    }
    std::printf("%d clips, %d wrong\n", played, wrong);
    CHECK(!wrong && played > (std::is_same_v<Man, CSoldier> ? 100 : 50));
}

template <class Man>
static void Postures(Man &man, std::initializer_list<TIdlePosture> postures) {
    man.ClearQueue();
    man.CreateTransition(IDLE_STD, IDLE_STD, CHuman::TURN_NONE, CHuman::TURN_NONE, 0.0f, 0.0f);
    man.SetIdlePosture(IDLE_STD);
    int wrong = 0;
    float longest = 0;
    for (TIdlePosture from : postures)
        for (TIdlePosture to : postures)
            for (float angle : {0.0f, 1.5f, -1.5f, 3.0f}) {
                man.SetIdlePosture(from);
                for (int n = 0; n < 300 && !man.IsIdle(from); n++)
                    Step(man, false);
                man.SetIdlePosture(to);
                const float target = man._CurAngle + angle;
                if (angle != 0.0f)
                    man.CHuman::SetOrientation(target);
                int n = 0;
                float jump = 0;
                for (; n < 300 && !(n && man.IsIdle(to) && !man._HasRequestedDir); n++) {
                    const ZeroVector3 head = man._pCtHead->_WorldMtx.posit___;
                    Step(man, false);
                    jump = std::max(jump, (ZeroVector3(man._pCtHead->_WorldMtx.posit___) - head).GetLength());
                }
                longest = std::max(longest, n * DT);
                const float off = std::remainder(man._CurAngle - target, 6.2831855f);
                if (verbose)
                    std::printf("  %d -> %d turned %.1f: %.2f s, off %.3f, a step of the head %.3f\n", from, to, angle, n * DT, off, jump);
                // (civilians cannot turn on their knees, and forget the turn when they stand up for it)
                const bool turns = std::is_same_v<Man, CSoldier> || (from < CIV_IDLE_SECONDARY && to < CIV_IDLE_SECONDARY && from == to);
                wrong += n == 300 || (turns && std::fabs(off) > 0.1f) || !Sane(man);
            }
    std::printf("postures: %d wrong, at most %.2f s\n", wrong, longest);
    CHECK(!wrong);
}

// Nothing stands around him for a few steps
static bool HasRoom(const CHuman &man, bool edges = true) {
    const ZeroVector3 at(man._CurPos.x, man._CurPos.y + 0.5f, man._CurPos.z);
    // Some stand outside of the map until their time comes
    for (int n = 0; n < 9; n++) {
        CHavokUtils::CCastResult result(CHavokUtils::CCastResult::TYPE_STATIC);
        const ZeroVector3 from(at.x + float(n % 3 - 1) * 2.0f, at.y, at.z + float(n / 3 - 1) * 2.0f);
        if (!CHavokUtils::CastRay(from, ZeroVector3(from.x, from.y - 0.9f, from.z), result, HK_LAYER_RAYCAST_STATICONLY, 0))
            return false;
    }
    for (int n = 0; n < 16; n++) {
        CHavokUtils::CCastResult result(1);
        const float angle = float(n) * 0.3926991f;
        const ZeroVector3 to(at.x + Zero_sin(angle) * 5.0f, at.y, at.z + Zero_cos(angle) * 5.0f);
        if (CHavokUtils::CastRay(at, to, result, HK_LAYER_RAYCAST_STATICONLY, 0))
            return false;
    }
    // The map's edges stop him too, also where nothing stands
    for (int n = 0; n < 121 && edges; n++) {
        ZeroVector3 free;
        ZeroList<ZeroVector3> walls;
        const ZeroVector3 there(man._CurPos.x + float(n % 11 - 5), man._CurPos.y, man._CurPos.z + float(n / 11 - 5));
        if (CAICellmap::Get().FreeCircleFromClosedEdges(there, 1.0f, free, nullptr, &walls, false, nullptr, false))
            return false;
    }
    return true;
}

static void Ways(CHuman &man, std::initializer_list<TMovePosture> moves) {
    int wrong = 0;
    man._pPhysics->_bActive = man.GetSoldier() && HasRoom(man);  // else nothing stops him
    for (TMovePosture move : moves) {
        const ZeroVector3 start = man._CurPos;
        const float angle = man._CurAngle;
        ZeroList<ZeroVector3> path;
        const ZeroVector3 ahead(Zero_sin(angle), 0.0f, Zero_cos(angle)), side(ahead.z, 0.0f, -ahead.x);
        path.Append(start + ahead * 3.0f);
        path.Append(start + ahead * 3.0f + side * 3.0f);
        const ZeroVector3 end = start;  // so that all ways have the room
        path.Append(end);
        const float eta = man.CalcETA(start + ahead * 3.0f, move);
        CHECK(man.SetPath(path, move, IDLE_STD, ahead, false));
        int n = 0;
        float way = 0, fastest = 0;
        for (; n < 900 && !(n > 2 && !man._CurWaypoint.ptr && man.IsIdle()); n++) {
            const ZeroVector3 last = man._CurPos;
            Step(man, false);
            const float step = (man._CurPos - last).GetLength();
            way += step;
            fastest = std::max(fastest, step / DT);
        }
        ZeroVector3 off = man._CurPos - end;
        off.y = 0;
        std::printf("way of moving %d: %.2f s for %.2f m (%.2f s for the first 3), at most %.2f m/s, %.3f m off, faces %.2f\n",
                move, n * DT, way, eta, fastest, off.GetLength(), std::remainder(man._CurAngle - angle, 6.2831855f));
        wrong += n == 900 || off.GetLength() > 0.3f || !Sane(man);
    }
    man._pPhysics->_bActive = true;
    CHECK(!wrong);
}

static void Injury(CSoldier &man) {
    man._pCurrentWeapon = nullptr;
    man.SetDamageState(DMG_IMMOBILE);
    man.ActivateRagdoll();
    std::map<int, int> states;
    std::set<unsigned> clips;
    bool sane = true;
    int wounds = 0;
    // Three wounds, each for the time of the rules; the clock stands while he is on his back for somebody
    const CRulesManager &rules = CRulesManager::Get();
    const float least = rules.WOUND_DURATION_MODERATE_BASE + rules.WOUND_DURATION_SERIOUS_BASE + rules.WOUND_DURATION_SEVERE_BASE;
    const float most = least + rules.WOUND_DURATION_MODERATE_RAND + rules.WOUND_DURATION_SERIOUS_RAND + rules.WOUND_DURATION_SEVERE_RAND;
    int steps = 0;
    for (int n = 0; n * DT < most + 1.0f && man._eWound < CSoldier::WOUND_UNCONSCIOUS; n++) {
        Step(man, man._bUseRagdoll);
        steps++;
        states[man._eDownAndScreamingState]++;
        if (man._pAnim)
            clips.insert(unsigned(man._pAnim->_pAnim->_NameCRC.crc));
        wounds = std::max(wounds, int(man._eWound));
        sane = sane && Sane(man);
        if (verbose && n < 200 && n % 10 == 0)
            std::printf("  %.2f s: state %d head %.2f hips %.2f\n", n * DT, man._eDownAndScreamingState,
                    man._pCtHead->_WorldMtx.posit___.y - man._CurPos.y, man._pCog->_WorldMtx.posit___.y - man._CurPos.y);
    }
    std::printf("wounded: ragdoll %.2f s, animations %zu, wound %d after %.0f s (%.0f to %.0f), hips %.2f m high\n",
            states[CSoldier::DOWN_AND_SCREAMING_FALLING_RAGDOLL] * DT, clips.size(), wounds,
            steps * DT, least, most, man._pCog->_WorldMtx.posit___.y - man._CurPos.y);
    CHECK(sane && clips.size() > 5 && wounds == CSoldier::WOUND_UNCONSCIOUS && steps * DT > least);
}

static uint32_t Bytes(CHuman &man, CBitStream &stream, bool bSave) {
    man.LoadSave(&stream, bSave ? LSP_LINK_SAVE : LSP_LINK_LOAD);
    man.LoadSave(&stream, bSave ? LSP_SAVE : LSP_LOAD);
    return stream.TellBit();
}

// Into a new man, as the game loads
template <class Man, class Desc>
static void Save(Man &man, const Desc &desc) {
    CBitStream first(1 << 18), second(1 << 18);
    const uint32_t bits = Bytes(man, first, true), hash = man.HashState();
    first.SeekBit(0);
    Man *other = Make(desc, true);
    CHECK(Bytes(*other, first, false) == bits);
    CHECK(Bytes(*other, second, true) == bits);
    const auto *a = static_cast<const uint8_t *>(first.GetBuffer()), *b = static_cast<const uint8_t *>(second.GetBuffer());
    const size_t differ = size_t(std::mismatch(a, a + bits / 8, b).first - a);
    if (differ < bits / 8)
        std::printf("  differs from bit %zu\n", differ * 8);
    CHECK(differ == bits / 8);
    // and both go on the same way, without pushing each other
    man._pPhysics->_bActive = other->_pPhysics->_bActive = false;
    // (wounded men draw random numbers from the same row)
    const bool compare = man._DmgState == DMG_NONE;
    bool same = true;
    for (int n = 0; n < 60 && compare; n++) {
        Step(man, false);
        Step(*other, false);
        same = same && !std::memcmp(man._Rot, other->_Rot, sizeof(ZeroQuaternion) * size_t(man._Animations->_BoneCount)) &&
                !std::memcmp(&man._CurPos, &other->_CurPos, sizeof(ZeroVector3));
    }
    CHECK(same && (!compare || man.HashState() == other->HashState()));
    man._pPhysics->_bActive = true;
    std::printf("save of %u bits, hash %08x\n", bits, hash);
    delete other;
}

// The people of the level: their clips, postures and ways, the head that follows somebody, a save, and death
static void Civilians(const import::World &world, const ZeroVector3 &room, float angle) {
    const std::vector<WLDCivilian> descs = People<WLDCivilian>(world, "CIVL");
    if (descs.empty())
        return;
    const uint32_t before = ZeroObject::GetGlobalCount();
    std::vector<CCivilian *> men;
    int women = 0;
    for (const WLDCivilian &desc : descs) {
        CCivilian *man = Make(desc);
        man->Update(DT);
        CHECK(Sane(*man) && man->_pCog && man->_pCtHead && man->_pCtLeftHand && man->_pCtRightHand && man->_collBones[10].locObj[1]);
        women += man->_bFemale;
        men.push_back(man);
    }
    std::printf("%zu civilians, %d women\n", men.size(), women);
    const size_t chosen = 0;
    for (CCivilian *each : men)
        each->_pPhysics->_bActive = each == men[chosen];
    CCivilian &man = *men[chosen];
    man.SetInitialOrientation(ZeroVector3(Zero_sin(angle), 0.0f, Zero_cos(angle)));
    man.SetInitialPosition(room);  // his own place may be a chair
    Save(man, descs[chosen]);
    Postures(man, {IDLE_STD, CIV_IDLE_STD_SORROW, CIV_IDLE_CWR, CIV_IDLE_KNL, CIV_IDLE_KNL_SORROW});
    man.SetIdlePosture(IDLE_STD);
    for (int n = 0; n < 300 && !man.IsIdle(IDLE_STD); n++)
        Step(man, false);
    Ways(man, {MOVE_WLK, MOVE_RUN, CIV_MOVE_COVER, CIV_MOVE_WLK_SORROW});
    // To his left, no further than 45 degrees
    man.SetTweakDirection(HEAD_TWEAK, ZeroVector3(Zero_sin(man._CurAngle + 0.5f), 0.0f, Zero_cos(man._CurAngle + 0.5f)), 0.0f);
    const ZeroMatrix head = man._pCtHead->_WorldMtx;
    for (int n = 0; n < 60; n++)
        Step(man, false);
    const ZeroVector3 now = man.GetCurTweakDirection();
    CHECK(std::fabs(std::remainder(Zero_atan2(now.x, now.z) - man._CurAngle - 0.5f, 6.2831855f)) < 0.01f);
    const float turned = std::acos(std::clamp(ZeroVector3(head.front___).Dot(ZeroVector3(man._pCtHead->_WorldMtx.front___)), -1.0f, 1.0f));
    std::printf("the head follows by %.2f of 0.50\n", turned);
    CHECK(turned > 0.2f && turned < 0.9f && !man.IsTweakCleared());
    man.ClearTweakDirection();
    for (int n = 0; n < 60; n++)
        Step(man, false);
    CHECK(man.IsTweakCleared());
    Save(man, descs[chosen]);
    Clips(*men[chosen ? 0 : men.size() - 1]);
    const float hips = man._pCog->_WorldMtx.posit___.y;
    man.SetDamageState(DMG_IMMOBILE);
    CHECK(man._DmgState == DMG_DEAD && !man._bUseRagdoll);
    man.ActivateRagdoll();
    float lowest = hips;
    for (int n = 0; n < 88; n++) {  // after three seconds the spawn manager takes him away
        Step(man);
        lowest = std::min(lowest, man._pCog->_WorldMtx.posit___.y);
    }
    std::printf("dead: hips %.2f m lower, %.2f at the most\n", hips - man._pCog->_WorldMtx.posit___.y, hips - lowest);
    CHECK(Sane(man) && hips - lowest > 0.4f);
    // What stays of him in the world: a copy in the same pose for five minutes, at most fifteen of them
    for (int n = 0; n < 17; n++)
        CDeadGuy::AddDeadGuy(&man);
    const ZeroObject *body = CDeadGuy::GetList().first->info->_pSoldierData;
    CHECK(Zero_abs(static_cast<const ZeroObject *>(const_cast<ZeroObject *>(body)->Find(CRC("sld1_ct_cog")))->_WorldMtx.posit___.y -
                  man._pCog->_WorldMtx.posit___.y) < 1e-4f);
    CDeadGuy::UpdateAll(DT);
    CHECK(CDeadGuy::GetList().GetCount() == 15);
    ZeroVector3 where;
    CHECK(CDeadGuy::FindPos(man.id, where));
    CDeadGuy::UpdateAll(300.0f);
    CHECK(CDeadGuy::GetList().GetCount() == 0 && !CDeadGuy::FindPos(man.id, where));
    CFly::Cleanup();
    for (CCivilian *each : men)
        delete each;
    CCivilian::FreeTables();
    CSoundEngine::_pInstance->UpdateSources(0.0f);
    const int left = int(ZeroObject::GetGlobalCount() - before);
    std::printf("%d objects left\n", left);
    CHECK(left < int(men.size()) * 2 + 40);  // the sound engine keeps sources, the world a dropped weapon
}

// The original's men, step by step: the port's man gets the state before a step and has to have the same after it
template <class Human, class Desc>
struct Recording {
    struct State {
        std::map<std::string, std::vector<std::string>> members;
        std::vector<std::vector<std::string>> anims, path;
        std::vector<std::vector<float>> bones;
        bool longer = false;
    };
    struct Man {
        Human *man;
        State before;
        float dt;
    };
    std::vector<std::string> members, anims;
    std::map<std::string, Man> men;
    std::map<std::string, int> differences;
    std::map<uint32_t, CAnimation *> clips;
    int steps = 0, wrong = 0, others = 0;
    const AnimationSet *set = nullptr;  // of the man whose turn it is
    bool known = true;  // neither a clip of a film nor half a way in the state

    static std::vector<std::string> Words(const std::string &line) {
        std::istringstream in(line);
        return {std::istream_iterator<std::string>(in), {}};
    }

    CAnimation *Clip(const std::string &word) {
        const uint32_t name = uint32_t(std::stoul(word));
        if (!name)
            return nullptr;
        const auto it = clips.find(name);
        if (set)  // two sets have clips of the same name
            if (CAnimation *own = set->Find(CRC(int(name))))
                return own;
        known = known && it != clips.end();
        return it == clips.end() ? nullptr : it->second;
    }

    // One member to and from the text. Reads into the man, or compares
    template <class T>
    bool Member(T &value, const std::vector<std::string> &words, size_t &at, bool set) {
        T other{};
        if constexpr (std::is_same_v<T, ZeroVector3>) {
            other = ZeroVector3(std::stof(words[at]), std::stof(words[at + 1]), std::stof(words[at + 2]));
            at += 3;
            if (!set)
                return (other - value).GetLength() < 1e-4f;
        } else {
            const std::string &word = words[at++];
            if constexpr (std::is_same_v<T, CAnimation *>)
                other = Clip(word);
            else if constexpr (std::is_same_v<T, CRC>)
                other = CRC(int(uint32_t(std::stoul(word))));
            else if constexpr (std::is_same_v<T, float>)
                other = std::stof(word);
            else
                other = static_cast<T>(std::stoi(word));
            if constexpr (std::is_same_v<T, float>) {
                if (!set)
                    return std::fabs(other - value) < 1e-4f;
            } else if (!set) {
                return other == value;
            }
        }
        value = other;
        return true;
    }

    // The members that only soldiers have
    bool Soldiers(CSoldier &m, const std::string &name, const std::vector<std::string> &words, size_t &at, bool set, bool &same) {
#define MEMBER(n) \
    if (name == #n) \
        return same = Member(m.n, words, at, set), true;
        MEMBER(_VTweak) MEMBER(_VSpeed) MEMBER(_bHead) MEMBER(_bTargetHead) MEMBER(_bTurnTweak) MEMBER(_TransitionBlend)
        MEMBER(_bSideShooting) MEMBER(_Adjust) MEMBER(_ShootAnim) MEMBER(_ShootTime) MEMBER(_HitAnim) MEMBER(_HitTime)
        MEMBER(_HoldTime) MEMBER(_bPathing)
#undef MEMBER
        return false;
    }

    // Every member of the list that the port has under the name
    void Members(Human &m, const std::vector<std::string> &words, bool set, const std::string &who) {
        size_t at = 0;
        for (const std::string &name : members) {
            bool same = true;
            if constexpr (std::is_same_v<Human, CSoldier>) {
                if (Soldiers(m, name, words, at, set, same)) {
                    if (!same)
                        Differ(who, name);
                    continue;
                }
            } else if (name == "_bFemale") {
                Member(m._bFemale, words, at, true);
                continue;
            }
#define MEMBER(n) \
    if (name == #n) \
    same = Member(m.n, words, at, set); \
    else
            MEMBER(_CurAngle) MEMBER(_CurPos) MEMBER(_StairsBlend) MEMBER(_TweakSpeed) MEMBER(_IdleReq) MEMBER(_RequestedDir)
            MEMBER(_HasRequestedDir) MEMBER(_MoveReq) MEMBER(_RequestedStopDir) MEMBER(_StopIdleReq) MEMBER(_Stopping)
            MEMBER(_StairsDir) MEMBER(_StairsStart) MEMBER(_StairsEnd) MEMBER(_EndDir) MEMBER(_LastSpeed) MEMBER(_DmgState)
            MEMBER(_MovingTimeScale) MEMBER(_GroinPos) MEMBER(_bIsRidingInVehicle) MEMBER(_HTweak) MEMBER(_HSpeed)
            MEMBER(_TargetDir) MEMBER(_bClearTweaks) MEMBER(_CustomIdle) MEMBER(_cCinematicAnimSet)
            std::printf("unknown member %s\n", name.c_str());
#undef MEMBER
            if (!same)
                Differ(who, name);
        }
    }

    void AnimMembers(CHuman::CAnim &m, const std::vector<std::string> &words, bool set, const std::string &who) {
        size_t at = 0;
        for (const std::string &name : anims) {
            bool same = true;
#define MEMBER(n) \
    if (name == #n) \
    same = Member(m.n, words, at, set); \
    else
            MEMBER(_Mode) MEMBER(_Idle) MEMBER(_Time) MEMBER(_pAnim) MEMBER(_pAnim2) MEMBER(_Blend) MEMBER(_Duration)
            MEMBER(_InBlend) MEMBER(_OutBlend) MEMBER(_TurnScale) MEMBER(_MoveScale) MEMBER(_Lf) MEMBER(_BlendType)
            MEMBER(_StartAngle) MEMBER(_MoveAngle) MEMBER(_TransLeft) MEMBER(_TurnLeft) MEMBER(_Trigger)
            std::printf("unknown member %s\n", name.c_str());
#undef MEMBER
            if (!same)
                Differ(who, "anim" + name);
        }
    }

    bool good = true;
    void Differ(const std::string &who, const std::string &what) {
        good = false;
        if (!differences[what]++)
            std::printf("  step %d of %s: %s first differs\n", steps, who.c_str(), what.c_str());
    }

    void Set(Human &m, const State &state) {
        m.ClearQueue();
        for (const auto &words : state.anims) {
            auto *anim = new CHuman::CAnim{};
            AnimMembers(*anim, words, true, "");
            (m._pAnimLast ? m._pAnimLast->_Next : m._pAnim) = anim;
            m._pAnimLast = anim;
        }
        Members(m, state.members.at("state"), true, "");
        m.SetLocalMatrix(YawMatrix(m._CurAngle));
        m.ChangeLocal().posit___ = ZeroVector4(m._CurPos, 1.0f);
        m._Path.RemoveAll();
        m._CurWaypoint.ptr = nullptr;
        for (const auto &words : state.path) {
            CHuman::CWaypoint point;
            size_t at = 0;
            Member(point._Pos, words, at, true);
            Member(point._Normal, words, at, true);
            Member(point._Distance, words, at, true);
            m._Path.Append(point);
        }
        m._CurWaypoint.ptr = m._Path.first;
        for (size_t i = 0; i < state.bones.size(); i++) {
            const std::vector<float> &b = state.bones[i];
            m._Pos[i] = ZeroVector3(b[0], b[1], b[2]);
            m._Rot[i] = ZeroQuaternion(b[6], b[3], b[4], b[5]);
            m._OldPos[i] = ZeroVector3(b[7], b[8], b[9]);
            m._OldRot[i] = ZeroQuaternion(b[13], b[10], b[11], b[12]);
        }
    }

    void Compare(Human &m, const State &state, const std::string &who) {
        good = true;
        Members(m, state.members.at("state"), false, who);
        size_t n = 0;
        for (CHuman::CAnim *anim = m._pAnim; anim && n < 5; anim = anim->_Next, n++)
            if (n < state.anims.size())
                AnimMembers(*anim, state.anims[n], false, who);
        if (n != state.anims.size())
            Differ(who, "length of the queue");
        int off = 0;
        for (size_t i = 1; i < state.bones.size(); i++) {
            constexpr bool bSoldier = std::is_same_v<Human, CSoldier>;
            if (bSoldier && CSoldier::s_LODBones[i])
                continue;
            const std::vector<float> &b = state.bones[i];
            const ZeroQuaternion &q = m._Rot[i];
            const float sign = q.x * b[3] + q.y * b[4] + q.z * b[5] + q.s * b[6] < 0 ? -1.0f : 1.0f;
            const float turned = std::fabs(q.x - b[3] * sign) + std::fabs(q.y - b[4] * sign) + std::fabs(q.z - b[5] * sign) +
                    std::fabs(q.s - b[6] * sign);
            if ((m._Pos[i] - ZeroVector3(b[0], b[1], b[2])).GetLength() > 1e-4f ||
                    turned > (bSoldier && (int(i) == CSoldier::s_iShoulder || int(i) == CSoldier::s_iElbow) ? 1e-3f : 1e-4f))  // arc cosines near 1
                off++, Differ(who, "bone " + std::to_string(i));
        }
        if (!good && wrong++ < 12) {
            std::printf("  step %d of %s:", steps, who.c_str());
            for (const auto &[words, anim] : {std::pair(&state.anims, m._pAnim)})
                for (const auto &w : *words)
                    std::printf(" %s/%s/%.5s", w[0].c_str(), w[1].c_str(), w[2].c_str());
            std::printf(" here");
            for (CHuman::CAnim *anim = m._pAnim; anim; anim = anim->_Next)
                std::printf(" %d/%d/%.3f", anim->_Mode, anim->_Idle, anim->_Time);
            std::printf(", %d bones\n", off);
        }
    }

    bool Run(const char *path, const std::vector<Desc> &descs) {
        for (uint32_t i = 0; i < GetPAK()->count(import::ANIMATION_SET); i++) {
            import::AnimationSetFile file;
            std::string error;
            if (!file.read(*GetPAK(), i, &error))
                continue;
            if (AnimationSet *set = AnimDatabaseManager::Get().GetAnimationSet(CRC(int(file.nameCrc))))
                for (int n = 0; n < set->_AnimCount; n++)
                    clips.emplace(set->_pAnimations[n]._NameCRC.crc, &set->_pAnimations[n]);
        }
        std::ifstream in(path);
        std::string line, who;
        State state;
        bool after = false;
        const auto Finish = [&] {
            if (who.empty())
                return;
            Man &man = men.at(who);
            set = man.man->_Animations;
            if (!after) {
                man.before = state;
            } else {
                known = !man.before.longer && man.before.anims.size() < 5;  // the recording ends there
                Set(*man.man, man.before);
                if (!known) {
                    others++;
                    man.man->ClearQueue();
                } else {
                    man.man->Tick(man.dt);
                    Compare(*man.man, state, who);
                    steps++;
                }
            }
            who.clear();
        };
        while (std::getline(in, line)) {
            std::vector<std::string> words = Words(line);
            const std::string kind = words[0];
            words.erase(words.begin());
            if (kind == "members") {
                members = words;
            } else if (kind == "anims") {
                anims = words;
            } else if (kind == "man") {
                Finish();
                const int type = std::stoi(words[1]);
                Human *man = nullptr;
                for (const Desc &desc : descs) {
                    delete man;
                    man = Make(desc);
                    if constexpr (std::is_same_v<Human, CSoldier>)
                        if (type >= 0 && (!man->_pPrimaryWeapon || man->_pPrimaryWeapon->_Type != type))
                            continue;
                    if (words.size() > 5 && uint32_t(man->_Animations->_Name.crc) != std::stoul(words[5]))
                        continue;
                    break;
                }
                man->_bSkipAllEvents = true;
                man->_pAISoldier->_Side = static_cast<unsigned short>(std::stoi(words[3]));
                if (words.size() > 6 && man->_pAISoldier->_Side < 32)
                    CRulesManager::Get()._RuleTypes[man->_pAISoldier->_Side] = static_cast<char>(std::stoi(words[6]));
                men[words[0]] = {man, {}, 0};
            } else if (kind == "call" || kind == "return") {
                Finish();
                who = words[0];
                after = kind == "return";
                state = {};
                if (!after)
                    men.at(who).dt = std::stof(words[1]);
            } else if (kind == "state") {
                state.members[kind] = words;
            } else if (kind == "anim") {
                state.anims.push_back(words);
            } else if (kind == "path") {
                state.path.push_back(words);
            } else if (kind == "longer") {
                state.longer = true;
            } else if (kind == "bone") {
                std::vector<float> values;
                for (const std::string &w : words)
                    values.push_back(std::stof(w));
                state.bones.push_back(values);
            }
        }
        Finish();
        std::printf("recording: %zu men, %d steps, %d differ; %d with clips of films or long ways left out\n", men.size(), steps, wrong, others);
        for (const auto &[what, count] : differences)
            std::printf("  %s %d\n", what.c_str(), count);
        for (auto &[name, man] : men)
            delete man.man;
        return steps && !wrong;
    }
};

int main(int argc, char **argv) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::puts("skipped: FSW_TEST_TH_INSTALL is not set");
        return 77;
    }
    verbose = argc > 1;
    std::setvbuf(stdout, nullptr, _IOLBF, 0);
    test::LevelSetup setup;
    std::string error;
    if (!setup.Begin(install, error) ||
            !setup.Load(std::filesystem::path(install) / "chapters" / (std::string(argc > 1 ? argv[1] : "BD_startbusdepot") + ".pak"), error)) {
        std::puts(error.c_str());
        return 1;
    }
    CRulesManager::Get().Setup();
    const std::vector<WLDSoldier> descs = People<WLDSoldier>(setup.world, "SLDR");
    CHECK(!descs.empty());
    if (argc > 2) {
        std::string head;
        std::getline(std::ifstream(argv[2]), head);
        if (head.find("CCivilian") != head.npos)
            CHECK((Recording<CCivilian, WLDCivilian>().Run(argv[2], People<WLDCivilian>(setup.world, "CIVL"))));
        else
            CHECK((Recording<CSoldier, WLDSoldier>().Run(argv[2], descs)));
        return failures != 0;
    }
    const uint32_t before = ZeroObject::GetGlobalCount();
    std::vector<CSoldier *> men;
    for (const WLDSoldier &desc : descs)
        men.push_back(Make(desc));
    int armed = 0;
    for (CSoldier *man : men) {
        man->Update(DT);
        CHECK(Sane(*man) && man->_pCog && man->_pCtHead && man->_pCtLeftHand && man->_pCtRightHand);
        armed += man->_pPrimaryWeapon != nullptr;
    }
    std::printf("%zu soldiers, %d armed\n", men.size(), armed);
    size_t chosen = 0;
    while (chosen < men.size() && !HasRoom(*men[chosen]))
        chosen++;
    if (chosen == men.size())
        for (chosen = 0; chosen + 1 < men.size() && !HasRoom(*men[chosen], false);)
            chosen++;
    for (CSoldier *each : men)
        each->_pPhysics->_bActive = each == men[chosen];  // nobody stands in his way
    CSoldier &man = *men[chosen];
    const ZeroVector3 room = man._CurPos;
    const float angle = man._CurAngle;
    const WLDSoldier &desc = descs[chosen];
    Save(man, desc);
    Postures(man, {IDLE_STD, IDLE_STD_SIGHT, IDLE_KNL, IDLE_KNL_SIGHT});
    Ways(man, {MOVE_RSH, MOVE_RSH_SIGHT, MOVE_WLK});
    Save(man, desc);
    Injury(man);
    Save(man, desc);
    Clips(*men[chosen ? 0 : 1]);
    for (CSoldier *each : men)
        delete each;
    CSoundEngine::_pInstance->UpdateSources(0.0f);
    const int left = int(ZeroObject::GetGlobalCount() - before);
    CSoldier::FreeTables();
    std::printf("%d objects left\n", left);
    CHECK(left < int(men.size()) * 2 + 40);  // the sound engine keeps sources, the world a dropped weapon
    Civilians(setup.world, room, angle);
    setup.Unload();
    std::printf("%d failures\n", failures);
    return failures != 0;
}
