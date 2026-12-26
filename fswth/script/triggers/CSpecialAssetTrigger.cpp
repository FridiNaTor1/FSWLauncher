#include "fswth/script/triggers/CSpecialAssetTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

bool CSpecialAssetTrigger::_bIsCalled;
const CRC CSpecialAssetTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CSpecialAssetTrigger::CreateInstance,
        "CSpecialAssetTrigger");
CRC CSpecialAssetTrigger::_crcTeam;

CTrigger CSpecialAssetTrigger::CreateTrigger() {
    return CTrigger(new CSpecialAssetTrigger());
}

void CSpecialAssetTrigger::SetCalled(bool bIsCalled, CRC crcTeam) {
    _bIsCalled = bIsCalled;
    _crcTeam = crcTeam;
}

bool CSpecialAssetTrigger::GetCalled(CRC &crcWho) {
    crcWho = _crcTeam;
    return _bIsCalled;
}

bool CSpecialAssetTrigger::Update(float fDelta) {
    return _bIsCalled;
}

CSpecialAssetTrigger::CSpecialAssetTrigger() : CTriggerExpression(true) {}  // inlined

void CSpecialAssetTrigger::Clear() {}

CExpression *CSpecialAssetTrigger::CreateInstance(CBitStream *pStream) {
    return new CSpecialAssetTrigger();
}

CRC CSpecialAssetTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
