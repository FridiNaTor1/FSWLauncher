#include "fswth/script/behaviors/CCreateExplosiveTarget.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CExplosiveTarget.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateExplosiveTarget> g_CCreateExplosiveTarget("[CCreateExplosiveTargetDescriptor]");

CCreateExplosiveTarget::CCreateExplosiveTarget() {
    _cPosLocator = CRC();
    _cViewArea = CRC();
    _cCursorArea = CRC();
    _cPlantCinematic = CRC();
    _cOwner = CRC();
    _cTargetActiveTrig = CRC();
    _bUseReportMenu = false;
    _bUseTimer = false;
    _bCanDisarm = false;
    _fTimer = 0.0f;
    _iDetonationsReq = 1;
    _cTargetDestroyedTrig = CRC();
    _cDetonateMsg = CRC();
    _pTarget = nullptr;
    _cPlantedMsg = CRC();
    _bRunToPos = false;
    _bDepleteInventory = true;
}

CCreateExplosiveTarget::~CCreateExplosiveTarget() {}

void CCreateExplosiveTarget::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return;
    if (_pTarget && bActivated)
        _pTarget->Activate();
}

void CCreateExplosiveTarget::PostParse() {
    _pTarget = CScriptManager::Get()._pMPGameManager->CreateExplosiveTarget();
    _pTarget->_cName = id;
    if (const CLocator *pLocator = CScriptManager::Get().GetLocator(_cPosLocator))
        _pTarget->SetPosition(pLocator->_position);
    _pTarget->SetData(_iDetonationsReq, _bUseTimer, _fTimer, _cOwner, _cPlantCinematic, CRC(), _cTargetActiveTrig,
            _bDepleteInventory, _cCursorArea, _cViewArea, _bCanDisarm, _cTargetDestroyedTrig, _cDetonateMsg, _cPlantedMsg,
            _bRunToPos);
    _pTarget->Deactivate();
}

void CCreateExplosiveTarget::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Position", sToken))
        _cPosLocator = GetCRC(buf);
    else if (!str::CompareNoCase("CursorArea", sToken))
        _cCursorArea = GetCRC(buf);
    else if (!str::CompareNoCase("ViewArea", sToken))
        _cViewArea = GetCRC(buf);
    else if (!str::CompareNoCase("PlantCinematic", sToken))
        _cPlantCinematic = GetCRC(buf);
    else if (!str::CompareNoCase("Owner", sToken))
        _cOwner = GetCRC(buf);
    else if (!str::CompareNoCase("TargetActive", sToken))
        _cTargetActiveTrig = GetCRC(buf);
    else if (!str::CompareNoCase("UseReportMenuDetonation", sToken))
        _bUseReportMenu = GetInt(buf) == 1;
    else if (!str::CompareNoCase("UseDetonationTimer", sToken))
        _bUseTimer = GetInt(buf) == 1;
    else if (!str::CompareNoCase("DetonationTimer", sToken))
        _fTimer = GetFloat(buf);
    else if (!str::CompareNoCase("DetonationsRequired", sToken))
        _iDetonationsReq = GetInt(buf);
    else if (!str::CompareNoCase("CanDisarm", sToken))
        _bCanDisarm = GetInt(buf) == 1;
    else if (!str::CompareNoCase("RunToPos", sToken))
        _bRunToPos = GetInt(buf) == 1;
    else if (!str::CompareNoCase("TargetDestroyed", sToken))
        _cTargetDestroyedTrig = GetCRC(buf);
    else if (!str::CompareNoCase("ReportMenuName", sToken))
        _cDetonateMsg = GetCRC(buf);
    else if (!str::CompareNoCase("PlantedMsg", sToken))
        _cPlantedMsg = GetCRC(buf);
    else if (!str::CompareNoCase("DepleteInventory", sToken))
        _bDepleteInventory = GetInt(buf) == 1;
}

CScriptAction *CCreateExplosiveTarget::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateExplosiveTarget::GetDebugName() const {
    return "CCreateExplosiveTarget";
}

}  // namespace fswth
