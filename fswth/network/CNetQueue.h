#pragma once
#include "fswth/fwd.h"
#include "fswth/network/CNetCommandSet.h"

namespace fswth {

class CNetQueue {
public:
    enum POP : int {
        POP_NONE, POP_FIRST, POP_LAST,
    };
    struct CNetCommandSetNode {
        CNetQueue::CNetCommandSetNode *_pNext;
        CNetCommandSet _set;
        uint32_t _count;
    };

    CNetQueue(uint32_t maxSize = {});
    ~CNetQueue();
    void Clear();
    void Destroy();
    void Resize(uint32_t newMaxSize);
    bool IsEmpty() const;
    bool IsFull() const;
    uint32_t GetCount() const;
    bool UniqueInsert(const CNetCommandSet &set, CNetQueue::POP pop);
    void MergeInsert(const CNetCommandSet &set);
    CNetCommandSet *GetFirst();
    CNetCommandSet *GetNext();
    CNetCommandSet *GetCurrent();
    CNetCommandSet *GetSecond();
    CNetCommandSet *GetLast();
    CNetCommandSet *Get2ndToLast();
    CNetCommandSet *GetAtOnTime(const CNetTimeStamp &onNetTurn);
    void RemoveFirst();
    void RemoveCurrent();
    void RemoveLast();
    CNetQueue::CNetCommandSetNode *GetFreeNode();
    void Pop(CNetQueue::POP pop);

    uint32_t _maxSize;
    CNetQueue::CNetCommandSetNode *_pQueue;
    CNetQueue::CNetCommandSetNode *_pHead;
    CNetQueue::CNetCommandSetNode *_pCurrent;
};

}  // namespace fswth
