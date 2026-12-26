// Tests for the native asset packages (engine/assets): writer + reader round trips on synthetic files, chunk
// deduplication across groups, the shared library, partial reads across chunks, the mount (ImageFile, IsFile, List),
// override layers and asset overrides, and refusal of damaged packages.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <random>
#include <string>
#include <vector>

#include "assets/vfs.h"
#include "assets/fallback.h"
#include "assets/writer.h"
#include "bolt/mmifile.h"
#include "platform/iso9660.h"

namespace fs = std::filesystem;
using namespace fsw;

static int failures = 0;
#define CHECK(c)                                                              \
    do {                                                                      \
        if (!(c)) {                                                           \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c); \
            ++failures;                                                       \
        }                                                                     \
    } while (0)

static std::vector<uint8_t> Random(size_t n, uint32_t seed) {
    std::mt19937 r(seed);
    std::vector<uint8_t> v(n);
    for (auto& b : v) b = uint8_t(r());
    return v;
}
static std::vector<uint8_t> Concat(std::initializer_list<std::vector<uint8_t>> parts) {
    std::vector<uint8_t> out;
    for (const auto& p : parts) out.insert(out.end(), p.begin(), p.end());
    return out;
}
static std::vector<uint8_t> ReadAll(assets::File& f) {
    std::vector<uint8_t> out(f.size());
    if (!f.read(0, out.data(), out.size())) out.clear();
    return out;
}

int main() {
    const fs::path root = fs::temp_directory_path() / ("fsw_assets_tests_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "Movies");

    // Chunk boundaries are content-defined: an insertion moves only nearby boundaries.
    {
        auto a = Random(1 << 20, 1);
        auto b = Concat({Random(777, 2), a});
        auto ca = assets::ChunkBoundaries(a.data(), a.size());
        auto cb = assets::ChunkBoundaries(b.data(), b.size());
        CHECK(ca.back() == a.size() && cb.back() == b.size());
        size_t same = 0;
        for (uint32_t e : ca)
            if (std::find(cb.begin(), cb.end(), e + 777) != cb.end()) ++same;
        CHECK(same + 3 >= ca.size());
        for (size_t i = 0; i < ca.size(); ++i) {
            const uint32_t len = ca[i] - (i ? ca[i - 1] : 0);
            CHECK(len <= assets::kMaxChunk && (len >= assets::kMinChunk || i + 1 == ca.size()));
        }
    }

    // Two "levels" sharing a texture, a compressible text file, a stored random file, an empty file.
    const auto shared = Random(300000, 3);
    const auto levelA = Concat({Random(100000, 4), shared, Random(50000, 5)});
    const auto levelB = Concat({Random(70000, 6), shared, Random(90000, 7)});
    std::vector<uint8_t> text;
    for (int i = 0; i < 20000; ++i) {
        const std::string line = "key" + std::to_string(i % 37) + " = value\n";
        text.insert(text.end(), line.begin(), line.end());
    }
    for (bool compress : {true, false}) {
        const fs::path dir = root / "assets";
        fs::remove_all(dir, ec);
        std::vector<assets::Source> sources;
        sources.push_back(assets::BytesSource(levelA, "Chapters/LevelA.PAK", "level-a"));
        sources.back().segments = {0, 100000, 400000};
        sources.push_back(assets::BytesSource(levelB, "Chapters/LevelB.PAK", "level-b"));
        sources.back().segments = {0, 70000, 370000};
        sources.push_back(assets::BytesSource(text, "Language/Text.ini", ""));
        sources.push_back(assets::BytesSource({}, "Empty.bin", ""));
        assets::WriteOptions o;
        o.compress = compress;
        o.threads = 3;
        assets::WriteStats st;
        std::string error;
        CHECK(assets::Write(dir, assets::kIndexName, "", sources, o, &st, &error));
        CHECK(st.logicalBytes == levelA.size() + levelB.size() + text.size());
        CHECK(st.uniqueBytes <= st.logicalBytes - shared.size() + 70000);  // the shared part is stored once
        CHECK(st.packageBytes.count("library") && st.packageBytes.count("level-a") && st.packageBytes.count("level-b"));
        if (compress) CHECK(st.storedBytes < st.uniqueBytes - text.size() / 2);
        CHECK(!fs::exists(dir / (std::string(assets::kIndexName) + ".part")));

        auto lib = assets::Library::Load(dir, assets::kIndexName, &error);
        CHECK(lib != nullptr);
        if (!lib) continue;
        CHECK(lib->fileCount() == 4);
        auto a = lib->open(*lib->find("chapters/levela.pak"));
        CHECK(ReadAll(*a) == levelA);
        auto b = lib->open(*lib->find("CHAPTERS\\LEVELB.PAK"));
        CHECK(ReadAll(*b) == levelB);
        CHECK(ReadAll(*lib->open(*lib->find("Language/Text.ini"))) == text);
        CHECK(lib->open(*lib->find("Empty.bin"))->size() == 0);
        // Partial reads at random places (inside a chunk, across several, cached chunk reuse).
        std::mt19937 r(9);
        for (int i = 0; i < 2000; ++i) {
            const size_t off = r() % levelA.size();
            const size_t n = std::min<size_t>(levelA.size() - off, r() % (i % 2 ? 300 : 200000));
            std::vector<uint8_t> got(n);
            CHECK(a->read(off, got.data(), n));
            CHECK(std::memcmp(got.data(), levelA.data() + off, n) == 0);
        }
        CHECK(!a->read(levelA.size() - 1, std::vector<uint8_t>(2).data(), 2));
        auto top = lib->list("");
        CHECK(top.size() == 3);  // Chapters, Language, Empty.bin
        CHECK(lib->list("chapters").size() == 2);
    }

    // Mount: ImageFile reads logical files, loose files still come from the folder, overrides win.
    {
        std::ofstream(root / "Movies" / "Intro.bik") << "loose";
        std::vector<assets::Source> over;
        over.push_back(assets::BytesSource({'n', 'e', 'w'}, "Language/Text.ini", ""));
        auto tex = assets::BytesSource({'F', 'S', 'W', 'T', 0, 0, 0, 0}, "#texture/1", "");
        tex.flags = assets::kInternal;
        tex.assetKind = assets::kTextureOverride;
        tex.assetKey[0] = 0xab;
        over.push_back(std::move(tex));
        std::string error;
        CHECK(assets::Write(root / "assets", assets::kOverrideIndexName, "override-", over, {}, nullptr, &error));
        MMI::SetBOLTPath(root);
        CHECK(assets::Mounted());
        iso::ImageFile f;
        CHECK(f.open(root / "Chapters" / "LevelB.PAK") && f.size() == levelB.size());
        std::vector<uint8_t> got(1000);
        CHECK(f.read(370000 - 500, got.data(), got.size()) && std::memcmp(got.data(), levelB.data() + 369500, 1000) == 0);
        CHECK(f.open(root / "Language" / "text.ini") && f.size() == 3);
        CHECK(f.open(root / "Movies" / "Intro.bik") && f.size() == 5);
        CHECK(assets::IsFile(root / "Chapters" / "LevelA.PAK") && !assets::IsFile(root / "Chapters" / "Nope.PAK"));
        CHECK(!assets::IsFile(root / "#texture" / "1"));
        CHECK(assets::FileSize(root / "Chapters" / "LevelA.PAK").value_or(0) == levelA.size());
        auto names = assets::List(root);
        CHECK(std::find(names.begin(), names.end(), "Chapters") != names.end());
        CHECK(std::find(names.begin(), names.end(), "Movies") != names.end());
        CHECK(std::find(names.begin(), names.end(), "assets") != names.end());
        uint8_t key[32] = {0xab};
        CHECK(assets::HasAssets(assets::kTextureOverride) && assets::FindAsset(assets::kTextureOverride, key).size() == 8);
        {
            assets::ScopedAssetFallback local(assets::kTextureOverride, [](const uint8_t* id) {
                return std::vector<uint8_t>{id[0]};
            });
            CHECK(assets::FindAsset(assets::kTextureOverride, key).size() == 8);
            key[0] = 0;
            CHECK(assets::FindAsset(assets::kTextureOverride, key) == std::vector<uint8_t>{0});
            CHECK(assets::FindAsset(assets::kSoundOverride, key).empty());
            assets::SetOverridesEnabled(false);
            CHECK(assets::FindAsset(assets::kTextureOverride, key).empty());
            assets::SetOverridesEnabled(true);
        }
        CHECK(assets::FindAsset(assets::kTextureOverride, key).empty());
        // A damaged override build: the base packages alone (the game keeps running on the original assets).
        {
            std::fstream over(root / "assets" / assets::kOverrideIndexName, std::ios::in | std::ios::out | std::ios::binary);
            over.write("XXXX", 4);
        }
        MMI::SetBOLTPath(root);
        CHECK(assets::Mounted());
        CHECK(!assets::HasAssets(assets::kTextureOverride));
        CHECK(f.open(root / "Chapters" / "LevelA.PAK"));
        // A damaged package is refused, and nothing stays mounted.
        {
            CHECK(fs::exists(root / "assets" / "override-library.fswp"));
            std::fstream pack(root / "assets" / "library.fswp", std::ios::in | std::ios::out | std::ios::binary);
            pack.write("XXXX", 4);
        }
        MMI::SetBOLTPath(root);
        CHECK(!assets::Mounted());
        CHECK(!f.open(root / "Chapters" / "LevelA.PAK"));
        assets::Unmount();
    }
    fs::remove_all(root, ec);
    if (failures) std::fprintf(stderr, "%d failures\n", failures);
    else std::puts("assets_tests: ok");
    return failures ? 1 : 0;
}
