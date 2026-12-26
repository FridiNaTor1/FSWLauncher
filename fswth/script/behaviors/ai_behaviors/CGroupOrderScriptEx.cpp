#include "fswth/script/behaviors/ai_behaviors/CGroupOrderScriptEx.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CGroupAtMissionAreaTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CGroupOrderScriptEx> g_CGroupOrderScriptEx("[CGroupOrderScriptExDescriptor]");
[[maybe_unused]] static CRC crcOnGiveOrder = RegisterScriptAction<CGroupOrderScriptEx>(&CGroupOrderScriptEx::OnGiveOrder, CRC("CGroupOrderScriptEx::OnGiveOrder"));
[[maybe_unused]] static CRC crcOnAtArea = RegisterScriptAction<CGroupOrderScriptEx>(&CGroupOrderScriptEx::OnAtArea,
        CRC("CGroupOrderScriptEx::OnAtArea"));

CGroupOrderScriptEx::CGroupOrderScriptEx() {
    _order._searchArea.size.x = 0.0f;
    _order._searchArea.size.y = 0.0f;
    _order._searchArea.size.z = 0.0f;
    _order.ClearData();
    _crcManualTrigger = CRC();
    _cBoxTrigger = CRC();
}

void CGroupOrderScriptEx::OnPreActivate(bool bActivated) {
    if (bActivated)
        OnActivate(true);
}

bool CGroupOrderScriptEx::OnActivateCallback() {
    OnActivate(true);
    return false;
}

void CGroupOrderScriptEx::OnActivate(bool bActivated) {
    if (!_bUseTrigger) {
        OnGiveOrder();
        return;
    }
    _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnGiveOrder, CCondition(_tActivate), 0.0f);
}

bool CGroupOrderScriptEx::OnGiveOrder() {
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

bool CGroupOrderScriptEx::OnAtArea() {
    CManualTrigger::SetManualTrigger(_crcManualTrigger, true, CRC());
    return false;
}

void CGroupOrderScriptEx::LoadSave(CBitStream *pStream, TLoadSavePass pass) {}

void CGroupOrderScriptEx::Kill() {
    SetActive(false);
}

void CGroupOrderScriptEx::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("AreaOfControl", sToken))
        _cBoxTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("Group", sToken))
        _groupName = GetCRC(buf);
}

CScriptAction *CGroupOrderScriptEx::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CGroupOrderScriptEx::GetDebugName() const {
    return "CGroupOrderScriptEx";
}

}  // namespace fswth
