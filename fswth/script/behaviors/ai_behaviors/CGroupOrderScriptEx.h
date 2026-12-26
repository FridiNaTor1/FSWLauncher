#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CGroupOrderScriptEx : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    CGroupOrderScriptEx();
    virtual void Kill();
    virtual void OnActivate(bool bActivated) override;
    virtual void OnPreActivate(bool bActivated) override;
    bool OnActivateCallback();
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnGiveOrder();
    bool OnAtArea();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;

    CTrigger _tActivate;
    CRC _cBoxTrigger;
    CRC _crcManualTrigger;
    CRC _groupName;
    CGroupOrder _order;
};

}  // namespace fswth
