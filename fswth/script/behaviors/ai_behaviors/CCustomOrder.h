#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CGroupOrder.h"

namespace fswth {

class CCustomOrder : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    CCustomOrder();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CRC _cGroupName;
    CRC _cBoxTrigger;
    CGroupOrder _orderData;
};

}  // namespace fswth
