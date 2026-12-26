#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CDifficultyTrigger : public CTriggerExpression {
public:
    CDifficultyTrigger(const CDifficultyTrigger &) = default;
    CDifficultyTrigger(bool bTriggerEasy, bool bTriggerHard, bool bTriggerCheat);
    CDifficultyTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(bool bEasy, bool bHard, bool bCheat);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CDifficultyTrigger &operator=(const CDifficultyTrigger &) = default;

    bool _bMatch;
    static const CRC _crcTrigger;
};

}  // namespace fswth
