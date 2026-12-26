#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CLocatorTrigger : public CTriggerExpression {
public:
    CLocatorTrigger(const CLocatorTrigger &) = default;
    CLocatorTrigger(CLocator *pLocator, unsigned int lFlags, float fDistance);
    CLocatorTrigger(CLocator *pLocator, CCore *pCore, float fDistance);
    CLocatorTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CLocator *pLocator, unsigned int lFlags, float fDistance);
    static CTrigger CreateTrigger(CRC, unsigned int, float);
    static CTrigger CreateTrigger(CLocator *pLocator, CCore *pCore, float fDistance);
    static CTrigger CreateTrigger(CRC, CCore *, float);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CLocatorTrigger &operator=(const CLocatorTrigger &) = default;

    ZeroVector3 _vLocation;
    CCore *_pCore;
    unsigned int _lFlags;
    float _fDistanceSq;
    ZeroList<CCore *> _coreList;
    static const CRC _crcTrigger;
};

}  // namespace fswth
