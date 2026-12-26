#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CSetMusicState : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CSetMusicState();
    virtual ~CSetMusicState();
    virtual void OnActivate(bool Activated) override;
    void Unlink();
    void Link();
    int GetMaxIntensity();
    int GetMinIntensity();
    bool GetImmediately();
    CRC GetMusic();
    void Play();
    void PlayInitMusic();
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bSetMinMax;
    int _lMaxIntensity;
    int _lMinIntensity;
    bool _bSetMusic;
    bool _bImmediately;
    CRC _crcMusic;
    CSetMusicState *_Prev;
    CSetMusicState *_Next;
    static CSetMusicState *_LastSetMusicState;
};

}  // namespace fswth
