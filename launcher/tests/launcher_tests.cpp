// Tests for the launcher's core: the ISO 9660 reader, disc identification, the manifest, install / verify / repair /
// cancel / uninstall, the settings files. They build a small synthetic PS2-style disc image in a temporary folder.
//
// `launcher_tests --disc` runs the checks against the real disc and install instead: FSW_TEST_ISO = the disc image,
// FSW_TEST_INSTALL = an install folder (either or both); exit 77 (skipped) when neither is set.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

#include "install.h"
#include "interface/location_table.h"
#include "assets.h"
#include "assets/writer.h"
#include "epilogue3.h"
#include "prepare.h"
#include "prepared_set.h"
#include "prepared/container.h"
#include "upgrade.h"
#include "languages.h"
#include "assets/languages.h"
#include "bolt/bolt.h"
#include "../../engine/tests/bolt_test_util.h"
#include "../../engine/tests/unread_file.h"
#include "vita.h"
#include "xbox_manifest.h"
#include "platform/iso9660.h"
#include "platform/settings_ini.h"
#include "platform/sha256.h"
#include "settings.h"
#include "process.h"
#include "../ui/l10n.h"
#include "platform/fs_util.h"

#if !defined(_WIN32)
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fs = std::filesystem;
using namespace fsw;

static int g_failures = 0, g_checks = 0;
#define CHECK(cond)                                                                    \
    do {                                                                               \
        ++g_checks;                                                                    \
        if (!(cond)) {                                                                 \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);       \
            ++g_failures;                                                              \
        }                                                                              \
    } while (0)

namespace {
// ---------------------------------------------------------------- a synthetic ISO 9660 image
struct Node {
    std::string name;
    bool dir = false;
    std::string data;
    std::vector<Node> children;
    uint32_t sector = 0, size = 0;  // assigned by the builder
};

void put32both(std::string& s, size_t at, uint32_t v) {
    for (int i = 0; i < 4; ++i) s[at + i] = char(v >> (8 * i));
    for (int i = 0; i < 4; ++i) s[at + 4 + i] = char(v >> (8 * (3 - i)));
}
void put16both(std::string& s, size_t at, uint16_t v) {
    s[at] = char(v), s[at + 1] = char(v >> 8), s[at + 2] = char(v >> 8), s[at + 3] = char(v);
}
std::string record(const std::string& id, uint32_t sector, uint32_t size, bool dir) {
    size_t len = 33 + id.size();
    if (len & 1) ++len;
    std::string r(len, '\0');
    r[0] = char(len);
    put32both(r, 2, sector);
    put32both(r, 10, size);
    r[25] = dir ? 2 : 0;
    put16both(r, 28, 1);
    r[32] = char(id.size());
    std::memcpy(&r[33], id.data(), id.size());
    return r;
}
std::string recordId(const Node& n) { return n.dir ? n.name : n.name + ";1"; }
// A directory's bytes: ".", "..", then the children; records never cross a 2048-byte sector.
std::string directoryBytes(const Node& dir, const Node& parent) {
    std::string out;
    auto add = [&](const std::string& r) {
        const size_t used = out.size() % 2048;
        if (used + r.size() > 2048) out.append(2048 - used, '\0');
        out += r;
    };
    add(record(std::string(1, '\0'), dir.sector, dir.size, true));
    add(record(std::string(1, '\1'), parent.sector, parent.size, true));
    for (const Node& c : dir.children) add(record(recordId(c), c.sector, c.dir ? c.size : uint32_t(c.data.size()), c.dir));
    out.append((2048 - out.size() % 2048) % 2048, '\0');
    return out;
}
uint32_t sectorsFor(size_t bytes) { return uint32_t((bytes + 2047) / 2048); }
void assignDirectories(Node& dir, uint32_t& next) {
    dir.size = uint32_t(directoryBytes(dir, dir).size());  // depends only on the names
    dir.sector = next;
    next += sectorsFor(dir.size);
    for (Node& c : dir.children)
        if (c.dir) assignDirectories(c, next);
}
void assignFiles(Node& dir, uint32_t& next) {
    for (Node& c : dir.children)
        if (c.dir) assignFiles(c, next);
        else c.sector = next, next += std::max<uint32_t>(1, sectorsFor(c.data.size()));
}
void writeTree(std::string& image, const Node& dir, const Node& parent) {
    const std::string bytes = directoryBytes(dir, parent);
    std::memcpy(&image[size_t(dir.sector) * 2048], bytes.data(), bytes.size());
    for (const Node& c : dir.children)
        if (c.dir) writeTree(image, c, dir);
        else if (!c.data.empty()) std::memcpy(&image[size_t(c.sector) * 2048], c.data.data(), c.data.size());
}
std::string buildIso(Node root) {
    root.dir = true;
    uint32_t next = 18;
    assignDirectories(root, next);
    assignFiles(root, next);
    std::string image(size_t(next) * 2048, '\0');
    std::string pvd(2048, '\0');
    pvd[0] = 1;
    std::memcpy(&pvd[1], "CD001", 5);
    pvd[6] = 1;
    std::memcpy(&pvd[8], "PLAYSTATION                     ", 32);
    std::memcpy(&pvd[40], "FSWTEST                         ", 32);
    put32both(pvd, 80, next);
    put16both(pvd, 120, 1);
    put16both(pvd, 124, 1);
    put16both(pvd, 128, 2048);
    const std::string rootRecord = record(std::string(1, '\0'), root.sector, root.size, true);
    std::memcpy(&pvd[156], rootRecord.data(), 34);
    std::memcpy(&image[16 * 2048], pvd.data(), 2048);
    image[17 * 2048] = char(255);
    std::memcpy(&image[17 * 2048 + 1], "CD001", 5);
    image[17 * 2048 + 6] = 1;
    writeTree(image, root, root);
    return image;
}

std::string bytes(size_t n, uint32_t seed) {
    std::mt19937 rng(seed);
    std::string s(n, '\0');
    for (char& c : s) c = char(rng());
    return s;
}
Node file(const std::string& name, std::string data) { return Node{ name, false, std::move(data), {} }; }
Node dir(const std::string& name, std::vector<Node> children) { return Node{ name, true, {}, std::move(children) }; }

const char* kCnf = "BOOT2 = cdrom0:\\SLES_531.14;1\r\nVER = 1.00\r\nVMODE = PAL\r\n";

// The test disc: the real layout's shape with small files, the cut files included so the selection is tested too.
Node testDiscTree(const std::string& exe) {
    std::vector<Node> lang;
    for (const char* code : { "ENG", "FRE", "GER", "ITA", "SPA" })
        lang.push_back(file(std::string("TEXT_") + code + ".LNG", bytes(1000 + code[0], uint32_t(code[1]))));
    for (int i = 0; i < 60; ++i) {  // enough names to need a second directory sector
        char name[32];
        std::snprintf(name, sizeof name, "PAD_%02d.LNG", i);
        lang.push_back(file(name, bytes(10 + i, 100 + i)));
    }
    return dir("", {
        file("SYSTEM.CNF", kCnf),
        file("SLES_531.14", exe),
        file("FSW.BLT", bytes(300000, 1)),
        file("MODULES.BLT", bytes(5000, 2)),
        file("DNAS300.IMG", bytes(3000, 3)),
        file("NETGUI.ELF", bytes(3000, 4)),
        dir("BOLT", { file("FSWAUDIO.BLT", bytes(2500000, 5)), file("MMIVIDEF.BLT", bytes(70000, 6)) }),
        dir("CINEMATI", { file("TRAIN1.CIN", bytes(4096, 7)), file("EMPTY.CIN", "") }),
        dir("CNF", { file("ICON_EN.SYS", bytes(964, 8)) }),
        dir("LANGUAGE", lang),
        dir("MODULES", { file("SNDRV100.IRX", bytes(1300, 9)), file("SMAP.IRX", bytes(1700, 10)) }),
        dir("NETGUI", { file("BG.RGB", bytes(2000, 11)), dir("IOPMODS", { file("DEV9.IRX", bytes(900, 12)) }) }),
        dir("VIDEO", { file("THQ.PSS", bytes(40000, 13)), file("PANDEMIC.PSS", bytes(50000, 14)) }),
    });
}

// A manifest made from a test image (as --print-manifest makes the real one), kept alive with its strings.
struct TestManifest {
    std::vector<std::string> paths, hashes;
    std::vector<install::ManifestFile> files;
    std::string cnfHash;
    install::Manifest manifest;
};
std::unique_ptr<TestManifest> manifestFor(const fs::path& isoPath) {
    auto m = std::make_unique<TestManifest>();
    iso::ImageFile image;
    iso::Volume volume;
    image.open(isoPath);
    volume.load(image.reader());
    std::vector<const iso::Entry*> picked;
    for (const iso::Entry& e : volume.entries())
        if (!e.directory && install::portUsesDiscPath(e.path, "SLES_531.14")) picked.push_back(&e);
    m->paths.reserve(picked.size());
    m->hashes.reserve(picked.size());
    for (const iso::Entry* e : picked) {
        std::string data(e->size, '\0');
        if (!data.empty()) iso::Volume::readFile(image.reader(), *e, 0, data.data(), data.size());
        m->paths.push_back(e->path);
        m->hashes.push_back(sha256Hex(data.data(), data.size()));
    }
    for (size_t i = 0; i < picked.size(); ++i) m->files.push_back({ m->paths[i].c_str(), picked[i]->size, m->hashes[i].c_str() });
    m->cnfHash = sha256Hex(kCnf, std::strlen(kCnf));
    m->manifest.files = m->files;
    m->manifest.disc = { "SLES_531.14", "SLES-53114", "Full Spectrum Warrior", m->cnfHash.c_str(), 0 };
    return m;
}

void writeFile(const fs::path& p, const std::string& data) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(data.data(), std::streamsize(data.size()));
}
std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(in), {});
}
bool anyPartFiles(const fs::path& dir) {
    std::error_code ec;
    if (!fs::exists(dir, ec)) return false;
    for (const auto& e : fs::recursive_directory_iterator(dir, ec))
        if (e.path().extension() == ".part") return true;
    return false;
}

// ---------------------------------------------------------------- tests
void testIsoReader(const fs::path& work, const fs::path& isoPath) {
    iso::ImageFile image;
    CHECK(image.open(isoPath));
    iso::Volume volume;
    std::string error;
    CHECK(volume.load(image.reader(), &error));
    CHECK(volume.systemId() == "PLAYSTATION");
    CHECK(volume.volumeId() == "FSWTEST");
    CHECK(volume.blocks() * 2048ull == image.size());
    const iso::Entry* audio = volume.find("bolt\\fswaudio.blt;1");
    CHECK(audio && audio->path == "BOLT/FSWAUDIO.BLT" && audio->size == 2500000);
    const iso::Entry* deep = volume.find("NETGUI/IOPMODS/DEV9.IRX");
    CHECK(deep && deep->size == 900);
    CHECK(volume.find("LANGUAGE/PAD_59.LNG") != nullptr);  // in the directory's second sector
    CHECK(volume.find("VIDEO") && volume.find("VIDEO")->directory);
    CHECK(volume.find("NOPE.BIN") == nullptr);
    if (audio) {
        const std::string expect = bytes(2500000, 5);
        std::string part(5000, '\0');
        CHECK(iso::Volume::readFile(image.reader(), *audio, 1234567, part.data(), part.size()));
        CHECK(part == expect.substr(1234567, 5000));
        CHECK(!iso::Volume::readFile(image.reader(), *audio, 2499999, part.data(), 2));  // past the end
    }
    const iso::Entry* empty = volume.find("CINEMATI/EMPTY.CIN");
    CHECK(empty && empty->size == 0);
    std::set<std::string> seen;  // every directory comes before its contents
    for (const iso::Entry& e : volume.entries()) {
        const size_t slash = e.path.rfind('/');
        if (slash != std::string::npos) CHECK(seen.count(e.path.substr(0, slash)) == 1);
        seen.insert(e.path);
    }

    CHECK(iso::bootFileFromSystemCnf(kCnf) == "SLES_531.14");
    CHECK(iso::bootFileFromSystemCnf("boot2=cdrom0:\\sles_531.14;1") == "SLES_531.14");
    CHECK(iso::bootFileFromSystemCnf("VER = 1.00\n") == "");
    CHECK(iso::normalizePath("/bolt\\x.blt;1") == "BOLT/X.BLT");

    // not ISO 9660
    const fs::path junk = work / "junk.bin";
    writeFile(junk, bytes(40000, 99));
    iso::ImageFile junkImage;
    CHECK(junkImage.open(junk));
    iso::Volume junkVolume;
    CHECK(!junkVolume.load(junkImage.reader(), &error));
    // a directory that points at itself as a child (a loop) is refused, not walked forever
    std::string looped = readFile(isoPath);
    {
        iso::Volume v;
        v.load(image.reader());
        const iso::Entry* bolt = v.find("BOLT");
        const iso::Entry* video = v.find("VIDEO");
        // make VIDEO's root record point at BOLT's extent: BOLT is then reached twice
        const std::string id = "VIDEO";
        const size_t rootDir = size_t(18) * 2048;
        const size_t at = looped.find(id, rootDir);
        CHECK(bolt && video && at != std::string::npos);
        if (bolt && at != std::string::npos) {
            const size_t rec = at - 33;
            const uint32_t s = bolt->firstSector();
            for (int i = 0; i < 4; ++i) looped[rec + 2 + i] = char(s >> (8 * i));
        }
    }
    writeFile(work / "loop.iso", looped);
    iso::ImageFile loopImage;
    iso::Volume loopVolume;
    CHECK(loopImage.open(work / "loop.iso"));
    CHECK(!loopVolume.load(loopImage.reader(), &error) && error.find("loop") != std::string::npos);
}

void testSelection() {
    for (const char* yes : { "SLES_531.14", "SYSTEM.CNF", "FSW.BLT", "MODULES.BLT", "BOLT/FSWAUDIO.BLT", "BOLT/MMIVIDEF.BLT",
                             "CINEMATI/TRAIN1.CIN", "VIDEO/THQ.PSS", "LANGUAGE/TEXT_ENG.LNG", "video/attract1.pss" })
        CHECK(install::portUsesDiscPath(yes, "SLES_531.14"));
    for (const char* no : { "DNAS300.IMG", "NETGUI.ELF", "NETGUI/BG.RGB", "NETGUI/IOPMODS/DEV9.IRX", "CNF/ICON_EN.SYS",
                            "MODULES/SNDRV100.IRX", "MODULES/SMAP.IRX", "BOLT", "BOLT/SUB/X.BLT", "OTHER.BIN" })
        CHECK(!install::portUsesDiscPath(no, "SLES_531.14"));

    // the real manifest: every file selected by the rule, no cut file, unique paths, proper hashes
    const install::Manifest& real = install::defaultManifest();
    CHECK(real.files.size() == 35);
    std::set<std::string> paths;
    bool hasExe = false, hasCnf = false;
    for (const install::ManifestFile& f : real.files) {
        CHECK(install::portUsesDiscPath(f.path, real.disc.bootFile));
        CHECK(paths.insert(f.path).second);
        CHECK(std::strlen(f.sha256) == 64 && std::strspn(f.sha256, "0123456789abcdef") == 64);
        CHECK(f.size > 0);
        hasExe |= std::string(f.path) == "SLES_531.14";
        hasCnf |= std::string(f.path) == "SYSTEM.CNF";
        const std::string p = f.path;
        CHECK(p.find("IRX") == std::string::npos && p.find("NETGUI") == std::string::npos && p.find("DNAS") == std::string::npos);
    }
    CHECK(hasExe && hasCnf);
    CHECK(std::string(real.disc.bootFile) == "SLES_531.14");
    CHECK(install::totalBytes(real) == 1748028486ull);
    CHECK(install::manifestId(real).size() == 16);
}

void testDiscCheck(const fs::path& work, const fs::path& isoPath, const install::Manifest& m) {
    CHECK(install::checkDisc(isoPath, m).kind == install::DiscCheck::Kind::Supported);
    CHECK(install::checkDisc(work / "missing.iso", m).kind == install::DiscCheck::Kind::Unreadable);
    CHECK(install::checkDisc(work / "junk.bin", m).kind == install::DiscCheck::Kind::NotIso);
    // the real manifest rejects the test disc (another executable)
    CHECK(install::checkDisc(isoPath).kind == install::DiscCheck::Kind::OtherBuild);

    Node other = testDiscTree(bytes(70000, 42));  // another game
    other.children[0].data = "BOOT2 = cdrom0:\\SCUS_973.16;1\r\n";
    writeFile(work / "other.iso", buildIso(other));
    const install::DiscCheck otherCheck = install::checkDisc(work / "other.iso", m);
    CHECK(otherCheck.kind == install::DiscCheck::Kind::OtherGame && otherCheck.bootFile == "SCUS_973.16");
    Node noCnf = testDiscTree(bytes(70000, 42));  // no SYSTEM.CNF
    noCnf.children.erase(noCnf.children.begin());
    writeFile(work / "nocnf.iso", buildIso(noCnf));
    CHECK(install::checkDisc(work / "nocnf.iso", m).kind == install::DiscCheck::Kind::NotPs2);
    writeFile(work / "build.iso", buildIso(testDiscTree(bytes(70000, 43))));  // same boot file, other executable
    CHECK(install::checkDisc(work / "build.iso", m).kind == install::DiscCheck::Kind::OtherBuild);
    const std::string data = readFile(isoPath);  // a truncated dump: the last file runs past the end
    writeFile(work / "short.iso", data.substr(0, data.size() - 4096));
    CHECK(install::checkDisc(work / "short.iso", m).kind == install::DiscCheck::Kind::Incomplete);
    Node missing = testDiscTree(bytes(70000, 42));  // a file of the manifest missing
    for (Node& c : missing.children)
        if (c.name == "VIDEO") c.children.pop_back();
    writeFile(work / "missingfile.iso", buildIso(missing));
    CHECK(install::checkDisc(work / "missingfile.iso", m).kind == install::DiscCheck::Kind::Incomplete);
    for (auto k : { install::DiscCheck::Kind::Unreadable, install::DiscCheck::Kind::OtherBuild, install::DiscCheck::Kind::Supported }) {
        install::DiscCheck c;
        c.kind = k;
        CHECK(!install::describe(c).empty());
    }
}

void testInstall(const fs::path& work, const fs::path& isoPath, const install::Manifest& m) {
    const fs::path dest = work / "install" / "fsw";
    using K = install::VerifyReport::Kind;
    CHECK(install::quickCheck(dest, m).kind == K::NotInstalled);
    CHECK(install::verify(dest, {}, m).kind == K::NotInstalled);

    // fresh install, with progress
    uint64_t lastDone = 0;
    bool monotonic = true;
    size_t calls = 0;
    install::Result r = install::install(isoPath, dest, [&](const install::Progress& p) {
        monotonic &= p.bytesDone >= lastDone && p.bytesDone <= p.bytesTotal;
        lastDone = p.bytesDone;
        ++calls;
        return true;
    }, m);
    CHECK(r.status == install::Status::Ok);
    CHECK(r.filesWritten == m.files.size() && r.filesKept == 0);
    CHECK(monotonic && calls > m.files.size() && lastDone == install::totalBytes(m));
    CHECK(fs::exists(dest / install::kMarkerName));
    CHECK(!anyPartFiles(dest));
    CHECK(!fs::exists(dest / "DNAS300.IMG") && !fs::exists(dest / "MODULES") && !fs::exists(dest / "NETGUI") &&
          !fs::exists(dest / "CNF") && !fs::exists(dest / "NETGUI.ELF"));
    CHECK(readFile(dest / "BOLT/FSWAUDIO.BLT") == bytes(2500000, 5));
    CHECK(fs::exists(dest / "CINEMATI/EMPTY.CIN") && fs::file_size(dest / "CINEMATI/EMPTY.CIN") == 0);
    install::VerifyReport v = install::verify(dest, {}, m);
    CHECK(v.kind == K::Ok && v.bad.empty() && v.checked == m.files.size());
    CHECK(install::quickCheck(dest, m).kind == K::Ok);

    // install again over a good install: everything kept
    r = install::install(isoPath, dest, {}, m);
    CHECK(r.status == install::Status::Ok && r.filesWritten == 0 && r.filesKept == m.files.size());

    // damage: one file changed (same size), one missing, one truncated, plus a file of the user's
    {
        const char old = readFile(dest / "VIDEO/THQ.PSS")[100];
        std::fstream f(dest / "VIDEO/THQ.PSS", std::ios::in | std::ios::out | std::ios::binary);
        f.seekp(100);
        f.put(char(old ^ 0x5a));
    }
    fs::remove(dest / "LANGUAGE/TEXT_GER.LNG");
    fs::resize_file(dest / "FSW.BLT", 1000);
    writeFile(dest / "user_notes.txt", "mine");
    v = install::verify(dest, {}, m);
    CHECK(v.kind == K::Damaged && v.bad.size() == 3);
    std::map<std::string, install::FileState::Kind> bad;
    for (const auto& b : v.bad) bad[b.path] = b.kind;
    CHECK(bad["VIDEO/THQ.PSS"] == install::FileState::Kind::WrongHash);
    CHECK(bad["LANGUAGE/TEXT_GER.LNG"] == install::FileState::Kind::Missing);
    CHECK(bad["FSW.BLT"] == install::FileState::Kind::WrongSize);
    CHECK(install::quickCheck(dest, m).kind == K::Damaged);  // size problems show without hashing
    CHECK(!install::describe(v).empty());

    // repair: only the three files are written again
    r = install::install(isoPath, dest, {}, m);
    CHECK(r.status == install::Status::Ok && r.filesWritten == 3 && r.filesKept == m.files.size() - 3);
    CHECK(install::verify(dest, {}, m).kind == K::Ok);

    // an interrupted install (marker removed first) is never good, even with every file in place
    fs::remove(dest / install::kMarkerName);
    CHECK(install::verify(dest, {}, m).kind == K::Incomplete);
    CHECK(install::quickCheck(dest, m).kind == K::Incomplete);
    // a marker naming another manifest
    writeFile(dest / install::kMarkerName, "[install]\ngame = fsw\nmanifest = 0000000000000000\n");
    CHECK(install::verify(dest, {}, m).kind == K::Damaged);
    CHECK(install::install(isoPath, dest, {}, m).status == install::Status::Ok);
    CHECK(install::verify(dest, {}, m).kind == K::Ok);

    // verify can be cancelled
    size_t verifyCalls = 0;
    CHECK(install::verify(dest, [&](const install::Progress&) { return ++verifyCalls < 3; }, m).kind == K::Cancelled);

    // uninstall: removes what the install wrote, keeps the user's file (and so the folder)
    std::string error;
    writeFile(dest / install::kUpgradeRecord, "[upgrade]\nbase = ps2-eu\n");  // the upgrade record goes too
    CHECK(install::uninstall(dest, &error, m));
    CHECK(!fs::exists(dest / "BOLT") && !fs::exists(dest / "FSW.BLT") && !fs::exists(dest / install::kMarkerName));
    CHECK(!fs::exists(dest / install::kUpgradeRecord));
    CHECK(fs::exists(dest / "user_notes.txt"));
    fs::remove(dest / "user_notes.txt");
    CHECK(install::uninstall(dest, &error, m));
    CHECK(!fs::exists(dest));
    CHECK(install::uninstall(dest, &error, m));  // nothing there: fine

    // cancel part way: no marker, no .part files left, the files done so far stay for the next run
    r = install::install(isoPath, dest, [&](const install::Progress& p) {
        return !(p.phase == install::Progress::Phase::Copying && p.file == "BOLT/FSWAUDIO.BLT" && p.bytesDone > 0);
    }, m);
    CHECK(r.status == install::Status::Cancelled);
    CHECK(!fs::exists(dest / install::kMarkerName));
    CHECK(!anyPartFiles(dest));
    CHECK(!fs::exists(dest / "BOLT/FSWAUDIO.BLT"));
    CHECK(install::verify(dest, {}, m).kind == K::Incomplete);
    r = install::install(isoPath, dest, {}, m);
    CHECK(r.status == install::Status::Ok && r.filesKept > 0 && r.filesWritten < m.files.size());
    CHECK(install::verify(dest, {}, m).kind == K::Ok);

    // not enough space: nothing written, no marker
    const fs::path dest2 = work / "install2";
    r = install::install(isoPath, dest2, {}, m, ~0ull / 2);
    CHECK(r.status == install::Status::NoSpace);
    CHECK(!fs::exists(dest2 / install::kMarkerName) && !fs::exists(dest2 / "FSW.BLT"));

    // the image's data differs from the manifest: the file is not put in place, no marker
    auto wrong = manifestFor(isoPath);
    for (size_t i = 0; i < wrong->files.size(); ++i)
        if (wrong->paths[i] == "VIDEO/THQ.PSS") wrong->hashes[i] = std::string(64, '0'), wrong->files[i].sha256 = wrong->hashes[i].c_str();
    const fs::path dest3 = work / "install3";
    r = install::install(isoPath, dest3, {}, wrong->manifest);
    CHECK(r.status == install::Status::BadData);
    CHECK(!fs::exists(dest3 / "VIDEO/THQ.PSS") && !fs::exists(dest3 / install::kMarkerName) && !anyPartFiles(dest3));

    // a rejected disc never touches the destination
    const fs::path dest4 = work / "install4";
    CHECK(install::install(work / "other.iso", dest4, {}, m).status == install::Status::DiscRejected);
    CHECK(!fs::exists(dest4));

#if !defined(_WIN32)
    // a second writer on the same folder is refused
    fs::create_directories(dest3);
    const int fd = ::open(dest3.c_str(), O_RDONLY | O_DIRECTORY);
    CHECK(fd >= 0 && ::flock(fd, LOCK_EX | LOCK_NB) == 0);
    CHECK(install::install(isoPath, dest3, {}, m).status == install::Status::Busy);
    if (fd >= 0) ::close(fd);
#endif
}

void testPrepared(const fs::path& work) {
    using namespace fsw;
    const auto root = work / "prepared-test", dir = root / "prepared";
    fs::create_directories(dir);
    const prepared::Buffer marker{65};
    std::ofstream(root / install::kMarkerName) << "A";
    auto inventory = [&](unsigned version) {
        std::ofstream(dir / "levels.txt") << "FSWL " << version << " " << prepared::identify(marker).checksum
            << "\ndisc-test.pak.fswl 3\nimages.fswl 4\nend\n";
    };
    inventory(prepared::version);
    CHECK(!install::preparedCurrent(root));
    std::ofstream(dir / "disc-test.pak.fswl") << "pak";
    std::ofstream(dir / "images.fswl") << "bank";
    CHECK(install::preparedCurrent(root));
    const auto mark = "FSWL " + std::to_string(prepared::version) + " " +
                      std::to_string(prepared::identify(marker).checksum) + "\n";
    std::ofstream(dir / "levels.txt") << mark << "images.fswl 4\nend\n";
    CHECK(!install::preparedCurrent(root));
    std::ofstream(dir / "levels.txt") << mark << "disc-test.pak.fswl 3\ndisc-test.pak.fswl 3\nend\n";
    CHECK(!install::preparedCurrent(root));
    // An earlier failed import could leave only PC levels in a mixed
    // inventory. Retry even if every remaining file has the stated size.
    fs::create_directory(root / install::kPs2ImportDir);
    const auto importMarker = root / install::kPs2ImportDir / install::kPs2ImportMarker;
    std::ofstream(importMarker) << "[import]\nlevels = Epilogue3\n";
    std::ofstream(dir / "direct-shell.pak.fswl") << "pak";
    std::ofstream(dir / "disc-shell.pak.fswl") << "pak";
    std::ofstream(dir / "disc-dl3.pak.fswl") << "pak";
    std::ofstream(dir / "levels.txt") << mark << "direct-shell.pak.fswl 3\nend\n";
    CHECK(!install::preparedCurrent(root));
    std::ofstream(dir / "levels.txt") << mark << "disc-shell.pak.fswl 3\ndirect-shell.pak.fswl 3\nend\n";
    CHECK(!install::preparedCurrent(root));
    std::ofstream(dir / "levels.txt") << mark << "disc-shell.pak.fswl 3\ndisc-dl3.pak.fswl 3\nend\n";
    CHECK(!install::preparedCurrent(root));
    std::ofstream(dir / "levels.txt") << mark << "disc-shell.pak.fswl 3\ndisc-dl3.pak.fswl 3\ndirect-shell.pak.fswl 3\nend\n";
    CHECK(install::preparedCurrent(root));
    std::ofstream(importMarker) << "[import]\nlevels = Epilogue2,Epilogue3\n";
    CHECK(!install::preparedCurrent(root));
    std::ofstream(importMarker) << "[import]\nlevel = Epilogue3\n";
    CHECK(install::preparedCurrent(root));
    std::ofstream(importMarker) << "[import]\nlevels = unknown\n";
    CHECK(!install::preparedCurrent(root));
    fs::remove(importMarker);
    inventory(prepared::version - 1);
    CHECK(!install::preparedCurrent(root));
    inventory(prepared::version);
    std::ofstream(root / install::kUpgradeRecord) << "new";
    CHECK(!install::preparedCurrent(root));
    std::ofstream(dir / "mine.txt") << "keep";
    CHECK(install::removePrepared(root, nullptr));
    CHECK(fs::exists(dir / "mine.txt") && !fs::exists(dir / "disc-test.pak.fswl") &&
          !fs::exists(dir / "levels.txt") && !fs::exists(dir / "images.fswl"));

    // Ten Hammers' levels have the names of its paks, and its own revision counts
    std::string th = "[install]\ngame = fswth\n";
    std::ofstream(root / install::kMarkerName) << th;
    fs::remove(root / install::kUpgradeRecord);
    CHECK(install::holdsTh(root));
    th = "FSWL " + std::to_string(prepared::version) + " TH" + install::thPreparedVersion() + " " +
         std::to_string(prepared::identify({reinterpret_cast<const uint8_t*>(th.data()), th.size()}).checksum) + "\n";
    std::ofstream(dir / "br_bridge.pak.fswl") << "pak";
    std::ofstream(dir / "levels.txt") << th << "br_bridge.pak.fswl 3\nend\n";
    CHECK(install::preparedCurrent(root));
    std::ofstream(dir / "levels.txt") << mark << "br_bridge.pak.fswl 3\nend\n";
    CHECK(!install::preparedCurrent(root));
    std::ofstream(dir / "levels.txt") << th << "mine.pak.fswl 3\nend\n";
    std::ofstream(dir / "mine.pak.fswl") << "pak";
    CHECK(!install::preparedCurrent(root));
    CHECK(install::removePrepared(root, nullptr) && !fs::exists(dir / "br_bridge.pak.fswl") && fs::exists(dir / "mine.pak.fswl"));
}

// The pack step that ends an install (assets.h installPacked / finishPacked) and the install format the launcher's
// UPGRADE button reads. The synthetic disc's install is not one pack() accepts (its manifest is the test's own), so
// this covers the paths around it: keep plain, a failed pack step leaves a good plain install, a failed install is
// not packed, and the format of plain, current and older packages.
void testPackStep(const fs::path& work, const fs::path& isoPath, const install::Manifest& m) {
    using namespace fsw::install;
    const fs::path dest = work / "packstep";
    InstallOptions plain;
    plain.keepPlain = true;
    bool packing = false;
    std::string note = "x";
    Result r = installPacked(isoPath, dest, plain, [&](const Progress& p) { return packing |= p.packing, true; }, m, &note);
    CHECK(r.status == Status::Ok && note.empty() && !packing && !packed(dest));
    CHECK(quickCheck(dest, m).kind == VerifyReport::Kind::Ok);
    CHECK(installFormat(dest) == InstallFormat::Plain);
    // the default: the pack step runs; here it refuses the test manifest's install, and the install stays good
    r = installPacked(isoPath, dest, {}, {}, m, &note);
    CHECK(r.status == Status::Ok && note.rfind("The files stay plain", 0) == 0 && !packed(dest));
    CHECK(r.message.find(note) != std::string::npos);
    CHECK(verify(dest, {}, m).kind == VerifyReport::Kind::Ok);
    // a failed install or import is never packed
    Result failed;
    failed.status = Status::BadData;
    failed.message = "bad";
    CHECK(finishPacked(failed, dest, {}, {}, &note).message == "bad" && note.empty());
    // a cancelled install: no pack step
    r = installPacked(isoPath, work / "packstep-cancel", {}, [](const Progress&) { return false; }, m, &note);
    CHECK(r.status == Status::Cancelled && note.empty());
    // formats: packages of this version, an older one, and a marker without a version
    fs::create_directories(dest / "assets");
    writeFile(dest / "assets" / "index.fswi", "FSWI");
    std::string marker = readFile(dest / kMarkerName);
    writeFile(dest / kMarkerName, marker + "\n[assets]\nformat = 1\n");
    CHECK(installFormat(dest) == InstallFormat::Current);
    writeFile(dest / kMarkerName, marker + "\n[assets]\nformat = 0\n");
    CHECK(installFormat(dest) == InstallFormat::Old);
    writeFile(dest / kMarkerName, marker);
    CHECK(installFormat(dest) == InstallFormat::Old);
    fs::remove_all(dest);
    fs::remove_all(work / "packstep-cancel");
}

#ifndef _WIN32
// The three settings files while they can't be read: they stay as they are, and once they can be read again only the
// player's changes go in
void testUnreadSettings(const fs::path& work, fsw::tests::Unread how) {
    using namespace fsw::launcher;
    using fsw::tests::UnreadFile;
    const fs::path folder = work / "unread" / "cfg", li = folder / "launcher.ini", gi = folder / "fsw.ini", th = folder / "fswth.ini";
    fs::remove_all(work / "unread");
    LauncherSettings s;
    s.installDir = work / "elsewhere";
    s.language = "GER";
    s.checkUpdates = false;
    GameSettings g;
    g.language = "ITA";
    g.fpsLimit = 50;
    g.graphics.levelFog = false;
    CHECK(saveLauncherSettings(s, li) && saveGameSettings(g, gi) && saveThFrameRate(1, th) && saveThStartFilm(fsw::StartFilm::Off, th));
    for (const auto& file : {li, gi, th}) std::ofstream(file, std::ios::app) << "\n[future]\nthing = 1\n";
    const std::string launcher = readFile(li), game = readFile(gi), tenHammers = readFile(th);
    const auto with = [](std::string text, const std::string& line, const std::string& now) {
        const size_t at = text.find("\n" + line + "\n");
        CHECK(at != std::string::npos);
        return at == std::string::npos ? text : text.replace(at + 1, line.size(), now);
    };
    {
        const UnreadFile a(li, how), b(gi, how), c(th, how);
        s = loadLauncherSettings(li);
        g = loadGameSettings(gi);
        CHECK(s.installDir.empty() && s.language == "system" && g.language == "system" && g.graphics.levelFog);
        CHECK(!saveLauncherSettings(s, li) && !saveGameSettings(g, gi));
        s.uiScalePercent = 125;
        g.vsync = !g.vsync;
        CHECK(!saveLauncherSettings(s, li) && !saveGameSettings(g, gi) && !saveThFrameRate(0, th) && !saveThStartFilm(fsw::StartFilm::New, th));
        CHECK(a.IsUntouched() && b.IsUntouched() && c.IsUntouched());
    }
    CHECK(readFile(li) == launcher && readFile(gi) == game && readFile(th) == tenHammers);
    CHECK(saveLauncherSettings(s, li) && readFile(li) == with(launcher, "ui_scale = 0", "ui_scale = 125"));
    CHECK(saveGameSettings(g, gi) && readFile(gi) == with(game, g.vsync ? "vsync = 0" : "vsync = 1", g.vsync ? "vsync = 1" : "vsync = 0"));
    CHECK(saveThStartFilm(fsw::StartFilm::Original, th) && readFile(th) == with(tenHammers, "start_film = off", "start_film = original"));
    // read again, all as always
    s = loadLauncherSettings(li);
    CHECK(s.installDir == work / "elsewhere" && s.language == "GER" && !s.checkUpdates && s.uiScalePercent == 125);
    s.language = "system";
    CHECK(saveLauncherSettings(s, li) && loadLauncherSettings(li).language == "system");
    g = loadGameSettings(gi);
    CHECK(g.language == "ITA" && g.fpsLimit == 50 && !g.graphics.levelFog);
    fs::remove_all(work / "unread");
}
#endif

void testSettings(const fs::path& work) {
    using namespace fsw::launcher;
    const fs::path li = work / "cfg" / "launcher.ini", gi = work / "cfg" / "fsw.ini";
    const LauncherSettings defaults = loadLauncherSettings(li);
    CHECK(defaults.installDir.empty() && defaults.prompts == PromptStyle::Auto && defaults.uiScalePercent == 0);
    LauncherSettings s;
    s.installDir = work / "Spiele" / "Full Spectrum Warrior \xC3\xA9";
    s.prompts = PromptStyle::PlayStation;
    s.uiScalePercent = 150;
    s.lastImage = "/x/y.iso";
    s.pcData = true;
    CHECK(saveLauncherSettings(s, li));
    { std::ofstream(li, std::ios::app) << "\n[future]\nthing = 1\n"; }  // keys this version does not know survive
    LauncherSettings back = loadLauncherSettings(li);
    CHECK(back.installDir == s.installDir && back.prompts == PromptStyle::PlayStation && back.uiScalePercent == 150 &&
          back.lastImage == s.lastImage);
    CHECK(!defaults.keepPlainFiles && !back.keepPlainFiles);
    s.keepPlainFiles = true;
    CHECK(saveLauncherSettings(s, li) && loadLauncherSettings(li).keepPlainFiles);
    s.keepPlainFiles = false;
    CHECK(saveLauncherSettings(s, li));
    CHECK(saveLauncherSettings(back, li));
    CHECK(readFile(li).find("thing = 1") != std::string::npos);
    // the launcher's own language: "system" (the system's, English when none of the five), else a game language code
    CHECK(defaults.language == "system" && launcherLanguage(defaults) == systemGameLanguage());
    {
        LauncherSettings l = back;
        l.language = "GER";
        CHECK(saveLauncherSettings(l, li) && loadLauncherSettings(li).language == "GER" && launcherLanguage(loadLauncherSettings(li)) == "GER");
        l.language = "FAO";  // not a language the launcher has: saved as the system's
        CHECK(saveLauncherSettings(l, li) && loadLauncherSettings(li).language == "system");
        CHECK(saveLauncherSettings(back, li));
    }
    CHECK(installDir(back) == s.installDir);
    CHECK(!defaults.pcData && back.pcData);
    CHECK(dataDir(back, false) == s.installDir && dataDir(back, true) == s.installDir / "pc");
    CHECK(install::manifestId(install::kXboxReleases[0].manifest) !=
          install::manifestId(install::kXboxReleases[1].manifest));
    for (const auto& r : install::kXboxReleases) {
        selectData(back, r.manifest);
        CHECK(!back.pcData && legacyDataDir(back) == s.installDir / r.folder && dataDir(back) == s.installDir);
        CHECK(legacyFolderName(back) == r.folder);
        CHECK(saveLauncherSettings(back, li));
        CHECK(&selectedManifest(loadLauncherSettings(li)) == &r.manifest);
        auto folder = work / r.folder;
        fs::create_directories(folder);
        std::ofstream(folder / (std::string(r.folder) + ".partial")) << r.manifest.disc.serial;
        CHECK(&install::installedManifest(folder) == &r.manifest);
        CHECK(install::uninstall(folder, nullptr, r.manifest));
        CHECK(&install::installedManifest(folder) == &install::defaultManifest());
    }
    selectData(back, install::pcManifest());
    CHECK(back.xboxRelease.empty() && legacyDataDir(back) == s.installDir / "pc" && dataDir(back) == s.installDir);
    auto checkPlay = [&](const install::Manifest& release, const fs::path& expected) {
        selectData(back, release);
        CHECK(saveLauncherSettings(back, li));
        const auto selected = loadLauncherSettings(li);
        CHECK(&selectedManifest(selected) == &release);
        const auto args = runtimeArguments(dataDir(selected), gi);
        CHECK(args.size() == 4 && args[0] == "--data" && args[1] == pathToUtf8(expected) &&
              args[2] == "--settings" && args[3] == pathToUtf8(gi));
    };
    {
        auto vr = back;
        vr.vrInput = 1;
        vr.vrSmooth = vr.vrSeated = true;
        CHECK(runtimeArguments(s.installDir, gi, &vr).size()==4);
        vr.vrView = 2;
        CHECK(saveLauncherSettings(vr,li));
        auto loaded = loadLauncherSettings(li);
        auto args = runtimeArguments(s.installDir, gi, &loaded);
        CHECK(args.size()==9 && args[4]=="--vr" && args[5]=="--vr-chase" && args[6]=="--vr-hands" &&
              args[7]=="--vr-seated" && args[8]=="--vr-smooth");
    }
    // one install (upgrade.h): every release plays from the install folder itself
    for (const auto& release : install::kXboxReleases) checkPlay(release.manifest, s.installDir);
    checkPlay(install::ps2UsaManifest(), s.installDir);
    selectData(back, install::ps2UsaManifest());
    CHECK(saveLauncherSettings(back, li));
    CHECK(&selectedManifest(loadLauncherSettings(li)) == &install::ps2UsaManifest());
    CHECK(install::ps2UsaManifest().files.size() == 27);
    auto usaFolder = work / "ps2-usa";
    fs::create_directories(usaFolder);
    std::ofstream(usaFolder / "ps2-usa.partial") << "SLUS-21145";
    CHECK(&install::installedManifest(usaFolder) == &install::ps2UsaManifest());
    CHECK(install::uninstall(usaFolder, nullptr, install::ps2UsaManifest()));
    CHECK(&install::installedManifest(usaFolder) == &install::defaultManifest());
    // the PS2 PAL retail disc (same serial as the review build, its own FSW.BLT, program and LNG files)
    CHECK(install::ps2PalManifest().files.size() == 35 && install::ps2ReleaseManifest(install::ps2PalManifest()));
    CHECK(install::ps2ReleaseManifest(install::ps2UsaManifest()) && !install::ps2ReleaseManifest(install::defaultManifest()));
    checkPlay(install::ps2PalManifest(), s.installDir);
    fs::create_directories(usaFolder);
    std::ofstream(usaFolder / "ps2-eu-retail.partial") << "SLES-53114";
    CHECK(&install::installedManifest(usaFolder) == &install::ps2PalManifest());
    CHECK(install::uninstall(usaFolder, nullptr, install::ps2PalManifest()));
    CHECK(&install::installedManifest(usaFolder) == &install::defaultManifest());
    CHECK(install::ps2Releases().size() == 4 && install::ps2JapanManifest().files.size() == 28 &&
          install::ps2KoreaManifest().files.size() == 28);
    for (const auto& [folder, manifest] : install::ps2Releases()) {
        checkPlay(*manifest, s.installDir);
        fs::create_directories(usaFolder);
        std::ofstream(usaFolder / (std::string(folder) + ".partial")) << manifest->disc.serial;
        CHECK(&install::installedManifest(usaFolder) == manifest);
        CHECK(install::uninstall(usaFolder, nullptr, *manifest));
        const auto* release = install::releaseOf(*manifest);
        CHECK(release && std::string(release->id) == folder);
    }
    {
        // settings of launchers before the one key for every PS2 release
        writeFile(li, "[launcher]\nps2_usa = 1\n");
        CHECK(&selectedManifest(loadLauncherSettings(li)) == &install::ps2UsaManifest());
        writeFile(li, "[launcher]\nps2_pal_retail = 1\n");
        CHECK(&selectedManifest(loadLauncherSettings(li)) == &install::ps2PalManifest());
    }
    checkPlay(install::defaultManifest(), s.installDir);
    checkPlay(install::pcManifest(), s.installDir);
    CHECK(installDir(LauncherSettings{}) == defaultInstallDir());

    {   // Ten Hammers: its choices; the rest of the file stays
        const fs::path th = gi.parent_path() / "fswth.ini";
        CHECK(loadThFrameRate(th) == 0);
        writeFile(th, "[display]\nwindow_mode = windowed\n");
        for (int rate = int(std::size(display::rates)) - 1; rate >= 0; --rate) {
            CHECK(saveThFrameRate(rate, th) && loadThFrameRate(th) == rate);
            const auto doc = fsw::ini::parse(readFile(th));
            CHECK(doc.find("display", "window_mode") && *doc.find("display", "window_mode") == "windowed");
        }
        writeFile(th, "[display]\nfps_limit = 100\n");  // edited by hand: the nearest one
        CHECK(display::rates[loadThFrameRate(th)].fps == 120);
        for (const auto film : {fsw::StartFilm::Off, fsw::StartFilm::Original, fsw::StartFilm::New}) {
            CHECK(saveThStartFilm(film, th));
            const auto doc = fsw::ini::parse(readFile(th));
            CHECK(doc.find("extras", "start_film") && fsw::StartFilmFrom(*doc.find("extras", "start_film")) == film);
        }
        CHECK(display::rates[loadThFrameRate(th)].fps == 120);
        fs::remove(th);
    }
    GameSettings g = loadGameSettings(gi);
    CHECK(g.language == "system" && g.width == 0 && g.windowMode == WindowMode::Borderless && g.vsync);
    g.language = "GER";
    g.width = 3440, g.height = 1440;
    g.windowMode = WindowMode::Fullscreen;
    g.aspect = 4;
    g.internalHeight = 720;
    g.fsr = g.dynamic = true;
    g.fpsLimit = 50;
    g.smoothMotion = false;
    g.colours = 1;
    CHECK(g.prepared);
    g.prepared = false;
    g.simHz = 50;
    g.prompts = PromptStyle::Nintendo;
    g.vsync = false;
    // A game binding with a cleared slot and a semicolon survives launcher edits.
    writeFile(gi, "[controls]\nACTION_BUTTON = \"none ; SC200\"\n");
    CHECK(saveGameSettings(g, gi));
    const auto bindings = fsw::ini::parse(readFile(gi));
    const auto* action = bindings.find("controls", "ACTION_BUTTON");
    CHECK(action && *action == "none ; SC200");
    GameSettings gb = loadGameSettings(gi);
    CHECK(gb.language == "GER" && gb.width == 3440 && gb.height == 1440 && gb.windowMode == WindowMode::Fullscreen && !gb.vsync);
    CHECK(gb.internalHeight == 720 && gb.aspect == 4 && gb.dynamic && gb.fsr);
    CHECK(gb.fpsLimit == 50 && !gb.smoothMotion && gb.colours == 1);
    CHECK(!gb.prepared);
    CHECK(gb.simHz == 50 && gb.prompts == PromptStyle::Nintendo);
    CHECK(gb.effectiveLanguage() == "GER");
    // the game's PC options ([graphics], fsw/game/pc_options.h): PS2 defaults, the PC values round trip
    CHECK(gb.graphics == game::PcOptions{});
    gb.graphics.levelFog = false;
    gb.graphics.drawDistance = game::DrawDistance::Pc;
    gb.graphics.shadows = game::ShadowDetail::Low;
    gb.graphics.characterDetail = game::CharacterDetail::Highest;
    gb.graphics.hudAspect = fsw::game::HudAspect::Ratio16x10;
    gb.graphics.bloom = false;
    gb.graphics.originalMenuArt = true;
    gb.graphics.fieldOfView = 93;
    gb.graphics.stressedVoices = false;
    gb.graphics.lastingBulletHoles = false;
    gb.graphics.visibleFlies = false;
    gb.graphics.burningBuildings = false;
    gb.graphics.fasterAiAwareness = true;
    gb.graphics.bodyLimit = true;
    gb.graphics.pcArt = game::PcArt::Off;
    gb.graphics.startFilm = fsw::StartFilm::Off;
    CHECK(saveGameSettings(gb, gi));
    CHECK(loadGameSettings(gi).graphics == gb.graphics);
    CHECK(readFile(gi).find("draw_distance = pc") != std::string::npos);
    // [warriorspy]: UPnP on by default; the server is compiled in, so an old host / key entry is dropped on save
    CHECK(gb.upnp);
    writeFile(gi, readFile(gi) + "[warriorspy]\nhost = 192.168.1.20\nkey = " + std::string(64, 'a') + "\n");
    gb = loadGameSettings(gi);
    gb.upnp = false;
    CHECK(saveGameSettings(gb, gi));
    CHECK(!loadGameSettings(gi).upnp);
    CHECK(readFile(gi).find("192.168.1.20") == std::string::npos && readFile(gi).find(std::string(64, 'a')) == std::string::npos);
    CHECK(readFile(gi).find("upnp = 0") != std::string::npos);
    writeFile(gi, "[game]\nlanguage = FAO\n");  // a mod's language package (any letters-and-digits code)
    CHECK(loadGameSettings(gi).language == "FAO" && loadGameSettings(gi).effectiveLanguage() == "FAO");
    writeFile(gi, "[game]\nlanguage = kl-ngon\n[display]\nwidth = -5\nheight = abc\nwindow_mode = huge\nvsync = maybe\n");
    gb = loadGameSettings(gi);  // bad values fall back
    CHECK(gb.language == "system" && gb.width == 0 && gb.height == 0 && gb.windowMode == WindowMode::Borderless && gb.vsync);
    CHECK(gb.colours == 2);  // PC colours by default
    writeFile(gi, "[display]\nps2_colours = 1\n");  // the older key
    CHECK(loadGameSettings(gi).colours == 1);
    gb.colours = 0;
    CHECK(saveGameSettings(gb, gi) && loadGameSettings(gi).colours == 0);
#ifndef _WIN32
    testUnreadSettings(work, fsw::tests::Unread::LOOK);
    testUnreadSettings(work, fsw::tests::Unread::READ);
#endif
    writeFile(li, "[launcher]\nlanguage = rus\n");
    CHECK(launcherLanguage(loadLauncherSettings(li)) == "RUS");
    // Japanese and Korean: launcher languages (the bundled CJK fonts), every row translated
    writeFile(li, "[launcher]\nlanguage = jpn\n");
    CHECK(launcherLanguage(loadLauncherSettings(li)) == "JPN");
    writeFile(li, "[launcher]\nlanguage = KOR\n");
    CHECK(launcherLanguage(loadLauncherSettings(li)) == "KOR");
    CHECK(l10n::missingRows("JPN") == 0 && l10n::missingRows("KOR") == 0);
    l10n::setLanguage("JPN");
    CHECK(l10n::language() == "JPN" && std::string(l10n::tr("PLAY")) == "プレイ" && std::string(l10n::tr("Back##x")) == "戻る##x");
    l10n::setLanguage("KOR");
    CHECK(std::string(l10n::tr("PLAY")) == "플레이" && std::string(l10n::tr("not a row")) == "not a row");
    CHECK(l10n::cjkText("KOR").find("플레이") != std::string::npos && l10n::cjkText("GER").empty());
    l10n::setLanguage("ENG");
    const std::string sys = gb.effectiveLanguage();
    CHECK(sys == "ENG" || sys == "FRE" || sys == "GER" || sys == "ITA" || sys == "SPA" || sys == "RUS");
}

// ---------------------------------------------------------------- the real disc (FSW_TEST_ISO / FSW_TEST_INSTALL)
int discTests() {
    const char* isoEnv = std::getenv("FSW_TEST_ISO");
    const char* installEnv = std::getenv("FSW_TEST_INSTALL");
    const char* usa = std::getenv("FSW_TEST_PS2_USA_INSTALL");
    if (usa && *usa) {
        CHECK(&install::installedManifest(usa) == &install::ps2UsaManifest());
        CHECK(install::verify(usa, {}, install::ps2UsaManifest()).kind == install::VerifyReport::Kind::Ok);
    }
    if ((!isoEnv || !*isoEnv) && (!installEnv || !*installEnv) && (!usa || !*usa)) {
        std::puts("launcher_disc_tests: FSW_TEST_ISO / FSW_TEST_INSTALL not set, skipped");
        return 77;
    }
    const install::Manifest& m = install::defaultManifest();
    if (isoEnv && *isoEnv) {
        CHECK(install::checkDisc(isoEnv).kind == install::DiscCheck::Kind::Supported);
        iso::ImageFile image;
        iso::Volume volume;
        CHECK(image.open(isoEnv) && volume.load(image.reader()));
        CHECK(volume.systemId() == "PLAYSTATION" && volume.blocks() == m.disc.volumeBlocks);
        size_t selected = 0;
        for (const iso::Entry& e : volume.entries())
            if (!e.directory && install::portUsesDiscPath(e.path, m.disc.bootFile)) ++selected;
        CHECK(selected == m.files.size());
        for (const install::ManifestFile& f : m.files) {
            const iso::Entry* e = volume.find(f.path);
            CHECK(e && e->size == f.size);
        }
        // the files cut from the port are on the disc, and not in the manifest
        for (const char* cut : { "DNAS300.IMG", "NETGUI.ELF", "MODULES/SNDRV100.IRX", "CNF/ICON_EN.SYS" }) CHECK(volume.find(cut));
    }
    if (installEnv && *installEnv) {
        CHECK(install::verify(installEnv).kind == install::VerifyReport::Kind::Ok);
        auto dest = fs::temp_directory_path() / ("vita-" + std::to_string(std::random_device{}()));
        if (!fs::create_directory(dest)) return 1;
        CHECK(vita::prepare(installEnv, dest, [](const auto&) { return false; }).status == install::Status::Cancelled);
        CHECK(fs::is_empty(dest / "data"));
        fs::create_directory(dest / "data/FSW");
        CHECK(vita::prepare(installEnv, dest).status == install::Status::Busy);
        const auto folder = dest / "data/FSW";
        const auto index = folder / vita::inventory;
        auto old = vita::manifest(std::string(64, '0') + " fsw_install.ini\n");
        std::ofstream(index) << old;
        CHECK(vita::prepare(installEnv, dest).status == install::Status::Busy);
        // A single-digit predecessor, a future version and malformed numbers.
        for (auto revision : {"0", "08", "x", "9x", "99", "100", ""}) {
            auto bad = old;
            bad.replace(9, bad.find('-', 9) - 9, revision);
            std::ofstream(index) << bad;
            CHECK(vita::prepare(installEnv, dest).status == install::Status::Busy);
        }
        auto previous = old;
        previous.replace(0, sizeof(vita::version) - 1, vita::textureVersion);
        std::ofstream(index) << previous;
        CHECK(vita::prepare(installEnv, dest, [](const auto&) { return false; }).status == install::Status::Cancelled);
        previous = old;
        previous.replace(0, sizeof(vita::version) - 1, vita::coordinateVersion);
        std::ofstream(index) << previous;
        CHECK(vita::prepare(installEnv, dest, [](const auto&) { return false; }).status == install::Status::Cancelled);
        old.replace(0, sizeof(vita::version) - 1, vita::discVersion);
        auto malformed = old;
        malformed[11] = '?';
        std::ofstream(index) << malformed;
        CHECK(vita::prepare(installEnv, dest).status == install::Status::Busy);
        std::ofstream(index) << old;
        CHECK(vita::prepare(installEnv, dest, [](const auto&) { return false; }).status == install::Status::Cancelled);
        CHECK(fs::is_regular_file(index) && !fs::exists(dest / "data/FSW.partial"));
        fs::create_directory(dest / "data/FSW.previous");
        CHECK(vita::prepare(installEnv, dest).status == install::Status::Busy);
        fs::remove_all(dest);
    }
    std::printf("launcher_disc_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
}  // namespace

// writeRawBolt's member filter (the Epilogue 3 import's reduced FSW.BLT, epilogue3.h): dropped members are empty,
// kept ones raw with their bytes; the directory, member numbers and name list stay.
void testRawBoltKeep(const fs::path& work) {
    using namespace bolttest;
    std::vector<std::vector<Member>> groups(1);
    std::vector<uint8_t> vs(4 + 4 * 3, 0);
    bolttest::put32(vs, 0, 3);
    for (const char* n : {"Speech.mma", "Chap1_1.pak", "DL3.pak"}) vs.insert(vs.end(), n, n + std::strlen(n) + 1);
    groups[0].push_back({0x00, MMI::BOLT_VarStrings, vs, 0});
    groups[0].push_back({0x40, MMI::BOLT_StreamFile, sampleData(70000, 1), 0x8000});
    groups[0].push_back({0x40, MMI::BOLT_StreamFile, sampleData(50000, 2), 0x8000});
    groups[0].push_back({0x00, MMI::BOLT_LoadFile, sampleData(3000, 3), 0});
    CHECK(bolttest::writeFile(work / "IN.BLT", buildArchive(groups)));
    std::vector<uint64_t> offsets;
    std::vector<std::string> names;
    std::string error;
    auto keep = [](std::string_view n) { return n != "Chap1_1.pak"; };
    CHECK(fsw::install::writeRawBolt(work / "IN.BLT", work / "OUT.BLT", &offsets, &names, &error, keep));
    CHECK(names.size() == 4 && names[2] == "Chap1_1.pak" && offsets.size() == 4);
    MMI::BOLTLib* lib = nullptr;
    CHECK(MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), (work / "OUT.BLT").string()));
    if (!lib) return;
    CHECK(MMI::GetGroupIndex(lib, MMI::BOLTId(0, 0)) == 4);
    CHECK(MMI::MemberSize(lib, MMI::BOLTId(0, 2)) == 0);
    CHECK(MMI::MemberSize(lib, MMI::BOLTId(0, 1)) == 70000 && MMI::MemberSize(lib, MMI::BOLTId(0, 3)) == 3000);
    const auto* kept = MMI::SetupMemberInfo(lib, MMI::BOLTId(0, 3));
    CHECK(kept && (kept->entry.flags & MMI::BOLT_MEMBER_RAW));
    const auto* data = static_cast<const uint8_t*>(MMI::GetBOLTMember(lib, MMI::BOLTId(0, 3)));
    CHECK(data && std::equal(groups[0][3].data.begin(), groups[0][3].data.end(), data));
    const auto* list = static_cast<const MMI::BOLTVarStrings*>(MMI::GetBOLTMember(lib, MMI::BOLTId(0, 0)));
    CHECK(list && list->count == 3 && std::string(list->str[2]) == "DL3.pak");
    lib->refCount = 0;
    MMI::CloseBOLTLib(&lib);
    // The upgraded archive still names the removed chapter. Only
    // the kept chapter and the PC shell should count towards progress.
    const auto root = work / "mixed-prepare";
    fs::create_directories(root / "Chapters");
    fs::create_directory(root / "PS2");
    std::ofstream(root / install::kMarkerName) << "mixed";
    std::ofstream(root / "Chapters/Shell.pak") << "synthetic";
    const auto archive = root / "PS2/FSW.BLT";
    fs::copy_file(work / "OUT.BLT", archive);
    install::Progress first;
    auto stop = [&](const install::Progress& progress) { first = progress; return false; };
    CHECK(install::prepare(root, stop).status == install::Status::Cancelled);
    CHECK(first.file == "DL3.pak" && first.fileCount == 2);
    // A name without a directory entry is damage, even in a reduced archive.
    groups[0].pop_back();
    CHECK(bolttest::writeFile(archive, buildArchive(groups)));
    CHECK(install::prepare(root, stop).status == install::Status::BadData);
    std::ofstream(archive) << "broken";
    CHECK(install::prepare(root, stop).status == install::Status::BadData);
    fs::remove(archive);
    std::ofstream(root / install::kPs2ImportDir / install::kPs2ImportMarker) << "import";
    CHECK(install::prepare(root, stop).status == install::Status::BadData);
    CHECK(!fs::exists(root / "prepared/levels.txt"));

    // the import refuses what is not a verified PS2 install / a PC or Xbox install
    CHECK(fsw::install::importEpilogue3(work / "none", work / "none2").status == fsw::install::Status::DiscRejected);
    CHECK(!fsw::install::hasEpilogue3(work));
    CHECK(fsw::install::checkEpilogue3(work, false).kind == fsw::install::VerifyReport::Kind::NotInstalled);
}

// The Epilogue 3 import in a packed install (epilogue3.h): its files as logical files of the packages, the marker
// loose. The check reads them through the packages; unpackEpilogue3 (a repair) writes them back as loose files.
void testEpilogue3Packed(const fs::path& work) {
    namespace in = fsw::install;
    const fs::path dest = work / "e3packed";
    fs::create_directories(dest / "PS2");
    const std::string blt(70000, 'b'), cin = "cinematics";
    auto hexOf = [](const std::string& data) {
        Sha256 h;
        h.update(data.data(), data.size());
        return h.hex();
    };
    std::vector<fsw::assets::Source> sources;
    sources.push_back(fsw::assets::BytesSource({blt.begin(), blt.end()}, "PS2/FSW.BLT", "level-dl3"));
    sources.push_back(fsw::assets::BytesSource({cin.begin(), cin.end()}, "PS2/CINEMATI/DL3.CIN", "level-dl3"));
    std::string error;
    CHECK(fsw::assets::Write(dest / fsw::assets::kFolder, fsw::assets::kIndexName, "", sources, {}, nullptr, &error));
    const std::string marker = "[import]\nlevel = Epilogue3\nsource = test\nserial = SLES-53114\n[files]\nFSW.BLT = " + std::to_string(blt.size()) +
                               " " + hexOf(blt) + "\nCINEMATI/DL3.CIN = " + std::to_string(cin.size()) + " " + hexOf(cin) + "\n";
    writeFile(dest / "PS2" / in::kPs2ImportMarker, marker);
    CHECK(in::packed(dest) && in::hasEpilogue3(dest) && !in::epilogue3Loose(dest));
    const auto files = in::epilogue3Files(dest);
    CHECK(files.size() == 2 && files[0].path == "PS2/FSW.BLT" && files[0].size == blt.size());
    auto report = in::checkEpilogue3(dest, true);
    CHECK(report.kind == in::VerifyReport::Kind::Ok && report.checked == 2 && report.markerManifest == "test");
    // Cancelling the PS2 verification stops a mixed install's repair before it asks for a disc.
    writeFile(dest / in::kMarkerName, "[install]\ngame = fsw\nmanifest = " + in::manifestId(in::pcManifest()) + "\n");
    writeFile(dest / in::kUpgradeRecord, "[levels]\nEpilogue3 = ps2-eu\n");
    // An intact archive alone does not establish which levels the player installed.
    CHECK(in::checkImportedLevels(dest, false).kind == in::VerifyReport::Kind::Ok);
    writeFile(dest / in::kUpgradeRecord, "[levels]\nEpilogue1 = ps2-eu\nEpilogue3 = ps2-eu\n");
    CHECK(in::checkImportedLevels(dest, false).kind == in::VerifyReport::Kind::Damaged);
    writeFile(dest / in::kUpgradeRecord, "[levels]\nEpilogue3 = ps2-usa\n");
    CHECK(in::checkImportedLevels(dest, true).kind == in::VerifyReport::Kind::Damaged);
    writeFile(dest / in::kUpgradeRecord, "[levels]\nEpilogue3 = ps2-eu\n");
    fs::remove(dest / "PS2" / in::kPs2ImportMarker);
    CHECK(in::checkImportedLevels(dest, false).kind == in::VerifyReport::Kind::Damaged);
    writeFile(dest / "PS2" / in::kPs2ImportMarker, marker);
    int callbacks = 0;
    const auto cancelled = in::repair(dest, {}, {}, [&](const in::Progress& progress) {
        ++callbacks;
        CHECK(progress.phase == in::Progress::Phase::Verifying && progress.file == "FSW.BLT");
        return false;
    });
    CHECK(callbacks == 1 && cancelled.status == in::Status::Cancelled);
    CHECK(readFile(dest / "PS2" / in::kPs2ImportMarker) == marker);
    // a marker hash the packages do not match
    writeFile(dest / "PS2" / in::kPs2ImportMarker, marker.substr(0, marker.find(hexOf(cin))) + std::string(64, '0') + "\n");
    report = in::checkEpilogue3(dest, true);
    CHECK(report.kind == in::VerifyReport::Kind::Damaged && report.bad.size() == 1 && report.bad[0].path == "CINEMATI/DL3.CIN");
    CHECK(in::checkEpilogue3(dest, false).kind == in::VerifyReport::Kind::Ok);  // (sizes only)
    CHECK(!in::unpackEpilogue3(dest, &error) && !fs::exists(dest / "PS2/CINEMATI/DL3.CIN"));
    // the repair's unpack: loose files, checked as before
    writeFile(dest / "PS2" / in::kPs2ImportMarker, marker);
    CHECK(in::unpackEpilogue3(dest, &error));
    CHECK(readFile(dest / "PS2/FSW.BLT") == blt && readFile(dest / "PS2/CINEMATI/DL3.CIN") == cin);
    CHECK(in::epilogue3Loose(dest) && in::checkEpilogue3(dest, true).kind == in::VerifyReport::Kind::Ok);
    CHECK(!anyPartFiles(dest));
    // a missing file in neither place
    fs::remove(dest / "PS2/FSW.BLT");
    fs::remove_all(dest / fsw::assets::kFolder);
    report = in::checkEpilogue3(dest, false);
    CHECK(report.kind == in::VerifyReport::Kind::Damaged && report.bad[0].kind == in::FileState::Kind::Missing);
    CHECK(in::removeEpilogue3(dest) && !in::hasEpilogue3(dest));
    fs::remove_all(dest);
}

// Ten Hammers' upgrades: which release gives the levels, what stays or comes in beside it, and the lines the page shows.
void testUpgradeTh() {
    namespace in = fsw::install;
    const auto release = [](const char* id) {
        const in::Release* r = in::releaseById(id);
        CHECK(r && r->th());
        return r;
    };
    const in::Release *xbox = release("fswth"), *steam = release("th-pc-steam"), *gog = release("th-pc-gog"),
                      *usa = release("th-ps2-usa"), *europe = release("th-ps2-europe");
    if (!xbox || !steam || !gog || !usa || !europe) return;
    const auto state = [](const in::Release* primary, std::vector<in::ExtraFile> extras = {}) {
        in::InstallState s;
        s.primary = s.base = primary;
        s.extras = std::move(extras);
        return s;
    };
    const auto lines = [](const in::UpgradePlan& p) { return in::describeGains(p, "ENG"); };
    using Lines = std::vector<std::string>;
    // the PC's pictures and films; the Xbox's attract films stay
    auto p = in::planUpgrade(state(xbox), *steam);
    CHECK(p.switchPrimary && p.extras.size() == 2 && p.extras[0].from == xbox && p.extras[0].path == "video/attract1.bik");
    CHECK(lines(p) == Lines({"Higher-resolution textures (2800)", "Movies from PC (29)", "Keeps movies from Xbox (2)"}));
    // GOG's damaged wave bank: the Xbox's stays in its place, or comes from Steam's
    p = in::planUpgrade(state(xbox), *gog);
    CHECK(p.switchPrimary && p.extras.size() == 3 && p.extras[2].path == "audio/speechCommon-hd.xwb" && p.extras[2].from == xbox);
    CHECK(lines(p).size() == 3);
    p = in::planUpgrade(state(gog), *steam);
    CHECK(!p.switchPrimary && p.extras.size() == 1 && lines(p) == Lines({"Undamaged recordings of the soldiers' calls (54)"}));
    CHECK(!in::planUpgrade(state(gog, p.extras), *steam).worthwhile() && in::planUpgrade(state(gog, p.extras), *steam).extras.size() == 1);
    p = in::planUpgrade(state(gog, p.extras), *xbox);  // the calls are there already
    CHECK(!p.switchPrimary && p.extras.size() == 3 && lines(p) == Lines({"Movies from Xbox (2)"}));
    // the PS2's own attract film
    p = in::planUpgrade(state(steam), *usa);
    CHECK(!p.switchPrimary && p.extras.size() == 1 && lines(p) == Lines({"Movies from PS2 (1)"}));
    CHECK(!in::planUpgrade(state(steam, p.extras), *europe).worthwhile());
    p = in::planUpgrade(state(usa), *xbox);
    CHECK(p.switchPrimary && p.extras.size() == 1 && p.extras[0].from == usa);
    CHECK(lines(p) == Lines({"Higher-resolution textures (5433)", "Better models (20 levels, 38% more triangles)",
                             "Higher-quality audio (22.05 kHz instead of 12 kHz)", "Languages: French, German, Italian",
                             "Movies from Xbox (31)", "Keeps movies from PS2 (1)"}));
    p = in::planUpgrade(state(xbox, p.extras), *steam);  // and then the PC
    CHECK(p.switchPrimary && p.extras.size() == 3 && lines(p).back() == "Keeps movies from PS2 (1)");
    // between PS2 releases the one with more languages
    p = in::planUpgrade(state(usa), *europe);
    CHECK(p.switchPrimary && p.extras.empty() && lines(p) == Lines({"Languages: French, German, Italian"}));
    for (auto [from, to] : {std::pair{xbox, release("th-xbox-europe")}, {steam, gog}, {steam, steam}, {europe, usa}}) {
        p = in::planUpgrade(state(from), *to);
        CHECK(!p.worthwhile() && !p.switchPrimary && p.extras.empty() && !p.blocked.empty());
    }
    // not across the games
    CHECK(!in::planUpgrade(state(xbox), *in::releaseById("pc")).worthwhile() && !in::planUpgrade(state(in::releaseById("pc")), *xbox).worthwhile());
}

// One install upgraded with other releases (upgrade.h): the releases' levels and languages, the merge rule's plans
// for every pair the owner named, the gains in two languages, trimming a PS2 import, the old per-release folders.
void testUpgrade(const fs::path& work) {
    namespace in = fsw::install;
    const in::Release* ps2 = in::releaseById("ps2-eu");
    const in::Release* usa = in::releaseById("ps2-usa");
    const in::Release* pc = in::releaseById("pc");
    const in::Release* xbox = in::releaseById("xbox-eu11");
    const in::Release* xboxUsa = in::releaseById("xbox-usa");
    const in::Release* pal = in::releaseById("ps2-eu-retail");
    CHECK(ps2 && usa && pc && xbox && xboxUsa && pal && std::ranges::count_if(in::releases(), [](const auto& r) { return !r.th(); }) == 10);
    if (!ps2 || !usa || !pc || !xbox || !xboxUsa || !pal) return;
    CHECK(in::releaseOf(in::ps2PalManifest()) == pal && in::levelsOf(*pal) == in::levelsOf(*ps2));
    CHECK(in::languagesOf(*pal) == in::languagesOf(*ps2));
    CHECK(in::releaseOf(in::pcManifest()) == pc && in::releaseOf(in::kXboxReleases[1].manifest) == xbox);
    const in::LevelSet all = (1u << in::kLevelCount) - 1, e1 = 1u << 12, e2 = 1u << 13, e3 = 1u << 14;
    CHECK(in::levelsOf(*ps2) == all && in::levelsOf(*usa) == all);
    CHECK(in::levelsOf(*pc) == (all & ~e3));                      // the PC release has no Epilogue 3
    CHECK(in::levelsOf(*xbox) == (all & ~(e1 | e2 | e3)));         // the Xbox release has no epilogues
    for (const auto& r : in::kXboxReleases) CHECK(in::levelsOf(*in::releaseOf(r.manifest)) == in::levelsOf(*xbox));
    CHECK(in::languagesOf(*ps2).size() == 5 && in::languagesOf(*usa) == std::vector<std::string>{"English"});
    CHECK(in::languagesOf(*pc).size() == 7);  // (no Chinese / Portuguese: placeholders)
    CHECK(in::languagesOf(*xbox).size() == 5 && in::languagesOf(*xboxUsa) == std::vector<std::string>{"English"});
    CHECK(in::moviesOf(*pc) == 12 && in::moviesOf(*xbox) == 13);
    // the Asian releases: one language each on the PS2, three on the Xbox, every level of their family
    const in::Release* japan = in::releaseById("ps2-japan");
    const in::Release* korea = in::releaseById("ps2-korea");
    const in::Release* asia = in::releaseById("xbox-asia");
    CHECK(japan && korea && asia);
    if (!japan || !korea || !asia) return;
    CHECK(in::levelsOf(*japan) == all && in::levelsOf(*korea) == all && in::levelsOf(*asia) == in::levelsOf(*xbox));
    CHECK(in::languagesOf(*japan) == std::vector<std::string>{"Japanese"});
    CHECK(in::languagesOf(*korea) == std::vector<std::string>{"Korean"});
    CHECK(in::languagesOf(*asia) == std::vector<std::string>({"English", "Japanese", "Korean"}));
    for (const auto* r : {japan, korea, asia})
        for (const auto& l : in::releaseLanguages(r->manifest())) CHECK(l.font.empty() == (l.folder == "English"));

    auto state = [&](const in::Release* primary, const in::Release* imported = nullptr, in::LevelSet importedLevels = 0) {
        in::InstallState s;
        s.primary = s.base = primary;
        s.imported = imported;
        s.importedLevels = importedLevels;
        for (int i = 0; i < in::kLevelCount; ++i)
            s.levelSource[size_t(i)] = in::levelsOf(*primary) & (1u << i) ? primary : importedLevels & (1u << i) ? imported : nullptr;
        return s;
    };
    auto has = [](const in::UpgradePlan& p, in::Gain::Kind kind) -> const in::Gain* {
        for (const auto& g : p.gains)
            if (g.kind == kind) return &g;
        return nullptr;
    };
    // PS2 base + PC: the PC copy of every level it has, Epilogue 3 stays (from the old PS2 files)
    auto p = in::planUpgrade(state(ps2), *pc);
    CHECK(p.worthwhile() && p.switchPrimary && p.keepImported == e3 && p.keepFromPrimary && p.keepFrom == ps2);
    CHECK(p.levelSource[0] == pc && p.levelSource[13] == pc && p.levelSource[14] == ps2);
    CHECK(!has(p, in::Gain::Kind::Levels) && has(p, in::Gain::Kind::Textures) && has(p, in::Gain::Kind::Textures)->count == 797);
    CHECK(has(p, in::Gain::Kind::Audio) && has(p, in::Gain::Kind::Audio)->from == 12000 && has(p, in::Gain::Kind::Audio)->to == 44100);
    CHECK(has(p, in::Gain::Kind::Languages) && has(p, in::Gain::Kind::Languages)->names == std::vector<std::string>({"Japanese", "Korean"}));
    CHECK(has(p, in::Gain::Kind::Models) && has(p, in::Gain::Kind::Models)->count == 14);
    // PC base + PS2: Epilogue 3, and the PS2 Europe disc's attract loop in its five languages (language packages)
    p = in::planUpgrade(state(pc), *ps2);
    CHECK(p.worthwhile() && !p.switchPrimary && p.importFromSource == e3 && p.gains.size() == 2);
    CHECK(has(p, in::Gain::Kind::LanguageMovies) && has(p, in::Gain::Kind::LanguageMovies)->count == 5);
    CHECK(p.addLanguages.size() == 5 && !p.addLanguages[1].text && p.addLanguages[1].movies == std::vector<std::string>{"ATTRACT1.PSS"});
    // PC base + PS2 USA: Epilogue 3 only (one attract loop: no per-language movies)
    p = in::planUpgrade(state(pc), *usa);
    CHECK(p.worthwhile() && p.gains.size() == 1 && p.addLanguages.empty());
    CHECK(has(p, in::Gain::Kind::Levels) && has(p, in::Gain::Kind::Levels)->names == std::vector<std::string>{"Epilogue 3"});
    // Xbox base + PS2: the three epilogues
    p = in::planUpgrade(state(xbox), *usa);
    CHECK(p.worthwhile() && !p.switchPrimary && p.importFromSource == (e1 | e2 | e3) && has(p, in::Gain::Kind::Levels)->count == 3);
    // Xbox + PS2 epilogues, then PC: the PC's Epilogue 1 and 2 (better), Epilogue 3 stays from the import
    p = in::planUpgrade(state(xbox, ps2, e1 | e2 | e3), *pc);
    CHECK(p.worthwhile() && p.switchPrimary && p.keepImported == e3 && !p.keepFromPrimary && p.keepFrom == ps2);
    CHECK(p.levelSource[12] == pc && p.levelSource[14] == ps2 && !has(p, in::Gain::Kind::Levels));
    CHECK(has(p, in::Gain::Kind::Textures)->count == 144 + 52 + 56);
    // Xbox + PC: the epilogues 1 and 2, uncompressed sound
    p = in::planUpgrade(state(xbox), *pc);
    CHECK(p.switchPrimary && has(p, in::Gain::Kind::Levels)->count == 2 && has(p, in::Gain::Kind::Audio)->count == 3795 - 89);
    // nothing to gain: the same family or a worse release, or a release that would lose languages
    for (auto [from, to] : {std::pair{pc, xbox}, {pc, pc}, {ps2, usa}, {xbox, in::releaseById("xbox-eu10")}, {xbox, xboxUsa}}) {
        p = in::planUpgrade(state(from), *to);
        CHECK(!p.worthwhile() && !p.switchPrimary && !p.importFromSource && !p.blocked.empty());
        CHECK(p.levelSource == state(from).levelSource);
    }
    // better levels from an English-only release: every language stays (owner 2026-12-15), French / German / Italian /
    // Spanish text and all five attract loops as language packages
    p = in::planUpgrade(state(ps2), *xboxUsa);
    CHECK(p.worthwhile() && p.switchPrimary && p.keepLanguages.size() == 5);
    CHECK(has(p, in::Gain::Kind::KeptText) && has(p, in::Gain::Kind::KeptText)->count == 4 &&
          has(p, in::Gain::Kind::KeptText)->source == ps2);
    CHECK(has(p, in::Gain::Kind::KeptMovies) && has(p, in::Gain::Kind::KeptMovies)->count == 5);
    CHECK(has(p, in::Gain::Kind::Speech) && has(p, in::Gain::Kind::Speech)->names == std::vector<std::string>{"English"});
    CHECK(!p.keepLanguages[0].text && p.keepLanguages[1].text && p.keepLanguages[1].textSource == "ps2-eu");
    // Xbox USA base + PS2 Europe: the epilogues, four languages' text and five attract loops from the PS2 disc
    p = in::planUpgrade(state(xboxUsa), *ps2);
    CHECK(p.worthwhile() && !p.switchPrimary && has(p, in::Gain::Kind::Languages)->count == 4 &&
          has(p, in::Gain::Kind::LanguageMovies)->count == 5);
    p = in::planUpgrade(state(usa), *ps2);  // the same levels, four more languages
    CHECK(p.worthwhile() && p.switchPrimary && !p.keepImported && has(p, in::Gain::Kind::Languages)->count == 4);
    // the Asian releases as base and as source: languages in both directions, the epilogues for the Xbox
    p = in::planUpgrade(state(ps2), *japan);
    CHECK(has(p, in::Gain::Kind::Languages) && has(p, in::Gain::Kind::Languages)->names == std::vector<std::string>{"Japanese"});
    CHECK(p.worthwhile() && !p.switchPrimary && p.addLanguages.size() == 1 && !has(p, in::Gain::Kind::Levels));
    p = in::planUpgrade(state(japan), *korea);
    CHECK(p.worthwhile() && !p.switchPrimary && has(p, in::Gain::Kind::Languages)->names == std::vector<std::string>{"Korean"});
    p = in::planUpgrade(state(japan), *usa);
    CHECK(p.worthwhile() && p.switchPrimary && has(p, in::Gain::Kind::KeptText)->names == std::vector<std::string>{"Japanese"});
    p = in::planUpgrade(state(japan), *ps2);
    CHECK(p.worthwhile() && p.switchPrimary && has(p, in::Gain::Kind::Languages)->count == 5);
    p = in::planUpgrade(state(asia), *korea);
    CHECK(p.worthwhile() && !p.switchPrimary && p.importFromSource == (e1 | e2 | e3) && !has(p, in::Gain::Kind::Languages));
    p = in::planUpgrade(state(korea), *asia);
    CHECK(p.worthwhile() && p.switchPrimary && p.keepImported == (e1 | e2 | e3) && has(p, in::Gain::Kind::Languages)->count == 2);
    p = in::planUpgrade(state(japan), *pc);
    CHECK(p.worthwhile() && p.switchPrimary && p.keepImported == e3);
    CHECK(!in::planUpgrade(in::InstallState{}, *pc).worthwhile());
    // the gains as the launcher shows them
    const auto en = in::describeGains(in::planUpgrade(state(pc), *ps2), "ENG");
    const auto fr = in::describeGains(in::planUpgrade(state(pc), *ps2), "FRE");
    CHECK(en.size() == 2 && en[0] == "New levels: Epilogue 3" &&
          en[1] == "Attract movie in English, French, German, Italian, Spanish");
    CHECK(fr.size() == 2 && fr[0] == "Nouveaux niveaux : \xC3\x89pilogue 3");
    const auto de = in::describeGains(in::planUpgrade(state(ps2), *pc), "GER");
    CHECK(de.size() == 7 && std::find(de.begin(), de.end(), "Bessere Tonqualit\xC3\xA4t (44,1 kHz statt 12 kHz)") != de.end());
    CHECK(std::find(de.begin(), de.end(), "Bessere Sprachausgabe auf Englisch (44,1 kHz statt 12 kHz)") != de.end());
    const auto keep = in::describeGains(in::planUpgrade(state(ps2), *xboxUsa), "ENG");
    CHECK(std::find(keep.begin(), keep.end(), "Keeps text in French, German, Italian, Spanish (from PS2 Europe (review build)); its subtitles are not kept") != keep.end());
    CHECK(std::find(keep.begin(), keep.end(), "Higher-quality English speech (44.1 kHz instead of 12 kHz)") != keep.end());
    CHECK(in::nothingToGainText("SPA").find("Nada que ganar") == 0 && in::nothingToGainText("xx").find("Nothing") == 0);

    // trimming an import: the other levels' members and cinematics go, the marker lists what stays
    {
        using namespace bolttest;
        const fs::path into = work / "trim";
        fs::create_directories(into / "PS2/CINEMATI");
        std::vector<std::vector<Member>> groups(1);
        std::vector<uint8_t> vs(4 + 4 * 4, 0);
        bolttest::put32(vs, 0, 4);
        for (const char* n : {"Speech.mma", "DL1.pak", "DL3.pak", "music.mma"}) vs.insert(vs.end(), n, n + std::strlen(n) + 1);
        groups[0].push_back({0x00, MMI::BOLT_VarStrings, vs, 0});
        groups[0].push_back({0x00, MMI::BOLT_LoadFile, {'M', 'M', 'A', '1', 0, 0, 0, 0, 12, 0, 0, 0}, 0});  // no cues
        groups[0].push_back({0x00, MMI::BOLT_LoadFile, sampleData(5000, 2), 0});
        groups[0].push_back({0x00, MMI::BOLT_LoadFile, sampleData(4000, 3), 0});
        // a Music bank (engine/import/ps2/mma.h): Epilogue 1's world music plays FSWAUDIO members 2:0 and 2:1, Epilogue 3's
        // 2:1 and 2:2, a stinger 2:3 (sorted by CRC: 0x2d73be4a, 0xd612b379, 0xfaa1efba)
        {
            const std::pair<uint32_t, std::vector<uint32_t>> cues[] = {
                {0x2d73be4au, {0x20003}}, {0xd612b379u, {0x20001, 0x20002}}, {0xfaa1efbau, {0x20000, 0x20001}}};
            std::vector<uint32_t> w = {0x31414d4du, 3, 0};
            const uint32_t dataOffset = 12 + 3 * 8;
            w[2] = dataOffset;
            std::vector<uint32_t> records;
            for (const auto& [crc, members] : cues) {
                w.push_back(crc);
                w.push_back(uint32_t(records.size() * 4));
                records.insert(records.end(), {crc, 1, 0, 0, 0, 0, 0, 0x12, uint32_t(members.size())});
                records.insert(records.end(), members.begin(), members.end());
                for (size_t k = 0; k < members.size(); ++k) records.push_back(uint32_t(k) << 8);
                for (size_t k = 0; k < members.size(); ++k) records.push_back(0x15);
            }
            w.insert(w.end(), records.begin(), records.end());
            std::vector<uint8_t> bank(w.size() * 4);
            std::memcpy(bank.data(), w.data(), bank.size());
            groups[0].push_back({0x00, MMI::BOLT_LoadFile, bank, 0});
        }
        CHECK(bolttest::writeFile(into / "PS2/FSW.BLT", buildArchive(groups)));
        // FSWAUDIO.BLT: groups 0 and 1 hold other banks' samples, group 2 the music streams (aligned as on the disc)
        {
            std::vector<std::vector<Member>> audio(3);
            audio[0].push_back({0x00, MMI::BOLT_LoadFile, sampleData(900, 7), 0});
            audio[1].push_back({0x00, MMI::BOLT_LoadFile, sampleData(1100, 8), 0});
            for (int m = 0; m < 4; ++m) audio[2].push_back({0x40, MMI::BOLT_StreamFile, sampleData(6000 + 1000 * size_t(m), uint8_t(10 + m)), 0x8000});
            fs::create_directories(into / "PS2/BOLT");
            CHECK(bolttest::writeFile(into / "PS2/BOLT/FSWAUDIO.BLT", buildArchive(audio)));
        }
        writeFile(into / "PS2/CINEMATI/DL1.CIN", "one");
        writeFile(into / "PS2/CINEMATI/DL3.CIN", "three");
        writeFile(into / "PS2/CINEMATI/COMMON.CIN", "common");
        auto line = [&](const char* path) {
            return std::string(path) + " = " + std::to_string(fs::file_size(into / "PS2" / path)) + " " + in::hashFile(into / "PS2" / path) + "\n";
        };
        writeFile(into / "PS2" / in::kPs2ImportMarker, "[import]\ngame = fsw\nlevels = Epilogue1,Epilogue3\nsource = x\nserial = SLES-53114\n[files]\n" +
                                                         line("BOLT/FSWAUDIO.BLT") + line("CINEMATI/COMMON.CIN") + line("CINEMATI/DL1.CIN") + line("CINEMATI/DL3.CIN") + line("FSW.BLT"));
        std::string error;
        const fs::path staged = work / "staged";
        fs::create_directories(staged);
        // Fail while staging a retained cinematic, after rewriting the archives.
        fs::rename(into / "PS2/CINEMATI/DL3.CIN", into / "saved");
        CHECK(!in::trimPs2Import(into, staged, {"Epilogue3"}, &error));
        CHECK(!fs::exists(staged / "PS2" / in::kPs2ImportMarker));
        fs::rename(into / "saved", into / "PS2/CINEMATI/DL3.CIN");
        CHECK(in::checkEpilogue3(into, true).kind == in::VerifyReport::Kind::Ok);
        fs::remove_all(staged / "PS2");
        CHECK(in::trimPs2Import(into, staged, {"Epilogue3"}, &error));
        CHECK(!fs::exists(staged / "PS2/CINEMATI/DL1.CIN") && fs::exists(staged / "PS2/CINEMATI/DL3.CIN"));
        std::string serial, source;
        CHECK(in::importedLevels(staged, &source, &serial) == std::vector<std::string>{"Epilogue3"} && serial == "SLES-53114" && source == "x");
        CHECK(in::checkEpilogue3(staged, true).kind == in::VerifyReport::Kind::Ok && in::checkEpilogue3(staged, true).checked == 4);
        // FSWAUDIO.BLT: only Epilogue 1's world music played 2:0; Epilogue 3's music and the stinger stay
        {
            MMI::BOLTLib* audio = nullptr;
            CHECK(MMI::OpenBOLTLib(&audio, MMI::DefaultBOLTProcs(), (staged / "PS2/BOLT/FSWAUDIO.BLT").string()));
            if (audio) {
                CHECK(MMI::GetGroupIndex(audio, MMI::BOLTId(0, 0)) == 1 && MMI::GetGroupIndex(audio, MMI::BOLTId(1, 0)) == 1 &&
                      MMI::GetGroupIndex(audio, MMI::BOLTId(2, 0)) == 4);
                CHECK(MMI::MemberSize(audio, MMI::BOLTId(2, 0)) == 0 && MMI::MemberSize(audio, MMI::BOLTId(2, 1)) == 7000 &&
                      MMI::MemberSize(audio, MMI::BOLTId(2, 2)) == 8000 && MMI::MemberSize(audio, MMI::BOLTId(2, 3)) == 9000 &&
                      MMI::MemberSize(audio, MMI::BOLTId(0, 0)) == 900 && MMI::MemberSize(audio, MMI::BOLTId(1, 0)) == 1100);
                const auto* kept = static_cast<const uint8_t*>(MMI::GetBOLTMember(audio, MMI::BOLTId(1, 0)));
                const auto expect = sampleData(1100, 8);
                CHECK(kept && std::equal(expect.begin(), expect.end(), kept));
                audio->refCount = 0;
                MMI::CloseBOLTLib(&audio);
            }
            CHECK(fs::file_size(staged / "PS2/BOLT/FSWAUDIO.BLT") < 0x8000);  // the streams without the disc's padding
        }
        MMI::BOLTLib* lib = nullptr;
        CHECK(MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), (staged / "PS2/FSW.BLT").string()));
        if (lib) {
            CHECK(MMI::GetGroupIndex(lib, MMI::BOLTId(0, 0)) == 5);
            CHECK(MMI::MemberSize(lib, MMI::BOLTId(0, 2)) == 0 && MMI::MemberSize(lib, MMI::BOLTId(0, 3)) == 4000 &&
                  MMI::MemberSize(lib, MMI::BOLTId(0, 1)) == 12);
            lib->refCount = 0;
            MMI::CloseBOLTLib(&lib);
        }
        fs::remove_all(staged);  // a later step aborted the upgrade
        CHECK(in::checkEpilogue3(into, true).kind == in::VerifyReport::Kind::Ok && in::epilogue3Files(into).size() == 5);
        // an import marker of the old form names one level
        writeFile(into / "PS2" / in::kPs2ImportMarker, "[import]\nlevel = Epilogue3\n");
        CHECK(in::importedLevels(into) == std::vector<std::string>{"Epilogue3"});
        fs::remove_all(into);
    }
    // the old per-release folders: the only one (or the selected one) moves up when the folder holds no install
    {
        const fs::path dir = work / "games";
        fs::create_directories(dir / "pc" / "Chapters");
        writeFile(dir / "pc" / in::kMarkerName, "[install]\ngame = fsw\n");
        writeFile(dir / "pc" / "Chapters" / "Shell.pak", "shell");
        fs::create_directories(dir / "xbox-eu10");
        writeFile(dir / "xbox-eu10" / in::kMarkerName, "[install]\ngame = fsw\n");
        CHECK(in::legacyInstalls(dir).size() == 2);
        CHECK(!in::migrateLegacyInstall(dir));  // two: which one is the user's?
        CHECK(in::migrateLegacyInstall(dir, "pc"));
        CHECK(readFile(dir / "Chapters" / "Shell.pak") == "shell" && fs::exists(dir / in::kMarkerName) && !fs::exists(dir / "pc"));
        CHECK(!in::migrateLegacyInstall(dir, "xbox-eu10"));  // the folder has an install now
        CHECK(in::legacyInstalls(dir).size() == 1);
        fs::remove_all(dir);
    }
}

// Language packages (languages.h, engine/assets/languages.h): the language files of each release, language.ini,
// the merge of a primary's languages with the install's own, the parts an upgrade keeps, and writing them.
void testLanguages(const fs::path& work) {
    namespace in = fsw::install;
    namespace a = fsw::assets;
    // each release's languages (tables without placeholders and copies; the PS2 Europe attract loop per language)
    const auto ps2 = in::releaseLanguages(in::releaseById("ps2-eu")->manifest());
    const auto usa = in::releaseLanguages(in::releaseById("ps2-usa")->manifest());
    const auto pc = in::releaseLanguages(in::releaseById("pc")->manifest());
    const auto xboxUsa = in::releaseLanguages(in::releaseById("xbox-usa")->manifest());
    CHECK(ps2.size() == 5 && ps2[0].folder == "English" && ps2[1].folder == "French" && ps2[1].text == "LANGUAGE/TEXT_FRE.LNG");
    CHECK(ps2[1].movies.size() == 1 && ps2[1].movies[0].first == "ATTRACT1.PSS" && ps2[1].movies[0].second == "VIDEO/ATTRACTF.PSS");
    CHECK(ps2[0].movies.size() == 1 && ps2[0].movies[0].second == "VIDEO/ATTRACT1.PSS");
    CHECK(usa.size() == 1 && usa[0].movies.empty());  // one attract loop: not per language
    CHECK(pc.size() == 7 && pc[4].folder == "Japanese" && pc[4].font == "Language/Japanese.font");
    CHECK(xboxUsa.size() == 1 && xboxUsa[0].folder == "English");
    const auto& ps2m = in::releaseById("ps2-eu")->manifest();
    CHECK(in::languageGroup(ps2m, "LANGUAGE/TEXT_GER.LNG") == "lang-german" && in::languageGroup(ps2m, "VIDEO/ATTRACTS.PSS") == "lang-spanish");
    CHECK(in::languageGroup(ps2m, "FSW.BLT").empty() && in::languageGroup(ps2m, "VIDEO/THQ.PSS").empty());

    // language.ini round trip, a new language, a refused one
    a::LanguagePack fo;
    fo.folder = "Faroese", fo.name = "F\xC3\xB8royskt", fo.code = "FAO", fo.locale = "fo";
    fo.text = "Languages/Faroese/Text.lng", fo.fallback = "English";
    fo.movies = {{"ATTRACT1.PSS", "Languages/Faroese/Movies/ATTRACT1.PSS"}};
    fo.sources = {{"text", "mod"}};
    a::LanguagePack back;
    CHECK(a::ParseLanguagePack("Faroese", a::SerializeLanguagePack(fo), &back));
    CHECK(back.name == fo.name && back.code == "FAO" && back.locale == "fo" && back.text == fo.text && back.fallback == "English");
    CHECK(back.movie("attract1.pss") == fo.movies[0].second && back.source("text") == "mod");
    CHECK(!a::ParseLanguagePack("x", "[language]\nname = x\ncode = A B\ntext = t\n", &back));  // (code: letters / digits)
    CHECK(!a::ParseLanguagePack("x", "[language]\ncode = XX\n", &back));                       // (no text, no fallback)
    CHECK(a::LanguagePackGroup("Faroese") == "lang-faroese" && a::LanguageInfoPath("Faroese") == "Languages/Faroese/language.ini");
    uint8_t key[32] = {1, 2, 3}, k1[32], k2[32], k3[32];
    a::LanguageSoundKey("fao", key, k1);
    a::LanguageSoundKey("FAO", key, k2);
    a::LanguageSoundKey("ENG", key, k3);
    CHECK(std::memcmp(k1, k2, 32) == 0 && std::memcmp(k1, k3, 32) != 0);

    // the merge: the primary's own languages, then the install's (a kept French movie, a mod language)
    a::LanguagePack keptFr;
    keptFr.folder = "French", keptFr.name = "Fran\xC3\xA7" "ais", keptFr.code = "FRE", keptFr.fallback = "English";
    keptFr.movies = {{"ATTRACT1.PSS", "Languages/French/Movies/ATTRACT1.PSS"}};
    keptFr.sources = {{"movies", "ps2-eu"}};
    const auto merged = in::mergeLanguagePacks(in::releaseById("pc")->manifest(), "pc", {keptFr, fo});
    CHECK(merged.size() == 9 && merged[1].folder == "French" && merged[1].text == "Language/Text_French.lng");
    CHECK(merged[1].movie("ATTRACT1.PSS") == "Languages/French/Movies/ATTRACT1.PSS" && merged[1].source("movies") == "ps2-eu");
    CHECK(merged[1].source("text") == "pc" && merged[1].fallback.empty() && merged[8].code == "FAO");

    // an upgrade's parts: PS2 Europe's languages onto Xbox USA (English only)
    const auto have = in::mergeLanguagePacks(ps2m, "ps2-eu", {});
    const auto xbox = in::mergeLanguagePacks(in::releaseById("xbox-usa")->manifest(), "xbox-usa", {});
    // One installer for Android and desktop. Every primary gets the same project text.
    for (const auto* packs : {&merged, &have, &xbox}) {
        const auto it = std::find_if(packs->begin(), packs->end(), [](const auto& p) { return p.code == "RUS"; });
        CHECK(it != packs->end() && it->text == in::kRussianTable && it->fallback == "English" &&
              it->locale == "ru" && it->movies.empty() && it->source("text") == "port");
    }
    // Exercise the actual files fed to the Android / desktop package writer.
    const auto android = work / "android" / a::kFolder;
    std::vector<a::Source> generated;
    for (const auto& pack : have)
        for (auto& file : in::languageSources(pack)) generated.push_back(std::move(file));
    std::string writeError;
    CHECK(a::Write(android, a::kIndexName, "", generated, {}, nullptr, &writeError));
    const auto library = a::Library::Load(android, a::kIndexName, &writeError);
    CHECK(library && library->find(a::LanguageInfoPath("Russian")) && fs::exists(android / "lang-russian.fswp"));
    if (library) {
        auto index = library->find(in::kRussianTable);
        CHECK(index);
        if (index) {
            std::vector<uint8_t> bytes(library->info(*index).size);
            auto file = library->open(*index);
            CHECK(file && file->read(0, bytes.data(), bytes.size()));
            CLocationStringTable ru;
            CHECK(ru.SetupWithData(bytes.data(), uint32_t(bytes.size())) && ru.Count() >= 1680);
            CHECK(std::u16string_view(ru.Find(0x0263bf69)) == u"Обезопасьте место крушения.");
        }
    }
    const auto parts = in::languagesToKeep(have, xbox);
    CHECK(parts.size() == 5 && !parts[0].text && parts[0].movies.size() == 1 && parts[2].text && parts[2].textSource == "ps2-eu");
    CHECK(in::languagesToKeep(xbox, have).empty());  // (English: PS2 Europe has its table)

    // writing them: from a plain "install" with the PS2 files into a new folder; a later part is added to the folder
    const fs::path from = work / "lang-from", to = work / "lang-to";
    fs::create_directories(from / "LANGUAGE");
    fs::create_directories(from / "VIDEO");
    for (const char* l : {"ENG", "FRE", "GER", "ITA", "SPA"}) writeFile(from / "LANGUAGE" / (std::string("TEXT_") + l + ".LNG"), std::string("table ") + l);
    for (const char* l : {"1", "F", "G", "I", "S"}) writeFile(from / "VIDEO" / (std::string("ATTRACT") + l + ".PSS"), std::string("movie ") + l);
    std::string error;
    CHECK(in::writeLanguageParts(from, have, {parts[2]}, to, &error) == in::Status::Ok);  // German: text and movie
    CHECK(readFile(to / "Languages/German/Text.lng") == "table GER" && readFile(to / "Languages/German/Movies/ATTRACT1.PSS") == "movie G");
    auto written = in::installLanguages(to, nullptr);
    CHECK(written.packs.size() == 1 && written.packs[0].code == "GER" && written.packs[0].text == "Languages/German/Text.lng" &&
          written.packs[0].fallback == "English" && written.packs[0].source("text") == "ps2-eu");
    CHECK(written.loose.size() == 3 && in::languagesLoose(to));
    in::LanguagePart movieOnly = parts[1];  // French: the movie only (the primary has the text)
    movieOnly.text = false;
    CHECK(in::writeLanguageParts(from, have, {movieOnly}, to, &error) == in::Status::Ok);
    written = in::installLanguages(to, nullptr);
    CHECK(written.packs.size() == 2 && written.packs[0].folder == "French" && written.packs[0].text.empty() &&
          written.packs[0].fallback == "English" && written.packs[0].movie("ATTRACT1.PSS") == "Languages/French/Movies/ATTRACT1.PSS");
    fs::remove_all(from);
    fs::remove_all(to);
}

int main(int argc, char** argv) {
    if (argc > 1 && std::string(argv[1]) == "--disc") return discTests();
#ifdef _WIN32
    const std::string id = "0";
#else
    const std::string id = std::to_string(::getpid());
#endif
    const fs::path work = fs::temp_directory_path() / ("fsw_launcher_tests_" + id);
    fs::remove_all(work);
    fs::create_directories(work);
    const fs::path isoPath = work / "test.iso";
    writeFile(isoPath, buildIso(testDiscTree(bytes(70000, 42))));
    const auto m = manifestFor(isoPath);

    testIsoReader(work, isoPath);
    testSelection();
    CHECK(m->files.size() == 4 + 2 + 2 + 65 + 2);  // root, BOLT, CINEMATI, LANGUAGE, VIDEO
    testDiscCheck(work, isoPath, m->manifest);
    testInstall(work, isoPath, m->manifest);
    testPrepared(work);
    testPackStep(work, isoPath, m->manifest);
    testSettings(work);
    testRawBoltKeep(work);
    testEpilogue3Packed(work);
    testUpgrade(work);
    testUpgradeTh();
    testLanguages(work);
    using namespace fsw::install;
    const auto pc = work / "PC";
    fs::create_directories(pc);
    CHECK(checkDisc(pc).kind == DiscCheck::Kind::Incomplete);
    CHECK(checkDisc(pc).source == DiscCheck::Source::PcFolder);
    writeFile(work / "bad.exe", bytes(256, 1));
    CHECK(checkDisc(work / "bad.exe").kind == DiscCheck::Kind::Incomplete);
    CHECK(checkDisc(work / "bad.exe").source == DiscCheck::Source::Gog);
    CHECK(fsw::install::install(work / "bad.exe", pc).status == Status::DiscRejected);
    CHECK(fs::is_empty(pc));
    CHECK(totalBytes(pcManifest()) == 2275742817ull);
    for (const auto& f : pcManifest().files) {
        auto path = pc / f.path;
        fs::create_directories(path.parent_path());
        std::ofstream(path).close();
        fs::resize_file(path, f.size);
    }
    fs::rename(pc / "Chapters", pc / "CHAPTERS");
    CHECK(checkDisc(pc).kind == DiscCheck::Kind::Supported);
    CHECK(fsw::install::install(pc, pc / "child").status == Status::IoError);
    CHECK(!fs::exists(pc / "child"));
    auto dest = work / "new-pc";
    CHECK(fsw::install::install(pc, dest, [](const Progress& p) { return p.bytesDone == 0; }).status == Status::Cancelled);
    CHECK(!anyPartFiles(dest) && !fs::exists(dest / kMarkerName));
    CHECK(&installedManifest(dest) == &pcManifest());
    CHECK(fsw::install::install(pc, dest).status == Status::BadData);
    CHECK(!anyPartFiles(dest) && !fs::exists(dest / kMarkerName));
    CHECK(uninstall(dest, nullptr, pcManifest()));

    fs::remove_all(work);
    std::printf("launcher_tests: %d checks, %d failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
