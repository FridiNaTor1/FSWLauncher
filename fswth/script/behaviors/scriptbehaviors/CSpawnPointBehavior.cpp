#include "fswth/script/behaviors/scriptbehaviors/CSpawnPointBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSpawnPointBehavior> g_CSpawnPointBehavior("[CSpawnPointBehaviorDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CSpawnPointBehavior>(&CSpawnPointBehavior::OnStart,
        CRC("CSpawnPointBehavior::OnStart"));

CSpawnPointBehavior::CSpawnPointBehavior() {
    // Unset in the original
    _bSpawnPointEnabled = false;
    _bRemoveAllTeams = false;
    _bAddTeams = false;
    _bUseTrigger = false;
}

bool CSpawnPointBehavior::OnStart() {
    return false;
}

void CSpawnPointBehavior::OnActivate(bool Activated) {
    Setup();
    if (!_bUseTrigger) {
        OnStart();
        return;
    }
    _tActivate = SetupTriggerFromParsed(_TriggerList, _BooleanList, nullptr);
    CreateScriptAction(this, crcOnStart, _tActivate, 0.0f);
}

void CSpawnPointBehavior::ParseLine(const char *token, char *buf) {}

CScriptAction *CSpawnPointBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CSpawnPointBehavior::Setup() {}

}  // namespace fswth
