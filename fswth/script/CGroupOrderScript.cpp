#include "fswth/script/CGroupOrderScript.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CGroupAtMissionAreaTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CGroupOrderScript> g_CGroupOrderScript("[CGroupOrderScriptDescriptor]");
[[maybe_unused]] static CRC crcOnGiveOrder = RegisterScriptAction<CGroupOrderScript>(&CGroupOrderScript::OnGiveOrder, CRC("CGroupOrderScript::OnGiveOrder"));
[[maybe_unused]] static CRC crcOnAtArea = RegisterScriptAction<CGroupOrderScript>(&CGroupOrderScript::OnAtArea,
        CRC("CGroupOrderScript::OnAtArea"));

CGroupOrderScript::CGroupOrderScript() {
    _order._searchArea.size.x = 0.0f;
    _order._searchArea.size.y = 0.0f;
    _order._searchArea.size.z = 0.0f;
    _order.ClearData();
    _crcManualTrigger = CRC();
    _cBoxTrigger = CRC();
}

void CGroupOrderScript::OnPreActivate(bool bActivated) {
    if (bActivated)
        OnActivate(true);
}

bool CGroupOrderScript::OnActivateCallback() {
    OnActivate(true);
    return false;
}

void CGroupOrderScript::OnActivate(bool bActivated) {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return;
    if (!_bUseTrigger) {
        OnGiveOrder();
        return;
    }
    _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnGiveOrder, CCondition(_tActivate), 0.0f);
}

bool CGroupOrderScript::OnGiveOrder() {
    if (CScriptManager::Get().GetLocator(_order._hostileLocator))
        _order._cIdle = CRC("HostileLoc_Rand");
    if (_order._bCustomOrder && CScriptManager::Get().GetPath(_order._crcPath)) {
        _order._cIdlePath = _order._crcPath;
        _order._crcPath = CRC();
        _order._cIdle = CRC("Wander_Run");
    }
    _order._cOrderName = id;
    if (_cBoxTrigger != CRC("<None>")) {
        const CTrigger boxTrigger = CScriptManager::Get().CreateTrigger(_cBoxTrigger);
        const CBoxTrigger *pBox = static_cast<CBoxTrigger *>(boxTrigger.GetExpression());
        if (pBox && pBox->_pScriptData) {
            const CBoxTriggerParser *pArea = static_cast<CBoxTriggerParser *>(pBox->_pScriptData);
            _order._searchArea = pArea->_Matrix;
            _order._searchArea.SetDimensions(pArea->_Extents.x, 3.0f, pArea->_Extents.z);
            _order._bUseSearchArea = true;
        }
    }
    if (_order._bUseSearchArea) {
        const CTrigger trigArrived = CGroupAtMissionAreaTrigger::CreateTrigger(_groupName);
        CreateScriptAction(this, crcOnAtArea, trigArrived, 0.0f);
    }
    CGroupManager::Get().GiveOrder(_groupName, _order);
    Kill();
    return false;
}

bool CGroupOrderScript::OnAtArea() {
    CManualTrigger::SetManualTrigger(_crcManualTrigger, true, CRC());
    return false;
}

void CGroupOrderScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {}

void CGroupOrderScript::Kill() {
    SetActive(false);
}

void CGroupOrderScript::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("AreaOfControl", sToken)) {
        _cBoxTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("Order", sToken)) {
        const char *sOrder = GetString(buf);
        if (!str::CompareNoCase("HOLD", sOrder)) {
            _order._cAdvance = CRC("Normal");
            _order._cEngage = CRC("Normal");
            _order._cFlee = CRC("<None>");
            _order._cSelfPres = CRC("Normal");
            _order._cSearch = CRC("AimAtLast");
            _order._bCustomOrder = true;
        } else if (!str::CompareNoCase("FOLLOW", sOrder)) {
            _order._eOrderType = CGroupOrder::ORDER_FOLLOW;
        } else if (!str::CompareNoCase("HOLD_STEAL", sOrder)) {
            _order._eOrderType = CGroupOrder::ORDER_HOLD_STEAL;
        }
    } else if (!str::CompareNoCase("Group", sToken)) {
        _groupName = GetCRC(buf);
    } else if (!str::CompareNoCase("MoveType", sToken)) {
        const char *sMove = GetString(buf);
        if (!str::CompareNoCase("SlowAdvance", sMove) || !str::CompareNoCase("SlowEngage", sMove))
            _order._eMovementSpeed = CGroupOrder::MOVEMENT_SLOWENGAGE;
        else if (!str::CompareNoCase("Sprint", sMove))
            _order._eMovementSpeed = CGroupOrder::MOVEMENT_SPRINT;
    } else if (!str::CompareNoCase("ManualTrigger", sToken)) {
        _crcManualTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("HostileLocator", sToken)) {
        _order._hostileLocator = GetCRC(buf);
    } else if (!str::CompareNoCase("Path", sToken)) {
        _order._crcPath = GetCRC(buf);
    } else if (!str::CompareNoCase("UseEmplacedWeapon", sToken)) {
        _order._bUseEmplacedWeapon = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("EmplacedWeapon", sToken)) {
        _order._cWeaponName = GetCRC(buf);
    } else if (!str::CompareNoCase("EW_Trigger", sToken)) {
        _order._cManWeaponTriggerName = GetCRC(buf);
    }
}

CScriptAction *CGroupOrderScript::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CGroupOrderScript::GetDebugName() const {
    return "CGroupOrderScript";
}

}  // namespace fswth
