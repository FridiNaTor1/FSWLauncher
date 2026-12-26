#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CTimerTrigger : public CTriggerExpression {
public:
    CTimerTrigger(const CTimerTrigger &) = default;
    CTimerTrigger(float fTime, bool bRepeat, bool bInCinemas, bool bMusicUp);
    CTimerTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(float fTime, bool bRepeat, bool bInCinemas, bool bMusicUp);
    virtual uint32_t HashState() const override;
    virtual float GetFloat() const override;
    virtual int GetInteger() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual void Reset() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CTimerTrigger &operator=(const CTimerTrigger &) = default;

    float _fCurrentTime;
    float _fTriggerTime;
    bool _bRepeat;
    bool _bEnabledInCinemas;
    bool _bMusicUp;
    static const CRC _crcTrigger;
};

}  // namespace fswth
