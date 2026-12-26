#include "fswth/main/SplashScreen.h"

#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroSurface.h"

namespace fswth {

// A 640 x 480 Targa picture into a 32 bit buffer of the same size. Black stays what it was in the uncompressed one.
bool SplashScreen::Read(const unsigned char *pInput, unsigned char *pOutput) {
    TgaHeader header(pInput);
    const int depth = header.GetPixelDepth();
    if (depth != 8 && depth != 24 && depth != 32)
        return false;
    const unsigned char *data = pInput + 18 + header.GetIDLength();
    if (header.HasColorMap())  // read over; no picture uses it
        data += header.GetColorMapLength() * (header.GetColorMapEntrySize() / 8);
    const int width = header.GetWidth(), height = header.GetHeight();
    const auto put = [&](int pixel, const unsigned char *bgr, int size) {
        const int y = header.IsTopToBottom() ? pixel / width : height - 1 - pixel / width;
        unsigned char *out = pOutput + (y * width + pixel % width) * 4;
        for (int i = 0; i < 4; i++)
            out[i] = i < size ? bgr[i] : 0;
    };
    const int pixels = width * height;
    if (!header.IsRLE()) {
        for (int i = 0; i + 1 < pixels; i += 2, data += 6)
            if (data[0] || data[1] || data[2] || data[3] || data[4] || data[5]) {
                put(i, data, 3);
                put(i + 1, data + 3, 3);
            }
        return true;
    }
    const int size = (depth + 7) / 8;
    for (int i = 0; i < pixels;) {
        const int code = *data++, count = (code & 0x7f) + 1;
        if (i + count > pixels)
            return false;
        for (int k = 0; k < count; k++, i++) {
            put(i, data, size);
            if (code < 0x80 || k == count - 1)
                data += size;
        }
    }
    return true;
}

void SplashScreen::Display(const void *pTgaData) {
    ZeroSurface *front = XBVideo::GetVideo()->GetFrontbuffer();
    auto *output = front ? static_cast<unsigned char *>(front->Lock(0x80000040)) : nullptr;
    if (!output)
        return;
    Read(static_cast<const unsigned char *>(pTgaData), output);
    front->Unlock(0);
    XBVideo::GetVideo()->ShowFrontbuffer();
}

SplashScreen::TgaHeader::TgaHeader(const unsigned char *pData) : pHeader(pData) {
}

short SplashScreen::TgaHeader::GetIDLength() {
    return pHeader[0];
}

bool SplashScreen::TgaHeader::HasColorMap() {
    return pHeader[1] == 1;
}

SplashScreen::TgaHeader::TgaImageType SplashScreen::TgaHeader::GetImageType() {
    return static_cast<TgaImageType>(pHeader[2] & 7);
}

bool SplashScreen::TgaHeader::IsRLE() {
    return pHeader[2] & 8;
}

short SplashScreen::TgaHeader::GetFirstEntryIndex() {
    return GetShortAt(3);
}

short SplashScreen::TgaHeader::GetColorMapLength() {
    return GetShortAt(5);
}

unsigned char SplashScreen::TgaHeader::GetColorMapEntrySize() {
    return pHeader[7];
}

short SplashScreen::TgaHeader::GetOriginX() {
    return GetShortAt(8);
}

short SplashScreen::TgaHeader::GetOriginY() {
    return GetShortAt(10);
}

short SplashScreen::TgaHeader::GetWidth() {
    return GetShortAt(12);
}

short SplashScreen::TgaHeader::GetHeight() {
    return GetShortAt(14);
}

unsigned char SplashScreen::TgaHeader::GetPixelDepth() {
    return pHeader[16];
}

unsigned char SplashScreen::TgaHeader::GetAttributeBitsPerPixel() {
    return pHeader[17] & 15;
}

bool SplashScreen::TgaHeader::IsRightToLeft() {
    return pHeader[17] & 0x10;
}

bool SplashScreen::TgaHeader::IsTopToBottom() {
    return pHeader[17] & 0x20;
}

short SplashScreen::TgaHeader::GetShortAt(int offset) {
    return static_cast<short>(pHeader[offset] | pHeader[offset + 1] << 8);
}

}  // namespace fswth
