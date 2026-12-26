#include "fswth/script/triggers/CTimerTrigger.h"

#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CTimerTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CTimerTrigger::CreateInstance,
        "CTimerTrigger");

CTrigger CTimerTrigger::CreateTrigger(float fTime, bool bRepeat, bool bInCinemas, bool bMusicUp) {
    return CTrigger(new CTimerTrigger(fTime, bRepeat, bInCinemas, bMusicUp));
}

CTimerTrigger::CTimerTrigger(float fTime, bool bRepeat, bool bInCinemas, bool bMusicUp)
    : CTriggerExpression(true), _fCurrentTime(0.0f), _fTriggerTime(fTime), _bRepeat(bRepeat),
      _bEnabledInCinemas(bInCinemas), _bMusicUp(bMusicUp) {

}

void CTimerTrigger::Clear() {
    _fCurrentTime = 0.0f;
    _fTriggerTime = 0.0f;
    _bRepeat = false;
}

bool CTimerTrigger::Update(float fDelta) {
    // Asks for the time before this step
    const bool bDone = _fCurrentTime >= _fTriggerTime;
    if (_bEnabledInCinemas || !CCinematicManager::Get()._bCineractiveMode)
        _fCurrentTime += fDelta;
    if (_bMusicUp)
        CAIVOManager::Get().MicroEvent<CCore *>(VOMICROEVENT_PROJECTILE, nullptr);
    if (!bDone)
        return false;
    if (_bRepeat)
        _fCurrentTime -= _fTriggerTime;
    return true;
}

void CTimerTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CTriggerExpression::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteF32(_fCurrentTime);
        pStream->WriteF32(_fTriggerTime);
        pStream->WriteBit(_bRepeat);
        pStream->WriteBit(_bEnabledInCinemas);
        pStream->WriteBit(_bMusicUp);
    } else if (pass == LSP_LOAD) {
        _fCurrentTime = pStream->ReadF32();
        _fTriggerTime = pStream->ReadF32();
        _bRepeat = pStream->ReadBit();
        _bEnabledInCinemas = pStream->ReadBit();
        _bMusicUp = pStream->ReadBit();
    }
}

uint32_t CTimerTrigger::HashState() const {
    return CTriggerExpression::HashState() ^ _bRepeat ^ FloatBits(_fCurrentTime) ^ FloatBits(_fTriggerTime);
}

CTimerTrigger::CTimerTrigger() : CTimerTrigger(0.0f, false, false, false) {

}

CExpression *CTimerTrigger::CreateInstance(CBitStream *) {
    return new CTimerTrigger;
}

CRC CTimerTrigger::GetTypeID() const {
    return _crcTrigger;
}

float CTimerTrigger::GetFloat() const {
    return _fCurrentTime > _fTriggerTime ? 1.0f : _fCurrentTime / _fTriggerTime;
}

int CTimerTrigger::GetInteger() const {
    return static_cast<int>(_fTriggerTime);
}

void CTimerTrigger::Reset() {
    _fCurrentTime = 0.0f;
    Set(Update(0.0f));
}

const char *CTimerTrigger::GetDebugName() const {
    return "CTimerTrigger";
}

}  // namespace fswth
