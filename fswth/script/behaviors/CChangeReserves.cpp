#include "fswth/script/behaviors/CChangeReserves.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CChangeReserves> g_CChangeReserves("[CChangeReservesDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CChangeReserves>(&CChangeReserves::OnStart,
        CRC("CChangeReserves::OnStart"));

CChangeReserves::CChangeReserves() {
    _iAttritionAmount = 0;
    _fAttritionDelay = 0.0f;
    _cFaction = CRC();
    _iValue = 0;
    _bSet = false;
}

bool CChangeReserves::Setup() {
    return true;
}

void CChangeReserves::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CChangeReserves::OnStart() {
    CFaction *pFaction = CFactionManager::Get().GetFaction(_cFaction);
    if (!pFaction)
        return false;
    if (_bSet)
        pFaction->_iReserves = _iValue < 0 ? -1 : _iValue;
    else if (pFaction->_iReserves >= 0)
        pFaction->_iReserves = std::max(pFaction->_iReserves + _iValue, 0);
    for (auto *pNode = CSpawnManager::Get()._SpawnNodeList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info._cFodderFaction == _cFaction) {
            pNode->info._iAttritionAmount = _iAttritionAmount;
            pNode->info.SetAttritionDelay(_fAttritionDelay);
        }
    }
    return false;
}

void CChangeReserves::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
    else if (!str::CompareNoCase("Set", sToken))
        _bSet = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Value", sToken))
        _iValue = GetInt(buf);
    else if (!str::CompareNoCase("AttritionAmount", sToken))
        _iAttritionAmount = GetInt(buf);
    else if (!str::CompareNoCase("AttritionDelay", sToken))
        _fAttritionDelay = GetFloat(buf);
}

CScriptAction *CChangeReserves::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CChangeReserves::GetDebugName() const {
    return "CChangeReserves";
}

}  // namespace fswth
