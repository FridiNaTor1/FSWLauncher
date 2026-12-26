#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TWaypointStatus : int {
    TWAYPOINT_CLEAR, TWAYPOINT_BLOCKED, TWAYPOINT_GATE,
};

class CAISoldierPathActionSetup : public CAIActionSetup {
public:
    CAISoldierPathActionSetup(const CAISoldierPathActionSetup &) = default;
    CAISoldierPathActionSetup(CAISoldier &SoldierAI, const ZeroVector3 &Target, const ZeroVector3 &FinalDir,
            TMovePosture Posture, TIdlePosture FinalPosture, bool bForcePath, CAIActionHandle *pTeamAction,
            ZeroList<ZeroVector3> *pKnownPath, bool bAvoidTeammates, bool bCrossThresholds, bool bSaferRoute,
            bool bPathThroughPoints, bool bSkipStuckCheck, bool bAutoTighten, float *pTightenDot, float startDelay);
    CAISoldierPathActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierPathActionSetup &operator=(const CAISoldierPathActionSetup &) = default;

    CAISoldierPathAction *_pType{};
    ZeroVector3 _Target{};
    ZeroList<ZeroVector3> _PointList{};
    ZeroVector3 _FinalDir{};
    TMovePosture _Posture{};
    TIdlePosture _FinalPosture{};
    CAIActionHandle _TeamAction{};
    float _TightenDot{};
    float _StartDelay{};
    CAIManager::ActionData _ActionData{};
    union {
        struct {
            unsigned int _bHavePointList : 1;
            unsigned int _bForcePath : 1;
            unsigned int _bAvoidTeammates : 1;
            unsigned int _bCrossThresholds : 1;
            unsigned int _bSaferRoute : 1;
            unsigned int _bPathThroughPoints : 1;
            unsigned int _bSkipStuckCheck : 1;
            unsigned int _bAutoTighten : 1;
            unsigned int _bUseTightenAngle : 1;
            unsigned int _bHaveActionData : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierPathAction : public CAIAction {
public:
    enum TState : int {
        STATE_INIT, STATE_PATHFOLLOW,
    };

    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierPathActionSetup *pSetup);
    virtual bool Begin() override;
    virtual bool Process(float dt) override;
    virtual bool End(TActionEndReason kReason) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CAISoldierPathAction *GetSoldierPathPtr() override;
    void AddPotentialObstacle(CAIObstacle &Obstacle);
    CAIPath &GetPath();
    const ZeroVector3 &GetDestination();
    const ZeroVector3 &GetDirection();
    bool HavePath();
    int GetStairDepth();
    void AvoidOtherSoldiers();
    void ConnectSiblings();
    void FindPath();
    TWaypointStatus CanReachNextWaypoint();

    CAISoldierPathActionSetup _Data{};
    CAIPath _Path{};
    ZeroList<CAIObstacle> _PotentialObstacles{};
    CAISoldierPathAction::TState _State{};
    float _StuckTime{};
    int _StuckRetries{};
    ZeroList<CAICellEdge *> _StairEdges{};
    ZeroList<CAICellEdge *>::Iterator _CurStairEdge{};
    int _StairDepth{};
    CAICellEdge *_pMyLastStair{};
    union {
        struct {
            unsigned int _bAvoidPerformed : 1;
            unsigned int _bTouchedStairs : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

float CostToNode_Safer(unsigned short pA, unsigned short pB, unsigned short pL, void *pUnused);

}  // namespace fswth
