#include "fswth/script/behaviors/scriptbehaviors/CActivateCursor.h"

#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CManualTriggerActivator.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateCursor> g_CActivateCursor("[CActivateCursorDescriptor]");
[[maybe_unused]] static CRC crcExitCursor("Exit Cursor");
[[maybe_unused]] static CRC crcTempNoGoCursor("Temporary No Go");
[[maybe_unused]] static CRC crcPermNoGoCursor("Permanent No Go");
[[maybe_unused]] static CRC crcActivateManualTrigger("Activate Manual Trigger");
[[maybe_unused]] static CRC crcOnHide = RegisterScriptAction<CActivateCursor>(&CActivateCursor::OnHide,
        CRC("CActivateCursor::OnHide"));

CActivateCursor::CActivateCursor() {
    _crcType = crcTempNoGoCursor;
    _crcAreaBoxTrigger = CRC();
    _crcHideTrigger = CRC();
    _bCursorActive = false;
    _pAreaBoxTrigger = nullptr;
    _pActivator = nullptr;
    _cTextCRC = CRC();
    // Unset in the original
    _bCommonCinematic = false;
}

CActivateCursor::~CActivateCursor() {
    if (!_pAreaBoxTrigger)
        return;
    _pAreaBoxTrigger->RemPassiveRef();
    if (_crcType == crcExitCursor)
        MovementCursor().RemoveExitTrigger(_pAreaBoxTrigger);
    else if (_crcType == crcTempNoGoCursor)
        MovementCursor().RemoveTempNoGoTrigger(_pAreaBoxTrigger);
    else if (_crcType == crcPermNoGoCursor)
        MovementCursor().RemovePermNoGoTrigger(_pAreaBoxTrigger);
}

void CActivateCursor::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    const CTrigger tArea = CScriptManager::Get().CreateTrigger(_crcAreaBoxTrigger);
    _pAreaBoxTrigger = static_cast<CBoxTrigger *>(tArea.GetExpression());
    if (_pAreaBoxTrigger)
        _pAreaBoxTrigger->AddPassiveRef();
    _tHideTrigger = CScriptManager::Get().CreateTrigger(_crcHideTrigger);
    _bCursorActive = true;
    if (_pAreaBoxTrigger) {
        if (_crcType == crcExitCursor) {
            MovementCursor()._bLevelComplete = true;
            MovementCursor().AddExitTrigger(_pAreaBoxTrigger);
        } else if (_crcType == crcTempNoGoCursor) {
            MovementCursor().AddTempNoGoTrigger(_pAreaBoxTrigger, _crcCinematic, _bCommonCinematic, false);
        } else if (_crcType == crcPermNoGoCursor) {
            MovementCursor().AddPermNoGoTrigger(_pAreaBoxTrigger, _crcCinematic, _bCommonCinematic);
        } else if (_crcType == crcActivateManualTrigger) {
            if (!_pActivator) {
                _pActivator = CScriptManager::Get()._pMPGameManager->CreateManualTriggerActivator();
                _pActivator->SetData(_cManualTrigger, _crcAreaBoxTrigger, _cTextCRC);
            }
            _pActivator->Activate();
        }
    }
    CreateScriptAction(this, crcOnHide, _tHideTrigger, 0.0f);
}

void CActivateCursor::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pAreaBoxTrigger);
        break;
    case LSP_LINK_LOAD:
        _pAreaBoxTrigger = static_cast<CBoxTrigger *>(LoadPtr(pStream));
        if (_pAreaBoxTrigger)
            _pAreaBoxTrigger->AddPassiveRef();
        break;
    case LSP_SAVE:
        pStream->WriteBit(_bCursorActive);
        break;
    case LSP_LOAD:
        _bCursorActive = pStream->ReadBit();
        if (!_bCursorActive || !_pAreaBoxTrigger)
            break;
        if (_crcType == crcExitCursor) {
            MovementCursor()._bLevelComplete = true;
            MovementCursor().AddExitTrigger(_pAreaBoxTrigger);
        } else if (_crcType == crcTempNoGoCursor) {
            MovementCursor().AddTempNoGoTrigger(_pAreaBoxTrigger, _crcCinematic, _bCommonCinematic, false);
        } else if (_crcType == crcPermNoGoCursor) {
            MovementCursor().AddPermNoGoTrigger(_pAreaBoxTrigger, _crcCinematic, _bCommonCinematic);
        }
        break;
    default:
        break;
    }
}

bool CActivateCursor::OnHide() {
    _bCursorActive = false;
    // A permanent no-go area stays.
    if (_crcType == crcExitCursor)
        MovementCursor().RemoveExitTrigger(_pAreaBoxTrigger);
    else if (_crcType == crcTempNoGoCursor)
        MovementCursor().RemoveTempNoGoTrigger(_pAreaBoxTrigger);
    else if (_crcType == crcActivateManualTrigger && _pActivator)
        _pActivator->Deactivate();
    return false;
}

void CActivateCursor::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Type", sToken)) {
        _crcType = GetCRC(buf);
    } else if (!str::CompareNoCase("Area", sToken)) {
        _crcAreaBoxTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("HideTrigger", sToken)) {
        _crcHideTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("Cinematic", sToken)) {
        _crcCinematic = GetCRC(buf);
    } else if (!str::CompareNoCase("EventCinematic", sToken)) {
        _bCommonCinematic = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("ManualTrigger", sToken)) {
        _cManualTrigger = GetCRC(buf);
    } else if (!str::CompareNoCase("textCRC", sToken)) {
        _cTextCRC = GetCRC(buf);
        if (_cTextCRC == CRC("<None>"))
            _cTextCRC = CRC();
    }
}

CScriptAction *CActivateCursor::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
