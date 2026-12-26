#include "fswth/utility/CBitStream.h"

#include <bit>

#include "fswth/runtime/files.h"

namespace fswth {

uint32_t CBitStream::CalcBitSize(uint32_t lValue) {
    return static_cast<uint32_t>(std::bit_width(lValue));
}

CBitStream::CBitStream(uint32_t lByteSize) : CBitStream(new unsigned char[lByteSize](), lByteSize, true) {}

bool CBitStream::SeekBit(uint32_t lOffset) {
    if (lOffset > GetBitSize())
        return false;
    _lBufferBitOffset = lOffset;
    return true;
}

bool CBitStream::AlignByte() {
    return SeekBit((TellBit() + 7) & ~7u);
}

void CBitStream::WriteBits(uint32_t lValue, uint32_t nBitsLeft) {
    if (_lBufferBitOffset + nBitsLeft > _lBufferBitSize && !Grow(_lBufferBitOffset + nBitsLeft))
        nBitsLeft = 0;
    while (nBitsLeft) {
        unsigned char &byte = _pBuffer[_lBufferBitOffset >> 3];
        const uint32_t room = 8 - (_lBufferBitOffset & 7), n = nBitsLeft < room ? nBitsLeft : room;
        const uint32_t shift = room - n, mask = (1u << n) - 1;
        nBitsLeft -= n;
        byte = static_cast<unsigned char>((byte & ~(mask << shift)) | (lValue >> nBitsLeft & mask) << shift);
        _lBufferBitOffset += n;
    }
}

uint32_t CBitStream::ReadBits(uint32_t nBitsLeft) {
    uint32_t value = 0;
    while (nBitsLeft) {
        const uint32_t room = 8 - (_lBufferBitOffset & 7), n = nBitsLeft < room ? nBitsLeft : room;
        uint32_t bits = 0;
        if (_lBufferBitOffset < _lBufferBitSize) {
            bits = _pBuffer[_lBufferBitOffset >> 3] >> (room - n) & ((1u << n) - 1);
            _lBufferBitOffset += n;
        }
        value = value << n | bits;
        nBitsLeft -= n;
    }
    return value;
}

// The low half first
void CBitStream::WriteI64(uint64_t lValue) {
    WriteBits(static_cast<uint32_t>(lValue), 32);
    WriteBits(static_cast<uint32_t>(lValue >> 32), 32);
}

uint64_t CBitStream::ReadI64() {
    const uint64_t low = ReadBits(32);
    return low | static_cast<uint64_t>(ReadBits(32)) << 32;
}

float CBitStream::ReadF32() {
    return std::bit_cast<float>(ReadBits(32));
}

void CBitStream::WriteString(const char *pszString) {
    const size_t length = std::strlen(pszString);
    WriteI8(static_cast<unsigned char>(length < 255 ? length : 255));
    WriteData(pszString, static_cast<uint32_t>(length < 255 ? length : 255));
}

void CBitStream::ReadString(char *pszString, uint32_t lMaxLength) {
    uint32_t length = ReadI8();
    if (length > lMaxLength - 1)
        length = lMaxLength - 1;
    ReadData(pszString, length);
    pszString[length] = 0;
}

void CBitStream::WriteData(const void *pData, uint32_t lDataSize) {
    for (const auto *p = static_cast<const unsigned char *>(pData); lDataSize; lDataSize--)
        WriteBits(*p++, 8);
}

void CBitStream::ReadData(void *pData, uint32_t lDataSize) {
    for (auto *p = static_cast<unsigned char *>(pData); lDataSize; lDataSize--)
        *p++ = static_cast<unsigned char>(ReadBits(8));
}

STREAMCOMMAND CBitStream::PeekCommand() {
    const uint32_t at = TellBit();
    const STREAMCOMMAND command = ReadStreamCommand();
    SeekBit(at);
    return command;
}

void CBitStream::WriteVector3(const ZeroVector3 &kVector) {
    for (int i = 0; i < 3; i++)
        WriteF32(kVector[i]);
}

void CBitStream::WriteVector4(const ZeroVector4 &kVector) {
    for (int i = 0; i < 4; i++)
        WriteF32(kVector[i]);
}

void CBitStream::WriteQuaternion(const ZeroQuaternion &kQuaternion) {
    WriteVector4(ZeroVector4(kQuaternion.x, kQuaternion.y, kQuaternion.z, kQuaternion.s));
}

void CBitStream::WriteMatrix(const ZeroMatrix &kMatrix) {
    for (int i = 0; i < 4; i++)
        WriteVector4(kMatrix[i]);
}

ZeroVector3 CBitStream::ReadVector3() {
    ZeroVector3 v;
    for (int i = 0; i < 3; i++)
        v[i] = ReadF32();
    return v;
}

ZeroVector4 CBitStream::ReadVector4() {
    ZeroVector4 v;
    for (int i = 0; i < 4; i++)
        v[i] = ReadF32();
    return v;
}

ZeroQuaternion CBitStream::ReadQuaternion() {
    const ZeroVector4 v = ReadVector4();
    return ZeroQuaternion(v.w, v.x, v.y, v.z);
}

ZeroMatrix CBitStream::ReadMatrix() {
    ZeroMatrix m;
    for (int i = 0; i < 4; i++)
        m[i] = ReadVector4();
    return m;
}

CBitFile::CBitFile(unsigned int lBufferSize) : CBitStream(nullptr, 0, false), _eFileMode(MODE_NONE) {
    _kData.reserve(lBufferSize);
}

bool CBitFile::Grow(uint32_t lBitSize) {
    if (_eFileMode != MODE_WRITE)
        return false;
    _kData.resize((lBitSize + 7) >> 3);
    _pBuffer = _kData.data();
    _lBufferBitSize = static_cast<uint32_t>(_kData.size() * 8);
    return true;
}

bool CBitFile::Open(const char *pszFilename) {
    Close();
    if (!files::Read(pszFilename, _kData))
        return false;
    _pBuffer = _kData.data();
    _lBufferBitSize = static_cast<uint32_t>(_kData.size() * 8);
    _lBufferBitOffset = 0;
    _eFileMode = MODE_READ;
    return true;
}

bool CBitFile::Create(const char *pszFilename) {
    Close();
    if (!files::Write(pszFilename, {}))
        return false;
    _kFilename = pszFilename;
    _eFileMode = MODE_WRITE;
    return true;
}

bool CBitFile::Flush() {
    return _eFileMode != MODE_WRITE || files::Write(_kFilename.c_str(), _kData);
}

bool CBitFile::Close() {
    const bool ok = Flush();
    _eFileMode = MODE_NONE;
    _kData.clear();
    _pBuffer = nullptr;
    _lBufferBitSize = _lBufferBitOffset = 0;
    return ok;
}

}  // namespace fswth
