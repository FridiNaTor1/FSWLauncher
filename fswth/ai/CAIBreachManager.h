#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CAIBreachPosition {
public:
    CAIBreachPosition();
    ~CAIBreachPosition() = default;

    CCore *_pSoldierCore;
    CAICellEdge *_pPosition;
    int _Index;
};

class CAIBreach {
public:
    CAIBreach(const CAIBreach &kCopyFrom);
    CAIBreach(CAIRoom * = {});
    ~CAIBreach();
    bool Update(float dt);
    CAIRoom *GetRoom();
    void AddAttacker(CCore *pSoldier);
    void RemoveAttacker(CCore *);
    void SetDefender(CCore *pSoldier, CAICellEdge *pLocation, int iIndex, bool bRemoveFromBreach, bool bFuture);
    void SetEntryPortal(CAICellEdge *);
    void SetFromRoom(CAIRoom *);
    void ResolveGrenade();
    void GetOccupancy(CAICellEdge *pEdge, CAISoldier *pRep, ZeroList<CAIBreachPosition> &outOccupants);
    void ScanForDefenders(CAISoldier *pAttacker);
    bool ShouldStand(CAISoldier *pSoldier, CAICellEdge *pEdge, int iIndex);
    bool OwnsRoom(CAISoldier *pSoldier);
    bool BreachingRoom(CAISoldier *pSoldier);
    CAIBreachPosition *FindDefender(const ZeroVector3 &vPos);
    CAIBreachPosition *FindDefender(CCore *pSoldier);
    bool RegisterDefender(CAISoldier *pSoldier, const ZeroVector3 &vDefendPos, bool bFuture);
    CAIBreachPosition *FindPosition(CAICellEdge *pEdge, int iIndex);
    void SetHold(bool);
    void SetBreacher(CCore *);
    CAIBreach &operator=(const CAIBreach &) = default;

    CAIRoom *_pRoom;
    CAIRoom *_pFromRoom;
    CAICellEdge *_pEntryPortal;
    ZeroList<CCore *> _Attackers;
    ZeroList<CCore *> _Defenders;
    ZeroList<CAIBreachPosition> _Positions;
    float _KillTime;
    CCore *_pOwnerCore;
    CCore *_pBreacherCore;
    bool _bHold : 1;
};

class CAIBreachManager {
public:
    ~CAIBreachManager();
    CAIBreachManager(const CAIBreachManager &) = default;
    CAIBreachManager();
    void Setup();
    void Update(float dt);
    void Cleanup();
    void CheckForBreach(CAISoldier *pSoldier, bool bMoving, bool bGrenade);
    CAIBreach *FindBreach(CAIRoom *pRoom);
    void AddBreach(CAIBreach &);
    CAIBreach *StartBreach(CAISoldier *pAttacker, CAIRoom *pStartRoom, CAIRoom *pEndRoom, bool bHold);
    void ResolveGrenade(const ZeroVector3 &vExplosionPos);
    static CAIBreachManager &Get();
    CAIBreachManager &operator=(const CAIBreachManager &) = default;

    ZeroList<CAIBreach> _Breaches;
};

}  // namespace fswth
