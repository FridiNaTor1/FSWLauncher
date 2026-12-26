#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CAddModule_Reserves : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CAddModule_Reserves();
    bool OnStart();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;

    CRC _cFaction;
    CRC _cReservesUseOrder;
    CRC _cFodderGroup;
    ZeroList<CRC> _recruitmentNodes;
    bool _bGainReserveOnKill;
    int _iInitialReserves;
    static CRC _cOnStart;
};

}  // namespace fswth
