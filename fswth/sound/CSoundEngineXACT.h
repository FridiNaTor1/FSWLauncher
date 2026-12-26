#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/runtime/xbox_types.h"
#include "fswth/sound/CSoundEngine.h"

namespace fswth {

struct CSoundEnvironment {
    const char *_pszName;
    _DSI3DL2LISTENER _kI3DL2Reverb;
};

struct XactWave;
namespace import {
struct Ps2Wave;
}
// The waves of a PS2 archive as the engine takes them (IXACTEngine::RegisterWaves)
std::vector<XactWave> WavesOf(const std::vector<import::Ps2Wave> &from);

class CSoundEngineXACT : public CSoundEngine {
public:
    static CSoundEngineXACT &Get();
    virtual bool Setup() override;
    virtual void Shutdown() override;
    virtual bool Update(float fDelta) override;
    virtual bool Pause(CSoundEngine::CATEGORY eCategory) override;
    virtual bool Resume(CSoundEngine::CATEGORY eCategory) override;
    virtual bool SetEnvironment(int iEnvironment, bool bImmediate) override;
    virtual bool SetVariable(int lIndex, int lValue) override;
    virtual void SetCategoryVolume(CSoundEngine::CATEGORY eCategory, int lVolume) override;
    virtual bool SetCategoryVolume(CSoundEngine::CATEGORY eCategory, float fVolume, float fTime) override;
    virtual const char *GetEnvironmentName() const override;
    virtual bool RegisterSoundBank(void *pData, int lDataSize) override;
    virtual bool LoadSoundBank(const char *pszName) override;
    virtual bool RegisterWaveBank(const char *pszName, void *pData, int lDataSize) override;
    virtual bool LoadWaveBank(const char *pszName, int lBufferSizeInMiliseconds, uint32_t lFileOffset) override;
    virtual bool LoadPs2Sounds(const char *pszName) override;
    IDirectSound *GetDirectSound() const;
    IXACTEngine *GetXACTEngine() const;
    _DSEFFECTIMAGELOC &GetEffectImageLoc();
    _DSEFFECTIMAGEDESC *GetEffectImageDesc();
    virtual float GetStreamLoad() const override;
    virtual float GetMemoryLoad() const override;
    CSoundEngineXACT(const CSoundEngineXACT &) = default;
    CSoundEngineXACT();
    ~CSoundEngineXACT();
    bool SetupDirectSound();
    void ShutdownDirectSound();
    bool SetupXACT();
    void ShutdownXACT();
    void AllocateVoices();
    void AllocateSources();
    virtual void UpdateListener(float fDelta) override;
    virtual void UpdateControllers(float fDelta) override;
    void UpdateNotifications(float fDelta);
    void UpdateCues(float fDelta);
    CSoundCueXACT *FindCue(IXACTSoundCue *pXACTCue) const;
    virtual CSoundSource *CreateEmptySource() override;
    bool IsHarddiskFile(const char *pszFilename) const;
    bool IsDVDFile(const char *pszFilename) const;
    bool IsMemFile(const char *pszFilename) const;
    bool AddWaveBank(CWaveBankXACT *pBank);   // released if it holds no bank
    bool AddSoundBank(CSoundBankXACT *pBank);
    CSoundEngineXACT &operator=(const CSoundEngineXACT &) = default;

    IDirectSound *_pDirectSound8;
    IXACTEngine *_pXACTEngine;
    _DSEFFECTIMAGELOC _kEffectImageLoc;
    _DSEFFECTIMAGEDESC *_pEffectImageDesc;
    _DSI3DL2LISTENER _kI3DL2Listener;
    _DSI3DL2LISTENER _kI3DL2ListenerSource;
    _DSI3DL2LISTENER _kI3DL2ListenerTarget;
};

CSoundEngine *CSoundEngineCreate();

}  // namespace fswth
