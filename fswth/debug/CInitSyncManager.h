#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CInitSyncManager {
public:
    enum Mode : int {
        MODE_RECORD, MODE_CHECK,
    };
    typedef void (*InitSyncFunctionPtr)();
    typedef ZeroList<void (*)(void)> InitSyncFunctionPtrList;

    CInitSyncManager(const CInitSyncManager &) = default;
    CInitSyncManager();
    ~CInitSyncManager();
    static CInitSyncManager &Get();
    void Reset();
    void Start();
    void Stop();
    void SyncData(char *pData, int dataSize);
    void RegisterSyncFunction(void (*pSyncFunc)());
    void CallSyncFunctions();
    void OutOfSyncMessage(const char *pMessage);
    CInitSyncManager &operator=(const CInitSyncManager &) = default;

    char *_pBuffer;
    int _bufferSize;
    int _writeIndex;
    int _readIndex;
    CInitSyncManager::Mode _eMode;
    ZeroList<void (*)(void)> _syncFunctions;
    int _numSyncFunctionsOnStart;
    bool _bCallingSyncFunctions;
    bool _bActive;
};

}  // namespace fswth
