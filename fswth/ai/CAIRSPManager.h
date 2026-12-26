#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CAIRSPManager {
public:
    ~CAIRSPManager();
    CAIRSPManager();
    void Init();
    void RegisterActor(CCore *pActor);
    void UnregisterActor(CCore *pActor);
    int FindActor(CCore *pActor);
    static CAIRSPManager &Get();
    float GetDistance(CCore *pA, CCore *pB);
    CAITeam *FindClosestTeam(CRC, CCore *);
    CAISoldier *FindClosestSoldier(CRC, CCore *);
    void FindSoldierInRadius(CCore *pActor, float radius, ZeroList<CCore *> &outList, bool bIsOut);
    bool IsAnyEnemyWithinRadius(CCore *pActor, float radius);
    bool IsAnyEnemyWithinShortRange(CCore *pActor);
    void Clear();

    CCore *_pIndexLookup[256];
    int _nActors;
};

}  // namespace fswth
