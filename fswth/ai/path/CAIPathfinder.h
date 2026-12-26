#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/path/CAIAStar.h"
#include "fswth/ai/path/CAILocalNodeGraph.h"
#include "fswth/ai/path/CAIPathGraph.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TGraphType : int {
    GRAPH_PEOPLE, GRAPH_VEHICLES,
};

class CAIPathfindingRules {
public:
    CAIPathfindingRules(const CAIPathfindingRules &) = default;
    CAIPathfindingRules();
    CAIPathfindingRules &operator=(const CAIPathfindingRules &) = default;

    CCore *_pCore;
    ZeroVector3 _ThreatPosition;
    float _MinPathWidth;
    CRC _PortalLock;
    unsigned int _bThresholdCrossingAllowed : 1;
};

class CAIFinalPathNode {
public:
    enum : int {
        PATHNODE_NONE, PATHNODE_SACRED, PATHNODE_SKIP,
    };
    typedef unsigned short TFlags;

    CAIFinalPathNode(unsigned short node);
    CAIFinalPathNode(ZeroVector3 &, unsigned short);
    CAIFinalPathNode();
    bool IsSacred();
    void Sacred();
    bool CanSkip();
    void Skip();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);

    ZeroVector3 _Point;
    unsigned short _Flags;
};

class CAIPath {
public:
    CAIPath();
    CAIPath(const CAIPath &rvalue) { *this = rvalue; }
    ~CAIPath();
    CAIPath &operator=(const CAIPath &rvalue);
    void GetPointPath(ZeroList<ZeroVector3> &outPath);
    void BuildFromVectorList(CAISoldier *pSoldier, ZeroList<ZeroVector3> *pVList);
    void Append(CAIPath *pOther);
    bool TraversesStairs(ZeroList<CAICellEdge *> &outEdges);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);

    CAILocalNode _Start;
    CAILocalNode _End;
    ZeroList<CAIFinalPathNode> _Path;
    ZeroList<CAIFinalPathNode> _LoosePath;
    ZeroList<CAIFinalPathNode> _PreAvoidPath;
};

class CAIObstacle {
public:
    enum TType : int {
        CIRCLE, DEATHZONE,
    };

    CAIObstacle(CAIObstacle::TType obType, ZeroVector3 &p, float r, const ZeroVector3 &dir, CCore *pSource);
    CAIObstacle();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();
    bool operator>(const CAIObstacle &rvalue) const;

    CAIObstacle::TType _Type;
    ZeroVector3 _Pos;
    ZeroVector3 _Dir;
    float _Radius;
    float _t;
    float _t2;
    CCore *_pSourceCore;
    CAIObstacle *_pSibling;
    union {
        struct {
            unsigned int _bUsedUp : 1;
        };
        unsigned int _Flags;
    };
};

class CAIPathfinder {
public:
    CAIPathfinder(const CAIPathfinder &) = default;
    CAIPathfinder();
    ~CAIPathfinder();
    void Update(float dt);
    void Setup();
    void Cleanup();
    static CAIPathfinder &Get();
    CAIAStar<unsigned short>::TSearchResult Pathfind(ZeroVector3 *pSource, ZeroVector3 *pDest, CAIPath *pOutPath,
            CCore *pCore, bool bAllowShorting, bool bAllowThresholdCross, float (*pNodeCostFunc)(unsigned short,
            unsigned short, unsigned short, void *), bool (*pNodeValidFunc)(unsigned short, unsigned short,
            unsigned short, void *), ZeroVector3 *pThreatPos, float MinPathWidth, TGraphType Graph,
            bool bAllowTightening, CRC *pPortalLock);
    void AdjustPathForObstacles(CAIPath &ioPath, ZeroList<CAIObstacle> &Obstacles);
    void Tighten(CAIPath *piPath, CAIPath *poPath, bool bAllowTightening, float *pDotTighten);
    unsigned short ChooseNodeByCell(ZeroVector3 *pSource, CAICell *pCell, ZeroVector3 *pDest);
    unsigned short ChooseNodeBySegment(ZeroVector3 *pPoint, ZeroVector3 *pDest,
            CAIPathGraph<unsigned short> *pPathGraph, ZeroVector3 &outSegmentPoint,
            CAIGraphSegment<unsigned short> **ppOutSegment);
    bool CanShort(CAICell *pSourceCell, CAICell *pDestCell, ZeroVector3 *pBase, ZeroVector3 *pCheck,
            ZeroVector3 &prevPoint, float *pDotTighten);
    bool PointInObstacle(ZeroVector3 &point, CAIObstacle &ob);
    bool AdjustSegmentForObstacle_Circle(ZeroList<CAIFinalPathNode> &ioPoints,
            ZeroList<CAIFinalPathNode>::Iterator &ioA, ZeroList<CAIFinalPathNode>::Iterator &inB,
            ZeroList<CAIFinalPathNode>::Iterator &prevW, CAIObstacle &ob, bool bFinalNode);
    bool AdjustSegmentForObstacle_DeathZone(ZeroList<CAIFinalPathNode> &ioPoints,
            ZeroList<CAIFinalPathNode>::Iterator &ioA, ZeroList<CAIFinalPathNode>::Iterator &inB,
            ZeroList<CAIFinalPathNode>::Iterator &prevW, CAIObstacle &ob, bool bFinalNode);
    bool AdjustSegmentForObstacle(ZeroList<CAIFinalPathNode> &ioPoints, ZeroList<CAIFinalPathNode>::Iterator &ioA,
            ZeroList<CAIFinalPathNode>::Iterator &inB, ZeroList<CAIFinalPathNode>::Iterator &prevW, CAIObstacle &ob,
            bool bFinalNode, bool bAllowDeathZones);
    void AdjustSegmentForObstacles(ZeroList<CAIFinalPathNode> &ioPoints, ZeroList<CAIFinalPathNode>::Iterator &ioA,
            ZeroList<CAIFinalPathNode>::Iterator &inB, ZeroList<CAIFinalPathNode>::Iterator &prevW,
            ZeroList<CAIObstacle> &Obstacles, bool bFinalNode, bool bAllowDeathZones);
    CAIPathfinder &operator=(const CAIPathfinder &) = default;

    CAIPathfindingRules _Rules;
};

float CoverCostToNode(CAIGraphNode<unsigned short> *pA, CAIGraphNode<unsigned short> *pB, void *pUserData);
bool NodeToNodeValid(unsigned short pA, unsigned short pB, unsigned short pL, void *pUserData);
bool Completed(unsigned short pCheck, unsigned short pDest, void *pUserData);

}  // namespace fswth
