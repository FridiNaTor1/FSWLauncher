#include "fswth/script/gameplayobjects/CCapturableSpawnNode.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CCapturableSpawnNode::CCapturableSpawnNode() {
    _pCaptureArea = nullptr;
    CCapturableSpawnNode::ClearData();
}

CCapturableSpawnNode::CCapturableSpawnNode(int iID) : CPhysicalObject(iID) {
    _pCaptureArea = nullptr;
    CCapturableSpawnNode::ClearData();
}

CCapturableSpawnNode::~CCapturableSpawnNode() {
    CCapturableSpawnNode::ClearData();
}

void CCapturableSpawnNode::ClearData() {
    if (_pCaptureArea) {
        _pCaptureArea->RemPassiveRef();
        _pCaptureArea = nullptr;
    }
    CPhysicalObject::ClearData();
    _objectType = CAP_SPAWN;
    _pSpawnNode = nullptr;
    _pCaptureGroupDef = nullptr;
    _cNodeCapturedTrig = CRC();
    MovementCursor().RemoveUseObject(this);
}

CRC CCapturableSpawnNode::GetDescriptionKey() {
    return _cDescKey;
}

void CCapturableSpawnNode::UseObject(CCore *pUser) {
    if (!CanUseObject(pUser) || !_pSpawnNode)
        return;
    const bool bCanScore = _pSpawnNode->CoreCanScoreHere(pUser);
    const bool bCanCapture = CoreCanCaptureNode(pUser);
    const bool bCanDespawn = _pSpawnNode->CoreCanDespawnHere(pUser) && _pSpawnNode->_bManualDespawn;
    if (bCanCapture)
        pUser->GetGroupMemberScript()->BeginCaptureNode(_pSpawnNode);
    else if (bCanDespawn || bCanScore)
        pUser->GetGroupMemberScript()->BeginDespawn(_pSpawnNode);
}

bool CCapturableSpawnNode::CanUseObject(CCore *pUser) {
    if (!pUser || !_pCaptureArea || !_pSpawnNode || _pSpawnNode->_eStatus != CSpawnNode::ACTIVE)
        return false;
    const bool bCanScore = _pSpawnNode->CoreCanScoreHere(pUser);
    const bool bCanCapture = CoreCanCaptureNode(pUser);
    bool bCanDespawn = _pSpawnNode->CoreCanDespawnHere(pUser);
    if (!_pSpawnNode->_bManualDespawn || CRulesManager::Get().GetRuleType(pUser->_pActor->_Side) == RT_US)
        bCanDespawn = false;
    if (bCanScore)
        _cDescKey = CRC("GameObject.ScoreZone");
    else if (bCanCapture)
        _cDescKey = CRC("GameObject.CapSpawn");
    else if (bCanDespawn)
        _cDescKey = CRC("GameObject.DespawnNode");
    else
        _cDescKey = CRC();
    return bCanScore || bCanCapture || bCanDespawn;
}

bool CCapturableSpawnNode::CoreCanCaptureNode(CCore *pUser) {
    if (!pUser || !_pSpawnNode || _pSpawnNode->_eStatus != CSpawnNode::ACTIVE || !_pSpawnNode->_bCapturable ||
            _pSpawnNode->_cOwnerFaction == pUser->_cFaction || !pUser->GetGroupMemberScript() ||
            !CoreInCaptureGroup(pUser))
        return false;
    bool bZoneClear = true;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.GetFirst(); pNode; pNode = pNode->next) {
        CAIActor *pActor = pNode->info;
        if (!pActor->IsOut() && _pCaptureArea->PointInside(pActor->GetWorldPos(), nullptr) &&
                CoreInCaptureGroup(pActor->_pCore) && _pCaptureArea->GetHeightDiff(pActor->GetFeetPos()) <= 1.5f &&
                pActor->_pCore->_cFaction != pUser->_cFaction)
            bZoneClear = false;
    }
    return bZoneClear;
}

void CCapturableSpawnNode::SetData(CRC cNode, CRC cCapArea, CRC cCapGroup, CRC cCapturedTrig) {
    _cNodeCapturedTrig = cCapturedTrig;
    _pSpawnNode = CSpawnManager::Get().FindSpawnNode(cNode);
    SetPosition(_pSpawnNode->_pPath->GetLocator(0)->_position);
    if (_pCaptureArea)
        _pCaptureArea->RemPassiveRef();
    const CTrigger tTempCapArea = CScriptManager::Get().CreateTrigger(cCapArea);
    _pCaptureArea = static_cast<CBoxTrigger *>(tTempCapArea.GetExpression());
    if (_pCaptureArea)
        _pCaptureArea->AddPassiveRef();
    _pCaptureGroupDef = CGroupManager::Get().GetGroupDefinition(cCapGroup);
    MovementCursor().RemoveUseObject(this);
    MovementCursor().AddUseObject(this, _pCaptureArea, nullptr, false);
}

bool CCapturableSpawnNode::CoreInCaptureGroup(CCore *pCore) {
    return pCore && (!_pCaptureGroupDef || _pCaptureGroupDef->ContainsCore(pCore));
}

void CCapturableSpawnNode::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalObject::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteCRC(_cNodeCapturedTrig);
        break;
    case LSP_TYPE_LOAD:
        _cNodeCapturedTrig = pStream->ReadCRC();
        break;
    case LSP_LINK_SAVE:
        pStream->WriteCRC(_pSpawnNode ? _pSpawnNode->_pPath->_crcName : CRC());
        pStream->WriteCRC(_pCaptureGroupDef ? _pCaptureGroupDef->_crcGroupName : CRC());
        CLoadSave::SavePtr(pStream, _pCaptureArea);
        break;
    case LSP_LINK_LOAD: {
        const CRC cSpawnNode = pStream->ReadCRC();
        const CRC cName = pStream->ReadCRC();
        _pSpawnNode = CSpawnManager::Get().FindSpawnNode(cSpawnNode);
        _pCaptureGroupDef = CGroupManager::Get().GetGroupDefinition(cName);
        _pCaptureArea = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        if (_pCaptureArea)
            _pCaptureArea->AddPassiveRef();
        MovementCursor().AddUseObject(this, _pCaptureArea, nullptr, false);
        break;
    }
    default:
        break;
    }
}

}  // namespace fswth
