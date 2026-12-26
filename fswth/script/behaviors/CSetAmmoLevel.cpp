#include "fswth/script/behaviors/CSetAmmoLevel.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroUtils.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

static int Changed(int iCount, float fValue, bool bMultiply) {
    return static_cast<int>(bMultiply ? static_cast<float>(iCount) * fValue : static_cast<float>(iCount) + fValue);
}

[[maybe_unused]] static CBehaviorFactoryT<CSetAmmoLevel> g_CSetAmmoLevel("[CSetAmmoLevelDescriptor]");

CSetAmmoLevel::CSetAmmoLevel() {
    // Unset in the original
    _fPrimaryValue = 0.0f;
    _fSecondaryValue = 0.0f;
    _fFragValue = 0.0f;
    _fSmokeValue = 0.0f;
    _bMultiply = false;
    _bChangePrimary = false;
    _bChangeSecondary = false;
    _bChangeFrag = false;
    _bChangeSmoke = false;
}

bool CSetAmmoLevel::Setup() {
    return true;
}

void CSetAmmoLevel::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    for (auto *pNode = CGroupManager::Get().GetGroupDefinition(_cGroup)->_coreList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->_eType == CCore::CT_SOLDIER)
            SetAmmo(pNode->info);
    }
}

void CSetAmmoLevel::SetAmmo(CCore *pCore) {
    if (pCore->_eType != CCore::CT_SOLDIER)
        return;
    CSoldierCore *pSoldierCore = static_cast<CSoldierCore *>(pCore);
    CInventoryData inventory = pSoldierCore->GetInventoryData();
    if (_bChangePrimary)
        inventory._iPriAmmo = Changed(inventory._iPriAmmo, _fPrimaryValue, _bMultiply);
    if (_bChangeSecondary)
        inventory._iSecAmmo = Changed(inventory._iSecAmmo, _fSecondaryValue, _bMultiply);
    if (_bChangeFrag)
        inventory._iFragGrenades = Changed(inventory._iFragGrenades, _fFragValue, _bMultiply);
    if (_bChangeSmoke)
        inventory._iSmokeGrenades = Changed(inventory._iSmokeGrenades, _fSmokeValue, _bMultiply);
    pSoldierCore->SetInventoryData(inventory);
}

void CSetAmmoLevel::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Group", sToken))
        _cGroup = GetCRC(buf);
    else if (!str::CompareNoCase("Multiply", sToken))
        _bMultiply = GetCRC(buf) == CRC("MULTIPLY");
    else if (stristr(sToken, "ChangePrimary"))
        _bChangePrimary = GetInt(buf) == 1;
    else if (stristr(sToken, "Primary"))
        _fPrimaryValue = GetFloat(buf);
    else if (stristr(sToken, "ChangeSecondary"))
        _bChangeSecondary = GetInt(buf) == 1;
    else if (stristr(sToken, "Secondary"))
        _fSecondaryValue = GetFloat(buf);
    else if (stristr(sToken, "ChangeFrag"))
        _bChangeFrag = GetInt(buf) == 1;
    else if (stristr(sToken, "Frag"))
        _fFragValue = GetFloat(buf);
    else if (stristr(sToken, "ChangeSmoke"))
        _bChangeSmoke = GetInt(buf) == 1;
    else if (stristr(sToken, "Smoke"))
        _fSmokeValue = GetFloat(buf);
}

CScriptAction *CSetAmmoLevel::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetAmmoLevel::GetDebugName() const {
    return "CSetAmmoLevel";
}

}  // namespace fswth
