#pragma once
#include "fswth/fwd.h"

namespace fswth {

// Growing array; Step is the number of elements the capacity grows by.
template <typename T, typename S, int Step>
class ZeroDynArrayBase {
public:
    ZeroDynArrayBase(int capacity = 0) : _pArray(nullptr), _Count(0), _Capacity(0) {
        if (capacity)
            Grow(capacity, true);
    }
    explicit ZeroDynArrayBase(CLoadData *) {}
    ZeroDynArrayBase(const ZeroDynArrayBase &o) : ZeroDynArrayBase() { *this = o; }
    ZeroDynArrayBase &operator=(const ZeroDynArrayBase &o) {
        if (this != &o) {
            Reset();
            Grow(o._Count, true);
            for (int i = 0; i < o._Count; i++)
                Add(o._pArray[i]);
        }
        return *this;
    }
    ~ZeroDynArrayBase() { Reset(); }

    void Reset() {
        delete[] _pArray;
        _pArray = nullptr;
        _Count = _Capacity = 0;
    }
    S GetCount() const { return _Count; }
    S GetCapacity() const { return _Capacity; }
    T *GetData() { return _pArray; }
    const T *GetData() const { return _pArray; }
    T &Get(int i) { return _pArray[i]; }
    const T &Get(int i) const { return _pArray[i]; }
    T &operator[](int i) { return _pArray[i]; }
    const T &operator[](int i) const { return _pArray[i]; }
    S Find(const T &item) {
        for (S i = 0; i < _Count; i++)
            if (_pArray[i] == item)
                return i;
        return -1;
    }
    S Add(const T &item, bool raw = false) {
        T copy(item);
        S i = AddEmpty(raw);
        _pArray[i] = copy;
        return i;
    }
    S AddEmpty(bool raw = false) {
        if (_Count == _Capacity)
            Grow(_Capacity + Step, raw);
        return _Count++;
    }
    void SetCount(int count, bool raw = false) {
        if (_Count < count)
            Grow(count, raw);
        while (_Count > count)
            _pArray[--_Count] = T();
        _Count = static_cast<S>(count);
    }
    void SetCapacity(int capacity, bool raw = false) {
        if (capacity > _Capacity)
            Grow(capacity, raw);
        else
            Shrink(capacity);
    }
    void Grow(int capacity, bool = false) {
        if (capacity > _Capacity)
            Move(capacity);
    }
    void Shrink(int capacity) {
        if (capacity < _Capacity && capacity >= _Count)
            Move(capacity);
    }

    T *_pArray;
    S _Count;
    S _Capacity;

private:
    void Move(int capacity) {
        T *p = capacity ? new T[capacity]() : nullptr;
        for (int i = 0; i < _Count; i++)
            p[i] = _pArray[i];
        delete[] _pArray;
        _pArray = p;
        _Capacity = static_cast<S>(capacity);
    }
};

template <typename T, int Step>
class ZeroDynArray : public ZeroDynArrayBase<T, short, Step> {
public:
    using ZeroDynArrayBase<T, short, Step>::ZeroDynArrayBase;
    ZeroDynArray() {}
};

template <typename T, int Step>
class ZeroDynArrayBig : public ZeroDynArrayBase<T, int, Step> {
public:
    using ZeroDynArrayBase<T, int, Step>::ZeroDynArrayBase;
    ZeroDynArrayBig() {}
};

}  // namespace fswth
