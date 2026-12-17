#pragma once
// MMI::MMIFILE: Bolt3d's file object (C:/FSW/Bolt3d/... "MMIFILE" class, SLES_531.14 0x3c5798-0x3c69e0): a plain
// file from the disc, or a BOLT member read as a stream in chunks (StreamFile members: FSW.BLT's .mma/.bin/.rel/.pak
// files). Also MMI::MakePlatformFilePath 0x3f6f00 (game path -> file on disc).
//
// Ported: MMIFILE::MMIFILE 0x3c5798, ~MMIFILE 0x3c5848, Open(char*, char*) 0x3c58b8, Open(BOLTLib*, int, uchar*,
// int) 0x3c5a38, Close 0x3c5b80, Read 0x3c5cd8, Seek 0x3c6428, GetFileSize 0x3c6768.
// A member stream decompresses one chunk (the buffer size, 0x8000 for FSWFILE) per refill with MMI::Decompress, as
// the original: the archives store StreamFile members as independently compressed chunks of that size.
// Differences, none visible to a caller: plain files are read synchronously (the original double-buffers through
// the IOP); each member stream reads with its own position in the archive (the original continues the library's
// single global stream, so the game never reads two members at once); write mode ('w', only with the PS2 debug
// switch PS2_MMIFILEWriteEnable) is not ported: Open with "w" fails.
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>

#include "bolt/bolt.h"
#include "platform/iso9660.h"

namespace MMI {

// The folder the disc's files are installed in (the original's BOLTPath, "cdrom0:\"). Mounts the folder's native
// asset packages when it has them (assets/vfs.h).
void SetBOLTPath(const std::filesystem::path& dataDir);
const std::filesystem::path& GetBOLTPath();
// MMI::MakePlatformFilePath: a game path ("Bolt/fswaudio.blt", "cdrom0:\MODULES.BLT", "\VIDEO\THQ.PSS;1") -> the
// installed file. As for the original's cdrom0: paths: device prefix and leading separators dropped, '/' and '\' are
// separators, the name upper-cased (the disc's names are upper case), a ";1" version ignored.
std::filesystem::path MakePlatformFilePath(const char* name);

class MMIFILE {
public:
    static constexpr int kStreamBlockSize = 0x8000;  // MMI::StreamBlockSize / MMI::BOLTStreamBufferSize

    // `bufferSize` is the original's plain-file buffer (-1: the shared 2 x 0x8000 one); plain files are read
    // directly here, so it only exists for the original's signature.
    explicit MMIFILE(int bufferSize = -1);
    virtual ~MMIFILE();
    MMIFILE(const MMIFILE&) = delete;
    MMIFILE& operator=(const MMIFILE&) = delete;

    // A plain file, mode "r" (or "rb"). False when it does not exist.
    bool Open(const char* name, const char* mode);
    bool OpenNative(const std::filesystem::path& path);
    // A StreamFile member of `lib`: MMI::GetBOLTMember must return kBOLTStreamMember. `buffer` (bufferSize bytes) is
    // used for the decompressed chunks, else one of bufferSize (0: min(0x8000, member size)) is allocated.
    bool Open(BOLTLib* lib, uint32_t id, uint8_t* buffer = nullptr, int bufferSize = 0);
    bool Close();
    // Reads up to `size` bytes (null `dst`: skip them); returns the count read.
    int Read(void* dst, int size);
    // whence 0 = from the start, 1 = from the current position, 2 = from the end; the target is clamped to
    // [0, size - 1] as in the original. Returns the new position, -1 when not open or a bad whence.
    int Seek(int offset, int whence);
    int GetFileSize() const { return m_size; }
    int Tell() const { return m_pos; }
    bool IsOpen() const { return m_open; }
    bool IsMember() const { return m_lib != nullptr; }
    bool Failed() const { return m_failed; }  // a read stopped on bad data (the original traps)
    const std::string& GetName() const { return m_name; }  // the path, or "0x%04x:<library>" for a member

private:
    bool RestartMember();
    std::string m_name;
    bool m_open = false;
    bool m_failed = false;
    int m_size = -1;  // +0x8c
    int m_pos = 0;    // +0x88
    // plain file
    std::unique_ptr<fsw::iso::ImageFile> m_file;
    // member stream
    BOLTLib* m_lib = nullptr;  // +0xcc
    uint32_t m_id = 0;         // +0xd0
    uint32_t m_memberFlags = 0;  // +0xd4
    uint64_t m_memberOffset = 0;
    BOLTStream m_stream;
    uint8_t* m_buf = nullptr;  // +0x98
    int m_bufSize = 0;         // +0x9c
    std::unique_ptr<uint8_t[]> m_ownBuf;
    const uint8_t* m_bufPos = nullptr;  // +0x90
    int m_bufLeft = 0;                  // +0x94
    bool m_lastChunk = false;           // flag 0x08: the chunk in the buffer is the member's last
};

}  // namespace MMI
