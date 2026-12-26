#include "fswth/script/behaviors/scriptbehaviors/CSetMusicState.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/sound/CInteractiveMusic.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSetMusicState> g_CSetMusicState("[CSetMusicStateDescriptor]");
CSetMusicState *CSetMusicState::_LastSetMusicState;

CSetMusicState::CSetMusicState() {
    _bSetMinMax = false;
    _lMinIntensity = 0;
    _bSetMusic = false;
    _Next = nullptr;
    _Prev = nullptr;
    _lMaxIntensity = 10000;
    _bImmediately = true;
    _bReactivate = true;
    _bDeactivate = true;
}

CSetMusicState::~CSetMusicState() {
    Unlink();
}

void CSetMusicState::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated) {
        Setup();
        Link();
        Play();
        Finished();
        return;
    }
    Unlink();
    if (_LastSetMusicState)
        _LastSetMusicState->Play();
    else
        PlayInitMusic();
}

void CSetMusicState::Unlink() {
    if (_LastSetMusicState == this)
        _LastSetMusicState = _Prev;
    if (_Prev)
        _Prev->_Next = _Next;
    if (_Next)
        _Next->_Prev = _Prev;
    _Next = nullptr;
    _Prev = nullptr;
}

void CSetMusicState::Link() {
    Unlink();
    // A state that is not set again goes when the next one comes.
    if (_LastSetMusicState && !_LastSetMusicState->_bReactivate)
        _LastSetMusicState->Unlink();
    _Prev = _LastSetMusicState;
    if (_Prev)
        _Prev->_Next = this;
    _LastSetMusicState = this;
}

int CSetMusicState::GetMaxIntensity() {
    if (_bSetMinMax)
        return _lMaxIntensity;
    return _Prev ? _Prev->GetMaxIntensity() : 10000;
}

int CSetMusicState::GetMinIntensity() {
    if (_bSetMinMax)
        return _lMinIntensity;
    return _Prev ? _Prev->GetMinIntensity() : 0;
}

bool CSetMusicState::GetImmediately() {
    if (_bSetMusic)
        return _bImmediately;
    return _Prev ? _Prev->GetImmediately() : true;
}

CRC CSetMusicState::GetMusic() {
    if (_bSetMusic)
        return _crcMusic;
    return _Prev ? _Prev->GetMusic() : CInteractiveMusic::Get().GetInitMusic();
}

void CSetMusicState::Play() {
    CInteractiveMusic &music = CInteractiveMusic::Get();
    music.SetMaxIntensity(GetMaxIntensity() * 100);
    music.SetMinIntensity(GetMinIntensity() * 100);
    const CRC crcMusic = GetMusic();
    if (crcMusic.GetCRC())
        music.Play(crcMusic, GetImmediately());
    else
        music.Stop(GetImmediately());
}

void CSetMusicState::PlayInitMusic() {
    CInteractiveMusic &music = CInteractiveMusic::Get();
    music.SetMaxIntensity(10000);
    music.SetMinIntensity(0);
    if (music.GetInitMusic().GetCRC())
        music.Play(music.GetInitMusic(), true);
    else
        music.Stop(true);
}

void CSetMusicState::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _Prev);
        SavePtr(pStream, _Next);
        break;
    case LSP_LINK_LOAD:
        _Prev = static_cast<CSetMusicState *>(LoadPtr(pStream));
        _Next = static_cast<CSetMusicState *>(LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteBit(_LastSetMusicState == this);
        break;
    case LSP_LOAD:
        if (pStream->ReadBit()) {
            _LastSetMusicState = this;
            Play();
        }
        break;
    default:
        break;
    }
}

void CSetMusicState::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("SetMinMax", sToken))
        _bSetMinMax = GetInt(buf) == 1;
    else if (!str::CompareNoCase("MaxIntensity", sToken))
        _lMaxIntensity = GetInt(buf);
    else if (!str::CompareNoCase("MinIntensity", sToken))
        _lMinIntensity = GetInt(buf);
    else if (!str::CompareNoCase("SetMusic", sToken))
        _bSetMusic = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Immediately", sToken))
        _bImmediately = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Music", sToken))
        _crcMusic = GetCRC(buf);
}

CScriptAction *CSetMusicState::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetMusicState::GetDebugName() const {
    return "CSetMusicState";
}

}  // namespace fswth
