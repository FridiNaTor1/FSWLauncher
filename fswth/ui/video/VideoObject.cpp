#include "fswth/ui/video/VideoObject.h"

#include <algorithm>

#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/ui/video/Decoder.h"
#include "fswth/ui/video/VideoManager.h"

namespace fswth {

ZeroMaterial *CVideoObject::_pMaterial;

CVideoObject::CVideoObject() {
    Initialise();
}

CVideoObject::CVideoObject(ZeroStrT<64> &filename) {
    Initialise();
    Load(filename, false);
}

CVideoObject::~CVideoObject() {
    Cleanup();
}

void CVideoObject::Load(ZeroStrT<64> &filename, bool StopAtEnd) {
    _filename = filename;
    _pdecoder = CVideoManager::Get().Create(_filename, StopAtEnd);
    if (_pdecoder) {
        _maxU = GetWidth();
        _maxV = GetHeight();
    }
}

void CVideoObject::Update(unsigned int time) {
    _bDrawBlackFrame = false;
    if (!_pdecoder)
        return;
    if (!time) {
        if (!_pdecoder->IsPaused())
            _pdecoder->Pause(true);
    } else {
        if (_pdecoder->IsPaused())
            _pdecoder->Pause(false);
        _pdecoder->Update();
        _frameCounter++;
    }
}

void CVideoObject::Submit(ZeroCamera *pCam, ZeroMatrix &mat) {
    if (_pdecoder)
        _pdecoder->Render(_pMaterial, _color);
}

void CVideoObject::SetColor(ZeroColor &color) {
    _color = color;
}

void CVideoObject::SetDimensions(float width, float height) {
    if (!_pdecoder)
        return;
    const CRect &old = _pdecoder->GetRenderRect();
    SetRect({old.left, old.top, static_cast<int>(static_cast<float>(old.left) + width),
            static_cast<int>(static_cast<float>(old.top) + height)});
}

void CVideoObject::SetRect(const CRect &rect) {
    if (_pdecoder)
        _pdecoder->SetRenderRect({std::min(rect.left, rect.right), std::min(rect.top, rect.bottom), rect.right,
                rect.bottom});
}

float CVideoObject::GetHeight() {
    return _pdecoder ? static_cast<float>(_pdecoder->_Rect.bottom - _pdecoder->_Rect.top) : 0.0f;
}

float CVideoObject::GetWidth() {
    return _pdecoder ? static_cast<float>(_pdecoder->_Rect.right - _pdecoder->_Rect.left) : 0.0f;
}

bool CVideoObject::SetCurrFrame(uint32_t framenum) {
    return _pdecoder && _pdecoder->SetCurrFrame(framenum);
}

uint32_t CVideoObject::GetCurrFrame() {
    return _pdecoder ? _pdecoder->GetCurrFrame() : 0;
}

void CVideoObject::Pause(bool flag) {
    if (_pdecoder)
        _pdecoder->Pause(flag);
}

void CVideoObject::Initialise() {
    _filename.Set("none");
    _frameCounter = 0;
    _pdecoder = nullptr;
    _bReplay = false;
    _color = ZeroColor(0xffffffff);
    _maxU = 0.0f;
    _maxV = 0.0f;
    _bDrawBlackFrame = true;
}

void CVideoObject::Cleanup() {
    CVideoManager::Get().Remove(_filename);
    CVideoManager::Get().RemoveAll();
    _pdecoder = nullptr;
}

ZeroStrT<64> &CVideoObject::GetFilename() {
    return _filename;  // inlined
}

bool CVideoObject::isEOF() {
    return !_pdecoder || _pdecoder->IsEOF();  // inlined
}

void CVideoObject::SetReplayFlag(bool bReplay) {
    _bReplay = bReplay;  // inlined
}

bool CVideoObject::GetReplayFlag() const {
    return _bReplay;  // inlined
}

void CVideoObject::MaterialInitialise() {}

}  // namespace fswth
