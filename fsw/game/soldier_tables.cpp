#include "game/soldier_tables.h"

#include <cmath>

#include "interface/crc.h"
#include "main/settings.h"

namespace fsw::game {

namespace {

const char* const kStdIdles[IDLE_COUNT] = {
    "IDLE_STD", "IDLE_STD_SIGHT", "IDLE_KNL", "IDLE_KNL_SIGHT", "IDLE_PRN", "IDLE_KNL_SIGHT_SHIFT_L",
    "IDLE_KNL_SIGHT_SHIFT_R", "IDLE_STD_SIGHT_SHIFT_L", "IDLE_STD_SIGHT_SHIFT_R", "IDLE_KNL_SIGHT_OC",
    "IDLE_KNL_SIGHT_OC_L", "IDLE_KNL_SIGHT_OC_R", "IDLE_STD_SIGHT_OC", "IDLE_STD_SIGHT_OC_L", "IDLE_STD_SIGHT_OC_R",
    "IDLE_KNL_SIGHT_PIN", "IDLE_STD_SIGHT_PIN", "IDLE_STD_SIGHT_PIN_L", "IDLE_STD_SIGHT_PIN_R", "IDLE_KNL_PASS_L",
    "IDLE_KNL_PASS_R", "IDLE_STD_PASS_L", "IDLE_STD_PASS_R", "IDLE_KNL_CARRY", "IDLE_STD_CARRY", "IDLE_STD_TAGGED",
    "IDLE_KNL_RPG", "IDLE_KNL_SIGHT_RPG", "IDLE_KNL_SIGHT_OC_RPG", "IDLE_STD_RPG", "IDLE_STD_SIGHT_RPG",
    "IDLE_STD_SIGHT_OC_RPG", "IDLE_GNR", "IDLE_AID", "IDLE_KNL_RADIO", "IDLE_KNL_RADIO_LISTEN", "IDLE_STD_RADIO",
    "IDLE_STD_RADIO_LISTEN", "IDLE_KNL_GPS", "IDLE_FIX_MID", "IDLE_STD_ATTN", "IDLE_KNL_MORTAR"};

// s_LODBones (InitTables: FindBone of each name -> true)
const char* const kLODBones[] = {
    "sld1_ct_rt_thumbA", "sld1_ct_rt_thumbB", "sld1_ct_rt_indexA", "sld1_ct_rt_indexB", "sld1_ct_rt_indexC",
    "sld1_ct_rt_ringA",  "sld1_ct_rt_ringB",  "sld1_ct_rt_ringC",  "sld1_ct_rt_toes_eff_root",
    "sld1_ct_lf_thumbA", "sld1_ct_lf_thumbB", "sld1_ct_lf_indexA", "sld1_ct_lf_indexB", "sld1_ct_lf_indexC",
    "sld1_ct_lf_ringA",  "sld1_ct_lf_ringB",  "sld1_ct_lf_ringC",  "sld1_ct_lf_toes_eff_root"};

// s_BodyAnims: InitTables inserts FindAnim("<name>_body") under CalcStrCRC("<name>"), then the names below with no
// body animation
const char* const kBodyAnims[] = {
    "sld1_carryKnl_idle", "sld1_carryKnl_toCarryStd", "sld1_carryStd_idle", "sld1_carryStd_toCarryKnl",
    "sld1_carryStd_toCarryStd_E", "sld1_carryStd_toCarryStd_SCCW", "sld1_carryStd_toCarryStd_SCW",
    "sld1_carryStd_toCarryStd_W", "sld1_carryStd_toWalkRt", "sld1_carryStd_turn", "sld1_carryWalkLf_toCarryStd",
    "sld1_carryWalkLf_trav_half", "sld1_carryWalkLf_trav_slow_half", "sld1_carryWalkRt_toCarryStd",
    "sld1_carryWalkRt_trav_half", "sld1_carryWalkRt_trav_slow_half", "sld1_carryKnl_toCarrySecure"};
const char* const kNoBodyAnims[] = {"sld1_aid_toCarryKnl", "sld1_aid_death_toSecure", "sld1_aid_lives_toSecure",
                                    "sld1_carrySecure_flip"};

float Dist(const scene::Vec3& a, const scene::Vec3& b) {
    const float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}

std::unique_ptr<SoldierTables> gTables;
bool gDirty = true;

}  // namespace

const SoldierTables::BodyAnim* SoldierTables::FindBody(uint32_t nameCrc) const {
    for (const BodyAnim& b : bodyAnims)
        if (b.nameCrc == nameCrc) return &b;
    return nullptr;
}

std::unique_ptr<SoldierTables> BuildSoldierTables(const scene::AnimationSet& set, bool training) {
    auto tp = std::make_unique<SoldierTables>();
    SoldierTables& T = *tp;
    T.set = &set;
    auto Find = [&](const char* name, int flags = 0) {
        AnimRef r;
        const int i = set.Find(CalcStrCRC(name));
        if (i >= 0) r.anim = &set.anims[size_t(i)];
        r.flags = uint8_t(flags);
        if (!r.anim && flags) ++T.missingFlagged;
        return r;
    };
    auto FindBone = [&](const char* name) {
        const uint32_t crc = CalcStrCRC(name);
        for (size_t i = 0; i < set.bones.size(); ++i)
            if (set.bones[i].nameCrc == crc) return int(i);
        return -1;
    };
    T.iGun = FindBone("sld1_ac_gun_joint");
    T.iClav = FindBone("sld1_ct_lf_clav");
    T.iShoulder = FindBone("sld1_ct_lf_humerus_root");
    T.iElbow = FindBone("sld1_ct_lf_ulna");
    T.iWrist = FindBone("sld1_ct_lf_wrist_eff");
    T.iIK = FindBone("sld1_lf_wrist_IK");
    T.lodBones.assign(set.bones.size(), false);
    for (const char* n : kLODBones) {
        const int b = FindBone(n);
        if (b >= 0) T.lodBones[size_t(b)] = true;
    }
#include "game/soldier_tables.inc"
    // The cursor measures the toss offset from these clips on entry (TossOffset).
    for (const char* n : kBodyAnims) {
        std::string body = std::string(n) + "_body";
        T.bodyAnims.push_back({CalcStrCRC(n), Find(body.c_str()).anim});
    }
    for (const char* n : kNoBodyAnims) T.bodyAnims.push_back({CalcStrCRC(n), nullptr});
    for (int i = 0; i < IDLE_COUNT; ++i) T.stdIdles[i] = CalcStrCRC(kStdIdles[i]);
    // the move distances (s_Move[2], the tagged walk, is skipped: it is set only on the training level)
    for (int i = 0; i < MOVE_COUNT; ++i) {
        if (i == MOVE_WLK_TAGGED || !T.move[i][0] || !T.move[i][1]) continue;
        const scene::AnimTrack& a = T.move[i][0].anim->tracks[0];
        const scene::AnimTrack& b = T.move[i][1].anim->tracks[0];
        T.moveDist[i][0] = Dist(scene::TrackPosition(a, 1.0f), scene::TrackPosition(a, 0.0f));
        T.moveDist[i][1] = Dist(scene::TrackPosition(b, 1.0f), scene::TrackPosition(a, 0.0f));
    }
    for (int d = 0; d < 4; ++d)
        for (int k = 0; k < 5; ++k) {
            if (!T.knlAdjusts[d][k] || !T.stdAdjusts[d][k]) continue;
            const scene::AnimTrack& a = T.knlAdjusts[d][k].anim->tracks[0];
            const scene::AnimTrack& b = T.stdAdjusts[d][k].anim->tracks[0];
            T.knlAdjustDist[d][k] = Dist(scene::TrackPosition(a, 1.0f), scene::TrackPosition(a, 0.0f));
            T.stdAdjustDist[d][k] = Dist(scene::TrackPosition(b, 1.0f), scene::TrackPosition(a, 0.0f));
        }
    return tp;
}

const SoldierTables* GetSoldierTables(const scene::AnimationSet& set) {
    if (gDirty || !gTables) {
        CSettings* s = CSettings::Get();
        gTables = BuildSoldierTables(set, s && s->levelCRC == CSettings::s_TrainingCRC);
        gDirty = false;
    }
    return gTables.get();
}

void SetSoldierTablesDirty() { gDirty = true; }

}  // namespace fsw::game
