#pragma once
// BOLT archives: the file system of Pandemic's Bolt3d engine ("MMI" library), used by Full Spectrum Warrior for
// FSW.BLT, BOLT/MMIVIDEF.BLT, BOLT/FSWAUDIO.BLT and MODULES.BLT. Ported from SLES_531.14 (addresses there):
//   MMI::OpenBOLTLib 0x3c44c8, MMI::CloseBOLTLib 0x3c4710, MMI::GetGroupIndex 0x3c4c48, MMI::GetBOLTMember 0x3c49e0,
//   MMI::FreeBOLTMember 0x3c4b38, MMI::FreeBOLTGroup 0x3c48b8, MMI::AttemptFreeIndex 0x3c4810,
//   MMI::SetupMemberInfo 0x3c4be8, MMI::MemberAddr 0x3c4d80, MMI::MemberSize 0x3c4dd0,
//   MMI::FirstBlock 0x3c3de0, MMI::NextBlock 0x3c40c8, MMI::LibRead 0x3c4288 (the archive read stream),
//   MMI::Decompress 0x3c4e30 (streamed), MMI::BOLTDecompress 0x3f7aa8 (memory to memory),
//   MMI::InitDefault 0x3c4460, MMI::TermDefault 0x3c4498, MMI::InitVarStrings 0x3c43c8, MMI::InitStreamFile 0x3c3b10,
//   MMI::TermStreamFile 0x3c3b40 (the generic member loaders), MMI::MakeNameHash 0x3c3788, MMI::Adler32 0x3c37c0.
// The format is described in notes/RE.md, "BOLT archives".
//
// Differences from the PS2 code, none visible to a caller:
// - The original keeps one global read stream (BufPos/BytesLeft, two 32 KB IOP buffers filled asynchronously) and the
//   "current" library/group/member in globals (CurLibPtr, CurGroupPtr, CurMemInfoPtr, CurMemberPtr). Here each
//   library owns its stream and the current member is passed to the loaders in a BOLTLoadContext. Reads are
//   synchronous; the original's read-ahead of the next block is not needed for correctness.
// - Member data are pointers (64-bit), not 32-bit words inside the member directory; a VarStrings member gets its own
//   pointer table (BOLTVarStrings) instead of having its offset words overwritten in place.
// - Malformed data (a version other than 7, a directory or member outside the file, a corrupt compressed stream)
//   make the calls fail instead of hanging the machine (the original spins in FatalErrorMsg).
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "platform/iso9660.h"

namespace MMI {

// A member id: group number in the high 16 bits, member number within the group in the low 16 bits.
constexpr uint32_t BOLTId(uint32_t group, uint32_t member) { return (group << 16) | (member & 0xffff); }
constexpr uint32_t BOLTGroupOf(uint32_t id) { return id >> 16; }
constexpr uint32_t BOLTMemberOf(uint32_t id) { return id & 0xffff; }

// Member types: the index into a library's loader tables. Names as in the original's type-name table (slot 6 of
// MMI::FSW_Procs 0x4fd088, MMI::fswaudio_Procs 0x4fec10 and MMI::mmivideo_Procs 0x4fed80: the same 28 names).
enum BOLTType : uint8_t {
    BOLT_SpaceB, BOLT_SpaceUB, BOLT_SpaceW, BOLT_SpaceUW, BOLT_SpaceL, BOLT_SpaceUL, BOLT_SpaceFL, BOLT_SpaceHuge,
    BOLT_MemPtr, BOLT_VarStrings, BOLT_LoadFile, BOLT_StreamFile, BOLT_RectInfo, BOLT_ViewPort, BOLT_ViewPortList,
    BOLT_ColorMap, BOLT_CycleInfo, BOLT_CycleRot, BOLT_CycleRep, BOLT_Picture, BOLT_CatPic, BOLT_StreamCatPic,
    BOLT_BOLTFont, BOLT_FontInfo, BOLT_Sample, BOLT_AudioSample, BOLT_AudioStream, BOLT_IPUStream,
    BOLT_NumTypes
};
const char* BOLTTypeName(unsigned type);  // "?" past the table

inline constexpr uint8_t kBOLTVersion = 7;     // header byte 4; the only check MMI::OpenBOLTLib makes
inline constexpr size_t kBOLTHeaderSize = 16;
inline constexpr size_t kBOLTEntrySize = 16;   // group and member directory entries

// File header (16 bytes, little endian).
struct BOLTHeader {
    char magic[4] = {};       // "BOLT" (not checked by the original)
    uint8_t version = 0;      // 7
    uint8_t unk5 = 0;         // 1 or 2 in the four archives; not read by the game
    uint8_t unk6 = 0;         // 0
    uint8_t month = 0;        // bytes 7..9 look like the build date (m, d, yy); not read by the game
    uint8_t day = 0;
    uint8_t year = 0;
    uint16_t numGroups = 0;   // +0x0a
    uint32_t fileSize = 0;    // +0x0c: the archive's size (MMI::ModuleQuickLoad reads MODULES.BLT by it)
};

// Group directory entry (16 bytes; the directory follows the header at 0x10).
enum : uint8_t {
    BOLT_GROUP_INMEMORY = 0x01,  // runtime: the whole group is in memory (MMI::GetBOLTMember reads from it)
    BOLT_GROUP_NOSEEK = 0x04,    // MMI::GetBOLTMember does not seek to the member before loading it (meaning not
                                 // known yet; only MMIVIDEF.BLT group 1 has it, and its member does not start
                                 // at the end of the directory: the port seeks; see notes/RE.md)
};
struct BOLTGroupEntry {
    uint8_t flags = 0;
    uint8_t unk1 = 0;
    uint16_t numMembers = 0;  // +2
    uint32_t size = 0;        // +4: bytes from `offset` to the end of the group's data
    uint32_t offset = 0;      // +8: file offset of the group's member directory
    uint32_t unk0c = 0;       // +0xc: 0 in the files; the original keeps its member-directory pointer here
};

// Member directory entry (16 bytes; numMembers of them at the group's offset).
enum : uint8_t {
    BOLT_MEMBER_RAW = 0x08,     // stored uncompressed (MMI::Decompress copies)
    BOLT_MEMBER_STREAM = 0x40,  // may be opened as a stream (MMI::InitStreamFile marks the member when 0x48 & flags)
};
struct BOLTMemberEntry {
    uint8_t flags = 0;
    uint8_t preProc = 0;   // +1: index into the library's pre-load table (called before loading when non-zero)
    uint8_t freeProc = 0;  // +2: index into the library's pre-free table (called before freeing when non-zero)
    uint8_t type = 0;      // +3: BOLTType, index into the load and free tables
    uint32_t size = 0;     // +4: the member's size (decompressed)
    uint32_t offset = 0;   // +8: file offset of the member's data
    uint32_t unk0c = 0;    // +0xc: a 32-bit value in the files (not an Adler-32 or name hash of the member);
                           //       the original clears it when the directory is read and keeps the member's data there
};

bool ParseBOLTHeader(const uint8_t* p, size_t size, BOLTHeader* out);
BOLTGroupEntry ParseBOLTGroupEntry(const uint8_t* p);
BOLTMemberEntry ParseBOLTMemberEntry(const uint8_t* p);

// ---------------------------------------------------------------------------------------------------------------
// Compression (MMI::BOLTDecompress / MMI::Decompress). A byte stream of tokens, one byte each plus literals:
//   0x00-0x7f  copy from earlier output: distance = ((b & 0x0f) | B << 4) + 1, length = A * 8 + ((b >> 4) & 7) + N + 2
//   0x80-0x8f  literal run of A * 16 + (b & 0x0f) + 1 bytes (they follow)
//   0x90-0x9f  prefix: A = b & 3, B = (b >> 2) & 3
//   0xa0-0xbf  prefix: A = A * 32 + (b & 0x1f)
//   0xc0-0xff  prefix: B = B * 64 + (b & 0x3f)
// N counts the prefix bytes before a token. A copy resets A, B and N; a literal run resets A and N (not B).
// Decompression ends when exactly `size` bytes are written; overshooting is an error.

// MMI::BOLTDecompress: decompress `dstSize` bytes from `src`. Returns false on malformed data (reading past
// `srcSize`, a copy from before the output start, overshooting the end). `consumed` = source bytes used.
bool BOLTDecompress(const uint8_t* src, size_t srcSize, uint8_t* dst, size_t dstSize, size_t* consumed = nullptr);

// The read stream over an archive: MMI::FirstBlock / MMI::NextBlock / MMI::LibRead, and the streamed
// MMI::Decompress that loaders use. Reads 32 KB blocks starting on 2048-byte boundaries (the original's BufSize).
class BOLTStream {
public:
    static constexpr uint32_t kBlockSize = 0x8000;
    explicit BOLTStream(fsw::iso::ImageFile* file = nullptr) : m_file(file) {}
    void SetFile(fsw::iso::ImageFile* file) { m_file = file; m_bytesLeft = 0; m_pos = 0; }
    // Positions the stream at `offset` (MMI::FirstBlock). False when it cannot read there.
    bool FirstBlock(uint64_t offset);
    // Moves to the following block (MMI::NextBlock). False at the end of the file or on a read error.
    bool NextBlock();
    // Copies `size` bytes at `offset` (MMI::LibRead).
    bool LibRead(uint64_t offset, void* dst, size_t size);
    // MMI::Decompress: `size` bytes from the current position into `dst` (allocated with std::malloc when null),
    // copying when `flags` has BOLT_MEMBER_RAW, else decompressing. Returns `dst` (or the new block), null on an
    // error (a block it allocated is freed).
    void* Decompress(void* dst, size_t size, uint32_t flags);
    // The archive offset of the next byte the stream would deliver.
    uint64_t Position() const { return m_pos; }

    // Byte source for the decompressor.
    bool GetByte(uint8_t* b) {
        if (m_bytesLeft == 0 && !NextBlock()) return false;
        *b = *m_bufPos++;
        --m_bytesLeft;
        ++m_pos;
        return true;
    }
    bool GetBytes(uint8_t* dst, size_t n);

private:
    bool Fill(uint64_t blockStart);
    fsw::iso::ImageFile* m_file;
    std::unique_ptr<uint8_t[]> m_buf;
    uint64_t m_blockStart = 0;   // file offset of m_buf[0]
    uint32_t m_blockSize = 0;    // valid bytes in m_buf
    const uint8_t* m_bufPos = nullptr;  // BufPos
    uint32_t m_bytesLeft = 0;    // BytesLeft
    uint64_t m_pos = 0;
};

// ---------------------------------------------------------------------------------------------------------------
// Libraries and members.
struct BOLTLib;
struct BOLTMember {
    BOLTMemberEntry entry;
    void* data = nullptr;  // loaded data; kBOLTStreamMember for a stream member; null when not loaded
};
// What MMI::GetBOLTMember returns for a StreamFile member (the original's -1): open it with MMI::MMIFILE.
inline void* const kBOLTStreamMember = reinterpret_cast<void*>(~uintptr_t(0));

struct BOLTGroup {
    BOLTGroupEntry entry;
    std::unique_ptr<BOLTMember[]> members;  // the member directory, read on first use (MMI::GetGroupIndex)
};

// The current member while a loader runs (the original's CurLibPtr / CurGroupPtr / CurMemberPtr globals). The stream
// is positioned at the member's data.
struct BOLTLoadContext {
    BOLTLib* lib = nullptr;
    uint32_t id = 0;
    BOLTGroup* group = nullptr;
    BOLTMember* member = nullptr;
    BOLTStream* stream = nullptr;
};
using BOLTProc = void (*)(BOLTLoadContext&);

// A library's loader tables (the original's `void (**procs[7])()`: load, free, pre-load, pre-free, two unused, type
// names). `load` and `free` have BOLT_NumTypes entries; `preLoad` / `preFree` are indexed by the member's
// preProc / freeProc bytes (entry 0 is never called) and have `numPreLoad` / `numPreFree` entries.
struct BOLTProcs {
    const BOLTProc* load = nullptr;
    const BOLTProc* free = nullptr;
    const BOLTProc* preLoad = nullptr;
    unsigned numPreLoad = 0;
    const BOLTProc* preFree = nullptr;
    unsigned numPreFree = 0;
};

// The generic loaders (the entries every table of the original uses).
void InitDefault(BOLTLoadContext& c);     // data = the member's bytes (decompressed), std::malloc'd
void TermDefault(BOLTLoadContext& c);     // std::free(data)
void InitVarStrings(BOLTLoadContext& c);  // data = BOLTVarStrings
void InitStreamFile(BOLTLoadContext& c);  // data = kBOLTStreamMember when the member is streamable (0x48 & flags)
void TermStreamFile(BOLTLoadContext& c);  // data = null
// Tables with InitDefault / TermDefault for every type, InitVarStrings for VarStrings and InitStreamFile /
// TermStreamFile for StreamFile (what MMI::FSW_Procs holds; the audio and IPU entries of the other libraries are
// added by their own code).
extern const BOLTProc kDefaultLoadProcs[BOLT_NumTypes];
extern const BOLTProc kDefaultFreeProcs[BOLT_NumTypes];
const BOLTProcs& DefaultBOLTProcs();

// A VarStrings member as loaded: `count` NUL-terminated strings. In the file: u32 count, count u32 words (not read),
// then the strings back to back. One std::malloc block (TermDefault frees it).
struct BOLTVarStrings {
    int32_t count;
    const char* str[1];  // count entries
};

struct BOLTLib {
    int16_t unk0 = 0;
    int16_t refCount = 0;           // extra opens (MMI::OpenBOLTLib on an open library increments)
    BOLTHeader header;
    std::string name;               // the platform path it was opened with
    BOLTProcs procs;
    fsw::iso::ImageFile file;
    uint64_t fileSize = 0;
    std::vector<BOLTGroup> groups;  // numGroups
    BOLTStream stream;
};

// MMI::OpenBOLTLib: opens `path` (already a platform path; see MakePlatformFilePath in mmifile.h) into *lib, or
// counts one more reference when *lib is already open. Returns false when the file is missing or not a BOLT
// archive.
bool OpenBOLTLib(BOLTLib** lib, const BOLTProcs& procs, const std::string& path);
// MMI::CloseBOLTLib: drops one reference, or frees every member and closes the library (and sets *lib to null).
bool CloseBOLTLib(BOLTLib** lib);
// MMI::GetGroupIndex: reads the group's member directory if needed; the member count, or 0 for a bad id.
unsigned GetGroupIndex(BOLTLib* lib, uint32_t id);
// MMI::GetBOLTMember: loads the member with its type's loader (once) and returns its data: a pointer, or
// kBOLTStreamMember, or null (bad id, read error, or a loader that produced nothing).
void* GetBOLTMember(BOLTLib* lib, uint32_t id);
// MMI::FreeBOLTMember: runs the member's free loader if it is loaded.
bool FreeBOLTMember(BOLTLib* lib, uint32_t id);
// MMI::FreeBOLTGroup: mode & 2 frees every member of the group; then the member directory is dropped when nothing
// in the group is loaded any more.
bool FreeBOLTGroup(BOLTLib* lib, uint32_t groupId, int mode);
// MMI::MemberAddr / MMI::MemberSize: the member's loaded data / size, 0 when its directory is not read or bad id.
void* MemberAddr(BOLTLib* lib, uint32_t id);
uint32_t MemberSize(BOLTLib* lib, uint32_t id);
// MMI::SetupMemberInfo: the member's directory entry (reading the directory), null for a bad id.
const BOLTMember* SetupMemberInfo(BOLTLib* lib, uint32_t id);

// Reads a member's bytes (decompressed) without its loader, for tools and tests: false on a bad id or bad data.
// `storedSize` = bytes the member occupies in the file (= size for raw members).
bool ReadBOLTMemberData(BOLTLib* lib, uint32_t id, std::vector<uint8_t>* out, uint64_t* storedSize = nullptr);
// The same in pieces, for members too big to hold: raw members in blocks of at most `rawBlock` bytes, compressed
// members whole. `sink` returns false to stop (then the call returns false).
using BOLTBlockSink = std::function<bool(const uint8_t* data, size_t size)>;
bool ReadBOLTMemberBlocks(BOLTLib* lib, uint32_t id, const BOLTBlockSink& sink, uint64_t* storedSize = nullptr,
                          size_t rawBlock = 1u << 20);

// MMI::MakeNameHash (Bob Jenkins' one-at-a-time hash over the first 15 characters, as the original's one_at_a_time
// 0x3c3730, chars signed) and MMI::Adler32 (zlib's; a null `data` returns 1 as in zlib).
uint32_t MakeNameHash(const char* name);
uint32_t Adler32(uint32_t adler, const uint8_t* data, size_t size);

}  // namespace MMI
