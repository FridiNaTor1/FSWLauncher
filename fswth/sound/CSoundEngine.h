#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"
#include "fswth/sound/CSoundList.h"

namespace fswth {

enum SOUNDSOURCEPRIORITY : int {
    SOUNDSOURCEPRIORITY_HIGH, SOUNDSOURCEPRIORITY_MEDIUM, SOUNDSOURCEPRIORITY_LOW, SOUNDSOURCEPRIORITY_DEAD,
};
enum SOUNDSOURCETYPE : int {
    SOUNDSOURCETYPE_NONE, SOUNDSOURCETYPE_2D, SOUNDSOURCETYPE_3D, SOUNDSOURCETYPE_MULTICHANNEL,
};

class CSoundEngine {
public:
    enum CATEGORY : int {
        CATEGORY_SPEECH, CATEGORY_MUSIC, CATEGORY_EFFECTS, CATEGORY_UI, CATEGORY_MOVIES, CATEGORY_MAX,
        CATEGORY_ALL = 255,
    };
    enum SPEAKER : int {
        SPEAKER_NONE, SPEAKER_MONO, SPEAKER_STEREO, SPEAKER_SURROUND,
    };
    struct CCategoryVolume {
        float _fCurrentVolume;
        float _fTargetVolume;
        float _fDeltaVolume;
        bool _bPaused;
    };

    static CSoundEngine &Get();
    virtual bool Setup();
    virtual void Shutdown();
    virtual bool Update(float) = 0;
    bool Play(CRC);
    CSoundController *PlayControlled(CRC);
    CSoundController *PrepareControlled(CRC);
    CSoundController *PlayControlledMultichannel(CRC);
    bool CheckCueExistance(CRC);
    virtual float GetStreamLoad() const;
    virtual float GetMemoryLoad() const;
    CSoundSource *GetTemp3DSource(const ZeroVector3 &kPosition, SOUNDSOURCEPRIORITY ePriority);
    CSoundSource *Get3DSource(SOUNDSOURCEPRIORITY ePriority);
    CSoundSource *Get2DSource(SOUNDSOURCEPRIORITY ePriority);
    CSoundSource *GetMultiChannelSource(SOUNDSOURCEPRIORITY ePriority);
    void ReactivateSource(CSoundSource *pSource);
    void DeactivateSource(CSoundSource *pSource);
    void FreeAllWaveBanks(const CRC *pExceptions, const int nExceptions);
    void KillAllCues();
    void DeactivateAllSources();
    virtual bool RegisterWaveBank(const char *, void *, int) = 0;
    virtual bool LoadWaveBank(const char *, int, uint32_t) = 0;
    // Not in the original: all sounds of a list of an installed PS2 disc ("FSW2ACH1"); false: there is no such list
    virtual bool LoadPs2Sounds(const char *) { return false; }
    void FreeWaveBank(const char *pszName);
    CWaveBank *FindWaveBank(CRC) const;
    virtual bool RegisterSoundBank(void *, int) = 0;
    virtual bool LoadSoundBank(const char *) = 0;
    void FreeSoundBank(CRC);
    CSoundBank *FindSoundBank(CRC) const;
    virtual void SetListener(const ZeroMatrix &kMatrix, const ZeroVector3 &kVelocity);
    virtual bool SetEnvironment(int iEnvironment, bool bImmediate);
    void SetObstruction(int lLevel, float fFactor);
    int GetObstructionLevel() const;
    float GetObstructionFactor() const;
    void SetOcclusion(int lLevel, float fFactor);
    virtual bool SetVariable(int lIndex, int lValue);
    int GetVariable(int lIndex) const;
    int GetOcclusionLevel() const;
    float GetOcclusionFactor() const;
    int GetEnvironment() const;
    virtual const char *GetEnvironmentName() const = 0;
    // With several players at this machine each has their own ears: a sound is heard by those nearest to it.
    struct Listener {
        ZeroMatrix _kMatrix;
        ZeroVector3 _kVelocity;
        CSoundRoom *_pRoom = nullptr;
    };
    int GetNearestListener(const ZeroVector3 &kPosition) const;
    float GetListenerDistanceSq(const ZeroVector3 &kPosition) const;
    // From where this listener hears it to where the first one, whose ears the mixer has, hears the same
    ZeroVector3 ToMixer(int iListener, const ZeroVector3 &kVector, bool bDirection) const;
    const ZeroMatrix &GetListener() const;
    CSoundRoom *GetListenerRoom() const;
    bool IsCategoryPaused(CSoundEngine::CATEGORY eCategory);
    virtual bool Pause(CSoundEngine::CATEGORY eCategory);
    virtual bool Resume(CSoundEngine::CATEGORY eCategory);
    virtual void SetCategoryVolume(CSoundEngine::CATEGORY eCategory, int lVolume);
    virtual bool SetCategoryVolume(CSoundEngine::CATEGORY eCategory, float fVolume, float fTime);
    float GetCategoryVolume(CSoundEngine::CATEGORY eCategory);
    CSoundEngine::SPEAKER GetSpeakerSetup() const;
    bool IsInitialized() const;
    void AttachCue(CSoundCue *pCue);
    static int CalcLogVolume(float fVolume);
    static float CalcLinearVolume(int lDecibel);
    CSoundEngine(const CSoundEngine &) = default;
    CSoundEngine();
    ~CSoundEngine();
    virtual void UpdateListener(float fDelta);
    virtual void UpdateControllers(float fDelta);
    virtual void UpdateSources(float fDelta);
    void UpdateCategories(float fDelta, bool bForce);
    bool InternalPlay(CSoundSource *pSource, CRC);
    CSoundController *InternalPlayControlled(CSoundSource *pSource, CRC);
    CSoundController *InternalPrepareControlled(CSoundSource *pSource, CRC);
    CSoundSource *FindActive2DSource() const;
    CSoundSource *FindPassiveSource(SOUNDSOURCETYPE eType) const;
    CSoundSource *FindWaitingSource(SOUNDSOURCETYPE eType);
    CSoundSource *FindWaitingSourceByPriority(SOUNDSOURCETYPE eType, SOUNDSOURCEPRIORITY ePriority);
    virtual CSoundSource *CreateEmptySource() = 0;
    void ActivateSource(CSoundSource *pSource, SOUNDSOURCEPRIORITY ePriority);
    CSoundVoice *FindPassiveVoice(SOUNDSOURCETYPE eType);
    CSoundVoice *FindActiveVoice(SOUNDSOURCETYPE eType, SOUNDSOURCEPRIORITY ePriority);
    CSoundVoice *FindActiveVoiceByPriority(SOUNDSOURCETYPE eType, SOUNDSOURCEPRIORITY ePriority);
    void ReleaseVoices();
    void ReleaseSources();
    void DeactivateVoice(CSoundVoice *pVoice, bool bReallocate);
    CSoundBank *FindSoundBankAndCueIndex(CRC, int &) const;
    CSoundEngine &operator=(const CSoundEngine &) = default;

    Listener _kListeners[local_players::kMax];  // the original has one
    int _iEnvironment;
    int _nEnvironments;
    CSoundEngine::CCategoryVolume _akCategoryVolumes[6];
    float _fReverbTransition;
    bool _bReverbTransition;
    bool _bReverbUpdate;
    int _lObstructionLevel;
    float _fObstructionFactor;
    int _lOcclusionLevel;
    float _fOcclusionFactor;
    int _alInteractiveVariables[32];
    bool _bSoundDisabled;
    CSoundEngine::SPEAKER _eSpeakerSetup;
    CSoundSource *_p2DSoundSource;
    CSoundSource *_pDefaultSoundSource;
    bool _bInitialized;
    CSoundList<CWaveBank *> _kWaveBanks;
    CSoundList<CSoundBank *> _kSoundBanks;
    CSoundList<CSoundController *> _kSoundControllers;
    CSoundList<CSoundVoice *> _kSoundVoices;
    CSoundList<CSoundCue *> _kSoundCues;
    CSoundList<CSoundSource *> _kActiveSoundSources;
    CSoundList<CSoundSource *> _kPassiveSoundSources;
    CSoundList<CSoundSource *> _kTempSoundSources;
    static CSoundEngine *_pInstance;
};

}  // namespace fswth
