#include "fswth/script/behaviors/CCreateMoveCursorTrigger.h"

#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/player_view.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

static constexpr TCursorType ANY_CURSOR = static_cast<TCursorType>(-1);

[[maybe_unused]] static CBehaviorFactoryT<CCreateMoveCursorTrigger> g_CCreateMoveCursorTrigger("[CCreateMoveCursorTriggerDescriptor]");
[[maybe_unused]] static CRC crcOnDetectStateTrue = RegisterScriptAction<CCreateMoveCursorTrigger>(&CCreateMoveCursorTrigger::OnDetectStateTrue, CRC("CCreateMoveCursorTrigger::OnDetectStateTrue"));
[[maybe_unused]] static CRC crcOnDetectStateFalse = RegisterScriptAction<CCreateMoveCursorTrigger>(&CCreateMoveCursorTrigger::OnDetectStateFalse, CRC("CCreateMoveCursorTrigger::OnDetectStateFalse"));

CCreateMoveCursorTrigger::CCreateMoveCursorTrigger() {
    _cManualTriggerName = CRC();
    _pBox = nullptr;
    _state = ANY_CURSOR;
}

CCreateMoveCursorTrigger::~CCreateMoveCursorTrigger() {
    if (_pBox) {
        _pBox->RemActiveRef();
        _pBox->RemPassiveRef();
    }
}

bool CCreateMoveCursorTrigger::Setup() {
    return true;
}

void CCreateMoveCursorTrigger::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    {
        CTrigger tBox = CScriptManager::Get().CreateTrigger(_cBoxTrigger);
        _pBox = static_cast<CBoxTrigger *>(tBox.GetExpression());
        // The original takes its references only after the trigger object has let go of the box.
        if (_pBox) {
            _pBox->AddActiveRef();
            _pBox->AddPassiveRef();
        }
    }
    _tAlways = CManualTrigger::CreateTrigger(true, true, CRC());
    if (!bActivated)
        return;
    CreateScriptAction(this, crcOnDetectStateTrue, CCondition(_tAlways), 0.0f);
    CreateScriptAction(this, crcOnDetectStateFalse, CCondition(_tAlways), 0.0f);
}

void CCreateMoveCursorTrigger::SetManualTrigger(bool bValue) {
    CManualTrigger::SetManualTrigger(_cManualTriggerName, bValue, CRC());
}

bool CCreateMoveCursorTrigger::OnDetectStateTrue() {
    if (!DetectCursorState())
        return true;
    SetManualTrigger(true);
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDetectStateFalse, CCondition(_tAlways), 0.0f);
    return false;
}

bool CCreateMoveCursorTrigger::OnDetectStateFalse() {
    if (DetectCursorState())
        return true;
    SetManualTrigger(false);
    KillAllScriptActions(this);
    CreateScriptAction(this, crcOnDetectStateTrue, CCondition(_tAlways), 0.0f);
    return false;
}

bool CCreateMoveCursorTrigger::DetectCursorState() {
    return player_view::Any([&](const player_view::View &view) {
        if (!view.Has(player_view::MOVE_CURSOR) || (_pBox && !_pBox->PointInside(view.cursorPos, nullptr)))
            return false;
        return _state == ANY_CURSOR || view.cursorType == _state;
    }, _pBox ? player_view::CURSOR : 0u);
}

TCursorType CCreateMoveCursorTrigger::GetStateFromCRC(CRC cState) {
    static const struct {
        CRC cName;
        TCursorType eType;
    } s_Names[] = {
            {CRC("stairs"), STAIRS_CURSOR_TYPE}, {CRC("corner"), CORNER_CURSOR_TYPE}, {CRC("casevac"), CASEVAC_CURSOR_TYPE},
            {CRC("window"), WINDOW_CURSOR_TYPE}, {CRC("cover"), COVER_CURSOR_TYPE}, {CRC("door"), DOOR_CURSOR_TYPE},
            {CRC("aid"), AID_CURSOR_TYPE}, {CRC("ammo"), AMMO_CURSOR_TYPE}, {CRC("casevac_ammo"), CASEVAC_AMMO_CURSOR_TYPE},
            {CRC("save_point"), SAVE_POINT_CURSOR_TYPE}, {CRC("temp_no_go"), TEMP_NO_GO_CURSOR_TYPE},
            {CRC("perm_no_go"), PERM_NO_GO_CURSOR_TYPE}, {CRC("default_move"), MOVEMENT_CURSOR_TYPE},
    };
    for (const auto &entry : s_Names) {
        if (entry.cName == cState)
            return entry.eType;
    }
    return ANY_CURSOR;
}

void CCreateMoveCursorTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pBox);
    } else if (pass == LSP_LINK_LOAD) {
        _pBox = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
        if (_pBox) {
            _pBox->AddActiveRef();
            _pBox->AddPassiveRef();
        }
    }
}

void CCreateMoveCursorTrigger::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ManualTrigger", sToken))
        _cManualTriggerName = GetCRC(buf);
    else if (!str::CompareNoCase("BoxTrigger", sToken))
        _cBoxTrigger = GetCRC(buf);
    else if (!str::CompareNoCase("CursorType", sToken))
        _state = GetStateFromCRC(GetCRC(buf));
}

CScriptAction *CCreateMoveCursorTrigger::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

bool CCreateMoveCursorTrigger::DetectButtonDown() {
    UNPORTED_RETURN("CCreateMoveCursorTrigger::DetectButtonDown", bool);  // inlined
}

bool CCreateMoveCursorTrigger::DetectGroupSelected() {
    UNPORTED_RETURN("CCreateMoveCursorTrigger::DetectGroupSelected", bool);  // inlined
}

const char *CCreateMoveCursorTrigger::GetDebugName() const {
    return "CCreateMoveCursorTrigger";
}

}  // namespace fswth
