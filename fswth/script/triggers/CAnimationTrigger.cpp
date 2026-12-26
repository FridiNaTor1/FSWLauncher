#include "fswth/script/triggers/CAnimationTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CAnimationTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CAnimationTrigger::CreateInstance,
        "CAnimationTrigger");

CTrigger CAnimationTrigger::CreateTrigger(CRC crcName) {
    return CTrigger(new CAnimationTrigger(crcName));
}

CAnimationTrigger::CAnimationTrigger(CRC crcName) : CTriggerExpression(true), _crcName(crcName) {}

void CAnimationTrigger::Clear() {
    _crcName = 0;
}

bool CAnimationTrigger::Update(float fDelta) {
    const CAnimProp *pProp = CPropManager::Get().FindAnimProp(_crcName);
    return pProp && pProp->_bActive;
}

void CAnimationTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteCRC(_crcName); break;
    case LSP_LOAD: _crcName = pStream->ReadCRC(); break;
    default: break;
    }
}

uint32_t CAnimationTrigger::HashState() const {
    return CExpression::HashState() ^ _crcName.GetCRC();
}

CAnimationTrigger::CAnimationTrigger() : CTriggerExpression(true), _crcName() {}  // inlined

CExpression *CAnimationTrigger::CreateInstance(CBitStream *pStream) {
    return new CAnimationTrigger();
}

CRC CAnimationTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CAnimationTrigger::GetDebugName() const {
    return "CAnimationTrigger";
}

}  // namespace fswth
