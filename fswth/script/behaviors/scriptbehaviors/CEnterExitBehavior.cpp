#include "fswth/script/behaviors/scriptbehaviors/CEnterExitBehavior.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/cinematics/eventcinematics/CVehicleEnterExitCinematic.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroUtils.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

int CEnterExitBehavior::_MaxCID = 65536;
[[maybe_unused]] static CBehaviorFactoryT<CEnterExitBehavior> g_CEnterExitBehavior("[CEnterExitBehaviorDescriptor]");

CEnterExitBehavior::CEnterExitBehavior() {
    _CID = -1;
    _cUnitName = CRC();
    _cRide = CRC();
    _sLocator[0] = 0;
    _bWalk = false;
    _bCursorBox = false;
    _cCursorBox = CRC();
    _pCursorBox = nullptr;
    _bGunner = false;
    _bEnterInstant = false;
    _cFinishedTrigger = CRC();
    _EnterExitSetupFailedHandler.Init(*this);
}

CEnterExitBehavior::~CEnterExitBehavior() {
    if (_pCursorBox) {
        MovementCursor().RemoveCinemaTrigger(_pCursorBox);
        _pCursorBox->RemPassiveRef();
    }
}

void CEnterExitBehavior::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    if (!_bCursorBox) {
        MoveAndPlayCinematic();
        return;
    }
    _CID = GetCID();
    const CTrigger tBox = CScriptManager::Get().CreateTrigger(_cCursorBox);
    _pCursorBox = static_cast<CBoxTrigger *>(tBox.GetExpression());
    if (_pCursorBox) {
        _pCursorBox->AddPassiveRef();
        MovementCursor().AddCinemaTrigger(_pCursorBox, _CID);
    }
}

void CEnterExitBehavior::MoveAndPlayCinematic() {
    CAITeam *pTeam = nullptr;
    CCore *pCore = CSpawnManager::Get().GetCore(_cUnitName);
    if (pCore) {
        CAISoldier *pSoldier = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || !pSoldier->GetTeam()) {
            // Not in the level now: his last team goes.
            if (pCore->_LastRootTeam)
                pTeam = pCore->_LastRootTeam.operator->();
            pCore = nullptr;
        }
    }
    const TMovePosture posture = static_cast<TMovePosture>(!_bWalk);
    if (stristr(_sLocator, "WHOLE_TEAM")) {
        CRC crcTeam = _cUnitName;
        if (pCore)
            crcTeam = pCore->_pActor->GetSoldierPtr()->GetTeam()->GetRoot()->_Label;
        if (pTeam)
            crcTeam = pTeam->_Label;
        delete CVehicleEnterExitCinematic::CreateAndPlay(crcTeam, _cRide,
                !str::CompareNoCase(_sLocator, "WHOLE_TEAM_ENTER"), posture, _cFinishedTrigger, _bGunner, _bEnterInstant);
    } else if (pCore) {
        CVehicleEnterExitCinematic::CreateAndPlay(pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr, _cRide,
                CRC(_sLocator), posture, _cFinishedTrigger, CRC(), _bEnterInstant);
    }
}

ZeroMsgHandlerResult CEnterExitBehavior::HandleMsg(MActionSetupFailed &Msg, const ZeroMsgInfo &) {
    if (Msg._CID != _CID)
        return PROCESSED_MSGRES;
    const CCore *pLeader = CAIManager::Get().GetTeamByCRC(Msg._Team, false)->_pLeaderAI;
    if (const CAISoldier *pSoldier = pLeader && pLeader->_pActor ? pLeader->_pActor->GetSoldierPtr() : nullptr)
        _cUnitName = pSoldier->_pCore->_cCoreName;
    MoveAndPlayCinematic();
    MovementCursor().RemoveCinemaTrigger(_pCursorBox);
    _pCursorBox->RemPassiveRef();
    _pCursorBox = nullptr;
    return PROCESSED_MSGRES;
}

void CEnterExitBehavior::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pCursorBox);
    } else if (pass == LSP_LINK_LOAD) {
        _pCursorBox = static_cast<CBoxTrigger *>(LoadPtr(pStream));
    } else if (pass == LSP_LOAD && _pCursorBox) {
        _pCursorBox->AddPassiveRef();
        MovementCursor().AddCinemaTrigger(_pCursorBox, _CID);
    }
}

void CEnterExitBehavior::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase(sToken, "Unit"))
        _cUnitName = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "Vehicle"))
        _cRide = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "Locator"))
        str::Copy(_sLocator, GetString(buf), sizeof _sLocator);
    else if (!str::CompareNoCase(sToken, "WalkToVehicle"))
        _bWalk = GetInt(buf) != 0;
    else if (!str::CompareNoCase(sToken, "UseCursorBox"))
        _bCursorBox = GetInt(buf) != 0;
    else if (!str::CompareNoCase(sToken, "CursorBox"))
        _cCursorBox = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "FinishedTrigger"))
        _cFinishedTrigger = GetCRC(buf);
    else if (!str::CompareNoCase(sToken, "WholeTeamGunner"))
        _bGunner = GetInt(buf) != 0;
    else if (!str::CompareNoCase(sToken, "EnterInstant"))
        _bEnterInstant = GetInt(buf) != 0;
}

CScriptAction *CEnterExitBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool CEnterExitBehavior::OnStart() {
    MoveAndPlayCinematic();
    return false;
}

void CEnterExitBehavior::Cleanup() {
    _MaxCID = 0x10000;
}

int CEnterExitBehavior::GetCID() {
    return _MaxCID++;
}

const char *CEnterExitBehavior::GetDebugName() const {
    return "CEnterExitBehavior";
}

}  // namespace fswth
