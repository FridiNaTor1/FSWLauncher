#pragma once
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/path/CAIPathGraph.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

template <typename T>
void CAIGraphNodeLink<T>::WriteToStream(CBitStream *pStream) {
    pStream->WriteBits(_pNode, 16);
    pStream->WriteBits(_pTwin, 16);
    pStream->WriteBits(_bBlocked, 1);
}

template <typename T>
void CAIGraphNodeLink<T>::ReadFromStream(CBitStream *pStream) {
    _pNode = static_cast<T>(pStream->ReadBits(16));
    _pTwin = static_cast<T>(pStream->ReadBits(16));
    _bBlocked = pStream->ReadBits(1) & 1;
}

template <typename T>
void CAIGraphNode<T>::AddNeighbour(T link) {
    _Neighbours.Prepend(link);
}

template <typename T>
void CAIGraphNode<T>::RemoveNeighbour(T n) {
    CAIResourceManager &rm = CAIResourceManager::Get();
    for (auto it = _Neighbours.GetHead(); it; ++it) {
        const T link = *it;
        if (rm.GetBlock(AIPOOL_GRAPHLINK, link)->_pNode == n) {
            _Neighbours.Remove(it);
            rm._GraphLinkPool.DeleteBlock(link);
            return;
        }
    }
}

template <typename T>
void CAIGraphNode<T>::BlockNeighbour(T link, bool bBlock) {
    CAIResourceManager &rm = CAIResourceManager::Get();
    CAIGraphNodeLink<T> *pLink = rm.GetBlock(AIPOOL_GRAPHLINK, link);
    pLink->_bBlocked = bBlock;
    if (CAIGraphNodeLink<T> *pTwin = rm.GetBlock(AIPOOL_GRAPHLINK, pLink->_pTwin))
        pTwin->_bBlocked = bBlock;
}

template <typename T>
void CAIGraphNode<T>::BreakNeighbourLinks() {
    CAIResourceManager &rm = CAIResourceManager::Get();
    const T self = static_cast<T>(this - rm._GraphNodePool.GetData());
    for (auto it = _Neighbours.GetHead(); it; ++it)
        if (CAIGraphNode<T> *pOther = rm.GetBlock(AIPOOL_GRAPHNODE, rm.GetBlock(AIPOOL_GRAPHLINK, *it)->_pNode))
            pOther->RemoveNeighbour(self);
    rm.DeleteAll(AIPOOL_GRAPHLINK, _Neighbours);
}

template <typename T>
bool CAIGraphNode<T>::HaveUnblockedNeighbour() {
    for (auto it = _Neighbours.GetHead(); it; ++it)
        if (!CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHLINK, *it)->_bBlocked)
            return true;
    return false;
}

template <typename T>
void CAIGraphNode<T>::WriteToStream(CBitStream *pStream) {
    pStream->WriteBits(_Neighbours.GetCount(), 16);
    for (auto it = _Neighbours.GetHead(); it; ++it)
        pStream->WriteBits(*it, 16);
    pStream->WriteBits(FloatBits(_CostToHere), 32);
    pStream->WriteBits(FloatBits(_GuessToGoal), 32);
    pStream->WriteBits(FloatBits(_Rating), 32);
    pStream->WriteBits(_PathList, 16);
    pStream->WriteBits(_pParent, 16);
}

template <typename T>
void CAIGraphNode<T>::ReadFromStream(CBitStream *pStream) {
    for (unsigned int n = pStream->ReadBits(16) & 0xffff; n; n--)
        _Neighbours.Append(static_cast<T>(pStream->ReadBits(16)));
    _CostToHere = std::bit_cast<float>(static_cast<uint32_t>(pStream->ReadBits(32)));
    _GuessToGoal = std::bit_cast<float>(static_cast<uint32_t>(pStream->ReadBits(32)));
    _Rating = std::bit_cast<float>(static_cast<uint32_t>(pStream->ReadBits(32)));
    _PathList = static_cast<T>(pStream->ReadBits(16));
    _pParent = static_cast<T>(pStream->ReadBits(16));
}

template <typename T>
CAIPathGraph<T>::~CAIPathGraph() {
    CAIResourceManager::Get().DeleteAll(AIPOOL_GRAPHNODE, _NodeList);
}

// Every link once: a link's twin is left out
template <typename T>
void CAIPathGraph<T>::BuildSegmentList() {
    CAIResourceManager &rm = CAIResourceManager::Get();
    ZeroList<T> twins;
    for (auto node = _NodeList.GetHead(); node; ++node) {
        for (auto it = rm.GetBlock(AIPOOL_GRAPHNODE, *node)->_Neighbours.GetHead(); it; ++it) {
            if (twins.Find(*it))
                continue;
            const CAIGraphNodeLink<T> *pLink = rm.GetBlock(AIPOOL_GRAPHLINK, *it);
            _SegmentList.Prepend(CAIGraphSegment<T>(*node, pLink->_pNode));
            twins.Prepend(pLink->_pTwin);
        }
    }
}

template <typename T>
void CAIPathGraph<T>::AddNode(T node) {
    _NodeList.Prepend(node);
}

template <typename T>
void CAIPathGraph<T>::RemoveNode(T node) {
    _NodeList.Remove(node);
}

template <typename T>
CAIGraphNode<T> *CAIPathGraph<T>::FindNode(T data) {
    for (auto it = _NodeList.GetHead(); it; ++it) {
        CAIGraphNode<T> *pNode = CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHNODE, *it);
        if (pNode->_NodeData == data)
            return pNode;
    }
    return nullptr;
}

}  // namespace fswth
