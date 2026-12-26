#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/path/CAIPathGraph.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

namespace AICell {

enum TFlags : int {
    NONE, GRAPHDIRTY, INDOOR, DOORSILL = 4, STAIRS = 8, DEBUGDREW = 16, VISITED = 32, BLOCKED = 64, CURSOROK = 128,
    CUBBYSPAWN = 256, WEAK = 512,
};

}  // namespace AICell

class CAICell {
public:
    CAICell(const CAICell &) = default;
    CAICell(AICell::TFlags flags = {}, unsigned short group = {}, float plane = {});
    virtual ~CAICell();
    void Init(AICell::TFlags flags, unsigned short group, float plane);
    virtual void Link(CAICell *pOtherCell, CAICellEdge *pWithEdge);
    virtual void AddNode(unsigned short n);
    virtual void AddEdge(CAICellEdge *pEdge);
    virtual void AddDynamicCell(CAIDynamicCell *pDynamic);
    virtual void AddDynamicPathNode(unsigned short dynamic);
    virtual void AddDynamicCellEdge(CAIDynamicCellEdge *pDynamic);
    virtual void RemoveDynamicCell(CAIDynamicCell *pDynamic);
    virtual ZeroList<unsigned short> *GetNodeList();
    virtual ZeroList<unsigned short> *GetFullNodeList();
    virtual void SetOneNode(CAIGraphNode<unsigned short> *pN);
    virtual CAIGraphNode<unsigned short> *GetOneNode();
    virtual ZeroVector3 GetPos();
    virtual void GetBounds(ZeroVector3 &outTL, ZeroVector3 &outBR);
    virtual unsigned short GetGroup();
    virtual bool IsGraphDirty();
    virtual void Dirty();
    virtual void Clean();
    virtual bool IsIndoor();
    virtual bool IsActive();
    virtual bool IsDoorSill();
    virtual bool IsStairs();
    virtual bool IsPortal();
    virtual bool IsBlocked();
    virtual void Block();
    virtual void UnBlock();
    virtual bool IsWeak();
    virtual void MakeWeak();
    virtual void MakeUnWeak();
    const char *GetNameDebug();
    virtual void SetName(CRC);
    virtual CRC GetName();
    virtual void Visit();
    virtual bool IsVisited();
    void SetCursorOK();
    void ClearCursorOK();
    bool IsCursorOK() const;
    void SetPlane(float);
    virtual float GetPlane();
    virtual bool ConnectedTo(CAICell *pOtherCell);
    virtual CAICellEdge *GetEdge(unsigned char i);
    virtual int GetEdgeCount();
    virtual unsigned int GetDirtyCounter();
    virtual bool IsDynamic();
    virtual ZeroList<CAIDynamicCell *> &GetDynamicCellList();
    virtual ZeroList<CAICellEdge *> &GetFullEdgeList();
    unsigned int GetFootprintCounter();
    bool IsCubbySpawn();
    void SetCubbySpawn(bool);
    virtual void SetDirtyCounter(unsigned int d);
    void SetFootprintCounter(unsigned int);
    virtual bool ContainsPoint(const ZeroVector3 *pVec, bool bIncludeDynamic, CAICell *pSkip, bool bAllowInactive,
            float fHeightThresh);
    virtual bool IntersectLine(ZeroVector3 *lS, ZeroVector3 *lE);
    virtual CAICellEdge *FindNearestEdge(const ZeroVector3 &point, bool bAllowOpen, CAICell *pIgnoreStaticParent,
            CAICellEdge *pIgnoreEdge, bool bAllowClosed);
    virtual CAICellEdge *GetEdgeSharingVertex(CAICellEdge *pEdge, ZeroVector3 &vertex);
    CAICell &operator=(const CAICell &) = default;

    ZeroList<unsigned short> *_pNodeList;
    ZeroList<unsigned short> *_pFullNodeList;
    CAIGraphNode<unsigned short> *_pOneNode;
    int _Flags;
    unsigned short _Group;
    CRC _Name;
    ZeroList<CAIDynamicCell *> _DynamicCellList;
    ZeroDynArray<CAICellEdge *,1> _EdgeArray;
    ZeroList<CAICellEdge *> _FullEdgeList;
    float _Plane;
    unsigned int _DirtyCounter;
    unsigned int _FootprintCounter;
    static inline bool _bMarked = true;  // some cell got dirty since the map last looked for one
};

}  // namespace fswth
