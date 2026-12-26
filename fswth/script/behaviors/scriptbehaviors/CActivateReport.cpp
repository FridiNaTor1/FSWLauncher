#include "fswth/script/behaviors/scriptbehaviors/CActivateReport.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateReport> g_CActivateReport("[CActivateReportDescriptor]");
[[maybe_unused]] static CRC crcOnDeactivate = RegisterScriptAction<CActivateReport>(&CActivateReport::OnDeactivate,
        CRC("CActivateReport::OnDeactivate"));

CActivateReport::CActivateReport() {
    _pGroupList = new ZeroList<CRC>;
    _bGiveOrder = false;
    _iMoveType = 0;
    _bSetTurret = false;
    _bUseOrderArea = false;
    _fRotation = 0.0f;
    _cAddedCinematic = CRC();
    _cWaypoint = CRC();
}

CActivateReport::~CActivateReport() {
    delete _pGroupList;
}

void CActivateReport::OnActivate(bool) {
    CommandData command;
    command._bGiveOrder = _bGiveOrder;
    command._cGroupName = _cGroupName;
    command._iMoveType = _iMoveType;
    command._iOrderType = _iOrderType;
    command._bUseOrderArea = _bUseOrderArea;
    command._orderArea = _orderArea;
    command._cPathName = _cPathName;
    command._bSetTurret = _bSetTurret;
    command._cVehicleName = _cVehicleName;
    command._fRotation = _fRotation;
    if (_cSetTrigger == CRC("<None>"))
        _cSetTrigger = CRC();
    if (_cAddedCinematic == CRC("<None>"))
        _cAddedCinematic = CRC();
    if (_cWaypoint == CRC("<None>"))
        _cWaypoint = CRC();
    ZeroVector3 vWaypoint(0.0f, 0.0f, 0.0f);
    ZeroVector3 *pWaypoint = FindWaypoint(vWaypoint) ? &vWaypoint : nullptr;
    // The report takes the group list.
    if (_bUseBoxTrigger)
        CReportingManager::Get().AddReportInBox(_cReportName, _cSetTrigger, _bRemoveWhenSet, _pGroupList, _cBoxTrigger,
                _bMustStayInBox, _bGiveToAll, &command, _cAddedCinematic, pWaypoint);
    else
        CReportingManager::Get().AddReport(_cReportName, _cSetTrigger, _bRemoveWhenSet, _pGroupList, &command,
                _cAddedCinematic, pWaypoint);
    _pGroupList = nullptr;
    CreateScriptAction(this, crcOnDeactivate, CScriptManager::Get().CreateTrigger(_cEndTrigger), 0.0f);
}

bool CActivateReport::FindWaypoint(ZeroVector3 &vWaypoint) {
    if (CCore *pCore = CSpawnManager::Get().GetCore(_cWaypoint)) {
        CAIActor *pActor = pCore->_pActor;
        if (!pActor)
            return false;
        if (CAISoldier *pSoldier = pActor->GetSoldierPtr(); pSoldier && pSoldier->_pSoldier) {
            vWaypoint = pSoldier->_pSoldier->_CurPos;
            return true;
        }
        if (CAIVehicle *pVehicle = pActor->GetVehiclePtr(); pVehicle && pVehicle->GetVehicle()) {
            vWaypoint = pCore->GetVehicle()->GetCurrPosition();
            return true;
        }
        return false;
    }
    if (const CLocator *pLocator = CScriptManager::Get().GetLocator(_cWaypoint)) {
        vWaypoint = pLocator->GetPosition();
        return true;
    }
    return false;
}

bool CActivateReport::OnDeactivate() {
    CReportingManager::Get().DeleteReport(_cReportName);
    return false;
}

void CActivateReport::ParseLine(const char *token, char *buf) {
    CBehavior::ParseLine(token, buf);
    if (!str::CompareNoCase("reportCRC", token)) {
        _cReportName = GetCRC(buf);
    } else if (!str::CompareNoCase("SetTrigger", token)) {
        _cSetTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("EndTrigger", token)) {
        _cEndTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("RemoveWhenSet", token)) {
        _bRemoveWhenSet = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("TeamMustEnterBoxTrigger", token)) {
        _bUseBoxTrigger = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("TeamBoxTrigger", token)) {
        _cBoxTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("MustStayInBoxTrigger", token)) {
        _bMustStayInBox = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("GenericString", token)) {
        _pGroupList->Append(GetCRC(buf));
    } else if (!str::CompareNoCase("GiveToAll", token)) {
        _bGiveToAll = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("ord_GroupName", token)) {
        _cGroupName = GetCRC(buf);
    } else if (!str::CompareNoCase("ord_MoveType", token)) {
        const char *pszType = GetString(buf);
        if (!str::CompareNoCase(pszType, "SlowAdvance"))
            _iMoveType = 1;
        else if (!str::CompareNoCase(pszType, "SlowEngage"))
            _iMoveType = 0;
        else if (!str::CompareNoCase(pszType, "Sprint"))
            _iMoveType = 2;
    } else if (!str::CompareNoCase("ord_Area", token)) {
        const CRC crcArea = GetCRC(buf);
        if (crcArea != CRC("<None>")) {
            const CTrigger tArea = CScriptManager::Get().CreateTrigger(crcArea);
            const CBoxTrigger *pBox = static_cast<const CBoxTrigger *>(tArea.GetExpression());
            if (const CBoxTriggerParser *pParser = pBox ? pBox->GetScriptData() : nullptr) {
                // Three metres high, whatever the box is.
                _orderArea = pParser->_Matrix;
                _orderArea.size = ZeroVector3(pParser->_Extents.x, 3.0f, pParser->_Extents.z);
                _bUseOrderArea = true;
            }
        }
    } else if (!str::CompareNoCase("ord_Path", token)) {
        _cPathName = GetCRC(buf);
    } else if (!str::CompareNoCase("ord_Order", token)) {
        const char *pszOrder = GetString(buf);
        if (!str::CompareNoCase(pszOrder, "Hold"))
            _iOrderType = 0;
        else if (!str::CompareNoCase(pszOrder, "Follow"))
            _iOrderType = 1;
        else if (!str::CompareNoCase(pszOrder, "Hold_Steal"))
            _iOrderType = 2;
        else if (!str::CompareNoCase(pszOrder, "MP_Form"))
            _iOrderType = 5;
        else if (!str::CompareNoCase(pszOrder, "MP_Stay"))
            _iOrderType = 6;
        else if (!str::CompareNoCase(pszOrder, "MP_Solo"))
            _iOrderType = 7;
    } else if (!str::CompareNoCase("tur_VehicleName", token)) {
        _cVehicleName = GetCRC(buf);
    } else if (!str::CompareNoCase("tur_Degrees", token)) {
        _fRotation = GetFloat(buf) * 0.017453292f;
    } else if (!str::CompareNoCase("GiveOrder", token)) {
        _bGiveOrder = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("SetTurret", token)) {
        _bSetTurret = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("AddedCinematic", token)) {
        _cAddedCinematic = GetCRC(buf);
    } else if (!str::CompareNoCase("Waypoint", token)) {
        _cWaypoint = GetCRC(buf);
    }
}

CScriptAction *CActivateReport::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
