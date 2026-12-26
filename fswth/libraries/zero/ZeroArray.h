#pragma once
#include "fswth/fwd.h"

namespace fswth {

template <typename T>
class ZeroArray {
public:
    ZeroArray(int count = 0) : _Data(nullptr), _Count(0) { SetCount(count); }
    ZeroArray(const ZeroArray &o) : ZeroArray() { *this = o; }
    ZeroArray &operator=(const ZeroArray &o) {
        if (this != &o) {
            SetCount(o._Count);
            for (int i = 0; i < _Count; i++)
                _Data[i] = o._Data[i];
        }
        return *this;
    }
    ~ZeroArray() { SetCount(0); }
    void SetCount(int count) {
        delete[] _Data;
        _Data = count > 0 ? new T[count]() : nullptr;
        _Count = count;
    }
    void Reset() { SetCount(0); }
    int GetCount() const { return _Count; }
    T *GetData() { return _Data; }
    const T *GetData() const { return _Data; }
    const T &operator[](int i) const { return _Data[i]; }
    T &operator[](int i) { return _Data[i]; }

    T *_Data;
    int _Count;
};

template <typename T>
class ZeroStack : public ZeroArray<T> {
public:
    explicit ZeroStack(int count) : ZeroArray<T>(count) {}
};

}  // namespace fswth
