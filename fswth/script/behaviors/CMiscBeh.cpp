#include "fswth/script/behaviors/CMiscBeh.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/main/Settings.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/spawning/CSpawnManager.h"

#include <cmath>
#include <cstdlib>

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CMiscBeh> g_CMiscBeh("[CSetSpawnCountLimitDescriptor]");

CMiscBeh::CMiscBeh() {
    _iSpawnCountLimit = 0;
}

bool CMiscBeh::Setup() {
    if (_iSpawnCountLimit > 0 && _iSpawnCountLimit <= 20)
        CSpawnManager::Get()._fMaxEntityCost = static_cast<float>(_iSpawnCountLimit);
    return false;
}

void CMiscBeh::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Code", sToken)) {
        const int iCode = std::atoi(GetString(buf)) - static_cast<int>(CSettings::_pSettings->_currentLevel.crc % 10000);
        // The root of a negative number is 0 as a whole number in the original
        _iSpawnCountLimit = iCode > 0 ? static_cast<int>(std::sqrt(static_cast<float>(iCode))) : 0;
    }
}

CScriptAction *CMiscBeh::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CMiscBeh::GetDebugName() const {
    return "CMiscBeh";
}

}  // namespace fswth
