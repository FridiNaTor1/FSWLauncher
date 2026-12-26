#include "fswth/script/triggers/CCameraFocusTrigger.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

const CRC CCameraFocusTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCameraFocusTrigger::CreateInstance,
        "CCameraFocusTrigger");

CTrigger CCameraFocusTrigger::CreateTrigger(CRC teamID) {
    return CTrigger(new CCameraFocusTrigger(CAIManager::Get()._teamHandleManager.FindAITeam(teamID)));
}

CCameraFocusTrigger::CCameraFocusTrigger(CAITeamHandle hTeam) : CTriggerExpression(true), _hTeam(hTeam) {}

void CCameraFocusTrigger::Clear() {
    _hTeam._hID._iID = 0;
}

bool CCameraFocusTrigger::Update(float fDelta) {
    const CAITeam *pTeam = CAIManager::Get()._teamHandleManager.FindAITeam(_hTeam);
    return player_view::Any([&](const player_view::View &view) { return view.GetTeam() == pTeam; });
}

void CCameraFocusTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE)
        _hTeam.Save(pStream);
    else if (pass == LSP_LINK_LOAD)
        _hTeam.Load(pStream);
}

uint32_t CCameraFocusTrigger::HashState() const {
    CAITeam *pTeam = CAIManager::Get()._teamHandleManager.FindAITeam(_hTeam);
    return CExpression::HashState() ^ (pTeam ? pTeam->HashState() : 0);
}

CCameraFocusTrigger::CCameraFocusTrigger() : CTriggerExpression(true), _hTeam() {}  // inlined

CExpression *CCameraFocusTrigger::CreateInstance(CBitStream *pStream) {
    return new CCameraFocusTrigger();
}

CRC CCameraFocusTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCameraFocusTrigger::GetDebugName() const {
    return "CCameraFocusTrigger";
}

}  // namespace fswth
