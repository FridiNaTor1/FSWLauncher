#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CHumveeEnterTrigger : public CTriggerExpression {
public:
    CHumveeEnterTrigger(const CHumveeEnterTrigger &) = default;
    CHumveeEnterTrigger(CHuman *pSoldier, bool bExiting);
    CHumveeEnterTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CHuman *pSoldier, bool bExiting);
    virtual bool Update(float fDelta) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CHumveeEnterTrigger &operator=(const CHumveeEnterTrigger &) = default;

    CHuman *_pPerson;
    bool _bExiting;
    static const CRC _crcTrigger;
};

}  // namespace fswth
