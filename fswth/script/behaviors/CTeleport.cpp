#include "fswth/script/behaviors/CTeleport.h"

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CTeleport> g_CTeleport("[CTeleportDescriptor]");
[[maybe_unused]] static CRC crcOnTeleport = RegisterScriptAction<CTeleport>(&CTeleport::OnTeleport,
        CRC("CTeleport::OnTeleport"));
[[maybe_unused]] static CRC crcOnChange = RegisterScriptAction<CTeleport>(&CTeleport::OnChange,
        CRC("CTeleport::OnChange"));

CTeleport::CTeleport() {
    _pPoint = nullptr;
    _cPointName = CRC();
    _cNewScript = CRC();
}

bool CTeleport::Setup() {
    _pPoint = CScriptManager::Get().GetLocator(_cPointName);
    if (!_pPoint)
        return false;
    if (const CScript *pScript = CScriptManager::Get().GetScript(_cNewScript))
        _NewScript = pScript->_ID;
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return true;
}

void CTeleport::OnActivate(bool bActivated) {
    CNPCBehavior::OnActivate(bActivated);
    if (_pCore && _pCore->GetHumanScript())
        _bInvincible = _pCore->GetHumanScript()->GetInvincibility();
    Setup();
    if (_pCore) {
        _tIsBusy = CBusyTrigger::CreateTrigger(_pCore, true);
        CreateScriptAction(this, crcOnTeleport, !_tIsBusy, 0.0f);
    }
}

bool CTeleport::OnTeleport() {
    if (_pPoint && _pCore && _pCore->_pActor && _pCore->_pActor->GetSoldierPtr() &&
            !_pCore->_pActor->GetSoldierPtr()->IsOut()) {
        const ZeroVector3 facing = _pPoint->_direction;
        _pCore->GetHumanScript()->SetPosition(_pPoint->_position, 0.0f, IDLE_STD);
        _pCore->GetHumanScript()->SetInitialOrientation(facing);
    }
    CreateScriptAction(this, crcOnChange, !_tIsBusy, 0.0f);
    return false;
}

bool CTeleport::OnChange() {
    ChangeBehavior(_NewScript);
    return false;
}

void CTeleport::ParseLine(const char *sToken, char *buf) {
    CNPCBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("PointName", sToken))
        _cPointName = GetCRC(buf);
    else if (!str::CompareNoCase("Script", sToken))
        _cNewScript = GetCRC(buf);
}

CScriptAction *CTeleport::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
