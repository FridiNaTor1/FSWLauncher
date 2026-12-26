#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct CStrategicPathfindingData {
    CStrategicEncounter *_pEncounter;
    unsigned char _iSide;
};

class CStrategicData {
public:
    CStrategicData(const CStrategicData &) = default;
    CStrategicData();
    virtual ~CStrategicData();
    void ClearData();
    void InitializeLocalNodeGraphs();
    void DebugRender(ZeroCamera *pCamera);
    CStrategicEncounter *GetNewEncounter();
    CStrategicEncounter *FindEncounter(CRC);
    ZeroList<CStrategicEncounter *> &GetEncounterList();
    CStrategicNode *FindNode(unsigned short iID);
    void UpdateWeights(float fElapsedTime);
    void ClearWeights();
    void AddWeight(signed char iSide, CRC, const ZeroVector3 &);
    CStrategicData &operator=(const CStrategicData &) = default;

    float _fUpdateCounter;
    ZeroList<CStrategicEncounter *> _encounterList;
};

class CStrategicEncounter {
public:
    CStrategicEncounter(const CStrategicEncounter &) = default;
    CStrategicEncounter();
    ~CStrategicEncounter();
    void InitializeLocalNodeGraph();
    void InitializeNodeIDs();
    void DebugRender(ZeroCamera *pCamera);
    CStrategicNode *AddNewNode(int iID);
    CStrategicNode *GetNodeAtIndex(int iIndex);
    CStrategicNode *GetNodeWithID(unsigned short iID);
    CStrategicNode *GetNode(CCore *pCore);
    CRC GetName();
    void SetName(CRC);
    void GetAttackNodes(ZeroList<CStrategicNode *> &nodeList, unsigned char iSide);
    bool FindPath(unsigned short startID, unsigned short endID, unsigned char iSide,
            ZeroList<ZeroVector3> &vlistPathOut);
    void ClearWeights();
    void AddWeight(signed char iSide, CRC, const ZeroVector3 &);
    float GetWeight(signed char iSide, int iNode);
    CStrategicEncounter &operator=(const CStrategicEncounter &) = default;

    CRC _cPathName;
    ZeroList<CStrategicNode *> _nodeList;
    CAILocalNodeGraph *_pLocalNodeGraph;
};

class CStrategicNode {
public:
    CStrategicNode(const CStrategicNode &) = default;
    CStrategicNode();
    void ClearWeight();
    void AddWeight(unsigned char iSide);
    float GetWeight(unsigned char iSide);
    float GetHostility(unsigned char iSide);
    ZeroVector3 GetPosition();
    void DebugRender(ZeroCamera *pCamera);
    bool IsAttackNode(unsigned char iSide);
    bool IsHostileNode(unsigned char iSide);
    bool IsFriendlyNode(unsigned char iSide);
    CStrategicNode *GetHostileNeighbor(unsigned char iSide);
    CStrategicNode &operator=(const CStrategicNode &) = default;

    unsigned char _Weights[32];
    ZeroList<CRC> _cellList;
    ZeroVector3 _vPosition;
    unsigned short _iID;
    static const int MAX_TEAMS;
};

int GetIndexFromPosition(const ZeroVector3, CPath *);
bool StrategicNodeToNodeValid(unsigned short pA, unsigned short pB, unsigned short pL, void *pUserData);
float StrategicCostToNode(unsigned short pA, unsigned short pB, unsigned short pL, void *pUserData);

}  // namespace fswth
