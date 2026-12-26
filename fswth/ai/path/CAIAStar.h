#pragma once
#include "fswth/ai/path/CAIPathGraph.h"

namespace fswth {

template <typename T>
class CAIAStar {
public:
    enum TSearchResult { SEARCH_FAILURE, SEARCH_SUCCESS, SEARCH_TRIVIAL };
    typedef float (*TNodeCostFunc)(T, T, T, void *);
    typedef bool (*TNodeValidFunc)(T, T, T, void *);

    CAIAStar() : _pGraph(nullptr), _pUserData(nullptr), _NodeCostFunc(nullptr), _NodeValidFunc(nullptr) {}
    TSearchResult Search(CAIPathGraph<T> *pGraph, T Start, T End, ZeroList<T> *pOutPath, TNodeCostFunc pNodeCostFunc,
            TNodeValidFunc pNodeValidFunc);
    void ResetNode(T graphNode);
    void SetUserData(void *pData) { _pUserData = pData; }
    float GuessNodeCost(T node, T goal, T link) { return _NodeCostFunc(goal, node, link, _pUserData); }
    void BuildPath(ZeroList<T> *pOutPath, T root);

    CAIPathGraph<T> *_pGraph;
    ZeroList<T> _OpenList;
    ZeroList<T> _ClosedList;
    void *_pUserData;
    TNodeCostFunc _NodeCostFunc;
    TNodeValidFunc _NodeValidFunc;
};

}  // namespace fswth
