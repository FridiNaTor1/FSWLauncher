#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct CAttackPosition {
    CAttackPosition();

    ZeroVector3 _vAttackDestination;
    ZeroVector3 _vPosition;
    unsigned short _iNodeID;
    unsigned char _iAttackSlots;
};

class CGroupBrain {
public:
    CGroupBrain(const CGroupBrain &) = default;
    CGroupBrain();
    virtual ~CGroupBrain();
    void SetStrategicEncounter(CRC);
    CStrategicEncounter *GetStrategicEncounter();
    void Update(float fElapsedTime, CGroup *pGroup, unsigned char iSide);
    void UpdateAttackPosList(unsigned char iSide);
    CAttackPosition *FindClosestAttackPosition(CCore *pCore);
    CAttackPosition *FindNextClosestAttackPosition(CCore *pCore, CAttackPosition *pLastPosition);
    CGroupBrain &operator=(const CGroupBrain &) = default;

    CStrategicEncounter *_pStrategicEncounter;
    ZeroList<CAttackPosition> _attackPositions;
};

bool AttackPosSort(const CAttackPosition &a, const CAttackPosition &b);

}  // namespace fswth
