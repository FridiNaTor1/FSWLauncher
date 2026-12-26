#include "fswth/script/behaviors/civilianbehaviors/CCivOpforSpy.h"

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CLocatorTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCivOpforSpy> g_CCivOpforSpy("[CCivOpforSpyDescriptor]");
[[maybe_unused]] static CRC crcOnSeeEnemy = RegisterScriptAction<CCivOpforSpy>(&CCivOpforSpy::OnSeeEnemy,
        CRC("CCivOpforSpy::OnSeeEnemy"));
[[maybe_unused]] static CRC crcOnArrived = RegisterScriptAction<CCivOpforSpy>(&CCivOpforSpy::OnArrived,
        CRC("CCivOpforSpy::OnArrived"));

CCivOpforSpy::CCivOpforSpy() {
    _crcUnit[0] = 0;
    _crcUnit[1] = 0;
    _crcUnit[2] = 0;
    _crcUnit[3] = 0;
    _crcLocation = CRC();
    // Unset in the original
    _bUseTriggerList = false;
}

void CCivOpforSpy::OnActivate(bool Activated) {
    Setup();
    EntityID Civilians[4];
    int CivilianCount = 0;
    for (int i = 0; i < 4; i++) {
        const EntityID id = CHumanScript::FindEntityIDByCRC(_crcUnit[i]);
        if (id.IsValid())
            Civilians[CivilianCount++] = id;
    }
    _Spy = Civilians[CRandomManager::Get()._missionRand.GetRand(CivilianCount)];
}

bool CCivOpforSpy::OnSeeEnemy() {
    CScript *pScript = CScript::FindScript(_Spy);
    CHumanScript *pSpy = dynamic_cast<CHumanScript *>(pScript);
    if (!pSpy || !pSpy->GetCivilianScript())
        return false;
    CLocator *pLocator = CScriptManager::Get().GetLocator(_crcLocation);
    pSpy->MoveAndPath(pLocator, -1.0f, MOVE_RUN, IDLE_STD, false);
    // The lookup of the spy ends as a flag: 1 when the spy is there, 0 when not.
    const unsigned lFlags = _Spy.IsValid() && _Spy.GetZeroID()._ID != 0 ? 1 : 0;
    CreateScriptAction(this, crcOnArrived, CLocatorTrigger::CreateTrigger(pLocator, lFlags, 1.0f), 0.0f);
    return false;
}

bool CCivOpforSpy::OnArrived() {
    return false;
}

void CCivOpforSpy::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_LOAD && IsActive())
        Setup();
}

void CCivOpforSpy::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("UseTriggerList", sToken))
        _bUseTriggerList = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("Unit1", sToken))
        _crcUnit[0] = GetCRC(buf);
    else if (!str::CompareNoCase("Unit2", sToken))
        _crcUnit[1] = GetCRC(buf);
    else if (!str::CompareNoCase("Unit3", sToken))
        _crcUnit[2] = GetCRC(buf);
    else if (!str::CompareNoCase("Unit4", sToken))
        _crcUnit[3] = GetCRC(buf);
    else if (!str::CompareNoCase("Location", sToken))
        _crcLocation = GetCRC(buf);
}

CScriptAction *CCivOpforSpy::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

void CCivOpforSpy::Setup() {}

}  // namespace fswth
