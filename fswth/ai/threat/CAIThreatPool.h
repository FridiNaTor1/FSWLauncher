#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAIThreatPool {
public:
    ~CAIThreatPool();
    void Setup(CAITeamHandle);
    void Update(float dt);
    void Resync();
    void LockAssignments(bool);
    void SetArcSearchArea(ZeroVector3);
    void AddThreatRef(CAIThreat &threat);
    void UpdateThreatRating(CAIThreat &threat);
    void RemoveThreatRef(CAIThreat &threat);
    ZeroList<CAIThreat> *GetThreatList();
    CAIThreat *MatchThreat(CAIThreat &threat);
    bool HaveKnownThreats();
    void AssignThreats(bool bAllowUnseen);
    void RegisterAttacker(CAIActor *pAttacker);
    void UnregisterAttacker(CAIActor *pAttacker);
    CAIThreat *GetAssignedThreat(CAIActor *pAttacker);
    void SetArc(bool bUseArc, float arcDot, ZeroVector3 *pRefVec, ZeroVector3 *pSearchArea, bool bAllowUnseen);
    bool ThreatInArc(CAIThreat *pThreat, CAIActor *pAttacker);
    void Dirty();

    ZeroList<CAIThreat> _Threats;
    ZeroTree<CAIThreat *,int> _ThreatMap;
    CAITeamHandle _Parent;
    ZeroVector3 _ArcRefVec;
    ZeroVector3 _ArcSearchArea;
    float _ArcDot;
    unsigned int _bAssignmentsDirty : 1;
    unsigned int _bUseArc : 1;
    unsigned int _bLocked : 1;
};

}  // namespace fswth
