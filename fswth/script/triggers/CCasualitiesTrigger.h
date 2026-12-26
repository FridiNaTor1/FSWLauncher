#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCasualitiesTrigger : public CTriggerExpression {
public:
    CCasualitiesTrigger(const CCasualitiesTrigger &) = default;
    CCasualitiesTrigger(int nMax, unsigned int lFlags, unsigned short side, bool bOut);
    CCasualitiesTrigger(int nMax, unsigned int lFlags, CRC, bool);
    CCasualitiesTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(int nMax, unsigned int lFlags, unsigned short side, bool bOut);
    static CTrigger CreateTrigger(int nMax, unsigned int lFlags, CRC, bool);
    virtual uint32_t HashState() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCasualitiesTrigger &operator=(const CCasualitiesTrigger &) = default;

    int _nMaxCasualities;
    unsigned int _lFlags;
    CRC _cName;
    unsigned short _Side;
    bool _bOut;
    ZeroList<CCore *> _coreList;
    static const CRC _crcTrigger;
};

}  // namespace fswth
