#pragma once

namespace fswth {

// View of an array somebody else owns
template <typename T>
class InputArray {
public:
    InputArray() : _pData(nullptr), _MaxSize(0), _Size(0) {}
    bool Init(T *pData, unsigned int maxSize, unsigned int size) {
        if (!pData || !maxSize || size > maxSize)
            return false;
        _pData = pData;
        _MaxSize = maxSize;
        _Size = size;
        return true;
    }
    void ShareDataWith(InputArray &other) { other = *this; }
    void Cleanup() { *this = InputArray(); }
    bool IsValid() const { return _pData != nullptr; }
    void SetSize(unsigned int size) { _Size = size; }
    unsigned int GetSize() const { return _Size; }
    unsigned int GetMaxSize() const { return _MaxSize; }
    const T &operator[](unsigned int i) const { return _pData[i]; }
    T &operator[](unsigned int i) { return _pData[i]; }
    const T *GetData() const { return _pData; }
    T *GetDataMutable() { return _pData; }
    void ForceDataPointer(T *pData) { _pData = pData; }

    T *_pData;
    unsigned int _MaxSize;
    unsigned int _Size;
};

}  // namespace fswth
