#include "fswth/script/triggers/CCELevelTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CCELevelTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CCELevelTrigger::CreateInstance,
        "CCELevelTrigger");

CTrigger CCELevelTrigger::CreateTrigger(float fMin, float fMax, CRC crcObserver, CRC crcTarget) {
    return CTrigger(new CCELevelTrigger(fMin, fMax, crcObserver, crcTarget));
}

CCELevelTrigger::CCELevelTrigger(float fMin, float fMax, CRC crcObserver, CRC crcTarget)
    : CTriggerExpression(true), _fMin(fMin), _fMax(fMax), _crcTarget(crcTarget), _crcObserver(crcObserver) {}

bool CCELevelTrigger::Update(float fDelta) {
    // Only the levels of a group's threats are looked at: for a single target the original finds the script and stops there
    if (_crcTarget != CRC("ALL_THREATS") || _crcObserver == CRC("God"))
        return false;
    CGroup *pGroup = CGroupManager::Get().GetGroup(_crcObserver);
    return pGroup && pGroup->CheckAllThreatsCE(_fMin, _fMax);
}

void CCELevelTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE:
        pStream->WriteF32(_fMax);
        pStream->WriteF32(_fMin);
        pStream->WriteCRC(_crcObserver);
        pStream->WriteCRC(_crcTarget);
        break;
    case LSP_LOAD:
        _fMax = pStream->ReadF32();
        _fMin = pStream->ReadF32();
        _crcObserver = pStream->ReadCRC();
        _crcTarget = pStream->ReadCRC();
        break;
    default: break;
    }
}

CCELevelTrigger::CCELevelTrigger()
    : CTriggerExpression(true), _fMin(), _fMax(), _crcTarget(), _crcObserver() {}  // inlined

void CCELevelTrigger::Clear() {}

void CCELevelTrigger::Reset() {}

CExpression *CCELevelTrigger::CreateInstance(CBitStream *pStream) {
    return new CCELevelTrigger();
}

CRC CCELevelTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CCELevelTrigger::GetDebugName() const {
    return "CCELevelTrigger";
}

}  // namespace fswth
