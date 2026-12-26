#include "fswth/managers/CScoreManager.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/gameplayobjects/CManualTriggerActivator.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CManualTriggerActivator::CManualTriggerActivator() {
    _pTriggerArea = nullptr;
    _objectType = MAN_TRIG_ACT;
    CManualTriggerActivator::ClearData();
}

CManualTriggerActivator::CManualTriggerActivator(int iID) : CBaseObject(iID) {
    _pTriggerArea = nullptr;
    _objectType = MAN_TRIG_ACT;
    CManualTriggerActivator::ClearData();
}

CManualTriggerActivator::~CManualTriggerActivator() {
    CManualTriggerActivator::ClearData();
}

void CManualTriggerActivator::ClearData() {
    CBaseObject::ClearData();
    _cManualTrigger = CRC();
    if (_pTriggerArea) {
        _pTriggerArea->RemPassiveRef();
        _pTriggerArea = nullptr;
    }
}

void CManualTriggerActivator::Activate() {
    _bActive = true;
    MovementCursor().AddUseObject(this, _pTriggerArea, nullptr, true);
}

void CManualTriggerActivator::Deactivate() {
    _bActive = false;
    MovementCursor().RemoveUseObject(this);
}

void CManualTriggerActivator::UseObject(CCore *pUser) {
    if (CanUseObject(pUser)) {
        CManualTrigger::SetManualTrigger(_cManualTrigger, true, pUser->_cCoreName);
        Deactivate();
    }
}

bool CManualTriggerActivator::CanUseObject(CCore *pUser) {
    return pUser != nullptr;
}

void CManualTriggerActivator::SetData(CRC cManualTrigger, CRC cBoxTrigger, CRC cDescriptionKey) {
    _cManualTrigger = cManualTrigger;
    if (_pTriggerArea) {
        _pTriggerArea->RemPassiveRef();
        _pTriggerArea = nullptr;
    }
    const CTrigger tTempCapArea = CScriptManager::Get().CreateTrigger(cBoxTrigger);
    _pTriggerArea = static_cast<CBoxTrigger *>(tTempCapArea.GetExpression());
    _pTriggerArea->AddPassiveRef();
    _cDescriptionKey = cDescriptionKey;
}

void CManualTriggerActivator::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBaseObject::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteCRC(_cManualTrigger);
        pStream->WriteCRC(_cDescriptionKey);
        break;
    case LSP_TYPE_LOAD:
        _cManualTrigger = pStream->ReadCRC();
        _cDescriptionKey = pStream->ReadCRC();
        break;
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pTriggerArea);
        break;
    case LSP_LINK_LOAD:
        _pTriggerArea = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        if (_pTriggerArea)
            _pTriggerArea->AddPassiveRef();
        if (_bActive)
            MovementCursor().AddUseObject(this, _pTriggerArea, nullptr, true);
        break;
    default:
        break;
    }
}

CRC CManualTriggerActivator::GetDescriptionKey() {
    return _cDescriptionKey;
}

}  // namespace fswth
