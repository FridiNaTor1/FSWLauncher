#include "fswth/script/triggers/CHumveeEnterTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CHumveeEnterTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CHumveeEnterTrigger::CreateInstance,
        "CHumveeEnterTrigger");

CTrigger CHumveeEnterTrigger::CreateTrigger(CHuman *pSoldier, bool bExiting) {
    return CTrigger(new CHumveeEnterTrigger(pSoldier, bExiting));
}

CHumveeEnterTrigger::CHumveeEnterTrigger(CHuman *pSoldier, bool bExiting)
    : CTriggerExpression(true), _pPerson(pSoldier), _bExiting(bExiting) {}

void CHumveeEnterTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pPerson); break;
    case LSP_LINK_LOAD: _pPerson = static_cast<CHuman *>(LoadPtr(pStream)); break;
    case LSP_SAVE: pStream->WriteBit(_bExiting); break;
    case LSP_LOAD: _bExiting = pStream->ReadBit(); break;
    default: break;
    }
}

bool CHumveeEnterTrigger::Update(float fDelta) {
    if (!_pPerson)
        return true;
    if (_bExiting)
        return !_pPerson->_pAISoldier->IsBusy() && !_pPerson->IsExitingVehicle();
    return !_pPerson->IsEnteringVehicle();
}

CHumveeEnterTrigger::CHumveeEnterTrigger() : CTriggerExpression(true), _pPerson(), _bExiting() {}  // inlined

void CHumveeEnterTrigger::Clear() {}

CExpression *CHumveeEnterTrigger::CreateInstance(CBitStream *pStream) {
    return new CHumveeEnterTrigger();
}

CRC CHumveeEnterTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
