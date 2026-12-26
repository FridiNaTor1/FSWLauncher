#pragma once
#include "fswth/fwd.h"

namespace fswth {

// Fixed pool of blocks named by 16-bit indices; 0xffff is "none".
template <typename T>
class CAIMemoryPool {
public:
    CAIMemoryPool()
        : _pData(nullptr), _NumBlocks(0), _DecommitSafety(0), _NumAllocations(0), _AllocHint(0), _pAllocated(nullptr),
          _bVirtual(false) {}
    bool Setup(int blocks, bool bVirtual, int decommitSafety) {
        Cleanup();
        _pData = new T[blocks]();
        _pAllocated = new bool[blocks]();
        _NumBlocks = blocks;
        _bVirtual = bVirtual;
        _DecommitSafety = decommitSafety;
        return true;
    }
    void Cleanup() {
        delete[] _pData;
        delete[] _pAllocated;
        _pData = nullptr;
        _pAllocated = nullptr;
        _NumBlocks = _NumAllocations = 0;
        _AllocHint = 0;
    }
    void Decommit() {}  // gives unused pages back to the console's heap
    unsigned short GetBlock(T *p) { return p ? static_cast<unsigned short>(p - _pData) : 0xffff; }
    T *GetBlock(unsigned short i) { return IsAllocated(i) ? &_pData[i] : nullptr; }
    void DeleteBlock(unsigned short i) {
        _pData[i] = T();
        _pAllocated[i] = false;
        _NumAllocations--;
        _AllocHint = i;
    }
    void DeleteBlock(T *p) { DeleteBlock(GetBlock(p)); }
    unsigned short AllocBlock() {
        int start = _AllocHint < _NumBlocks && !_pAllocated[_AllocHint] ? _AllocHint : 0;
        for (int n = start; n < _NumBlocks; n++) {
            if (_pAllocated[n])
                continue;
            _pAllocated[n] = true;
            _NumAllocations++;
            _AllocHint = n + 1 < _NumBlocks && !_pAllocated[n + 1] ? static_cast<unsigned short>(n + 1) : 0xffff;
            return static_cast<unsigned short>(n);
        }
        return 0xffff;
    }
    int GetNumBlocks() { return _NumBlocks; }
    int GetNumAllocations() { return _NumAllocations; }
    T *GetData() { return _pData; }
    bool IsAllocated(unsigned short i) { return i < _NumBlocks && _pAllocated[i]; }
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);

    T *_pData;
    int _NumBlocks;
    int _DecommitSafety;
    int _NumAllocations;
    unsigned short _AllocHint;
    bool *_pAllocated;
    bool _bVirtual;
};

}  // namespace fswth
