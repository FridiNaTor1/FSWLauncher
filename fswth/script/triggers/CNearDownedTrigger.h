#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CNearDownedTrigger : public CTriggerExpression {
public:
    CNearDownedTrigger(const CNearDownedTrigger &) = default;
    CNearDownedTrigger(CCore *pObserver, float fProximity, unsigned short Side);
    CNearDownedTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CCore *pObserver, float fProximity, unsigned short Side);
    virtual CCore *GetCore() const override;
    virtual const ZeroList<CCore *> &GetCoreList() const override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CNearDownedTrigger &operator=(const CNearDownedTrigger &) = default;

    unsigned short _Side;
    CCore *_pObserver;
    float _fProximity;
    ZeroList<CCore *> _TargetList;
    static const CRC _crcTrigger;
};

}  // namespace fswth
