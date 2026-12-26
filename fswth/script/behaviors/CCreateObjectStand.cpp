#include "fswth/script/behaviors/CCreateObjectStand.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CFlagStand.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCreateObjectStand> g_CCreateObjectStand("[CCreateObjectStandDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CCreateObjectStand>(&CCreateObjectStand::OnStart,
        CRC("CCreateObjectStand::OnStart"));

CCreateObjectStand::CCreateObjectStand() {
    _cPosLocator = CRC();
    _cOwnerFaction = CRC();
    _cPickupCinematic = CRC();
    _pFlagStand = nullptr;
    _cPickupArea = CRC();
    _cViewArea = CRC();
    _cStandActiveTrig = CRC();
    _cObjectAvailableTrig = CRC();
    _bRegenOnDrop = false;
    _bRegenOnCap = false;
    _bRegenOnCollect = false;
    _fRegenDelay = 0.0f;
}

CCreateObjectStand::~CCreateObjectStand() {}

bool CCreateObjectStand::Setup() {
    return true;
}

void CCreateObjectStand::OnActivate(bool bActivated) {
    _pFlagStand->SetViewArea(_cViewArea);
    _pFlagStand->SetPickupArea(_cPickupArea);
    if (bActivated)
        OnStart();
}

bool CCreateObjectStand::OnStart() {
    const TDifficulty difficulty = CRulesManager::Get()._Difficulty;
    if (!_bEasy && difficulty == DIFFICULTY_EASY)
        return false;
    if (!_bHard && (difficulty == DIFFICULTY_HARD || difficulty == DIFFICULTY_IRON))
        return false;
    _pFlagStand->SetPosition(CScriptManager::Get().GetLocator(_cPosLocator)->_position);
    _pFlagStand->Activate();
    return false;
}

void CCreateObjectStand::PostParse() {
    _pFlagStand = CScriptManager::Get()._pMPGameManager->CreateFlagStand();
    _pFlagStand->Deactivate();
    _pFlagStand->_cName = id;
    _pFlagStand->_cOwner = _cOwnerFaction;
    _pFlagStand->_cPickupCinematic = _cPickupCinematic;
    _pFlagStand->_cStandActiveTrig = _cStandActiveTrig;
    _pFlagStand->_cObjectAvailableTrig = _cObjectAvailableTrig;
    _pFlagStand->_fRegenDelay = _fRegenDelay;
    _pFlagStand->_bRegenOnDrop = _bRegenOnDrop;
    _pFlagStand->_bRegenOnCollect = _bRegenOnCollect;
    _pFlagStand->_bRegenOnCap = _bRegenOnCap;
}

void CCreateObjectStand::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteBit(_pFlagStand != nullptr);
        if (_pFlagStand)
            pStream->WriteBits(_pFlagStand->_iID, 32);
    } else if (pass == LSP_LINK_LOAD && pStream->ReadBit()) {
        _pFlagStand = static_cast<CFlagStand *>(
                CScriptManager::Get()._pMPGameManager->GetGameplayObject(static_cast<int>(pStream->ReadBits(32))));
    }
}

void CCreateObjectStand::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Position", sToken))
        _cPosLocator = GetCRC(buf);
    else if (!str::CompareNoCase("PickupArea", sToken))
        _cPickupArea = GetCRC(buf);
    else if (!str::CompareNoCase("ViewArea", sToken))
        _cViewArea = GetCRC(buf);
    else if (!str::CompareNoCase("PickupCinematic", sToken))
        _cPickupCinematic = GetCRC(buf);
    else if (!str::CompareNoCase("Owner", sToken))
        _cOwnerFaction = GetCRC(buf);
    else if (!str::CompareNoCase("RegenOnDrop", sToken))
        _bRegenOnDrop = GetInt(buf) == 1;
    else if (!str::CompareNoCase("RegenOnCap", sToken))
        _bRegenOnCap = GetInt(buf) == 1;
    else if (!str::CompareNoCase("RegenOnCollect", sToken))
        _bRegenOnCollect = GetInt(buf) == 1;
    else if (!str::CompareNoCase("RegenDelay", sToken))
        _fRegenDelay = GetFloat(buf);
    else if (!str::CompareNoCase("ObjectAvailable", sToken))
        _cObjectAvailableTrig = GetCRC(buf);
    else if (!str::CompareNoCase("StandActive", sToken))
        _cStandActiveTrig = GetCRC(buf);
}

CScriptAction *CCreateObjectStand::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CCreateObjectStand::GetDebugName() const {
    return "CCreateObjectStand";
}

}  // namespace fswth
