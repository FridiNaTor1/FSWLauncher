#include "fswth/managers/CCreditsManager.h"

#include <algorithm>
#include <cstring>
#include <string>

#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {


CCreditsManager &CCreditsManager::Get() {
    static CCreditsManager manager;
    return manager;
}

CCreditsManager::CCreditsManager() {
    _Credits = nullptr;
    _Size = 0;
    _LineCount = 0;
    _pFont = nullptr;
    _pBigFont = nullptr;
    _Height = 0;
    _bBios = false;
}

bool CCreditsManager::Setup() {
    Cleanup();
    ZeroFile file("credits.dat", "rt");
    const int size = file.Size();
    if (size > 0) {
        _Credits = new char[static_cast<size_t>(size) + 1];
        _Size = size;
        std::memcpy(_Credits, file.GetBuffer(), static_cast<size_t>(size));
        _Credits[size] = 0;
        _LineCount = 1;
        for (int i = 0; i < size; i++)
            if (_Credits[i] == '\n') {
                _Credits[i] = 0;
                _LineCount++;
            }
        _pFont = CUIFont::GetFont(CRC("MyriadWebBold12"));
        _pBigFont = CUIFont::GetFont(CRC("MyriadWebBold14"));
        Start(_bBios);
    }
    return true;
}

void CCreditsManager::Cleanup() {
    delete[] _Credits;
    _Credits = nullptr;
    _Size = 0;
    _LineCount = 0;
    _bBios = false;
}

void CCreditsManager::Start(bool bBios) {
    _fPosY = static_cast<float>(-_Height);
    _CurIndex = 0;
    _CurLine = 0;
    _bBios = bBios;
    if (!bBios) {
        _Height = 480;
        _fOffset = 0.0f;
        return;
    }
    _Height = 171;
    _fOffset = 309.0f;
    _Bio = 0;
    // who fell in the campaign has another text
    static const struct {
        const char *image, *character, *text;
    } BIOS[11] = {
        {"SHL_CREDITS_Daniels_and_Co", nullptr, "Daniels"}, {"SHL_CREDITS_Daniels_and_Co", "Lefkowitz", "Lefkowitz"},
        {"SHL_CREDITS_Daniels_and_Co", "Achmed", "Achmed"}, {"SHL_CREDITS_Daniels_and_Co", "Silverman", "Silverman"},
        {"SHL_CREDITS_Daniels_and_Co", "CFAlphaTL", "Sims"}, {"SHL_CREDITS_MENDEZ_DEVEREUX_SHEHADI", "Mendez", "Mendez"},
        {"SHL_CREDITS_MENDEZ_DEVEREUX_SHEHADI", "Devereux", "Devereux"},
        {"SHL_CREDITS_MENDEZ_DEVEREUX_SHEHADI", "Shehadi", "Shehadi"}, {"SHL_CREDITS_DWIGHT_ELWOOD", "Jensen", "Jensen"},
        {"SHL_CREDITS_DWIGHT_ELWOOD", "Martz", "Martz"}, {"SHL_CREDITS_CROSS", "CFBravoTL", "Black"},
    };
    for (int i = 0; i < 11; i++) {
        const bool alive = !BIOS[i].character || IsAlive(CRC(BIOS[i].character));
        _crcImages[i] = CRC(BIOS[i].image);
        _crcDescription[i] = CRC((std::string("UI.Shell.Bios.") + BIOS[i].text + (alive ? "" : "C")).c_str());
    }
}

bool CCreditsManager::Update(float dt) {
    if (!_Credits)
        return false;
    _fPosY += std::min(static_cast<float>(_Height) * 0.11111111f, 20.0f) * dt;
    return true;
}

void CCreditsManager::Render() {
    if (!_Credits)
        return;
    const int height = _pFont->GetHeight(true);
    int line = static_cast<int>(_fPosY) / height;
    if (line >= _LineCount)
        return;
    while (_CurLine < line && _CurLine < _LineCount) {
        _CurIndex += str::Len(_Credits + _CurIndex) + 1;
        _CurLine++;
    }
    const int last = std::min(_Height / height + 1 + line, _LineCount - 1);
    const char *text = _Credits + _CurIndex;
    ZeroColor color = ZeroColor::WHITE;
    for (line = std::max(line, 0); line <= last; line++) {
        const float y = static_cast<float>(height * line) - _fPosY;
        if (_bBios) {
            // fades in over the lowest three quarters and out over the first
            float fade = y / static_cast<float>(_Height) - 0.25f;
            fade = fade >= 0.0f ? fade * 1.3333334f : fade * 4.0f * fade * 4.0f;
            color.a = static_cast<unsigned char>(std::max(1.0f - fade, 0.0f) * 255.0f);
        }
        CUIFont *pFont = _pFont;
        if (*text == '#') {
            pFont = _pBigFont;
            text++;
        }
        const int size = pFont->GetHeight(true);
        if (*text == '@')
            pFont->DrawEx(LocationGetString(CRC(text + 1)), 50.0f, y + _fOffset, 540, size, color, 0x44, ZeroColor(0xff000000), -1);
        else if (*text)
            pFont->DrawEx(text, 50.0f, y + _fOffset, 540, size, color, 0x44, ZeroColor(0xff000000), -1);
        text += str::Len(text) + 1;
    }
}

bool CCreditsManager::HasCredits() {
    return _Credits != nullptr;
}

bool CCreditsManager::IsFinished() {
    return !_Credits || !_pFont || !_pBigFont || static_cast<int>(_fPosY) / _pFont->GetHeight(true) >= _LineCount;
}

bool CCreditsManager::ChangeSelectedBios(bool inc) {
    _Bio = (_Bio + (inc ? 1 : 10)) % 11;
    return true;
}

CRC CCreditsManager::GetCurrentBiosImage() {
    return _crcImages[_Bio];
}

CRC CCreditsManager::GetCurrentBiosText() {
    return _crcDescription[_Bio];
}

bool CCreditsManager::IsAlive(CRC crcCharacter) {
    ZeroList<CRC> deadCoreList;
    CSpawnManager::Get()._replacementTracker.GetFinalDeadCoreList(deadCoreList);
    for (auto *node = deadCoreList.first; node; node = node->next)
        if (node->info == crcCharacter)
            return false;
    return true;
}

CCreditsManager::~CCreditsManager() {
    Cleanup();
}

void CCreditsManager::InitBios() {}

}  // namespace fswth
