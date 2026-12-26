#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CCreditsManager {
public:
    static CCreditsManager &Get();
    CCreditsManager(const CCreditsManager &) = default;
    CCreditsManager();
    ~CCreditsManager();
    bool Setup();
    void Cleanup();
    void Start(bool bBios);
    bool Update(float dt);
    void Render();
    bool HasCredits();
    bool IsFinished();
    void InitBios();
    bool ChangeSelectedBios(bool inc);
    CRC GetCurrentBiosImage();
    CRC GetCurrentBiosText();
    bool IsAlive(CRC);
    CCreditsManager &operator=(const CCreditsManager &) = default;

    char *_Credits;
    int _Size;
    int _LineCount;
    int _CurIndex;
    int _CurLine;
    float _fPosY;
    bool _bBios;
    int _Height;
    float _fOffset;
    CUIFont *_pFont;
    CUIFont *_pBigFont;
    int _Bio;
    CRC _crcImages[11];
    CRC _crcDescription[11];
};

}  // namespace fswth
