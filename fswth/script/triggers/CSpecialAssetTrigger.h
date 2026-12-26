#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CSpecialAssetTrigger : public CTriggerExpression {
public:
    CSpecialAssetTrigger(const CSpecialAssetTrigger &) = default;
    CSpecialAssetTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger();
    static void SetCalled(bool bIsCalled, CRC);
    static bool GetCalled(CRC &crcWho);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    CSpecialAssetTrigger &operator=(const CSpecialAssetTrigger &) = default;

    static const CRC _crcTrigger;
    static bool _bIsCalled;
    static CRC _crcTeam;
};

}  // namespace fswth
