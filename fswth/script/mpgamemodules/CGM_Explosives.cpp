#include "fswth/script/mpgamemodules/CGM_Explosives.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CExplosiveObject.h"
#include "fswth/script/gameplayobjects/CExplosiveTarget.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CGM_Explosives::CGM_Explosives() {
    _moduleType = EXPLOSIVES;
    _data = {};
    _bGameOver = false;
}

CGM_Explosives::CGM_Explosives(CMultiplayerGameManager *pManager) : CMPGameModule(pManager) {
    _moduleType = EXPLOSIVES;
    _data = {};
    _bGameOver = false;
}

CGM_Explosives::~CGM_Explosives() {}

void CGM_Explosives::SetData(const CGM_ExplosivesSetup &setup) {
    _data = setup;
}

void CGM_Explosives::Reset() {
    for (auto *pNode = _targetList.GetFirst(); pNode; pNode = pNode->next)
        pNode->info->Reset();
    for (int i = 0; i < _data._iTargetsAtStart; ++i)
        if (CExplosiveTarget *pTarget = GetRandomInactiveTarget())
            pTarget->Activate();
    if (CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(_data._cEquippedGroup)) {
        for (auto *pNode = pGroup->_coreList.GetFirst(); pNode; pNode = pNode->next) {
            CSoldierStorage *pStorage = pNode->info->_pStorage;
            if (pStorage->GetObjectCount(CBaseObject::EXPLOSIVE) != 0)
                continue;
            CExplosiveObject *pBomb = _pManager->CreateExplosiveObject();
            pBomb->Activate();
            pBomb->SetParentContainer(pStorage);
            pNode->info->_bCanRearmExplosives = _data._bExplosivesAtCaches;
        }
    }
    if (CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(_data._cTrainedGroup))
        for (auto *pNode = pGroup->_coreList.GetFirst(); pNode; pNode = pNode->next)
            pNode->info->_bCanRearmExplosives = _data._bExplosivesAtCaches;
    _bGameOver = false;
}

void CGM_Explosives::Update(float fElapsedTime) {
    UpdateWinCondition(fElapsedTime);
}

void CGM_Explosives::UpdateWinCondition(float fElapsedTime) {
    if (_bGameOver)
        return;
    int iDestroyed = 0;
    for (auto *pNode = _targetList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->IsDestroyed())
            ++iDestroyed;
    if (iDestroyed < _data._iTargetsToWin)
        return;
    if (CFaction *pFaction = CFactionManager::Get().GetFaction(_data._cWinningFaction))
        CManualTrigger::SetManualTrigger(pFaction->_cVictoryTrig, true, CRC());
    _bGameOver = true;
}

void CGM_Explosives::AddTarget(CRC cTargetName) {
    _targetList.Append(
            static_cast<CExplosiveTarget *>(CScriptManager::Get()._pMPGameManager->GetGameplayObject(cTargetName)));
}

CExplosiveTarget *CGM_Explosives::GetRandomInactiveTarget() {
    ZeroList<CExplosiveTarget *> inactiveList;
    for (auto *pNode = _targetList.GetFirst(); pNode; pNode = pNode->next)
        if (!pNode->info->_bActive)
            inactiveList.Append(pNode->info);
    if (inactiveList.GetCount() == 0)
        return nullptr;
    auto *pNode = inactiveList.GetFirst();
    for (int i = CRandomManager::Get()._aiRand.GetRand(inactiveList.GetCount()); i > 0; --i)
        pNode = pNode->next;
    return pNode->info;
}

void CGM_Explosives::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CMPGameModule::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        pStream->WriteBits(_targetList.GetCount(), 32);
        for (auto *pNode = _targetList.GetFirst(); pNode; pNode = pNode->next)
            pStream->WriteBits(pNode->info->_iID, 32);
        break;
    case LSP_LINK_LOAD:
        for (int iCount = pStream->ReadBits(32); iCount > 0; --iCount)
            _targetList.Append(static_cast<CExplosiveTarget *>(CScriptManager::Get()._pMPGameManager->GetGameplayObject(
                    static_cast<int>(pStream->ReadBits(32)))));
        break;
    case LSP_SAVE:
        pStream->WriteBits(_data._iTargetsAtStart, 32);
        pStream->WriteBits(_data._iTargetsToWin, 32);
        for (const CRC &c : {_data._cTargetObjectiveMsg, _data._cHasExplosivesMsg, _data._cNeedsExplosivesMsg,
                     _data._cExplosiveSetMsg, _data._cTotalDestroyedMsg, _data._cTrainedGroup, _data._cEquippedGroup,
                     _data._cWinningFaction})
            pStream->WriteCRC(c);
        for (const bool b : {_data._bInfiniteExplosives, _data._bExplosivesAtCaches, _data._bAllowDisarming,
                     _data._bShowTotalDestroyed, _data._bSetVictoryTrigger, _data._bTargetsAsPrimaries,
                     _data._bTargetsAsSecondaries, _bGameOver})
            pStream->WriteBit(b);
        break;
    case LSP_LOAD:
        _data._iTargetsAtStart = pStream->ReadBits(32);
        _data._iTargetsToWin = pStream->ReadBits(32);
        for (CRC *p : {&_data._cTargetObjectiveMsg, &_data._cHasExplosivesMsg, &_data._cNeedsExplosivesMsg,
                     &_data._cExplosiveSetMsg, &_data._cTotalDestroyedMsg, &_data._cTrainedGroup,
                     &_data._cEquippedGroup, &_data._cWinningFaction})
            *p = pStream->ReadCRC();
        for (bool *p : {&_data._bInfiniteExplosives, &_data._bExplosivesAtCaches, &_data._bAllowDisarming,
                     &_data._bShowTotalDestroyed, &_data._bSetVictoryTrigger, &_data._bTargetsAsPrimaries,
                     &_data._bTargetsAsSecondaries, &_bGameOver})
            *p = pStream->ReadBit();
        break;
    default:
        break;
    }
}

void CGM_Explosives::Render(ZeroCamera *pCamera) {}

}  // namespace fswth
