#include "fswth/script/gameplayobjects/CCubbyHole.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/main/Constants.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

static const float UPDATE_DELAY = 0.25f;

CCubbyHole::CCubbyHole() {
    _objectType = CAP_SPAWN;
    _pDeactivationArea = nullptr;
    _pCaptureArea = nullptr;
    CCubbyHole::ClearData();
}

CCubbyHole::CCubbyHole(int iID) : CPhysicalObject(iID) {
    _objectType = CAP_SPAWN;
    _pDeactivationArea = nullptr;
    _pCaptureArea = nullptr;
    CCubbyHole::ClearData();
}

void CCubbyHole::ClearData() {
    CPhysicalObject::ClearData();
    _pSpawnNode = nullptr;
    _cOwnerFaction = ANY_FACTION;
    _pCaptureGroupDef = nullptr;
    _fUpdateCounter = UPDATE_DELAY;
    _bIsDespawnPoint = true;
    _hostileAttritionFactions.RemoveAll();
    _iAttritionAmount = 0;
    _fAttritionInterval = 0.0f;
    _iReservesOnCapture = 0;
    _iAttritionOnLoss = 0;
    if (_pCaptureArea) {
        _pCaptureArea->RemPassiveRef();
        _pCaptureArea = nullptr;
    }
    if (_pDeactivationArea) {
        _pDeactivationArea->RemPassiveRef();
        _pDeactivationArea = nullptr;
    }
}

void CCubbyHole::UseObject(CCore *pUser) {
    if (CanUseObject(pUser))
        CSpawnManager::Get().DespawnCore(pUser);
}

bool CCubbyHole::CanUseObject(CCore *pUser) {
    return _bIsDespawnPoint && pUser && _bActive &&
            (_cOwnerFaction == ANY_FACTION || _cOwnerFaction == pUser->_cFaction);
}

void CCubbyHole::SetPosition(const ZeroVector3 &vPosition) {
    _vPosition = vPosition;
    MovementCursor().RemoveUseObject(this);
    MovementCursor().AddUseObject(this, 2.0f, 20.0f, vPosition, true);
}

void CCubbyHole::Update(float fElapsedTime) {
    _fUpdateCounter -= fElapsedTime;
    if (_fUpdateCounter > 0.0f)
        return;
    _fUpdateCounter = UPDATE_DELAY;
    CRC cThief;
    CCore *pThief = nullptr;
    for (auto *pNode = CSpawnManager::Get()._aiActorList.GetFirst(); pNode && cThief != NO_FACTION;
            pNode = pNode->next) {
        CAIActor *pActor = pNode->info;
        if (pActor->IsOut() || !_pCaptureArea || !_pCaptureArea->GetParserData() ||
                !_pCaptureArea->GetParserData()->PointInside(pActor->GetWorldPos()) ||
                !CoreInCaptureGroup(pActor->_pCore))
            continue;
        if (cThief == 0) {
            cThief = pActor->_pCore->_cFaction;
            pThief = pActor->_pCore;
        } else if (cThief != pActor->_pCore->_cFaction) {
            cThief = NO_FACTION;
        }
    }
    if (cThief != 0) {
        if (cThief != NO_FACTION && cThief != _cOwnerFaction) {
            MVOMacroEvent vo;
            vo._Type = VOMACROEVENT_CAPTUREDCUBBY;
            vo._pSoldier = pThief;
            SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
        }
        _cOwnerFaction = cThief;
    }
    _pSpawnNode->SetOwnerFaction(_cOwnerFaction);
}

void CCubbyHole::SetData(CRC cNode, CRC cCapArea, CRC cDeactArea, CRC cCapGroup, bool bCapturable, bool bCASEVAC, bool bDespawn, ZeroList<CRC> &hostileAttritionFactions, int iAttritionAmount, float fAttritionInterval, int iReservesOnCapture, int iAttritionOnLoss) {
    _pSpawnNode = CSpawnManager::Get().FindSpawnNode(cNode);
    SetPosition(_pSpawnNode->_pPath->GetLocator(0)->_position);
    _pSpawnNode->_bCASEVAC = bCASEVAC;
    if (_pCaptureArea)
        _pCaptureArea->RemPassiveRef();
    if (_pDeactivationArea)
        _pDeactivationArea->RemPassiveRef();
    const CTrigger tTempCapArea = CScriptManager::Get().CreateTrigger(cCapArea);
    _pCaptureArea = static_cast<CBoxTrigger *>(tTempCapArea.GetExpression());
    _pCaptureArea->AddPassiveRef();
    const CTrigger tTempDeactArea = CScriptManager::Get().CreateTrigger(cDeactArea);
    _pDeactivationArea = static_cast<CBoxTrigger *>(tTempDeactArea.GetExpression());
    _pDeactivationArea->AddPassiveRef();
    _pCaptureGroupDef = CGroupManager::Get().GetGroupDefinition(cCapGroup);
    _bIsDespawnPoint = bDespawn;
    _hostileAttritionFactions = hostileAttritionFactions;
    _iAttritionAmount = iAttritionAmount;
    _fAttritionInterval = fAttritionInterval;
    _iReservesOnCapture = iReservesOnCapture;
    _iAttritionOnLoss = iAttritionOnLoss;
}

bool CCubbyHole::CoreInCaptureGroup(CCore *pCore) {
    return pCore && _pCaptureGroupDef && _pCaptureGroupDef->_coreList.Find(pCore);
}

bool CCubbyHole::FactionInAttritionList(CRC cFaction) {
    return _hostileAttritionFactions.Find(cFaction) != nullptr;  // inlined
}

CCubbyHole::~CCubbyHole() {}

CRC CCubbyHole::GetDescriptionKey() {
    return CRC("GameObject.CubbyHole");
}

}  // namespace fswth
