// The launcher's self-update pieces without the network (launcher/core/update.h): the JSON reader, version order, the
// release manifest, the ZIP reader and the file swap with its rollback. The real downloads against a local fake
// release are tools/release/test_update.py.
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>
#ifndef _WIN32
#include <unistd.h>
#endif

#include <zlib.h>

#include "json.h"
#include "update.h"
#include "zip.h"
#include "platform/fs_util.h"

namespace fs = std::filesystem;
#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "failure on line %d: %s\n", __LINE__, #expr); return 1; } } while (false)

namespace {
void writeFile(const fs::path& p, const std::string& bytes) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary) << bytes;
}
std::string readFile(const fs::path& p) {
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
void put16(std::string& s, uint32_t v) { s += char(v & 0xFF), s += char((v >> 8) & 0xFF); }
void put32(std::string& s, uint32_t v) { put16(s, v & 0xFFFF), put16(s, v >> 16); }

// A ZIP as Python's zipfile writes it: stored or raw-deflate entries, a central directory, the end record.
struct ZipEntry {
    std::string name, data;
    bool deflate = false;
    bool badCrc = false;
};
std::string makeZip(const std::vector<ZipEntry>& entries) {
    std::string out, dir;
    for (const auto& e : entries) {
        std::string packed = e.data;
        if (e.deflate) {
            z_stream z{};
            deflateInit2(&z, 9, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY);
            packed.assign(deflateBound(&z, uLong(e.data.size())), '\0');
            z.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(e.data.data()));
            z.avail_in = uInt(e.data.size());
            z.next_out = reinterpret_cast<Bytef*>(packed.data());
            z.avail_out = uInt(packed.size());
            deflate(&z, Z_FINISH);
            packed.resize(z.total_out);
            deflateEnd(&z);
        }
        uint32_t crc = uint32_t(crc32(0, reinterpret_cast<const Bytef*>(e.data.data()), uInt(e.data.size())));
        if (e.badCrc) crc ^= 1;
        const uint32_t offset = uint32_t(out.size());
        put32(out, 0x04034b50), put16(out, 20), put16(out, 0), put16(out, e.deflate ? 8 : 0), put32(out, 0);
        put32(out, crc), put32(out, uint32_t(packed.size())), put32(out, uint32_t(e.data.size()));
        put16(out, uint16_t(e.name.size())), put16(out, 0);
        out += e.name + packed;
        put32(dir, 0x02014b50), put16(dir, 20), put16(dir, 20), put16(dir, 0), put16(dir, e.deflate ? 8 : 0), put32(dir, 0);
        put32(dir, crc), put32(dir, uint32_t(packed.size())), put32(dir, uint32_t(e.data.size()));
        put16(dir, uint16_t(e.name.size())), put16(dir, 0), put16(dir, 0), put16(dir, 0), put16(dir, 0), put32(dir, 0);
        put32(dir, offset);
        dir += e.name;
    }
    const uint32_t dirOffset = uint32_t(out.size());
    out += dir;
    put32(out, 0x06054b50), put16(out, 0), put16(out, 0), put16(out, uint16_t(entries.size())), put16(out, uint16_t(entries.size()));
    put32(out, uint32_t(dir.size())), put32(out, dirOffset), put16(out, 0);
    return out;
}

int jsonTests() {
    using fsw::json::parse;
    auto v = parse(R"( {"a": "x\"\\\/\n\u00e9\ud83d\ude00", "n": 18446744073709551615, "big": 18446744073709551616,
                       "neg": -1.5e3, "list": [true, false, null, {}], "a": "second"} )");
    CHECK(v && v->isObject());
    CHECK(v->str("a") == "x\"\\/\n\xC3\xA9\xF0\x9F\x98\x80");  // the first "a"
    CHECK(v->u64("n") == UINT64_MAX && !v->u64("big") && !v->u64("neg") && !v->u64("missing"));
    CHECK(v->find("list")->items.size() == 4 && v->find("list")->items[0].boolean);
    for (const char* bad : {"", "{", "[1,]", "{\"a\" 1}", "\"\\ud800\"", "\"\\udc00\"", "01", "1.", "-", "tru", "\"a\nb\"", "{} x",
                            "\"\\x\"", "[1 2]"})
        CHECK(!parse(bad));
    std::string deep(65, '[');
    deep += std::string(65, ']');
    std::string error;
    CHECK(!parse(deep, &error) && error.find("deeply") != std::string::npos);
    std::string ok(64, '[');
    ok += std::string(64, ']');
    CHECK(parse(ok));
    return 0;
}

int versionTests() {
    using namespace fsw::update;
    CHECK(compareVersions("0.1.10", "0.1.9") > 0);
    CHECK(compareVersions("v0.2", "0.2.0") == 0);
    CHECK(compareVersions("0.2.0-rc1", "0.2.0") == 0);
    CHECK(compareVersions("1.0.0", "0.99.99") > 0);
    CHECK(compareVersions("0.1.0", "0.1.1") < 0);
    CHECK(versionParts("x1").empty() && versionParts("").empty());
    return 0;
}

const char* kApi = R"({"tag_name": "v0.3.0", "body": "## 0.3.0\n- Faster", "html_url": "https://example/rel",
  "published_at": "2026-12-20T10:00:00Z", "assets": [
  {"name": "FSWLauncher-update.json", "browser_download_url": "https://example/m"},
  {"name": "FSWLauncher-Linux-x86_64.AppImage", "browser_download_url": "https://example/a"},
  {"name": "FSWLauncher-Windows-x64-Portable.zip", "browser_download_url": "https://example/w"},
  {"name": "FSWLauncher-macOS-arm64.zip", "browser_download_url": "https://example/mac"},
  {"name": "FSWLauncher-Android.apk", "browser_download_url": "https://example/apk"},
  {"name": "FSWPORT01.vpk", "browser_download_url": "https://example/v"}]})";

std::string manifest(const std::string& version, const std::string& sha) {
    return R"({"format": 1, "version": ")" + version + R"(", "tag": "v)" + version + R"(", "commit": "abcdef12",
      "date": "2026-12-20T09:00:00Z", "packages": {
        "linux-appimage": {"file": "FSWLauncher-Linux-x86_64.AppImage", "size": 123, "sha256": ")" + sha + R"("},
        "windows-portable": {"file": "FSWLauncher-Windows-x64-Portable.zip", "size": 456, "sha256": ")" + sha + R"("},
        "macos-arm64": {"file": "FSWLauncher-macOS-arm64.zip", "size": 321, "sha256": ")" + sha + R"("},
        "android-apk": {"file": "FSWLauncher-Android.apk", "size": 654, "sha256": ")" + sha + R"("},
        "vita-vpk": {"file": "FSWPORT01.vpk", "size": 789, "sha256": ")" + sha + R"("}},
      "updater": {"macos-arm64": "macos-arm64", "linux-appimage": "linux-appimage", "windows-portable": "windows-portable",
        "android-package": "android-apk", "of-a-later-version": "vita-vpk"}})";  // (an unknown kind is no matter)
}

int releaseTests() {
    using namespace fsw::update;
    const std::string sha(64, 'A');
    const Release r = parseRelease(kApi, manifest("0.3.0", sha));
    CHECK(r.version == "0.3.0" && r.tag == "v0.3.0" && r.commit == "abcdef12" && r.date == "2026-12-20T09:00:00Z");
    CHECK(r.notes.find("Faster") != std::string::npos);
    CHECK(r.packages.size() == 5 && r.packages.at("linux-appimage").url == "https://example/a");
    CHECK(r.packages.at("linux-appimage").size == 123 && r.packages.at("linux-appimage").sha256 == std::string(64, 'a'));
    Install in;
    in.kind = Kind::AppImage;
    CHECK(packageFor(r, in) && packageFor(r, in)->file == "FSWLauncher-Linux-x86_64.AppImage");
    in.kind = Kind::WindowsPortable;
    CHECK(packageFor(r, in) && packageFor(r, in)->url == "https://example/w");
    in.kind = kindFromKey("macos-arm64");
    CHECK(in.kind == Kind::MacBundle && packageFor(r, in) && packageFor(r, in)->url == "https://example/mac");
    in.kind = kindFromKey("android-package");
    CHECK(in.kind == Kind::AndroidPackage && packageFor(r, in) && packageFor(r, in)->url == "https://example/apk");
    in.kind = Kind::Unsupported;
    CHECK(!packageFor(r, in));
    // a manifest whose version is not the tag's, a broken one, a short hash, a name with a path in it
    bool threw = false;
    try {
        parseRelease(kApi, manifest("0.2.9", sha));
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
    threw = false;
    try {
        parseRelease(kApi, "{\"version\": 3}");
    } catch (const std::exception&) {
        threw = true;
    }
    CHECK(threw);
    in.kind = Kind::AppImage;
    CHECK(!packageFor(parseRelease(kApi, manifest("0.3.0", "abc")), in));
    std::string evil = manifest("0.3.0", sha);
    evil.replace(evil.find("\"FSWLauncher-Linux-x86_64.AppImage\""), 35, "\"../x\"");
    CHECK(!packageFor(parseRelease(kApi, evil), in));
    return 0;
}

int zipTests(const fs::path& work) {
    std::string big;
    for (int i = 0; i < 300000; ++i) big += char('a' + i % 7) + std::to_string(i % 13);
    writeFile(work / "ok.zip", makeZip({{"Pkg/", ""}, {"Pkg/fsw-launcher.exe", "MZ launcher"}, {"Pkg/sub/big.dat", big, true},
                                        {"Pkg/empty.txt", "", true}}));
    std::string error;
    CHECK(fsw::zip::unpack(work / "ok.zip", work / "ok", &error));
    CHECK(readFile(work / "ok/Pkg/fsw-launcher.exe") == "MZ launcher" && readFile(work / "ok/Pkg/sub/big.dat") == big);
    CHECK(fs::is_regular_file(work / "ok/Pkg/empty.txt") && fs::file_size(work / "ok/Pkg/empty.txt") == 0);
    for (const char* name : {"../evil.txt", "Pkg/../../evil.txt", "/abs.txt", "C:/x.txt", "Pkg\\..\\..\\evil.txt"}) {
        writeFile(work / "bad.zip", makeZip({{name, "x"}}));
        CHECK(!fsw::zip::unpack(work / "bad.zip", work / "bad", &error) && error.find("unsafe") != std::string::npos);
    }
    CHECK(!fs::exists(work / "evil.txt") && !fs::exists(work.parent_path() / "evil.txt"));
    writeFile(work / "crc.zip", makeZip({{"a.txt", big, true, true}}));
    CHECK(!fsw::zip::unpack(work / "crc.zip", work / "crc", &error) && error.find("CRC") != std::string::npos);
    std::string cut = makeZip({{"a.txt", big, true}});
    writeFile(work / "cut.zip", cut.substr(0, cut.size() / 2));
    CHECK(!fsw::zip::unpack(work / "cut.zip", work / "cut", &error));
    return 0;
}

int swapTests(const fs::path& work) {
    using namespace fsw::update;
    // a Windows-style package folder: every file of the new package replaces the old one; other files stay
    const fs::path target = work / "pkg", source = work / "staging/new/FSWLauncher-Windows-x64";
    writeFile(target / "fsw-launcher.exe", "old launcher");
    writeFile(target / "fsw.exe", "old game");
    writeFile(target / "licenses/a.txt", "old a");
    writeFile(target / "my-notes.txt", "the player's own file");
    writeFile(source / "fsw-launcher.exe", "new launcher");
    writeFile(source / "fsw.exe", "new game");
    writeFile(source / "licenses/a.txt", "new a");
    writeFile(source / "licenses/b.txt", "new b");
    Plan plan{Kind::WindowsPortable, source, target, work / "staging", "0.3.0", "0.2.0"};
    savePlan(plan, work / "staging/plan.ini");
    const Plan loaded = loadPlan(work / "staging/plan.ini");
    CHECK(loaded.kind == plan.kind && loaded.source == plan.source && loaded.target == plan.target && loaded.version == "0.3.0" &&
          loaded.fromVersion == "0.2.0");
    std::vector<std::string> log;
    apply(plan, [&](const std::string& line) { log.push_back(line); });
    CHECK(readFile(target / "fsw-launcher.exe") == "new launcher" && readFile(target / "fsw.exe") == "new game");
    CHECK(readFile(target / "licenses/a.txt") == "new a" && readFile(target / "licenses/b.txt") == "new b");
    CHECK(readFile(target / "my-notes.txt") == "the player's own file");
#ifndef _WIN32
    // a file that cannot be replaced part way (its folder is read-only): every earlier file goes back
    const fs::path target2 = work / "pkg2", source2 = work / "staging2/new/P";
    writeFile(target2 / "a.exe", "old a");
    writeFile(target2 / "z/locked.dll", "old locked");
    writeFile(source2 / "a.exe", "new a");
    writeFile(source2 / "z/locked.dll", "new locked");
    fs::permissions(target2 / "z", fs::perms::owner_read | fs::perms::owner_exec);
    const bool root = ::geteuid() == 0;  // (root writes into read-only folders: no failure to roll back from)
    bool threw = root;
    try {
        apply({Kind::WindowsPortable, source2, target2, work / "staging2", "0.3.0", "0.2.0"}, [](const std::string&) {}, 1);
    } catch (const std::exception& e) {
        threw = std::string(e.what()).find("previous version was kept") != std::string::npos;
    }
    fs::permissions(target2 / "z", fs::perms::owner_all);
    CHECK(threw);
    if (!root) CHECK(readFile(target2 / "a.exe") == "old a" && readFile(target2 / "z/locked.dll") == "old locked");
    // the AppImage: renamed over the old file, which keeps its permissions
    writeFile(work / "apps/FSW.AppImage", "old image");
    fs::permissions(work / "apps/FSW.AppImage", fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec);
    writeFile(work / "apps/.fsw-launcher-update/FSWLauncher-Linux-x86_64.AppImage", "new image");
    apply({Kind::AppImage, work / "apps/.fsw-launcher-update/FSWLauncher-Linux-x86_64.AppImage", work / "apps/FSW.AppImage",
           work / "apps/.fsw-launcher-update", "0.3.0", "0.2.0"},
          [](const std::string&) {});
    CHECK(readFile(work / "apps/FSW.AppImage") == "new image");
    CHECK((fs::status(work / "apps/FSW.AppImage").permissions() & fs::perms::group_exec) != fs::perms::none);
    // the result the next start shows, read once
    writeResult(plan, false, "why");
    auto result = takeResult();
    CHECK(result && !result->ok && result->version == "0.3.0" && result->message == "why");
    CHECK(!takeResult());
    // a development build (no fsw-package.ini beside it) does not update itself
    CHECK(detectInstall().kind == Kind::Unsupported && !detectInstall().reason.empty());
#endif
    return 0;
}
}  // namespace

int main(int argc, char** argv) {
    if (argc == 3 && std::string(argv[1]) == "--stage-mac" && std::getenv(fsw::update::kApiUrlEnv)) {
        using namespace fsw::update;
        try {
            Install in;
            in.kind = Kind::MacBundle;
            in.target = argv[2];
            auto plan = stage(fetchLatest(), in, {}, nullptr, [](const std::string&) {});
            std::puts(plan.source.string().c_str());
            return 0;
        } catch (const std::exception& e) {
            std::puts(e.what());
            return 1;
        }
    }
    if (argc == 4 && std::string(argv[1]) == "--unpack") {  // a real package (tools/windows/package.py --release)
        std::string error;
        if (fsw::zip::unpack(argv[2], argv[3], &error)) return std::puts("unpacked"), 0;
        std::printf("unpack failed: %s\n", error.c_str());
        return 1;
    }
    const fs::path work = fs::temp_directory_path() / ("fsw-update-tests-" + std::to_string(std::rand()) + std::to_string(::time(nullptr)));
    std::error_code ec;
    fs::remove_all(work, ec);
    fs::create_directories(work);
#ifndef _WIN32
    setenv("HOME", work.c_str(), 1);  // macOS uses ~/Library/Application Support
    setenv("XDG_CONFIG_HOME", (work / "config").c_str(), 1);  // (update-result.ini)
    unsetenv("APPIMAGE");
#endif
    int failed = jsonTests() || versionTests() || releaseTests() || zipTests(work) || swapTests(work);
    fs::remove_all(work, ec);
    if (!failed) std::puts("update tests passed");
    return failed;
}
