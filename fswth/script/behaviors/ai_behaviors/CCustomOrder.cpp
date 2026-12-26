#include "fswth/script/behaviors/ai_behaviors/CCustomOrder.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCustomOrder> g_CCustomOrder("[CCustomOrderDescriptor]");

CCustomOrder::CCustomOrder() {
    _orderData._searchArea.size.x = 0.0f;
    _orderData._searchArea.size.y = 0.0f;
    _orderData._searchArea.size.z = 0.0f;
    _orderData.ClearData();
    _cBoxTrigger = CRC();
    _cGroupName = CRC();
    _orderData._bCustomOrder = true;
}

void CCustomOrder::OnActivate(bool bActivated) {
    if (_cBoxTrigger != CRC("<None>") && _cBoxTrigger != CRC()) {
        const CTrigger boxTrigger = CScriptManager::Get().CreateTrigger(_cBoxTrigger);
        const CBoxTrigger *pBox = static_cast<CBoxTrigger *>(boxTrigger.GetExpression());
        if (pBox && pBox->_pScriptData) {
            const CBoxTriggerParser *pArea = static_cast<CBoxTriggerParser *>(pBox->_pScriptData);
            _orderData._searchArea = pArea->_Matrix;
            _orderData._searchArea.SetDimensions(pArea->_Extents.x, 3.0f, pArea->_Extents.z);
            _orderData._bUseSearchArea = true;
        }
    }
    _bActivated = bActivated;
    if (bActivated)
        Setup();
}

bool CCustomOrder::Setup() {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return false;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return false;
    _orderData._cOrderName = id;
    CGroupManager::Get().GiveOrder(_cGroupName, _orderData);
    return false;
}

void CCustomOrder::LoadSave(CBitStream *pStream, TLoadSavePass pass) {}

void CCustomOrder::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Group", sToken)) {
        _cGroupName = GetCRC(buf);
    } else if (!str::CompareNoCase("SelfPreservation", sToken)) {
        _orderData._cSelfPres = GetCRC(buf);
    } else if (!str::CompareNoCase("Flee", sToken)) {
        _orderData._cFlee = GetCRC(buf);
    } else if (!str::CompareNoCase("Advance", sToken)) {
        _orderData._cAdvance = GetCRC(buf);
    } else if (!str::CompareNoCase("Engage", sToken)) {
        _orderData._cEngage = GetCRC(buf);
    } else if (!str::CompareNoCase("Search", sToken)) {
        _orderData._cSearch = GetCRC(buf);
    } else if (!str::CompareNoCase("Idle", sToken)) {
        _orderData._cIdle = GetCRC(buf);
    } else if (!str::CompareNoCase("HostileLocator", sToken)) {
        _orderData._hostileLocator = GetCRC(buf);
    } else if (!str::CompareNoCase("Path", sToken)) {
        _orderData._crcPath = GetCRC(buf);
    } else if (!str::CompareNoCase("IdlePath", sToken)) {
        _orderData._cIdlePath = GetCRC(buf);
    } else if (!str::CompareNoCase("MoveType", sToken)) {
        const char *sType = GetString(buf);
        if (!str::CompareNoCase(sType, "SlowAdvance"))
            _orderData._eMovementSpeed = CGroupOrder::MOVEMENT_SLOWADVANCE;
        else if (!str::CompareNoCase(sType, "SlowEngage"))
            _orderData._eMovementSpeed = CGroupOrder::MOVEMENT_SLOWENGAGE;
        else if (!str::CompareNoCase(sType, "Sprint"))
            _orderData._eMovementSpeed = CGroupOrder::MOVEMENT_SPRINT;
    } else if (!str::CompareNoCase("AreaOfControl", sToken)) {
        _cBoxTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("UseEmplacedWeapon", sToken)) {
        _orderData._bUseEmplacedWeapon = GetInt(buf) == 1;
    }
}

CScriptAction *CCustomOrder::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCustomOrder::GetDebugName() const {
    return "CCustomOrder";
}

}  // namespace fswth
