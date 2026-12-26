#include "fswth/debug/CInitSyncManager.h"

namespace fswth {

CInitSyncManager::CInitSyncManager()
    : _pBuffer(nullptr), _bufferSize(0), _writeIndex(0), _readIndex(0), _eMode(MODE_RECORD),
      _numSyncFunctionsOnStart(0), _bCallingSyncFunctions(false), _bActive(false) {
}

CInitSyncManager::~CInitSyncManager() {
}

CInitSyncManager &CInitSyncManager::Get() {
    static CInitSyncManager singleton;
    return singleton;
}

void CInitSyncManager::Reset() {
    _writeIndex = 0;
    _readIndex = 0;
    _eMode = MODE_RECORD;
    _bCallingSyncFunctions = false;
    _bActive = false;
    _syncFunctions.RemoveAll();
}

void CInitSyncManager::Start() {
    _bActive = true;
    if (_eMode == MODE_RECORD) {
        _numSyncFunctionsOnStart = _syncFunctions.GetCount();
        return;
    }
    while (_syncFunctions.GetCount() > _numSyncFunctionsOnStart)
        _syncFunctions.RemoveLast();
}

void CInitSyncManager::Stop() {
    _bActive = false;
    _eMode = MODE_CHECK;
}

// Nothing gives it a buffer or data in the original.
void CInitSyncManager::SyncData(char *pData, int dataSize) {
    if (!_bActive)
        return;
    if (_eMode == MODE_RECORD) {
        if (_writeIndex + dataSize <= _bufferSize) {
            std::memcpy(_pBuffer + _writeIndex, pData, static_cast<size_t>(dataSize));
            _writeIndex += dataSize;
        }
        return;
    }
    if (_readIndex + dataSize > _writeIndex) {
        OutOfSyncMessage("Trying to read too much from the sync buffer");
        _readIndex = _writeIndex;
        return;
    }
    if (std::memcmp(_pBuffer + _readIndex, pData, static_cast<size_t>(dataSize)))
        OutOfSyncMessage("Init data out of sync");
    _readIndex += dataSize;
}

void CInitSyncManager::RegisterSyncFunction(void (*pSyncFunc)()) {
    if (!_syncFunctions.Find(pSyncFunc))
        _syncFunctions.Append(pSyncFunc);
}

void CInitSyncManager::OutOfSyncMessage(const char *pMessage) {
    std::fprintf(stderr, "Init out of sync!!\n\n%s\n", pMessage);
}

void CInitSyncManager::CallSyncFunctions() {
    if (!_bActive || _bCallingSyncFunctions)
        return;
    _bCallingSyncFunctions = true;
    for (auto it = _syncFunctions.GetHead(); it.GetNode(); ++it)
        (*it)();
    _bCallingSyncFunctions = false;
}

}  // namespace fswth
