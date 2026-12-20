#pragma once
// CSoldier's static animation tables (C:/FSW/FSW/Objects/Soldiers/CSoldier.cpp, SLES_531.14): CSoldier::InitTables
// 0x10be00 fills them once from the soldier AnimationSet (CSoldier::Init 0x11b288 calls it the first time a soldier
// is set up after a level load: the gp flag 0x70db58 that the level's data reload clears; the set is saved at
// 0x71034c). Every entry is a CSoldier::FindAnim 0x10ba50 result: the animation of that name in the set (or none)
// with flag 1 "blend in" / 2 "blend out" (CHuman::QueueAnim raises the node's in / out blend time to 2 for them).
//
// The PS2 statics and their shapes (for the trace tools; see notes/RE.md "soldiers"):
//   s_Stop 0x795880 [42 idle][15 move][6 dir][2 foot]     s_Transitions 0x79cea0 [42 from][42 to][6 turn]
//   s_LODBones 0x7a7400 bool[64]                          s_HeadTweaks 0x7a7440 [42]
//   s_Triggers 0x7a74e8 [42][24]                          s_Parents 0x7a84a8 int[42]
//   s_Transitions60 0x7a8550 [42][42]                     s_WeaponTweaks 0x7aa0e0 [42][3]
//   s_MoveWeaponTweaks 0x7aa2d8 [16]                      s_MoveHeadTweaks 0x7aa318 [16]
//   s_MoveWeaponTweaksV 0x7aa358 [15][2][2]               s_Shoot 0x7aa448 [42]
//   s_HoldTriggers 0x7aa4f0 [16]                          s_Move 0x7aa530 [15][2 foot]
//   s_Start 0x7aa5a8 [42][15][6][2]                       s_KnlAdjusts 0x7b1bc8 / s_StdAdjusts 0x7b1c18 [4][5]
//   s_IdleHitAnims 0x7b1c68 [42]                          s_MoveHitAnims 0x7b1d10 [16]
//   s_CornerFire 0x7b1d50 [4], s_CornerFireIdle 0x7b1d60 int[4]
//   s_MoveUp 0x7b1d70 / s_MoveDown 0x7b1de8 [15][2]       s_ShootRsh 0x7119f0
//   the move distances 0x711ee0 [15][2], the adjust distances 0x711f58 / 0x711fa8 [4][5]
//   s_iGun .. s_iIK 0x7119d8 .. 0x7119ec (bone indices), s_StdIdles 0x4f4c40 (42 names, CRC'd in place),
//   s_BodyAnims 0x711c90 (ZeroTree: animation name CRC -> the carried body's animation)
#include <cstdint>
#include <memory>
#include <vector>

#include "scene/anim.h"

namespace fsw::game {

// TIdlePosture (the names of s_StdIdles, the rule scripts' idle names)
enum IdlePosture : int {
    IDLE_NONE = -1,
    IDLE_STD = 0, IDLE_STD_SIGHT, IDLE_KNL, IDLE_KNL_SIGHT, IDLE_PRN,
    IDLE_KNL_SIGHT_SHIFT_L, IDLE_KNL_SIGHT_SHIFT_R, IDLE_STD_SIGHT_SHIFT_L, IDLE_STD_SIGHT_SHIFT_R,
    IDLE_KNL_SIGHT_OC, IDLE_KNL_SIGHT_OC_L, IDLE_KNL_SIGHT_OC_R, IDLE_STD_SIGHT_OC, IDLE_STD_SIGHT_OC_L,
    IDLE_STD_SIGHT_OC_R, IDLE_KNL_SIGHT_PIN, IDLE_STD_SIGHT_PIN, IDLE_STD_SIGHT_PIN_L, IDLE_STD_SIGHT_PIN_R,
    IDLE_KNL_PASS_L, IDLE_KNL_PASS_R, IDLE_STD_PASS_L, IDLE_STD_PASS_R, IDLE_KNL_CARRY, IDLE_STD_CARRY,
    IDLE_STD_TAGGED, IDLE_KNL_RPG, IDLE_KNL_SIGHT_RPG, IDLE_KNL_SIGHT_OC_RPG, IDLE_STD_RPG, IDLE_STD_SIGHT_RPG,
    IDLE_STD_SIGHT_OC_RPG, IDLE_GNR, IDLE_AID, IDLE_KNL_RADIO, IDLE_KNL_RADIO_LISTEN, IDLE_STD_RADIO,
    IDLE_STD_RADIO_LISTEN, IDLE_KNL_GPS, IDLE_FIX_MID, IDLE_STD_ATTN, IDLE_KNL_MORTAR,
    IDLE_COUNT
};
// TMovePosture (named after the animations InitTables puts in s_Move; MOVE_WLK / MOVE_RUN / MOVE_RSH are the
// behaviour scripts' names)
enum MovePosture : int {
    MOVE_WLK = 0, MOVE_RUN, MOVE_WLK_TAGGED, MOVE_CARRY_SLOW, MOVE_CARRY,
    MOVE_RSH60, MOVE_RSH90, MOVE_RSH120, MOVE_RSH180, MOVE_RSH240, MOVE_RSH270, MOVE_RSH300,
    MOVE_RSH, MOVE_RSH_LOW, MOVE_RSH_SLOW,
    MOVE_COUNT
};

struct AnimRef {
    const scene::Animation* anim = nullptr;
    uint8_t flags = 0;  // 1 blend in, 2 blend out
    explicit operator bool() const { return anim != nullptr; }
    bool operator==(const AnimRef& o) const { return anim == o.anim; }
    bool operator!=(const AnimRef& o) const { return anim != o.anim; }
};

struct SoldierTables {
    const scene::AnimationSet* set = nullptr;
    AnimRef stop[IDLE_COUNT][MOVE_COUNT][6][2];
    AnimRef transitions[IDLE_COUNT][IDLE_COUNT][6];
    AnimRef headTweaks[IDLE_COUNT];
    AnimRef triggers[IDLE_COUNT][24];
    int parents[IDLE_COUNT] = {};
    AnimRef transitions60[IDLE_COUNT][IDLE_COUNT];
    AnimRef weaponTweaks[IDLE_COUNT][3];
    AnimRef moveWeaponTweaks[16];
    AnimRef moveHeadTweaks[16];
    AnimRef moveWeaponTweaksV[MOVE_COUNT][2][2];
    AnimRef shoot[IDLE_COUNT];
    AnimRef holdTriggers[16];
    AnimRef move[MOVE_COUNT][2];
    AnimRef start[IDLE_COUNT][MOVE_COUNT][6][2];
    AnimRef knlAdjusts[4][5], stdAdjusts[4][5];
    AnimRef idleHitAnims[IDLE_COUNT];
    AnimRef moveHitAnims[16];
    AnimRef cornerFire[4];
    int cornerFireIdle[4] = {};
    AnimRef moveUp[MOVE_COUNT][2], moveDown[MOVE_COUNT][2];
    AnimRef shootRsh;
    // s_BodyAnims: the animation's name CRC -> the carried body's animation (null entries are in the tree too)
    struct BodyAnim {
        uint32_t nameCrc;
        const scene::Animation* body;
    };
    std::vector<BodyAnim> bodyAnims;
    const BodyAnim* FindBody(uint32_t nameCrc) const;
    // 0x711ee0: [i][0] the root's travel over s_Move[i][0], [i][1] from s_Move[i][0]'s start to s_Move[i][1]'s end
    float moveDist[MOVE_COUNT][2] = {};
    // 0x711f58 / 0x711fa8: the knl adjusts' root travel; the std adjusts' end measured from the knl adjust's start
    // (InitTables does that: kept)
    float knlAdjustDist[4][5] = {}, stdAdjustDist[4][5] = {};
    uint32_t stdIdles[IDLE_COUNT] = {};  // CalcStrCRC of the names (IDLE_STD ..)
    // bone indices in the set (CSoldier::FindBone: -1 when missing)
    int iGun = -1, iClav = -1, iShoulder = -1, iElbow = -1, iWrist = -1, iIK = -1;
    std::vector<bool> lodBones;  // s_LODBones: true = the bone takes its bind pose when the soldier is far
    int missingFlagged = 0;      // FindAnim names with flags that are not in the set (the original's entry would be
                                 // the bare flag bits: dereferenced, it would crash; none in the shipped data)
};

// CSoldier::InitTables for `set`; `training` = CSettings +0x1004 == s_TrainingCRC (the training level's tagged /
// attention animations)
std::unique_ptr<SoldierTables> BuildSoldierTables(const scene::AnimationSet& set, bool training);

// The level's tables (built by the first CSoldier::Init after SetSoldierTablesDirty: the gp flag the level's data
// reload clears)
const SoldierTables* GetSoldierTables(const scene::AnimationSet& set);
void SetSoldierTablesDirty();

}  // namespace fsw::game
