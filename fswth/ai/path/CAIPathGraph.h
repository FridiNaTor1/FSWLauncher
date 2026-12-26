#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

// Path graph; nodes and links are indices into CAIResourceManager's pools.
template <typename T>
class CAIGraphSegment {
public:
    CAIGraphSegment() : _pA(), _pB() {}
    CAIGraphSegment(T a, T b) : _pA(a), _pB(b) {}

    T _pA;
    T _pB;
};

template <typename T>
class CAIGraphNodeLink {
public:
    CAIGraphNodeLink(T node = T(), T twin = static_cast<T>(-1)) : _pNode(node), _pTwin(twin), _bBlocked(0) {}
    void WriteToStream(CBitStream *pStream);
    void ReadFromStream(CBitStream *pStream);

    T _pNode;
    T _pTwin;
    unsigned char _bBlocked : 1;
};

// The original's destructor calls BreakNeighbourLinks; here CAIResourceManager::DeleteAll does, so that the pool's
// memory can go in any order.
template <typename T>
class CAIGraphNode {
public:
    CAIGraphNode(T data = T())
        : _NodeData(data), _CostToHere(0), _GuessToGoal(0), _Rating(0), _PathList(0), _pParent(0) {}
    void AddNeighbour(T link);
    void RemoveNeighbour(T n);
    void BlockNeighbour(T link, bool bBlock);
    void BreakNeighbourLinks();
    bool HaveUnblockedNeighbour();
    ZeroList<T> &GetNeighbours() { return _Neighbours; }
    T GetData() { return _NodeData; }
    void SetData(T data) { _NodeData = data; }
    void WriteToStream(CBitStream *pStream);
    void ReadFromStream(CBitStream *pStream);
    bool operator>(const CAIGraphNode &o) const { return _Rating > o._Rating; }

    T _NodeData;
    ZeroList<T> _Neighbours;
    float _CostToHere;
    float _GuessToGoal;
    float _Rating;
    T _PathList;  // 1: open, 2: closed
    T _pParent;
};

template <typename T>
class CAIPathGraph {
public:
    CAIPathGraph() = default;
    ~CAIPathGraph();
    void BuildSegmentList();
    void AddNode(T node);
    void RemoveNode(T node);
    CAIGraphNode<T> *FindNode(T data);
    ZeroList<T> &GetNodeList() { return _NodeList; }
    ZeroList<CAIGraphSegment<T>> &GetSegmentList() { return _SegmentList; }

    ZeroList<T> _NodeList;
    ZeroList<CAIGraphSegment<T>> _SegmentList;
};

}  // namespace fswth
