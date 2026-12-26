#include "fswth/objects/soldiers/CDownPoseManager.h"

#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

CDownPoseManager::CDownPoseManager() {
    static constexpr struct {
        CRC name;
        int from, to;
        bool bIdle;
    } aAnims[] = {
            {CRC("sld1_ArchingBack"), 0, 0, false},
            {CRC("sld1_DeadPose_ReachingOut"), 0, 0, false},
            {CRC("sld1_HeadRolling"), 0, 0, false},
            {CRC("sld1_LyingDown_to_KneesUp"), 0, 1, false},
            {CRC("sld1_PainedRoll_toFetal"), 0, 2, false},
            {CRC("sld1_ArchingBack1"), 1, 1, false},
            {CRC("sld1_ArmWound"), 1, 1, false},
            {CRC("sld1_CharleyHorse"), 1, 1, false},
            {CRC("sld1_HeadRolling1"), 1, 1, false},
            {CRC("sld1_LightlyWounded"), 1, 1, false},
            {CRC("sld1_Sustained_ReachingOut"), 1, 1, false},
            {CRC("sld1_KneesUp_to_LyingDown"), 1, 0, false},
            {CRC("sld1_KneesUp_to_Fetal"), 1, 2, false},
            {CRC("sld1_PainedRoll_toFetal1"), 1, 2, false},
            {CRC("sld1_Collapse_toStomach"), 2, 3, false},
            {CRC("sld1_Fetal_SideReachingOut"), 2, 2, false},
            {CRC("sld1_HoldingGuts"), 2, 2, false},
            {CRC("sld1_HurtLeg"), 2, 2, false},
            {CRC("sld1_ReachingOut"), 2, 2, false},
            {CRC("sld1_PainedRoll_toLyingDown"), 2, 0, false},
            {CRC("sld1_beingAided"), 2, 0, false},
            {CRC("sld1_ReachingForward"), 3, 3, false},
            {CRC("sld1_TryingToGetUp"), 3, 3, false},
            {CRC("sld1_Rolloff_Stomach"), 3, 2, false},
            {CRC("Sld1_rolloff_stomach_toLyingDown"), 3, 0, false},
            {CRC("sld1_LyingDown_idle"), 0, 0, true},
            {CRC("sld1_Stomach_idle"), 3, 3, true},
            {CRC("sld1_Fetal_idle"), 2, 2, true},
            {CRC("sld1_KneesUp_idle"), 1, 1, true},
    };
    for (const auto &kAnim : aAnims)
        AddAnimation(kAnim.name, kAnim.from, kAnim.to, kAnim.bIdle);
}

CDownPoseManager &CDownPoseManager::Get() {
    static CDownPoseManager singleton;
    return singleton;
}

void CDownPoseManager::AddAnimation(CRC animCRC, int fromPose, int toPose, bool bIdle) {
    const auto Slot = [](auto &array, int index) -> auto & {
        for (int i = array.GetCount(); i <= index; i++)
            array.Add(nullptr);
        return array[index];
    };
    Pose *&pPose = Slot(_poseArray, fromPose);
    if (!pPose)
        pPose = new Pose;
    PoseLink *&pLink = Slot(pPose->_poseLinkArray, toPose);
    if (!pLink)
        pLink = new PoseLink;
    pLink->AddAnim(animCRC, bIdle);
}

static const CDownPoseManager::PoseLink *FindLink(const CDownPoseManager &kPoses, int from, int to) {
    const CDownPoseManager::Pose *pPose = from < kPoses._poseArray.GetCount() ? kPoses._poseArray[from] : nullptr;
    return pPose && to < pPose->_poseLinkArray.GetCount() ? pPose->_poseLinkArray[to] : nullptr;
}

CRC CDownPoseManager::GetIdleAnimation(int pose, int index) {
    const PoseLink *pLink = FindLink(*this, pose, pose);
    const int count = pLink ? pLink->_idleAnimArray.GetCount() : 0;
    return count > 0 ? pLink->_idleAnimArray[index % count]._crc : CRC();
}

CRC CDownPoseManager::GetAnimation(int fromPose, int toPose, int index) {
    const PoseLink *pLink = FindLink(*this, fromPose, toPose);
    const int count = pLink ? pLink->_animArray.GetCount() : 0;
    return count > 0 ? pLink->_animArray[index % count]._crc : CRC();
}

// The animations that lead from one pose to another, over others where there is none between the two
int CDownPoseManager::GetAnimationQueue(int poseFrom, int poseTo, int index, CRC *paDest, int destSize, int iWrite) {
    static int s_aFromPose[16], s_aToPose[16];
    if (iWrite >= destSize)
        return 0;
    if (const CRC anim = GetAnimation(poseFrom, poseTo, index); anim.NotEmpty()) {
        s_aToPose[iWrite] = poseTo;
        s_aFromPose[iWrite] = poseFrom;
        paDest[iWrite] = anim;
        return iWrite + 1;
    }
    for (int pose = 0; pose < _poseArray.GetCount(); pose++) {
        if (pose == poseFrom || pose == poseTo)
            continue;
        bool bPassed = false;
        for (int i = 0; i < iWrite && !bPassed; i++)
            bPassed = pose == s_aFromPose[i] || pose == s_aToPose[i];
        const CRC anim = bPassed ? CRC() : GetAnimation(poseFrom, pose, index);
        if (!anim.NotEmpty())
            continue;
        paDest[iWrite] = anim;
        s_aFromPose[iWrite] = poseFrom;
        s_aToPose[iWrite] = pose;
        if (const int count = GetAnimationQueue(pose, poseTo, index, paDest, destSize, iWrite + 1))
            return count;
    }
    return 0;
}

// The pose that an animation leads to
int CDownPoseManager::GetPoseFromAnimCRC(CRC animCRC, bool bIdle) {
    for (int from = 0; from < _poseArray.GetCount(); from++)
        for (int to = 0; _poseArray[from] && to < _poseArray[from]->_poseLinkArray.GetCount(); to++)
            if (PoseLink *pLink = _poseArray[from]->_poseLinkArray[to]; pLink && pLink->Exists(animCRC, bIdle))
                return to;
    return -1;
}

void CDownPoseManager::PoseLink::AddAnim(CRC anim, bool bIdle) {
    (bIdle ? _idleAnimArray : _animArray).Add(Anim(anim, bIdle));
}

bool CDownPoseManager::PoseLink::Exists(CRC anim, bool bIdle) {
    const auto &array = bIdle ? _idleAnimArray : _animArray;
    for (int i = 0; i < array.GetCount(); i++)
        if (array[i]._crc == anim)
            return true;
    return false;
}

CDownPoseManager::Anim::Anim(CRC anim, bool) : _crc(anim) {}

}  // namespace fswth
