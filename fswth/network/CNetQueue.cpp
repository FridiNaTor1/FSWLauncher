#include "fswth/network/CNetQueue.h"

namespace fswth {

CNetQueue::CNetQueue(uint32_t maxSize)
    : _maxSize(0),
      _pQueue(nullptr),
      _pHead(nullptr),
      _pCurrent(nullptr) {
    Resize(maxSize);
}

CNetQueue::~CNetQueue() {
    Destroy();
}

void CNetQueue::Clear() {
    _pHead = nullptr;
    _pCurrent = nullptr;
    for (uint32_t i = 0; _pQueue && i < _maxSize; i++)
        _pQueue[i]._count = 0;
}

void CNetQueue::Destroy() {
    delete[] _pQueue;
    _pQueue = nullptr;
    _maxSize = 0;
    _pHead = nullptr;
    _pCurrent = nullptr;
}

void CNetQueue::Resize(uint32_t newMaxSize) {
    Destroy();
    _maxSize = newMaxSize;
    if (newMaxSize)
        _pQueue = new CNetCommandSetNode[newMaxSize];
    Clear();
}

bool CNetQueue::IsEmpty() const {
    return !_pHead;
}

bool CNetQueue::IsFull() const {
    for (uint32_t i = 0; i < _maxSize; i++)
        if (!_pQueue[i]._count)
            return false;
    return true;
}

uint32_t CNetQueue::GetCount() const {
    uint32_t count = 0;
    for (CNetCommandSetNode *pNode = _pHead; pNode; pNode = pNode->_pNext)
        count++;
    return count;
}

// Sorted by the turn. A set of the same turn, sender and first command is replaced: only then the answer is true.
bool CNetQueue::UniqueInsert(const CNetCommandSet &set, CNetQueue::POP pop) {
    CNetCommandSetNode *pPrev = nullptr;
    CNetCommandSetNode *pNode = _pHead;
    while (pNode && pNode->_set.GetCmdTime() <= set.GetCmdTime()) {
        if (pNode->_set.GetCmdTime() == set.GetCmdTime() && pNode->_set.GetFrom() == set.GetFrom() &&
                pNode->_set.GetNextCommandType() == set.GetNextCommandType()) {
            pNode->_count = 1;
            pNode->_set = set;
            return true;
        }
        pPrev = pNode;
        pNode = pNode->_pNext;
    }
    Pop(pop);
    CNetCommandSetNode *pNew = GetFreeNode();
    if (!pNew)
        return false;
    pNew->_count = 1;
    pNew->_set = set;
    if (pPrev && pPrev->_count) {
        pNew->_pNext = pPrev->_pNext;
        pPrev->_pNext = pNew;
    } else {
        pNew->_pNext = _pHead;
        _pHead = pNew;
    }
    return false;
}

void CNetQueue::MergeInsert(const CNetCommandSet &set) {
    if (set.IsEmpty())
        return;
    CNetCommandSetNode *pPrev = nullptr;
    CNetCommandSetNode *pNode = _pHead;
    while (pNode && pNode->_set.GetCmdTime() <= set.GetCmdTime()) {
        if (pNode->_set.GetCmdTime() == set.GetCmdTime() && pNode->_set.GetFrom() == set.GetFrom()) {
            pNode->_count++;
            pNode->_set.Merge(set);
            return;
        }
        pPrev = pNode;
        pNode = pNode->_pNext;
    }
    CNetCommandSetNode *pNew = GetFreeNode();
    if (!pNew)
        return;
    pNew->_count = 1;
    pNew->_set = set;
    CNetCommandSetNode *&pLink = pPrev ? pPrev->_pNext : _pHead;
    pNew->_pNext = pLink;
    pLink = pNew;
}

CNetCommandSet *CNetQueue::GetFirst() {
    _pCurrent = _pHead;
    return GetCurrent();
}

CNetCommandSet *CNetQueue::GetNext() {
    if (_pCurrent)
        _pCurrent = _pCurrent->_pNext;
    return GetCurrent();
}

CNetCommandSet *CNetQueue::GetCurrent() {
    return _pCurrent ? &_pCurrent->_set : nullptr;
}

CNetCommandSet *CNetQueue::GetSecond() {
    _pCurrent = _pHead;
    if (!_pHead || !_pHead->_pNext)
        return nullptr;
    _pCurrent = _pHead->_pNext;
    return &_pCurrent->_set;
}

// _pCurrent stays one before the last one, as in the original.
CNetCommandSet *CNetQueue::GetLast() {
    CNetCommandSetNode *pNode = _pHead;
    _pCurrent = pNode;
    if (!pNode)
        return nullptr;
    while (pNode->_pNext) {
        _pCurrent = pNode;
        pNode = pNode->_pNext;
    }
    return &pNode->_set;
}

CNetCommandSet *CNetQueue::Get2ndToLast() {
    if (!_pHead || !_pHead->_pNext)
        return nullptr;
    CNetCommandSetNode *pNode = _pHead;
    while (pNode->_pNext->_pNext)
        pNode = pNode->_pNext;
    return &pNode->_set;
}

CNetCommandSet *CNetQueue::GetAtOnTime(const CNetTimeStamp &onNetTurn) {
    for (CNetCommandSetNode *pNode = _pHead; pNode; pNode = pNode->_pNext)
        if (pNode->_set.GetOnTime() == onNetTurn)
            return &pNode->_set;
    return nullptr;
}

void CNetQueue::RemoveCurrent() {
    if (!_pCurrent)
        return;
    if (_pCurrent == _pHead) {
        RemoveFirst();
        _pCurrent = _pHead;
        return;
    }
    _pCurrent->_count = 0;
    CNetCommandSetNode *pNode = _pHead;
    while (pNode && pNode->_pNext != _pCurrent)
        pNode = pNode->_pNext;
    _pCurrent = _pCurrent->_pNext;
    if (pNode)
        pNode->_pNext = _pCurrent;
}

void CNetQueue::RemoveFirst() {
    if (!_pHead)
        return;
    _pHead->_count = 0;
    _pHead = _pHead->_pNext;
}

void CNetQueue::RemoveLast() {
    if (!_pHead)
        return;
    CNetCommandSetNode **ppLink = &_pHead;
    while ((*ppLink)->_pNext)
        ppLink = &(*ppLink)->_pNext;
    (*ppLink)->_count = 0;
    *ppLink = nullptr;
}

CNetQueue::CNetCommandSetNode *CNetQueue::GetFreeNode() {
    for (uint32_t i = 0; i < _maxSize; i++)
        if (!_pQueue[i]._count)
            return &_pQueue[i];
    return nullptr;
}

void CNetQueue::Pop(CNetQueue::POP pop) {
    if (pop == POP_NONE || !IsFull())
        return;
    if (pop == POP_FIRST)
        RemoveFirst();
    else if (pop == POP_LAST)
        RemoveLast();
}

}  // namespace fswth
