#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CSpawnNodeDestroyedTrigger : public CTriggerExpression {
public:
    CSpawnNodeDestroyedTrigger(const CSpawnNodeDestroyedTrigger &) = default;
    CSpawnNodeDestroyedTrigger(CRC);
    CSpawnNodeDestroyedTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CRC);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Update(float fDelta) override;
    virtual void Clear() override;
    virtual void Reset() override;
    CSpawnNodeDestroyedTrigger &operator=(const CSpawnNodeDestroyedTrigger &) = default;

    CSpawnNode *_pSpawnNode;
    static const CRC _crcTrigger;
};

}  // namespace fswth
