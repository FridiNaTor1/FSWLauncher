#include "fswth/script/gameplayobjects/CGameplayTimer.h"

#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/main/Constants.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/ui/UICompass.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

CGameplayTimerData::CGameplayTimerData() {
    _fRemainingTime = 0.0f;
    _cEndTrigger = 0;
    _fMsg1Time = 0.0f;
    _fMsg2Time = 0.0f;
    _cMsg1Key = 0;
    _cMsg2Key = 0;
    _cMsg1Cinema = 0;
    _cMsg2Cinema = 0;
    _cMsg1Trigger = 0;
    _cMsg2Trigger = 0;
    _bMsg1Highlight = false;
    _bMsg2Highlight = false;
    _bMsg1Activated = false;
    _bMsg2Activated = false;
}

void CGameplayTimerData::ClearData() {
    _fRemainingTime = 0.0f;
    _cEndTrigger = 0;
    _fMsg1Time = 0.0f;
    _fMsg2Time = 0.0f;
    _cMsg1Key = 0;
    _cMsg2Key = 0;
    _cMsg1Cinema = 0;
    _cMsg2Cinema = 0;
    _cMsg1Trigger = 0;
    _cMsg2Trigger = 0;
    _bMsg1Highlight = false;
    _bMsg2Highlight = false;
    _bMsg1Activated = false;
    _bMsg2Activated = false;
}

CGameplayTimer::CGameplayTimer() {
    CGameplayTimer::ClearData();
}

CGameplayTimer::CGameplayTimer(int iID) : CBaseObject(iID) {
    CGameplayTimer::ClearData();
}

void CGameplayTimer::ClearData() {
    _cName = CRC();
    _bActive = true;
    _data._fRemainingTime = 0.0f;
    _data._cEndTrigger = CRC();
    _data._fMsg1Time = 0.0f;
    _data._fMsg2Time = 0.0f;
    _data._cMsg1Key = CRC();
    _data._cMsg2Key = CRC();
    _data._cMsg1Cinema = CRC();
    _data._cMsg2Cinema = CRC();
    _data._cMsg1Trigger = CRC();
    _data._cMsg2Trigger = CRC();
    _data._bMsg1Highlight = false;
    _data._bMsg2Highlight = false;
    _data._bMsg1Activated = false;
    _data._bMsg2Activated = false;
    _objectType = TIMER;
}

CGameplayTimer::~CGameplayTimer() {}

void CGameplayTimer::Update(float fElapsedTime) {
    UpdateTimerDisplay();
    if (!_bActive)
        return;
    const auto Set = [](CRC cTrigger) {
        if (cTrigger != NO_VALUE && cTrigger != 0)
            CManualTrigger::SetManualTrigger(cTrigger, true, CRC());
    };
    _data._fRemainingTime -= fElapsedTime;
    if (_data._fRemainingTime <= 0.0f) {
        _data._fRemainingTime = 0.0f;
        Set(_data._cEndTrigger);
        Deactivate();
    }
    if (_data._fRemainingTime <= _data._fMsg1Time && !_data._bMsg1Activated) {
        _data._bMsg1Activated = true;
        Set(_data._cMsg1Trigger);
    }
    if (_data._fRemainingTime <= _data._fMsg2Time && !_data._bMsg2Activated) {
        _data._bMsg2Activated = true;
        Set(_data._cMsg2Trigger);
    }
}

void CGameplayTimer::UpdateTimerDisplay() {
    if (!_bActive) {
        local_players::ForEach([] { CUICompass::Get().SetUseAltText(false); });
        return;
    }
    const int iSeconds = static_cast<int>(_data._fRemainingTime);
    ZeroWideStrT<32> timeBuffer;
    timeBuffer.Printf(u"%d:%02d", iSeconds / 60, iSeconds % 60);
    ZeroWideStrT<256> msgBuffer;
    if (_data._fRemainingTime <= _data._fMsg2Time && _data._cMsg2Key != NO_VALUE && _data._cMsg2Key != 0)
        msgBuffer.Printf(u"%s", LocationGetString(_data._cMsg2Key));
    else if (_data._fRemainingTime <= _data._fMsg1Time && _data._cMsg1Key != NO_VALUE && _data._cMsg1Key != 0)
        msgBuffer.Printf(u"%s", LocationGetString(_data._cMsg1Key));
    local_players::ForEach([&] {
        CUICompass::Get().SetAltDistanceText(const_cast<wchar *>(timeBuffer.GetString()));
        CUICompass::Get().SetAltObjectiveText(const_cast<wchar *>(msgBuffer.GetString()));
        CUICompass::Get().SetUseAltText(true);
    });
}

void CGameplayTimer::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBaseObject::LoadSave(pStream, pass);
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteF32(_data._fRemainingTime);
        pStream->WriteCRC(_data._cEndTrigger);
        pStream->WriteF32(_data._fMsg1Time);
        pStream->WriteF32(_data._fMsg2Time);
        for (const CRC &c : {_data._cMsg1Key, _data._cMsg2Key, _data._cMsg1Cinema, _data._cMsg2Cinema,
                     _data._cMsg1Trigger, _data._cMsg2Trigger})
            pStream->WriteCRC(c);
        for (const bool b :
                {_data._bMsg1Highlight, _data._bMsg2Highlight, _data._bMsg1Activated, _data._bMsg2Activated})
            pStream->WriteBit(b);
    } else if (pass == LSP_TYPE_LOAD) {
        _data._fRemainingTime = pStream->ReadF32();
        _data._cEndTrigger = pStream->ReadCRC();
        _data._fMsg1Time = pStream->ReadF32();
        _data._fMsg2Time = pStream->ReadF32();
        for (CRC *p : {&_data._cMsg1Key, &_data._cMsg2Key, &_data._cMsg1Cinema, &_data._cMsg2Cinema,
                     &_data._cMsg1Trigger, &_data._cMsg2Trigger})
            *p = pStream->ReadCRC();
        for (bool *p : {&_data._bMsg1Highlight, &_data._bMsg2Highlight, &_data._bMsg1Activated,
                     &_data._bMsg2Activated})
            *p = pStream->ReadBit();
    }
}

void CGameplayTimer::SetData(const CGameplayTimerData &value) {
    _data = value;  // inlined
}

}  // namespace fswth
