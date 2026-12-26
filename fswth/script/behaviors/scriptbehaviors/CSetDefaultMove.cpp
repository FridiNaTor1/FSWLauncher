#include "fswth/script/behaviors/scriptbehaviors/CSetDefaultMove.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSetDefaultMove> g_CSetDefaultMove("[CSetDefaultMoveDescriptor]");

CSetDefaultMove::CSetDefaultMove() {
    _bMoveTight = true;
    _bDeactivate = true;
}

void CSetDefaultMove::OnActivate(bool Activated) {
    if (CFaction *pFaction = CFactionManager::Get().GetFaction(_cFaction))
        pFaction->_bMoveHotDefault = Activated ? !_bMoveTight : _bMoveTight;
    if (Activated)
        Finished();
}

void CSetDefaultMove::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
    else if (!str::CompareNoCase("MoveTight", sToken))
        _bMoveTight = GetInt(buf) == 1;
}

CScriptAction *CSetDefaultMove::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
