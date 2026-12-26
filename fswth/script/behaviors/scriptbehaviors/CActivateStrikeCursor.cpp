#include "fswth/script/behaviors/scriptbehaviors/CActivateStrikeCursor.h"

#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CSpecialAssetTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateStrikeCursor> g_CActivateStrikeCursor("[CActivateStrikeCursorDescriptor]");
[[maybe_unused]] static CRC crcOnActivateCursor = RegisterScriptAction<CActivateStrikeCursor>(&CActivateStrikeCursor::OnActivateCursor, CRC("CActivateStrikeCursor::OnActivateCursor"));
[[maybe_unused]] static CRC crcOnCursorHit = RegisterScriptAction<CActivateStrikeCursor>(&CActivateStrikeCursor::OnCursorHit, CRC("CActivateStrikeCursor::OnCursorHit"));

CActivateStrikeCursor::CActivateStrikeCursor() {
    _crcManualTrigger = CRC();
    _crcTargetZone = CRC();
    _bUseTriggerList = false;
    _pTargetBox = nullptr;
}

CActivateStrikeCursor::~CActivateStrikeCursor() {
    if (_pTargetBox) {
        MovementCursor().RemoveTargetTrigger(_pTargetBox);
        _pTargetBox->RemPassiveRef();
    }
}

void CActivateStrikeCursor::OnActivate(bool Activated) {
    if (_bUseTriggerList)
        _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    else
        _tActivate = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, crcOnActivateCursor, _tActivate, 0.0f);
}

bool CActivateStrikeCursor::OnActivateCursor() {
    _tTargetZone = CScriptManager::Get().CreateTrigger(_crcTargetZone);
    _pTargetBox = static_cast<CBoxTrigger *>(_tTargetZone.GetExpression());
    if (_pTargetBox) {
        _pTargetBox->AddPassiveRef();
        MovementCursor().AddTargetTrigger(_pTargetBox);
    }
    CreateScriptAction(this, crcOnCursorHit, CSpecialAssetTrigger::CreateTrigger(), 0.0f);
    return false;
}

bool CActivateStrikeCursor::OnCursorHit() {
    CManualTrigger::SetManualTrigger(_crcManualTrigger, true, CRC());
    if (_pTargetBox) {
        MovementCursor().RemoveTargetTrigger(_pTargetBox);
        _pTargetBox->RemPassiveRef();
        // The original keeps the pointer and drops the reference again in the destructor.
        _pTargetBox = nullptr;
    }
    return false;
}

void CActivateStrikeCursor::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("ManualTrigger", sToken))
        _crcManualTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("TargetZoneTrigger", sToken))
        _crcTargetZone = GetCRC(buf);
    else if (!str::CompareNoCase("UseTriggerList", sToken))
        _bUseTriggerList = GetInt(buf) == 1;
}

void CActivateStrikeCursor::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        SavePtr(pStream, _pTargetBox);
    } else if (pass == LSP_LINK_LOAD) {
        _pTargetBox = static_cast<CBoxTrigger *>(LoadPtr(pStream));
    } else if (pass == LSP_LOAD && _pTargetBox) {
        _pTargetBox->AddPassiveRef();
        MovementCursor().AddTargetTrigger(_pTargetBox);
    }
}

CScriptAction *CActivateStrikeCursor::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateStrikeCursor::GetDebugName() const {
    return "CActivateStrikeCursor";
}

}  // namespace fswth
