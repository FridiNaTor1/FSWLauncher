#include "fswth/script/triggers/CCasualitiesTrigger.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCasualitiesTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCasualitiesTrigger::CreateInstance,
        "CCasualitiesTrigger");

CTrigger CCasualitiesTrigger::CreateTrigger(int nMax, unsigned int lFlags, CRC side, bool bOut) {
    return CTrigger(new CCasualitiesTrigger(nMax, lFlags, side, bOut));
}

CTrigger CCasualitiesTrigger::CreateTrigger(int nMax, unsigned int lFlags, unsigned short side, bool bOut) {
    return CTrigger(new CCasualitiesTrigger(nMax, lFlags, side, bOut));
}

CCasualitiesTrigger::CCasualitiesTrigger(int nMax, unsigned int lFlags, CRC cName, bool bOut)
    : CTriggerExpression(true), _nMaxCasualities(nMax), _lFlags(lFlags), _cName(cName), _Side(), _bOut(bOut),
      _coreList() {}

CCasualitiesTrigger::CCasualitiesTrigger(int nMax, unsigned int lFlags, unsigned short side, bool bOut)
    : CTriggerExpression(true), _nMaxCasualities(nMax), _lFlags(lFlags), _cName(), _Side(side), _bOut(bOut),
      _coreList() {}

void CCasualitiesTrigger::Clear() {
    _nMaxCasualities = 0;
    _lFlags = 0;
    _Side = 0;
    _bOut = true;
    _coreList.RemoveAll();
    _cName = CRC();
}

bool CCasualitiesTrigger::Update(float fDelta) {
    if (_lFlags & 4)
        return CScoreManager::s_pMe->GetScore(_bOut ? 4 : 5, _cName) > _nMaxCasualities;

    const ZeroList<CCore *> *pCores = nullptr;
    if (_lFlags & 8) {
        if (const CGroupDefinition *pGroup = CGroupManager::Get().GetGroupDefinition(_cName))
            pCores = &pGroup->_coreList;
    } else if (_lFlags & 0x10) {
        pCores = &CSpawnManager::Get()._CoreList;
    }
    int casualities = 0;
    for (auto *node = pCores ? pCores->GetFirst() : nullptr; node; node = node->GetNext()) {
        CCore *pCore = node->info;
        if (!(_lFlags & 8) && pCore->GetSide() != _Side)
            continue;
        if (pCore->_pActor && pCore->_pActor->IsOut())
            casualities++;
        if (!_bOut)
            casualities += pCore->_iNumberOfDeaths;
    }
    return casualities > _nMaxCasualities;
}

void CCasualitiesTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteI16(_nMaxCasualities);
        pStream->WriteI16(_lFlags);
        pStream->WriteCRC(_cName);
        pStream->WriteI16(_Side);
        pStream->WriteBit(_bOut);
    } else if (pass == LSP_LOAD) {
        _nMaxCasualities = pStream->ReadI16();
        _lFlags = pStream->ReadI16();
        _cName = pStream->ReadCRC();
        _Side = pStream->ReadI16();
        _bOut = pStream->ReadBit();
    }
}

uint32_t CCasualitiesTrigger::HashState() const {
    return CExpression::HashState() ^ _cName.GetCRC() ^ static_cast<uint32_t>(_nMaxCasualities) ^ _lFlags;
}

const ZeroList<CCore *> &CCasualitiesTrigger::GetCoreList() const {
    return _coreList;
}

CCasualitiesTrigger::CCasualitiesTrigger()
    : CTriggerExpression(true), _nMaxCasualities(), _lFlags(), _cName(), _Side(), _bOut(true), _coreList() {}

CExpression *CCasualitiesTrigger::CreateInstance(CBitStream *pStream) {
    return new CCasualitiesTrigger();
}

CRC CCasualitiesTrigger::GetTypeID() const {
    return _crcTrigger;
}

CCore *CCasualitiesTrigger::GetCore() const {
    return FirstCore(_coreList);
}

const char *CCasualitiesTrigger::GetDebugName() const {
    return "CCasualitiesTrigger";
}

}  // namespace fswth
