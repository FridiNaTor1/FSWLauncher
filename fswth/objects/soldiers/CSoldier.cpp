#include "fswth/objects/soldiers/CSoldier.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <type_traits>

#include "fswth/ai/CAIGesticulator.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamClimbStairsAction.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/vo/CAIVOBucket.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/effects/CDeadGuy.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/CHUDCompass.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroSphere.h"
#include "fswth/libraries/zero/ZeroSurface.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CBulletManager.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CRulesCache.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/havok/CRagdollSkeleton.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/objects/soldiers/CDownPoseManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/human_parts.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/objects/vehicles/CVehicleEffects.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/physics/CPhysWorld.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"
#include "fswth/runtime/unported.h"

namespace fswth {

TDamageState CSoldier::s_DmgState[5][10];
int CSoldier::s_iCog;
static const float CARRY_BLEND_TIME = 0.25f;
static const float SPEED_X_BODY = 2.0f;
static const float SPEED_Y_BODY = 2.0f;
static const float ACCEL_BODY = 10.0f;
static const float SPEED_Y_HEAD = 2.0f;
static const float ACCEL_HEAD = 10.0f;
static const float TURN_SPEED = 6.0f;
static float SIGHT_BLEND = 2.0f;
static float ANIM_LOD_DISTANCE = 5.0f;
static float MIN_MOVING_TIME_SCALE = 0.6f;
static CRC DEBUGID = CRC(0x89279b93);
ZeroTree<CAnimation *,CRC> CSoldier::s_BodyAnims;
ZeroTree<CRC,CRC> CSoldier::s_BodyCinAnims;
float CSoldier::s_AdjustAngles[6] = {0.0f, 1.5707964f, -1.5707964f, 3.1415927f, 0.0f, 0.0f};
static CSoldier *g_This;
int CSoldier::s_iIK;
int CSoldier::s_iWrist;
int CSoldier::s_iElbow;
int CSoldier::s_iShoulder;
int CSoldier::s_iClav;
int CSoldier::s_iGun;
bool CSoldier::s_LODBones[64];
CAnimation *CSoldier::s_CornerRecover[4][5];
TIdlePosture CSoldier::s_CornerFireIdle[4] = {IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD};
CAnimation *CSoldier::s_CornerFire[4];
CAnimation *CSoldier::s_MoveHitAnims[16];
CAnimation *CSoldier::s_IdleHitAnims[42];
CAnimation *CSoldier::s_StdAdjusts[4][5];
CAnimation *CSoldier::s_KnlAdjusts[4][5];
CAnimation *CSoldier::s_MoveDown[16][2];
CAnimation *CSoldier::s_MoveUp[16][2];
CAnimation *CSoldier::s_Move[16][2];
CAnimation *(*CSoldier::s_Stop[42])[16][6][2];
CAnimation *CSoldier::s_StopStdCarry[16][6][2];
CAnimation *CSoldier::s_StopDrag[16][6][2];
CAnimation *CSoldier::s_StopStdSight[16][6][2];
CAnimation *CSoldier::s_StopKnlSight[16][6][2];
CAnimation *CSoldier::s_StopStd[16][6][2];
CAnimation *CSoldier::s_StopKnl[16][6][2];
CAnimation *(*CSoldier::s_Start[42])[16][6][2];
CAnimation *CSoldier::s_StartDummy[16][6][2];
CAnimation *CSoldier::s_StartStdTagged[16][6][2];
CAnimation *CSoldier::s_StartStdCarry[16][6][2];
CAnimation *CSoldier::s_StartDrag[16][6][2];
CAnimation *CSoldier::s_StartStdSight[16][6][2];
CAnimation *CSoldier::s_StartKnlSight[16][6][2];
CAnimation *CSoldier::s_StartStd[16][6][2];
CAnimation *CSoldier::s_StartKnl[16][6][2];
CAnimation *CSoldier::s_HoldTriggers[16];
CAnimation *CSoldier::s_ShootRsh;
CAnimation *CSoldier::s_Shoot[42];
CAnimation *CSoldier::s_Triggers[42][43];
TIdlePosture CSoldier::s_TriggerParents[42] = {IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD};
CAnimation *CSoldier::s_Transitions60[42][42];
CAnimation *CSoldier::s_MoveHeadTweaks[16];
CAnimation *CSoldier::s_MoveWeaponTweaksV[16][2][2];
CAnimation *CSoldier::s_MoveWeaponTweaks[16];
CAnimation *CSoldier::s_HeadTweaks[42];
CAnimation *CSoldier::s_WeaponTweaks[42][3];
CAnimation *(*CSoldier::s_Transitions[42][42])[6];
CAnimation *CSoldier::s_TransDummy[6];
TIdlePosture CSoldier::s_Parents[42] = {IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD,
        IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD};
static AnimationSet *g_Animations;
static bool USE_DEBUGID;
bool CSoldier::s_bTblInit;
const ZeroRttiInfo CSoldier::rtti("CSoldier");
const int CSoldier::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CSoldier::LoadSaveCreateInstance,
        "CSoldier");
ZeroVector3 CSoldier::s_GrenadePos[4][2] = {{ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f)},
        {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f)}, {ZeroVector3(0.0f, 0.0f, 0.0f),
        ZeroVector3(0.0f, 0.0f, 0.0f)}, {ZeroVector3(0.0f, 0.0f, 0.0f), ZeroVector3(0.0f, 0.0f, 0.0f)}};
CRC CSoldier::s_StdIdles[42] = {
        CRC("IDLE_STD"), CRC("IDLE_STD_SIGHT"), CRC("IDLE_KNL"), CRC("IDLE_KNL_SIGHT"), CRC("IDLE_KNL_SIGHT_SHIFT_L"),
        CRC("IDLE_KNL_SIGHT_SHIFT_R"), CRC("IDLE_STD_SIGHT_SHIFT_L"), CRC("IDLE_STD_SIGHT_SHIFT_R"),
        CRC("IDLE_KNL_SIGHT_OC"), CRC("IDLE_KNL_SIGHT_OC_L"), CRC("IDLE_KNL_SIGHT_OC_R"), CRC("IDLE_STD_SIGHT_OC"),
        CRC("IDLE_STD_SIGHT_OC_L"), CRC("IDLE_STD_SIGHT_OC_R"), CRC("IDLE_KNL_SIGHT_PIN"), CRC("IDLE_STD_SIGHT_PIN"),
        CRC("IDLE_STD_SIGHT_PIN_L"), CRC("IDLE_STD_SIGHT_PIN_R"), CRC("IDLE_KNL_PASS_L"), CRC("IDLE_KNL_PASS_R"),
        CRC("IDLE_STD_PASS_L"), CRC("IDLE_STD_PASS_R"), CRC("IDLE_RECOVER"), CRC("IDLE_KNL_CARRY"),
        CRC("IDLE_STD_CARRY"), CRC("IDLE_STD_TAGGED"), CRC("IDLE_GNR"), CRC("IDLE_GNR_HUMVEE"),
        CRC("IDLE_GNR_HUMVEE_OC"), CRC("IDLE_GNR_HUMVEE_ROT_L"), CRC("IDLE_GNR_HUMVEE_ROT_R"), CRC("IDLE_AID"),
        CRC("IDLE_KNL_RADIO"), CRC("IDLE_KNL_RADIO_LISTEN"), CRC("IDLE_STD_RADIO"), CRC("IDLE_STD_RADIO_LISTEN"),
        CRC("IDLE_KNL_MAP"), CRC("IDLE_FIX_MID"), CRC("IDLE_STD_ATTN"), CRC("IDLE_KNL_MORTAR"), CRC("IDLE_DRAG"),
        CRC("IDLE_WND"),
};
float CSoldier::s_TurnAngles[6] = {0.0f, -0.08726647f, 1.5707964f, -1.5707964f, 3.1415927f, -3.1415927f};
float CSoldier::s_MoveAngles[16] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0471976f, -1.5707964f, -2.0943952f, 3.1415927f,
        2.0943952f, 1.5707964f, 1.0471976f, 0.0f, 0.0f, 0.0f, 3.1415927f};

static ZeroVector3 ToVector3(const ZeroVector4 &v) {
    return ZeroVector3(v.x, v.y, v.z);
}

template <class T>
static void ReleaseObject(T *&pObject) {
    if (pObject)
        pObject->Release();
    pObject = nullptr;
}

static CSoldier *SoldierOf(const CCore *pCore) {
    CAISoldier *pAISoldier = pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    return pAISoldier && pAISoldier->_pSoldier ? pAISoldier->_pSoldier->GetSoldier() : nullptr;
}

// The postures with the weapon up and down of the same stance
static TIdlePosture Unsighted(TIdlePosture idle) {
    return idle == IDLE_STD_SIGHT ? IDLE_STD : idle == IDLE_KNL_SIGHT ? IDLE_KNL : idle;
}

static TIdlePosture Sighted(TIdlePosture idle) {
    return idle == IDLE_STD ? IDLE_STD_SIGHT : idle == IDLE_KNL ? IDLE_KNL_SIGHT : idle;
}

static bool IsRadio(TIdlePosture idle) {
    return idle == IDLE_KNL_RADIO || idle == IDLE_STD_RADIO;
}

// The row of the start and stop tables of a way of moving
static TMovePosture MoveRow(TMovePosture move) {
    if (move >= MOVE_RSH_SIGHT && move <= MOVE_RSH_SLOW)
        return MOVE_RSH_SIGHT;
    return move == MOVE_WLK_CARRY ? MOVE_RSH_CARRY : move;
}

// The stance of an idle: that of its parent, over the radio's
static TIdlePosture Stance(TIdlePosture idle) {
    if (idle < SLD_IDLE_SECONDARY)
        return idle;
    idle = CSoldier::s_Parents[idle];
    return IsRadio(idle) ? CSoldier::s_Parents[idle] : idle;
}

static float TravelOf(const CAnimation *anim) {
    return anim ? anim->_RootTravelLen : 0.0f;
}

CAnimation *CSoldier::FindAnim(CRC name, bool inBlend, bool outBlend) {
    // The two lowest bits of the tables' pointers tell QueueAnim that the animation blends in and out
    uintptr_t anim = 0;
    for (int i = 0; i < g_Animations->_AnimCount; i++)
        if (g_Animations->_pAnimations[i]._NameCRC == name) {
            anim = reinterpret_cast<uintptr_t>(&g_Animations->_pAnimations[i]);
            break;
        }
    return reinterpret_cast<CAnimation *>(anim | (inBlend ? 1 : 0) | (outBlend ? 2 : 0));
}

void CSoldier::AddTransition(TIdlePosture src, TIdlePosture dst, CHuman::TTurn turn, CRC name, bool inBlend, bool outBlend) {
    auto *&pBlock = s_Transitions[src][dst];
    if (pBlock == &s_TransDummy)
        pBlock = reinterpret_cast<CAnimation *(*)[6]>(new CAnimation *[6]());
    (*pBlock)[turn] = FindAnim(name, inBlend, outBlend);
}

CAnimation *CSoldier::FindLoadAnimation(CRC name) {
    if (CAnimation *anim = g_Animations->Find(name))
        return anim;
    CCinematicData *pData = CCinematicData::Find(_cCinematicAnimSet);
    return pData ? pData->_SoldierAnims.Find(name) : nullptr;
}

int CSoldier::FindBone(const char *name) {
    return FindBone(CRC(name));
}

int CSoldier::FindBone(CRC key) {
    for (int i = 0; i < g_Animations->_BoneCount; i++)
        if (g_Animations->_pBones[i]._Name == key)
            return i;
    return -1;
}

ZeroVector3 CSoldier::GetGrenadePos(CAnimation *anim, const char *joint, ZeroVector3 offset) {
    g_AnimCache.UnpackAnim(anim);
    const float time = anim->GetEventTime(CRC("Grenade_Toss"));
    if (time < 0.0f)
        return ZeroVector3(0.0f, 0.0f, 0.0f);
    ZeroMatrix m = GetIdentityMatrix();
    m.posit___ = ZeroVector4(offset, 1.0f);
    for (const ZeroBaseNode *pNode = g_This->Find(CRC(joint)); pNode; pNode = pNode->parent) {
        const int i = FindBone(pNode->id);
        if (i <= 0)  // up to the root; a joint that is no bone would be the track before the first
            break;
        const CAnimTrack *track = anim->Get(i);
        const CAnimBone &bone = g_Animations->_pBones[i];
        m = m * ZeroMatrix(track->GetRotation(time, &bone._DefRot),
                        ZeroVector4(track->GetPosition(time, &bone._DefPos), 1.0f));
    }
    return ToVector3(m.posit___);
}

ZeroMatrix CSoldier::GetAnimatedBoneMatrix(CAnimation *pAnim, CRC crcJoint, float fTime) {
    ZeroMatrix m = GetIdentityMatrix();
    if (fTime < 0.0f)
        return m;
    g_AnimCache.UnpackAnim(pAnim);
    for (const ZeroBaseNode *pNode = Find(crcJoint); pNode; pNode = pNode->parent) {
        const int i = FindBone(pNode->id);
        if (i < 0)
            break;
        const CAnimTrack *track = pAnim->Get(i);
        const CAnimBone &bone = g_Animations->_pBones[i];
        m = m * ZeroMatrix(track->GetRotation(fTime, &bone._DefRot),
                        ZeroVector4(track->GetPosition(fTime, &bone._DefPos), 1.0f));
    }
    return m;
}

void CSoldier::InitTables() {
    s_iGun = FindBone("sld1_ac_gun_joint");
    s_iClav = FindBone("sld1_ct_lf_clav");
    s_iShoulder = FindBone("sld1_ct_lf_humerus_root");
    s_iElbow = FindBone("sld1_ct_lf_ulna");
    s_iWrist = FindBone("sld1_ct_lf_wrist_eff");
    s_iIK = FindBone("sld1_lf_wrist_IK");
    std::fill(std::begin(s_LODBones), std::end(s_LODBones), false);
    for (const char *name : {"sld1_ct_rt_thumbA", "sld1_ct_rt_thumbB", "sld1_ct_rt_indexA", "sld1_ct_rt_indexB", "sld1_ct_rt_indexC",
            "sld1_ct_rt_ringA", "sld1_ct_rt_ringB", "sld1_ct_rt_ringC", "sld1_ct_rt_toes_eff_root",
            "sld1_ct_lf_thumbA", "sld1_ct_lf_thumbB", "sld1_ct_lf_indexA", "sld1_ct_lf_indexB", "sld1_ct_lf_indexC",
            "sld1_ct_lf_ringA", "sld1_ct_lf_ringB", "sld1_ct_lf_ringC", "sld1_ct_lf_toes_eff_root"})
        s_LODBones[FindBone(name)] = true;

    static constexpr TIdlePosture aParents[][2] = {
            {IDLE_KNL, IDLE_NONE}, {IDLE_KNL_SIGHT, IDLE_NONE}, {IDLE_STD, IDLE_NONE}, {IDLE_STD_SIGHT, IDLE_NONE},
            {IDLE_KNL_CARRY, IDLE_NONE}, {IDLE_GNR_HUMVEE_OC, IDLE_GNR_HUMVEE},
            {IDLE_GNR_HUMVEE_ROT_L, IDLE_GNR_HUMVEE}, {IDLE_GNR_HUMVEE_ROT_R, IDLE_GNR_HUMVEE},
            {IDLE_KNL_PASS_L, IDLE_KNL}, {IDLE_KNL_PASS_R, IDLE_KNL}, {IDLE_AID, IDLE_KNL},
            {IDLE_KNL_RADIO, IDLE_KNL}, {IDLE_KNL_MAP, IDLE_KNL}, {IDLE_KNL_MORTAR, IDLE_KNL}, {IDLE_DRAG, IDLE_KNL},
            {IDLE_KNL_SIGHT_SHIFT_L, IDLE_KNL_SIGHT}, {IDLE_KNL_SIGHT_SHIFT_R, IDLE_KNL_SIGHT},
            {IDLE_STD_SIGHT_SHIFT_L, IDLE_STD_SIGHT}, {IDLE_STD_SIGHT_SHIFT_R, IDLE_STD_SIGHT},
            {IDLE_KNL_SIGHT_OC, IDLE_KNL_SIGHT}, {IDLE_KNL_SIGHT_OC_L, IDLE_KNL_SIGHT},
            {IDLE_KNL_SIGHT_OC_R, IDLE_KNL_SIGHT}, {IDLE_STD_SIGHT_OC, IDLE_STD_SIGHT},
            {IDLE_STD_SIGHT_OC_L, IDLE_STD_SIGHT}, {IDLE_STD_SIGHT_OC_R, IDLE_STD_SIGHT},
            {IDLE_KNL_SIGHT_PIN, IDLE_KNL_SIGHT}, {IDLE_STD_SIGHT_PIN, IDLE_STD_SIGHT},
            {IDLE_STD_SIGHT_PIN_L, IDLE_STD_SIGHT}, {IDLE_STD_SIGHT_PIN_R, IDLE_STD_SIGHT},
            {IDLE_STD_PASS_L, IDLE_STD}, {IDLE_STD_PASS_R, IDLE_STD}, {IDLE_STD_CARRY, IDLE_KNL_CARRY},
            {IDLE_STD_TAGGED, IDLE_STD}, {IDLE_GNR, IDLE_STD}, {IDLE_GNR_HUMVEE, IDLE_STD_SIGHT},
            {IDLE_KNL_RADIO_LISTEN, IDLE_KNL_RADIO}, {IDLE_STD_RADIO, IDLE_STD},
            {IDLE_STD_RADIO_LISTEN, IDLE_STD_RADIO}, {IDLE_FIX_MID, IDLE_STD}, {IDLE_STD_ATTN, IDLE_STD},
            {IDLE_RECOVER, IDLE_KNL_SIGHT}, {IDLE_WND, IDLE_STD_SIGHT},
    };
    for (const auto &parent : aParents)
        s_Parents[parent[0]] = parent[1];

    std::fill(std::begin(s_Start), std::end(s_Start), &s_StartDummy);
    std::fill(std::begin(s_Stop), std::end(s_Stop), &s_StartDummy);
    for (auto &row : s_Transitions)
        for (auto *&pBlock : row)
            pBlock = &s_TransDummy;
    s_Start[IDLE_KNL] = &s_StartKnl;
    s_Start[IDLE_STD] = &s_StartStd;
    s_Start[IDLE_KNL_SIGHT] = &s_StartKnlSight;
    s_Start[IDLE_STD_SIGHT] = &s_StartStdSight;
    s_Start[IDLE_DRAG] = &s_StartDrag;
    s_Start[IDLE_STD_CARRY] = &s_StartStdCarry;
    s_Start[IDLE_STD_TAGGED] = &s_StartStdTagged;
    s_Stop[IDLE_KNL] = &s_StopKnl;
    s_Stop[IDLE_STD] = &s_StopStd;
    s_Stop[IDLE_KNL_SIGHT] = &s_StopKnlSight;
    s_Stop[IDLE_STD_SIGHT] = &s_StopStdSight;
    s_Stop[IDLE_DRAG] = &s_StopDrag;
    s_Stop[IDLE_STD_CARRY] = &s_StopStdCarry;

    struct TransitionName {
        TIdlePosture src, dst;
        CHuman::TTurn turn;
        CRC name;
    };
    static constexpr TransitionName aTransitions[] = {
            {IDLE_KNL, IDLE_KNL, TURN_NONE, CRC("sld1_knl_idle0")},
            {IDLE_KNL, IDLE_KNL, TURN_NONE, CRC("sld1_knl_idle0")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_knlSight_idle0")},
            {IDLE_STD, IDLE_STD, TURN_NONE, CRC("sld1_std_idle0")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_stdSight_idle0")},
            {IDLE_KNL_SIGHT_SHIFT_L, IDLE_KNL_SIGHT_SHIFT_L, TURN_NONE, CRC("sld1_knlSightShiftLf_idle0")},
            {IDLE_KNL_SIGHT_SHIFT_R, IDLE_KNL_SIGHT_SHIFT_R, TURN_NONE, CRC("sld1_knlSightShiftRt_idle0")},
            {IDLE_STD_SIGHT_SHIFT_L, IDLE_STD_SIGHT_SHIFT_L, TURN_NONE, CRC("sld1_stdSightShiftLf_idle0")},
            {IDLE_STD_SIGHT_SHIFT_R, IDLE_STD_SIGHT_SHIFT_R, TURN_NONE, CRC("sld1_stdSightShiftRt_idle0")},
            {IDLE_KNL_SIGHT_OC, IDLE_KNL_SIGHT_OC, TURN_NONE, CRC("sld1_OC_Low_idle")},
            {IDLE_KNL_SIGHT_OC_L, IDLE_KNL_SIGHT_OC_L, TURN_NONE, CRC("sld1_knlSightOC_LF_idle0")},
            {IDLE_KNL_SIGHT_OC_R, IDLE_KNL_SIGHT_OC_R, TURN_NONE, CRC("sld1_knlSightOC_RT_idle0")},
            {IDLE_STD_SIGHT_OC, IDLE_STD_SIGHT_OC, TURN_NONE, CRC("sld1_OC_Med_idle")},
            {IDLE_STD_SIGHT_OC_L, IDLE_STD_SIGHT_OC_L, TURN_NONE, CRC("sld1_stdSightOC_LF_idle0")},
            {IDLE_STD_SIGHT_OC_R, IDLE_STD_SIGHT_OC_R, TURN_NONE, CRC("sld1_stdSightOC_RT_idle0")},
            {IDLE_KNL_SIGHT_PIN, IDLE_KNL_SIGHT_PIN, TURN_NONE, CRC("sld1_Pin_Low_idle")},
            {IDLE_STD_SIGHT_PIN, IDLE_STD_SIGHT_PIN, TURN_NONE, CRC("sld1_Pin_Med_idle")},
            {IDLE_STD_SIGHT_PIN_L, IDLE_STD_SIGHT_PIN_L, TURN_NONE, CRC("sld1_stdSightPin_LF_idle")},
            {IDLE_STD_SIGHT_PIN_R, IDLE_STD_SIGHT_PIN_R, TURN_NONE, CRC("sld1_stdSightPin_RT_idle")},
            {IDLE_KNL_PASS_L, IDLE_KNL_PASS_L, TURN_NONE, CRC("sld1_knlPassLf_idle")},
            {IDLE_KNL_PASS_R, IDLE_KNL_PASS_R, TURN_NONE, CRC("sld1_knlPassRt_idle")},
            {IDLE_STD_PASS_L, IDLE_STD_PASS_L, TURN_NONE, CRC("sld1_stdPassLf_idle")},
            {IDLE_STD_PASS_R, IDLE_STD_PASS_R, TURN_NONE, CRC("sld1_stdPassRt_idle")},
            {IDLE_KNL_CARRY, IDLE_KNL_CARRY, TURN_NONE, CRC("sld1_carryKnl_idle")},
            {IDLE_STD_CARRY, IDLE_STD_CARRY, TURN_NONE, CRC("sld1_carryStd_idle")},
            {IDLE_GNR, IDLE_GNR, TURN_NONE, CRC("sld1_gnr_idle0")},
            {IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE, TURN_NONE, CRC("sld1_humGun_idle")},
            {IDLE_GNR_HUMVEE_OC, IDLE_GNR_HUMVEE_OC, TURN_NONE, CRC("sld1_humDuck_idle")},
            {IDLE_GNR_HUMVEE_ROT_L, IDLE_GNR_HUMVEE_ROT_L, TURN_NONE, CRC("sld1_humRotateL_idle")},
            {IDLE_GNR_HUMVEE_ROT_R, IDLE_GNR_HUMVEE_ROT_R, TURN_NONE, CRC("sld1_humRotateR_idle")},
            {IDLE_AID, IDLE_AID, TURN_NONE, CRC("sld1_knlAid_idle1")},
            {IDLE_KNL_RADIO, IDLE_KNL_RADIO, TURN_NONE, CRC("sld1_knlRadio_idle0")},
            {IDLE_KNL_RADIO_LISTEN, IDLE_KNL_RADIO_LISTEN, TURN_NONE, CRC("sld1_knlRadio_idle_listen")},
            {IDLE_STD_RADIO, IDLE_STD_RADIO, TURN_NONE, CRC("sld1_stdRadio_idle0")},
            {IDLE_STD_RADIO_LISTEN, IDLE_STD_RADIO_LISTEN, TURN_NONE, CRC("sld1_stdRadio_idle_listen")},
            {IDLE_KNL_MAP, IDLE_KNL_MAP, TURN_NONE, CRC("sld1_map_idle")},
            {IDLE_FIX_MID, IDLE_FIX_MID, TURN_NONE, CRC("sld1_repairMid_idle")},
            {IDLE_RECOVER, IDLE_RECOVER, TURN_NONE, CRC("sld1_Rec_S_Idle")},
            {IDLE_DRAG, IDLE_DRAG, TURN_NONE, CRC("sld1_OMD_idle0")},
            {IDLE_WND, IDLE_WND, TURN_NONE, CRC("sld1_wf45_idle")},
            {IDLE_KNL, IDLE_KNL, TURN_0, CRC("sld1_knl_turn")},
            {IDLE_KNL, IDLE_KNL, TURN_90L, CRC("sld1_knl_toKnl_W")},
            {IDLE_KNL, IDLE_KNL, TURN_90R, CRC("sld1_knl_toKnl_E")},
            {IDLE_KNL, IDLE_KNL, TURN_180L, CRC("sld1_knl_toKnl_S_CCW")},
            {IDLE_KNL, IDLE_KNL, TURN_180R, CRC("sld1_knl_toKnl_S_CW")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, TURN_0, CRC("sld1_knlSight_turn")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, TURN_90L, CRC("sld1_knlSight_toKnlSight_W")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, TURN_90R, CRC("sld1_knlSight_toKnlSight_E")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, TURN_180L, CRC("sld1_knlSight_toKnlSight_S_CCW")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, TURN_180R, CRC("sld1_knlSight_toKnlSight_S_CW")},
            {IDLE_STD, IDLE_STD, TURN_0, CRC("sld1_std_turn")},
            {IDLE_STD, IDLE_STD, TURN_90L, CRC("sld1_std_toStd_W")},
            {IDLE_STD, IDLE_STD, TURN_90R, CRC("sld1_std_toStd_E")},
            {IDLE_STD, IDLE_STD, TURN_180L, CRC("sld1_std_toStd_S_CCW")},
            {IDLE_STD, IDLE_STD, TURN_180R, CRC("sld1_std_toStd_S_CW")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT, TURN_0, CRC("sld1_stdSight_turn")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT, TURN_90L, CRC("sld1_stdSight_toStdSight_W")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT, TURN_90R, CRC("sld1_stdSight_toStdSight_E")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT, TURN_180L, CRC("sld1_stdSight_toStdSight_S_CCW")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT, TURN_180R, CRC("sld1_stdSight_toStdSight_S_CW")},
            {IDLE_STD_CARRY, IDLE_STD_CARRY, TURN_0, CRC("sld1_carryStd_turn")},
            {IDLE_STD_CARRY, IDLE_STD_CARRY, TURN_90L, CRC("sld1_carryStd_toCarryStd_W")},
            {IDLE_STD_CARRY, IDLE_STD_CARRY, TURN_90R, CRC("sld1_carryStd_toCarryStd_E")},
            {IDLE_STD_CARRY, IDLE_STD_CARRY, TURN_180L, CRC("sld1_carryStd_toCarryStd_SCCW")},
            {IDLE_STD_CARRY, IDLE_STD_CARRY, TURN_180R, CRC("sld1_carryStd_toCarryStd_SCW")},
            {IDLE_KNL, IDLE_STD, TURN_NONE, CRC("sld1_knl_toStd_N")},
            {IDLE_KNL, IDLE_STD, TURN_0, CRC("sld1_knl_toStd_N")},
            {IDLE_KNL, IDLE_STD, TURN_90L, CRC("sld1_knl_toStd_W")},
            {IDLE_KNL, IDLE_STD, TURN_90R, CRC("sld1_knl_toStd_E")},
            {IDLE_KNL, IDLE_STD, TURN_180L, CRC("sld1_knl_toStd_S_CCW")},
            {IDLE_KNL, IDLE_STD, TURN_180R, CRC("sld1_knl_toStd_S_CW")},
            {IDLE_STD, IDLE_KNL, TURN_NONE, CRC("sld1_std_toKnl_N")},
            {IDLE_STD, IDLE_KNL, TURN_0, CRC("sld1_std_toKnl_N")},
            {IDLE_STD, IDLE_KNL, TURN_90L, CRC("sld1_std_toKnl_W")},
            {IDLE_STD, IDLE_KNL, TURN_90R, CRC("sld1_std_toKnl_E")},
            {IDLE_STD, IDLE_KNL, TURN_180L, CRC("sld1_std_toKnl_S_CCW")},
            {IDLE_STD, IDLE_KNL, TURN_180R, CRC("sld1_std_toKnl_S_CW")},
            {IDLE_KNL_CARRY, IDLE_STD_CARRY, TURN_NONE, CRC("sld1_carryKnl_toCarryStd")},
            {IDLE_STD_CARRY, IDLE_KNL_CARRY, TURN_NONE, CRC("sld1_carryStd_toCarryKnl")},
            {IDLE_KNL, IDLE_KNL_PASS_L, TURN_NONE, CRC("sld1_knl_toKnlPassLf")},
            {IDLE_KNL, IDLE_KNL_PASS_R, TURN_NONE, CRC("sld1_knl_toKnlPassRt")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT_SHIFT_L, TURN_NONE, CRC("sld1_knlSight_toKnlSightShiftLf")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT_SHIFT_R, TURN_NONE, CRC("sld1_knlSight_toKnlSightShiftRt")},
            {IDLE_KNL_PASS_L, IDLE_KNL, TURN_NONE, CRC("sld1_knlPassLf_toKnl")},
            {IDLE_KNL_PASS_R, IDLE_KNL, TURN_NONE, CRC("sld1_knlPassRt_toKnl")},
            {IDLE_KNL_SIGHT_SHIFT_L, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_knlSightShiftLf_toKnlSight")},
            {IDLE_KNL_SIGHT_SHIFT_R, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_knlSightShiftRt_toKnlSight")},
            {IDLE_STD, IDLE_STD_PASS_L, TURN_NONE, CRC("sld1_std_toStdPassLf")},
            {IDLE_STD, IDLE_STD_PASS_R, TURN_NONE, CRC("sld1_std_toStdPassRt")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_SHIFT_L, TURN_NONE, CRC("sld1_stdSight_toStdSightShiftLf")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_SHIFT_R, TURN_NONE, CRC("sld1_stdSight_toStdSightShiftRt")},
            {IDLE_STD_PASS_L, IDLE_STD, TURN_NONE, CRC("sld1_stdPassLf_toStd")},
            {IDLE_STD_PASS_R, IDLE_STD, TURN_NONE, CRC("sld1_stdPassRt_toStd")},
            {IDLE_STD_SIGHT_SHIFT_L, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_stdSightShiftLf_toStdSight")},
            {IDLE_STD_SIGHT_SHIFT_R, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_stdSightShiftRt_toStdSight")},
            {IDLE_STD, IDLE_GNR, TURN_NONE, CRC("sld1_std_toGnr")},
            {IDLE_GNR, IDLE_STD, TURN_NONE, CRC("sld1_gnr_toStd")},
            {IDLE_KNL, IDLE_AID, TURN_NONE, CRC("sld1_knl_toKnlAid")},
            {IDLE_AID, IDLE_KNL, TURN_NONE, CRC("sld1_knlAid_toKnl")},
            {IDLE_KNL, IDLE_KNL_RADIO, TURN_NONE, CRC("sld1_knl_toKnlRadio")},
            {IDLE_KNL_RADIO, IDLE_KNL, TURN_NONE, CRC("sld1_knlRadio_toKnl")},
            {IDLE_KNL_RADIO, IDLE_KNL_RADIO_LISTEN, TURN_NONE, CRC("sld1_knlRadio_toListen")},
            {IDLE_KNL_RADIO_LISTEN, IDLE_KNL_RADIO, TURN_NONE, CRC("sld1_knlRadio_toListen")},
            {IDLE_STD, IDLE_STD_RADIO, TURN_NONE, CRC("sld1_std_toStdRadio")},
            {IDLE_STD_RADIO, IDLE_STD, TURN_NONE, CRC("sld1_stdRadio_toStd")},
            {IDLE_STD_RADIO, IDLE_STD_RADIO_LISTEN, TURN_NONE, CRC("sld1_stdRadio_toListen")},
            {IDLE_STD_RADIO_LISTEN, IDLE_STD_RADIO, TURN_NONE, CRC("sld1_stdRadio_toListen")},
            {IDLE_KNL, IDLE_KNL_MAP, TURN_NONE, CRC("sld1_knl_toMap")},
            {IDLE_KNL_MAP, IDLE_KNL, TURN_NONE, CRC("sld1_map_toKnl")},
            {IDLE_STD, IDLE_FIX_MID, TURN_NONE, CRC("sld1_std_toRepair_Mid")},
            {IDLE_FIX_MID, IDLE_STD, TURN_NONE, CRC("sld1_repairMid_toStd")},
            {IDLE_KNL_SIGHT_OC_L, IDLE_KNL_SIGHT_SHIFT_L, TURN_NONE, CRC("sld1_knlSightOC_LF_toKnlSightShiftLf")},
            {IDLE_KNL_SIGHT_OC_R, IDLE_KNL_SIGHT_SHIFT_R, TURN_NONE, CRC("sld1_knlSightOC_RT_toKnlSightShiftRt")},
            {IDLE_KNL_SIGHT_OC_L, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_knlSightOC_LF_toKnlSight_N")},
            {IDLE_KNL_SIGHT_OC_R, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_knlSightOC_RT_toKnlSight_N")},
            {IDLE_KNL_SIGHT_SHIFT_L, IDLE_KNL_SIGHT_OC_L, TURN_NONE, CRC("sld1_knlSightShiftLf_toKnlSightOC_LF")},
            {IDLE_KNL_SIGHT_SHIFT_R, IDLE_KNL_SIGHT_OC_R, TURN_NONE, CRC("sld1_knlSightShiftRt_toKnlSightOC_RT")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT_OC_L, TURN_NONE, CRC("sld1_knlSight_toKnlSightOC_LF")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT_OC_R, TURN_NONE, CRC("sld1_knlSight_toKnlSightOC_RT")},
            {IDLE_STD_SIGHT_OC_L, IDLE_STD_SIGHT_SHIFT_L, TURN_NONE, CRC("sld1_stdSightOC_LF_toStdSightShiftLf")},
            {IDLE_STD_SIGHT_OC_R, IDLE_STD_SIGHT_SHIFT_R, TURN_NONE, CRC("sld1_stdSightOC_RT_toStdSightShiftRt")},
            {IDLE_STD_SIGHT_OC_L, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_stdSightOC_LF_toStdSight_N")},
            {IDLE_STD_SIGHT_OC_R, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_stdSightOC_RT_toStdSight_N")},
            {IDLE_STD_SIGHT_SHIFT_L, IDLE_STD_SIGHT_OC_L, TURN_NONE, CRC("sld1_stdSightShiftLf_toStdSightOC_LF")},
            {IDLE_STD_SIGHT_SHIFT_R, IDLE_STD_SIGHT_OC_R, TURN_NONE, CRC("sld1_stdSightShiftRt_toStdSightOC_RT")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_OC_L, TURN_NONE, CRC("sld1_stdSight_toStdSightOC_LF")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_OC_R, TURN_NONE, CRC("sld1_stdSight_toStdSightOC_RT")},
            {IDLE_KNL_SIGHT_OC, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_OC_Low_toknlSight")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT_OC, TURN_NONE, CRC("sld1_knlSight_toOC_Low")},
            {IDLE_STD_SIGHT_OC, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_OC_Med_tostdSight")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_OC, TURN_NONE, CRC("sld1_stdSight_toOC_Med")},
            {IDLE_STD_SIGHT_PIN_L, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_stdSightPin_LF_toStdSight")},
            {IDLE_STD_SIGHT_PIN_R, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_stdSightPin_RT_toStdSight")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_PIN_L, TURN_NONE, CRC("sld1_stdSight_toStdSightPin_LF")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_PIN_R, TURN_NONE, CRC("sld1_stdSight_toStdSightPin_RT")},
            {IDLE_KNL_SIGHT_PIN, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_Pin_Low_toknlSight")},
            {IDLE_KNL_SIGHT, IDLE_KNL_SIGHT_PIN, TURN_NONE, CRC("sld1_knlSight_toPin_Low")},
            {IDLE_STD_SIGHT_PIN, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_Pin_Med_tostdSight")},
            {IDLE_STD_SIGHT, IDLE_STD_SIGHT_PIN, TURN_NONE, CRC("sld1_stdSight_toPin_Med")},
            {IDLE_KNL_SIGHT_PIN, IDLE_KNL_SIGHT_OC, TURN_NONE, CRC("sld1_Pin_Low_toOC_Low")},
            {IDLE_STD_SIGHT_PIN, IDLE_STD_SIGHT_OC, TURN_NONE, CRC("sld1_Pin_Med_toOC_Med")},
            {IDLE_STD_SIGHT_PIN_L, IDLE_STD_SIGHT_OC_L, TURN_NONE, CRC("sld1_Pin_LF_toOC_LF")},
            {IDLE_STD_SIGHT_PIN_R, IDLE_STD_SIGHT_OC_R, TURN_NONE, CRC("sld1_Pin_RT_toOC_RT")},
            {IDLE_KNL_SIGHT_OC, IDLE_KNL_SIGHT_PIN, TURN_NONE, CRC("sld1_OC_Low_toPin_Low")},
            {IDLE_STD_SIGHT_OC, IDLE_STD_SIGHT_PIN, TURN_NONE, CRC("sld1_OC_Med_toPin_Med")},
            {IDLE_STD_SIGHT_OC_L, IDLE_STD_SIGHT_PIN_L, TURN_NONE, CRC("sld1_OC_LF_toPin_LF")},
            {IDLE_STD_SIGHT_OC_R, IDLE_STD_SIGHT_PIN_R, TURN_NONE, CRC("sld1_OC_RT_toPin_RT")},
            {IDLE_STD_SIGHT, IDLE_KNL_SIGHT_OC, TURN_NONE, CRC("sld1_stdsight_toOC_Low")},
            {IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE_OC, TURN_NONE, CRC("sld1_humGun_toHumDuck")},
            {IDLE_GNR_HUMVEE_OC, IDLE_GNR_HUMVEE, TURN_NONE, CRC("sld1_humDuck_toHumGun")},
            {IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE_ROT_L, TURN_NONE, CRC("sld1_humGun_toRotate_L")},
            {IDLE_GNR_HUMVEE_ROT_L, IDLE_GNR_HUMVEE, TURN_NONE, CRC("sld1_humRotate_L_toHumGun")},
            {IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE_ROT_R, TURN_NONE, CRC("sld1_humGun_toRotate_R")},
            {IDLE_GNR_HUMVEE_ROT_R, IDLE_GNR_HUMVEE, TURN_NONE, CRC("sld1_humRotate_R_toHumGun")},
            {IDLE_KNL_SIGHT_OC_R, IDLE_RECOVER, TURN_NONE, CRC("sld1_OC_Rt_toRec_S_Lf")},
            {IDLE_RECOVER, IDLE_KNL_SIGHT_OC_R, TURN_NONE, CRC("sld1_rec_S_toOC_Rt")},
            {IDLE_KNL_SIGHT_OC_L, IDLE_RECOVER, TURN_NONE, CRC("sld1_OC_Lf_toRec_S_Rt")},
            {IDLE_RECOVER, IDLE_KNL_SIGHT_OC_R, TURN_NONE, CRC("sld1_rec_S_toOC_Lf")},
            {IDLE_KNL_SIGHT, IDLE_RECOVER, TURN_NONE, CRC("sld1_knlSight_toRec_S")},
            {IDLE_KNL_SIGHT_OC, IDLE_RECOVER, TURN_NONE, CRC("sld1_OC_Low_toRec_S")},
            {IDLE_STD_SIGHT_OC, IDLE_RECOVER, TURN_NONE, CRC("sld1_OC_Med_toRec_S")},
            {IDLE_RECOVER, IDLE_KNL_SIGHT_OC, TURN_NONE, CRC("sld1_Rec_S_toOC_Low")},
            {IDLE_RECOVER, IDLE_STD_SIGHT_OC, TURN_NONE, CRC("sld1_Rec_S_toOC_Med")},
            {IDLE_RECOVER, IDLE_KNL_SIGHT, TURN_NONE, CRC("sld1_Rec_S_to_knlSight_N")},
            {IDLE_RECOVER, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_Rec_S_to_stdSight_N")},
            {IDLE_STD_SIGHT, IDLE_RECOVER, TURN_NONE, CRC("sld1_stdSight_toRec_S")},
            {IDLE_STD, IDLE_RECOVER, TURN_NONE, CRC("sld1_std_toRec_S")},
            {IDLE_STD_SIGHT_OC, IDLE_WND, TURN_NONE, CRC("sld1_oc_med_to_wf45")},
            {IDLE_WND, IDLE_STD_SIGHT_OC, TURN_NONE, CRC("sld1_wf45_to_oc_med")},
            {IDLE_STD_SIGHT, IDLE_WND, TURN_NONE, CRC("sld1_stdSight_toWf45")},
            {IDLE_WND, IDLE_STD_SIGHT, TURN_NONE, CRC("sld1_wf45_toStdSight")},
            {IDLE_RECOVER, IDLE_WND, TURN_NONE, CRC("sld1_rec_s_to_wf45")},
            {IDLE_WND, IDLE_RECOVER, TURN_NONE, CRC("sld1_wf45_to_rec_s")},
            {IDLE_STD_TAGGED, IDLE_STD_TAGGED, TURN_NONE, CRC("sld1_tagged_idle")},
            {IDLE_STD, IDLE_STD_TAGGED, TURN_NONE, CRC("sld1_std_toTagged")},
    };
    for (const TransitionName &transition : aTransitions)
        AddTransition(transition.src, transition.dst, transition.turn, transition.name, false, false);

    const auto Anim = [](CRC name) { return FindAnim(name, false, false); };

    s_Transitions60[IDLE_KNL_RADIO][IDLE_KNL_RADIO] = Anim(CRC("sld1_knlCell_idle_talk"));
    s_Transitions60[IDLE_KNL_RADIO_LISTEN][IDLE_KNL_RADIO_LISTEN] = Anim(CRC("sld1_knlCell_idle_listen"));
    s_Transitions60[IDLE_STD_RADIO][IDLE_STD_RADIO] = Anim(CRC("sld1_stdCell_idle_talk"));
    s_Transitions60[IDLE_STD_RADIO_LISTEN][IDLE_STD_RADIO_LISTEN] = Anim(CRC("sld1_stdCell_idle_listen"));
    s_Transitions60[IDLE_KNL][IDLE_KNL_RADIO] = Anim(CRC("sld1_knl_toKnlcell"));
    s_Transitions60[IDLE_KNL_RADIO][IDLE_KNL] = Anim(CRC("sld1_knlCell_toKnl"));
    s_Transitions60[IDLE_KNL_RADIO][IDLE_KNL_RADIO_LISTEN] = Anim(CRC("sld1_knlCell_toListen"));
    s_Transitions60[IDLE_KNL_RADIO_LISTEN][IDLE_KNL_RADIO] = Anim(CRC("sld1_knlCell_toListen"));
    s_Transitions60[IDLE_STD][IDLE_STD_RADIO] = Anim(CRC("sld1_std_toStdCell"));
    s_Transitions60[IDLE_STD_RADIO][IDLE_STD] = Anim(CRC("sld1_stdCell_toStd"));
    s_Transitions60[IDLE_STD_RADIO][IDLE_STD_RADIO_LISTEN] = Anim(CRC("sld1_stdCell_toListen"));
    s_Transitions60[IDLE_STD_RADIO_LISTEN][IDLE_STD_RADIO] = Anim(CRC("sld1_stdCell_toListen"));
    s_Transitions60[IDLE_KNL_SIGHT_OC_L][IDLE_KNL_SIGHT_SHIFT_L] = Anim(CRC("sld1_knlSightOC_LF_toKnlSightShiftLf_60"));
    s_Transitions60[IDLE_KNL_SIGHT_OC_L][IDLE_KNL_SIGHT] = Anim(CRC("sld1_knlSightOC_LF_toKnlSight_N_60"));
    s_Transitions60[IDLE_KNL_SIGHT_SHIFT_L][IDLE_KNL_SIGHT_OC_L] = Anim(CRC("sld1_knlSightShiftLf_toKnlSightOC_LF_60"));
    s_Transitions60[IDLE_KNL_SIGHT_SHIFT_L][IDLE_KNL_SIGHT] = Anim(CRC("sld1_knlSightShiftLf_toKnlSight_60"));
    s_Transitions60[IDLE_KNL_SIGHT][IDLE_KNL_SIGHT_OC_L] = Anim(CRC("sld1_knlSight_toKnlSightOC_LF_60"));
    s_Transitions60[IDLE_KNL_SIGHT][IDLE_KNL_SIGHT_SHIFT_L] = Anim(CRC("sld1_knlSight_toKnlSightShiftLf_60"));
    s_Transitions60[IDLE_KNL_SIGHT_SHIFT_L][IDLE_KNL_SIGHT_SHIFT_L] = Anim(CRC("sld1_knlSightShiftLf_60_idle0"));
    s_Transitions60[IDLE_KNL_SIGHT_OC_L][IDLE_KNL_SIGHT_OC_L] = Anim(CRC("sld1_knlSightOC_LF_60_idle0"));

    s_CornerRecover[0][0] = Anim(CRC("sld1_knl_toRec_S_Lf"));
    s_CornerRecover[0][1] = Anim(CRC("sld1_knlRt_60_toRec_S_Lf"));
    s_CornerRecover[1][0] = Anim(CRC("sld1_knl_toRec_S_Rt"));
    s_CornerRecover[1][1] = Anim(CRC("sld1_knlLf_60_toRec_S_Rt"));
    s_CornerRecover[2][0] = Anim(CRC("sld1_adjRT_1_toRec_S"));
    s_CornerRecover[2][1] = Anim(CRC("sld1_adjRT_2_toRec_S"));
    s_CornerRecover[2][2] = Anim(CRC("sld1_adjRT_3_toRec_S"));
    s_CornerRecover[2][3] = Anim(CRC("sld1_adjRT_4_toRec_S"));
    s_CornerRecover[2][4] = Anim(CRC("sld1_adjRT_5_toRec_S"));
    s_CornerRecover[3][0] = Anim(CRC("sld1_adjLf_1_toRec_S"));
    s_CornerRecover[3][1] = Anim(CRC("sld1_adjLf_2_toRec_S"));
    s_CornerRecover[3][2] = Anim(CRC("sld1_adjLf_3_toRec_S"));
    s_CornerRecover[3][3] = Anim(CRC("sld1_adjLf_4_toRec_S"));
    s_CornerRecover[3][4] = Anim(CRC("sld1_adjLf_5_toRec_S"));

    s_Transitions60[IDLE_KNL_SIGHT_OC_R][IDLE_RECOVER] = Anim(CRC("sld1_OC_Rt_60_toRec_S_Lf"));
    s_Transitions60[IDLE_RECOVER][IDLE_KNL_SIGHT_OC_R] = Anim(CRC("sld1_rec_S_toOC_Rt_60"));
    s_Transitions60[IDLE_KNL_SIGHT_OC_R][IDLE_RECOVER] = Anim(CRC("sld1_OC_Lf_60_toRec_S_Rt"));
    s_Transitions60[IDLE_RECOVER][IDLE_KNL_SIGHT_OC_R] = Anim(CRC("sld1_rec_S_toOC_Lf_60"));
    s_Transitions60[IDLE_KNL_SIGHT_OC_R][IDLE_KNL_SIGHT_SHIFT_R] = Anim(CRC("sld1_knlSightOC_RT_toKnlSightShiftRt_60"));
    s_Transitions60[IDLE_KNL_SIGHT_OC_R][IDLE_KNL_SIGHT] = Anim(CRC("sld1_knlSightOC_RT_toKnlSight_N_60"));
    s_Transitions60[IDLE_KNL_SIGHT_SHIFT_R][IDLE_KNL_SIGHT_OC_R] = Anim(CRC("sld1_knlSightShiftRt_toKnlSightOC_RT_60"));
    s_Transitions60[IDLE_KNL_SIGHT_SHIFT_R][IDLE_KNL_SIGHT] = Anim(CRC("sld1_knlSightShiftRt_toKnlSight_60"));
    s_Transitions60[IDLE_KNL_SIGHT][IDLE_KNL_SIGHT_OC_R] = Anim(CRC("sld1_knlSight_toKnlSightOC_RT_60"));
    s_Transitions60[IDLE_KNL_SIGHT][IDLE_KNL_SIGHT_SHIFT_R] = Anim(CRC("sld1_knlSight_toKnlSightShiftRt_60"));
    s_Transitions60[IDLE_KNL_SIGHT_SHIFT_R][IDLE_KNL_SIGHT_SHIFT_R] = Anim(CRC("sld1_knlSightShiftRt_60_idle0"));
    s_Transitions60[IDLE_KNL_SIGHT_OC_R][IDLE_KNL_SIGHT_OC_R] = Anim(CRC("sld1_knlSightOC_RT_60_idle0"));

    s_WeaponTweaks[IDLE_STD_SIGHT][0] = Anim(CRC("sld1_stdSight_tweak_WU"));
    s_WeaponTweaks[IDLE_STD_SIGHT][1] = Anim(CRC("sld1_stdSight_tweak_WC"));
    s_WeaponTweaks[IDLE_STD_SIGHT][2] = Anim(CRC("sld1_stdSight_tweak_WD"));
    s_WeaponTweaks[IDLE_KNL_SIGHT][0] = Anim(CRC("sld1_knlSight_tweak_WU"));
    s_WeaponTweaks[IDLE_KNL_SIGHT][1] = Anim(CRC("sld1_knlSight_tweak_WC"));
    s_WeaponTweaks[IDLE_KNL_SIGHT][2] = Anim(CRC("sld1_knlSight_tweak_WD"));
    s_WeaponTweaks[IDLE_KNL_SIGHT_SHIFT_L][0] = Anim(CRC("sld1_knlSightShiftLf_tweak_WU"));
    s_WeaponTweaks[IDLE_KNL_SIGHT_SHIFT_L][1] = Anim(CRC("sld1_knlSightShiftLf_tweak_WC"));
    s_WeaponTweaks[IDLE_KNL_SIGHT_SHIFT_L][2] = Anim(CRC("sld1_knlSightShiftLf_tweak_WD"));
    s_WeaponTweaks[IDLE_KNL_SIGHT_SHIFT_R][0] = Anim(CRC("sld1_knlSightShiftRt_tweak_WU"));
    s_WeaponTweaks[IDLE_KNL_SIGHT_SHIFT_R][1] = Anim(CRC("sld1_knlSightShiftRt_tweak_WC"));
    s_WeaponTweaks[IDLE_KNL_SIGHT_SHIFT_R][2] = Anim(CRC("sld1_knlSightShiftRt_tweak_WD"));
    s_WeaponTweaks[IDLE_STD_SIGHT_SHIFT_L][0] = Anim(CRC("sld1_stdSightShiftLf_tweak_WU"));
    s_WeaponTweaks[IDLE_STD_SIGHT_SHIFT_L][1] = Anim(CRC("sld1_stdSightShiftLf_tweak_WC"));
    s_WeaponTweaks[IDLE_STD_SIGHT_SHIFT_L][2] = Anim(CRC("sld1_stdSightShiftLf_tweak_WD"));
    s_WeaponTweaks[IDLE_STD_SIGHT_SHIFT_R][0] = Anim(CRC("sld1_stdSightShiftRt_tweak_WU"));
    s_WeaponTweaks[IDLE_STD_SIGHT_SHIFT_R][1] = Anim(CRC("sld1_stdSightShiftRt_tweak_WC"));
    s_WeaponTweaks[IDLE_STD_SIGHT_SHIFT_R][2] = Anim(CRC("sld1_stdSightShiftRt_tweak_WD"));
    s_WeaponTweaks[IDLE_GNR][0] = Anim(CRC("sld1_gnr_tweak_WU"));
    s_WeaponTweaks[IDLE_GNR][1] = Anim(CRC("sld1_gnr_tweak_WC"));
    s_WeaponTweaks[IDLE_GNR][2] = Anim(CRC("sld1_gnr_tweak_WD"));
    s_WeaponTweaks[IDLE_GNR_HUMVEE][0] = Anim(CRC("sld1_humGun_tweak_WU"));
    s_WeaponTweaks[IDLE_GNR_HUMVEE][1] = Anim(CRC("sld1_humGun_tweak_WC"));
    s_WeaponTweaks[IDLE_GNR_HUMVEE][2] = Anim(CRC("sld1_humGun_tweak_WD"));
    s_WeaponTweaks[IDLE_WND][0] = Anim(CRC("sld1_wf0_tweak"));
    s_WeaponTweaks[IDLE_WND][1] = Anim(CRC("sld1_wf45_tweak"));
    s_WeaponTweaks[IDLE_WND][2] = Anim(CRC("sld1_wf90_tweak"));

    s_HeadTweaks[IDLE_KNL] = Anim(CRC("sld1_knl_tweak_H"));
    s_HeadTweaks[IDLE_KNL_SIGHT] = Anim(CRC("sld1_knlSight_tweak_H"));
    s_HeadTweaks[IDLE_STD] = Anim(CRC("sld1_std_tweak_H"));
    s_HeadTweaks[IDLE_STD_SIGHT] = Anim(CRC("sld1_stdSight_tweak_H"));
    s_HeadTweaks[IDLE_KNL_SIGHT_SHIFT_L] = Anim(CRC("sld1_knlSightShiftLf_tweak_H"));
    s_HeadTweaks[IDLE_KNL_SIGHT_SHIFT_R] = Anim(CRC("sld1_knlSightShiftRt_tweak_H"));
    s_HeadTweaks[IDLE_STD_SIGHT_SHIFT_L] = Anim(CRC("sld1_stdSightShiftLf_tweak_H"));
    s_HeadTweaks[IDLE_STD_SIGHT_SHIFT_R] = Anim(CRC("sld1_stdSightShiftRt_tweak_H"));
    s_HeadTweaks[IDLE_GNR] = Anim(CRC("sld1_std_tweak_H"));
    s_HeadTweaks[IDLE_GNR_HUMVEE] = Anim(CRC("sld1_std_tweak_H"));
    s_HeadTweaks[IDLE_STD_TAGGED] = Anim(CRC("sld1_std_tweak_H"));
    s_HeadTweaks[IDLE_WND] = Anim(CRC("sld1_std_tweak_H"));

    s_MoveWeaponTweaks[MOVE_RSH_SIGHT] = Anim(CRC("sld1_rshLf_tweak_W"));
    s_MoveWeaponTweaks[MOVE_RSH_SLOW] = Anim(CRC("sld1_rshLf_tweak_W"));

    s_MoveHeadTweaks[MOVE_RUN] = Anim(CRC("sld1_runLf_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SIGHT] = Anim(CRC("sld1_rshLf_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH] = Anim(CRC("sld1_rshLf_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SLOW] = Anim(CRC("sld1_rshLf_tweak_H"));
    s_MoveHeadTweaks[MOVE_WLK] = Anim(CRC("sld1_wlkLf_tweak_H"));

    s_MoveWeaponTweaks[MOVE_RSH_SIGHT_60] = Anim(CRC("sld1_rsh60Rt_tweak_W"));
    s_MoveWeaponTweaks[MOVE_RSH_SIGHT_90] = Anim(CRC("sld1_rsh90Rt_tweak_W"));
    s_MoveWeaponTweaks[MOVE_RSH_SIGHT_120] = Anim(CRC("sld1_rsh120Rt_tweak_W"));
    s_MoveWeaponTweaks[MOVE_RSH_SIGHT_180] = Anim(CRC("sld1_rsh180Lf_tweak_W"));
    s_MoveWeaponTweaks[MOVE_RSH_SIGHT_240] = Anim(CRC("sld1_rsh60Rt_tweak_W"));
    s_MoveWeaponTweaks[MOVE_RSH_SIGHT_270] = Anim(CRC("sld1_rsh90Rt_tweak_W"));
    s_MoveWeaponTweaks[MOVE_RSH_SIGHT_300] = Anim(CRC("sld1_rsh120Rt_tweak_W"));

    s_MoveHeadTweaks[MOVE_RSH_SIGHT_60] = Anim(CRC("sld1_rsh90Rt_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SIGHT_90] = Anim(CRC("sld1_rsh90Rt_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SIGHT_120] = Anim(CRC("sld1_rsh90Rt_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SIGHT_180] = Anim(CRC("sld1_rsh90Rt_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SIGHT_240] = Anim(CRC("sld1_rsh90Rt_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SIGHT_270] = Anim(CRC("sld1_rsh90Rt_tweak_H"));
    s_MoveHeadTweaks[MOVE_RSH_SIGHT_300] = Anim(CRC("sld1_rsh90Rt_tweak_H"));

    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT][0][0] = Anim(CRC("sld1_rshRt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT][0][1] = Anim(CRC("sld1_rshLf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT][1][0] = Anim(CRC("sld1_rshRt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT][1][1] = Anim(CRC("sld1_rshLf_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_60][0][0] = Anim(CRC("sld1_rsh60Rt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_60][0][1] = Anim(CRC("sld1_rsh60Lf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_60][1][0] = Anim(CRC("sld1_rsh60Rt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_60][1][1] = Anim(CRC("sld1_rsh60Lf_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_90][0][0] = Anim(CRC("sld1_rsh90Rt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_90][0][1] = Anim(CRC("sld1_rsh90Lf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_90][1][0] = Anim(CRC("sld1_rsh90Rt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_90][1][1] = Anim(CRC("sld1_rsh90Lf_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_120][0][0] = Anim(CRC("sld1_rsh120Rt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_120][0][1] = Anim(CRC("sld1_rsh120Lf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_120][1][0] = Anim(CRC("sld1_rsh120Rt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_120][1][1] = Anim(CRC("sld1_rsh120Lf_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_180][0][0] = Anim(CRC("sld1_rsh180Rt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_180][0][1] = Anim(CRC("sld1_rsh180Lf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_180][1][0] = Anim(CRC("sld1_rsh180Rt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_180][1][1] = Anim(CRC("sld1_rsh180Lf_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_240][0][0] = Anim(CRC("sld1_rsh240Rt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_240][0][1] = Anim(CRC("sld1_rsh240Lf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_240][1][0] = Anim(CRC("sld1_rsh240Rt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_240][1][1] = Anim(CRC("sld1_rsh240Lf_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_270][0][0] = Anim(CRC("sld1_rsh270Rt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_270][0][1] = Anim(CRC("sld1_rsh270Lf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_270][1][0] = Anim(CRC("sld1_rsh270Rt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_270][1][1] = Anim(CRC("sld1_rsh270Lf_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_300][0][0] = Anim(CRC("sld1_rsh300Rt_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_300][0][1] = Anim(CRC("sld1_rsh300Lf_trav_45down_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_300][1][0] = Anim(CRC("sld1_rsh300Rt_trav_45up_half"));
    s_MoveWeaponTweaksV[MOVE_RSH_SIGHT_300][1][1] = Anim(CRC("sld1_rsh300Lf_trav_45up_half"));

    s_Shoot[IDLE_KNL_SIGHT] = Anim(CRC("sld1_knlSight_shoot"));
    s_Shoot[IDLE_STD_SIGHT] = Anim(CRC("sld1_stdSight_shoot"));
    s_Shoot[IDLE_KNL_SIGHT_SHIFT_L] = Anim(CRC("sld1_knlSightShiftLf_shoot"));
    s_Shoot[IDLE_KNL_SIGHT_SHIFT_R] = Anim(CRC("sld1_knlSightShiftRt_shoot"));
    s_Shoot[IDLE_STD_SIGHT_SHIFT_L] = Anim(CRC("sld1_stdSightShiftLf_shoot"));
    s_Shoot[IDLE_STD_SIGHT_SHIFT_R] = Anim(CRC("sld1_stdSightShiftRt_shoot"));
    s_Shoot[IDLE_GNR] = Anim(CRC("sld1_gnr_shoot"));
    s_Shoot[IDLE_GNR_HUMVEE] = Anim(CRC("sld1_humGun_shoot"));
    s_Shoot[IDLE_WND] = Anim(CRC("sld1_wf45_shoot"));

    s_ShootRsh = Anim(CRC("sld1_rshLf_shoot_test"));

    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD] = Anim(CRC("sld1_knlSight_reload"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OC] = Anim(CRC("sld1_OC_Low_reload"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OC_LOW] = Anim(CRC("sld1_OC_Low_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD] = Anim(CRC("sld1_stdSight_reload1"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OC] = Anim(CRC("sld1_OC_Med_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OC_LOW] = Anim(CRC("sld1_stdSight_OC_Low_reload_M4"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OC_LF] = Anim(CRC("sld1_StdSightOC_LF_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OC_RT] = Anim(CRC("sld1_StdSightOC_RT_reload"));
    s_Triggers[IDLE_WND][TRIGGER_RELOAD_OC_LOW] = Anim(CRC("sld1_wf45_OC_Low_reload_M4"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD] = Anim(CRC("sld1_Rec_S_reload_M4"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_OC] = Anim(CRC("sld1_Rec_S_reload_M4"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_OC_LOW] = Anim(CRC("sld1_Rec_S_reload_M4"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_OC_LF] = Anim(CRC("sld1_Rec_S_reload_M4"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_OC_RT] = Anim(CRC("sld1_Rec_S_reload_M4"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OF] = Anim(CRC("sld1_knlSight_reload_OF"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OF_OC] = Anim(CRC("sld1_OC_Low_reload_OF"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OF_OC_LOW] = Anim(CRC("sld1_OC_Low_reload_OF"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OF] = Anim(CRC("sld1_stdSight_reload1_OF"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OF_OC] = Anim(CRC("sld1_OC_Med_reload_OF"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OF_OC_LOW] = Anim(CRC("sld1_stdSight_OC_Low_reload_AK47"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OF_OC_LF] = Anim(CRC("sld1_StdSightOC_LF_reload_OF"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_OF_OC_RT] = Anim(CRC("sld1_StdSightOC_RT_reload_OF"));
    s_Triggers[IDLE_WND][TRIGGER_RELOAD_OF_OC_LOW] = Anim(CRC("sld1_wf45_OC_Low_reload_AK47"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SAW] = Anim(CRC("sld1_knlSight_reload_SAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SAW_OC] = Anim(CRC("sld1_OC_Low_reload_SAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SAW_OC_LOW] = Anim(CRC("sld1_OC_Low_reload_SAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SAW] = Anim(CRC("sld1_stdSight_reload_SAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SAW_OC] = Anim(CRC("sld1_OC_Med_reload_SAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SAW_OC_LOW] = Anim(CRC("sld1_stdSight_OC_Low_reload_SAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SAW_OC_LF] = Anim(CRC("sld1_StdSightOC_LF_reload_SAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SAW_OC_RT] = Anim(CRC("sld1_StdSightOC_RT_reload_SAW"));
    s_Triggers[IDLE_WND][TRIGGER_RELOAD_SAW_OC_LOW] = Anim(CRC("sld1_wf45_OC_Low_reload_SAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_RPG] = Anim(CRC("sld1_knlSight_RPG_reload"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_RPG_OC] = Anim(CRC("sld1_knlSight_OC_Low_RPG_reload"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_RPG_OC_LOW] = Anim(CRC("sld1_knlSight_OC_Low_RPG_reload"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_RPG_OC_LF] = Anim(CRC("sld1_knlSight_OC_LF_RPG_reload"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_RPG_OC_RT] = Anim(CRC("sld1_knlSight_OC_RT_RPG_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_RPG] = Anim(CRC("sld1_stdSight_RPG_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_RPG_OC] = Anim(CRC("sld1_stdSight_OC_Med_RPG_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_RPG_OC_LOW] = Anim(CRC("sld1_stdSight_OC_Low_reload_RPG"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_RPG_OC_LF] = Anim(CRC("sld1_stdSight_OC_LF_RPG_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_RPG_OC_RT] = Anim(CRC("sld1_stdSight_OC_RT_RPG_reload"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_RPG] = Anim(CRC("sld1_rec_RPG_reload"));
    s_Triggers[IDLE_WND][TRIGGER_RELOAD_RPG_OC_LOW] = Anim(CRC("sld1_wf45_OC_Low_reload_RPG"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SMAW] = Anim(CRC("sld1_knlSight_reload_SMAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SMAW_OC] = Anim(CRC("sld1_knlSight_OC_Low_reload_SMAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SMAW_OC_LOW] = Anim(CRC("sld1_knlSight_OC_Low_reload_SMAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SMAW_OC_LF] = Anim(CRC("sld1_knlSight_OC_LF_reload_SMAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SMAW_OC_RT] = Anim(CRC("sld1_knlSight_OC_RT_reload_SMAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SMAW] = Anim(CRC("sld1_stdSight_reload_SMAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SMAW_OC] = Anim(CRC("sld1_stdSight_OC_Med_reload_SMAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SMAW_OC_LOW] = Anim(CRC("sld1_stdSight_OC_Low_reload_SMAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SMAW_OC_LF] = Anim(CRC("sld1_stdSight_OC_LF_reload_SMAW"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_SMAW_OC_RT] = Anim(CRC("sld1_stdSight_OC_RT_reload_SMAW"));
    s_Triggers[IDLE_WND][TRIGGER_RELOAD_SMAW_OC_LOW] = Anim(CRC("sld1_wf45_OC_Low_reload_SMAW"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_M82] = Anim(CRC("sld1_M82a1_knl_sight_reload"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_M82_OC] = Anim(CRC("sld1_M82a1_knl_sight_reload_OC"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_M82_OC_LF] = Anim(CRC("sld1_M82a1_knl_sight_reload_OC_RT"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_M82_OC_RT] = Anim(CRC("sld1_M82a1_knl_sight_reload_OC_LF"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_M82] = Anim(CRC("sld1_M82a1_std_sight_reload"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_M82_OC] = Anim(CRC("sld1_M82a1_std_sight_reload_OC"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_M82_OC_LOW] = Anim(CRC("sld1_stdSight_OC_Low_reload_M82A1"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_M82_OC_LF] = Anim(CRC("sld1_M82a1_std_sight_reload_OC_RT"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_RELOAD_M82_OC_RT] = Anim(CRC("sld1_M82a1_std_sight_reload_OC_LF"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_M82] = Anim(CRC("sld1_M82a1_knl_recover_reload"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_M82_OC] = Anim(CRC("sld1_M82a1_knl_recover_reload"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_M82_OC_LF] = Anim(CRC("sld1_M82a1_knl_recover_reload"));
    s_Triggers[IDLE_RECOVER][TRIGGER_RELOAD_M82_OC_RT] = Anim(CRC("sld1_M82a1_knl_recover_reload"));
    s_Triggers[IDLE_WND][TRIGGER_RELOAD_M82_OC_LOW] = Anim(CRC("sld1_wf45_OC_Low_reload_M82A1"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OC_LF] = Anim(CRC("sld1_M4_knl_sight_reload_OC_RT"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OC_RT] = Anim(CRC("sld1_M4_knl_sight_reload_OC_LF"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OF_OC_LF] = Anim(CRC("sld1_AK47_knl_sight_reload_OC_RT"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_OF_OC_RT] = Anim(CRC("sld1_AK47_knl_sight_reload_OC_LF"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SAW_OC_LF] = Anim(CRC("sld1_SAW_knl_sight_reload_OC_RT"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_RELOAD_SAW_OC_RT] = Anim(CRC("sld1_SAW_knl_sight_reload_OC_LF"));
    s_Triggers[IDLE_KNL][TRIGGER_TOSS] = Anim(CRC("sld1_knl_toss2"));
    s_Triggers[IDLE_KNL][TRIGGER_TOSS_LOW] = Anim(CRC("sld1_knl_toss3"));
    s_Triggers[IDLE_KNL][TRIGGER_TOSS_LEFT] = Anim(CRC("sld1_knl_tossLf"));
    s_Triggers[IDLE_KNL][TRIGGER_TOSS_RIGHT] = Anim(CRC("sld1_knl_tossRt"));
    s_Triggers[IDLE_KNL][TRIGGER_POINT_N] = Anim(CRC("sld1_knl_sign_point_N"));
    s_Triggers[IDLE_KNL][TRIGGER_POINT_E] = Anim(CRC("sld1_knl_sign_point_E"));
    s_Triggers[IDLE_KNL][TRIGGER_POINT_W] = Anim(CRC("sld1_knl_sign_point_W"));
    s_Triggers[IDLE_KNL][TRIGGER_POINT_S] = Anim(CRC("sld1_knl_sign_point_S"));
    s_Triggers[IDLE_STD][TRIGGER_POINT_N] = Anim(CRC("sld1_std_sign_point_N"));
    s_Triggers[IDLE_STD][TRIGGER_POINT_E] = Anim(CRC("sld1_std_sign_point_E"));
    s_Triggers[IDLE_STD][TRIGGER_POINT_W] = Anim(CRC("sld1_std_sign_point_W"));
    s_Triggers[IDLE_STD][TRIGGER_POINT_S] = Anim(CRC("sld1_std_sign_point_S"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_POINT_N] = Anim(CRC("sld1_knlSight_sign_point_N"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_POINT_E] = Anim(CRC("sld1_knlSight_sign_point_E"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_POINT_W] = Anim(CRC("sld1_knlSight_sign_point_W"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_POINT_S] = Anim(CRC("sld1_knlSight_sign_point_S"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_POINT_N] = Anim(CRC("sld1_stdSight_sign_point_N"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_POINT_E] = Anim(CRC("sld1_stdSight_sign_point_E"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_POINT_W] = Anim(CRC("sld1_stdSight_sign_point_W"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_POINT_S] = Anim(CRC("sld1_stdSight_sign_point_S"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_LOOK_LEFT] = Anim(CRC("sld1_knlSight_Look_W"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_LOOK_RIGHT] = Anim(CRC("sld1_knlSight_Look_E"));
    s_Triggers[IDLE_GNR][TRIGGER_LOOK_RIGHT] = Anim(CRC("sld1_gnr_idle0"));
    s_Triggers[IDLE_GNR][TRIGGER_LOOK_LEFT] = Anim(CRC("sld1_gnr_idle0"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_LOOK_BACK] = Anim(CRC("sld1_knlSight_look_B"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_SHOOT_M203] = Anim(CRC("sld1_knlSight_shoot_GR"));
    s_Triggers[IDLE_KNL_SIGHT_SHIFT_L][TRIGGER_SHOOT_M203] = Anim(CRC("sld1_knlSight_shoot_GR"));
    s_Triggers[IDLE_KNL_SIGHT_SHIFT_R][TRIGGER_SHOOT_M203] = Anim(CRC("sld1_knlSight_shoot_GR"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_SHOOT_M203] = Anim(CRC("sld1_stdSight_shoot_GR"));
    s_Triggers[IDLE_STD_SIGHT_SHIFT_L][TRIGGER_SHOOT_M203] = Anim(CRC("sld1_stdSight_shoot_GR"));
    s_Triggers[IDLE_STD_SIGHT_SHIFT_R][TRIGGER_SHOOT_M203] = Anim(CRC("sld1_stdSight_shoot_GR"));
    s_Triggers[IDLE_WND][TRIGGER_SHOOT_M203] = Anim(CRC("sld1_wf45_shoot_M203"));
    s_Triggers[IDLE_KNL_SIGHT][TRIGGER_SHOOT_RPG] = Anim(CRC("sld1_knlSight_shoot_RPG"));
    s_Triggers[IDLE_KNL_SIGHT_SHIFT_L][TRIGGER_SHOOT_RPG] = Anim(CRC("sld1_knlSight_shoot_RPG"));
    s_Triggers[IDLE_KNL_SIGHT_SHIFT_R][TRIGGER_SHOOT_RPG] = Anim(CRC("sld1_knlSight_shoot_RPG"));
    s_Triggers[IDLE_STD_SIGHT][TRIGGER_SHOOT_RPG] = Anim(CRC("sld1_stdSight_shoot_RPG"));
    s_Triggers[IDLE_STD_SIGHT_SHIFT_L][TRIGGER_SHOOT_RPG] = Anim(CRC("sld1_stdSight_shoot_RPG"));
    s_Triggers[IDLE_STD_SIGHT_SHIFT_R][TRIGGER_SHOOT_RPG] = Anim(CRC("sld1_stdSight_shoot_RPG"));
    s_Triggers[IDLE_WND][TRIGGER_SHOOT_RPG] = Anim(CRC("sld1_wf45_shoot_RPG"));
    s_Triggers[IDLE_FIX_MID][TRIGGER_RELOAD] = Anim(CRC("sld1_repairMid_wipeBrow"));

    s_HoldTriggers[MOVE_RUN] = Anim(CRC("sld1_runRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SLOW] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT_60] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT_90] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT_120] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT_180] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT_240] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT_270] = Anim(CRC("sld1_rshRt_sign_hold_test"));
    s_HoldTriggers[MOVE_RSH_SIGHT_300] = Anim(CRC("sld1_rshRt_sign_hold_test"));

    s_Move[MOVE_WLK][0] = Anim(CRC("sld1_wlkRt_trav_half"));
    s_Move[MOVE_WLK][1] = Anim(CRC("sld1_wlkLf_trav_half"));

    s_StartKnl[MOVE_WLK][TURN_0][0] = Anim(CRC("sld1_knl_toWlkRt_N_turn5"));
    s_StartKnl[MOVE_WLK][TURN_90L][0] = Anim(CRC("sld1_knl_toWlkRt_W"));
    s_StartKnl[MOVE_WLK][TURN_90R][1] = Anim(CRC("sld1_knl_toWlkLf_E"));
    s_StartKnl[MOVE_WLK][TURN_180R][1] = Anim(CRC("sld1_knl_toWlkLf_S_CW"));

    s_StopKnl[MOVE_WLK][TURN_0][0] = Anim(CRC("sld1_wlkRt_toKnl_N_turn5"));
    s_StopKnl[MOVE_WLK][TURN_90L][0] = Anim(CRC("sld1_wlkRt_toKnl_W"));
    s_StopKnl[MOVE_WLK][TURN_90R][0] = Anim(CRC("sld1_wlkRt_toKnl_E"));
    s_StopKnl[MOVE_WLK][TURN_180L][0] = Anim(CRC("sld1_wlkRt_toKnl_S_CCW"));
    s_StopKnl[MOVE_WLK][TURN_0][1] = Anim(CRC("sld1_wlkLf_toKnl_N_turn5"));
    s_StopKnl[MOVE_WLK][TURN_90L][1] = Anim(CRC("sld1_wlkLf_toKnl_W"));
    s_StopKnl[MOVE_WLK][TURN_90R][1] = Anim(CRC("sld1_wlkLf_toKnl_E"));
    s_StopKnl[MOVE_WLK][TURN_180L][1] = Anim(CRC("sld1_wlkLf_toKnl_S_CCW"));

    s_StartStd[MOVE_WLK][TURN_0][0] = Anim(CRC("sld1_std_toWlkRt_N_turn5"));
    s_StartStd[MOVE_WLK][TURN_90L][0] = Anim(CRC("sld1_std_toWlkRt_W"));
    s_StartStd[MOVE_WLK][TURN_90R][0] = Anim(CRC("sld1_std_toWlkRt_E"));
    s_StartStd[MOVE_WLK][TURN_180R][0] = Anim(CRC("sld1_std_toWlkRt_S_CW"));

    s_StopStd[MOVE_WLK][TURN_0][0] = Anim(CRC("sld1_wlkRt_toStd_N_turn5"));
    s_StopStd[MOVE_WLK][TURN_90L][0] = Anim(CRC("sld1_wlkRt_toStd_W"));
    s_StopStd[MOVE_WLK][TURN_90R][0] = Anim(CRC("sld1_wlkRt_toStd_E"));
    s_StopStd[MOVE_WLK][TURN_180L][0] = Anim(CRC("sld1_wlkRt_toStd_S_CCW"));
    s_StopStd[MOVE_WLK][TURN_0][1] = Anim(CRC("sld1_wlkLf_toStd_N_turn5"));
    s_StopStd[MOVE_WLK][TURN_90L][1] = Anim(CRC("sld1_wlkLf_toStd_W"));
    s_StopStd[MOVE_WLK][TURN_90R][1] = Anim(CRC("sld1_wlkLf_toStd_E"));
    s_StopStd[MOVE_WLK][TURN_180L][1] = Anim(CRC("sld1_wlkLf_toStd_S_CCW"));

    s_Move[MOVE_RUN][0] = Anim(CRC("sld1_runRt_trav_half"));
    s_Move[MOVE_RUN][1] = Anim(CRC("sld1_runLf_trav_half"));

    s_MoveUp[MOVE_RUN][0] = Anim(CRC("sld1_rshRt_stairsUp_half"));
    s_MoveUp[MOVE_RUN][1] = Anim(CRC("sld1_rshLf_stairsUp_half"));

    s_MoveDown[MOVE_RUN][0] = Anim(CRC("sld1_rshRt_stairsDown_half"));
    s_MoveDown[MOVE_RUN][1] = Anim(CRC("sld1_rshLf_stairsDown_half"));

    s_StartKnlSight[MOVE_RUN][TURN_0][0] = Anim(CRC("sld1_knlSight_toRunRt_N_turn5"));
    s_StartKnlSight[MOVE_RUN][TURN_90L][0] = Anim(CRC("sld1_knlSight_toRunRt_W"));
    s_StartKnlSight[MOVE_RUN][TURN_90R][0] = Anim(CRC("sld1_knlSight_toRunRt_E"));
    s_StartKnlSight[MOVE_RUN][TURN_180R][1] = Anim(CRC("sld1_knlSight_toRunLf_S_CW"));

    s_StopKnlSight[MOVE_RUN][TURN_0][0] = Anim(CRC("sld1_runRt_toKnlSight_N_turn5"));
    s_StopKnlSight[MOVE_RUN][TURN_90L][0] = Anim(CRC("sld1_runRt_toKnlSight_W"));
    s_StopKnlSight[MOVE_RUN][TURN_90R][0] = Anim(CRC("sld1_runRt_toKnlSight_E"));
    s_StopKnlSight[MOVE_RUN][TURN_180L][0] = Anim(CRC("sld1_runRt_toKnlSight_S_CCW"));
    s_StopKnlSight[MOVE_RUN][TURN_0][1] = Anim(CRC("sld1_runLf_toKnlSight_N_turn5"));
    s_StopKnlSight[MOVE_RUN][TURN_90L][1] = Anim(CRC("sld1_runLf_toKnlSight_W"));
    s_StopKnlSight[MOVE_RUN][TURN_90R][1] = Anim(CRC("sld1_runLf_toKnlSight_E"));
    s_StopKnlSight[MOVE_RUN][TURN_180L][1] = Anim(CRC("sld1_runLf_toKnlSight_S_CCW"));

    s_StartStdSight[MOVE_RUN][TURN_0][0] = Anim(CRC("sld1_stdSight_toRunRt_N_turn5"));
    s_StartStdSight[MOVE_RUN][TURN_90L][0] = Anim(CRC("sld1_stdSight_toRunRt_W"));
    s_StartStdSight[MOVE_RUN][TURN_90R][0] = Anim(CRC("sld1_stdSight_toRunRt_E"));
    s_StartStdSight[MOVE_RUN][TURN_180R][0] = Anim(CRC("sld1_stdSight_toRunRt_S_CW"));

    s_StopStdSight[MOVE_RUN][TURN_0][0] = Anim(CRC("sld1_runRt_toStdSight_N_turn5"));
    s_StopStdSight[MOVE_RUN][TURN_90L][0] = Anim(CRC("sld1_runRt_toStdSight_W"));
    s_StopStdSight[MOVE_RUN][TURN_90R][0] = Anim(CRC("sld1_runRt_toStdSight_E"));
    s_StopStdSight[MOVE_RUN][TURN_180L][0] = Anim(CRC("sld1_runRt_toStdSight_S_CCW"));
    s_StopStdSight[MOVE_RUN][TURN_0][1] = Anim(CRC("sld1_runLf_toStdSight_N_turn5"));
    s_StopStdSight[MOVE_RUN][TURN_90L][1] = Anim(CRC("sld1_runLf_toStdSight_W"));
    s_StopStdSight[MOVE_RUN][TURN_90R][1] = Anim(CRC("sld1_runLf_toStdSight_E"));
    s_StopStdSight[MOVE_RUN][TURN_180L][1] = Anim(CRC("sld1_runLf_toStdSight_S_CCW"));

    s_StopDrag[MOVE_RUN][TURN_NONE][0] = Anim(CRC("sld1_runRT_toOMD_pickup"));
    s_StopDrag[MOVE_RUN][TURN_NONE][1] = Anim(CRC("sld1_runLT_toOMD_pickup"));

    s_Move[MOVE_RSH_SIGHT][0] = Anim(CRC("sld1_rshRt_trav_half"));
    s_Move[MOVE_RSH_SIGHT][1] = Anim(CRC("sld1_rshLf_trav_half"));

    s_MoveUp[MOVE_RSH_SIGHT][0] = Anim(CRC("sld1_rshRt_stairsUp_half"));
    s_MoveUp[MOVE_RSH_SIGHT][1] = Anim(CRC("sld1_rshLf_stairsUp_half"));

    s_MoveDown[MOVE_RSH_SIGHT][0] = Anim(CRC("sld1_rshRt_stairsDown_half"));
    s_MoveDown[MOVE_RSH_SIGHT][1] = Anim(CRC("sld1_rshLf_stairsDown_half"));

    s_Move[MOVE_RSH_SIGHT_60][0] = Anim(CRC("sld1_rsh60Rt_trav_half"));
    s_Move[MOVE_RSH_SIGHT_60][1] = Anim(CRC("sld1_rsh60Lf_trav_half"));
    s_Move[MOVE_RSH_SIGHT_90][0] = Anim(CRC("sld1_rsh90Rt_trav_half"));
    s_Move[MOVE_RSH_SIGHT_90][1] = Anim(CRC("sld1_rsh90Lf_trav_half"));
    s_Move[MOVE_RSH_SIGHT_120][0] = Anim(CRC("sld1_rsh120Rt_trav_half"));
    s_Move[MOVE_RSH_SIGHT_120][1] = Anim(CRC("sld1_rsh120Lf_trav_half"));
    s_Move[MOVE_RSH_SIGHT_180][0] = Anim(CRC("sld1_rsh180Rt_trav_half"));
    s_Move[MOVE_RSH_SIGHT_180][1] = Anim(CRC("sld1_rsh180Lf_trav_half"));
    s_Move[MOVE_RSH_SIGHT_240][0] = Anim(CRC("sld1_rsh240Rt_trav_half"));
    s_Move[MOVE_RSH_SIGHT_240][1] = Anim(CRC("sld1_rsh240Lf_trav_half"));
    s_Move[MOVE_RSH_SIGHT_270][0] = Anim(CRC("sld1_rsh270Rt_trav_half"));
    s_Move[MOVE_RSH_SIGHT_270][1] = Anim(CRC("sld1_rsh270Lf_trav_half"));
    s_Move[MOVE_RSH_SIGHT_300][0] = Anim(CRC("sld1_rsh300Rt_trav_half"));
    s_Move[MOVE_RSH_SIGHT_300][1] = Anim(CRC("sld1_rsh300Lf_trav_half"));

    s_StartKnlSight[MOVE_RSH_SIGHT][TURN_0][0] = Anim(CRC("sld1_knlSight_toRshRt_N_turn5"));
    s_StartKnlSight[MOVE_RSH_SIGHT][TURN_90L][1] = Anim(CRC("sld1_knlSight_toRshLf_W"));
    s_StartKnlSight[MOVE_RSH_SIGHT][TURN_90R][1] = Anim(CRC("sld1_knlSight_toRshLf_E"));
    s_StartKnlSight[MOVE_RSH_SIGHT][TURN_180R][1] = Anim(CRC("sld1_knlSight_toRshLf_S_CW"));
    s_StartKnlSight[MOVE_RSH_SIGHT_60][TURN_0][0] = Anim(CRC("sld1_knlSight_toRsh60Rt"));
    s_StartKnlSight[MOVE_RSH_SIGHT_90][TURN_0][0] = Anim(CRC("sld1_knlSight_toRsh90Rt"));
    s_StartKnlSight[MOVE_RSH_SIGHT_120][TURN_0][0] = Anim(CRC("sld1_knlSight_toRsh120Rt"));
    s_StartKnlSight[MOVE_RSH_SIGHT_180][TURN_0][1] = Anim(CRC("sld1_knlSight_toRsh180Lf"));
    s_StartKnlSight[MOVE_RSH_SIGHT_240][TURN_0][1] = Anim(CRC("sld1_knlSight_toRsh240Lf"));
    s_StartKnlSight[MOVE_RSH_SIGHT_270][TURN_0][1] = Anim(CRC("sld1_knlSight_toRsh270Lf"));
    s_StartKnlSight[MOVE_RSH_SIGHT_300][TURN_0][1] = Anim(CRC("sld1_knlSight_toRsh300Lf"));

    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_0][0] = Anim(CRC("sld1_rshRt_toKnlSight_N_turn5"));
    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_90L][0] = Anim(CRC("sld1_rshRt_toKnlSight_W"));
    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_90R][0] = Anim(CRC("sld1_rshRt_toKnlSight_E"));
    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_180L][0] = Anim(CRC("sld1_rshRt_toKnlSight_S_CCW"));
    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_0][1] = Anim(CRC("sld1_rshLf_toKnlSight_N_turn5"));
    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_90L][1] = Anim(CRC("sld1_rshLf_toKnlSight_W"));
    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_90R][1] = Anim(CRC("sld1_rshLf_toKnlSight_E"));
    s_StopKnlSight[MOVE_RSH_SIGHT][TURN_180L][1] = Anim(CRC("sld1_rshLf_toKnlSight_S_CCW"));
    s_StopKnlSight[MOVE_RSH_SIGHT_60][TURN_0][0] = Anim(CRC("sld1_rsh60Rt_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_60][TURN_0][1] = Anim(CRC("sld1_rsh60Lf_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_90][TURN_0][0] = Anim(CRC("sld1_rsh90Rt_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_90][TURN_0][1] = Anim(CRC("sld1_rsh90Lf_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_120][TURN_0][0] = Anim(CRC("sld1_rsh120Rt_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_120][TURN_0][1] = Anim(CRC("sld1_rsh120Lf_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_180][TURN_0][0] = Anim(CRC("sld1_rsh180Rt_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_180][TURN_0][1] = Anim(CRC("sld1_rsh180Lf_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_240][TURN_0][0] = Anim(CRC("sld1_rsh240Rt_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_240][TURN_0][1] = Anim(CRC("sld1_rsh240Lf_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_270][TURN_0][0] = Anim(CRC("sld1_rsh270Rt_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_270][TURN_0][1] = Anim(CRC("sld1_rsh270Lf_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_300][TURN_0][0] = Anim(CRC("sld1_rsh300Rt_toKnlSight"));
    s_StopKnlSight[MOVE_RSH_SIGHT_300][TURN_0][1] = Anim(CRC("sld1_rsh300Lf_toKnlSight"));

    s_StartStdSight[MOVE_RSH_SIGHT][TURN_0][0] = Anim(CRC("sld1_stdSight_toRshRt_N_turn5"));
    s_StartStdSight[MOVE_RSH_SIGHT][TURN_90L][0] = Anim(CRC("sld1_stdSight_toRshRt_W"));
    s_StartStdSight[MOVE_RSH_SIGHT][TURN_90R][1] = Anim(CRC("sld1_stdSight_toRshLf_E"));
    s_StartStdSight[MOVE_RSH_SIGHT][TURN_180R][1] = Anim(CRC("sld1_stdSight_toRshLf_S_CW"));
    s_StartStdSight[MOVE_RSH_SIGHT_60][TURN_0][0] = Anim(CRC("sld1_stdSight_toRsh60Rt"));
    s_StartStdSight[MOVE_RSH_SIGHT_90][TURN_0][0] = Anim(CRC("sld1_stdSight_toRsh90Rt"));
    s_StartStdSight[MOVE_RSH_SIGHT_120][TURN_0][0] = Anim(CRC("sld1_stdSight_toRsh120Rt"));
    s_StartStdSight[MOVE_RSH_SIGHT_180][TURN_0][1] = Anim(CRC("sld1_stdSight_toRsh180Lf"));
    s_StartStdSight[MOVE_RSH_SIGHT_240][TURN_0][1] = Anim(CRC("sld1_stdSight_toRsh240Lf"));
    s_StartStdSight[MOVE_RSH_SIGHT_270][TURN_0][1] = Anim(CRC("sld1_stdSight_toRsh270Lf"));
    s_StartStdSight[MOVE_RSH_SIGHT_300][TURN_0][1] = Anim(CRC("sld1_stdSight_toRsh300Lf"));

    s_StopStdSight[MOVE_RSH_SIGHT][TURN_0][0] = Anim(CRC("sld1_rshRt_toStdSight_N_turn5"));
    s_StopStdSight[MOVE_RSH_SIGHT][TURN_90L][0] = Anim(CRC("sld1_rshRt_toStdSight_W"));
    s_StopStdSight[MOVE_RSH_SIGHT][TURN_90R][0] = Anim(CRC("sld1_rshRt_toStdSight_E"));
    s_StopStdSight[MOVE_RSH_SIGHT][TURN_180L][0] = Anim(CRC("sld1_rshRt_toStdSight_S_CCW"));
    s_StopStdSight[MOVE_RSH_SIGHT][TURN_0][1] = Anim(CRC("sld1_rshLf_toStdSight_N_turn5"));
    s_StopStdSight[MOVE_RSH_SIGHT][TURN_90L][1] = Anim(CRC("sld1_rshLf_toStdSight_W"));
    s_StopStdSight[MOVE_RSH_SIGHT][TURN_90R][1] = Anim(CRC("sld1_rshLf_toStdSight_E"));
    s_StopStdSight[MOVE_RSH_SIGHT][TURN_180L][1] = Anim(CRC("sld1_rshLf_toStdSight_S_CCW"));
    s_StopStdSight[MOVE_RSH_SIGHT_60][TURN_0][0] = Anim(CRC("sld1_rsh60Rt_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_60][TURN_0][1] = Anim(CRC("sld1_rsh60Lf_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_90][TURN_0][0] = Anim(CRC("sld1_rsh90Rt_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_90][TURN_0][1] = Anim(CRC("sld1_rsh90Lf_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_120][TURN_0][0] = Anim(CRC("sld1_rsh120Rt_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_120][TURN_0][1] = Anim(CRC("sld1_rsh120Lf_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_180][TURN_0][0] = Anim(CRC("sld1_rsh180Rt_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_180][TURN_0][1] = Anim(CRC("sld1_rsh180Lf_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_240][TURN_0][0] = Anim(CRC("sld1_rsh240Rt_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_240][TURN_0][1] = Anim(CRC("sld1_rsh240Lf_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_270][TURN_0][0] = Anim(CRC("sld1_rsh270Rt_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_270][TURN_0][1] = Anim(CRC("sld1_rsh270Lf_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_300][TURN_0][0] = Anim(CRC("sld1_rsh300Rt_toStdSight"));
    s_StopStdSight[MOVE_RSH_SIGHT_300][TURN_0][1] = Anim(CRC("sld1_rsh300Lf_toStdSight"));

    s_Move[MOVE_RSH][0] = Anim(CRC("sld1_rshLowRt_trav_half"));
    s_Move[MOVE_RSH][1] = Anim(CRC("sld1_rshLowLf_trav_half"));

    s_MoveUp[MOVE_RSH][0] = Anim(CRC("sld1_rshRt_stairsUp_half"));
    s_MoveUp[MOVE_RSH][1] = Anim(CRC("sld1_rshLf_stairsUp_half"));

    s_MoveDown[MOVE_RSH][0] = Anim(CRC("sld1_rshRt_stairsDown_half"));
    s_MoveDown[MOVE_RSH][1] = Anim(CRC("sld1_rshLf_stairsDown_half"));

    s_Move[MOVE_RSH_SLOW][0] = Anim(CRC("sld1_rshRt_travSlow_half"));
    s_Move[MOVE_RSH_SLOW][1] = Anim(CRC("sld1_rshLf_travSlow_half"));

    s_MoveUp[MOVE_RSH_SLOW][0] = Anim(CRC("sld1_rshRt_stairsUp_half"));
    s_MoveUp[MOVE_RSH_SLOW][1] = Anim(CRC("sld1_rshLf_stairsUp_half"));

    s_MoveDown[MOVE_RSH_SLOW][0] = Anim(CRC("sld1_rshRt_stairsDown_half"));
    s_MoveDown[MOVE_RSH_SLOW][1] = Anim(CRC("sld1_rshLf_stairsDown_half"));

    s_Move[MOVE_RSH_CARRY][0] = Anim(CRC("sld1_carryWalkRt_trav_half"));
    s_Move[MOVE_RSH_CARRY][1] = Anim(CRC("sld1_carryWalkLf_trav_half"));
    s_Move[MOVE_WLK_CARRY][0] = Anim(CRC("sld1_carryWalkRt_trav_slow_half"));
    s_Move[MOVE_WLK_CARRY][1] = Anim(CRC("sld1_carryWalkLf_trav_slow_half"));

    s_MoveUp[MOVE_WLK_CARRY][0] = Anim(CRC("sld1_carryWalkRt_stairsUp_trav_half"));
    s_MoveUp[MOVE_WLK_CARRY][1] = Anim(CRC("sld1_carryWalkLf_stairsUp_trav_half"));

    s_MoveDown[MOVE_WLK_CARRY][0] = Anim(CRC("sld1_carryWalkRt_stairsDown_trav_half"));
    s_MoveDown[MOVE_WLK_CARRY][1] = Anim(CRC("sld1_carryWalkLf_stairsDown_trav_half"));

    s_StartStdCarry[MOVE_RSH_CARRY][TURN_NONE][0] = Anim(CRC("sld1_carryStd_toWalkRt"));

    s_StopStdCarry[MOVE_RSH_CARRY][TURN_NONE][0] = Anim(CRC("sld1_carryWalkRt_toCarryStd"));
    s_StopStdCarry[MOVE_RSH_CARRY][TURN_NONE][1] = Anim(CRC("sld1_carryWalkLf_toCarryStd"));

    s_Move[MOVE_DRAG][0] = Anim(CRC("sld1_OMD_trav_RT"));
    s_Move[MOVE_DRAG][1] = Anim(CRC("sld1_OMD_trav_LF"));

    s_StartStd[MOVE_DRAG][TURN_NONE][0] = Anim(CRC("sld1_OMD_pickup"));

    s_StartDrag[MOVE_DRAG][TURN_NONE][0] = Anim(CRC("sld1_OMD_trav_LF"));
    s_StartDrag[MOVE_DRAG][TURN_NONE][1] = Anim(CRC("sld1_OMD_trav_RT"));
    s_StartDrag[MOVE_DRAG][TURN_0][0] = Anim(CRC("sld1_OMD_trav_LF"));
    s_StartDrag[MOVE_DRAG][TURN_0][1] = Anim(CRC("sld1_OMD_trav_RT"));

    s_StopStd[MOVE_DRAG][TURN_NONE][0] = Anim(CRC("sld1_std_OMD_drop_RT"));
    s_StopStd[MOVE_DRAG][TURN_NONE][1] = Anim(CRC("sld1_std_OMD_drop_LF"));

    s_StopKnl[MOVE_DRAG][TURN_NONE][0] = Anim(CRC("sld1_knl_OMD_drop_RT"));
    s_StopKnl[MOVE_DRAG][TURN_NONE][1] = Anim(CRC("sld1_knl_OMD_drop_LF"));

    s_KnlAdjusts[0][0] = Anim(CRC("sld1_knl_adj_N1"));
    s_KnlAdjusts[0][1] = Anim(CRC("sld1_knl_adj_N2"));
    s_KnlAdjusts[0][2] = Anim(CRC("sld1_knl_adj_N3"));
    s_KnlAdjusts[0][3] = Anim(CRC("sld1_knl_adj_N4"));
    s_KnlAdjusts[0][4] = Anim(CRC("sld1_knl_adj_N5"));
    s_KnlAdjusts[1][0] = Anim(CRC("sld1_knl_adj_W1"));
    s_KnlAdjusts[1][1] = Anim(CRC("sld1_knl_adj_W2"));
    s_KnlAdjusts[1][2] = Anim(CRC("sld1_knl_adj_W3"));
    s_KnlAdjusts[1][3] = Anim(CRC("sld1_knl_adj_W4"));
    s_KnlAdjusts[1][4] = Anim(CRC("sld1_knl_adj_W5"));
    s_KnlAdjusts[2][0] = Anim(CRC("sld1_knl_adj_E1"));
    s_KnlAdjusts[2][1] = Anim(CRC("sld1_knl_adj_E2"));
    s_KnlAdjusts[2][2] = Anim(CRC("sld1_knl_adj_E3"));
    s_KnlAdjusts[2][3] = Anim(CRC("sld1_knl_adj_E4"));
    s_KnlAdjusts[2][4] = Anim(CRC("sld1_knl_adj_E5"));
    s_KnlAdjusts[3][0] = Anim(CRC("sld1_knl_adj_S1"));
    s_KnlAdjusts[3][1] = Anim(CRC("sld1_knl_adj_S2"));
    s_KnlAdjusts[3][2] = Anim(CRC("sld1_knl_adj_S3"));
    s_KnlAdjusts[3][3] = Anim(CRC("sld1_knl_adj_S4"));
    s_KnlAdjusts[3][4] = Anim(CRC("sld1_knl_adj_S5"));

    s_StdAdjusts[0][0] = Anim(CRC("sld1_std_adj_N1"));
    s_StdAdjusts[0][1] = Anim(CRC("sld1_std_adj_N2"));
    s_StdAdjusts[0][2] = Anim(CRC("sld1_std_adj_N3"));
    s_StdAdjusts[0][3] = Anim(CRC("sld1_std_adj_N4"));
    s_StdAdjusts[0][4] = Anim(CRC("sld1_std_adj_N5"));
    s_StdAdjusts[1][0] = Anim(CRC("sld1_std_adj_W1"));
    s_StdAdjusts[1][1] = Anim(CRC("sld1_std_adj_W2"));
    s_StdAdjusts[1][2] = Anim(CRC("sld1_std_adj_W3"));
    s_StdAdjusts[1][3] = Anim(CRC("sld1_std_adj_W4"));
    s_StdAdjusts[1][4] = Anim(CRC("sld1_std_adj_W5"));
    s_StdAdjusts[2][0] = Anim(CRC("sld1_std_adj_E1"));
    s_StdAdjusts[2][1] = Anim(CRC("sld1_std_adj_E2"));
    s_StdAdjusts[2][2] = Anim(CRC("sld1_std_adj_E3"));
    s_StdAdjusts[2][3] = Anim(CRC("sld1_std_adj_E4"));
    s_StdAdjusts[2][4] = Anim(CRC("sld1_std_adj_E5"));
    s_StdAdjusts[3][0] = Anim(CRC("sld1_std_adj_S1"));
    s_StdAdjusts[3][1] = Anim(CRC("sld1_std_adj_S2"));
    s_StdAdjusts[3][2] = Anim(CRC("sld1_std_adj_S3"));
    s_StdAdjusts[3][3] = Anim(CRC("sld1_std_adj_S4"));
    s_StdAdjusts[3][4] = Anim(CRC("sld1_std_adj_S5"));

    s_IdleHitAnims[IDLE_STD] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_KNL] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_KNL_SIGHT] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_KNL_SIGHT_SHIFT_L] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_KNL_SIGHT_SHIFT_R] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_SHIFT_L] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_SHIFT_R] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_KNL_SIGHT_OC] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_KNL_SIGHT_OC_L] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_KNL_SIGHT_OC_R] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_OC] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_OC_L] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_OC_R] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_KNL_SIGHT_PIN] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_PIN] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_PIN_L] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_STD_SIGHT_PIN_R] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_KNL_PASS_L] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_KNL_PASS_R] = Anim(CRC("sld1_knl_bullet2"));
    s_IdleHitAnims[IDLE_STD_PASS_L] = Anim(CRC("sld1_std_bullet2"));
    s_IdleHitAnims[IDLE_STD_PASS_R] = Anim(CRC("sld1_std_bullet2"));

    s_MoveHitAnims[MOVE_WLK] = Anim(CRC("sld1_wlkRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH] = Anim(CRC("sld1_rshLowRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SLOW] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RUN] = Anim(CRC("sld1_runRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT_60] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT_90] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT_120] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT_180] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT_240] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT_270] = Anim(CRC("sld1_rshRt_bullet1"));
    s_MoveHitAnims[MOVE_RSH_SIGHT_300] = Anim(CRC("sld1_rshRt_bullet1"));

    s_CornerFire[0] = Anim(CRC("sld1_knlSight_toKnlSight_corner_W"));
    s_CornerFire[1] = Anim(CRC("sld1_knlSight_toKnlSight_corner_E"));
    s_CornerFire[2] = Anim(CRC("sld1_knlSight_toStdSight_152_Lf"));
    s_CornerFire[3] = Anim(CRC("sld1_knlSight_toStdSight_152_Rt"));

    s_CornerFireIdle[0] = IDLE_KNL_SIGHT;
    s_CornerFireIdle[1] = IDLE_KNL_SIGHT;
    s_CornerFireIdle[2] = IDLE_STD_SIGHT;
    s_CornerFireIdle[3] = IDLE_STD_SIGHT;

    s_Move[MOVE_WLK_TAGGED][0] = Anim(CRC("sld1_tagged_wlkRt_trav_half"));
    s_Move[MOVE_WLK_TAGGED][1] = Anim(CRC("sld1_tagged_wlkLf_trav_half"));

    s_StartStdTagged[MOVE_WLK_TAGGED][TURN_0][0] = Anim(CRC("sld1_tagged_toWlkRt_N_turn5"));
    s_StartStdTagged[MOVE_WLK_TAGGED][TURN_90L][0] = Anim(CRC("sld1_tagged_toWlkRt_W"));
    s_StartStdTagged[MOVE_WLK_TAGGED][TURN_90R][0] = Anim(CRC("sld1_tagged_toWlkRt_E"));
    s_StartStdTagged[MOVE_WLK_TAGGED][TURN_180R][0] = Anim(CRC("sld1_tagged_toWlkRt_S_CW"));

    s_StopStd[MOVE_WLK_TAGGED][TURN_NONE][0] = Anim(CRC("sld1_taggedWlkRt_toStd_N"));
    s_StopStd[MOVE_WLK_TAGGED][TURN_NONE][1] = Anim(CRC("sld1_taggedWlkLf_toStd_N"));

    s_GrenadePos[0][0] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS], "sld1_ct_rt_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));
    s_GrenadePos[0][1] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS], "sld1_ct_rt_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));
    s_GrenadePos[1][0] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS_LOW], "sld1_ct_rt_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));
    s_GrenadePos[1][1] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS_LOW], "sld1_ct_rt_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));
    s_GrenadePos[2][0] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS_LEFT], "sld1_ct_lf_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));
    s_GrenadePos[2][1] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS_LEFT], "sld1_ct_lf_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));
    s_GrenadePos[3][0] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS_RIGHT], "sld1_ct_rt_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));
    s_GrenadePos[3][1] =
            GetGrenadePos(s_Triggers[IDLE_KNL][TRIGGER_TOSS_RIGHT], "sld1_ct_rt_wrist_eff", ZeroVector3(0.0f, 0.0f, 0.0f));

    // What a carried man plays while who carries him plays the other
    static constexpr CRC aBodyAnims[][2] = {
            {CRC("sld1_carryKnl_idle_body"), CRC("sld1_carryKnl_idle")},
            {CRC("sld1_carryKnl_toCarryStd_body"), CRC("sld1_carryKnl_toCarryStd")},
            {CRC("sld1_carryStd_idle_body"), CRC("sld1_carryStd_idle")},
            {CRC("sld1_carryStd_toCarryKnl_body"), CRC("sld1_carryStd_toCarryKnl")},
            {CRC("sld1_carryStd_toCarryStd_E_body"), CRC("sld1_carryStd_toCarryStd_E")},
            {CRC("sld1_carryStd_toCarryStd_SCCW_body"), CRC("sld1_carryStd_toCarryStd_SCCW")},
            {CRC("sld1_carryStd_toCarryStd_SCW_body"), CRC("sld1_carryStd_toCarryStd_SCW")},
            {CRC("sld1_carryStd_toCarryStd_W_body"), CRC("sld1_carryStd_toCarryStd_W")},
            {CRC("sld1_carryStd_toWalkRt_body"), CRC("sld1_carryStd_toWalkRt")},
            {CRC("sld1_carryStd_turn_body"), CRC("sld1_carryStd_turn")},
            {CRC("sld1_carryWalkLf_toCarryStd_body"), CRC("sld1_carryWalkLf_toCarryStd")},
            {CRC("sld1_carryWalkRt_toCarryStd_body"), CRC("sld1_carryWalkRt_toCarryStd")},
            {CRC("sld1_carryWalkLf_trav_half_body"), CRC("sld1_carryWalkLf_trav_half")},
            {CRC("sld1_carryWalkLf_trav_slow_half_body"), CRC("sld1_carryWalkLf_trav_slow_half")},
            {CRC("sld1_carryWalkRt_trav_half_body"), CRC("sld1_carryWalkRt_trav_half")},
            {CRC("sld1_carryWalkRt_trav_slow_half_body"), CRC("sld1_carryWalkRt_trav_slow_half")},
            {CRC("sld1_carryWalkLf_trav_half_body"), CRC("sld1_carryWalkLf_stairsUp_trav_half")},
            {CRC("sld1_carryWalkLf_trav_slow_half_body"), CRC("sld1_carryWalkLf_stairsDown_trav_half")},
            {CRC("sld1_carryWalkRt_trav_half_body"), CRC("sld1_carryWalkRt_stairsUp_trav_half")},
            {CRC("sld1_carryWalkRt_trav_slow_half_body"), CRC("sld1_carryWalkRt_stairsDown_trav_half")},
    };
    for (const auto &names : aBodyAnims)
        s_BodyAnims.Insert(Anim(names[0]), names[1]);
    static constexpr CRC aBodyCinAnims[][2] = {
            {CRC("sld1_carryKnl_toCarrySecure_body"), CRC("sld1_carryKnl_toCarrySecure")},
            {CRC("sld1_aid_toCarryKnl_body"), CRC("sld1_aid_toCarryKnl")},
            {CRC("sld1_aid_death_toSecure_body"), CRC("sld1_aid_death_toSecure")},
            {CRC("sld1_aid_lives_toSecure_body"), CRC("sld1_aid_lives_toSecure")},
            {CRC("sld1_carryStd_into_humvee_body"), CRC("sld1_carryStd_into_humvee")},
            {CRC("sld1_carryStd_into_bus_body"), CRC("sld1_carryStd_into_bus")},
            {CRC("sld1_carry_load_M923_body"), CRC("sld1_carry_load_M923")},
    };
    for (const auto &names : aBodyCinAnims)
        s_BodyCinAnims.Insert(names[0], names[1]);
}

void CSoldier::FreeTables() {
    s_BodyAnims.RemoveAll();
    s_BodyCinAnims.RemoveAll();
    s_bTblInit = false;
    for (auto &row : s_Transitions)
        for (auto *&pBlock : row) {
            if (pBlock && pBlock != &s_TransDummy)
                delete[] reinterpret_cast<CAnimation **>(pBlock);
            pBlock = &s_TransDummy;
        }
}

// Moves a part along an axis' line until it is next to a point
static ZeroMatrix SlideAlong(const ZeroMatrix &matrix, const ZeroVector3 &point) {
    ZeroMatrix m = matrix;
    const ZeroVector3 axis = ToVector3(m.front___), way = point - ToVector3(m.posit___);
    m.posit___ = ZeroVector4(ToVector3(m.posit___) + axis * way.Dot(axis), m.posit___.w);
    return m;
}

void CSoldier::HandleEvent(CRC event, CRC params) {
    if (_bSkipAllEvents)
        return;
    const auto Door = [this](const char *sDoor, float fVel) {
        SwingDoor(sDoor, ZeroVector3(0.0f, 1.0f, 0.0f), 1.57f, fVel, false);
    };
    const auto GetDrag = [this]() -> CAIBuddyTeamDragAction * { return _pAISoldier->GetTeam()->GetRoot()->GetBuddyTeamDragPtr(); };
    switch (event.crc) {
    case CRC("rifle_grab").crc:
        MoveWeapon(LOCATION_HANDS);
        break;
    case CRC("rifle_release").crc:
        MoveWeapon(LOCATION_BACK);
        break;
    case CRC("show_gun").crc:
        _pPrimaryWeapon->SetHidden(false);
        break;
    case CRC("hide_gun").crc:
        _pPrimaryWeapon->SetHidden(true);
        break;
    case CRC("get_left_part").crc:
        GrabLeft(params);
        break;
    case CRC("get_right_part").crc:
        GrabRight(params);
        break;
    case CRC("release_left_part").crc:
        ReleaseLeft();
        break;
    case CRC("release_right_part").crc:
        ReleaseRight();
        break;
    case CRC("hide_part").crc:
        HidePart(params);
        break;
    case CRC("show_part").crc:
        UnHidePart(params);
        break;
    case CRC("reload").crc:
        SoldierReload();
        break;
    case CRC("reload_projectile").crc:
        SoldierReloadProjectile();
        break;
    case CRC("projectile_grab").crc:
        GrabProjectile();
        break;
    case CRC("projectile_place").crc:
        PlaceProjectile();
        break;
    case CRC("rpg_constrain").crc:
        _bConstrainProjectile = true;
        break;
    case CRC("shoot_projectile").crc:
        ShootProjectile(params);
        break;
    case CRC("grenade_load").crc:
        GrabGrenade(false);
        break;
    case CRC("grenade_loadleft").crc:
        GrabGrenade(true);
        break;
    case CRC("grenade_toss").crc:
        TossGrenade();
        break;
    case CRC("crewserve_eqip").crc:
        MountGun(false);
        break;
    case CRC("hm_mountgun").crc:
        MountGun(true);
        break;
    case CRC("crewserve_uneqip").crc:
    case CRC("hm_unmountgun").crc:
        UnmountGun();
        break;
    case CRC("omd_grab").crc:
        if (CAIBuddyTeamDragAction *pDrag = GetDrag())
            pDrag->GrabBody();
        break;
    case CRC("omd_drop").crc:
        if (CAIBuddyTeamDragAction *pDrag = GetDrag())
            pDrag->ReleaseBody();
        break;
    case CRC("breach_0").crc:
    case 0x76a34c27:
    case 0x8e0050a6:
    case 0xcb24710f:
        CAITeamClimbStairsAction::BreachKill(_pAISoldier);
        break;
    case CRC("macro_event").crc:
        TriggerMacroEvent(params);
        break;
    case CRC("die").crc:
        SoldierDieComplete();
        break;
    case CRC("map_grab").crc:
        local_players::ForEach([&] { CHUDGPSManager::Get().GrabGPS(this); });
        break;
    case CRC("map_release").crc:
        local_players::ForEach([&] { CHUDGPSManager::Get().ReleaseGPS(this); });
        break;
    case CRC("camera_attach").crc:
        local_players::ForEach([&] {
            if (!(CHUDCmd::Get()._Flags & CHUDCmd::CINERACTIVE_MODE) && !CScriptManager::Get()._bGameOver &&
                    _pAISoldier->_pCore->_pControllingPlayer == CPlayerManager::Get().GetLocalPlayer())
                g_CameraManager->BeginGPSFlyin(this);
        });
        break;
    case CRC("camera_detach").crc:
        local_players::ForEach([&] { CHUDCmd::Get().SoldierEndGPS(this); });
        break;
    case CRC("hidehead").crc:
        local_players::ForEach([&] {
            if (g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE && CHUDCmd::Get()._pViewedCore &&
                    SoldierOf(CHUDCmd::Get()._pViewedCore) == this && !CReplayManager::Get()._pPlaybackData) {
                _HideHead = true;
                _HeadHider = static_cast<uint8_t>(local_players::Current());
                _AnimHead->SetHidden(true);
            }
        });
        break;
    case CRC("update_drawer").crc:
        // The drawer of what he is at follows his hand
        if (CProp *pProp = GetProp())
            if (ZeroObject *pDrawer = static_cast<ZeroObject *>(pProp->Find(CRC("p_drawer_locator")))) {
                pDrawer->SetLocalMatrix(SlideAlong(pDrawer->_WorldMtx, ToVector3(_pCtLeftHand->_WorldMtx.posit___)) *
                        pDrawer->GetParent()->_WorldMtx.GetInverse());
                pDrawer->UpdateWorldMatrix(true);
            }
        break;
    // The doors of cars (the names of the events are not known)
    case 0xca72dfff:
        Door("humvee_detailed_FL_door_sel2", -45.0f);
        break;
    case 0xe778f446:
        Door("humvee_detailed_FL_door_sel2", -15.0f);
        break;
    case 0x43d840e1:
        Door("humvee_detailed_FL_door_sel2", 15.0f);
        break;
    case 0x88ed582d:
        Door("humvee_detailed_FL_door_sel2", 45.0f);
        break;
    case 0xe21cfe9b:
        Door("humvee_detailed_RL_door_sel2", -45.0f);
        break;
    case 0x3633a4c5:
        Door("humvee_detailed_RL_door_sel2", 45.0f);
        break;
    case 0x50904dc5:
        Door("humvee_detailed_RL_door_sel3", -45.0f);
        break;
    case 0x81b28184:
        Door("humvee_detailed_RL_door_sel3", 45.0f);
        break;
    case 0x6e41fc51:
        Door("RB_Door_Locator", -45.0f);
        break;
    case 0x1f03ce0f:
        Door("RB_Door_Locator", 45.0f);
        break;
    // Nothing happens at these
    case 0x26586072:
    case 0x3bf780d1:
    case 0x81276df9:
    case 0xa820e4d7:
    case 0xb3ad66d1:
    case 0xf685680b:
        break;
    default:
        CHuman::HandleEvent(event, params);
        break;
    }
}

void CSoldier::SkipIdles() {
    while (_pAnim && (_pAnim->_Mode == MODE_IDLE || _pAnim->_Mode == MODE_CUSTOM_IDLE || _pAnim->_Mode == MODE_CIN_IDLE) &&
            _pAnim->_Next) {
        const float blend = _pAnim->_OutBlend <= _pAnim->_InBlend ? _pAnim->_InBlend : _pAnim->_OutBlend;
        RemoveAnim();
        if (_pAnim->_InBlend < blend)
            _pAnim->_InBlend = blend;
    }
    if (_CustomIdle && _pAnim && _pAnim->_Mode == MODE_CUSTOM && !_pAnim->_Next)
        QueueAnim(MODE_CUSTOM_IDLE, IDLE_NONE, 0.0f, 0.0f, _CustomIdle, nullptr, 0.0f, 1.0f, 1.0f);
    if (_pAnim && _pAnim->_Mode == MODE_IDLE)
        ProcessIdle();
    if (_pAnim && _bTurnTweak && _pAnim->_Mode != MODE_TURN && _pAnim->_Mode != MODE_START && _pAnim->_Mode != MODE_ADJUST) {
        _bTurnTweak = false;
        _bClearTweaks = true;
    }
}

bool CSoldier::CreateTransition(TIdlePosture from0, TIdlePosture to0, CHuman::TTurn turn1, CHuman::TTurn turn2,
        float blend, float inBlend) {
    TIdlePosture from = from0, from2, to2 = Unsighted(to0);
    const auto Table = [](TIdlePosture a, TIdlePosture b, int turn) { return (*s_Transitions[a][b])[turn]; };
    const auto Out = [&] { return to2 != to0 ? SIGHT_BLEND : 0.0f; };
    float transBlend;
    // An animation of the table, blended with that of its 60 degree table by the weapon's part
    const auto Queue = [&](TAnimMode mode, TIdlePosture idle, float in, float out, TIdlePosture a, TIdlePosture b) {
        CAnimation *anim = Table(a, b, 0), *anim60 = s_Transitions60[a][b];
        if (!anim60 || transBlend <= 0.0f)
            QueueAnim(mode, idle, in, out, anim, nullptr, 0.0f, 1.0f, 1.0f);
        else if (transBlend == 1.0f)
            QueueAnim(mode, idle, in, out, anim60, nullptr, 0.0f, 1.0f, 1.0f);
        else
            QueueAnim(mode, idle, in, out, anim, anim60, transBlend, 1.0f, 1.0f);
    };
    const auto QueueTurn = [&](TAnimMode mode, TIdlePosture idle, float out, TIdlePosture a, TIdlePosture b) {
        QueueAnim(mode, idle, inBlend, out, Table(a, b, turn1), Table(a, b, turn2), blend, 1.0f, 1.0f);
        inBlend = 0.0f;
    };
    const auto IsRadioPosture = [](TIdlePosture idle) { return idle >= IDLE_KNL_RADIO && idle <= IDLE_STD_RADIO_LISTEN; };
    // After this one nothing turns
    const CAnimation *const pRecover = Table(IDLE_RECOVER, IDLE_KNL_SIGHT, 0);
    bool bResult;
    for (;;) {
        bResult = true;
        from2 = Unsighted(from);
        if (from == to0 || from == from2) {
            if (IsRadio(from2))
                inBlend = 1.0f;
        } else {
            inBlend = SIGHT_BLEND;
        }
        transBlend = _TransitionBlend;
        const unsigned side = _pAISoldier->_Side;
        if ((side >= 32 || CRulesManager::Get()._RuleTypes[side] == 1) && (IsRadioPosture(from2) || IsRadioPosture(to2)))
            transBlend = 1.0f;
        if (from2 != to2 && turn1 == TURN_NONE && (Table(from, to2, 0) || Table(from2, to0, 0) || Table(from2, to2, 0))) {
            if (Table(from, to2, 0))
                Queue(MODE_TRANSITION, to0, inBlend, Out(), from, to2);
            else if (Table(from2, to0, 0))
                Queue(MODE_TRANSITION, to0, inBlend, 0.0f, from2, to0);
            else
                Queue(MODE_TRANSITION, to0, inBlend, Out(), from2, to2);
            inBlend = 0.0f;
            bResult = _pAnimLast->_pAnim != pRecover;
            break;
        }
        if (turn1 != TURN_NONE) {
            if (Table(from, to0, turn1) && Table(from, to0, turn2)) {
                QueueTurn(MODE_TRANSITION, to0, 0.0f, from, to0);
                break;
            }
            if (Table(from2, to2, turn1) && Table(from2, to2, turn2)) {
                QueueTurn(MODE_TRANSITION, to0, Out(), from2, to2);
                break;
            }
        }
        if ((from2 == IDLE_KNL || from2 == IDLE_STD) && (to2 == IDLE_KNL || to2 == IDLE_STD)) {
            if (from2 != to2)
                QueueTurn(MODE_TRANSITION, to0, Out(), from2, to2);
            else if (turn1 != TURN_NONE)
                QueueTurn(from == to0 ? MODE_TURN : MODE_TRANSITION, to0, 0.0f, to0, to0);
            else if (from != to0)
                inBlend = 1.0f;
            break;
        }
        if (from2 == IDLE_STD_CARRY && to2 == IDLE_STD_CARRY) {
            if (turn1 != TURN_NONE)
                QueueTurn(MODE_TRANSITION, IDLE_STD_CARRY, 0.0f, IDLE_STD_CARRY, IDLE_STD_CARRY);
            break;
        }
        bResult = false;
        if (turn1 != TURN_NONE && ((from == IDLE_KNL_SIGHT_OC && to2 == IDLE_KNL) ||
                                          (from >= IDLE_STD_SIGHT_OC && from <= IDLE_STD_SIGHT_OC_R && to2 == IDLE_STD)))
            break;
        if (from2 == to2)
            break;
        if (from2 >= SLD_IDLE_SECONDARY) {
            if (to2 >= SLD_IDLE_SECONDARY && Table(from2, to2, 0)) {
                Queue(MODE_TRANSITION, to2, inBlend, 0.0f, from2, to2);
                break;
            }
            // Up to the posture that this one belongs to and on from there
            if (const TIdlePosture parent = s_Parents[from2]; parent != IDLE_NONE) {
                Queue(MODE_TRANSITION, parent, inBlend, 0.0f, from2, parent);
                if (_pAnimLast->_pAnim == pRecover) {
                    CreateTransition(parent, to0, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
                    return false;
                }
                from = parent;
                inBlend = 0.0f;
                continue;
            }
        }
        if (to2 >= SLD_IDLE_SECONDARY && s_Parents[to2] != IDLE_NONE) {
            // Down from the posture that the wanted one belongs to
            bResult = CreateTransition(from2, s_Parents[to2], turn1, turn2, blend, inBlend);
            Queue(MODE_TRANSITION, to2, _pAnimLast->_InBlend, Out(), s_Parents[to2], to2);
            inBlend = 0.0f;
        }
        break;
    }
    if (_pAnimLast && _pAnimLast->_Mode == MODE_IDLE && _pAnimLast->_Idle == to0 && inBlend == 0.0f)
        return bResult;
    if (inBlend != 0.0f && _pAnimLast != _pAnim) {
        if (_pAnimLast->_OutBlend < inBlend)
            _pAnimLast->_OutBlend = inBlend;
        inBlend = 0.0f;
    }
    Queue(MODE_IDLE, to0, inBlend, 0.0f, to0, to0);
    return bResult;
}

void CSoldier::ProcessIdle() {
    if (_DmgState >= DMG_IMMOBILE)
        return;
    float delta = 0.0f, blend = 0.0f;
    TTurn turn1 = TURN_NONE, turn2 = TURN_NONE;
    if (_HasRequestedDir) {
        delta = SubtractAngles(_CurAngle, _RequestedDir);
        if (delta < -1.5707964f) {
            blend = (delta + 3.1415927f) * 0.63661975f;
            turn1 = TURN_180L;
            turn2 = TURN_90L;
        } else if (delta < -0.01f) {
            blend = (delta + 1.5707964f) * 0.63661975f;
            turn1 = TURN_90L;
            turn2 = TURN_0;
        } else if (delta > 1.5707964f) {
            blend = (delta - 1.5707964f) * 0.63661975f;
            turn1 = TURN_90R;
            turn2 = TURN_180R;
        } else if (delta > 0.01f) {
            blend = delta * 0.63661975f;
            turn1 = TURN_0;
            turn2 = TURN_90R;
        }
    }
    const TIdlePosture from = _pAnimLast->_Idle;
    if (from == _IdleReq && std::fabs(delta) <= 0.05f) {
        _HasRequestedDir = false;
        return;
    }
    if (CreateTransition(from, _IdleReq, turn1, turn2, blend, 1.0f))
        _HasRequestedDir = false;
    if (_pAnim->_Next)
        RemoveAnim();
    if (_pAnimLast->_Idle == _IdleReq && _bClearTweaks) {
        _bClearTweaks = false;
        _bTargetHead = true;
        _bTurnTweak = true;
        _TargetDir = ZeroVector3(Zero_sin(_RequestedDir), 0.0f, Zero_cos(_RequestedDir));
    }
}

static float Acosf(float a) {
    return a <= -1.0f ? 3.1415927f : a >= 1.0f ? 0.0f : Zero_acos(a);
}

static float GetSpeedXBody(float delta) {
    const float speed = std::fabs(delta) * 1.8f + 0.1f;
    return speed + speed;
}

static float GetSpeedYBody(float angle) {
    const float speed = std::fabs(angle) * 1.8f + 0.1f;
    return speed + speed;
}

static float GetSpeedYHead(float angle) {
    const float speed = std::fabs(angle) * 1.8f + 0.1f;
    return speed + speed;
}

void CSoldier::SetIsBody(bool body, CSoldier *carrier, bool interpolate) {
    const bool bWasBody = _bBody;
    _bBody = body;
    if (!body) {
        if (bWasBody)
            _bDropped = true;
        return;
    }
    if (bWasBody)
        return;
    if (!interpolate) {
        _BodyTime = 1.25f;
        return;
    }
    // From the pose that he is in, relative to who takes him
    _BodyTime = 0.0f;
    _Objects[1]->SetLocalMatrix(_Objects[1]->_WorldMtx * carrier->_WorldMtx.GetInverse());
    for (int i = 1; i < _Animations->_BoneCount; i++)
        if (const ZeroObject *pObject = _Objects[i]) {
            _OldPos[i] = ToVector3(pObject->_LocalMtx.posit___);
            _OldRot[i] = ZeroQuaternion(pObject->_LocalMtx);
        }
}

void CSoldier::SetCarriedBody(CCore *pBody) {
    if (!pBody && _pCarriedBody)
        if (CSoldier *pSoldier = SoldierOf(_pCarriedBody)) {
            if (pSoldier->_bBody)
                pSoldier->_bDropped = true;
            pSoldier->_bBody = false;
        }
    _bDropping = false;
    _pCarriedBody = pBody;
}

// Whether the bones that only show from near can keep their default pose
static bool IsFarOff(const ZeroObject *pHead) {
    const local_players::Scope nearest(split_screen::GetNearest(pHead->_WorldMtx.posit___));
    const ZeroCamera *pCamera = ZeroVideo::GetVideo()->_pCamera;
    if (!pCamera)
        return false;
    const ZeroVector3 to = ToVector3(pCamera->_WorldMtx.posit___) - ToVector3(pHead->_WorldMtx.posit___);
    return std::sqrt(to.x * to.x + to.y * to.y + to.z * to.z) / pCamera->viewport.zoomFactor > ANIM_LOD_DISTANCE;
}

void CSoldier::UpdateBody(const ZeroVector3 &pos, float angle, CAnimation *anim, CAnimation *anim2, float blend,
        float time, float dt) {
    ZeroMatrix m = YawMatrix(angle);
    m.posit___ = ZeroVector4(pos, 1.0f);
    _CurPos = pos;
    _CurAngle = 0.0f - angle;
    SetLocalMatrix(m);
    const CAnimTrack *root = TrackOf(_pAnim->_pAnim, 1);
    const ZeroVector3 end = root->GetPosition(1.0f, &_Animations->_pBones[1]._DefPos);
    const ZeroVector3 start = root->GetPosition(0.0f, &_Animations->_pBones[1]._DefPos);
    _GroinPos = m.TransformVector(Mix(start, end, time));
    const bool bFar = IsFarOff(_pCtHead), bFade = _BodyTime < 0.25f;
    for (int i = 1; i < _Animations->_BoneCount; i++) {
        const CAnimBone &bone = _Animations->_pBones[i];
        if (bFar && s_LODBones[i]) {
            _Pos[i] = bone._DefPos;
            _Rot[i] = bone._DefRot;
            continue;
        }
        const CAnimTrack *track = TrackOf(anim, i);
        ZeroVector3 p = track->GetPosition(time, &bone._DefPos);
        ZeroQuaternion r = track->GetRotation(time, &bone._DefRot);
        if (blend > 0.0f) {
            track = TrackOf(anim2, i);
            p = Mix(p, track->GetPosition(time, &bone._DefPos), blend);
            r = Interpolate(r, track->GetRotation(time, &bone._DefRot), blend);
        }
        if (bFade) {
            const float t = _BodyTime * 4.0f;
            p = Mix(_OldPos[i], p, t);
            r = Interpolate(_OldRot[i], r, t);
        }
        _Pos[i] = p;
        _Rot[i] = r;
    }
    if (bFade)
        _BodyTime = dt + _BodyTime;
    UpdateHuman(dt, true);
}

// How high what a man who is carried upstairs leans on lies: 0 at the height of his hips, 1 straight below
static float GetUpstairsBlend(const CSoldier &soldier) {
    const ZeroVector3 hip = ToVector3(soldier._pCog->_WorldMtx.posit___), right = ToVector3(soldier._WorldMtx.right___);
    const ZeroVector3 above = hip + right + ZeroVector3(0.0f, 0.2f, 0.0f), beside = hip + right + ZeroVector3(0.0f, -0.5f, 0.0f);
    const ZeroVector3 below(hip.x, hip.y - 1.1f, hip.z);
    CHavokUtils::CCastResult result(1);
    if (!CHavokUtils::CastRay(above, beside, result, HK_LAYER_RAYCAST_STATICONLY, 0) &&
            !CHavokUtils::CastRay(beside, below, result, HK_LAYER_RAYCAST_STATICONLY, 0))
        return 1.0f;
    const ZeroVector3 &point = result._kPoint;
    return std::clamp(Zero_asin((hip.y - point.y) / Magnitude(point - hip)) * 0.63661975f, 0.0f, 1.0f);
}

// The part of an animation's second one that the place he is in decides; returns whether he is carried upstairs
static bool UpdatePlaceBlend(CSoldier &soldier, bool bLimit, float dt) {
    CHuman::CAnim &anim = *soldier._pAnim;
    if (anim._BlendType == CHuman::BLEND_STAIRS) {
        anim._Blend = soldier._StairsBlend;
        return false;
    }
    if (!anim._pAnim2 || !(anim._pAnim2->_NameCRC == CRC("sld1_mediccarry_upstairs")))
        return false;
    float blend = GetUpstairsBlend(soldier);
    if (bLimit) {
        const float step = dt * 2.0f;
        blend = std::max(blend, soldier._StairsBlend - step);
        blend = std::min(blend, soldier._StairsBlend + step);
    }
    anim._Blend = soldier._StairsBlend = blend;
    return true;
}

// One of the angles of his aim, brought nearer to where it has to be
static void UpdateTweak(float &tweak, float &speed, float target, float dt, float tweakSpeed,
        float (*pGetSpeed)(float)) {
    if (std::fabs(tweak - target) < 0.001f) {
        speed = 0.0f;
        return;
    }
    float delta = target - tweak;
    speed = dt * tweakSpeed * ACCEL_BODY + speed;
    if (const float limit = pGetSpeed(delta); limit < speed)
        speed = limit;
    const float step = speed * dt * tweakSpeed;
    if (delta < 0.0f - step)
        delta = 0.0f - step;
    if (step < delta)
        delta = step;
    tweak = delta + tweak;
}

// The left arm onto the weapon: shoulder and elbow bend in the arm's plane until the wrist is as far off as the place
// for it, then the shoulder turns the plane onto it
void CSoldier::ReachForWeapon() {
    ZeroVector3 grip = _Pos[s_iIK];
    if (_pCurrentWeapon) {
        const WEAPON_TYPE type = _pCurrentWeapon->_Type;
        if (type == WEAPON_M4GR || type == WEAPON_M4GR_1 || type == WEAPON_M4GR_2 || type == WEAPON_M4GR_MILES ||
                type == WEAPON_HKG3GR) {
            grip.y = grip.y - 0.035f;
            grip.z = grip.z - 0.002f;
        }
    }
    const ZeroVector3 place = ZeroMatrix(_Rot[s_iGun], ZeroVector4(_Pos[s_iGun], 1.0f)).TransformVector(grip);
    const ZeroVector3 target = _Rot[s_iClav].UnrotateVector(place - _Pos[s_iClav]);
    const ZeroMatrix shoulder(_Rot[s_iShoulder], ZeroVector4(_Pos[s_iShoulder], 1.0f));
    const ZeroMatrix elbow = ZeroMatrix(_Rot[s_iElbow], ZeroVector4(_Pos[s_iElbow], 1.0f)) * shoulder;
    const ZeroVector3 wrist = elbow.TransformVector(_Pos[s_iWrist]);
    const ZeroVector3 way = target - wrist;
    if (Magnitude(way) <= 0.001f)
        return;
    const ZeroVector3 from = ToVector3(shoulder.posit___), joint = ToVector3(elbow.posit___);
    const ZeroVector3 upper = joint - from, fore = wrist - joint, reach = wrist - from, toTarget = target - from;
    const ZeroVector3 normal = upper.Cross(fore).GetNormalize();
    const ZeroVector3 dir = (target - normal * way.Dot(normal) - from).GetNormalize();
    const float c = Magnitude(reach), a = Magnitude(upper), b = Magnitude(fore), t = Magnitude(toTarget);
    const float a2 = a * a, b2 = b * b, c2 = c * c, t2 = t * t;
    float swing = Acosf(reach.Dot(dir) / c);
    const float elbowNow = Acosf((a2 + b2 - c2) / (b * a * 2.0f)), elbowNew = Acosf((a2 + b2 - t2) / (b * a * 2.0f));
    const float shoulderNow = Acosf((c2 + a2 - b2) / (a * c * 2.0f)), shoulderNew = Acosf((t2 + a2 - b2) / (t * a * 2.0f));
    if (reach.Cross(dir).Dot(normal) < 0.0f)
        swing = 0.0f - swing;
    const ZeroVector3 axis = shoulder.UnrotateVector(normal);
    _Rot[s_iShoulder] = _Rot[s_iShoulder] * ZeroQuaternion(axis, shoulderNow + swing - shoulderNew);
    _Rot[s_iElbow] = _Rot[s_iElbow] * ZeroQuaternion(axis, elbowNow - elbowNew);
    const float off = -Acosf(toTarget.Dot(dir) / t);
    if (std::fabs(off) > 0.0001f)
        _Rot[s_iShoulder] = _Rot[s_iShoulder] *
                ZeroQuaternion(shoulder.UnrotateVector(toTarget.Cross(dir).GetNormalize()), off);
}

// Whom he carries, in the animation that belongs to his own
void CSoldier::UpdateCarriedBody(float dt) {
    CSoldier *pBody = SoldierOf(_pCarriedBody);
    CAnimation *anim = nullptr, *anim2 = nullptr;
    float blend = 0.0f;
    if (const auto *node = s_BodyAnims.Find(_pAnim->_pAnim->_NameCRC)) {
        anim = node->info;
        if (_pAnim->_pAnim2)
            if (const auto *node2 = s_BodyAnims.Find(_pAnim->_pAnim2->_NameCRC))
                anim2 = node2->info;
        blend = anim2 ? _pAnim->_Blend : 0.0f;  // (the original has an uninitialised one when it finds none)
    } else if (const auto *cinNode = s_BodyCinAnims.Find(_pAnim->_pAnim->_NameCRC)) {
        CCinematicData *pData = CCinematicData::Find(_cCinematicAnimSet);
        anim = (pData ? &pData->_SoldierAnims : _Animations)->Find(cinNode->info);
    }
    if (!anim) {
        if (pBody->_bBody)
            pBody->_bDropped = true;
        pBody->_bBody = false;
        return;
    }
    pBody->SetIsBody(true, this, true);
    pBody->UpdateBody(_CurPos, _CurAngle, anim, anim2, blend, _pAnim->_Time / _pAnim->_Duration, dt);
}

void CSoldier::Tick(float dt) {
    if (!_pAnim)
        return;
    if (IsMoving())
        dt = _MovingTimeScale * dt;
    SkipIdles();
    const float time = _pAnim->_Time + dt;
    const bool bUpstairs = UpdatePlaceBlend(*this, true, dt);
    if (time < _pAnim->_Duration) {
        ApplyAnimation(time);
    } else {
        const float rest = time - _pAnim->_Duration;
        ApplyAnimation(_pAnim->_Duration);
        if (_pAnim->_Mode != MODE_DEATH && !IsRidingInVehicle()) {
            if (_pAnim->_Mode == MODE_IDLE || _pAnim->_Mode == MODE_CUSTOM_IDLE || _pAnim->_Mode == MODE_CIN_IDLE) {
                _pAnim->_InBlend = 0.0f;
                _pAnim->_OutBlend = 0.0f;
                _pAnim->_Time = 0.0f;
            } else {
                RemoveAnim();
                SkipIdles();
            }
            UpdatePlaceBlend(*this, bUpstairs, dt);
            ApplyAnimation(rest);
        }
    }
    if (IsRidingInVehicle())
        return;
    if (_pCarriedBody)
        UpdateCarriedBody(dt);

    // Where the head or the weapon has to point, in parts of how far it can turn
    float horizontal = 0.0f, vertical = 0.0f;
    if (!_bClearTweaks) {
        float horizLimit = 0.7853982f, vertLimit = 0.0f;
        if (!_bHead && _pCurrentWeapon) {
            horizLimit = static_cast<float>(_pCurrentWeapon->_pParams->horizLimit) * 0.017453292f;
            vertLimit = static_cast<float>(_pCurrentWeapon->_pParams->vertLimit) * 0.017453292f;
        }
        if (horizLimit != 0.0f)
            horizontal = std::clamp(SubtractAngles(Zero_atan2(_TargetDir.x, _TargetDir.z), _CurAngle) / horizLimit, -1.0f, 1.0f);
        if (vertLimit != 0.0f)
            vertical = std::clamp(Zero_asin(std::clamp(_TargetDir.y, -1.0f, 1.0f)) / vertLimit, -1.0f, 1.0f);
    }
    CAnim &anim = *_pAnim;
    const TAnimMode mode = anim._Mode;
    const bool bLauncher = mode == MODE_TRIGGER && (anim._Trigger == TRIGGER_SHOOT_M203 || anim._Trigger == TRIGGER_SHOOT_RPG);
    CAnimation *tweak = nullptr, *tweak2 = nullptr;
    float tweakTime = 0.0f, tweakBlend = 0.0f;
    if (bLauncher || mode == MODE_TURN || mode == MODE_IDLE || mode == MODE_CUSTOM_IDLE || mode == MODE_CIN_IDLE || IsMoving()) {
        // From the head to the weapon and back over the middle
        const bool bSame = _bHead == _bTargetHead;
        const float toHorizontal = bSame ? horizontal : 0.0f, toVertical = bSame ? vertical : 0.0f;
        if (std::fabs(_HTweak - toHorizontal) < 0.01f && std::fabs(_VTweak - toVertical) < 0.01f && !bSame) {
            _bHead = _bTargetHead;
            _VSpeed = 0.0f;
            _HSpeed = 0.0f;
        }
        UpdateTweak(_HTweak, _HSpeed, toHorizontal, dt, _TweakSpeed, GetSpeedXBody);
        UpdateTweak(_VTweak, _VSpeed, toVertical, dt, _TweakSpeed, _bHead ? GetSpeedYHead : GetSpeedYBody);
        if ((mode == MODE_MOVE && !s_MoveWeaponTweaksV[_MoveReq][0][0]) || mode == MODE_START || mode == MODE_STOP) {
            _VSpeed = 0.0f;
            _VTweak = 0.0f;
        }
        if (anim._BlendType == BLEND_MOVEAIM)
            anim._Blend = 0.0f;
        tweakTime = (_HTweak + 1.0f) * 0.5f;
        if (!_bHead) {
            if (_HTweak != 0.0f || _VTweak != 0.0f) {
                if (mode == MODE_MOVE) {
                    tweak = s_MoveWeaponTweaks[_MoveReq];
                    if (_VTweak != 0.0f && anim._BlendType == BLEND_MOVEAIM) {
                        anim._pAnim2 = s_MoveWeaponTweaksV[_MoveReq][_VTweak < 0.0f ? 0 : 1][1 - anim._Lf];
                        anim._Blend = std::fabs(_VTweak);
                    }
                } else if (mode != MODE_START && mode != MODE_STOP && mode != MODE_ADJUST && anim._Idle != IDLE_NONE) {
                    tweak = s_WeaponTweaks[anim._Idle][1];
                    tweak2 = s_WeaponTweaks[anim._Idle][_VTweak >= 0.0f ? 0 : 2];
                    tweakBlend = _VTweak >= 0.0f ? _VTweak : 0.0f - _VTweak;
                }
            }
        } else if (_HTweak != 0.0f) {
            if (mode == MODE_MOVE || mode == MODE_START || mode == MODE_STOP) {
                tweak = s_MoveHeadTweaks[_MoveReq];
            } else if (mode == MODE_CUSTOM_IDLE || mode == MODE_CIN_IDLE) {
                if (const RuleIdle *pRule = CCinematicManager::Get().FindSldRuleIdle(anim._pAnim->_NameCRC)) {
                    tweak = s_HeadTweaks[IDLE_STD];
                    if (!tweak || !(pRule->headTweak == tweak->_NameCRC)) {
                        tweak = g_Animations->Find(pRule->headTweak);
                        CCinematicData *pData = tweak ? nullptr : CCinematicData::Find(_cCinematicAnimSet);
                        if (pData)
                            tweak = pData->_SoldierAnims.Find(pRule->headTweak);
                    }
                }
            } else if (anim._Idle != IDLE_NONE) {
                tweak = s_HeadTweaks[anim._Idle];
            }
        }
    }
    if (!tweak && !tweak2)
        _VTweak = _HTweak = _VSpeed = _HSpeed = 0.0f;

    const float shootTime = _ShootAnim ? _ShootTime / _ShootAnim->_Duration : 0.0f;
    const float hitTime = _HitAnim ? _HitTime / _HitAnim->_Duration : 0.0f;
    const bool bFar = IsFarOff(_pCtHead);
    // A launcher's shot is laid over the idle, so that he keeps his aim in it
    CAnimation *const base = bLauncher ? (*s_Transitions[anim._Idle][anim._Idle])[0] : anim._pAnim;
    CAnimation *const idle60 = bLauncher ? s_Transitions60[anim._Idle][anim._Idle] : nullptr;
    CAnimation *const base2 = idle60 ? idle60 : anim._pAnim2;
    const float animTime = anim._Time / anim._Duration, baseTime = bLauncher ? 0.0f : animTime, baseTime2 = idle60 ? 0.0f : animTime;
    const AnimationSet &set = *_Animations;
    for (int i = 1; i < set._BoneCount; i++) {
        if (bFar && s_LODBones[i]) {
            _Pos[i] = set._pBones[i]._DefPos;
            _Rot[i] = set._pBones[i]._DefRot;
            continue;
        }
        BonePose pose = GetPose(base, set, i, baseTime);
        if (anim._Blend > 0.0f)
            pose = Mix(pose, GetPose(base2, set, i, baseTime2), anim._Blend);
        const ZeroObject *pObject = _Objects[i];
        if (tweak && !(pObject && (pObject->id == CRC("Right_Grab_Bone") || pObject->id == CRC("Left_Grab_Bone")))) {
            BonePose to = GetPose(tweak, set, i, tweakTime);
            if (!_bHead && mode != MODE_MOVE) {
                if (tweak2)
                    to = Mix(to, GetPose(tweak2, set, i, tweakTime), tweakBlend);
                BonePose from = GetPose(base, set, i, 0.0f);
                if (anim._Blend > 0.0f) {
                    const BonePose from2 = GetPose(base2, set, i, 0.0f);
                    if (i == 1 && (mode == MODE_IDLE || bLauncher))
                        to.pos = to.pos + (from2.pos - from.pos) * anim._Blend;
                    from = Mix(from, from2, anim._Blend);
                }
                AddLayer(pose, from, to);
            } else {
                AddLayer(pose, GetPose(tweak, set, i, 0.5f), to);
            }
        }
        if (_ShootAnim)
            AddLayer(pose, GetPose(_ShootAnim, set, i, 0.0f), GetPose(_ShootAnim, set, i, shootTime));
        if (bLauncher)
            AddLayer(pose, GetPose(anim._pAnim, set, i, 0.0f), GetPose(anim._pAnim, set, i, animTime));
        if (_HitAnim)
            AddLayer(pose, GetPose(_HitAnim, set, i, 0.0f), GetPose(_HitAnim, set, i, hitTime));
        // Out of the pose before over a quarter of the blend's time, and into the first one of the next animation
        if (anim._InBlend <= 0.0f) {
            _OldPos[i] = pose.pos;
            _OldRot[i] = pose.rot;
        } else if (const float t = anim._Time / (anim._InBlend * 0.25f); t < 1.0f) {
            pose = Mix({_OldPos[i], _OldRot[i]}, pose, t);
        }
        if (const CAnim *next = anim._Next; next && anim._OutBlend > 0.0f)
            if (const float t = (anim._Duration - anim._Time) / (anim._OutBlend * 0.25f); t < 1.0f) {
                BonePose to = GetPose(next->_pAnim, set, i, 0.0f);
                if (next->_pAnim2 && next->_Blend > 0.0f)
                    to = Mix(to, GetPose(next->_pAnim2, set, i, 0.0f), next->_Blend);
                pose = Mix(to, pose, t);
            }
        _Pos[i] = pose.pos;
        _Rot[i] = pose.rot;
    }
    ReachForWeapon();
    if (_ShootAnim) {
        _ShootTime = _ShootTime + dt;
        if (_ShootAnim->_Duration <= _ShootTime)
            _ShootAnim = nullptr;
    }
    if (_HitAnim) {
        _HitTime = dt + _HitTime;
        if (_HitAnim->_Duration <= _HitTime)
            _HitAnim = nullptr;
    }
    if (_pAnim->_Mode == MODE_IDLE)
        ReleaseParts();
    UpdateMove(dt);
}

bool CSoldier::SetPath(ZeroList<ZeroVector3> &path, TMovePosture move, TIdlePosture idle, const ZeroVector3 &dir,
        bool adjust) {
    if (IsMoving())
        return false;
    const float distance = SetWaypoints(*this, path);
    if (distance < 0.05f) {
        SetIdlePosture(idle);
        SetOrientation(dir);
        _Path.RemoveAll();
        return false;
    }
    for (auto *node = _Path.first; node; node = node->next)
        node->info._Distance = distance - node->info._Distance;
    _CurWaypoint = _Path.GetHead();
    SkipWaypoints(*this);
    if (!_CurWaypoint.ptr) {
        StopMoving();
        _HasRequestedDir = true;
        _RequestedDir = _RequestedStopDir;
        return true;
    }
    _bPathing = true;
    if (adjust)
        _Adjust = ADJUST_SMALLEST;
    else if (distance >= 2.0f || move == MOVE_WLK_CARRY || move == MOVE_RSH_CARRY || move == MOVE_WLK_TAGGED || move == MOVE_DRAG)
        _Adjust = ADJUST_NONE;
    else
        _Adjust = ADJUST_ALL;
    _MoveReq = move;
    _StopIdleReq = idle;
    _RequestedStopDir = Zero_atan2(dir.x, dir.z);
    if (_Adjust != ADJUST_NONE) {
        if (idle >= SLD_IDLE_SECONDARY)
            idle = s_Parents[idle];
        _IdleReq = Unsighted(idle);
        const ZeroVector3 &target = _CurWaypoint.ptr->info._Pos;
        _RequestedDir = _Adjust == ADJUST_LEAN ? Zero_atan2(target.x - _CurPos.x, target.z - _CurPos.z) : _RequestedStopDir;
        _HasRequestedDir = true;
        ProcessIdle();
        return true;
    }
    const TIdlePosture from = _pAnimLast->_Idle;
    const auto Start = [&](TIdlePosture to, TIdlePosture request) {
        CreateTransition(from, to, TURN_NONE, TURN_NONE, 0.0f, 1.0f);
        _IdleReq = request;
    };
    if (move == MOVE_WLK_CARRY || move == MOVE_RSH_CARRY) {
        Start(IDLE_STD_CARRY, IDLE_STD_CARRY);
    } else if (move == MOVE_WLK_TAGGED) {
        Start(IDLE_STD_TAGGED, IDLE_STD_TAGGED);
    } else if (move == MOVE_DRAG) {
        if (from != IDLE_DRAG)
            Start(IDLE_STD, IDLE_STD);
    } else if (from >= SLD_IDLE_SECONDARY) {
        Start(s_Parents[from], Stance(from));
    }
    return true;
}

// UpdateMove standing still: the animation that starts him into the way's direction
void CSoldier::StartMove(float x, float z) {
    TIdlePosture idle = _pAnim->_Idle;
    idle = _MoveReq == MOVE_WLK || _MoveReq == MOVE_DRAG ? Unsighted(idle) : Sighted(idle);
    float angle = 0.0f, scale = 0.0f;
    TTurn turn = TURN_0;
    if (_MoveReq < MOVE_RSH_SIGHT_60 || _MoveReq > MOVE_RSH_SIGHT_300) {
        angle = SubtractAngles(_CurAngle, Zero_atan2(x, z));
        turn = TurnFor(angle, scale);
    }
    const TMovePosture row = MoveRow(_MoveReq);
    ClearTail();
    if (row == MOVE_RSH_CARRY) {
        // Carrying he turns before he starts
        scale = 0.0f;
        turn = TURN_NONE;
        _HasRequestedDir = true;
        _RequestedDir = SubtractAngles(_CurAngle, angle);
        ProcessIdle();
    } else if (row == MOVE_DRAG) {
        scale = 0.0f;
        turn = TURN_NONE;
    }
    const auto &starts = (*s_Start[idle])[row];
    if (!starts[turn][0] && !starts[turn][1] && (turn == TURN_180L || turn == TURN_180R)) {
        turn = turn == TURN_180L ? TURN_90L : TURN_90R;
        scale = scale * 2.0f;
    }
    const int lf = !starts[turn][0];
    QueueAnim(MODE_START, idle, idle == _pAnim->_Idle ? 1.0f : SIGHT_BLEND,
            _MoveReq >= MOVE_RSH || _MoveReq == MOVE_WLK_CARRY ? 1.0f : 0.0f, starts[turn][lf], nullptr, 0.0f, scale, 1.0f);
    _pAnimLast->_StartAngle = s_TurnAngles[turn];
    _pAnimLast->_Lf = lf;
}

// UpdateMove on the way: queues the next step or, when that ends nearer to the goal, the stop; how far the queue goes
float CSoldier::PlanMove(float travel, float distance, float x, float z) {
    const TMovePosture row = MoveRow(_MoveReq);
    TIdlePosture idle = _StopIdleReq == IDLE_NONE ? _IdleReq : _StopIdleReq;
    if (row == MOVE_RSH_CARRY)
        idle = IDLE_STD_CARRY;
    else if (row == MOVE_WLK_TAGGED)
        idle = IDLE_STD;
    else if (row != MOVE_RUN || idle != IDLE_DRAG)
        idle = Stance(idle);
    TIdlePosture stop = idle;
    if (row == MOVE_WLK || row == MOVE_DRAG)
        stop = Unsighted(idle);
    else if (row != MOVE_WLK_TAGGED)
        stop = Sighted(idle);
    float angle = 0.0f, scale;
    if (_MoveReq < MOVE_WLK_TAGGED || _MoveReq > MOVE_RSH_SIGHT_300) {
        const bool bLast = !_CurWaypoint.ptr->next;
        angle = SubtractAngles(bLast ? Zero_atan2(x, z) : Zero_atan2(_EndDir.x, _EndDir.z), _RequestedStopDir);
    }
    _RequestedDir = _RequestedStopDir;
    _HasRequestedDir = true;
    TTurn turn = TurnFor(angle, scale);
    if (row == MOVE_RSH_CARRY || row == MOVE_WLK_TAGGED || row == MOVE_DRAG || (row == MOVE_RUN && stop == IDLE_DRAG)) {
        turn = TURN_NONE;
        scale = 0.0f;
    }
    const auto &stops = (*s_Stop[stop])[row];
    if (!stops[turn][0] && (turn == TURN_180L || turn == TURN_180R)) {
        turn = turn == TURN_180L ? TURN_90L : TURN_90R;
        scale = scale * 2.0f;
    }
    const float stopTravel[2] = {TravelOf(stops[turn][0]), TravelOf(stops[turn][1])};
    CAnimation *const *move = s_Move[_MoveReq], *const *base = nullptr;
    TAnimBlend blendType = BLEND_NORMAL;
    if (_StairsDir != STAIRS_NONE && s_MoveUp[_MoveReq][0]) {
        base = move;
        move = _StairsDir == STAIRS_UP ? s_MoveUp[_MoveReq] : s_MoveDown[_MoveReq];
        blendType = BLEND_STAIRS;
    } else if (s_MoveWeaponTweaksV[_MoveReq][0][0]) {
        blendType = BLEND_MOVEAIM;
    }
    const float moveTravel[2] = {move[0]->_RootTravelLen, move[1]->_RootTravelLen};
    const int foot = _pAnim->_Lf;
    int lf = foot, steps = 0;
    for (;; steps++) {
        const float now = stopTravel[lf] + travel - distance;
        const float next = stopTravel[1 - lf] + moveTravel[lf] + travel - distance;
        if ((now >= 0.0f || next >= 0.0f) && std::fabs(now) < std::fabs(next))
            break;
        travel = moveTravel[lf] + travel;
        lf = 1 - lf;
    }
    travel = stopTravel[lf] + travel;
    if (steps < 1) {
        const float out = stop == idle ? 0.0f : SIGHT_BLEND;
        if (!CheckNextAnim(MODE_STOP, idle, 1.0f, out, stops[turn][foot], nullptr, 0.0f, scale, 1.0f)) {
            ClearTail();
            QueueAnim(MODE_STOP, idle, 1.0f, out, stops[turn][foot], nullptr, 0.0f, scale, 1.0f);
            _pAnimLast->_Lf = foot;
            _pAnimLast->_TurnLeft = s_TurnAngles[turn];
            CreateTransition(idle, _StopIdleReq == IDLE_NONE ? _IdleReq : _StopIdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        }
        _Stopping = true;
    } else {
        CAnimation *pBase = base ? base[foot] : nullptr;
        if (!CheckNextAnim(MODE_MOVE, IDLE_NONE, 0.0f, 0.0f, move[foot], pBase, 0.0f, 1.0f, 1.0f)) {
            ClearTail();
            QueueAnim(MODE_MOVE, IDLE_NONE, 0.0f, 0.0f, move[foot], pBase, pBase ? 1.0f : 0.0f, 1.0f, 1.0f);
            _pAnimLast->_Lf = 1 - foot;
            _pAnimLast->_BlendType = blendType;
        }
        _Stopping = false;
    }
    if (_StopIdleReq != IDLE_NONE)
        _IdleReq = _StopIdleReq;
    _StopIdleReq = IDLE_NONE;
    return travel;
}

// UpdateMove over a short way: steps to the side, back and forth that together come nearest to it
void CSoldier::UpdateAdjust(float travel, float distance, float x, float z) {
    const TAnimMode mode = _pAnim->_Mode;
    if (mode == MODE_ADJUST) {
        _RequestedDir = _RequestedStopDir;
        _HasRequestedDir = true;
        if (_StopIdleReq != IDLE_NONE)
            _IdleReq = _StopIdleReq;
        _StopIdleReq = IDLE_NONE;
    }
    float angle = SubtractAngles(Zero_atan2(x, z), _CurAngle);
    TAdjust dir = ADJUST_N;
    if (angle < -2.3561945f || angle > 2.3561945f) {
        angle = angle + 3.1415927f;
        dir = ADJUST_S;
    } else if (angle < -0.7853982f) {
        angle = angle + 1.5707964f;
        dir = ADJUST_E;
    } else if (angle > 0.7853982f) {
        angle = angle - 1.5707964f;
        dir = ADJUST_W;
    }
    const TIdlePosture idle = Unsighted(Stance(_pAnim->_Idle));
    CAnimation *const *steps = idle == IDLE_STD ? s_StdAdjusts[dir] : idle == IDLE_KNL ? s_KnlAdjusts[dir] : nullptr;
    int best = -1;
    if (steps) {  // (the original would read through the null pointer)
        const int last = _Adjust != ADJUST_SMALLEST ? 4 : 0;
        const float longest = steps[last]->_RootTravelLen;
        bool bRepeat = false;
        for (; longest < distance - travel; bRepeat = true)
            travel = longest + travel;
        const float rest = distance - travel;
        float error = mode == MODE_IDLE ? 100.0f : rest;
        for (int i = 0; i <= last; i++)
            if (const float e = std::fabs(steps[i]->_RootTravelLen - rest); e < error) {
                best = i;
                error = e;
            }
        if (best != -1)
            travel = steps[best]->_RootTravelLen + travel;
        if (bRepeat)
            best = last;
    }
    if (best == -1) {
        if (!_pAnim->_Next || _pAnim->_Next->_Mode != MODE_IDLE) {
            ClearTail();
            CreateTransition(_pAnim->_Idle, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        }
    } else {
        const float in = mode == MODE_IDLE ? 1.0f : 0.0f;
        if (!CheckNextAnim(MODE_ADJUST, idle, in, 0.0f, steps[best], nullptr, 0.0f, 1.0f, 1.0f)) {
            ClearTail();
            QueueAnim(MODE_ADJUST, idle, in, 0.0f, steps[best], nullptr, 0.0f, 1.0f, 1.0f);
        }
        _pAnimLast->_StartAngle = _Adjust == ADJUST_LEAN ? 0.0f : angle;
        _pAnimLast->_MoveAngle = _Adjust == ADJUST_LEAN ? 0.0f : s_AdjustAngles[dir];
    }
    if (travel > 0.0f) {
        _pAnim->_MoveScale = distance / travel;
        if (_pAnim->_Next)
            _pAnim->_Next->_MoveScale = distance / travel;
    }
}

void CSoldier::UpdateMove(float dt) {
    SkipWaypoints(*this);
    if (!_CurWaypoint.ptr) {
        StopMoving();
        return;
    }
    const CWaypoint &waypoint = _CurWaypoint.ptr->info;
    const float x = waypoint._Pos.x - _CurPos.x, z = waypoint._Pos.z - _CurPos.z;
    const TAnimMode mode = _pAnim->_Mode;
    if ((mode == MODE_START || mode == MODE_MOVE || mode == MODE_STOP || (mode == MODE_ADJUST && _Adjust == ADJUST_LEAN)) &&
            x * x + z * z > 0.01f) {
        // He turns towards the point as he goes, slower in time the more he has to
        float turn = SubtractAngles(Zero_atan2(x, z), s_MoveAngles[_MoveReq] + _pAnim->_MoveAngle);
        float time = dt;
        if (mode == MODE_START) {
            CAnimation *const(&anims)[2] = s_Move[_MoveReq];
            time = _LastSpeed / ((anims[0]->_RootTravelLen + anims[1]->_RootTravelLen) / (anims[0]->_Duration + anims[1]->_Duration)) *
                    dt;
        }
        const float limit = time * TURN_SPEED / _MovingTimeScale;
        const float over = std::fabs(turn) - 0.7853982f;
        if (over <= 0.0f)
            _MovingTimeScale = 1.0f;
        else if (over < 1.5707964f)
            _MovingTimeScale = 1.0f - (1.0f - MIN_MOVING_TIME_SCALE) * over * 0.63661975f;
        else
            _MovingTimeScale = MIN_MOVING_TIME_SCALE;
        if (turn < 0.0f - limit)
            turn = 0.0f - limit;
        if (limit < turn)
            turn = limit;
        Turn(turn);
    } else {
        _MovingTimeScale = 1.0f;
    }
    const auto TurnHead = [&] {
        if (!_bClearTweaks)
            return;
        _TargetDir = (waypoint._Pos - _CurPos).GetNormalize();
        _bClearTweaks = false;
        _bTargetHead = true;
        _bTurnTweak = true;
    };
    const float left = std::sqrt(_pAnim->_TransLeft.z * _pAnim->_TransLeft.z + _pAnim->_TransLeft.x * _pAnim->_TransLeft.x);
    const float straight = std::sqrt(z * z + x * x);
    if (_Adjust != ADJUST_NONE) {
        if (mode != MODE_IDLE && mode != MODE_ADJUST)
            return;
        UpdateAdjust(left, _Adjust == ADJUST_LEAN ? straight + waypoint._Distance : straight, x, z);
        TurnHead();
        return;
    }
    if (mode != MODE_IDLE && mode != MODE_START && mode != MODE_MOVE && mode != MODE_STOP)
        return;
    if (mode == MODE_IDLE) {
        if (_Stopping) {
            StopMoving();
            return;
        }
        StartMove(x, z);
        TurnHead();
        return;
    }
    const float distance = straight + waypoint._Distance;
    float travel = left;
    if (mode == MODE_START) {
        _StairsBlend = 1.0f;
    } else if (mode == MODE_MOVE) {
        // On the stairs their animations take over, away from both ends
        CAICell *pCell = _pAISoldier->_pCell;
        const float target = pCell && pCell->IsStairs() && std::fabs(_CurPos.y - _StairsStart) > 0.4f &&
                        std::fabs(_CurPos.y - _StairsEnd) > 0.4f
                ? 0.0f
                : 1.0f;
        const float limit = dt * 4.0f;
        float step = target - _StairsBlend;
        if (step < 0.0f - limit)
            step = 0.0f - limit;
        if (limit < step)
            step = limit;
        _StairsBlend = _StairsBlend + step;
    }
    if (mode != MODE_STOP)
        travel = PlanMove(travel, distance, x, z);
    if (travel <= 0.05f)
        return;
    const float scale = std::min(distance / travel, 10.0f);
    _pAnim->_MoveScale = scale;
    if (_pAnim->_Next)
        _pAnim->_Next->_MoveScale = scale;
}

// (a held shot stays while everything else of a move ends)
static bool IsHoldTrigger(const CAnimation *anim) {
    return anim == CSoldier::s_HoldTriggers[MOVE_RSH] || anim == CSoldier::s_HoldTriggers[MOVE_RSH_SIGHT] ||
            anim == CSoldier::s_HoldTriggers[MOVE_RSH_SLOW] || anim == CSoldier::s_HoldTriggers[MOVE_RUN];
}

void CSoldier::StopMoving() {
    _CurWaypoint.ptr = nullptr;
    _bPathing = false;
    if (_Path.GetCount() && !_Stopping) {
        if (!IsHoldTrigger(_ShootAnim))
            _ShootAnim = nullptr;
        _HitAnim = nullptr;
        if (_StopIdleReq != IDLE_NONE)
            _IdleReq = _StopIdleReq;
        const TAnimMode mode = _pAnim->_Mode, last = _pAnimLast->_Mode;
        if (mode == MODE_IDLE) {
            const TIdlePosture from = _pAnim->_Idle;
            ClearQueue();
            CreateTransition(from, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        } else if (last == MODE_START || last == MODE_MOVE || mode == MODE_START || mode == MODE_MOVE) {
            const TMovePosture row = MoveRow(_MoveReq);
            TIdlePosture idle = _IdleReq;
            if (row == MOVE_RSH_CARRY) {
                idle = IDLE_STD_CARRY;
            } else {
                if (idle != IDLE_KNL && idle != IDLE_STD && idle != IDLE_STD_SIGHT && idle != IDLE_STD_TAGGED)
                    _IdleReq = IDLE_KNL_SIGHT;
                idle = row == MOVE_WLK_TAGGED ? IDLE_STD : Stance(idle);
            }
            if (row == MOVE_WLK || row == MOVE_DRAG)
                idle = Unsighted(idle);
            else if (row != MOVE_WLK_TAGGED)
                idle = Sighted(idle);
            ClearQueue();
            const TTurn turn = row == MOVE_RSH_CARRY || row == MOVE_WLK_TAGGED || row == MOVE_DRAG ? TURN_NONE : TURN_0;
            if (idle != IDLE_NONE && s_Stop[idle]) {  // the original reads in front of the table: a man in the carrying posture
                QueueAnim(MODE_STOP, _IdleReq, 1.0f, 0.0f, (*s_Stop[idle])[row][turn][0], nullptr, 0.0f, 0.0f, 1.0f);
                CreateTransition(idle, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
            }
        }
        if (_pAnim->_Mode == MODE_ADJUST || _pAnimLast->_Mode == MODE_ADJUST) {
            const TIdlePosture from = _pAnim->_Idle;
            ClearTail();
            CreateTransition(from, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 1.0f);
        }
    }
    _Stopping = false;
    _StopIdleReq = IDLE_NONE;
    _Path.RemoveAll();
}

bool CSoldier::IsSighted() {
    const CAnim &anim = *_pAnim;
    if ((anim._Mode == MODE_IDLE || anim._Mode == MODE_TURN) && anim._Idle == _IdleReq && anim._Idle != IDLE_NONE &&
            s_Shoot[anim._Idle] && (anim._InBlend == 0.0f || anim._Time >= 0.25f) &&
            (anim._OutBlend == 0.0f || anim._Duration - 0.25f >= anim._Time))
        return true;
    if (anim._Mode == MODE_MOVE && ((_MoveReq >= MOVE_RSH_SIGHT_60 && _MoveReq <= MOVE_RSH_SIGHT) || _MoveReq == MOVE_RSH_SLOW))
        return true;
    return (anim._Mode == MODE_CUSTOM || anim._Mode == MODE_CUSTOM_IDLE || anim._Mode == MODE_CIN_IDLE) && _bSideShooting;
}

bool CSoldier::IsPlayingTrigger() {
    return CHuman::IsPlayingTrigger() || IsHoldTrigger(_ShootAnim);
}

bool CSoldier::IsInPickUpPosition() {
    return (_DmgState == DMG_IMMOBILE || _DmgState == DMG_AIDED) &&
            _eDownAndScreamingState != DOWN_AND_SCREAMING_FALLING_RAGDOLL;
}

bool CSoldier::IsGettingIntoPickupPosition() {
    return false;
}

TIdlePosture CSoldier::GetStdIdle(CRC key) {
    for (int i = 0; i < SLD_IDLE_POSTURES; i++)
        if (s_StdIdles[i] == key)
            return static_cast<TIdlePosture>(i);
    return IDLE_NONE;
}

static CAnimation *FindCustomAnim(CSoldier &soldier, CRC name, AnimationSet *pCustomAnim) {
    CAnimation *anim = soldier._Animations->Find(name);
    if (!anim && pCustomAnim) {
        anim = pCustomAnim->Find(name);
        soldier._cCinematicAnimSet = pCustomAnim->_Name;
    }
    return anim;
}

bool CSoldier::ExitCinIdle(AnimationSet *pCustomAnim) {
    TIdlePosture idle = IDLE_STD;
    if (_pAnimLast->_Mode == MODE_CIN_IDLE && pCustomAnim) {
        _cCinematicAnimSet = pCustomAnim->_Name;
        if (const RuleIdle *pRule = CCinematicManager::Get().FindSldRuleIdle(_pAnimLast->_pAnim->_NameCRC)) {
            const TIdlePosture parent = GetStdIdle(pRule->parent);
            CAnimation *anim = parent != IDLE_NONE ? _Animations->Find(pRule->outTransition) : nullptr;
            if (parent != IDLE_NONE && !anim)
                anim = pCustomAnim->Find(pRule->outTransition);
            if (anim) {
                QueueAnim(MODE_CUSTOM, parent, 1.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
                idle = parent;
            }
        }
    }
    CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    SetIdlePosture(IDLE_STD);
    return true;
}

void CSoldier::QueueStdIdle(TIdlePosture stdIdle, AnimationSet *pCustomAnim, bool immediate) {
    if (immediate) {
        CreateTransition(stdIdle, stdIdle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        SetIdlePosture(stdIdle);
    }
    TIdlePosture from = stdIdle;
    float inBlend = 0.0f;
    if (_pAnimLast->_Mode == MODE_IDLE) {
        inBlend = 1.0f;
        from = _pAnimLast->_Idle;
    } else if (_pAnimLast->_Mode == MODE_CIN_IDLE && pCustomAnim) {
        const RuleIdle *pRule = CCinematicManager::Get().FindSldRuleIdle(_pAnimLast->_pAnim->_NameCRC);
        _cCinematicAnimSet = pCustomAnim->_Name;
        if (pRule) {
            from = GetStdIdle(pRule->parent);
            CAnimation *anim = _Animations->Find(pRule->outTransition);
            if (!anim)
                anim = pCustomAnim->Find(pRule->outTransition);
            if (anim)
                QueueAnim(MODE_CUSTOM, from, 1.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
        }
    }
    CreateTransition(from, stdIdle, TURN_NONE, TURN_NONE, 0.0f, inBlend);
    SetIdlePosture(stdIdle);
}

bool CSoldier::QueueCinIdle(CAnimation *anim, AnimationSet *pCustomAnim, bool immediate) {
    if (!pCustomAnim)
        return false;
    _cCinematicAnimSet = pCustomAnim->_Name;
    const RuleIdle *pRule = CCinematicManager::Get().FindSldRuleIdle(anim->_NameCRC);
    if (!pRule)
        return false;
    if (!immediate) {
        if (_pAnimLast->_Mode == MODE_IDLE) {
            if (const TIdlePosture parent = GetStdIdle(pRule->parent); parent != IDLE_NONE) {
                CreateTransition(_pAnimLast->_Idle, parent, TURN_NONE, TURN_NONE, 0.0f, 1.0f);
                CAnimation *in = _Animations->Find(pRule->inTransition);
                if (!in)
                    in = pCustomAnim->Find(pRule->inTransition);
                if (in)
                    QueueAnim(MODE_CUSTOM, parent, 1.0f, 0.0f, in, nullptr, 0.0f, 1.0f, 1.0f);
            }
        } else if (_pAnimLast->_Mode == MODE_CIN_IDLE && anim->_NameCRC == _pAnimLast->_pAnim->_NameCRC) {
            return true;
        }
    }
    QueueAnim(MODE_CIN_IDLE, IDLE_NONE, 0.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
    return true;
}

bool CSoldier::QueueCinAnimation(CRC name, AnimationSet *pCustomAnim, float *dur, float scale, bool immediate) {
    if ((_pAnim && IsMoving()) || _pCarriedBody)
        return false;
    if (const TIdlePosture idle = GetStdIdle(name); idle != IDLE_NONE) {
        if (immediate)
            ClearQueue();
        QueueStdIdle(idle, pCustomAnim, immediate);
        return true;
    }
    CAnimation *anim = _Animations->Find(name);
    if (!anim && pCustomAnim)
        anim = pCustomAnim->Find(name);
    if (!anim)
        return false;
    if (immediate)
        ClearQueue();
    if (pCustomAnim)  // (the original does not ask)
        _cCinematicAnimSet = pCustomAnim->_Name;
    if (dur)
        *dur = anim->_Duration;
    if (QueueCinIdle(anim, pCustomAnim, immediate))
        return true;
    const RuleTrigger *pRule = CCinematicManager::Get().FindSldRuleTrigger(name);
    if (!pRule)
        return false;
    if (!immediate) {
        if (const TIdlePosture idle = GetStdIdle(pRule->inIdle); idle != IDLE_NONE) {
            QueueStdIdle(idle, pCustomAnim, false);
        } else if (pRule->inIdle.NotEmpty()) {
            if (CAnimation *in = FindCustomAnim(*this, pRule->inIdle, pCustomAnim))
                QueueCinIdle(in, pCustomAnim, false);
        }
    }
    QueueAnim(MODE_CUSTOM, IDLE_NONE, immediate ? 0.0f : 1.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
    _pAnimLast->_Duration = _pAnimLast->_Duration * scale;
    if (const TIdlePosture idle = GetStdIdle(pRule->outIdle); idle != IDLE_NONE) {
        CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        SetIdlePosture(idle);
    } else if (pRule->outIdle.NotEmpty()) {
        if (CAnimation *out = FindCustomAnim(*this, pRule->outIdle, pCustomAnim))
            QueueAnim(MODE_CIN_IDLE, IDLE_NONE, 0.0f, 0.0f, out, nullptr, 0.0f, 1.0f, 1.0f);
    }
    return true;
}

void CSoldier::PlayDamage() {
    if (g_bNoUSDamage)
        return;
    if (_pAnim->_Mode == MODE_START || _pAnim->_Mode == MODE_MOVE || _pAnim->_Mode == MODE_STOP) {
        _HitAnim = s_MoveHitAnims[_MoveReq];
        _HitTime = 0.0f;
        return;
    }
    const TIdlePosture idle = _pAnim->_Idle;
    if (idle == IDLE_NONE || !s_IdleHitAnims[idle])
        return;
    ClearQueue();
    QueueAnim(MODE_TRANSITION, idle, 1.0f, 1.0f, s_IdleHitAnims[idle], nullptr, 0.0f, 1.0f, 1.0f);
    CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
}

void CSoldier::SetDamageState(TDamageState state) {
    const auto Lie = [&] {
        ClearQueue();
        QueueAnim(MODE_IDLE, IDLE_KNL, 0.0f, 0.0f, (*s_Transitions[IDLE_KNL][IDLE_KNL])[0], nullptr, 0.0f, 1.0f, 1.0f);
    };
    if (state == DMG_NONE && _DmgState >= DMG_IMMOBILE) {
        Lie();
        if (_pRagdoll)
            DeactivateRagdoll(true);
        _HasRequestedDir = false;
        _IdleReq = IDLE_KNL;
        _DmgState = DMG_NONE;
        return;
    }
    if (state == _DmgState)
        return;
    if (state < DMG_IMMOBILE) {
        _DmgState = state;
        if (!IsMoving())
            CreateTransition(_IdleReq, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 1.0f);
    } else if (state == DMG_IMMOBILE || state == DMG_DEAD) {
        UnmountGun();
        if (_DmgState < DMG_IMMOBILE) {
            _eDownAndScreamingState = DOWN_AND_SCREAMING_FALLING_RAGDOLL;
            _fDownAndScreamingStateTimer = 0.0f;
            ReleaseParts();
            Lie();
            ActivateRagdoll();
        }
    }
    _DmgState = state;
}

CSoldier::CSoldier() {
    Reset();
}

CSoldier::~CSoldier() {
    DestroyWeapons();
    CSceneManager::Get().RemoveObject(this);
    if (_pPhysics) {
        delete _pPhysics;
        _pPhysics = nullptr;
    }
}

void CSoldier::InitInstance(const WLDSoldier *pDesc, bool, const char *pDisplayName, const char *pVoiceName, bool,
        bool bLoadSave, CCore *pCore) {
    Reset();
    CHuman::InitInstance(pDesc->name, pDesc->mesh, CRC("soldier"), pDisplayName, pVoiceName);
    if (!s_bTblInit) {
        g_Animations = _Animations;
        g_This = this;
        InitTables();
        s_bTblInit = true;
    }
    ClearQueue();
    QueueAnim(MODE_IDLE, IDLE_STD, 0.0f, 0.0f, (*s_Transitions[IDLE_STD][IDLE_STD])[0], nullptr, 0.0f, 1.0f, 1.0f);
    _pPhysics = new CPhysicalCharacter(this, 0.3f, ZeroVector3(-5.0f, -5.0f, 0.0f), 70.0f);
    _CurAngle = _RequestedDir = ZeroQuaternion(pDesc->matrix).GetRotY();
    _TargetDir = ZeroVector3(Zero_sin(_CurAngle), 0.0f, Zero_cos(_CurAngle));
    SetLocalMatrix(pDesc->matrix);
    SetInitialPosition(ToVector3(pDesc->matrix.posit___));

    FindHumanParts(*this);
    _pCtLeftHand = _pCtLeftGrabBone;
    SetSphereSize(ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f));
    SetAnimHead(pDesc->head);
    if (_pRagdoll) {
        for (int i = 0; i < _Animations->_BoneCount; i++)
            if (_Objects[i])
                _Objects[i]->SetLocalMatrix(
                        ZeroMatrix(_Animations->_pBones[i]._DefRot, ZeroVector4(_Animations->_pBones[i]._DefPos, 1.0f)));
        UpdateWorldMatrix(true);
        _pRagdoll->_pSkeleton->SetupPosture(CRagdollSkeleton::POSTURE_DEFAULT, this);
    }
    if (!bLoadSave)
        InitWeapons(pDesc, pCore);
    CSceneManager::Get().AddSceneObject(this, 0x4e);
    SetupHeadsAndWeaponLods();
}

void CSoldier::ReleaseParts() {
    ReleaseLeft();
    ReleaseRight();
}

// A part of the weapon, into a hand and back
static void Grab(CSoldier &soldier, CRC name, CRC crcBone, ZeroObject *&pPart, ZeroObject *&pParent, ZeroMatrix &matrix) {
    ZeroObject *pBone = static_cast<ZeroObject *>(soldier.Find(crcBone));
    if (!soldier._pCurrentWeapon || !pBone)
        return;
    pPart = static_cast<ZeroObject *>(soldier._pCurrentWeapon->Find(name));
    if (!pPart)
        return;
    matrix = pPart->_LocalMtx;
    pPart->SetLocalMatrix(pPart->_WorldMtx * pBone->_WorldMtx.GetInverse());
    pParent = pPart->GetParent();
    pPart->AddRef();
    pPart->Detach();
    pPart->Attach(pBone);
    pPart->Release();
}

static void Release(ZeroObject *&pPart, ZeroObject *pParent, const ZeroMatrix &matrix) {
    if (!pPart)
        return;
    pPart->SetLocalMatrix(matrix);
    pPart->AddRef();
    pPart->Detach();
    pPart->Attach(pParent);
    ReleaseObject(pPart);
}

void CSoldier::GrabLeft(CRC name) {
    Grab(*this, name, CRC("Left_Grab_Bone"), _pLeftPart, _pLeftParent, _LeftMatrix);
}

void CSoldier::ReleaseLeft() {
    ::fswth::Release(_pLeftPart, _pLeftParent, _LeftMatrix);
}

void CSoldier::GrabRight(CRC name) {
    Grab(*this, name, CRC("Right_Grab_Bone"), _pRightPart, _pRightParent, _RightMatrix);
}

void CSoldier::ReleaseRight() {
    ::fswth::Release(_pRightPart, _pRightParent, _RightMatrix);
}

void CSoldier::HidePart(CRC name) {
    if (!_pCurrentWeapon)
        return;
    if (ZeroObject *pPart = static_cast<ZeroObject *>(_pCurrentWeapon->Find(name)))
        pPart->SetHidden(true);
}

void CSoldier::UnHidePart(CRC name) {
    if (!_pCurrentWeapon)
        return;
    if (ZeroObject *pPart = static_cast<ZeroObject *>(_pCurrentWeapon->Find(name)))
        pPart->SetHidden(false);
}

void CSoldier::SetInitialOrientation(const ZeroVector3 &Dir) {
    _CurAngle = _RequestedDir = Zero_atan2(Dir.x, Dir.z);
    _TargetDir = ZeroVector3(Zero_sin(_CurAngle), 0.0f, Zero_cos(_CurAngle));
}

void CSoldier::Reset() {
    _HTweak = 0.0f;
    _VTweak = 0.0f;
    _HSpeed = 0.0f;
    _VSpeed = 0.0f;
    _bHead = false;
    _bTargetHead = false;
    _TargetDir = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bClearTweaks = true;
    _bTurnTweak = false;
    _TransitionBlend = 0.0f;
    _bSideShooting = false;
    _Adjust = ADJUST_NONE;
    _ShootAnim = nullptr;
    _ShootTime = 0.0f;
    _HitAnim = nullptr;
    _HitTime = 0.0f;
    _HoldTime = 0.0f;
    _ReloadType = RELOAD_NORMAL;
    _DeathTimer = -1.0f;
    _eWound = WOUND_NONE;
    _crcLastDownAndScreamingAnim = CRC();
    _eDownAndScreamingState = DOWN_AND_SCREAMING_NONE;
    _fDownAndScreamingStateTimer = 0.0f;  // (this and the next two are not set in the original)
    _fDownAndScreamingAnimIdleTime = 0.0f;
    _eDownPose = DOWNPOSE_ON_BACK_LEGS_STRAIGHT;
    _bNeedOnBack = false;
    _GrenadeHasOrigin = false;
    _GrenadeOrigin = ZeroVector3(0.0f, 0.0f, 0.0f);
    _GrenadeVelocity = ZeroVector3(0.0f, 0.0f, 0.0f);
    _GrenadeHasTarget = false;
    _GrenadeTarget = ZeroVector3(0.0f, 0.0f, 0.0f);
    _pGrenadeProjectile = nullptr;
    _GrenadeType = GRENADE_FRAG;
    _pProjectile = nullptr;
    _bConstrainProjectile = false;
    _pLeftPart = _pLeftParent = nullptr;
    _pRightPart = _pRightParent = nullptr;
    _bDropping = false;
    _bBody = false;
    _BodyTime = 0.0f;
    _bDropped = false;
    _bUpdateCalled = false;
    _pDragger = nullptr;
    _pDraggerConstraint = nullptr;
    _pCarriedBody = nullptr;
    _bPathing = false;
    _timeUnderVehicle = 0.0f;
}

void CSoldier::ActivateRagdoll() {
    const CWeapon *pWeapon = _pCurrentWeapon;
    CHuman::ActivateRagdoll();
    if (pWeapon && pWeapon->parent)
        DropWeapon(nullptr, 0.0f);
    if (_pCarriedBody) {
        // Who he carried falls with him
        CSoldier *pCarried = SoldierOf(_pCarriedBody);
        if (pCarried->_bBody)
            pCarried->_bDropped = true;
        pCarried->_bBody = false;
        pCarried->ActivateRagdoll();
        pCarried->_pAISoldier->Unsecure();
        if (pCarried->_DmgState == DMG_IMMOBILE) {
            pCarried->_eDownAndScreamingState = DOWN_AND_SCREAMING_FALLING_RAGDOLL;
            pCarried->_fDownAndScreamingStateTimer = 0.0f;
        }
        SetCarriedBody(nullptr);
    }
    _bDropped = false;
}

void CSoldier::ResetRagdoll() {
    _bUseRagdoll = true;
    _bPhysical = false;
    _fStiffTime = 0.0f;
    _fRagdollTime = 0.0f;
}

// Whether a vehicle has stood on a man of the player's for a second, which ends the mission
void CSoldier::UpdateUnderVehicle(float dt) {
    bool bUnder = false;
    if (_pAISoldier && _pAISoldier->IsPlayable() && _pAISoldier->GetTeam())
        for (auto *node = CAIManager::Get()._movingDynamicCells.first; node; node = node->next)
            if (node->info->ContainsPoint(&_GroinPos, true, nullptr, true)) {
                bUnder = true;
                _timeUnderVehicle = _timeUnderVehicle + dt;
                if (_timeUnderVehicle >= 1.0f)
                    CManualTrigger::SetManualTrigger(CRC("DEATHHACK"), true, CRC());
            }
    if (!bUnder)
        _timeUnderVehicle = 0.0f;
}

void CSoldier::Update(float dt) {
    if (IsRidingInVehicle() || !_bHumanActive)
        return;
    UpdateLimbMovement(dt);
    UpdateDeadGuy(dt);
    UpdateInjury(dt);
    if (_bBody && _bUpdateCalled) {
        // Who carries him has moved him
        UpdateBound();
        if (_pRagdoll)
            _pRagdoll->UpdateBones(dt);
        return;
    }
    _bUpdateCalled = true;
    if (!_pRagdoll || !_bUseRagdoll) {
        Tick(dt);
        if (IsRidingInVehicle())
            return;
        UpdateHuman(dt, true);
        if (_pRagdoll) {
            _pRagdoll->ValidatePosition();
            _pRagdoll->UpdateBones(dt);
        }
    } else {
        UpdateUnderVehicle(dt);
        if (!_bDropped) {
            _pRagdoll->Update(dt);
            if (_pAISoldier && _pAISoldier->IsPlayable() && !_pRagdoll->ValidatePosition())
                _pRagdoll->RestorePosition(dt);
            _pRagdoll->UpdateBones(dt);
            _fRagdollTime = _fRagdollTime + dt;
        } else {
            UpdateWorldMatrix(true);
        }
        _CurPos = ToVector3(_WorldMtx.posit___);
        _GroinPos = ToVector3(_pCog->_WorldMtx.posit___);
        UpdateHuman(dt, false);
    }
    if (_bConstrainProjectile && _pProjectile) {
        // The round slides into the launcher, and the hand with it
        _pCtLeftHand->SetLocalMatrix(SlideAlong(_pCurrentWeapon->_pMuzzleObject->_WorldMtx, ToVector3(_pCtLeftHand->_WorldMtx.posit___)) *
                _pCtLeftHand->GetParent()->_WorldMtx.GetInverse());
        _pCtLeftHand->UpdateWorldMatrix(true);
    }
    UpdateBound();
    if (_DmgState != DMG_DEAD) {
        if (_pCurrentWeapon)
            _pCurrentWeapon->Update(dt);
        _smokingObjects.Update(dt);
    }
}

void CSoldier::DropWeapon(const ZeroMatrix *, float) {
    if (_pCurrentWeapon != _pPrimaryWeapon)
        UnmountGun();
    DestroyWeapons();
}

void CSoldier::SetupWeapon(CRC weapon, CCore *pCore) {
    CWeapon *pWeapon = weapon.NotEmpty() ? CWeapon::CreateWeapon(weapon) : nullptr;
    if (!pWeapon)
        return;
    _pPrimaryWeapon = pWeapon;
    _PrimaryLocation = LOCATION_NONE;
    MoveWeapon(LOCATION_HANDS);
    pWeapon->_pInventory = nullptr;
    if (pWeapon->_Type == WEAPON_RPG7_EMPTY)
        return;
    const AMMO_TYPE type = CWeapon::GetParams(pWeapon->_Type)->projectileType;
    if (type != AMMO_RPG7 && type != AMMO_RPG27 && type != AMMO_SMAW)
        return;
    if (CProjectile *pProjectile = pWeapon->CreateProjectile(pCore, _pRagdoll->_lFilterGroup)) {
        pWeapon->LoadProjectile(pProjectile);
        pProjectile->Release();
    }
}

void CSoldier::AddInventory(CSoldierCore *pCore) {
    const CInventoryData data = pCore->GetInventoryData();
    CInventory *pInventory = GetInventory();
    if (!pInventory)
        return;
    if (_pPrimaryWeapon) {
        const CWeaponParams &kParams = *_pPrimaryWeapon->_pParams;
        if (kParams.bulletType == AMMO_NONE) {
            pInventory->InitAddAmmo(kParams.projectileType, data._iPriAmmo);
        } else {
            pInventory->InitAddAmmo(kParams.bulletType, data._iPriAmmo);
            if (kParams.projectileType != AMMO_NONE)
                pInventory->InitAddAmmo(kParams.projectileType, data._iSecAmmo);
        }
        _pPrimaryWeapon->_pInventory = pInventory;
    }
    pInventory->InitAddAmmo(AMMO_FRAGGRENADE, data._iFragGrenades);
    pInventory->InitAddAmmo(AMMO_SMOKEGRENADE, data._iSmokeGrenades);
}

void CSoldier::RemoveInventory(CSoldierCore *pCore) {
    const CInventoryData data = pCore->GetInventoryData();
    CInventory *pInventory = GetInventory();
    if (!pInventory)
        return;
    if (_pPrimaryWeapon) {
        const CWeaponParams &kParams = *_pPrimaryWeapon->_pParams;
        if (kParams.bulletType == AMMO_NONE) {
            pInventory->InitRemoveAmmo(kParams.projectileType, data._iPriAmmo);
        } else {
            pInventory->InitRemoveAmmo(kParams.bulletType, data._iPriAmmo);
            if (kParams.projectileType != AMMO_NONE)
                pInventory->InitRemoveAmmo(kParams.projectileType, data._iSecAmmo);
        }
    }
    pInventory->InitRemoveAmmo(AMMO_FRAGGRENADE, data._iFragGrenades);
    pInventory->InitRemoveAmmo(AMMO_SMOKEGRENADE, data._iSmokeGrenades);
}

void CSoldier::InitWeapons(const WLDSoldier *pDesc, CCore *pCore) {
    SetupWeapon(pDesc->priWeapon, pCore);
    CInventory *pInventory = GetInventory();
    if (!pInventory)
        return;
    if (_pPrimaryWeapon) {
        const CWeaponParams &kParams = *_pPrimaryWeapon->_pParams;
        if (kParams.bulletType == AMMO_NONE) {
            pInventory->InitAddAmmo(kParams.projectileType, pDesc->priAmmo);
        } else {
            pInventory->InitAddAmmo(kParams.bulletType, pDesc->priAmmo);
            if (kParams.projectileType != AMMO_NONE)
                pInventory->InitAddAmmo(kParams.projectileType, pDesc->secAmmo);
        }
    }
    pInventory->InitAddAmmo(AMMO_FRAGGRENADE, pDesc->fragGrenades);
    pInventory->InitAddAmmo(AMMO_SMOKEGRENADE, pDesc->smokeGrenades);
}

void CSoldier::DestroyWeapons() {
    if (_pPrimaryWeapon) {
        _pPrimaryWeapon->EndBurst();
        CSceneManager::Get().RemoveChildObject(this, _pPrimaryWeapon);
        _pPrimaryWeapon->Detach();
        _pPrimaryWeapon = nullptr;
    }
    _pCurrentWeapon = nullptr;
    _pGunLod1 = nullptr;
    _pGunLod2 = nullptr;
    _PrimaryLocation = LOCATION_NONE;
    for (CProjectile **ppProjectile : {&_pProjectile, &_pGrenadeProjectile})
        if (*ppProjectile) {
            (*ppProjectile)->Attach(nullptr);
            (*ppProjectile)->_bKill = true;
            ReleaseObject(*ppProjectile);
        }
}

void CSoldier::FireAbort() {
    if (_pCurrentWeapon)
        _pCurrentWeapon->EndBurst();
}

bool CSoldier::FireGun(const ZeroVector3 &target, CAIActor *pTarget) {
    if (!_pCurrentWeapon || !IsSighted())
        return false;
    CWeapon &weapon = *_pCurrentWeapon;
    if (weapon._FiringMode == FIRING_PROJECTILE) {
        if (!weapon._Ammo[1] && !GetInventory()->GetCount(CWeapon::GetParams(weapon._Type)->projectileType))
            return false;
        if (!weapon._Ammo[1] && weapon.GetReloadAnim(_ReloadType) != TRIGGER_NONE)
            ReloadGun();
        _GrenadeTarget = target;
        float dur;
        return TriggerAnimation(weapon._pParams->shootAnim, dur);
    }
    if (weapon._FiringMode == FIRING_POINT && !weapon._Ammo[0]) {
        if (GetInventory()->GetCount(CWeapon::GetParams(weapon._Type)->bulletType))
            ReloadGun();
        return false;
    }
    if (!weapon.FireGun(target, pTarget ? pTarget->_pCore : nullptr, GetSoundSource()))
        return true;
    // (in a clip without a posture the original would read in front of the table)
    _ShootAnim = _pAnim->_Mode == MODE_MOVE ? s_ShootRsh : _pAnim->_Idle != IDLE_NONE ? s_Shoot[_pAnim->_Idle] : nullptr;
    _ShootTime = 0.033333335f;
    CCore *pCore = _pAISoldier->_pCore;
    CScoreManager::Get().Increment(17, pCore->_cFaction, 1);
    if (CScoreTarget *pScore = CScoreManager::Get().FindScoreTarget(pCore))
        pScore->IncrementAmmoUsage(CScoreTarget::BULLET, 1);
    CBulletManager::Get().TestBulletInAISpheres(_pAISoldier, pTarget, weapon.GetMuzzlePos(), target, BT_ANY, 1.0f, weapon._Type);
    // One who has to die now is hit
    CAISoldier *pVictim = pTarget ? pTarget->GetSoldierPtr() : nullptr;
    if (!pVictim || !pTarget->_RulesHelper._bDeathNeeded ||
            CRulesManager::Get().GetCoverage(pVictim, _pAISoldier, nullptr, false, false) == COVERAGE_FULL)
        return true;
    pVictim->SetDamageState(CRulesManager::Get().ChooseWound(pVictim, _pAISoldier), pCore, false, DAMAGE_ST_BULLET);
    pVictim->_pSoldier->BulletHit(weapon.GetMuzzlePos(), target);
    MVOMacroEvent vo;
    vo._Type = VOMACROEVENT_GOODSHOT;
    vo._pSoldier = pCore;
    SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    return true;
}

bool CSoldier::ReloadGun() {
    const TTriggerAnim anim = _pCurrentWeapon->GetReloadAnim(_ReloadType);
    float dur;
    if (anim == TRIGGER_NONE || !TriggerAnimation(anim, dur))
        return false;
    MVOMacroEvent vo;
    vo._Type = VOMACROEVENT_RELOADING;
    vo._pSoldier = _pAISoldier->_pCore;
    SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
    return true;
}

bool CSoldier::ThrowGrenade(const ZeroVector3 *origin, const ZeroVector3 &velocity, const ZeroVector3 *target,
        bool bHighToss, TFiring fireType, GRENADE_TYPE grenadeType) {
    _GrenadeType = grenadeType;
    if (!GetInventory()->GetCount(CInventory::FindGrenadeAmmo(grenadeType)))
        return false;
    const CRC cFaction = _pAISoldier ? _pAISoldier->_pCore->_cFaction : CRC();
    if (grenadeType == GRENADE_SMOKE)
        CScoreManager::Get().Increment(14, cFaction, 1);
    else if (grenadeType == GRENADE_FRAG)
        CScoreManager::Get().Increment(12, cFaction, 1);
    _GrenadeHasOrigin = origin;
    if (origin)
        _GrenadeOrigin = *origin;
    _GrenadeHasTarget = target;
    if (target)
        _GrenadeTarget = *target;
    _GrenadeVelocity = velocity;
    TTriggerAnim trigger = TRIGGER_TOSS;
    if (!bHighToss)
        trigger = TRIGGER_TOSS_LOW;
    else if (fireType == FIRE_SECONDARY_LEFT)
        trigger = TRIGGER_TOSS_LEFT;
    else if (fireType == FIRE_SECONDARY_RIGHT)
        trigger = TRIGGER_TOSS_RIGHT;
    float dur;
    return TriggerAnimation(trigger, dur);
}

void CSoldier::SetNeedOnBack(bool bNeedOnBack) {
    _bNeedOnBack = bNeedOnBack;
    if (bNeedOnBack) {
        if (_eDownAndScreamingState == DOWN_AND_SCREAMING_IDLE && _eDownPose == DOWNPOSE_ON_BACK_LEGS_STRAIGHT)
            _eDownAndScreamingState = DOWN_AND_SCREAMING_ON_BACK;
    } else if (_eDownAndScreamingState == DOWN_AND_SCREAMING_ON_BACK) {
        _eDownAndScreamingState = DOWN_AND_SCREAMING_IDLE;
    }
}

bool CSoldier::IsOnBack() {
    return _bNeedOnBack && _eDownAndScreamingState == DOWN_AND_SCREAMING_ON_BACK &&
            (_pAnim->_Mode == MODE_IDLE || _pAnim->_Mode == MODE_CUSTOM_IDLE);
}

void CSoldier::UpdateFiring(float dt) {
    if (_pCurrentWeapon)
        _pCurrentWeapon->Update(dt);
}

bool CSoldier::IsFiring() {
    return _ShootAnim;
}

bool CSoldier::IsOutOfAmmo() {
    if (!_pCurrentWeapon)
        return false;
    const CWeaponParams &kParams = *_pCurrentWeapon->_pParams;
    const bool bProjectile = kParams.bulletType == AMMO_NONE;
    if (_pCurrentWeapon->_Ammo[bProjectile] >= 1 || !GetInventory())
        return false;
    return !GetInventory()->GetCount(CInventory::FindWeaponAmmo(_pCurrentWeapon->_Type, bProjectile));
}

// While he fires a grenade launcher or a rocket he keeps his aim
static bool IsAimFixed(CSoldier &soldier) {
    return (USE_DEBUGID && !(soldier.id == DEBUGID)) || soldier.IsQueuedTrigger(TRIGGER_SHOOT_M203) ||
            soldier.IsQueuedTrigger(TRIGGER_SHOOT_RPG);
}

void CSoldier::SetTweakDirection(TTweakPoint point, ZeroVector3 Dir, float speed) {
    if (IsAimFixed(*this))
        return;
    if (speed != 0.0f)
        _TweakSpeed = speed;
    _TargetDir = Dir.GetNormalize();
    _bClearTweaks = false;
    _bTargetHead = point == HEAD_TWEAK;
    _bTurnTweak = false;
}

ZeroVector3 CSoldier::GetTweakDirection() {
    return _TargetDir;
}

ZeroVector3 CSoldier::GetCurTweakDirection() {
    float horizontal = 0.7853982f, vertical = 0.0f;
    if (!_bHead && _pCurrentWeapon) {
        horizontal = static_cast<float>(_pCurrentWeapon->_pParams->horizLimit) * 0.017453292f;
        vertical = static_cast<float>(_pCurrentWeapon->_pParams->vertLimit) * 0.017453292f;
    }
    const float h = _HTweak * horizontal + _CurAngle, v = _bHead ? 0.0f : _VTweak * vertical;
    return ZeroVector3(Zero_sin(h) * Zero_cos(v), Zero_sin(v), Zero_cos(h) * Zero_cos(v));
}

void CSoldier::ClearTweakDirection() {
    if (!IsAimFixed(*this) && !_bTurnTweak)
        _bClearTweaks = true;
}

bool CSoldier::IsTweakCleared() {
    return _bClearTweaks && std::fabs(_HTweak) < 0.01f && std::fabs(_VTweak) < 0.01f;
}

void CSoldier::SetOrientation(const ZeroVector3 &Dir) {
    const ZeroVector3 kDir = Dir.GetNormalizeXZ();
    _HasRequestedDir = true;
    _RequestedDir = Zero_atan2(kDir.x, kDir.z);
}

bool CSoldier::ReadyToShoot() {
    return IsSighted();
}

bool CSoldier::TriggerAnimation(TTriggerAnim trigger, float &dur) {
    if (trigger >= SLD_TRIGGER_COUNT || IsMoving()) {
        if (trigger != TRIGGER_HOLD || _pAnim->_Mode != MODE_MOVE || !s_HoldTriggers[_MoveReq])
            return false;
        _ShootAnim = s_HoldTriggers[_MoveReq];
        _ShootTime = 0.0f;
        dur = _HoldTime = _ShootAnim->_Duration;
        return true;
    }
    const TIdlePosture from = _pAnimLast->_Idle;
    TIdlePosture idle = from;
    float in = 1.0f;
    if (!s_Triggers[from][trigger]) {
        if (s_Parents[from] != IDLE_NONE)
            idle = s_Parents[from];
        if (!s_Triggers[idle][trigger])
            idle = Sighted(idle) != idle ? Sighted(idle) : Unsighted(idle);
        if (!s_Triggers[idle][trigger])
            return false;
        CreateTransition(from, idle, TURN_NONE, TURN_NONE, 0.0f, SIGHT_BLEND);
        in = 0.0f;
    }
    CAnimation *anim = s_Triggers[idle][trigger];
    QueueAnim(MODE_TRIGGER, idle, in, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
    _pAnimLast->_Trigger = trigger;
    dur = anim->_Duration;
    CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    return true;
}

// An animation of his own set, else of the scene's
bool CSoldier::QueueCustomAnim(CRC name, AnimationSet *pCustomAnim, TIdlePosture start, TIdlePosture end, bool inBlend,
        bool outBlend, float *dur) {
    CAnimation *anim = IsMoving() ? nullptr : FindCustomAnim(*this, name, pCustomAnim);
    if (!anim)
        return false;
    if (dur)
        *dur = anim->_Duration;
    if (start != IDLE_NONE && _pAnimLast)
        CreateTransition(_pAnimLast->_Idle, start, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    QueueAnim(MODE_CUSTOM, start, inBlend ? 1.0f : 0.0f, outBlend ? 1.0f : 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
    if (end != IDLE_NONE)
        CreateTransition(end, end, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    return true;
}

bool CSoldier::QueueCustomAnim(CRC name1, CRC name2, float blend, AnimationSet *pCustomAnim, TIdlePosture start,
        TIdlePosture end, bool inBlend, bool outBlend, float *) {
    if (IsMoving())
        return false;
    CAnimation *anim1 = FindCustomAnim(*this, name1, pCustomAnim), *anim2 = FindCustomAnim(*this, name2, pCustomAnim);
    if (!anim1 || !anim2)
        return false;
    if (start != IDLE_NONE && _pAnimLast)
        CreateTransition(_pAnimLast->_Idle, start, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    QueueAnim(MODE_CUSTOM, start, inBlend ? 1.0f : 0.0f, outBlend ? 1.0f : 0.0f, anim1, anim2, blend, 1.0f, 1.0f);
    if (end != IDLE_NONE)
        CreateTransition(end, end, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    return true;
}

bool CSoldier::SetCustomIdle(CRC name, AnimationSet *pCustomAnim) {
    _CustomIdle = name.NotEmpty() ? FindCustomAnim(*this, name, pCustomAnim) : nullptr;
    return !name.NotEmpty() || _CustomIdle;
}

void CSoldier::ResetIdle() {
    StopMoving();
    ClearQueue();
    CreateTransition(_IdleReq, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
}

ZeroVector3 CSoldier::GetGrenadePos(TTriggerAnim trigger, bool kneel) const {
    if (trigger == TRIGGER_NONE)
        trigger = _pAnim->_Trigger;
    if (trigger < 0 || trigger >= TRIGGER_TOSS_COUNT)
        return ZeroVector3(0.0f, 0.0f, 0.0f);
    return s_GrenadePos[trigger][!kneel];
}

void CSoldier::GrabGrenade(bool left) {
    CProjectileManager &kManager = CProjectileManager::Get();
    if (_pGrenadeProjectile) {
        kManager.ReleaseGrenade(_pGrenadeProjectile, ZeroVector3(0.0f, 0.0f, 0.0f), nullptr, nullptr);
        ReleaseObject(_pGrenadeProjectile);
    }
    _pGrenadeProjectile = kManager.GrabGrenade(_pAISoldier->_pCore, left ? _pCtLeftHand : _pCtRightHand, _GrenadeType);
}

void CSoldier::TossGrenade() {
    if (!_pGrenadeProjectile)
        return;
    GetInventory()->GetAmmo(CInventory::FindGrenadeAmmo(_GrenadeType), 1);
    CProjectileManager::Get().ReleaseGrenade(_pGrenadeProjectile, _GrenadeVelocity,
            _GrenadeHasOrigin ? &_GrenadeOrigin : nullptr, _GrenadeHasTarget ? &_GrenadeTarget : nullptr);
    ReleaseObject(_pGrenadeProjectile);
}

void CSoldier::GrabProjectile() {
    if (_pProjectile)
        return;
    _pProjectile = _pCurrentWeapon->CreateProjectile(_pAISoldier->_pCore, 0);
    _pProjectile->Attach(_pCtLeftHand);
    _bConstrainProjectile = false;
}

void CSoldier::PlaceProjectile() {
    if (!_pProjectile)
        return;
    _pCurrentWeapon->LoadProjectile(_pProjectile);
    ReleaseObject(_pProjectile);
    _bConstrainProjectile = false;
}

void CSoldier::ShootProjectile(CRC target) {
    CCore *pCore = _pAISoldier->_pCore;
    if (!_pCurrentWeapon->_Ammo[1])
        if (CProjectile *pProjectile = _pCurrentWeapon->CreateProjectile(pCore, 0)) {
            _pCurrentWeapon->LoadProjectile(pProjectile);
            pProjectile->Release();
        }
    if (!target.NotEmpty()) {
        _pCurrentWeapon->FireProjectile(pCore, _GrenadeTarget);
        return;
    }
    if (const CLocator *pLocator = CScriptManager::Get().GetLocator(target)) {
        _pCurrentWeapon->FireProjectile(pCore, pLocator->_position);
        return;
    }
    const CCore *pTarget = CSpawnManager::Get().GetCore(target);
    if (pTarget && pTarget->_pActor)
        _pCurrentWeapon->FireProjectile(pCore, pTarget->_pActor->GetFeetPos());
}

void CSoldier::SoldierReload() {
    if (_pCurrentWeapon)
        _pCurrentWeapon->RefillClip();
}

void CSoldier::SoldierReloadProjectile() {
    if (!_pCurrentWeapon || _pCurrentWeapon->_pProjectile)
        return;
    if (CProjectile *pProjectile = _pCurrentWeapon->CreateProjectile(_pAISoldier->_pCore, 0)) {
        _pCurrentWeapon->LoadProjectile(pProjectile);
        pProjectile->Release();
    }
}

void CSoldier::MountGun(bool hideGun) {
    if (CProp *pProp = GetProp())
        if (CMountedWeapon *pMounted = pProp->GetMountedWeapon()) {
            _pAISoldier->_bAfraidOfVehicles = false;
            pMounted->SetUser(_pAISoldier->_pCore);
            ClearQueue();
            const TIdlePosture idle = pMounted->_pParams->idlePostures[4];
            SetIdlePosture(idle);
            CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
            _pCurrentWeapon = pMounted;
            if (hideGun && _pPrimaryWeapon)
                _pPrimaryWeapon->SetHidden(true);
            _pAISoldier->_bVirtualCover = true;
            if (pProp->IsTypeID(CVehicle::rtti.typeId)) {
                static_cast<CVehicle *>(pProp)->AddPassenger(_pAISoldier->_pCore);
                _pAISoldier->_CurFOVDot = -1.5f;
            }
        }
    SetEnteringVehicle(false);
}

void CSoldier::UnmountGun() {
    if (CProp *pProp = GetProp()) {
        CMountedWeapon *pMounted = pProp->GetMountedWeapon();
        if (pMounted != _pCurrentWeapon)
            return;
        if (pMounted) {
            pMounted->SetUser(nullptr);
            pMounted->EndBurst();
        }
        _pAISoldier->_bAfraidOfVehicles = true;
        if (_pPrimaryWeapon)
            _pCurrentWeapon = _pPrimaryWeapon;
        SetIdlePosture(IDLE_STD_SIGHT);
        _pAISoldier->_bVirtualCover = false;
        if (pProp->IsTypeID(CVehicle::rtti.typeId)) {
            static_cast<CVehicle *>(pProp)->RemovePassenger(_pAISoldier->_pCore);
            _pAISoldier->_CurFOVDot = CAITuning::Get().SCANNING_FOVDOT;
        }
    }
    _bIsInvincible = false;
}

void CSoldier::SetAISoldier(CAISoldier *pAISoldier) {
    _pAISoldier = pAISoldier;
    if (pAISoldier && _pPrimaryWeapon)
        _pPrimaryWeapon->_pInventory = GetInventory();
}

void CSoldier::TriggerMacroEvent(CRC eventCRC) {
    if (!_pAISoldier)
        return;
    MVOMacroEvent vo;
    vo._Type = static_cast<TVOMacroEventType>(eventCRC.crc);
    vo._Point = GetHeadPos();
    vo._pSoldier = _pAISoldier->_pCore;
    DispatchMsg(vo, CAIVOManager::Get().GetID(), ZeroID(0));
}

void CSoldier::SoldierDieComplete() {
    if (!_pCurrentWeapon || !_pCurrentWeapon->parent)
        return;
    CWeapon *pWeapon = _pCurrentWeapon;
    const ZeroMatrix m = pWeapon->_WorldMtx;
    pWeapon->AddRef();
    pWeapon->Detach();
    pWeapon->SetLocalMatrix(m);
    CSceneManager::Get().AddSceneObject(pWeapon, 4);
}

void CSoldier::Activate() {
    _bHumanActive = true;
    _pPhysics->_bActive = true;
    SetHidden(false);
    _pAISoldier->_bActive = true;
}

void CSoldier::DeActivate() {
    _pPhysics->_bActive = false;
    _pAISoldier->KillActions(true, nullptr, true, false, AER_ABORTED);
    _pAISoldier->CAIActor::Update(0.0f);
    _pAISoldier->_bActive = false;
    CHuman::DeActivate();
    if (_pCurrentWeapon)
        _pCurrentWeapon->EndBurst();
}

float CSoldier::CalcETA(const ZeroVector3 &Target, TMovePosture move) {
    return 1.0f;
}

void CSoldier::SetWound(CSoldier::TWound eWound) {
    const CRulesManager &kRules = CRulesManager::Get();
    float fBase = 1.0f, fRand = 1.0f;
    switch (eWound) {
    case WOUND_MODERATE:
        fBase = kRules.WOUND_DURATION_MODERATE_BASE;
        fRand = kRules.WOUND_DURATION_MODERATE_RAND;
        break;
    case WOUND_SERIOUS:
        fBase = kRules.WOUND_DURATION_SERIOUS_BASE;
        fRand = kRules.WOUND_DURATION_SERIOUS_RAND;
        break;
    case WOUND_SEVERE:
        fBase = kRules.WOUND_DURATION_SEVERE_BASE;
        fRand = kRules.WOUND_DURATION_SEVERE_RAND;
        break;
    case WOUND_UNCONSCIOUS:
        fBase = kRules.WOUND_DURATION_UNCONSCIOUS_BASE;
        fRand = kRules.WOUND_DURATION_UNCONSCIOUS_RAND;
        break;
    default:
        break;
    }
    _eWound = eWound;
    _DeathTimer = CRandomManager::Get().GetAIRand().GetRandFloat() * fRand + fBase;
}

// The space of a pose on the ground: along the line from the hips to the head
static ZeroMatrix GetLineMatrix(const ZeroVector3 &hip, const ZeroVector3 &head) {
    ZeroMatrix m = GetIdentityMatrix();
    ZeroVector3 dir = head - hip;
    if (dir.x * dir.x + dir.z * dir.z + dir.y * dir.y > 0.0f) {
        dir.NormalizeXZ();
        m.right___ = ZeroVector4(dir.x, 0.0f, dir.z, 0.0f);
        m.front___ = ZeroVector4(dir.z, 0.0f, 0.0f - dir.x, 0.0f);
    }
    return m;
}

// Out of the ragdoll into the animation of the pose that he lies in
void CSoldier::LeaveRagdoll() {
    if (_bUseRagdoll && _pRagdoll && !_pRagdoll->ValidatePosition()) {
        _pRagdoll->RestorePosition(-1.0f);
        UpdateWorldMatrix(true);
    }
    const ZeroMatrix hip = _pCog->_WorldMtx * _WorldMtx.GetInverse();
    const float up = _pCog->_WorldMtx.right___.y;
    const int iCog = FindBone("sld1_ct_cog");
    ClearQueue();
    _eDownPose = std::fabs(up) < 0.5f && hip.right___.x > 0.0f ? DOWNPOSE_FETAL
            : up > 0.0f                                        ? DOWNPOSE_ON_BACK_LEGS_STRAIGHT
                                                               : DOWNPOSE_ON_STOMACH;
    const CRC idle = CDownPoseManager::Get().GetIdleAnimation(_eDownPose, 0);
    QueueCustomAnim(idle, nullptr, IDLE_NONE, IDLE_NONE, true, false, nullptr);
    SetCustomIdle(idle, nullptr);
    _fDownAndScreamingStateTimer = 0.0f;
    _eDownAndScreamingState = DOWN_AND_SCREAMING_ANIM;
    // He goes where the animation's line from the hips to the head covers that of the body
    const ZeroMatrix pose = GetLineMatrix(ToVector3(GetAnimatedBoneMatrix(_pAnim->_pAnim, CRC("sld1_ct_cog"), 0.0f).posit___),
            ToVector3(GetAnimatedBoneMatrix(_pAnim->_pAnim, CRC("sld1_ct_cervB"), 0.0f).posit___));
    const ZeroMatrix body = GetLineMatrix(_WorldMtx.UntransformVector(ToVector3(_pCog->_WorldMtx.posit___)),
            _WorldMtx.UntransformVector(ToVector3(_pCtHead->_WorldMtx.posit___)));
    const ZeroMatrix root = _Objects[1]->_WorldMtx;
    const ZeroMatrix m = body * pose.GetInverse() * _WorldMtx;
    _CurAngle = ZeroQuaternion(m).GetRotY();
    _CurPos = ToVector3(m.posit___);
    CHavokUtils::CCastResult kResult(1);
    if (CHavokUtils::CastRay(_CurPos, ZeroVector3(_CurPos.x, _CurPos.y - 1.0f, _CurPos.z), kResult, HK_LAYER_RAYCAST_STATICONLY, 0))
        _CurPos = kResult._kPoint;
    ApplyAnimation(0.0f);
    if (!_bUseRagdoll)
        return;
    if (_pRagdoll)
        DeactivateRagdoll(false);
    _bUseRagdoll = false;
    _HasRequestedDir = false;
    _bPhysical = false;
    _IdleReq = IDLE_KNL;
    // The pose of the ragdoll is where the blend starts
    _BodyTime = 0.0f;
    for (int i = 1; i < _Animations->_BoneCount; i++) {
        ZeroObject *pObject = _Objects[i];
        if (!pObject)
            continue;
        if (i == iCog) {
            const ZeroMatrix local = root * _Objects[0]->GetWorldMatrixSlow().GetInverse();
            _OldPos[i] = ToVector3(local.posit___);
            _OldRot[i] = ZeroQuaternion(local);
        } else {
            _OldPos[i] = ToVector3(pObject->_LocalMtx.posit___);
            _OldRot[i] = ZeroQuaternion(pObject->_LocalMtx).Normalize();
        }
        _Pos[i] = _OldPos[i];
        _Rot[i] = _OldRot[i];
    }
}

// The next of the animations of a man who lies on the ground, perhaps into another pose
void CSoldier::QueueDownAnimations() {
    static constexpr float aChange[WOUND_NUM_WOUNDS] = {0.0f, 0.8f, 0.4f, 0.0f, 0.0f};
    static constexpr float aTimeRand[WOUND_NUM_WOUNDS] = {0.0f, 1.0f, 2.0f, 5.0f, 0.0f};
    static constexpr float aTimeBase[WOUND_NUM_WOUNDS] = {0.0f, 1.0f, 2.0f, 5.0f, 0.0f};
    CDownPoseManager &kPoses = CDownPoseManager::Get();
    ZeroRandom &rand = CRandomManager::Get().GetAIRand();
    int pose = _eDownPose;
    if (_bNeedOnBack) {
        pose = DOWNPOSE_ON_BACK_LEGS_STRAIGHT;
    } else if (rand.GetRandFloat() < aChange[_eWound]) {
        for (int tries = 100; pose == _eDownPose;) {
            if (--tries == 0)
                return;
            pose = rand.GetRand() & 3;
        }
    }
    CRC aAnims[16 + 1];
    int count = 0;
    for (int tries = 10; tries; tries--) {
        count = kPoses.GetAnimationQueue(_eDownPose, pose, rand.GetRand() & 0xffff, aAnims, 16, 0);
        if (!(aAnims[0] == _crcLastDownAndScreamingAnim))
            break;
    }
    if (!_bNeedOnBack && count > 0) {
        if (pose != _eDownPose) {
            aAnims[count] = kPoses.GetAnimation(pose, pose, rand.GetRand() & 0xffff);
            if (aAnims[count].NotEmpty() && !(aAnims[count] == aAnims[count - 1]))
                count++;
        }
        _crcLastDownAndScreamingAnim = aAnims[count - 1];
    }
    for (int i = 0; i < count; i++)
        QueueCustomAnim(aAnims[i], nullptr, IDLE_NONE, IDLE_NONE, true, true, nullptr);
    SetCustomIdle(kPoses.GetIdleAnimation(pose, 0), nullptr);
    _eDownPose = static_cast<TDownPose>(pose);
    _fDownAndScreamingStateTimer = 0.0f;
    _eDownAndScreamingState = _bNeedOnBack ? DOWN_AND_SCREAMING_ON_BACK : DOWN_AND_SCREAMING_IDLE;
    _fDownAndScreamingAnimIdleTime = rand.GetRandFloat() * aTimeRand[_eWound] + aTimeBase[_eWound];
}

void CSoldier::UpdateInjuryAnimationsAndSounds(float dt) {
    if (_DmgState != DMG_IMMOBILE && _DmgState != DMG_AIDED)
        return;
    _fDownAndScreamingStateTimer = _fDownAndScreamingStateTimer + dt;
    const auto IsPlaying = [this] { return !IsCustomIdle() && _pAnim->_Mode != MODE_IDLE; };
    switch (_eDownAndScreamingState) {
    case DOWN_AND_SCREAMING_FALLING_RAGDOLL:
        if ((_fStiffTime < 0.5f || _fRagdollTime < 2.0f) && _fRagdollTime < 10.0f)
            return;
        LeaveRagdoll();
        break;
    case DOWN_AND_SCREAMING_ANIM:
        QueueDownAnimations();
        break;
    case DOWN_AND_SCREAMING_IDLE:
        if (IsPlaying()) {
            static constexpr TVOMicroEventType aEvent[WOUND_NUM_WOUNDS] = {VOMICROEVENT_INVALID, VIMICROEVENT_WOUNDMODERATE,
                    VIMICROEVENT_WOUNDSERIOUS, VIMICROEVENT_WOUNDSEVERE, VOMICROEVENT_INVALID};
            if (_pAISoldier && aEvent[_eWound] != VOMICROEVENT_INVALID)
                CAIVOManager::Get().MicroEvent(aEvent[_eWound], _pAISoldier->_pCore);
            _fDownAndScreamingStateTimer = 0.0f;
        } else if (_bNeedOnBack) {
            _eDownAndScreamingState =
                    _eDownPose == DOWNPOSE_ON_BACK_LEGS_STRAIGHT ? DOWN_AND_SCREAMING_ON_BACK : DOWN_AND_SCREAMING_ANIM;
        } else if (_eWound != WOUND_UNCONSCIOUS && _fDownAndScreamingStateTimer > _fDownAndScreamingAnimIdleTime) {
            _eDownAndScreamingState = DOWN_AND_SCREAMING_ANIM;
        }
        break;
    case DOWN_AND_SCREAMING_DRAGGED: {
        CAIActor *pActor = _pDragger->_pActor;
        CAISoldier *pDragger = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pDragger || !pDragger->IsOut())  // (the original does not ask for the first)
            break;
        if (_pDraggerConstraint) {
            CHavokManager::Get()._pHKWorld->removeConstraint(_pDraggerConstraint);
            _pDraggerConstraint->removeReference();
            _pDraggerConstraint = nullptr;
        }
        _eDownAndScreamingState = DOWN_AND_SCREAMING_IDLE;
        break;
    }
    case DOWN_AND_SCREAMING_ON_BACK:
        if (!_bNeedOnBack && !IsPlaying())
            _eDownAndScreamingState = DOWN_AND_SCREAMING_ANIM;
        break;
    default:
        break;
    }
}

void CSoldier::UpdateInjury(float dt) {
    if (_DmgState == DMG_IMMOBILE && !_bNeedOnBack) {
        if (_eWound <= WOUND_NONE)
            SetWound(WOUND_MODERATE);
        _DeathTimer = _DeathTimer - dt;
        if (_DeathTimer < 0.0f && _eWound < WOUND_UNCONSCIOUS)
            SetWound(static_cast<TWound>(_eWound + 1));
    }
    UpdateInjuryAnimationsAndSounds(dt);
}

bool CSoldier::CornerFire(TCornerFire corner) {
    if (_DmgState >= DMG_IMMOBILE || IsMoving())
        return false;
    const TIdlePosture from = _pAnimLast->_Idle, idle = s_CornerFireIdle[corner];
    float in = 1.0f;
    if (from != IDLE_KNL_SIGHT) {
        CreateTransition(from, IDLE_KNL_SIGHT, TURN_NONE, TURN_NONE, 0.0f, 1.0f);
        in = 0.0f;
    }
    QueueAnim(MODE_CUSTOM, idle, in, 0.0f, s_CornerFire[corner], nullptr, 0.0f, 1.0f, 1.0f);
    CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    return true;
}

// Onto the ground at a point; what the body then lies off is taken into the first bone, from which it blends
static void PlaceAt(CSoldier &soldier, const ZeroVector3 &target, const ZeroVector3 &dir) {
    soldier._CurAngle = Zero_atan2(dir.x, dir.z);
    const ZeroVector3 kFrom(target.x, target.y + 0.6f, target.z), kTo(target.x, target.y - 0.5f, target.z);
    CHavokUtils::CCastResult kResult(1);
    float y = target.y;
    if (CHavokUtils::CastRay(kFrom, kTo, kResult, HK_LAYER_RAYCAST_STATICONLY, 0) ||
            CHavokUtils::CastRay(kFrom, kTo, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
        y = kResult._kPoint.y;
    soldier.SetCurrPosition(ZeroVector3(target.x, y, target.z));
    ZeroObject *pRoot = soldier._Objects[1];
    const ZeroMatrix m = pRoot->_WorldMtx * soldier._LocalMtx.GetInverse();
    pRoot->SetLocalMatrix(m);
    soldier._Pos[1] = ToVector3(m.posit___);
    soldier._Rot[1] = ZeroQuaternion(m);
}

bool CSoldier::CornerRecover(TCornerFire corner, const ZeroVector3 &target, const ZeroVector3 &dir) {
    if (_DmgState >= DMG_IMMOBILE || IsMoving())
        return false;
    // The four animations are for ways of 0.24, 0.48, 0.72, 0.96 and 1.2 along both axes
    int first = 0;
    float blend = _TransitionBlend;
    if (corner != CORNER_FIRE1_L && corner != CORNER_FIRE1_R) {
        const float x = target.x - _CurPos.x, z = target.z - _CurPos.z;
        const float way = std::sqrt(z * z + x * x) * 0.70711356f;
        first = way < 0.48f ? 0 : way < 0.72f ? 1 : way < 0.96f ? 2 : 3;
        static constexpr float aStart[4] = {0.24f, 0.48f, 0.72f, 0.96f};
        blend = std::clamp((way - aStart[first]) * 4.166667f, 0.0f, 1.0f);
        PlaceAt(*this, target, dir);
    }
    ClearQueue();
    QueueAnim(MODE_CUSTOM, IDLE_RECOVER, 1.0f, 0.0f, s_CornerRecover[corner][first], s_CornerRecover[corner][first + 1], blend,
            1.0f, 1.0f);
    CreateTransition(IDLE_RECOVER, IDLE_RECOVER, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    SetIdlePosture(IDLE_RECOVER);
    return true;
}

bool CSoldier::StairsBreach(const ZeroVector3 &target, const ZeroVector3 &dir, bool left) {
    if (_DmgState >= DMG_IMMOBILE || _StairsDir == STAIRS_NONE)
        return false;
    StopMoving();
    PlaceAt(*this, target, dir);
    const CRC name = _StairsDir == STAIRS_UP ? (left ? CRC("sld1_stairs_breachUPLeft") : CRC("sld1_stairs_breachUPRight"))
                                             : (left ? CRC("sld1_stairs_breachDOWNLeft") : CRC("sld1_stairs_breachDOWNRight"));
    CAnimation *anim = _Animations->Find(name);
    ClearQueue();
    QueueAnim(MODE_CUSTOM, IDLE_RECOVER, 1.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
    CreateTransition(IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    SetIdlePosture(IDLE_KNL_SIGHT);
    return true;
}

uint32_t CSoldier::HashState() {
    // The pose without the bones that only the near level of detail has
    ZeroVector3 pos(0.0f, 0.0f, 0.0f);
    float s = 0.0f, x = 0.0f, y = 0.0f, z = 0.0f;
    for (int i = 0; i < _Animations->_BoneCount; i++) {
        if (s_LODBones[i] || i == s_iShoulder || i == s_iElbow)
            continue;
        pos.x = _Pos[i].x + _OldPos[i].x + pos.x;
        pos.y = _Pos[i].y + _OldPos[i].y + pos.y;
        pos.z = _Pos[i].z + _OldPos[i].z + pos.z;
        s = _Rot[i].s + _OldRot[i].s + s;
        x = _OldRot[i].x + x + _Rot[i].x;
        y = _Rot[i].y + _OldRot[i].y + y;
        z = _Rot[i].z + _OldRot[i].z + z;
    }
    const float sum = pos.z + pos.y + pos.x + _DeathTimer + _HoldTime + _HitTime + _ShootTime + _TargetDir.z + _TargetDir.y +
            _TargetDir.x + _VSpeed + _HSpeed + _VTweak + _HTweak + _StairsBlend + s + z + y + x;
    uint32_t hash = CHuman::HashState() + _bTurnTweak + _bClearTweaks + _bTargetHead + _bHead + static_cast<uint32_t>(_Adjust);
    if (_ShootAnim)
        hash += _ShootAnim->_NameCRC.crc;
    if (_HitAnim)
        hash += _HitAnim->_NameCRC.crc;
    if (!_pAnim)
        return hash + FloatBits(sum);
    const CAnim &anim = *_pAnim;
    if (anim._pAnim)
        hash += anim._pAnim->_NameCRC.crc;
    if (anim._pAnim2)
        hash += anim._pAnim2->_NameCRC.crc;
    if (anim._Next)
        hash += 0x4e455854;  // "NEXT"
    hash += static_cast<uint32_t>(anim._Lf + anim._Idle + anim._Mode + anim._Trigger);
    return hash + FloatBits(anim._TransLeft.z + anim._TransLeft.y + anim._TransLeft.x) +
            FloatBits(anim._Blend + sum + anim._Duration + anim._InBlend + anim._MoveAngle + anim._MoveScale + anim._OutBlend +
                    anim._StartAngle + anim._Time + anim._TurnLeft + anim._TurnScale);
}

void CSoldier::Cleanup() {
    CSceneManager::Get().RemoveObject(this);
}

void CSoldier::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CHuman::LoadSave(pStream, pass);
    CBitStream &s = *pStream;
    if (pass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pAISoldier);
        s.WriteI32(static_cast<uint32_t>(_pPrimaryWeapon ? _pPrimaryWeapon->_Type : WEAPON_NONE));
        return;
    }
    if (pass == LSP_LINK_LOAD) {
        _pAISoldier = static_cast<CAISoldier *>(LoadPtr(pStream));
        ReleaseObject(_pPrimaryWeapon);
        const WEAPON_TYPE type = static_cast<WEAPON_TYPE>(static_cast<int>(s.ReadI32()));
        _pPrimaryWeapon = type != WEAPON_NONE ? CWeapon::CreateWeapon(type) : nullptr;
        return;
    }
    if (pass != LSP_SAVE && pass != LSP_LOAD)
        return;
    const bool bSave = pass == LSP_SAVE;
    const auto F = [&](float &value) { bSave ? s.WriteF32(value) : void(value = s.ReadF32()); };
    const auto Bit = [&](bool &value) { bSave ? s.WriteBit(value) : void(value = s.ReadBit()); };
    const auto V = [&](ZeroVector3 &value) { bSave ? s.WriteVector3(value) : void(value = s.ReadVector3()); };
    const auto I = [&](auto &value) {
        bSave ? s.WriteI32(static_cast<uint32_t>(value))
              : void(value = static_cast<std::remove_reference_t<decltype(value)>>(static_cast<int>(s.ReadI32())));
    };
    const auto Anim = [&](CAnimation *&anim) {
        CRC name = anim ? anim->_NameCRC : CRC();
        bSave ? s.WriteCRC(name) : void(name = s.ReadCRC());
        if (!bSave)
            anim = name.NotEmpty() ? FindLoadAnimation(name) : nullptr;
    };
    const auto Core = [&](CCore *&pCore) {
        bSave ? SavePtr(pStream, pCore) : void(pCore = static_cast<CCore *>(LoadPtr(pStream)));
    };
    F(_HTweak);
    F(_VTweak);
    F(_HSpeed);
    F(_VSpeed);
    Bit(_bHead);
    Bit(_bTargetHead);
    V(_TargetDir);
    Bit(_bClearTweaks);
    Bit(_bTurnTweak);
    F(_TransitionBlend);
    Bit(_bSideShooting);
    I(_Adjust);
    Anim(_ShootAnim);
    F(_ShootTime);
    Anim(_HitAnim);
    F(_HitTime);
    F(_HoldTime);
    I(_ReloadType);
    F(_DeathTimer);
    I(_eWound);
    bSave ? s.WriteCRC(_crcLastDownAndScreamingAnim) : void(_crcLastDownAndScreamingAnim = s.ReadCRC());
    I(_eDownAndScreamingState);
    F(_fDownAndScreamingStateTimer);
    F(_fDownAndScreamingAnimIdleTime);
    I(_eDownPose);
    Bit(_GrenadeHasOrigin);
    V(_GrenadeOrigin);
    V(_GrenadeVelocity);
    Bit(_GrenadeHasTarget);
    V(_GrenadeTarget);
    I(_GrenadeType);
    Bit(_bDropping);
    Bit(_bBody);
    F(_BodyTime);
    Bit(_bDropped);
    Bit(_bUpdateCalled);
    Bit(_bConstrainProjectile);
    Core(_pDragger);
    Core(_pCarriedBody);
    Bit(_bPathing);
    F(_timeUnderVehicle);
    if (_pPrimaryWeapon) {
        _pPrimaryWeapon->LoadSave(pStream, pass);
        if (bSave) {
            s.WriteI32(static_cast<uint32_t>(_PrimaryLocation));
        } else {
            _PrimaryLocation = LOCATION_NONE;
            MoveWeapon(static_cast<TWeaponLocation>(static_cast<int>(s.ReadI32())));
            _pPrimaryWeapon->_pInventory = GetInventory();
            CSceneManager::Get().RescanForShadowVolumes(this);
        }
    }
    // The weapon of a mount, when he is at one
    if (bSave) {
        const bool bOther = _pCurrentWeapon && _pCurrentWeapon != _pPrimaryWeapon;
        s.WriteBit(bOther);
        if (bOther)
            SavePtr(pStream, _pCurrentWeapon);
    } else if (s.ReadBit()) {
        _pCurrentWeapon = static_cast<CWeapon *>(LoadPtr(pStream));
        if (_PrimaryLocation == LOCATION_HANDS)
            _pPrimaryWeapon->SetHidden(true);
    } else {
        _pCurrentWeapon = _PrimaryLocation == LOCATION_HANDS ? _pPrimaryWeapon : nullptr;
    }
    const auto Part = [&](ZeroObject *&pPart, ZeroObject *&pParent, ZeroMatrix &matrix, CRC crcBone) {
        if (bSave) {
            s.WriteCRC(pPart ? pPart->id : CRC());
            if (pPart)
                s.WriteMatrix(pPart->_LocalMtx);
            return;
        }
        pPart = nullptr;
        const CRC name = s.ReadCRC();
        if (!name.NotEmpty())
            return;
        const ZeroMatrix local = s.ReadMatrix();
        pPart = _pCurrentWeapon ? static_cast<ZeroObject *>(_pCurrentWeapon->Find(name)) : nullptr;
        if (!pPart)
            return;
        matrix = pPart->_LocalMtx;
        pPart->SetLocalMatrix(local);
        pParent = pPart->GetParent();
        pPart->AddRef();
        pPart->Detach();
        pPart->Attach(static_cast<ZeroObject *>(Find(crcBone)));
        pPart->Release();
    };
    Part(_pLeftPart, _pLeftParent, _LeftMatrix, CRC("Left_Grab_Bone"));
    Part(_pRightPart, _pRightParent, _RightMatrix, CRC("Right_Grab_Bone"));
    const auto Projectile = [&](CProjectile *&pProjectile) {
        if (bSave) {
            SavePtr(pStream, pProjectile);
            s.WriteBit(pProjectile && pProjectile->GetParent() == _pCtLeftHand);
            return;
        }
        pProjectile = static_cast<CProjectile *>(LoadPtr(pStream));
        const bool bLeft = s.ReadBit();
        if (pProjectile) {
            pProjectile->Attach(bLeft ? _pCtLeftHand : _pCtRightHand);
            pProjectile->AddRef();
        }
    };
    Projectile(_pGrenadeProjectile);
    Projectile(_pProjectile);
    Bit(_bNeedOnBack);
}

void CSoldier::StartDrag(CCore *pDragger) {
    _pDragger = pDragger;
    _bDropped = true;
    ClearQueue();
    QueueAnim(MODE_IDLE, IDLE_KNL, 0.0f, 0.0f, (*s_Transitions[IDLE_KNL][IDLE_KNL])[0], nullptr, 0.0f, 1.0f, 1.0f);
    ActivateRagdoll();
    // His torso hangs on the arm of who drags him
    const CSoldier *pSoldier = SoldierOf(pDragger);
    hkBallAndSocketConstraintData *pData = new hkBallAndSocketConstraintData;
    pData->setInBodySpace(hkVector4(-0.3f, 0.0f, 0.0f), hkVector4(0.0f, 0.0f, 0.05f));
    _pDraggerConstraint = new hkConstraintInstance(pSoldier->_pRagdoll->_paPhysicalBones[9], _pRagdoll->_pTorso, pData);
    pData->removeReference();
    CHavokManager::Get()._pHKWorld->addConstraint(_pDraggerConstraint);
    _eDownAndScreamingState = DOWN_AND_SCREAMING_DRAGGED;
}

void CSoldier::EndDrag() {
    _pDragger = nullptr;
    if (_pDraggerConstraint) {
        CHavokManager::Get()._pHKWorld->removeConstraint(_pDraggerConstraint);
        _pDraggerConstraint->removeReference();
        _pDraggerConstraint = nullptr;
    }
    _eDownAndScreamingState = DOWN_AND_SCREAMING_FALLING_RAGDOLL;
    _fDownAndScreamingStateTimer = 0.0f;
}

void CSoldier::SetPos0(const ZeroVector3 &) {
    UNPORTED("CSoldier::SetPos0");  // inlined
}

void CSoldier::SetRot0(const ZeroQuaternion &) {
    UNPORTED("CSoldier::SetRot0");  // inlined
}

bool CSoldier::IsPathing() const {
    return _bPathing;  // inlined
}

void CSoldier::SetReloadType(TReloadType value) {
    _ReloadType = value;  // inlined
}

float CSoldier::GetDeathTimer() {
    return _DeathTimer;  // inlined
}

CSoldier::TWound CSoldier::GetWound() {
    return _eWound;  // inlined
}

CSoldier *CSoldier::GetSoldier() {
    return this;
}

CProjectile *CSoldier::GetGrenadeProjectile() {
    return _pGrenadeProjectile;  // inlined
}

void CSoldier::SetGrenadeProjectile(CProjectile *value) {
    _pGrenadeProjectile = value;  // inlined
}

void CSoldier::ConsoleProcess(CRC) {
    UNPORTED("CSoldier::ConsoleProcess");  // inlined
}

void CSoldier::RenderCallback(ZeroCamera *, ZeroRenderItem &) {
    UNPORTED("CSoldier::RenderCallback");  // inlined
}

CCore *CSoldier::GetCarriedBody() {
    return _pCarriedBody;  // inlined
}

void CSoldier::SetDropping(bool value) {
    _bDropping = value;  // inlined
}

bool CSoldier::IsDropping() {
    return _bDropping;  // inlined
}

bool CSoldier::IsCarriedBody() {
    return _bBody;
}

void CSoldier::SetCurAngle(float, bool) {
    UNPORTED("CSoldier::SetCurAngle");  // inlined
}

CRC CSoldier::GetRttiTypeID() {
    return rtti.GetTypeID();
}

void CSoldier::SetTransitionBlend(float blend) {
    _TransitionBlend = blend;
}

bool CSoldier::IsSideShooting() {
    return _bSideShooting;
}

bool CSoldier::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CHuman::IsTypeID(idcrc);
}

CRC CSoldier::GetTypeID() const {
    return rtti.GetTypeID();
}

CLoadSave *CSoldier::LoadSaveCreateInstance() {
    return new CSoldier;
}

int CSoldier::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CSoldier::GetDebugName() const {
    return "CSoldier";
}

}  // namespace fswth
