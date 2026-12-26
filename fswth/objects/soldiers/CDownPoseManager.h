#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"

namespace fswth {

class CDownPoseManager {
public:
    struct Anim;
    struct PoseLink;
    struct Pose;
    struct Anim {
        Anim(const CDownPoseManager::Anim &) = default;
        Anim(CRC = {}, bool = {});
        Anim &operator=(const Anim &) = default;

        CRC _crc;
    };
    struct PoseLink {
        void AddAnim(CRC, bool);
        bool Exists(CRC, bool);

        ZeroDynArray<CDownPoseManager::Anim,4> _idleAnimArray;
        ZeroDynArray<CDownPoseManager::Anim,4> _animArray;
    };
    struct Pose {
        ZeroDynArray<CDownPoseManager::PoseLink *,4> _poseLinkArray;
    };

    CDownPoseManager();
    static CDownPoseManager &Get();
    CRC GetIdleAnimation(int pose, int index);
    CRC GetAnimation(int fromPose, int toPose, int index);
    int GetAnimationQueue(int poseFrom, int poseTo, int index, CRC *paDest, int destSize, int iWrite);
    void AddAnimation(CRC, int, int, bool);
    int GetPoseFromAnimCRC(CRC, bool);

    ZeroDynArray<CDownPoseManager::Pose *,4> _poseArray;
};

}  // namespace fswth
