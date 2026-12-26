#pragma once
#include <string>
#include <vector>
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"

namespace fswth {

enum STREAMCOMMAND : int {
    SC_END, SC_DELTATIME, SC_LASTTIME, SC_COMMAND, SC_VIEW, SC_LAST,  // SC_VIEW: ours, player_view.h
};
enum STREAMDATA : int {
    SD_NONE, SD_FILE, SD_FRAME, SD_LOCATION_FILE, SD_LOCATION_LINE, SD_STACK, SD_BOOL, SD_ZERO, SD_U8, SD_S8, SD_U16,
    SD_S16, SD_U32, SD_S32, SD_U64, SD_S64, SD_FLOAT, SD_FLOAT_ZERO, SD_VECTOR3, SD_VECTOR3_ZERO, SD_VECTOR4,
    SD_VECTOR4_ZERO, SD_STRING, SD_DATA, SD_LAST,
};

// Bits in a buffer, the high bit of a byte first. Reading past the end gives 0, writing there does nothing.
class CBitStream {
public:
    CBitStream(const CBitStream &) = delete;
    CBitStream &operator=(const CBitStream &) = delete;
    CBitStream(uint32_t lByteSize);
    CBitStream(void *pBuffer, uint32_t lByteSize, bool bTakeOwnership)
        : _bBufferOwnership(bTakeOwnership), _pBuffer(static_cast<unsigned char *>(pBuffer)),
          _lBufferBitSize(lByteSize * 8), _lBufferBitOffset(0) {}
    virtual ~CBitStream() {
        if (_bBufferOwnership)
            delete[] _pBuffer;
    }
    // How many bits lValue needs
    static uint32_t CalcBitSize(uint32_t lValue);
    void *GetBuffer() const { return _pBuffer; }
    virtual bool SeekBit(uint32_t lOffset);
    virtual uint32_t TellBit() const { return _lBufferBitOffset; }
    virtual uint32_t GetBitSize() const { return _lBufferBitSize; }
    bool SeekByte(uint32_t lOffset) { return SeekBit(lOffset * 8); }
    uint32_t TellByte() const { return TellBit() >> 3; }
    uint32_t GetByteSize() const { return GetBitSize() >> 3; }
    bool AlignByte();
    bool ReadBit() { return ReadBits(1); }
    uint32_t ReadBits(uint32_t nBitsLeft);
    void ReadData(void *pData, uint32_t lDataSize);
    unsigned char ReadI8() { return static_cast<unsigned char>(ReadBits(8)); }
    unsigned short ReadI16() { return static_cast<unsigned short>(ReadBits(16)); }
    uint32_t ReadI32() { return ReadBits(32); }
    uint64_t ReadI64();
    float ReadF32();
    STREAMCOMMAND ReadStreamCommand() { return static_cast<STREAMCOMMAND>(ReadBits(_lCommandBitSize)); }
    STREAMDATA ReadStreamData() { return static_cast<STREAMDATA>(ReadBits(_lDataBitSize)); }
    CRC ReadCRC() { return CRC(static_cast<int>(ReadBits(32))); }
    void ReadString(char *pszString, uint32_t lMaxLength);
    ZeroVector3 ReadVector3();
    ZeroVector4 ReadVector4();
    ZeroQuaternion ReadQuaternion();
    ZeroMatrix ReadMatrix();
    STREAMCOMMAND PeekCommand();
    void WriteBit(bool bBit) { WriteBits(bBit, 1); }
    void WriteBits(uint32_t lValue, uint32_t nBitsLeft);
    void WriteData(const void *pData, uint32_t lDataSize);
    void WriteI8(unsigned char lValue) { WriteBits(lValue, 8); }
    void WriteI16(unsigned short lValue) { WriteBits(lValue, 16); }
    void WriteI32(uint32_t lValue) { WriteBits(lValue, 32); }
    void WriteI64(uint64_t lValue);
    void WriteF32(float fValue) { WriteBits(FloatBits(fValue), 32); }
    void WriteStreamCommand(STREAMCOMMAND eCommand) { WriteBits(eCommand, _lCommandBitSize); }
    void WriteStreamData(STREAMDATA eData) { WriteBits(eData, _lDataBitSize); }
    void WriteCRC(CRC kCRC) { WriteBits(kCRC.GetCRC(), 32); }
    // At most 255 characters
    void WriteString(const char *pszString);
    void WriteVector3(const ZeroVector3 &kVector);
    void WriteVector4(const ZeroVector4 &kVector);
    void WriteQuaternion(const ZeroQuaternion &kQuaternion);
    void WriteMatrix(const ZeroMatrix &kMatrix);

    bool _bBufferOwnership;
    unsigned char *_pBuffer;
    uint32_t _lBufferBitSize;
    uint32_t _lBufferBitOffset;
    static constexpr int _lCommandBitSize = 3;
    static constexpr int _lDataBitSize = 5;

protected:
    // Makes the buffer larger for a write
    virtual bool Grow(uint32_t) { return false; }
};

// A whole file as a stream: read by Open, written by Flush and Close. (The original streams blocks of 512 bytes.)
class CBitFile : public CBitStream {
public:
    enum MODE : int {
        MODE_NONE, MODE_READ, MODE_WRITE,
    };

    CBitFile(unsigned int lBufferSize);
    virtual ~CBitFile() { Close(); }
    bool Open(const char *pszFilename);
    bool Create(const char *pszFilename);
    bool Flush();
    bool Close();

    CBitFile::MODE _eFileMode;
    std::string _kFilename;
    std::vector<unsigned char> _kData;

protected:
    virtual bool Grow(uint32_t lBitSize) override;
};

}  // namespace fswth
