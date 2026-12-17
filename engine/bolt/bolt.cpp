// BOLT archives (Bolt3d "MMI" library), ported from SLES_531.14; see bolt.h and notes/RE.md "BOLT archives".
#include "bolt/bolt.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include "assets/trace.h"

namespace MMI {

namespace {
uint16_t rd16(const uint8_t* p) { return uint16_t(p[0] | p[1] << 8); }
uint32_t rd32(const uint8_t* p) { return uint32_t(p[0]) | uint32_t(p[1]) << 8 | uint32_t(p[2]) << 16 | uint32_t(p[3]) << 24; }

const char* const kTypeNames[BOLT_NumTypes] = {
    "SpaceB", "SpaceUB", "SpaceW", "SpaceUW", "SpaceL", "SpaceUL", "SpaceFL", "SpaceHuge", "MemPtr", "VarStrings",
    "LoadFile", "StreamFile", "RectInfo", "ViewPort", "ViewPortList", "ColorMap", "CycleInfo", "CycleRot", "CycleRep",
    "Picture", "CatPic", "StreamCatPic", "BOLTFont", "FontInfo", "Sample", "AudioSample", "AudioStream", "IPUStream",
};

// The token decoder shared by MMI::BOLTDecompress (memory source) and MMI::Decompress (stream source). Both originals
// run the same loop; A, B and N are 32-bit unsigned there too.
template <class Source>
bool DecodeTokens(Source& src, uint8_t* dst, size_t size) {
    uint8_t* out = dst;
    uint8_t* const end = dst + size;
    uint32_t a = 0, b = 0, n = 0;
    while (out < end) {
        uint8_t t;
        if (!src.GetByte(&t)) return false;
        if (t & 0x80) {
            if (t < 0x90) {  // literal run
                const uint32_t len = a * 16 + (t & 0x0f) + 1;
                if (len > size_t(end - out)) return false;  // the original overshoots and then traps
                if (!src.GetBytes(out, len)) return false;
                out += len;
                a = 0;
                n = 0;
            } else {
                if (t < 0xa0) {
                    a = t & 3;
                    b = (t & 0x0c) >> 2;
                } else if (t < 0xc0) {
                    a = a * 32 + (t & 0x1f);
                } else {
                    b = b * 64 + (t & 0x3f);
                }
                ++n;
            }
        } else {  // copy from the output so far (may overlap: byte by byte, forwards)
            const uint64_t dist = uint64_t(uint32_t((t & 0x0f) | (b << 4))) + 1;
            const uint64_t len = uint64_t(uint32_t(a * 8 + ((t & 0x70) >> 4) + n)) + 2;
            if (dist > uint64_t(out - dst) || len > uint64_t(end - out)) return false;
            const uint8_t* from = out - dist;
            for (uint64_t i = 0; i < len; ++i) *out++ = *from++;
            a = b = n = 0;
        }
    }
    return true;
}

struct MemorySource {
    const uint8_t* p;
    const uint8_t* end;
    bool GetByte(uint8_t* b) {
        if (p >= end) return false;
        *b = *p++;
        return true;
    }
    bool GetBytes(uint8_t* dst, size_t n) {
        if (n > size_t(end - p)) return false;
        std::memcpy(dst, p, n);
        p += n;
        return true;
    }
};

BOLTGroup* GroupOf(BOLTLib* lib, uint32_t id) {
    if (!lib || BOLTGroupOf(id) >= lib->groups.size()) return nullptr;
    return &lib->groups[BOLTGroupOf(id)];
}

BOLTLoadContext MakeContext(BOLTLib* lib, uint32_t id) {
    BOLTLoadContext c;
    c.lib = lib;
    c.id = id;
    c.group = &lib->groups[BOLTGroupOf(id)];
    c.member = &c.group->members[BOLTMemberOf(id)];
    c.stream = &lib->stream;
    return c;
}

// The member's data lie inside the file (raw: all `size` bytes; compressed: at least its start).
bool MemberInFile(const BOLTLib* lib, const BOLTMemberEntry& e) {
    if (e.offset > lib->fileSize) return false;
    if (e.flags & BOLT_MEMBER_RAW) return uint64_t(e.offset) + e.size <= lib->fileSize;
    return e.size == 0 || e.offset < lib->fileSize;
}

// MMI::AttemptFreeIndex 0x3c4810: drops the member directory when no member is loaded.
bool AttemptFreeIndex(BOLTLib* lib, uint32_t id) {
    BOLTGroup* g = GroupOf(lib, id);
    if (!g || !g->members) return true;
    if (g->entry.flags & BOLT_GROUP_INMEMORY) return false;
    for (unsigned i = 0; i < g->entry.numMembers; ++i)
        if (g->members[i].data) return false;
    g->members.reset();
    return true;
}
}  // namespace

const char* BOLTTypeName(unsigned type) { return type < BOLT_NumTypes ? kTypeNames[type] : "?"; }

bool ParseBOLTHeader(const uint8_t* p, size_t size, BOLTHeader* out) {
    if (size < kBOLTHeaderSize) return false;
    BOLTHeader h;
    std::memcpy(h.magic, p, 4);
    h.version = p[4];
    h.unk5 = p[5];
    h.unk6 = p[6];
    h.month = p[7];
    h.day = p[8];
    h.year = p[9];
    h.numGroups = rd16(p + 0x0a);
    h.fileSize = rd32(p + 0x0c);
    *out = h;
    return h.version == kBOLTVersion;
}

BOLTGroupEntry ParseBOLTGroupEntry(const uint8_t* p) {
    BOLTGroupEntry e;
    e.flags = p[0];
    e.unk1 = p[1];
    e.numMembers = rd16(p + 2);
    e.size = rd32(p + 4);
    e.offset = rd32(p + 8);
    e.unk0c = rd32(p + 12);
    return e;
}

BOLTMemberEntry ParseBOLTMemberEntry(const uint8_t* p) {
    BOLTMemberEntry e;
    e.flags = p[0];
    e.preProc = p[1];
    e.freeProc = p[2];
    e.type = p[3];
    e.size = rd32(p + 4);
    e.offset = rd32(p + 8);
    e.unk0c = rd32(p + 12);
    return e;
}

bool BOLTDecompress(const uint8_t* src, size_t srcSize, uint8_t* dst, size_t dstSize, size_t* consumed) {
    MemorySource s{src, src + srcSize};
    const bool ok = DecodeTokens(s, dst, dstSize);
    if (consumed) *consumed = size_t(s.p - src);
    return ok;
}

// ---------------------------------------------------------------------------------------------------------------
// BOLTStream

bool BOLTStream::Fill(uint64_t blockStart) {
    if (!m_file || blockStart > m_file->size()) return false;
    if (!m_buf) m_buf.reset(new uint8_t[kBlockSize]);
    const uint64_t avail = m_file->size() - blockStart;
    const uint32_t n = uint32_t(std::min<uint64_t>(kBlockSize, avail));
    if (n && !m_file->read(blockStart, m_buf.get(), n)) return false;
    m_blockStart = blockStart;
    m_blockSize = n;
    return true;
}

bool BOLTStream::FirstBlock(uint64_t offset) {
    m_bytesLeft = 0;
    if (!m_file || offset > m_file->size()) return false;
    const uint64_t start = offset & ~uint64_t(0x7ff);  // the original reads from 2048-byte sector boundaries
    if (!(m_buf && m_blockStart == start && m_blockSize > 0) && !Fill(start)) return false;
    const uint32_t skip = uint32_t(offset - start);
    if (skip > m_blockSize) return false;
    m_bufPos = m_buf.get() + skip;
    m_bytesLeft = m_blockSize - skip;
    m_pos = offset;
    return true;
}

bool BOLTStream::NextBlock() {
    if (!m_file) return false;
    const uint64_t next = m_blockStart + m_blockSize;
    if (m_blockSize == 0 || next >= m_file->size() || !Fill(next)) {
        m_bytesLeft = 0;
        return false;
    }
    m_bufPos = m_buf.get();
    m_bytesLeft = m_blockSize;
    m_pos = next;
    return true;
}

bool BOLTStream::GetBytes(uint8_t* dst, size_t n) {
    while (n) {
        if (m_bytesLeft == 0 && !NextBlock()) return false;
        const size_t k = std::min<size_t>(n, m_bytesLeft);
        std::memcpy(dst, m_bufPos, k);
        dst += k;
        n -= k;
        m_bufPos += k;
        m_bytesLeft -= uint32_t(k);
        m_pos += k;
    }
    return true;
}

bool BOLTStream::LibRead(uint64_t offset, void* dst, size_t size) {
    return FirstBlock(offset) && GetBytes(static_cast<uint8_t*>(dst), size);
}

void* BOLTStream::Decompress(void* dst, size_t size, uint32_t flags) {
    void* block = dst;
    if (!block && !(block = std::malloc(size ? size : 1))) return nullptr;
    uint8_t* out = static_cast<uint8_t*>(block);
    const bool ok = (flags & BOLT_MEMBER_RAW) ? GetBytes(out, size) : DecodeTokens(*this, out, size);
    if (!ok) {
        if (!dst) std::free(block);
        return nullptr;
    }
    return block;
}

// ---------------------------------------------------------------------------------------------------------------
// Generic loaders

void InitDefault(BOLTLoadContext& c) {
    c.member->data = c.stream->Decompress(nullptr, c.member->entry.size, c.member->entry.flags);
}

void TermDefault(BOLTLoadContext& c) {
    std::free(c.member->data);
    c.member->data = nullptr;
}

void InitVarStrings(BOLTLoadContext& c) {
    InitDefault(c);
    uint8_t* raw = static_cast<uint8_t*>(c.member->data);
    if (!raw) return;
    const uint32_t size = c.member->entry.size;
    const int32_t count = size >= 4 ? int32_t(rd32(raw)) : 0;
    // The original rewrites the count words after the count with pointers to the strings that follow them; a count
    // whose words do not fit in the member would overwrite memory there, so it is refused here.
    if (count < 0 || uint64_t(count) * 4 + 4 > size) {
        std::free(raw);
        c.member->data = nullptr;
        return;
    }
    const size_t table = offsetof(BOLTVarStrings, str) + sizeof(const char*) * size_t(count > 0 ? count : 1);
    auto* vs = static_cast<BOLTVarStrings*>(std::malloc(table + size + 1));
    if (!vs) {
        std::free(raw);
        c.member->data = nullptr;
        return;
    }
    char* text = reinterpret_cast<char*>(vs) + table;
    std::memcpy(text, raw, size);
    text[size] = '\0';  // a last string running to the member's end is terminated here
    std::free(raw);
    vs->count = count;
    // Same walk as the original: string i starts after string i-1's NUL; stop at the member's end.
    const char* p = text + 4 + 4 * size_t(count);
    const char* const end = text + size;
    int32_t i = 0;
    for (; i < count && p <= end; ++i) {
        vs->str[i] = p;
        while (p < end && *p) ++p;
        ++p;
    }
    for (; i < count; ++i) vs->str[i] = end;  // never reached by the walk (the original leaves the file's words)
    c.member->data = vs;
}

void InitStreamFile(BOLTLoadContext& c) {
    if (c.member->entry.flags & (BOLT_MEMBER_RAW | BOLT_MEMBER_STREAM)) c.member->data = kBOLTStreamMember;
}

void TermStreamFile(BOLTLoadContext& c) { c.member->data = nullptr; }

#define BOLT_REP7(x) x, x, x, x, x, x, x
const BOLTProc kDefaultLoadProcs[BOLT_NumTypes] = {
    BOLT_REP7(InitDefault), InitDefault, InitDefault, InitVarStrings, InitDefault, InitStreamFile,  // 0-11
    BOLT_REP7(InitDefault), BOLT_REP7(InitDefault), InitDefault, InitDefault,                       // 12-27
};
const BOLTProc kDefaultFreeProcs[BOLT_NumTypes] = {
    BOLT_REP7(TermDefault), TermDefault, TermDefault, TermDefault, TermDefault, TermStreamFile,  // 0-11
    BOLT_REP7(TermDefault), BOLT_REP7(TermDefault), TermDefault, TermDefault,                    // 12-27
};
#undef BOLT_REP7

const BOLTProcs& DefaultBOLTProcs() {
    static const BOLTProcs procs{kDefaultLoadProcs, kDefaultFreeProcs, nullptr, 0, nullptr, 0};
    return procs;
}

// ---------------------------------------------------------------------------------------------------------------
// Libraries

bool OpenBOLTLib(BOLTLib** lib, const BOLTProcs& procs, const std::string& path) {
    if (!lib) return false;
    if (*lib) {
        ++(*lib)->refCount;
        return true;
    }
    auto l = std::make_unique<BOLTLib>();
    if (!l->file.open(path)) return false;
    l->fileSize = l->file.size();
    l->stream.SetFile(&l->file);
    uint8_t hdr[kBOLTHeaderSize];
    if (!l->stream.LibRead(0, hdr, sizeof hdr) || !ParseBOLTHeader(hdr, sizeof hdr, &l->header)) return false;
    const size_t dirSize = size_t(l->header.numGroups) * kBOLTEntrySize;
    if (kBOLTHeaderSize + dirSize > l->fileSize) return false;
    std::vector<uint8_t> dir(dirSize);
    if (dirSize && !l->stream.LibRead(kBOLTHeaderSize, dir.data(), dirSize)) return false;
    l->groups.resize(l->header.numGroups);
    for (size_t g = 0; g < l->groups.size(); ++g) l->groups[g].entry = ParseBOLTGroupEntry(&dir[g * kBOLTEntrySize]);
    l->name = path;
    l->procs = procs;
    *lib = l.release();
    return true;
}

bool CloseBOLTLib(BOLTLib** lib) {
    if (!lib || !*lib) return true;
    BOLTLib* l = *lib;
    if (l->refCount != 0) {
        --l->refCount;
        return true;
    }
    for (size_t g = l->groups.size(); g-- > 0;) {
        FreeBOLTGroup(l, BOLTId(uint32_t(g), 0), 2);
        FreeBOLTGroup(l, BOLTId(uint32_t(g), 0), 1);
    }
    delete l;
    *lib = nullptr;
    return true;
}

unsigned GetGroupIndex(BOLTLib* lib, uint32_t id) {
    BOLTGroup* g = GroupOf(lib, id);
    if (!g) return 0;
    const unsigned count = g->entry.numMembers;
    if (!g->members) {
        const size_t dirSize = size_t(count) * kBOLTEntrySize;
        if (uint64_t(g->entry.offset) + dirSize > lib->fileSize) return 0;
        std::vector<uint8_t> dir(dirSize);
        if (dirSize && !lib->stream.LibRead(g->entry.offset, dir.data(), dirSize)) return 0;
        g->members.reset(new BOLTMember[count ? count : 1]);
        for (unsigned i = 0; i < count; ++i) g->members[i].entry = ParseBOLTMemberEntry(&dir[i * kBOLTEntrySize]);
    }
    return BOLTMemberOf(id) < count ? count : 0;
}

void* GetBOLTMember(BOLTLib* lib, uint32_t id) {
    FSW_ASSET_TRACE("bolt", id, 0, lib ? lib->name.c_str() : nullptr);
    if (!GetGroupIndex(lib, id)) return nullptr;
    BOLTLoadContext c = MakeContext(lib, id);
    const BOLTMemberEntry& e = c.member->entry;
    if (e.preProc) {
        if (e.preProc >= lib->procs.numPreLoad || !lib->procs.preLoad[e.preProc]) return nullptr;
        lib->procs.preLoad[e.preProc](c);
    }
    if (!c.member->data) {
        if (e.type >= BOLT_NumTypes || !lib->procs.load || !lib->procs.load[e.type] || !MemberInFile(lib, e))
            return nullptr;
        // The original skips this seek for BOLT_GROUP_NOSEEK groups and reads from wherever its single stream is.
        // The one such group (MMIVIDEF.BLT group 1) has its member 0xcc bytes after its directory, so what positions
        // the stream there is not known yet (open in notes/RE.md); reading the member's own offset is what that
        // positioning must achieve for the loader to see the member's bytes.
        if (!lib->stream.FirstBlock(e.offset)) return nullptr;
        lib->procs.load[e.type](c);
    }
    return c.member->data;
}

bool FreeBOLTMember(BOLTLib* lib, uint32_t id) {
    if (!GetGroupIndex(lib, id)) return true;
    BOLTLoadContext c = MakeContext(lib, id);
    const BOLTMemberEntry& e = c.member->entry;
    if (e.freeProc && e.freeProc < lib->procs.numPreFree && lib->procs.preFree[e.freeProc])
        lib->procs.preFree[e.freeProc](c);
    if (c.member->data) {
        if (e.type < BOLT_NumTypes && lib->procs.free && lib->procs.free[e.type])
            lib->procs.free[e.type](c);
        else
            c.member->data = nullptr;
    }
    return true;
}

bool FreeBOLTGroup(BOLTLib* lib, uint32_t groupId, int mode) {
    BOLTGroup* g = GroupOf(lib, groupId);
    if (!g) return false;
    if (!g->members) return true;
    const unsigned count = GetGroupIndex(lib, groupId);
    if (!count) return false;
    if (mode & 2) {
        for (unsigned i = count; i-- > 0;) FreeBOLTMember(lib, (groupId & 0xffff0000u) | i);
    }
    // (mode & 2) == 0 frees a group loaded whole into memory in the original; the port never loads groups whole.
    return AttemptFreeIndex(lib, groupId);
}

void* MemberAddr(BOLTLib* lib, uint32_t id) {
    BOLTGroup* g = GroupOf(lib, id);
    if (!g || !g->members || BOLTMemberOf(id) >= g->entry.numMembers) return nullptr;
    return g->members[BOLTMemberOf(id)].data;
}

uint32_t MemberSize(BOLTLib* lib, uint32_t id) {
    BOLTGroup* g = GroupOf(lib, id);
    if (!g || !g->members || BOLTMemberOf(id) >= g->entry.numMembers) return 0;
    return g->members[BOLTMemberOf(id)].entry.size;
}

const BOLTMember* SetupMemberInfo(BOLTLib* lib, uint32_t id) {
    if (!GetGroupIndex(lib, id)) return nullptr;
    return &lib->groups[BOLTGroupOf(id)].members[BOLTMemberOf(id)];
}

bool ReadBOLTMemberData(BOLTLib* lib, uint32_t id, std::vector<uint8_t>* out, uint64_t* storedSize) {
    const BOLTMember* m = SetupMemberInfo(lib, id);
    if (!m || !MemberInFile(lib, m->entry) || !lib->stream.FirstBlock(m->entry.offset)) return false;
    out->resize(m->entry.size);
    if (!lib->stream.Decompress(out->data(), out->size(), m->entry.flags)) return false;
    if (storedSize) *storedSize = lib->stream.Position() - m->entry.offset;
    return true;
}

bool ReadBOLTMemberBlocks(BOLTLib* lib, uint32_t id, const BOLTBlockSink& sink, uint64_t* storedSize,
                          size_t rawBlock) {
    const BOLTMember* m = SetupMemberInfo(lib, id);
    if (!m) return false;
    if (!(m->entry.flags & BOLT_MEMBER_RAW)) {
        std::vector<uint8_t> data;
        return ReadBOLTMemberData(lib, id, &data, storedSize) && sink(data.data(), data.size());
    }
    if (!MemberInFile(lib, m->entry) || !lib->stream.FirstBlock(m->entry.offset)) return false;
    std::vector<uint8_t> buf(std::max<size_t>(1, std::min<size_t>(rawBlock, m->entry.size)));
    for (uint64_t left = m->entry.size; left;) {
        const size_t n = size_t(std::min<uint64_t>(left, buf.size()));
        if (!lib->stream.GetBytes(buf.data(), n) || !sink(buf.data(), n)) return false;
        left -= n;
    }
    if (storedSize) *storedSize = m->entry.size;
    return true;
}

// ---------------------------------------------------------------------------------------------------------------
// Hashes

uint32_t MakeNameHash(const char* name) {
    const size_t len = std::min<size_t>(std::strlen(name), 15);
    uint32_t h = 0;
    for (size_t i = 0; i < len; ++i) {
        h = (h + uint32_t(int32_t(static_cast<signed char>(name[i])))) * 0x401;
        h ^= h >> 6;
    }
    h *= 9;
    h ^= h >> 11;
    return h * 0x8001;
}

uint32_t Adler32(uint32_t adler, const uint8_t* data, size_t size) {
    if (!data) return 1;
    uint32_t a = adler & 0xffff, b = adler >> 16;
    while (size > 0) {
        const size_t n = std::min<size_t>(size, 0x15b0);  // the original's block (zlib's NMAX)
        size -= n;
        for (size_t i = 0; i < n; ++i) {
            a += data[i];
            b += a;
        }
        data += n;
        a %= 0xfff1;
        b %= 0xfff1;
    }
    return b << 16 | a;
}

}  // namespace MMI
