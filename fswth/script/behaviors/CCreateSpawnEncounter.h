#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCreateSpawnEncounter : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    virtual const char *GetDebugName() const override;
    virtual void ParseLine(const char *sToken, char *buf) override;
    CCreateSpawnEncounter();
    bool OnStart();
    CRC GetGroupName();
    const ZeroList<CRC> &GetNodeList();
    virtual void OnActivate(bool bActivated) override;
    virtual bool Setup() override;
    virtual void PostParse() override;

    ZeroList<CRC> _nodeList;
    CRC _cGroupName;
    int _iPriority;
    int _iMaxValue;
    int _iMinValue;
    float _fDelay;
    CRC _cOnOffTrigger;
    CRC _cPoolAtZeroTrig;
    int _iPoolSize;
    bool _bAutoSpawnOff;
    bool _bInfinite;
};

}  // namespace fswth
