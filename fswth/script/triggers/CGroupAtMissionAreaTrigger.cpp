#include "fswth/script/triggers/CGroupAtMissionAreaTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CGroupAtMissionAreaTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CGroupAtMissionAreaTrigger::CreateInstance, "CGroupAtMissionAreaTrigger");

CTrigger CGroupAtMissionAreaTrigger::CreateTrigger(CRC crcGroup) {
    return CTrigger(new CGroupAtMissionAreaTrigger(crcGroup));
}

CGroupAtMissionAreaTrigger::CGroupAtMissionAreaTrigger(CRC crcGroup) : CTriggerExpression(true), _crcGroup(crcGroup) {}

bool CGroupAtMissionAreaTrigger::Update(float fDelta) {
    CGroup *pGroup = CGroupManager::Get().GetGroup(_crcGroup);
    return pGroup && pGroup->AtMissionArea();
}

void CGroupAtMissionAreaTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteCRC(_crcGroup); break;
    case LSP_LOAD: _crcGroup = pStream->ReadCRC(); break;
    default: break;
    }
}

CGroupAtMissionAreaTrigger::CGroupAtMissionAreaTrigger() : CTriggerExpression(true), _crcGroup() {}  // inlined

void CGroupAtMissionAreaTrigger::Clear() {}

void CGroupAtMissionAreaTrigger::Reset() {}

CExpression *CGroupAtMissionAreaTrigger::CreateInstance(CBitStream *pStream) {
    return new CGroupAtMissionAreaTrigger();
}

CRC CGroupAtMissionAreaTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CGroupAtMissionAreaTrigger::GetDebugName() const {
    return "CGroupAtMissionAreaTrigger";
}

}  // namespace fswth
