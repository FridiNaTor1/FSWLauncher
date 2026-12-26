#pragma once
#include "fswth/fwd.h"

namespace fswth {

namespace SplashScreen {

class TgaHeader {
public:
    enum TgaImageType : int {
        RA_TGA_NO_IMAGE_DATA, RA_TGA_COLOR_MAPPED, RA_TGA_TRUE_COLOR, RA_TGA_BLACK_AND_WHITE,
    };

    TgaHeader(const unsigned char *);
    short GetIDLength();
    bool HasColorMap();
    SplashScreen::TgaHeader::TgaImageType GetImageType();
    bool IsRLE();
    short GetFirstEntryIndex();
    short GetColorMapLength();
    unsigned char GetColorMapEntrySize();
    short GetOriginX();
    short GetOriginY();
    short GetWidth();
    short GetHeight();
    unsigned char GetPixelDepth();
    unsigned char GetAttributeBitsPerPixel();
    bool IsRightToLeft();
    bool IsTopToBottom();
    short GetShortAt(int);

    const unsigned char *pHeader;
};

bool Read(const unsigned char *pInput, unsigned char *pOutput);
void Display(const void *pTgaData);

}  // namespace SplashScreen

}  // namespace fswth
