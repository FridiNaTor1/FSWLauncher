#include "fswth/script/behaviors/vehicle_behaviors/CVehPlaybackStream.h"

#include <cstdio>
#include <cstring>
#include <string>

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/cinematics/eventcinematics/CVehicleEnterExitCinematic.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBusyTrigger.h"
#include "fswth/script/triggers/CHumveeEnterTrigger.h"
#include "fswth/script/triggers/CM923ExitTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CVehicleStreamTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCivilianCore.h"

namespace fswth {

static CVehicle *VehicleOf(const CCore *pCore) {
    CAIVehicle *pAI = pCore->_pActor ? pCore->_pActor->GetVehiclePtr() : nullptr;
    return pAI ? pAI->GetVehicle() : nullptr;
}

static CAISoldier *SoldierOf(const CCore *pCore) {
    return pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

static CHuman *HumanOf(const CCore *pCore) {
    const CAISoldier *pAI = SoldierOf(pCore);
    return pAI ? pAI->_pSoldier : nullptr;
}

[[maybe_unused]] static CBehaviorFactoryT<CVehPlaybackStream> g_CVehPlaybackStream("[CVehPlaybackStreamDescriptor]");
[[maybe_unused]] static CRC crcOnLoadMedic = RegisterScriptAction<CVehPlaybackStream>(&CVehPlaybackStream::OnLoadMedic, CRC("CVehPlaybackStream::OnLoadMedic"));
[[maybe_unused]] static CRC crcOnMove = RegisterScriptAction<CVehPlaybackStream>(&CVehPlaybackStream::OnMove,
        CRC("CVehPlaybackStream::OnMove"));
[[maybe_unused]] static CRC crcOnUnLoadMedic = RegisterScriptAction<CVehPlaybackStream>(&CVehPlaybackStream::OnUnLoadMedic, CRC("CVehPlaybackStream::OnUnLoadMedic"));
[[maybe_unused]] static CRC crcOnMoveMedic = RegisterScriptAction<CVehPlaybackStream>(&CVehPlaybackStream::OnMoveMedic, CRC("CVehPlaybackStream::OnMoveMedic"));
[[maybe_unused]] static CRC crcOnFinish = RegisterScriptAction<CVehPlaybackStream>(&CVehPlaybackStream::OnFinish,
        CRC("CVehPlaybackStream::OnFinish"));

CVehPlaybackStream::CVehPlaybackStream() {
    std::strcpy(_sStream, "none");
    _bChange = false;
    _cNewScript = CRC();
    _cManualTrigger = CRC();
    _bEngineSound = true;
    _bInvincible = false;
    _casevacID = -1;
}

bool CVehPlaybackStream::Setup() {
    _pCore = CSpawnManager::Get().GetCore(_cUnitName);
    return true;
}

void CVehPlaybackStream::OnActivate(bool bActivated) {
    CBehaviorVehicle::OnActivate(bActivated);
    Move();
    _tStreamActive = CVehicleStreamTrigger::CreateTrigger(_pCore);
    CreateScriptAction(this, crcOnFinish, !_tStreamActive, 0.0f);
}

bool CVehPlaybackStream::OnLoadMedic() {
    CCASEVAC *pCASEVAC = CCASEVACManager::Get().GetCasevac(_casevacID);
    if (!pCASEVAC) {
        Move();
        _tStreamActive = CVehicleStreamTrigger::CreateTrigger(_pCore);
        CreateScriptAction(this, crcOnFinish, !_tStreamActive, 0.0f);
        return false;
    }
    pCASEVAC->_bEnabled = false;
    if (pCASEVAC->_pMedic)
        static_cast<CCivilianCore *>(pCASEVAC->_pMedic)->AssignCASEVAC(-1, nullptr, nullptr);
    CAISoldier *pMedic = nullptr;
    if (pCASEVAC->_pMedic) {
        CHumanScript *pScript = pCASEVAC->_pMedic->GetHumanScript();
        pScript->SetController(CEntityScript::CONTROLLER_SCRIPT);
        if (pScript->_pActor)
            pMedic = pScript->_pActor->GetSoldierPtr();
    }
    CVehicleEnterExitCinematic::CreateAndPlay(pMedic, _pCore->_cCoreName, CRC("med_passenger_getin_locator"), MOVE_WLK,
            CRC("<None>"), CRC(), false);
    const CTrigger tEntered = CHumveeEnterTrigger::CreateTrigger(HumanOf(pCASEVAC->_pMedic), false);
    CreateScriptAction(this, crcOnMove, CCondition(tEntered), 0.0f);
    return false;
}

bool CVehPlaybackStream::OnMove() {
    Move();
    _tStreamActive = CVehicleStreamTrigger::CreateTrigger(_pCore);
    CreateScriptAction(this, crcOnUnLoadMedic, !_tStreamActive, 0.0f);
    return false;
}

bool CVehPlaybackStream::OnUnLoadMedic() {
    CCASEVAC *pCASEVAC = CCASEVACManager::Get().GetCasevac(_casevacID);
    if (!pCASEVAC) {
        OnFinish();
        return false;
    }
    CVehicleEnterExitCinematic::CreateAndPlay(pCASEVAC->_pMedic ? SoldierOf(pCASEVAC->_pMedic) : nullptr,
            _pCore->_cCoreName, CRC("med_passenger_getout_locator"), MOVE_WLK, CRC("<None>"), CRC(), false);
    const CTrigger tExited = CM923ExitTrigger::CreateTrigger(HumanOf(pCASEVAC->_pMedic));
    CreateScriptAction(this, crcOnMoveMedic, CCondition(tExited), 0.0f);
    return false;
}

bool CVehPlaybackStream::OnMoveMedic() {
    CCASEVAC *pCASEVAC = CCASEVACManager::Get().GetCasevac(_casevacID);
    if (!pCASEVAC) {
        OnFinish();
        return false;
    }
    CAISoldier *pMedic = SoldierOf(pCASEVAC->_pMedic);
    if (pMedic->IsBusy())
        return true;
    // Behind the truck, looking away from it.
    const ZeroVector3 front = VehicleOf(_pCore)->_WorldMtx.front___;
    const ZeroVector3 at = pMedic->GetWorldPos();
    const ZeroVector3 kPos(front.x * -5.0f + at.x, at.y + front.y * -5.0f, at.z + front.z * -5.0f);
    const ZeroVector3 kFacing(0.0f - front.x, 0.0f, 0.0f - front.z);
    CAISoldierPathActionSetup setup(*pMedic, kPos, kFacing, MOVE_WLK, IDLE_STD, false, nullptr, nullptr, false, false,
            false, false, false, false, nullptr, 0.0f);
    CAIActionHandle actionH = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pMedic->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
    CTrigger tBusy = CBusyTrigger::CreateTrigger(pCASEVAC->_pMedic, true);
    CreateScriptAction(this, crcOnFinish, !tBusy, 0.0f);
    return false;
}

bool CVehPlaybackStream::OnDown() {
    OnFinish();
    Kill();
    return false;
}

bool CVehPlaybackStream::OnFinish() {
    CCASEVAC *pCASEVAC = _casevacID >= 0 ? CCASEVACManager::Get().GetCasevac(_casevacID) : nullptr;
    if (pCASEVAC) {
        // The medics' place goes where the vehicle stopped: behind a truck, at the middle of anything else.
        const CVehicle *pVehicle = VehicleOf(_pCore);
        ZeroVector3 pos = pVehicle->_WorldMtx.posit___;
        const CRC crcMesh = pVehicle->_crcMesh;
        if (crcMesh != CRC("GB_prp_casevacsupply_01") &&
                (crcMesh == CRC("VH_drv_M923med_01") || crcMesh == CRC("VH_drv_M923med_02") ||
                        crcMesh == CRC("VH_drv_M923med_03"))) {
            const ZeroVector3 front = pVehicle->_WorldMtx.front___;
            const float fDist = -5.0f - pCASEVAC->_fRadius;
            pos.x = front.x * fDist + pos.x;
            pos.z = pos.z + front.z * fDist;
        }
        pos.y = 0.0f;
        pCASEVAC->_Position = pos;
        pCASEVAC->_bEnabled = true;
        if (pCASEVAC->_pMedic) {
            static_cast<CCivilianCore *>(pCASEVAC->_pMedic)->AssignCASEVAC(pCASEVAC->_id, nullptr, nullptr);
            if (pCASEVAC->_pMedic->_pScript)
                pCASEVAC->_pMedic->GetHumanScript()->SetController(CEntityScript::CONTROLLER_COMPUTER);
        }
    }
    const CScript *pNewScript = CScriptManager::Get().GetScript(_cNewScript);
    if (pNewScript && _bChange)
        ChangeBehavior(pNewScript->_ID);
    CManualTrigger::SetManualTrigger(_cManualTrigger, true, CRC());
    if (_bInvincible) {
        if (CVehicle *pVehicle = VehicleOf(_pCore))
            pVehicle->_bInvincible = false;
    }
    return false;
}

void CVehPlaybackStream::Move() {
    if (_bInvincible) {
        if (CVehicle *pVehicle = VehicleOf(_pCore))
            pVehicle->_bInvincible = true;
    }
    CVehicle::StreamPlayback(_pCore->_cCoreName, _sStream, false, _bEngineSound);
}

void CVehPlaybackStream::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Unit", sToken))
        _cUnitName = GetCRC(buf);
    if (!str::CompareNoCase("PlaybackStream", sToken)) {
        const std::string sStream = GetString(buf);
        const bool bHasEnding = sStream.find(".stream") != std::string::npos;
        std::snprintf(_sStream, sizeof(_sStream), "%s%s", sStream.c_str(), bHasEnding ? "" : ".stream");
    }
    if (!str::CompareNoCase("ChangeAtEnd", sToken))
        _bChange = GetInt(buf) == 1;
    if (!str::CompareNoCase("NewScript", sToken))
        _cNewScript = GetCRC(buf);
    if (!str::CompareNoCase("Manual", sToken))
        _cManualTrigger = GetCRC(buf);
    if (!str::CompareNoCase("EngineSound", sToken))
        _bEngineSound = GetInt(buf) == 1;
    if (!str::CompareNoCase("Invincible", sToken))
        _bInvincible = GetInt(buf) == 1;
}

CScriptAction *CVehPlaybackStream::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
