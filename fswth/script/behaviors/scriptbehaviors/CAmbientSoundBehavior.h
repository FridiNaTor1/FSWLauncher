#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CAmbientSoundBehavior : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CAmbientSoundBehavior();
    virtual ~CAmbientSoundBehavior();
    void Pause(bool bPause);
    virtual void OnActivate(bool Activated) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _crcSound;
};

}  // namespace fswth
