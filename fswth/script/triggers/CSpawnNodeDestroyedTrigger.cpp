#include "fswth/script/triggers/CSpawnNodeDestroyedTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CSpawnNodeDestroyedTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CSpawnNodeDestroyedTrigger::CreateInstance, "CSpawnNodeDestroyedTrigger");

CTrigger CSpawnNodeDestroyedTrigger::CreateTrigger(CRC cSpawnNode) {
    return CTrigger(new CSpawnNodeDestroyedTrigger(cSpawnNode));
}

CSpawnNodeDestroyedTrigger::CSpawnNodeDestroyedTrigger(CRC cSpawnNode)
    : CTriggerExpression(true), _pSpawnNode(CSpawnManager::Get().GetSpawnNode(cSpawnNode)) {}

bool CSpawnNodeDestroyedTrigger::Update(float fDelta) {
    return _pSpawnNode && _pSpawnNode->_eStatus == CSpawnNode::DESTROYED;
}

void CSpawnNodeDestroyedTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteCRC(_pSpawnNode ? _pSpawnNode->_pPath->_crcName : CRC());
    else if (pass == LSP_LOAD)
        _pSpawnNode = CSpawnManager::Get().FindSpawnNode(pStream->ReadCRC());
}

CSpawnNodeDestroyedTrigger::CSpawnNodeDestroyedTrigger() : CTriggerExpression(true), _pSpawnNode() {}  // inlined

void CSpawnNodeDestroyedTrigger::Clear() {}

void CSpawnNodeDestroyedTrigger::Reset() {}

CExpression *CSpawnNodeDestroyedTrigger::CreateInstance(CBitStream *pStream) {
    return new CSpawnNodeDestroyedTrigger();
}

CRC CSpawnNodeDestroyedTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CSpawnNodeDestroyedTrigger::GetDebugName() const {
    return "CSpawnNodeDestroyedTrigger";
}

}  // namespace fswth
