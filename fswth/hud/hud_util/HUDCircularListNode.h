#pragma once

namespace fswth {

// Ring of objects; a node that is alone points to itself.
template <typename T>
class HUDCircularListNode {
public:
    HUDCircularListNode() : _pObject(nullptr), _pPrev(this), _pNext(this) {}
    HUDCircularListNode(const HUDCircularListNode &) = delete;
    HUDCircularListNode &operator=(const HUDCircularListNode &) = delete;
    ~HUDCircularListNode() { Unlink(); }
    void SetObject(T *pObject) { _pObject = pObject; }
    T *GetObject() const { return _pObject; }
    bool HasObject() const { return _pObject != nullptr; }
    HUDCircularListNode *GetPrev() const { return _pPrev; }
    HUDCircularListNode *GetNext() const { return _pNext; }
    void LinkAfter(HUDCircularListNode *p) {
        Unlink();
        _pPrev = p;
        _pNext = p->_pNext;
        p->_pNext->_pPrev = this;
        p->_pNext = this;
    }
    void LinkBefore(HUDCircularListNode *p) { LinkAfter(p->_pPrev); }
    void Unlink() {
        _pPrev->_pNext = _pNext;
        _pNext->_pPrev = _pPrev;
        _pPrev = _pNext = this;
    }
    void UnlinkAll() {
        while (_pNext != this)
            _pNext->Unlink();
    }
    bool IsLinked() const { return _pNext != this; }
    bool IsUnlinked() const { return _pNext == this; }

    T *_pObject;
    HUDCircularListNode *_pPrev;
    HUDCircularListNode *_pNext;
};

}  // namespace fswth
