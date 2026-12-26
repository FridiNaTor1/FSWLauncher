#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroOBB.h"
#include "fswth/script/CBehavior.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivateReport : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateReport();
    virtual ~CActivateReport();
    virtual void OnActivate(bool Activated) override;
    bool OnDeactivate();
    virtual void ParseLine(const char *token, char *buf) override;
    bool FindWaypoint(ZeroVector3 &vWaypoint);

    CRC _cReportName;
    CRC _cSetTrigger;
    CRC _cEndTrigger;
    bool _bRemoveWhenSet;
    CRC _cBoxTrigger;
    CTrigger _tBoxTrigger;
    bool _bUseBoxTrigger;
    bool _bMustStayInBox;
    bool _bGiveToAll;
    ZeroList<CRC> *_pGroupList;
    CRC _cAddedCinematic;
    CRC _cWaypoint;
    bool _bGiveOrder;
    CRC _cGroupName;
    int _iMoveType;
    int _iOrderType;
    bool _bUseOrderArea;
    ZeroOBB _orderArea;
    CRC _cPathName;
    bool _bSetTurret;
    CRC _cVehicleName;
    float _fRotation;
};

}  // namespace fswth
