#include "fswth/script/behaviors/scriptbehaviors/CCinematicSpace.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCinematicSpace> g_CCinematicSpace("[CCinematicSpaceDescriptor]");
[[maybe_unused]] static CRC crcOnEndSpace = RegisterScriptAction<CCinematicSpace>(&CCinematicSpace::OnEndSpace,
        CRC("CCinematicSpace::OnEndSpace"));
[[maybe_unused]] static CRC crcOnUpdate = RegisterScriptAction<CCinematicSpace>(&CCinematicSpace::OnUpdate,
        CRC("CCinematicSpace::OnUpdate"));

CCinematicSpace::CCinematicSpace() {}

void CCinematicSpace::OnActivate(bool) {
    CreateScriptAction(this, crcOnEndSpace, CScriptManager::Get().CreateTrigger(_cKillTrigger), 0.0f);
    _tBox = CScriptManager::Get().CreateTrigger(_cCinematicBox);
    CreateScriptAction(this, crcOnUpdate, _tBox || CManualTrigger::CreateTrigger(true, true, CRC()), 0.0f);
}

bool CCinematicSpace::OnUpdate() {
    // Who comes into the box stays under the cinematic's rules until somebody leaves it.
    for (auto *node = _tBox.GetCoreList().GetFirst(); node; node = node->next) {
        if (_CoreList.Find(node->info))
            continue;
        _CoreList.Append(node->info);
        CAISoldier *pSoldier = node->info->_pActor ? node->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        pSoldier->_bAllowBoredom = false;
        pSoldier->_bAllowBaseVO = false;
        pSoldier->_bAllowAtEaseChange = false;
        CCinematicManager::Get().SetInCinematicSpace(pSoldier, true);
    }
    if (_tBox.GetCoreList().GetCount() >= _CoreList.GetCount())
        return true;
    KillAllScriptActions(this);
    OnEndSpace();
    return false;
}

bool CCinematicSpace::OnEndSpace() {
    for (auto *node = _CoreList.GetFirst(); node; node = node->next) {
        CAISoldier *pSoldier = node->info->_pActor ? node->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier)
            continue;
        pSoldier->_bAllowBoredom = true;
        pSoldier->_bAllowBaseVO = true;
        pSoldier->_bAllowAtEaseChange = true;
        CCinematicManager::Get().SetInCinematicSpace(pSoldier, false);
        pSoldier->_Scanner._pTrackObject = nullptr;
    }
    return false;
}

void CCinematicSpace::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("CinematicBox", sToken))
        _cCinematicBox = GetCRC(buf);
    else if (!str::CompareNoCase("KillTrigger", sToken))
        _cKillTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("EndTrigger", sToken))
        _cEndTrigger = GetCRC(buf);
}

void CCinematicSpace::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    LoadSave_PtrList(_CoreList, pStream, pass);
}

CScriptAction *CCinematicSpace::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCinematicSpace::GetDebugName() const {
    return "CCinematicSpace";
}

}  // namespace fswth
