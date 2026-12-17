// Tests for the BOLT archive reader (engine/bolt): the decompressor on hand-made and round-tripped streams, synthetic
// archives through the library API and MMI::MMIFILE. `bolt_tests --data` reads every member of the four real
// archives of the install in FSW_TEST_INSTALL (exit 77 = skipped when it is not set).
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "bolt/bolt.h"
#include "bolt/mmifile.h"
#include "bolt_test_util.h"

namespace fs = std::filesystem;
static int g_failures = 0;
static int g_checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

static std::vector<uint8_t> decomp(const std::vector<uint8_t>& src, size_t size, bool* ok, size_t* used = nullptr) {
    std::vector<uint8_t> out(size, 0xee);
    *ok = MMI::BOLTDecompress(src.data(), src.size(), out.data(), out.size(), used);
    return out;
}

static void testDecompressTokens() {
    bool ok;
    // literal run, then a copy of distance 3 length 5 (overlapping)
    std::vector<uint8_t> s = {0x82, 'a', 'b', 'c', 0x32};  // copy: len = (3) + 0 + 2 = 5, dist = 2 + 1 = 3
    auto out = decomp(s, 8, &ok);
    CHECK(ok && std::string(out.begin(), out.end()) == "abcabcab");
    // long literal with an A prefix: 0xa1 -> A = 1 -> 1 * 16 + 3 + 1 = 20 bytes
    s = {0xa1, 0x83};
    for (int i = 0; i < 20; ++i) s.push_back(uint8_t('A' + i));
    out = decomp(s, 20, &ok);
    CHECK(ok && out[0] == 'A' && out[19] == 'A' + 19);
    // prefix count N adds to the copy length: 0xc0 (B = 0, N = 1) then copy 0x00 -> len = 0 + 0 + 1 + 2 = 3
    s = {0x80, 'x', 0xc0, 0x00};
    out = decomp(s, 4, &ok);
    CHECK(ok && std::string(out.begin(), out.end()) == "xxxx");
    // B from 0xc0 prefixes: distance = (lo | B << 4) + 1; B = 1 -> distance 17
    s = {0x8f};
    for (int i = 0; i < 16; ++i) s.push_back(uint8_t('a' + i));
    s.push_back(0x80);
    s.push_back('Z');
    s.push_back(0xc1);  // B = 1, N = 1
    s.push_back(0x00);  // dist 17, len 3
    out = decomp(s, 20, &ok);
    CHECK(ok && out[17] == 'a' && out[18] == 'b' && out[19] == 'c');
    // A literal run keeps B (the original resets only A and N there): 0x94 sets B = 1 (A = 0), the literal does not
    // clear it, so the following copy reaches 17 back.
    s = {0x8f};
    for (int i = 0; i < 16; ++i) s.push_back(uint8_t('a' + i));
    s.push_back(0x94);  // A = 0, B = 1, N = 1
    s.push_back(0x80);  // literal 1 byte (resets A, N)
    s.push_back('Z');
    s.push_back(0x10);  // dist = (0 | 1 << 4) + 1 = 17, len = 0 + 1 + 0 + 2 = 3
    out = decomp(s, 20, &ok);
    CHECK(ok && out[16] == 'Z' && out[17] == 'a' && out[18] == 'b' && out[19] == 'c');
    // 0x90 prefix: A = b & 3, B = (b >> 2) & 3
    s = {0x83, '1', '2', '3', '4', 0x91, 0x03};  // A = 1, N = 1: len = 8 + 0 + 1 + 2 = 11, dist 4
    out = decomp(s, 15, &ok);
    CHECK(ok && std::string(out.begin(), out.end()) == "123412341234123");
    // errors: overshooting the end, copying from before the start, running out of input
    s = {0x83, 'a', 'b', 'c', 'd'};
    decomp(s, 3, &ok);
    CHECK(!ok);
    s = {0x80, 'a', 0x01};  // distance 2 with one byte written
    decomp(s, 4, &ok);
    CHECK(!ok);
    s = {0x83, 'a', 'b'};
    decomp(s, 4, &ok);
    CHECK(!ok);
    s = {0x80, 'a', 0x00};  // copy len 2 -> 3 bytes, wanted 4: input ends
    decomp(s, 4, &ok);
    CHECK(!ok);
    // zero size: nothing read
    size_t used = 99;
    s = {};
    decomp(s, 0, &ok, &used);
    CHECK(ok && used == 0);
}

static void testRoundTrip() {
    for (uint32_t seed : {1u, 7u, 99u}) {
        for (size_t n : {size_t(1), size_t(2), size_t(17), size_t(1000), size_t(70000)}) {
            const auto data = bolttest::sampleData(n, seed);
            for (size_t chunk : {size_t(0), size_t(0x8000)}) {
                const auto packed = bolttest::compress(data, chunk);
                bool ok;
                size_t used = 0;
                const auto out = decomp(packed, data.size(), &ok, &used);
                CHECK(ok && out == data && used == packed.size());
                if (chunk && n > chunk) {  // chunks decompress on their own, one after the other
                    size_t pos = 0, at = 0;
                    bool all = true;
                    std::vector<uint8_t> joined;
                    while (at < n) {
                        const size_t k = std::min(chunk, n - at);
                        std::vector<uint8_t> part(k);
                        size_t u = 0;
                        all = all && MMI::BOLTDecompress(packed.data() + pos, packed.size() - pos, part.data(), k, &u);
                        pos += u;
                        at += k;
                        joined.insert(joined.end(), part.begin(), part.end());
                    }
                    CHECK(all && joined == data && pos == packed.size());
                }
            }
        }
    }
    // all zero (long copies of distance 1)
    std::vector<uint8_t> z(50000, 0);
    const auto packed = bolttest::compress(z);
    bool ok;
    CHECK(decomp(packed, z.size(), &ok) == z && ok);
    CHECK(packed.size() < 1000);
}

static void testHashes() {
    CHECK(MMI::MakeNameHash("a") == 0xca2e9442u);  // Jenkins' one-at-a-time
    // only the first 15 characters count
    CHECK(MMI::MakeNameHash("The quick brown fox jumps over the lazy dog") == MMI::MakeNameHash("The quick brown"));
    CHECK(MMI::MakeNameHash("The quick brown fox") != 0x519e91f5u);
    const char* w = "Wikipedia";
    CHECK(MMI::Adler32(1, reinterpret_cast<const uint8_t*>(w), 9) == 0x11e60398u);
    CHECK(MMI::Adler32(0, nullptr, 0) == 1);
    std::vector<uint8_t> big(100000, 0xff);
    uint32_t a = 1, b = 0;
    for (uint8_t x : big) a = (a + x) % 65521, b = (b + a) % 65521;
    CHECK(MMI::Adler32(1, big.data(), big.size()) == (b << 16 | a));
}

static fs::path tempDir(const char* tag) {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    fs::path d = fs::temp_directory_path() / ("fsw_bolt_" + std::string(tag) + "_" + std::to_string(stamp));
    fs::create_directories(d);
    return d;
}

static void testArchive() {
    using namespace bolttest;
    const fs::path dir = tempDir("lib");
    std::vector<std::vector<Member>> groups(2);
    // group 0: a VarStrings list, a compressed LoadFile, a raw LoadFile, a StreamFile (chunks of 0x8000)
    std::vector<uint8_t> vs(4 + 4 * 3, 0);
    put32(vs, 0, 3);
    for (const char* s : {"one.bin", "Two.REL", "three"}) vs.insert(vs.end(), s, s + std::strlen(s) + 1);
    groups[0].push_back({0x00, MMI::BOLT_VarStrings, vs, 0});
    groups[0].push_back({0x00, MMI::BOLT_LoadFile, sampleData(5000, 3), 0});
    groups[0].push_back({0x08, MMI::BOLT_LoadFile, sampleData(3000, 4), 0});
    groups[0].push_back({0x40, MMI::BOLT_StreamFile, sampleData(100000, 5), 0x8000});
    // group 1: a raw stream, an empty member, a member of a type past the table
    groups[1].push_back({0x48, MMI::BOLT_StreamFile, sampleData(40000, 6), 0});
    groups[1].push_back({0x00, MMI::BOLT_LoadFile, {}, 0});
    groups[1].push_back({0x00, 40, sampleData(10, 7), 0});
    const auto file = buildArchive(groups);
    CHECK(writeFile(dir / "TEST.BLT", file));

    MMI::BOLTLib* lib = nullptr;
    CHECK(MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), (dir / "TEST.BLT").string()));
    if (!lib) return;
    CHECK(std::memcmp(lib->header.magic, "BOLT", 4) == 0 && lib->header.version == 7);
    CHECK(lib->header.numGroups == 2 && lib->groups.size() == 2 && lib->header.fileSize == file.size());
    CHECK(lib->groups[0].entry.numMembers == 4 && lib->groups[1].entry.numMembers == 3);
    // directory read on first use
    CHECK(!lib->groups[0].members);
    CHECK(MMI::MemberAddr(lib, MMI::BOLTId(0, 1)) == nullptr && MMI::MemberSize(lib, MMI::BOLTId(0, 1)) == 0);
    CHECK(MMI::GetGroupIndex(lib, MMI::BOLTId(0, 3)) == 4);
    CHECK(MMI::GetGroupIndex(lib, MMI::BOLTId(0, 4)) == 0);
    CHECK(MMI::GetGroupIndex(lib, MMI::BOLTId(2, 0)) == 0);
    CHECK(MMI::MemberSize(lib, MMI::BOLTId(0, 1)) == 5000);
    const MMI::BOLTMember* info = MMI::SetupMemberInfo(lib, MMI::BOLTId(0, 2));
    CHECK(info && info->entry.flags == 0x08 && info->entry.type == MMI::BOLT_LoadFile && info->entry.unk0c == 0x12345678u);

    // VarStrings
    auto* names = static_cast<const MMI::BOLTVarStrings*>(MMI::GetBOLTMember(lib, MMI::BOLTId(0, 0)));
    CHECK(names && names->count == 3);
    if (names && names->count == 3) {
        CHECK(std::string(names->str[0]) == "one.bin" && std::string(names->str[1]) == "Two.REL" &&
              std::string(names->str[2]) == "three");
    }
    // loaded once: the same pointer again
    CHECK(MMI::GetBOLTMember(lib, MMI::BOLTId(0, 0)) == names);
    CHECK(MMI::MemberAddr(lib, MMI::BOLTId(0, 0)) == names);
    // compressed and raw LoadFile
    auto* p1 = static_cast<const uint8_t*>(MMI::GetBOLTMember(lib, MMI::BOLTId(0, 1)));
    CHECK(p1 && std::vector<uint8_t>(p1, p1 + 5000) == groups[0][1].data);
    auto* p2 = static_cast<const uint8_t*>(MMI::GetBOLTMember(lib, MMI::BOLTId(0, 2)));
    CHECK(p2 && std::vector<uint8_t>(p2, p2 + 3000) == groups[0][2].data);
    // StreamFile -> stream marker
    CHECK(MMI::GetBOLTMember(lib, MMI::BOLTId(0, 3)) == MMI::kBOLTStreamMember);
    // empty member, bad type, bad ids
    CHECK(MMI::GetBOLTMember(lib, MMI::BOLTId(1, 1)) != nullptr);
    CHECK(MMI::GetBOLTMember(lib, MMI::BOLTId(1, 2)) == nullptr);
    CHECK(MMI::GetBOLTMember(lib, MMI::BOLTId(1, 9)) == nullptr);
    CHECK(MMI::GetBOLTMember(lib, MMI::BOLTId(7, 0)) == nullptr);
    // tool read path, with stored sizes
    std::vector<uint8_t> data;
    uint64_t stored = 0;
    CHECK(MMI::ReadBOLTMemberData(lib, MMI::BOLTId(0, 3), &data, &stored) && data == groups[0][3].data);
    CHECK(stored == compress(groups[0][3].data, 0x8000).size());
    CHECK(MMI::ReadBOLTMemberData(lib, MMI::BOLTId(1, 0), &data, &stored) && data == groups[1][0].data &&
          stored == 40000);
    size_t pieces = 0;
    std::vector<uint8_t> joined;
    CHECK(MMI::ReadBOLTMemberBlocks(
        lib, MMI::BOLTId(1, 0),
        [&](const uint8_t* p, size_t n) {
            ++pieces;
            joined.insert(joined.end(), p, p + n);
            return true;
        },
        &stored, 4096));
    CHECK(joined == groups[1][0].data && pieces == 10);

    // Free: the member's data go, the directory stays while others are loaded
    CHECK(MMI::FreeBOLTMember(lib, MMI::BOLTId(0, 1)));
    CHECK(MMI::MemberAddr(lib, MMI::BOLTId(0, 1)) == nullptr);
    CHECK(MMI::FreeBOLTGroup(lib, MMI::BOLTId(0, 0), 1) == false);  // members still loaded
    CHECK(lib->groups[0].members);
    CHECK(MMI::FreeBOLTGroup(lib, MMI::BOLTId(0, 0), 2) == true);
    CHECK(!lib->groups[0].members);

    // MMIFILE on the compressed stream member: chunked reads in odd sizes
    {
        MMI::MMIFILE f;
        CHECK(f.Open(lib, MMI::BOLTId(0, 3), nullptr, 0x8000));
        CHECK(f.IsOpen() && f.IsMember() && f.GetFileSize() == 100000);
        CHECK(f.GetName().rfind("0x0003:", 0) == 0);
        std::vector<uint8_t> all;
        uint8_t buf[7777];
        int n;
        while ((n = f.Read(buf, sizeof buf)) > 0) all.insert(all.end(), buf, buf + n);
        CHECK(all == groups[0][3].data && !f.Failed());
        CHECK(f.Read(buf, 10) == 0);
        // seek back (restarts the member), forward (skips), relative, from the end, clamps
        CHECK(f.Seek(50000, 0) == 50000);
        CHECK(f.Read(buf, 100) == 100 && std::memcmp(buf, &groups[0][3].data[50000], 100) == 0);
        CHECK(f.Seek(-40100, 1) == 10000);
        CHECK(f.Read(buf, 10) == 10 && std::memcmp(buf, &groups[0][3].data[10000], 10) == 0);
        CHECK(f.Seek(-10, 2) == 99990);
        CHECK(f.Read(buf, 100) == 10 && std::memcmp(buf, &groups[0][3].data[99990], 10) == 0);
        CHECK(f.Seek(5, 2) == 99999);
        CHECK(f.Seek(-5, 0) == 0);
        CHECK(f.Read(buf, 4) == 4 && std::memcmp(buf, groups[0][3].data.data(), 4) == 0);
        CHECK(f.Seek(0, 7) == -1);
        f.Close();
        CHECK(!f.IsOpen() && MMI::MemberAddr(lib, MMI::BOLTId(0, 3)) == nullptr);
    }
    // a buffer that does not match the stored chunks: the read fails cleanly (the original traps)
    {
        MMI::MMIFILE f;
        CHECK(f.Open(lib, MMI::BOLTId(0, 3), nullptr, 0x4000));
        std::vector<uint8_t> big(100000);
        f.Read(big.data(), int(big.size()));
        CHECK(f.Failed());
    }
    // raw stream member, caller's buffer
    {
        MMI::MMIFILE f;
        std::vector<uint8_t> own(1000);
        CHECK(f.Open(lib, MMI::BOLTId(1, 0), own.data(), int(own.size())));
        std::vector<uint8_t> all(40000);
        CHECK(f.Read(all.data(), 40000) == 40000 && all == groups[1][0].data);
    }
    // not a stream member
    {
        MMI::MMIFILE f;
        CHECK(!f.Open(lib, MMI::BOLTId(0, 1), nullptr, 0));
    }
    // reference counting
    MMI::BOLTLib* same = lib;
    CHECK(MMI::OpenBOLTLib(&same, MMI::DefaultBOLTProcs(), "ignored") && same == lib && lib->refCount == 1);
    CHECK(MMI::CloseBOLTLib(&lib) && lib == same);
    CHECK(MMI::CloseBOLTLib(&lib) && lib == nullptr);

    // rejected files: wrong version, truncated directory, missing file
    auto bad = file;
    bad[4] = 6;
    CHECK(writeFile(dir / "BAD.BLT", bad));
    CHECK(!MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), (dir / "BAD.BLT").string()) && !lib);
    bad = std::vector<uint8_t>(file.begin(), file.begin() + 20);
    CHECK(writeFile(dir / "SHORT.BLT", bad));
    CHECK(!MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), (dir / "SHORT.BLT").string()) && !lib);
    CHECK(!MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), (dir / "NONE.BLT").string()) && !lib);
    // a member directory past the end of the file
    bad = file;
    bolttest::put32(bad, 16 + 8, uint32_t(file.size()));
    CHECK(writeFile(dir / "DIR.BLT", bad));
    CHECK(MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), (dir / "DIR.BLT").string()));
    CHECK(MMI::GetBOLTMember(lib, 0) == nullptr && MMI::GetGroupIndex(lib, 0) == 0);
    MMI::CloseBOLTLib(&lib);
    fs::remove_all(dir);
}

static void testPaths() {
    MMI::SetBOLTPath("/data");
    CHECK(MMI::MakePlatformFilePath("Bolt/fswaudio.blt") == fs::path("/data/BOLT/FSWAUDIO.BLT"));
    CHECK(MMI::MakePlatformFilePath("cdrom0:\\modules.blt") == fs::path("/data/MODULES.BLT"));
    CHECK(MMI::MakePlatformFilePath("\\VIDEO\\THQ.PSS;1") == fs::path("/data/VIDEO/THQ.PSS"));
    CHECK(MMI::MakePlatformFilePath("host0:/a//b") == fs::path("/data/A/B"));
    // plain-file MMIFILE
    const fs::path dir = tempDir("plain");
    MMI::SetBOLTPath(dir);
    CHECK(bolttest::writeFile(dir / "SUB" / "FILE.TXT", {'h', 'e', 'l', 'l', 'o'}));
    MMI::MMIFILE f;
    CHECK(!f.Open("sub/file.txt", "w"));
    CHECK(f.Open("sub/file.txt", "r") && !f.IsMember() && f.GetFileSize() == 5);
    char buf[8] = {};
    CHECK(f.Read(buf, 8) == 5 && std::string(buf) == "hello");
    CHECK(f.Seek(1, 0) == 1 && f.Read(buf, 2) == 2 && buf[0] == 'e' && buf[1] == 'l');
    CHECK(!f.Open("missing.txt", "r"));
    fs::remove_all(dir);
}

// ------------------------------------------------------------------------------------------------- real archives
struct ArchiveStats {
    uint64_t members = 0, bytes = 0, stored = 0, compressed = 0, failures = 0;
};

static int dataTests() {
    const char* env = std::getenv("FSW_TEST_INSTALL");
    if (!env || !*env) {
        std::puts("bolt_tests --data: FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    MMI::SetBOLTPath(env);
    for (const char* name : {"FSW.BLT", "BOLT/MMIVIDEF.BLT", "BOLT/FSWAUDIO.BLT", "MODULES.BLT"}) {
        MMI::BOLTLib* lib = nullptr;
        const fs::path path = MMI::MakePlatformFilePath(name);
        CHECK(MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), path.string()));
        if (!lib) continue;
        CHECK(std::memcmp(lib->header.magic, "BOLT", 4) == 0);
        CHECK(lib->header.fileSize == lib->fileSize);
        ArchiveStats st;
        for (uint32_t g = 0; g < lib->groups.size(); ++g) {
            const auto& ge = lib->groups[g].entry;
            CHECK(uint64_t(ge.offset) + ge.size <= lib->fileSize);
            const unsigned count = MMI::GetGroupIndex(lib, MMI::BOLTId(g, 0));
            CHECK(count == ge.numMembers);
            // members sorted by offset: each one's stored bytes end before the next starts and inside the group
            std::map<uint32_t, uint32_t> byOffset;
            for (unsigned m = 0; m < count; ++m) byOffset[lib->groups[g].members[m].entry.offset] = m;
            CHECK(byOffset.size() == count);
            const uint64_t dirEnd = uint64_t(ge.offset) + 16ull * count;
            for (auto it = byOffset.begin(); it != byOffset.end(); ++it) {
                const uint32_t m = it->second;
                const auto e = lib->groups[g].members[m].entry;
                CHECK(e.offset >= dirEnd);
                const auto next = std::next(it);
                const uint64_t limit = next != byOffset.end() ? next->first : uint64_t(ge.offset) + ge.size;
                uint64_t got = 0, stored = 0;
                const bool ok = MMI::ReadBOLTMemberBlocks(
                    lib, MMI::BOLTId(g, m), [&](const uint8_t*, size_t n) { got += n; return true; }, &stored);
                CHECK(ok && got == e.size);
                CHECK(e.offset + stored <= limit);
                if (!ok || got != e.size) {
                    ++st.failures;
                    std::fprintf(stderr, "  %s member 0x%04x:%04x failed\n", name, g, m);
                }
                ++st.members;
                st.bytes += e.size;
                st.stored += stored;
                if (!(e.flags & MMI::BOLT_MEMBER_RAW)) ++st.compressed;
            }
        }
        std::printf("%s: %zu groups, %llu members (%llu compressed), %llu bytes, %llu stored, %llu failures\n", name,
                    lib->groups.size(), (unsigned long long)st.members, (unsigned long long)st.compressed,
                    (unsigned long long)st.bytes, (unsigned long long)st.stored, (unsigned long long)st.failures);
        CHECK(st.failures == 0 && st.members > 0);
        if (std::string(name) == "MODULES.BLT") {
            // the IOP modules MMI::ModuleQuickLoad loads: ELF files (member 0 is the boot splash picture)
            int elves = 0;
            for (unsigned m = 0; m < lib->groups[0].entry.numMembers; ++m) {
                std::vector<uint8_t> d;
                if (MMI::ReadBOLTMemberData(lib, MMI::BOLTId(0, m), &d) && d.size() > 4 &&
                    std::memcmp(d.data(), "\x7f" "ELF", 4) == 0)
                    ++elves;
            }
            CHECK(elves == 8);
        }
        MMI::CloseBOLTLib(&lib);
    }
    std::printf("bolt_tests --data: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--data") return dataTests();
    testDecompressTokens();
    testRoundTrip();
    testHashes();
    testArchive();
    testPaths();
    std::printf("bolt_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures;
}
