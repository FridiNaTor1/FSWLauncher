#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/path/CAIPathGraph.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAILocalNode {
public:
    CAILocalNode();
    CAILocalNode(CAILocalNode *);
    CAILocalNode(ZeroVector3 *, CAICellEdge *);
    ~CAILocalNode() = default;
    CAICellEdge *GetEdge();
    ZeroVector3 &GetPos();
    unsigned short GetTwin();
    bool Visible(const CAILocalNode *pOtherNode);
    void SetTwin(unsigned short);
    void SetPos(ZeroVector3 &);
    void SetEdge(CAICellEdge *);
    void ReadFromStream(CBitStream *pStream);
    void WriteToStream(CBitStream *pStream);

    ZeroVector3 _Point;
    CAICellEdge *_pEdge;
    unsigned short _Twin;
};

class CAILocalNodeGraph {
public:
    CAILocalNodeGraph(const CAILocalNodeGraph &) = default;
    CAILocalNodeGraph();
    ~CAILocalNodeGraph();
    void Build(CAICell *pCell);
    void BuildFromFile(char *pName);
    void BuildFromPathNode(CMultiPath *pPath);
    void BuildNeighbours();
    ZeroList<unsigned short> &GetNodeList();
    CAIPathGraph<unsigned short> &GetPathGraph();
    CAIGraphNode<unsigned short> *SetStartNode(CAILocalNode *pNode, CAICell *pCell);
    CAIGraphNode<unsigned short> *SetEndNode(CAILocalNode *pNode, CAICell *pCell);
    void ReadFromStream(CBitStream *pStream);
    void WriteToStream(CBitStream *pStream);
    static bool SanityCheckNode(CAICellEdge *pSourceEdge, CAICellEdge *pAdjEdge, ZeroVector3 &newVertex);
    static void FindNeighbours(unsigned short node, CAICell *pCell);
    static void UpdateNeighbourVisibility(CAICell *pCell);
    unsigned short StoreGraphNode(ZeroVector3 &pos, unsigned short index, ZeroList<unsigned short *> &nodeList);
    CAILocalNodeGraph &operator=(const CAILocalNodeGraph &) = default;

    CAIPathGraph<unsigned short> _PathGraph;
    ZeroList<unsigned short> _NodeList;
};

}  // namespace fswth
