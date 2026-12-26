#include "fswth/script/mpgamemodules/CGM_Capture.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CFlagObject.h"
#include "fswth/script/gameplayobjects/CFlagStand.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

static const float WIN_UPDATE_DELAY = 1.0f;

CGM_Capture::CGM_Capture() {
    _pScorePositions = nullptr;
    _iObjectsAtStart = 0;
    _iObjectsToWin = 0;
    _moduleType = CAPTURE;
    _fWinConditionUpdateCounter = 0.0f;
    _bIsCarriedMsg = false;
    _bIsCollectedMsg = false;
    _bIsCapturedMsg = false;
    _bIsDroppedMsg = false;
    _bIsCaptureCountMsg = false;
    _bGameOver = false;
    _bCaptureOnCollection = false;
    _bDespawnOnCapture = false;
    _bNoDrop = false;
}

CGM_Capture::CGM_Capture(CMultiplayerGameManager *pManager, int iObjectsAtStart, int iObjectsToWin, ZeroList<CRC> &flagStandList, CRC cScorePositions, CRC cPickupCin, CRC cTrigPickup, CRC cTrigDrop, CRC cTrigCap, bool bCaptureOnCollection, bool bDespawnOnCapture, bool bNoDrop, CRC cCarriedMsg, CRC cCollectedMsg, CRC cCapturedMsg, CRC cDroppedMsg, CRC cCaptureCountMsg, bool bShowDroppedObjective, bool bShowScoreObjective, CRC cDroppedObjectiveMsg, CRC cScoreObjectiveMsg) : CMPGameModule(pManager) {
    // the original sets neither of these two
    _pScorePositions = nullptr;
    _bGameOver = false;
    _iObjectsAtStart = iObjectsAtStart;
    _iObjectsToWin = iObjectsToWin;
    _moduleType = CAPTURE;
    _cPickupCinematic = cPickupCin;
    _cTrigPickup = cTrigPickup;
    _cTrigDrop = cTrigDrop;
    _cTrigCap = cTrigCap;
    _bCaptureOnCollection = bCaptureOnCollection;
    _bDespawnOnCapture = bDespawnOnCapture;
    _bNoDrop = bNoDrop;
    _cCarriedMsg = cCarriedMsg;
    _cCollectedMsg = cCollectedMsg;
    _cCapturedMsg = cCapturedMsg;
    _cDroppedMsg = cDroppedMsg;
    _cCaptureCountMsg = cCaptureCountMsg;
    const auto HasText = [](CRC cKey) { return cKey != CRC("<None>") && LocationGetString(cKey); };
    _bIsCarriedMsg = HasText(_cCarriedMsg);
    _bIsCollectedMsg = HasText(_cCollectedMsg);
    _bIsCapturedMsg = HasText(_cCapturedMsg);
    _bIsDroppedMsg = HasText(_cDroppedMsg);
    _bIsCaptureCountMsg = HasText(_cCaptureCountMsg);
    _fWinConditionUpdateCounter = WIN_UPDATE_DELAY;
    for (auto *pNode = flagStandList.GetFirst(); pNode; pNode = pNode->next) {
        CBaseObject *pObject = CScriptManager::Get()._pMPGameManager->GetGameplayObject(pNode->info);
        if (!pObject || pObject->_objectType != CBaseObject::FLAG_STAND)
            return;
        auto *pFlagStand = static_cast<CFlagStand *>(pObject);
        _startPositions.Append(pFlagStand);
        pFlagStand->SetFlagData(_cTrigDrop, _cTrigPickup, _bNoDrop, _bCaptureOnCollection, _cTrigCap,
                bShowDroppedObjective, cDroppedObjectiveMsg, _cCollectedMsg, _cCapturedMsg, _cDroppedMsg,
                _cCarriedMsg);
    }
}

CGM_Capture::~CGM_Capture() {}

void CGM_Capture::Reset() {
    for (int i = 0; i < _iObjectsAtStart; ++i)
        if (CFlagStand *pStand = GetFreeFlagStand())  // the original does not look: more flags than stands ends the game
            pStand->GenerateFlag();
    _bGameOver = false;
}

CFlagStand *CGM_Capture::GetFreeFlagStand() {
    ZeroList<CFlagStand *> openStands;
    for (auto *pNode = _startPositions.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->GetObjectCount() == 0)
            openStands.Append(pNode->info);
    if (openStands.GetCount() == 0)
        return nullptr;
    auto *pNode = openStands.GetFirst();
    for (int i = CRandomManager::Get()._aiRand.GetRand(openStands.GetCount()); i > 0; --i)
        pNode = pNode->next;
    return pNode->info;
}

void CGM_Capture::Update(float fElapsedTime) {
    if (_bGameOver)
        return;
    for (auto *pNode = CPlayerManager::Get()._PlayerList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->_bHasFlag = false;
    for (auto *pNode = CScriptManager::Get()._pMPGameManager->_baseObjectList.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info->_objectType != CBaseObject::FLAG || !pNode->info->_bActive)
            continue;
        CCore *pCarrier = static_cast<CFlagObject *>(pNode->info)->GetCarrier();
        if (pCarrier && pCarrier->_pControllingPlayer)
            pCarrier->_pControllingPlayer->_bHasFlag = true;
    }
    UpdateWinCondition(fElapsedTime);
}

void CGM_Capture::UpdateWinCondition(float fElapsedTime) {
    if (_bGameOver)
        return;
    _fWinConditionUpdateCounter -= fElapsedTime;
    if (_fWinConditionUpdateCounter > 0.0f)
        return;
    _fWinConditionUpdateCounter = WIN_UPDATE_DELAY;
    for (auto *pNode = CFactionManager::Get()._factionList.GetFirst(); pNode; pNode = pNode->next) {
        CScoreTarget targetFaction(pNode->info->_crcFactionName);
        if (CScoreManager::Get().GetCaptures(&targetFaction) < _iObjectsToWin)
            continue;
        _bGameOver = true;
        CManualTrigger::SetManualTrigger(pNode->info->_cVictoryTrig, true, CRC());
        _pManager->DisplayMessage("Game over man! Game OVER!");
    }
}

void CGM_Capture::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CMPGameModule::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        pStream->WriteBits(_startPositions.GetCount(), 32);
        for (auto *pNode = _startPositions.GetFirst(); pNode; pNode = pNode->next)
            pStream->WriteBits(pNode->info->_iID, 32);
        pStream->WriteBit(_pScorePositions != nullptr);
        if (_pScorePositions)
            pStream->WriteCRC(_pScorePositions->_crcName);
        break;
    case LSP_LINK_LOAD:
        for (int iCount = pStream->ReadBits(32); iCount > 0; --iCount) {
            const int iID = pStream->ReadBits(32);
            if (CBaseObject *pStand = CScriptManager::Get()._pMPGameManager->GetGameplayObject(iID))
                _startPositions.Append(static_cast<CFlagStand *>(pStand));
        }
        if (pStream->ReadBit())
            _pScorePositions = CScriptManager::Get().GetPath(pStream->ReadCRC());
        break;
    case LSP_SAVE:
        pStream->WriteBits(_iObjectsAtStart, 32);
        pStream->WriteBits(_iObjectsToWin, 32);
        pStream->WriteF32(_fWinConditionUpdateCounter);
        for (const CRC &c : {_cPickupCinematic, _cTrigPickup, _cTrigDrop, _cTrigCap, _cCarriedMsg, _cCollectedMsg,
                     _cCapturedMsg, _cDroppedMsg, _cCaptureCountMsg})
            pStream->WriteCRC(c);
        for (const bool b : {bool(_bCaptureOnCollection), bool(_bDespawnOnCapture), bool(_bNoDrop),
                     bool(_bIsCarriedMsg), bool(_bIsCollectedMsg), bool(_bIsCapturedMsg), bool(_bIsDroppedMsg),
                     bool(_bIsCaptureCountMsg), bool(_bGameOver)})
            pStream->WriteBit(b);
        break;
    case LSP_LOAD:
        _iObjectsAtStart = pStream->ReadBits(32);
        _iObjectsToWin = pStream->ReadBits(32);
        _fWinConditionUpdateCounter = pStream->ReadF32();
        for (CRC *p : {&_cPickupCinematic, &_cTrigPickup, &_cTrigDrop, &_cTrigCap, &_cCarriedMsg, &_cCollectedMsg,
                     &_cCapturedMsg, &_cDroppedMsg, &_cCaptureCountMsg})
            *p = pStream->ReadCRC();
        _bCaptureOnCollection = pStream->ReadBit();
        _bDespawnOnCapture = pStream->ReadBit();
        _bNoDrop = pStream->ReadBit();
        _bIsCarriedMsg = pStream->ReadBit();
        _bIsCollectedMsg = pStream->ReadBit();
        _bIsCapturedMsg = pStream->ReadBit();
        _bIsDroppedMsg = pStream->ReadBit();
        _bIsCaptureCountMsg = pStream->ReadBit();
        _bGameOver = pStream->ReadBit();
        break;
    default:
        break;
    }
}

void CGM_Capture::Render(ZeroCamera *pCamera) {}

}  // namespace fswth
