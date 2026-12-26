#include "fswth/objects/soldiers/CCivilian.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/human_parts.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/Utility.h"
#include "fswth/runtime/unported.h"

namespace fswth {

CAnimation *CCivilian::s_MoveWeaponTweaks[4];
TDamageState CCivilian::s_DmgState[5][10];
AnimationSet *CCivilian::s_CustomAnims;
static const float ACCEL_HEAD = 10.0f;
static const float TURN_SPEED_WLK = 2.0f;
static const float TURN_SPEED_RUN = 6.0f;
static float DEATH_TIMER = 60.0f;
static CRC DEBUGID = CRC(0x89279b93);
static AnimationSet *g_Animations;
CAnimation *CCivilian::s_MoveFem[4];
CAnimation *CCivilian::s_Move[4];
CAnimation *CCivilian::s_Stop[5][4][6];
CAnimation *CCivilian::s_Start[5][4][6];
CAnimation *CCivilian::s_MoveHeadTweaks[4];
CAnimation *CCivilian::s_HeadTweaks[5];
CAnimation *CCivilian::s_Transitions[5][5][6];
TIdlePosture CCivilian::s_Parents[5] = {IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD, IDLE_STD};
static bool USE_DEBUGID;
bool CCivilian::s_bTblInit;
CRC CCivilian::s_StdIdles[5] = {CRC("IDLE_STD"), CRC("CIV_IDLE_STD_SORROW"), CRC("CIV_IDLE_CWR"), CRC("CIV_IDLE_KNL"),
        CRC("CIV_IDLE_KNL_SORROW")};
const int CCivilian::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CCivilian::LoadSaveCreateInstance,
        "CCivilian");
float CCivilian::s_TurnAngles[6] = {0.0f, -0.08726647f, 1.5707964f, -1.5707964f, 3.1415927f, -3.1415927f};

CAnimation *CCivilian::FindAnim(CRC name) {
    return g_Animations->Find(name);
}

CAnimation *CCivilian::FindLoadAnimation(CRC name) {
    if (CAnimation *anim = g_Animations->Find(name))
        return anim;
    CCinematicData *pData = CCinematicData::Find(_cCinematicAnimSet);
    return pData ? pData->_CivilianAnims.Find(name) : nullptr;
}

int CCivilian::FindBone(const char *name) {
    const CRC key = name ? CRC(name) : CRC();
    for (int i = 0; i < g_Animations->_BoneCount; i++)
        if (g_Animations->_pBones[i]._Name == key)
            return i;
    return -1;
}

void CCivilian::InitTables() {
    s_Parents[IDLE_STD] = IDLE_NONE;
    s_Parents[CIV_IDLE_STD_SORROW] = IDLE_STD;
    s_Parents[CIV_IDLE_CWR] = IDLE_STD;
    s_Parents[CIV_IDLE_KNL] = IDLE_STD;
    s_Parents[CIV_IDLE_KNL_SORROW] = CIV_IDLE_STD_SORROW;
    static const struct {
        CAnimation **ppAnim;
        CRC name;
    } aAnims[] = {
            {&s_Transitions[IDLE_STD][IDLE_STD][TURN_NONE], CRC("civ_std_idle0")},
            {&s_Transitions[CIV_IDLE_CWR][CIV_IDLE_CWR][TURN_NONE], CRC("civ_cwr_idle0")},
            {&s_Transitions[CIV_IDLE_KNL][CIV_IDLE_KNL][TURN_NONE], CRC("civ_knl_idle")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][CIV_IDLE_STD_SORROW][TURN_NONE], CRC("civ_stdSorrow_idle0")},
            {&s_Transitions[CIV_IDLE_KNL_SORROW][CIV_IDLE_KNL_SORROW][TURN_NONE], CRC("civ_knlSorrow_idle0")},
            {&s_Transitions[IDLE_STD][IDLE_STD][TURN_0], CRC("civ_std_turn")},
            {&s_Transitions[IDLE_STD][IDLE_STD][TURN_90L], CRC("civ_std_toStd_W")},
            {&s_Transitions[IDLE_STD][IDLE_STD][TURN_90R], CRC("civ_std_toStd_E")},
            {&s_Transitions[IDLE_STD][IDLE_STD][TURN_180L], CRC("civ_std_toStd_S_CCW")},
            {&s_Transitions[IDLE_STD][IDLE_STD][TURN_180R], CRC("civ_std_toStd_S_CW")},
            {&s_Transitions[CIV_IDLE_KNL][IDLE_STD][TURN_NONE], CRC("civ_knl_toStd")},
            {&s_Transitions[IDLE_STD][CIV_IDLE_KNL][TURN_NONE], CRC("civ_std_toKnl")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][CIV_IDLE_STD_SORROW][TURN_0], CRC("civ_stdSorrow_turn")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][CIV_IDLE_STD_SORROW][TURN_90L], CRC("Civ_Stdsorrow_toStdSorrow_W")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][CIV_IDLE_STD_SORROW][TURN_90R], CRC("Civ_Stdsorrow_toStdSorrow_E")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][CIV_IDLE_STD_SORROW][TURN_180L], CRC("Civ_Stdsorrow_toStdSorrow_S_CCW")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][CIV_IDLE_STD_SORROW][TURN_180R], CRC("Civ_Stdsorrow_toStdSorrow_S_CW")},
            {&s_Transitions[CIV_IDLE_CWR][IDLE_STD][TURN_NONE], CRC("civ_cwr_toStd_N")},
            {&s_Transitions[IDLE_STD][CIV_IDLE_CWR][TURN_NONE], CRC("civ_std_toCwr_N")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][IDLE_STD][TURN_NONE], CRC("civ_stdSorrow_toStd")},
            {&s_Transitions[IDLE_STD][CIV_IDLE_STD_SORROW][TURN_NONE], CRC("civ_std_toStdSorrow")},
            {&s_Transitions[CIV_IDLE_STD_SORROW][CIV_IDLE_KNL_SORROW][TURN_NONE], CRC("civ_stdSorrow_toKnlSorrow")},
            {&s_Transitions[CIV_IDLE_KNL_SORROW][CIV_IDLE_STD_SORROW][TURN_NONE], CRC("civ_knlSorrow_toStdSorrow")},
            {&s_Transitions[CIV_IDLE_KNL_SORROW][IDLE_STD][TURN_NONE], CRC("civ_knlSorrow_toStd")},
            {&s_Transitions[IDLE_STD][CIV_IDLE_KNL_SORROW][TURN_NONE], CRC("civ_std_toKnlSorrow")},
            {&s_HeadTweaks[IDLE_STD], CRC("civ_std_tweak_H")},
            {&s_MoveHeadTweaks[MOVE_RUN], CRC("civ_runRt_tweak_H")},
            {&s_MoveHeadTweaks[MOVE_WLK], CRC("civ_wlkRt_tweak_H")},
            {&s_Move[MOVE_WLK], CRC("civ_wlkRt_trav")},
            {&s_MoveFem[MOVE_WLK], CRC("civ_wlkFemRt_trav")},
            {&s_Start[IDLE_STD][MOVE_WLK][TURN_0], CRC("civ_std_toWlkRt_N_turn5")},
            {&s_Start[IDLE_STD][MOVE_WLK][TURN_90L], CRC("civ_std_toWlkRt_W")},
            {&s_Start[IDLE_STD][MOVE_WLK][TURN_90R], CRC("civ_std_toWlkRt_E")},
            {&s_Start[IDLE_STD][MOVE_WLK][TURN_180R], CRC("civ_std_toWlkRt_S_CW")},
            {&s_Stop[IDLE_STD][MOVE_WLK][TURN_NONE], CRC("civ_wlkRt_toStd_N")},
            {&s_Stop[CIV_IDLE_CWR][MOVE_WLK][TURN_NONE], CRC("civ_wlkRt_toCwr_N")},
            {&s_Move[CIV_MOVE_WLK_SORROW], CRC("civ_wlkSorrow")},
            {&s_MoveFem[CIV_MOVE_WLK_SORROW], CRC("civ_wlkSorrow_fem")},
            {&s_Start[CIV_IDLE_STD_SORROW][CIV_MOVE_WLK_SORROW][TURN_0], CRC("civ_stdSorrow_toWlkSorrow_N5")},
            {&s_Start[CIV_IDLE_STD_SORROW][CIV_MOVE_WLK_SORROW][TURN_90L], CRC("civ_stdSorrow_toWlkSorrow_W")},
            {&s_Start[CIV_IDLE_STD_SORROW][CIV_MOVE_WLK_SORROW][TURN_90R], CRC("civ_stdSorrow_toWlkSorrow_E")},
            {&s_Start[CIV_IDLE_STD_SORROW][CIV_MOVE_WLK_SORROW][TURN_180R], CRC("civ_stdSorrow_toWlkSorrow_S_CW")},
            {&s_Stop[IDLE_STD][CIV_MOVE_WLK_SORROW][TURN_NONE], CRC("civ_wlkSorrow_toStd")},
            {&s_Stop[CIV_IDLE_STD_SORROW][CIV_MOVE_WLK_SORROW][TURN_NONE], CRC("civ_wlkSorrow_toStdSorrow")},
            {&s_Move[MOVE_RUN], CRC("civ_runRt_trav")},
            {&s_MoveFem[MOVE_RUN], CRC("civ_runFemRt_trav")},
            {&s_Start[IDLE_STD][MOVE_RUN][TURN_0], CRC("civ_std_toRunRt_N_turn5")},
            {&s_Start[IDLE_STD][MOVE_RUN][TURN_90L], CRC("civ_std_toRunRt_W")},
            {&s_Start[IDLE_STD][MOVE_RUN][TURN_90R], CRC("civ_std_toRunRt_E")},
            {&s_Start[IDLE_STD][MOVE_RUN][TURN_180R], CRC("civ_std_toRunRt_S_CW")},
            {&s_Stop[IDLE_STD][MOVE_RUN][TURN_NONE], CRC("civ_runRt_toStd_N")},
            {&s_Stop[CIV_IDLE_CWR][MOVE_RUN][TURN_NONE], CRC("civ_runRt_toCwr_N")},
            {&s_Move[CIV_MOVE_COVER], CRC("civ_runCovRt_trav")},
            {&s_MoveFem[CIV_MOVE_COVER], CRC("civ_runCovFemRt_trav")},
            {&s_Start[IDLE_STD][CIV_MOVE_COVER][TURN_0], CRC("civ_std_toRunCovRt_N_turn5")},
            {&s_Start[IDLE_STD][CIV_MOVE_COVER][TURN_90L], CRC("civ_std_toRunCovRt_W")},
            {&s_Start[IDLE_STD][CIV_MOVE_COVER][TURN_90R], CRC("civ_std_toRunCovRt_E")},
            {&s_Start[IDLE_STD][CIV_MOVE_COVER][TURN_180R], CRC("civ_std_toRunCovRt_S_CW")},
            {&s_Stop[IDLE_STD][CIV_MOVE_COVER][TURN_NONE], CRC("civ_runCovRt_toStd_N")},
            {&s_Stop[CIV_IDLE_CWR][CIV_MOVE_COVER][TURN_NONE], CRC("civ_runCovRt_toCwr_N")},
    };
    for (const auto &entry : aAnims)
        *entry.ppAnim = FindAnim(entry.name);
}

void CCivilian::FreeTables() {
    s_bTblInit = false;
}

void CCivilian::HandleEvent(CRC event, CRC params) {
    if (_bSkipAllEvents)
        return;
    // The clips that open and close a door on the left or on the right
    const CRC anim = _pAnim->_pAnim ? _pAnim->_pAnim->_NameCRC : CRC();
    const bool bLeft = anim == CRC(0xf8ed0138) || anim == CRC(0x183c9270);
    const bool bRight = anim == CRC(0xc0c3457b) || anim == CRC(0x30a9ac69);
    if (event == CRC(0xb9f773ef)) {
        if (bLeft)
            SwingDoorClose("LF_Door_Locator", false, 4.5f);
        else if (bRight)
            SwingDoorClose("RF_Door_Locator", false, -4.5f);
    } else if (event == CRC(0xee590160)) {
        const ZeroVector3 axis(0.0f, 1.0f, 0.0f);
        if (bLeft)
            SwingDoorOpen("LF_Door_Locator", axis, 1.5f, -4.5f, false);
        else if (bRight)
            SwingDoorOpen("RF_Door_Locator", axis, 1.5f, 4.5f, false);
    } else if (event == CRC(0x2f6e2b01)) {
        if (!_pCamera)
            return;
        _pCamera->Detach();
        _pCamera->Release();
        _pCamera = nullptr;
    } else if (event == CRC(0x7bb5cfdc)) {
        if (_pCamera)
            return;
        _pCamera = LoadMesh(nullptr, CRC("gb_prp_camera_01"), false);
        if (!_pCamera)
            return;
        _pCamera->SetLocalMatrix(GetIdentityMatrix());
        _pCamera->Attach(_pCtRightGrabBone);
    } else {
        CHuman::HandleEvent(event, params);
    }
}

void CCivilian::SkipIdles() {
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
}

void CCivilian::CreateTransition(TIdlePosture from, TIdlePosture to, CHuman::TTurn turn1, CHuman::TTurn turn2,
        float blend, float inBlend) {
    while (from != to) {
        // (after a clip without a posture the original reads in front of the table)
        CAnimation *const direct = from != IDLE_NONE ? s_Transitions[from][to][0] : nullptr;
        if (direct) {
            QueueAnim(MODE_TRANSITION, from, inBlend, 0.0f, direct, nullptr, 0.0f, 1.0f, 1.0f);
            break;
        }
        if (from < CIV_IDLE_SECONDARY) {
            if (to >= CIV_IDLE_SECONDARY) {
                CreateTransition(from, s_Parents[to], turn1, turn2, blend, inBlend);
                QueueAnim(MODE_TRANSITION, to, _pAnimLast->_InBlend, 0.0f, s_Transitions[s_Parents[to]][to][0], nullptr, 0.0f,
                        1.0f, 1.0f);
                inBlend = 0.0f;
            }
            break;
        }
        QueueAnim(MODE_TRANSITION, s_Parents[from], inBlend, 0.0f, s_Transitions[from][s_Parents[from]][0], nullptr, 0.0f, 1.0f,
                1.0f);
        from = s_Parents[from];
        inBlend = 0.0f;
    }
    if (from == to && turn1 != TURN_NONE && from < CIV_IDLE_SECONDARY) {
        QueueAnim(MODE_TURN, to, inBlend, 0.0f, s_Transitions[to][to][turn1], s_Transitions[to][to][turn2], blend, 1.0f, 1.0f);
        inBlend = 0.0f;
    }
    if (_pAnimLast && _pAnimLast->_Mode == MODE_IDLE && _pAnimLast->_Idle == to && inBlend == 0.0f)
        return;
    if (inBlend > 0.0f && _pAnimLast != _pAnim) {
        _pAnimLast->_OutBlend = 1.0f;
        inBlend = 0.0f;
    }
    QueueAnim(MODE_IDLE, to, inBlend, 0.0f, s_Transitions[to][to][0], nullptr, 0.0f, 1.0f, 1.0f);
}

void CCivilian::ProcessIdle() {
    if (_DmgState >= DMG_IMMOBILE)
        return;
    const float delta = _HasRequestedDir ? SubtractAngles(_CurAngle, _RequestedDir) : 0.0f;
    _HasRequestedDir = false;
    float blend = 0.0f;
    TTurn turn1 = TURN_NONE, turn2 = TURN_NONE;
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
    const TIdlePosture from = _pAnimLast->_Idle;
    if (from == _IdleReq && std::fabs(delta) <= 0.01f)
        return;
    CreateTransition(from, _IdleReq, turn1, turn2, blend, 1.0f);
    RemoveAnim();
}

void CCivilian::SetIdlePosture(TIdlePosture posture) {
    if (posture != IDLE_NONE)
        _IdleReq = posture;
}

static float GetSpeedYHead(float angle) {
    const float speed = std::fabs(angle) * 1.8f + 0.1f;
    return speed + speed;
}

void CCivilian::Tick(float dt) {
    SkipIdles();
    const float time = _pAnim->_Time + dt;
    if (time < _pAnim->_Duration) {
        ApplyAnimation(time);
    } else {
        const float rest = time - _pAnim->_Duration;
        ApplyAnimation(_pAnim->_Duration);
        if (_pAnim->_Mode == MODE_DEATH || IsRidingInVehicle()) {
            _bDead = true;
        } else {
            if (_pAnim->_Mode == MODE_IDLE || _pAnim->_Mode == MODE_CUSTOM_IDLE || _pAnim->_Mode == MODE_CIN_IDLE) {
                _pAnim->_InBlend = 0.0f;
                _pAnim->_OutBlend = 0.0f;
                _pAnim->_Time = 0.0f;
            } else {
                RemoveAnim();
                SkipIdles();
            }
            ApplyAnimation(rest);
        }
    }
    if (IsRidingInVehicle())
        return;

    // The head follows its target, up to 45 degrees to each side
    const CAnim &anim = *_pAnim;
    const TAnimMode mode = anim._Mode;
    CAnimation *tweak = nullptr;
    if (mode == MODE_TURN || mode == MODE_TRIGGER || mode == MODE_IDLE || mode == MODE_MOVE) {
        const float target = _bClearTweaks
                ? 0.0f
                : std::clamp(SubtractAngles(Zero_atan2(_TargetDir.x, _TargetDir.z), _CurAngle) * 1.2732395f, -1.0f, 1.0f);
        if (std::fabs(_HTweak - target) < 0.001f) {
            _HSpeed = 0.0f;
        } else {
            const float delta = target - _HTweak;
            _HSpeed = std::min(_TweakSpeed * dt * ACCEL_HEAD + _HSpeed, GetSpeedYHead(delta));
            const float step = _HSpeed * _TweakSpeed * dt;
            _HTweak = _HTweak + std::min(std::max(delta, 0.0f - step), step);
        }
        if (_HTweak != 0.0f)
            tweak = mode == MODE_MOVE ? s_MoveHeadTweaks[_MoveReq] : anim._Idle != IDLE_NONE ? s_HeadTweaks[anim._Idle] : nullptr;
    } else {
        _HTweak = 0.0f;
    }
    const float tweakTime = (_HTweak + 1.0f) * 0.5f, animTime = anim._Time / anim._Duration;
    const AnimationSet &set = *_Animations;
    for (int i = 1; i < set._BoneCount; i++) {
        BonePose pose = GetPose(anim._pAnim, set, i, animTime);
        if (anim._Blend > 0.0f)
            pose = Mix(pose, GetPose(anim._pAnim2, set, i, animTime), anim._Blend);
        if (tweak)
            AddLayer(pose, GetPose(tweak, set, i, 0.5f), GetPose(tweak, set, i, tweakTime));
        // Out of the pose before over a quarter of the blend's time, and into the first one of the next animation
        if (anim._InBlend <= 0.0f) {
            _OldPos[i] = pose.pos;
            _OldRot[i] = pose.rot;
        } else if (const float t = anim._Time / (anim._InBlend * 0.25f); t < 1.0f) {
            pose = Mix({_OldPos[i], _OldRot[i]}, pose, t);
        }
        if (anim._OutBlend > 0.0f && anim._Next)
            if (const float t = (anim._Duration - anim._Time) / (anim._OutBlend * 0.25f); t < 1.0f)
                pose = Mix(GetPose(anim._Next->_pAnim, set, i, 0.0f), pose, t);
        _Pos[i] = pose.pos;
        _Rot[i] = pose.rot;
    }
    UpdateMove(dt);
}

bool CCivilian::SetPath(ZeroList<ZeroVector3> &path, TMovePosture move, TIdlePosture idle, const ZeroVector3 &dir,
        bool adjust) {
    if (_DmgState >= DMG_IMMOBILE || IsMoving())
        return false;
    const float distance = SetWaypoints(*this, path);
    if (distance < 0.05f) {
        SetIdlePosture(idle);
        SetOrientation(dir);
        return false;
    }
    for (auto *node = _Path.first; node; node = node->next)
        node->info._Distance = distance - node->info._Distance;
    _CurWaypoint = _Path.GetHead();
    _StopIdleReq = idle;
    _MoveReq = move;
    _RequestedStopDir = Zero_atan2(dir.x, dir.z);
    const TIdlePosture from = _pAnimLast->_Idle;
    const TIdlePosture start = move == CIV_MOVE_WLK_SORROW ? CIV_IDLE_STD_SORROW : IDLE_STD;
    if (from != start && (move == MOVE_WLK || move == MOVE_RUN || move == CIV_MOVE_WLK_SORROW)) {
        CreateTransition(from, start, TURN_NONE, TURN_NONE, 0.0f, 1.0f);
        _IdleReq = start;
    }
    return true;
}

// The posture in which a way of moving ends
static TIdlePosture StopPosture(TMovePosture move, TIdlePosture idle) {
    if (move == CIV_MOVE_WLK_SORROW)
        return idle == IDLE_STD ? IDLE_STD : CIV_IDLE_STD_SORROW;
    return idle == CIV_IDLE_CWR ? CIV_IDLE_CWR : IDLE_STD;
}

void CCivilian::UpdateMove(float dt) {
    SkipWaypoints(*this);
    if (!_CurWaypoint.ptr) {
        StopMoving();
        return;
    }
    const CWaypoint &waypoint = _CurWaypoint.ptr->info;
    float x = waypoint._Pos.x - _CurPos.x, z = waypoint._Pos.z - _CurPos.z;
    const TAnimMode mode = _pAnim->_Mode;
    if (mode != MODE_IDLE && mode != MODE_START && mode != MODE_MOVE && mode != MODE_STOP)
        return;
    if (mode != MODE_IDLE && x * x + z * z > 0.01f) {
        float limit = _MoveReq == MOVE_WLK ? TURN_SPEED_WLK : TURN_SPEED_RUN;
        if (mode == MODE_START)
            limit = _LastSpeed / (s_Move[_MoveReq]->_RootTravelLen / s_Move[_MoveReq]->_Duration) * limit;
        limit = limit * dt;
        Turn(std::min(std::max(SubtractAngles(Zero_atan2(x, z), _pAnim->_MoveAngle), 0.0f - limit), limit));
    }
    float travel = std::sqrt(_pAnim->_TransLeft.z * _pAnim->_TransLeft.z + _pAnim->_TransLeft.x * _pAnim->_TransLeft.x);
    const float distance = std::sqrt(x * x + z * z) + waypoint._Distance;
    if (mode == MODE_IDLE) {
        if (_Stopping) {
            StopMoving();
            return;
        }
        TIdlePosture idle = _pAnim->_Idle;
        float scale;
        TTurn turn = TurnFor(SubtractAngles(_CurAngle, Zero_atan2(x, z)), scale);
        if (!s_Start[idle][_MoveReq][TURN_0] && (idle == CIV_IDLE_CWR || idle == CIV_IDLE_KNL))
            idle = s_Parents[idle];
        if (!s_Start[idle][_MoveReq][turn] && (turn == TURN_180L || turn == TURN_180R)) {
            turn = turn == TURN_180L ? TURN_90L : TURN_90R;
            scale = scale * 2.0f;
        }
        ClearTail();
        QueueAnim(MODE_START, idle, 1.0f, 0.0f, s_Start[idle][_MoveReq][turn], nullptr, 0.0f, scale, 1.0f);
        _pAnimLast->_StartAngle = s_TurnAngles[turn];
        return;
    }
    if (mode != MODE_STOP) {
        // The next step, or the stop when that ends nearer to the goal
        const TIdlePosture idle = _StopIdleReq == IDLE_NONE ? _IdleReq : _StopIdleReq;
        const TIdlePosture posture = StopPosture(_MoveReq, idle);
        _RequestedDir = _RequestedStopDir;
        _HasRequestedDir = true;
        CAnimation *const stop = s_Stop[posture][_MoveReq][0];
        CAnimation *const move = _bFemale ? s_MoveFem[_MoveReq] : s_Move[_MoveReq];
        int steps = 0;
        for (;; steps++) {
            const float now = stop->_RootTravelLen + travel - distance, next = now + stop->_RootTravelLen;
            if ((now >= 0.0f || next >= 0.0f) && std::fabs(now) < std::fabs(next))
                break;
            travel = move->_RootTravelLen + travel;
        }
        travel = stop->_RootTravelLen + travel;
        if (steps < 1) {
            const float out = posture == idle ? 0.0f : 1.0f;
            if (!CheckNextAnim(MODE_STOP, idle, 1.0f, out, stop, nullptr, 0.0f, 1.0f, 1.0f)) {
                ClearTail();
                QueueAnim(MODE_STOP, idle, 1.0f, out, stop, nullptr, 0.0f, 1.0f, 1.0f);
                CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
            }
            _Stopping = true;
        } else {
            if (!CheckNextAnim(MODE_MOVE, IDLE_NONE, 0.0f, 0.0f, move, nullptr, 0.0f, 1.0f, 1.0f)) {
                ClearTail();
                QueueAnim(MODE_MOVE, IDLE_NONE, 0.0f, 0.0f, move, nullptr, 0.0f, 1.0f, 1.0f);
            }
            _Stopping = false;
        }
        if (_StopIdleReq != IDLE_NONE)
            _IdleReq = _StopIdleReq;
        _StopIdleReq = IDLE_NONE;
    }
    if (travel > 0.0f) {
        _pAnim->_MoveScale = distance / travel;
        if (_pAnim->_Next)
            _pAnim->_Next->_MoveScale = distance / travel;
    }
}

void CCivilian::StopMoving() {
    _CurWaypoint.ptr = nullptr;
    if (_Path.GetCount() && !_Stopping) {
        if (_StopIdleReq != IDLE_NONE)
            _IdleReq = _StopIdleReq;
        const TAnimMode mode = _pAnim->_Mode, last = _pAnimLast->_Mode;
        if (mode == MODE_IDLE) {
            const TIdlePosture from = _pAnim->_Idle;
            ClearQueue();
            CreateTransition(from, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        } else if (last == MODE_START || last == MODE_MOVE || mode == MODE_START || mode == MODE_MOVE) {
            const TIdlePosture idle = StopPosture(_MoveReq, _IdleReq);
            ClearQueue();
            QueueAnim(MODE_STOP, _IdleReq, 1.0f, 0.0f, s_Stop[idle][_MoveReq][0], nullptr, 0.0f, 1.0f, 1.0f);
            CreateTransition(idle, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        }
    }
    _Stopping = false;
    _StopIdleReq = IDLE_NONE;
    _Path.RemoveAll();
}

bool CCivilian::IsSighted() {
    return false;
}

void CCivilian::SetDamageState(TDamageState state) {
    if (state == _DmgState || (state != DMG_IMMOBILE && state != DMG_DEAD))
        return;
    if (state == DMG_DEAD) {
        _fAccumulatedLimbMovement = 0.0f;
        _fLimbMovementTimer = 0.0f;
        ActivateRagdoll();
    }
    _DmgState = DMG_DEAD;
}

CCivilian::CCivilian() {
    Reset();
    _pCamera = nullptr;
    _bFemale = false;
}

CCivilian::~CCivilian() {
    delete _pPhysics;
    _pPhysics = nullptr;
    if (_pCamera)
        _pCamera->Release();
}

void CCivilian::InitInstance(const WLDCivilian *pDesc, const char *DisplayName, const char *VoiceName) {
    Reset();
    CHuman::InitInstance(pDesc->name, pDesc->mesh, CRC("civilian"), DisplayName, VoiceName);
    if (!s_bTblInit) {
        g_Animations = _Animations;
        InitTables();
        s_bTblInit = true;
    }
    ClearQueue();
    QueueAnim(MODE_IDLE, IDLE_STD, 0.0f, 0.0f, s_Transitions[IDLE_STD][IDLE_STD][0], nullptr, 0.0f, 0.0f, 0.0f);
    _pPhysics = new CPhysicalCharacter(this, 0.3f, ZeroVector3(-5.0f, -5.0f, 0.0f), 70.0f);
    _CurAngle = _RequestedDir = ZeroQuaternion(pDesc->matrix).GetRotY();
    _TargetDir = ZeroVector3(Zero_sin(_CurAngle), 0.0f, Zero_cos(_CurAngle));
    SetLocalMatrix(pDesc->matrix);
    const ZeroVector4 &pos = pDesc->matrix.posit___;
    SetInitialPosition(ZeroVector3(pos.x, pos.y, pos.z));
    FindHumanParts(*this);
    SetSphereSize(ZeroVector4(0.0f, 0.0f, 0.0f, 0.0f));
    SetAnimHead(pDesc->head);
    CSceneManager::Get().AddSceneObject(this, 0x4e);
    _bFemale = pDesc->female;
    SetupHeadsAndWeaponLods();
}

void CCivilian::SetInitialOrientation(const ZeroVector3 &Dir) {
    _CurAngle = Zero_atan2(Dir.x, Dir.z);
    _TargetDir = ZeroVector3(Zero_sin(_CurAngle), 0.0f, Zero_cos(_CurAngle));
}

void CCivilian::Reset() {
    _HTweak = 0.0f;
    _HSpeed = 0.0f;
    _TargetDir = ZeroVector3(0.0f, 0.0f, 0.0f);
    _bClearTweaks = true;
    _DeathTimer = DEATH_TIMER;
    _cIsMoaning = 0.0f;
    _bDead = false;
}

void CCivilian::Update(float dt) {
    if ((USE_DEBUGID && !(id == DEBUGID)) || !_bHumanActive || IsRidingInVehicle())
        return;
    UpdateLimbMovement(dt);
    UpdateDeadGuy(dt);
    UpdateInjury(dt);
    if (!_bUseRagdoll || !_pRagdoll) {
        Tick(dt);
        if (IsRidingInVehicle())
            return;
        UpdateHuman(dt, true);
        if (_pRagdoll)
            _pRagdoll->UpdateBones(dt);
    } else {
        _pRagdoll->Update(dt);
        _pRagdoll->UpdateBones(dt);
        _fRagdollTime = _fRagdollTime + dt;
        UpdateHuman(dt, false);
    }
    if (_DmgState != DMG_DEAD)
        UpdateBound();
}

void CCivilian::SetTweakDirection(TTweakPoint point, ZeroVector3 Dir, float speed) {
    if (USE_DEBUGID && !(id == DEBUGID))
        return;
    if (speed != 0.0f)
        _TweakSpeed = speed;
    _TargetDir = Dir.GetNormalize();
    _bClearTweaks = false;
}

ZeroVector3 CCivilian::GetTweakDirection() {
    return _TargetDir;
}

ZeroVector3 CCivilian::GetCurTweakDirection() {
    const float angle = _HTweak * 0.7853982f + _CurAngle;
    return ZeroVector3(Zero_sin(angle), 0.0f, Zero_cos(angle));
}

void CCivilian::ClearTweakDirection() {
    if (!USE_DEBUGID || id == DEBUGID)
        _bClearTweaks = true;
}

bool CCivilian::IsTweakCleared() {
    return _bClearTweaks && std::fabs(_HTweak) < 0.01f;
}

bool CCivilian::ReadyToShoot() {
    return false;
}

bool CCivilian::TriggerAnimation(TTriggerAnim trigger, float &dur) {
    return false;
}

// A clip of his own animations or of the cinematic's
CAnimation *CCivilian::FindCustomAnim(CRC name, AnimationSet *pCustomAnim) {
    CAnimation *anim = _Animations->Find(name);
    if (!anim && pCustomAnim) {
        anim = pCustomAnim->Find(name);
        _cCinematicAnimSet = pCustomAnim->_Name;
    }
    return anim;
}

bool CCivilian::QueueCustomAnim(CRC name, AnimationSet *pCustomAnim, TIdlePosture start, TIdlePosture end, bool inBlend,
        bool outBlend, float *dur) {
    if (IsMoving())
        return false;
    CAnimation *anim = FindCustomAnim(name, pCustomAnim);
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

bool CCivilian::QueueCustomAnim(CRC, CRC, float, AnimationSet *, TIdlePosture, TIdlePosture, bool, bool, float *) {
    return false;
}

bool CCivilian::SetCustomIdle(CRC name, AnimationSet *pCustomAnim) {
    _CustomIdle = name.NotEmpty() ? FindCustomAnim(name, pCustomAnim) : nullptr;
    return !name.NotEmpty() || _CustomIdle;
}

void CCivilian::ResetIdle() {
    StopMoving();
    ClearQueue();
    CreateTransition(_IdleReq, _IdleReq, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
}

TIdlePosture CCivilian::GetStdIdle(CRC key) {
    for (int i = 0; i < CIV_IDLE_POSTURES; i++)
        if (s_StdIdles[i] == key)
            return static_cast<TIdlePosture>(i);
    return IDLE_NONE;
}

void CCivilian::QueueStdIdle(TIdlePosture stdIdle, AnimationSet *pCustomAnim, bool immediate) {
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
        const RuleIdle *pRule = CCinematicManager::Get().FindCivRuleIdle(_pAnimLast->_pAnim->_NameCRC);
        _cCinematicAnimSet = pCustomAnim->_Name;
        if (pRule) {
            from = GetStdIdle(pRule->parent);
            if (CAnimation *anim = FindCustomAnim(pRule->outTransition, pCustomAnim))
                QueueAnim(MODE_CUSTOM, from, 1.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
        }
    }
    CreateTransition(from, stdIdle, TURN_NONE, TURN_NONE, 0.0f, inBlend);
    SetIdlePosture(stdIdle);
}

bool CCivilian::ExitCinIdle(AnimationSet *pCustomAnim) {
    TIdlePosture idle = IDLE_STD;
    if (_pAnimLast->_Mode == MODE_CIN_IDLE && pCustomAnim) {
        _cCinematicAnimSet = pCustomAnim->_Name;
        const RuleIdle *pRule = CCinematicManager::Get().FindCivRuleIdle(_pAnimLast->_pAnim->_NameCRC);
        const TIdlePosture parent = pRule ? GetStdIdle(pRule->parent) : IDLE_NONE;
        if (parent != IDLE_NONE)
            if (CAnimation *anim = FindCustomAnim(pRule->outTransition, pCustomAnim)) {
                QueueAnim(MODE_CUSTOM, parent, 1.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
                idle = parent;
            }
    }
    CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
    SetIdlePosture(IDLE_STD);
    return true;
}

bool CCivilian::QueueCinIdle(CAnimation *anim, AnimationSet *pCustomAnim, bool immediate) {
    if (!pCustomAnim)
        return false;
    _cCinematicAnimSet = pCustomAnim->_Name;
    const RuleIdle *pRule = CCinematicManager::Get().FindCivRuleIdle(anim->_NameCRC);
    if (!pRule)
        return false;
    if (!immediate && _pAnimLast) {  // (the original does not ask for the last one)
        if (_pAnimLast->_Mode == MODE_IDLE) {
            if (const TIdlePosture parent = GetStdIdle(pRule->parent); parent != IDLE_NONE) {
                CreateTransition(_pAnimLast->_Idle, parent, TURN_NONE, TURN_NONE, 0.0f, 1.0f);
                if (CAnimation *in = FindCustomAnim(pRule->inTransition, pCustomAnim))
                    QueueAnim(MODE_CUSTOM, parent, 1.0f, 0.0f, in, nullptr, 0.0f, 1.0f, 1.0f);
            }
        } else if (_pAnimLast->_Mode == MODE_CIN_IDLE && anim->_NameCRC == _pAnimLast->_pAnim->_NameCRC) {
            return true;
        }
    }
    QueueAnim(MODE_CIN_IDLE, IDLE_NONE, 0.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
    return true;
}

bool CCivilian::QueueCinAnimation(CRC name, AnimationSet *pCustomAnim, float *dur, float scale, bool immediate) {
    if (_DmgState >= DMG_IMMOBILE || IsMoving())
        return false;
    if (const TIdlePosture idle = GetStdIdle(name); idle != IDLE_NONE) {
        if (immediate)
            ClearQueue();
        QueueStdIdle(idle, pCustomAnim, immediate);
        return true;
    }
    CAnimation *anim = FindCustomAnim(name, pCustomAnim);
    if (!anim)
        return false;
    if (immediate)
        ClearQueue();
    if (dur)
        *dur = anim->_Duration;
    if (QueueCinIdle(anim, pCustomAnim, false))
        return true;
    if (!pCustomAnim)
        return false;
    const RuleTrigger *pRule = CCinematicManager::Get().FindCivRuleTrigger(name);
    _cCinematicAnimSet = pCustomAnim->_Name;
    if (!pRule)
        return false;
    if (!immediate) {
        if (const TIdlePosture idle = GetStdIdle(pRule->inIdle); idle != IDLE_NONE) {
            QueueStdIdle(idle, pCustomAnim, false);
        } else if (pRule->inIdle.NotEmpty()) {
            if (CAnimation *in = FindCustomAnim(pRule->inIdle, pCustomAnim))
                QueueCinIdle(in, pCustomAnim, false);
        }
    }
    QueueAnim(MODE_CUSTOM, IDLE_NONE, immediate ? 0.0f : 1.0f, 0.0f, anim, nullptr, 0.0f, 1.0f, 1.0f);
    _pAnimLast->_Duration = _pAnimLast->_Duration * scale;
    if (const TIdlePosture idle = GetStdIdle(pRule->outIdle); idle != IDLE_NONE) {
        CreateTransition(idle, idle, TURN_NONE, TURN_NONE, 0.0f, 0.0f);
        SetIdlePosture(idle);
    } else if (pRule->outIdle.NotEmpty()) {
        if (CAnimation *out = FindCustomAnim(pRule->outIdle, pCustomAnim))
            QueueAnim(MODE_CIN_IDLE, IDLE_NONE, 0.0f, 0.0f, out, nullptr, 0.0f, 1.0f, 1.0f);
    }
    return true;
}

ZeroVector3 CCivilian::GetGrenadePos(TTriggerAnim trigger, bool kneel) const {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

void CCivilian::Activate() {
    _bHumanActive = true;
    _pPhysics->_bActive = true;
    SetHidden(false);
    _pAISoldier->_bActive = true;
}

void CCivilian::DeActivate() {
    _pPhysics->_bActive = false;
    _pAISoldier->KillActions(true, nullptr, true, false, AER_ABORTED);
    _pAISoldier->CAIActor::Update(0.0f);
    _pAISoldier->_bActive = false;
    CHuman::DeActivate();
}

float CCivilian::CalcETA(const ZeroVector3 &Target, TMovePosture move) {
    const float x = Target.x - _CurPos.x, z = Target.z - _CurPos.z;
    float scale;
    const TTurn turn = TurnFor(SubtractAngles(_CurAngle, Zero_atan2(x, z)), scale);
    const CAnimation *const *starts = s_Start[_pAnim->_Idle][move];
    const CAnimation *start = starts[turn];
    if (!start)
        start = turn == TURN_180L ? starts[TURN_90L] : turn == TURN_180R ? starts[TURN_90R] : nullptr;
    const float travel = start ? start->_RootTravelLen : 0.0f, duration = start ? start->_Duration : 0.0f;
    return (std::sqrt(z * z + x * x) - travel) / (s_Move[move]->_RootTravelLen / s_Move[move]->_Duration) + duration;
}

void CCivilian::UpdateInjury(float dt) {
    if (_DmgState != DMG_IMMOBILE)
        return;
    _DeathTimer = _DeathTimer - dt;
    if (_DeathTimer < 0.0f)
        SetDamageState(DMG_DEAD);
    _cIsMoaning = _cIsMoaning - dt;
    if (_cIsMoaning < 0.0f)
        _cIsMoaning = 5.0f;
}

uint32_t CCivilian::HashState() {
    ZeroVector3 pos(0.0f, 0.0f, 0.0f);
    float s = 0.0f, x = 0.0f, y = 0.0f, z = 0.0f;
    for (int i = 0; i < _Animations->_BoneCount; i++) {
        pos = pos + _Pos[i] + _OldPos[i];
        s = _Rot[i].s + _OldRot[i].s + s;
        x = _Rot[i].x + _OldRot[i].x + x;
        y = _Rot[i].y + _OldRot[i].y + y;
        z = _Rot[i].z + _OldRot[i].z + z;
    }
    const float sum = pos.z + pos.y + pos.x + _cIsMoaning + _DeathTimer + _TargetDir.z + _TargetDir.y + _TargetDir.x + _HSpeed +
            _HTweak + s + z + y + x;
    return CHuman::HashState() + _bClearTweaks + _bDead + FloatBits(sum);
}

void CCivilian::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CHuman::LoadSave(pStream, pass);
    const auto F = [&](float &value) {
        if (pass == LSP_SAVE)
            pStream->WriteF32(value);
        else
            value = pStream->ReadF32();
    };
    const auto Bit = [&](bool &value) {
        if (pass == LSP_SAVE)
            pStream->WriteBit(value);
        else
            value = pStream->ReadBit();
    };
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pAISoldier);
        break;
    case LSP_LINK_LOAD:
        _pAISoldier = static_cast<CAISoldier *>(LoadPtr(pStream));
        break;
    case LSP_SAVE:
    case LSP_LOAD:
        F(_HTweak);
        F(_HSpeed);
        if (pass == LSP_SAVE)
            pStream->WriteVector3(_TargetDir);
        else
            _TargetDir = pStream->ReadVector3();
        Bit(_bClearTweaks);
        F(_DeathTimer);
        F(_cIsMoaning);
        Bit(_bDead);
        break;
    default:
        break;
    }
}

void CCivilian::ActivateRagdoll() {
    CHuman::ActivateRagdoll();
}

void CCivilian::ResetRagdoll() {
    _bUseRagdoll = true;
    _bPhysical = false;
    _fStiffTime = 0.0f;
    _fRagdollTime = 0.0f;
}

bool CCivilian::FireGun(const ZeroVector3 &target, CAIActor *pTarget) {
    return false;
}

bool CCivilian::ReloadGun() {
    return false;
}

void CCivilian::FireAbort() {}

bool CCivilian::IsFiring() {
    return false;
}

bool CCivilian::IsOutOfAmmo() {
    return true;
}

CCivilian *CCivilian::GetCivilian() {
    return this;
}

void CCivilian::CivilianLoad() {}

void CCivilian::CivilianShoot() {}

bool CCivilian::CornerFire(TCornerFire corner) {
    return false;
}

int CCivilian::FindBone(CRC) {
    UNPORTED_RETURN("CCivilian::FindBone", int);  // inlined
}

void CCivilian::RenderCallback(ZeroCamera *, ZeroRenderItem &) {
    UNPORTED("CCivilian::RenderCallback");  // inlined
}

bool CCivilian::CornerRecover(TCornerFire corner, const ZeroVector3 &target, const ZeroVector3 &dir) {
    return false;
}

bool CCivilian::StairsBreach(const ZeroVector3 &target, const ZeroVector3 &dir, bool left) {
    return false;
}

const char *CCivilian::GetAnimationSoundPrefix() const {
    return "Animation::anm_civ";
}

CLoadSave *CCivilian::LoadSaveCreateInstance() {
    return new CCivilian;
}

int CCivilian::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

const char *CCivilian::GetDebugName() const {
    return "CCivilian";
}

}  // namespace fswth
