#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CApplicationManager {
public:
    enum : int {
        MAX_NUM_CONTEXTS = 4,
    };

    CApplicationManager();
    ~CApplicationManager();
    static CApplicationManager &Get();
    bool Run();
    void ContextSwitch(CRC);
    void RestartCurrentContext();
    void Shutdown();
    void Init();
    void Cleanup(bool bShutdown);
    void RegisterContext(CApplicationContext *pContext);

    CApplicationContext *_pCurrentContext;
    CApplicationContext *_pNextContext;
    CApplicationContext *_apContexts[4];
    int _numContexts;
    bool _bContextShouldRestart;
    bool _bAppQuit;
};

}  // namespace fswth
