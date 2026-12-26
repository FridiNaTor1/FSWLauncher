#pragma once
#include "fswth/fwd.h"
#include "fswth/main/CApplicationContext.h"

namespace fswth {

class CShellHandler : public CApplicationContext {
public:
    CShellHandler(const CShellHandler &) = default;
    CShellHandler();
    virtual ~CShellHandler();
    static CShellHandler &Get();
    virtual void Setup() override;
    virtual void Shutdown() override;
    virtual void Restart() override;
    virtual void Update() override;
    bool IsShellRunning();
    void StartMusic();
    void StopMusic();
    bool InitShell();
    void RestoreShell();
    void Process();
    void Render();
    CShellHandler &operator=(const CShellHandler &) = default;

    CSoundController *_pMusicController;
    bool _bShellRunning;
    int _CurrentVOChapter;
};

extern int g_LegalScreenTime;
extern CShellHandler g_pShellHandler;

}  // namespace fswth
