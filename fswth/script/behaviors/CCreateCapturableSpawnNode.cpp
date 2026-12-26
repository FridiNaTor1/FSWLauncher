#include "fswth/script/behaviors/CCreateCapturableSpawnNode.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CCapturableSpawnNode.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateCapturableSpawnNode> g_CCreateCapturableSpawnNode("[CCreateCapturableSpawnNodeDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CCreateCapturableSpawnNode>(&CCreateCapturableSpawnNode::OnStart, CRC("CCreateCapturableSpawnNode::OnStart"));

CCreateCapturableSpawnNode::CCreateCapturableSpawnNode() {
    _cGroupName = CRC();
    _cInitialOwner = CRC();
    _bCASEVAC = false;
    _cCaptureArea = CRC();
    _cSpawnNode = CRC();
    _bDespawn = false;
    _iAttritionAmount = 0;
    _iChangeOnCap = 0;
    _iChangeOnLoss = 0;
    _iInitialReserves = 0;
    _bRecruitCenter = false;
    _bCapturable = false;
    _bDestructible = false;
    _bScoreZone = false;
    _fAttritionDelay = 0.0f;
    _bDespawnOnScore = true;
    _cProp = CRC();
    _cNodeDestroyedTrig = CRC();
    _cNodeCapturedTrig = CRC();
    _bAlwaysOnMap = false;
    // Unset in the original
    _bShowScoreZoneObjective = false;
}

bool CCreateCapturableSpawnNode::Setup() {
    return true;
}

void CCreateCapturableSpawnNode::OnActivate(bool bActivated) {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if ((!_bEasy && difficulty == DIFFICULTY_EASY) ||
            (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON)))
        return;
    if (bActivated)
        OnStart();
}

bool CCreateCapturableSpawnNode::OnStart() {
    CSpawnNode *pNode = CSpawnManager::Get().FindSpawnNode(_cSpawnNode);
    pNode->_bUsed = true;
    pNode->SetCubbyHole(true);
    pNode->SetDestructible(_bDestructible);
    pNode->_bCapturable = _bCapturable;
    pNode->_bCASEVAC = _bCASEVAC;
    pNode->_bManualDespawn = _bDespawn;
    pNode->SetCaptureArea(_cCaptureArea);
    pNode->_pCaptureGroupDef = CGroupManager::Get().GetGroupDefinition(_cGroupName);
    pNode->_iAttritionAmount = _iAttritionAmount;
    pNode->SetAttritionDelay(_fAttritionDelay);
    pNode->_iChangeOnCap = _iChangeOnCap;
    pNode->_iChangeOnLoss = _iChangeOnLoss;
    pNode->SetInitialReserves(_iInitialReserves);
    pNode->SetOwnerFaction(_cInitialOwner);
    pNode->_bScoreZone = _bScoreZone;
    pNode->SetScoreZoneObjectiveData(_bShowScoreZoneObjective, _cScoreZoneObjectiveMsg, _bDespawnOnScore);
    pNode->SetOwnershipProp(_cProp);
    pNode->_cNodeDestroyedTrigger = _cNodeDestroyedTrig;
    pNode->_cNodeCapturedTrigger = _cNodeCapturedTrig;
    pNode->_bAlwaysOnMap = _bAlwaysOnMap;
    if (_cCaptureArea != CRC() && _cCaptureArea != CRC("<None>")) {
        CCapturableSpawnNode *pObject = CScriptManager::Get()._pMPGameManager->CreateCapturableSpawnNode();
        pObject->_cName = id;
        pObject->SetData(_cSpawnNode, _cCaptureArea, _cGroupName, _cNodeCapturedTrig);
    }
    return false;
}

void CCreateCapturableSpawnNode::PostParse() {
    CSpawnManager::CNodeOwnerPreset preset;
    preset._cNode = _cSpawnNode;
    preset._cOwner = _bUseTrigger ? CRC("NO_FACTION") : _cInitialOwner;
    CSpawnManager::Get()._presetNodeList.Append(preset);
}

void CCreateCapturableSpawnNode::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("CaptureGroup", sToken))
        _cGroupName = GetCRC(buf);
    else if (!str::CompareNoCase("Capturable", sToken))
        _bCapturable = GetInt(buf) == 1;
    else if (!str::CompareNoCase("CASEVAC", sToken))
        _bCASEVAC = GetInt(buf) == 1;
    else if (!str::CompareNoCase("IsDespawn", sToken))
        _bDespawn = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Destructible", sToken))
        _bDestructible = GetInt(buf) == 1;
    else if (!str::CompareNoCase("CaptureArea", sToken))
        _cCaptureArea = GetCRC(buf);
    else if (!str::CompareNoCase("InitialOwner", sToken))
        _cInitialOwner = GetCRC(buf);
    else if (!str::CompareNoCase("SpawnNode", sToken))
        _cSpawnNode = GetCRC(buf);
    else if (!str::CompareNoCase("AttritionAmount", sToken))
        _iAttritionAmount = GetInt(buf);
    else if (!str::CompareNoCase("AttritionDelay", sToken))
        _fAttritionDelay = GetFloat(buf);
    else if (!str::CompareNoCase("ChangeOnCap", sToken))
        _iChangeOnCap = GetInt(buf);
    else if (!str::CompareNoCase("ChangeOnLoss", sToken))
        _iChangeOnLoss = GetInt(buf);
    else if (!str::CompareNoCase("InitialReserves", sToken))
        _iInitialReserves = GetInt(buf);
    else if (!str::CompareNoCase("IsScoreZone", sToken))
        _bScoreZone = GetInt(buf) == 1;
    else if (!str::CompareNoCase("ShowScoreObjective", sToken))
        _bShowScoreZoneObjective = GetInt(buf) == 1;
    else if (!str::CompareNoCase("ScoreObjectiveMsg", sToken))
        _cScoreZoneObjectiveMsg = GetCRC(buf);
    else if (!str::CompareNoCase("DespawnOnScore", sToken))
        _bDespawnOnScore = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Prop", sToken))
        _cProp = GetCRC(buf);
    else if (!str::CompareNoCase("DestroyedTrig", sToken))
        _cNodeDestroyedTrig = GetCRC(buf);
    else if (!str::CompareNoCase("CapturedTrig", sToken))
        _cNodeCapturedTrig = GetCRC(buf);
    else if (!str::CompareNoCase("AlwaysOnMap", sToken))
        _bAlwaysOnMap = GetInt(buf) == 1;
}

CScriptAction *CCreateCapturableSpawnNode::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateCapturableSpawnNode::GetDebugName() const {
    return "CCreateCapturableSpawnNode";
}

}  // namespace fswth
