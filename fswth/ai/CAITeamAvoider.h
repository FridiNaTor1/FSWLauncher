#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIFormation.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAILeadOff {
public:
    bool operator>(const CAILeadOff &) const;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);

    // The original leaves these as they are until the load's data pass
    CCore *_pCore{};
    ZeroVector3 _Intersection{};
    float _ETA{};
    CAIRoute *_pRoute{};
    bool _bStarted{};
};

class CAIRoute {
public:
    CAIRoute(const CAIRoute &copyFrom);
    CAIRoute(CCore *pS, ZeroVector3 &sv, ZeroVector3 &v, ZeroVector3 &tv, bool bP, ZeroVector3 &f);
    CAIRoute();
    ~CAIRoute();
    ZeroList<CAILeadOff> *GetLeadOffList();
    float GetStallTime();
    CCore *GetCore();
    bool Intersects(CAIRoute &route, ZeroVector3 &outIP);
    void CalculatePriority();
    void CalculateStallTime(CAIRoute *pPrevRoute, bool bExtraStall);
    bool operator>(const CAIRoute &) const;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CAIRoute &operator=(const CAIRoute &) = default;

    CCore *_pCore;
    ZeroVector3 _Target;
    ZeroVector3 _Facing;
    ZeroVector3 _TeamTarget;
    ZeroVector3 _Start;
    float _Priority;
    float _StallTime;
    ZeroList<CAILeadOff> _LeadOffList;
    union {
        struct {
            unsigned int _bSingleFileNeeded : 1;
        };
        unsigned int _Flags;
    };
};

class CAITeamAvoider {
public:
    CAITeamAvoider(const CAITeamAvoider &) = default;
    CAITeamAvoider();
    ~CAITeamAvoider();
    void Setup(CAITeamHandle, ZeroVector3 &, CAIFormation &, CAIAction *, bool, bool);
    void Update(float dt);
    CAIRoute *GetRoute(CCore *pCore, int *pOutIndex);
    bool ClearToMove(CAISoldier *pSoldier);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    bool IsReady();
    bool SingleFileNeeded(CAISoldier *pSoldier, ZeroVector3 &Target);
    CAITeamAvoider &operator=(const CAITeamAvoider &) = default;

    CAITeamHandle _TeamHandle;
    ZeroVector3 _Target;
    CAIFormation _Formation;
    bool _bReady;
    bool _bStayTight;
    ZeroList<CAIRoute> _RouteList;
    float _ElapsedTime;
};

float CalculateETA(CAISoldier *pSoldier, ZeroVector3 &Target);

}  // namespace fswth
