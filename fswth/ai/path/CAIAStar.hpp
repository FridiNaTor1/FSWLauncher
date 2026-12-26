#pragma once
#include "fswth/ai/path/CAIAStar.h"
#include "fswth/ai/path/CAIPathGraph.hpp"

namespace fswth {

template <typename T>
float CostToNode(T pA, T pB, T, void *) {
    CAIResourceManager &rm = CAIResourceManager::Get();
    const CAILocalNode *a = rm.GetBlock(AIPOOL_LOCALNODE, rm.GetBlock(AIPOOL_GRAPHNODE, pA)->_NodeData);
    const CAILocalNode *b = rm.GetBlock(AIPOOL_LOCALNODE, rm.GetBlock(AIPOOL_GRAPHNODE, pB)->_NodeData);
    return a->_Point.Distance(b->_Point);
}

// Equal ratings stay in the order they came
template <typename T>
bool OpenListSort(const T &a, const T &b) {
    CAIResourceManager &rm = CAIResourceManager::Get();
    return rm.GetBlock(AIPOOL_GRAPHNODE, a)->_Rating > rm.GetBlock(AIPOOL_GRAPHNODE, b)->_Rating;
}

template <typename T>
typename CAIAStar<T>::TSearchResult CAIAStar<T>::Search(CAIPathGraph<T> *pGraph, T Start, T End,
        ZeroList<T> *pOutPath, TNodeCostFunc pNodeCostFunc, TNodeValidFunc pNodeValidFunc) {
    CAIResourceManager &rm = CAIResourceManager::Get();
    _NodeCostFunc = pNodeCostFunc ? pNodeCostFunc : &CostToNode<T>;
    _NodeValidFunc = pNodeValidFunc;
    _pGraph = pGraph;
    for (auto it = pGraph->_NodeList.GetHead(); it; ++it)
        ResetNode(*it);
    bool bFound = false;
    CAIGraphNode<T> *pGoal = rm.GetBlock(AIPOOL_GRAPHNODE, End);
    _OpenList.Prepend(Start);
    rm.GetBlock(AIPOOL_GRAPHNODE, Start)->_PathList = 1;
    while (_OpenList.GetCount() != 0) {
        const T source = *_OpenList.GetHead();
        _OpenList.RemoveFirst();
        CAIGraphNode<T> *pSource = rm.GetBlock(AIPOOL_GRAPHNODE, source);
        pSource->_PathList = 0;
        if (pSource == pGoal) {
            BuildPath(pOutPath, source);
            bFound = true;
            break;
        }
        for (auto it = pSource->_Neighbours.GetHead(); it; ++it) {
            const T link = *it;
            const T next = rm.GetBlock(AIPOOL_GRAPHLINK, link)->_pNode;
            CAIGraphNode<T> *pNext = rm.GetBlock(AIPOOL_GRAPHNODE, next);
            if (_NodeValidFunc && !_NodeValidFunc(source, next, link, _pUserData))
                continue;
            const float costToHere = _NodeCostFunc(source, next, link, _pUserData) + pSource->_CostToHere;
            if (pNext->_PathList != 0 && costToHere >= pNext->_CostToHere)
                continue;
            pNext->_pParent = source;
            pNext->_CostToHere = costToHere;
            pNext->_GuessToGoal = GuessNodeCost(next, End, link);
            pNext->_Rating = pNext->_GuessToGoal + pNext->_CostToHere;
            if (pNext->_PathList == 2)
                _ClosedList.Remove(next);
            else if (pNext->_PathList == 1)
                _OpenList.Remove(next);
            _OpenList.InsertSortedFunc(next, &OpenListSort<T>);
            pNext->_PathList = 1;
        }
        _ClosedList.Prepend(source);
        pSource->_PathList = 2;
    }
    _OpenList.RemoveAll();
    _ClosedList.RemoveAll();
    return bFound ? SEARCH_SUCCESS : SEARCH_FAILURE;
}

template <typename T>
void CAIAStar<T>::ResetNode(T graphNode) {
    CAIGraphNode<T> *pNode = CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHNODE, graphNode);
    pNode->_CostToHere = 0.0f;
    pNode->_GuessToGoal = 0.0f;
    pNode->_pParent = 0xffff;
    pNode->_PathList = 0;
    pNode->_Rating = 0.0f;
}

template <typename T>
void CAIAStar<T>::BuildPath(ZeroList<T> *pOutPath, T root) {
    pOutPath->RemoveAll();
    while (root != 0xffff) {
        pOutPath->Prepend(root);
        root = CAIResourceManager::Get().GetBlock(AIPOOL_GRAPHNODE, root)->_pParent;
    }
}

}  // namespace fswth
