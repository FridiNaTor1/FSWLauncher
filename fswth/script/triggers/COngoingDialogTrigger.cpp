#include "fswth/script/triggers/COngoingDialogTrigger.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC COngoingDialogTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        COngoingDialogTrigger::CreateInstance, "COngoingDialogTrigger");

CTrigger COngoingDialogTrigger::CreateTrigger(int dialogID) {
    return CTrigger(new COngoingDialogTrigger(dialogID));
}

COngoingDialogTrigger::COngoingDialogTrigger(int dialogID) : CTriggerExpression(true), _dialogID(dialogID) {}

void COngoingDialogTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_SAVE: pStream->WriteI16(_dialogID); break;
    case LSP_LOAD: _dialogID = pStream->ReadI16(); break;
    default: break;
    }
}

bool COngoingDialogTrigger::Update(float fDelta) {
    return CCinematicManager::Get().HasOngoingDialog(_dialogID);
}

COngoingDialogTrigger::COngoingDialogTrigger() : CTriggerExpression(true), _dialogID() {}  // inlined

void COngoingDialogTrigger::Clear() {}

CExpression *COngoingDialogTrigger::CreateInstance(CBitStream *pStream) {
    return new COngoingDialogTrigger();
}

CRC COngoingDialogTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
