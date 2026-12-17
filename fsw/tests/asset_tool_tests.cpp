// Tests for the asset extract / rebuild tool (fsw/modding/asset_tool.h) and the override lookups the importers make
// (engine/assets/overrides.h): LNG <-> text, a rebuild of synthetic edited files (PNG, WAV, memory file, LNG text,
// whole files, an added file) into an install's overrides and reading them back through the mount, unchanged files
// skipped, an empty rebuild removing the overrides, PCM conversion. With FSW_TEST_INSTALL: the text and memory files
// of the installed game extract, and rebuilding the untouched folder changes nothing.
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <zlib.h>

#include "assets/format.h"
#include "assets/languages.h"
#include "bolt/mmifile.h"
#include "main/location.h"
#include "assets/overrides.h"
#include "assets/vfs.h"
#include "interface/location_table.h"
#include "modding/asset_tool.h"
#include "platform/iso9660.h"

namespace fs = std::filesystem;
using namespace fsw;

static int failures = 0;
#define CHECK(c)                                                                         \
    do {                                                                                 \
        if (!(c)) {                                                                      \
            std::fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #c);   \
            ++failures;                                                                  \
        }                                                                                \
    } while (0)

static void Put32(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 0; i < 4; ++i) v.push_back(uint8_t(x >> (8 * i)));
}
static void PutBE(std::vector<uint8_t>& v, uint32_t x) {
    for (int i = 3; i >= 0; --i) v.push_back(uint8_t(x >> (8 * i)));
}
static void Write(const fs::path& p, const std::vector<uint8_t>& b) {
    fs::create_directories(p.parent_path());
    std::ofstream(p, std::ios::binary).write(reinterpret_cast<const char*>(b.data()), std::streamsize(b.size()));
}
static void Write(const fs::path& p, const std::string& s) { Write(p, std::vector<uint8_t>(s.begin(), s.end())); }

// A minimal RGBA8 PNG (filter 0 rows, one IDAT).
static std::vector<uint8_t> Png(int w, int h, const std::vector<uint8_t>& rgba) {
    std::vector<uint8_t> raw;
    for (int y = 0; y < h; ++y) {
        raw.push_back(0);
        raw.insert(raw.end(), rgba.begin() + y * w * 4, rgba.begin() + (y + 1) * w * 4);
    }
    uLongf n = compressBound(uLong(raw.size()));
    std::vector<uint8_t> z(n);
    compress(z.data(), &n, raw.data(), uLong(raw.size()));
    z.resize(n);
    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    auto chunk = [&](const char* type, const std::vector<uint8_t>& d) {
        PutBE(png, uint32_t(d.size()));
        std::vector<uint8_t> td(type, type + 4);
        td.insert(td.end(), d.begin(), d.end());
        png.insert(png.end(), td.begin(), td.end());
        PutBE(png, uint32_t(crc32(0, td.data(), uInt(td.size()))));
    };
    std::vector<uint8_t> ihdr;
    PutBE(ihdr, uint32_t(w));
    PutBE(ihdr, uint32_t(h));
    ihdr.insert(ihdr.end(), {8, 6, 0, 0, 0});
    chunk("IHDR", ihdr);
    chunk("IDAT", z);
    chunk("IEND", {});
    return png;
}
static std::vector<uint8_t> Wav(int rate, int channels, const std::vector<int16_t>& pcm) {
    std::vector<uint8_t> b = {'R', 'I', 'F', 'F'};
    Put32(b, uint32_t(36 + pcm.size() * 2));
    b.insert(b.end(), {'W', 'A', 'V', 'E', 'f', 'm', 't', ' '});
    Put32(b, 16);
    b.insert(b.end(), {1, 0, uint8_t(channels), 0});
    Put32(b, uint32_t(rate));
    Put32(b, uint32_t(rate * channels * 2));
    b.insert(b.end(), {uint8_t(channels * 2), 0, 16, 0, 'd', 'a', 't', 'a'});
    Put32(b, uint32_t(pcm.size() * 2));
    for (int16_t s : pcm) b.push_back(uint8_t(s)), b.push_back(uint8_t(uint16_t(s) >> 8));
    return b;
}
static std::string KeyHex(uint8_t fill) { return std::string(64, "0123456789abcdef"[fill & 15]); }
static void Key(uint8_t fill, uint8_t out[32]) { std::memset(out, (fill & 15) * 0x11, 32); }

static void TestLng() {
    // keys sorted, an entry without string, escapes and a non-ASCII character
    const std::string text = "#lng 3\n0x00000010\tHello\\tWorld\\n\n0x00000020\n0x00000030\tStra\xc3\x9f" "e \\\\ end\n";
    std::vector<uint8_t> lng;
    std::string error;
    CHECK(modding::TextToLng(text, &lng, &error));
    CLocationStringTable t;
    CHECK(t.SetupWithData(lng.data(), uint32_t(lng.size())));
    bool found = false;
    CHECK(LocationToUtf8(t.Find(0x10, &found)) == "Hello\tWorld\n" && found);
    t.Find(0x20, &found);
    CHECK(!found);
    CHECK(LocationToUtf8(t.Find(0x30)) == "Stra\xc3\x9f" "e \\ end");
    std::string back;
    CHECK(modding::LngToText(lng, &back));
    CHECK(back == text);
    // a new key added out of order is sorted into the searched part
    std::vector<uint8_t> lng2;
    CHECK(modding::TextToLng("0x00000030\tC\n0x00000005\tA\n", &lng2, &error));
    CLocationStringTable t2;
    CHECK(t2.SetupWithData(lng2.data(), uint32_t(lng2.size())));
    CHECK(LocationToUtf8(t2.Find(5)) == "A" && LocationToUtf8(t2.Find(0x30)) == "C");
    CHECK(!modding::TextToLng("nokey\tx\n", &lng2, &error) && !error.empty());
    // an empty table (the PC's Chinese text) and back
    std::vector<uint8_t> empty;
    CHECK(modding::TextToLng("#lng 0\n", &empty, &error) && empty.size() == 14);
    CHECK(modding::LngToText(empty, &back) && back == "#lng 0\n");
}

static void TestConvert() {
    assets::SoundPcm in;
    in.rate = 24000;
    in.channels = 2;
    for (int i = 0; i < 2400; ++i) in.pcm.push_back(int16_t(1000)), in.pcm.push_back(int16_t(3000));
    const auto mono = assets::ConvertPcm(in, 12000, 1);
    CHECK(mono.size() == 1200);
    CHECK(!mono.empty() && mono[600] == 2000);
    const auto st = assets::ConvertPcm(in, 48000, 2);
    CHECK(st.size() == 9600 && st[1] == 3000);
}

static void TestRebuild(const fs::path& tmp) {
    const fs::path install = tmp / "install", folder = tmp / "edit", mod = tmp / "mod";
    Write(install / "fsw_install.ini", std::string("[install]\ngame = fsw\n"));
    Write(install / "LANGUAGE" / "TEXT_ENG.LNG", std::string("original"));
    // the edited files: a 3x2 picture, a stereo sound, a memory file, a level's text table, a whole file
    std::vector<uint8_t> rgba;
    for (int i = 0; i < 6; ++i) rgba.insert(rgba.end(), {uint8_t(i * 40), 20, 30, uint8_t(i == 0 ? 0 : i == 1 ? 255 : 128)});
    Write(folder / "textures/Shell/0001.png", Png(3, 2, rgba));
    std::vector<int16_t> pcm = {100, -100, 200, -200, 300, -300};
    Write(folder / "sounds/Menu/a.wav", Wav(22050, 2, pcm));
    Write(folder / "config/shared/camera.ini", std::string("_Dist = 5.0\n"));
    Write(folder / "config/Chap1_1/English.lng.txt", std::string("0x00000001\tLevel text\n"));
    Write(folder / "text/LANGUAGE/TEXT_ENG.LNG.txt", std::string("#lng 1\n0x00000002\tEdited\n"));
    Write(folder / "files/SYSTEM.CNF", std::string("BOOT2 = edited\n"));
    Write(folder / "files/new/readme.txt", std::string("added"));
    Write(folder / "textures/Shell/0002.png", Png(1, 1, {1, 2, 3, 255}));
    const std::string table =
        "# file\tkind\tkey\tsha256\tinfo\n"
        "textures/Shell/0001.png\ttexture\t" + KeyHex(1) + "\t" + KeyHex(0) + "\tShell #1\n"
        "textures/Shell/0002.png\ttexture\t" + KeyHex(7) + "\t" + KeyHex(0) + "\tShell #2 (removed below)\n"
        "sounds/Menu/a.wav\tsound\t" + KeyHex(2) + "\t" + KeyHex(0) + "\tMenu\n"
        "config/shared/camera.ini\tmemfile\t" + KeyHex(3) + "\t" + KeyHex(0) + "\tShell crc 0x1\n"
        "config/Chap1_1/English.lng.txt\tmemtext\t" + KeyHex(4) + "\t" + KeyHex(0) + "\tChap1_1\n"
        "text/LANGUAGE/TEXT_ENG.LNG.txt\ttext\t" + KeyHex(5) + "\t" + KeyHex(0) + "\tLANGUAGE/TEXT_ENG.LNG\n"
        "files/SYSTEM.CNF\tfile\t" + KeyHex(6) + "\t" + KeyHex(0) + "\tSYSTEM.CNF\n"
        "textures/Shell/0003.png\ttexture\t" + KeyHex(8) + "\t" + KeyHex(0) + "\tmissing file: original stays\n";
    Write(folder / "extracted.tsv", table);
    fs::remove(folder / "textures/Shell/0002.png");
    // a mod folder over it: its sound wins
    Write(mod / "sounds/Menu/a.wav", Wav(11025, 1, {7, 7, 7}));
    Write(mod / "extracted.tsv", "sounds/Menu/a.wav\tsound\t" + KeyHex(2) + "\t" + KeyHex(0) + "\tMenu\n");

    auto r = modding::RebuildAssets({folder, mod}, install, nullptr);
    CHECK(r.ok);
    CHECK(r.written == 7);  // texture, sound, memfile, memtext, text, file, added file
    CHECK(fs::exists(install / "assets" / assets::kOverrideIndexName));
    CHECK(!fs::exists(install / "assets" / assets::kIndexName));

    std::string error;
    CHECK(assets::Mount(install, &error));
    CHECK(assets::HasAssets(assets::kTextureOverride) && assets::HasAssets(assets::kSoundOverride) &&
          assets::HasAssets(assets::kMemFileOverride));
    uint8_t key[32];
    Key(1, key);
    assets::TextureLevels tex;
    CHECK(assets::FindTextureOverride(key, 3, &tex));
    CHECK(tex.width == 3 && tex.height == 2 && tex.levels.size() == 3);
    if (!tex.levels.empty()) {
        CHECK((tex.levels[0][0] >> 24) == 0 && (tex.levels[0][1] >> 24) == 128 && (tex.levels[0][2] >> 24) == 64);
        CHECK((tex.levels[0][3] & 0xff) == 120);
        CHECK(tex.levels[1].size() == 1 && tex.levels[2].size() == 1);
    }
    Key(7, key);
    CHECK(!assets::FindTextureOverride(key, 1, &tex));
    Key(2, key);
    assets::SoundPcm snd;
    CHECK(assets::FindSoundOverride(key, &snd));
    CHECK(snd.rate == 11025 && snd.channels == 1 && snd.pcm.size() == 3);
    Key(3, key);
    auto mem = assets::FindMemFileOverride(key);
    CHECK(mem && std::string(mem->begin(), mem->end()) == "_Dist = 5.0\n");
    Key(4, key);
    mem = assets::FindMemFileOverride(key);
    CLocationStringTable lt;
    CHECK(mem && lt.SetupWithData(mem->data(), uint32_t(mem->size())) && LocationToUtf8(lt.Find(1)) == "Level text");
    // the memory-file seam: by name CRC and the original's bytes
    const uint8_t original[] = "_Dist = 1.0\n";
    assets::MemFileKey(0x1234, original, sizeof original - 1, key);
    const uint8_t* data = original;
    size_t size = sizeof original - 1;
    CHECK(!assets::ReplaceMemFile(0x1234, &data, &size) && data == original);
    // logical files: the rebuilt text table, the replaced and the added file
    auto read = [&](const char* rel) {
        iso::ImageFile f;
        std::string s;
        if (!f.open(install / rel)) return std::string("<none>");
        s.resize(size_t(f.size()));
        f.read(0, s.data(), s.size());
        return s;
    };
    const std::string eng = read("LANGUAGE/TEXT_ENG.LNG");
    CLocationStringTable et;
    CHECK(et.SetupWithData(reinterpret_cast<const uint8_t*>(eng.data()), uint32_t(eng.size())) &&
          LocationToUtf8(et.Find(2)) == "Edited");
    CHECK(read("SYSTEM.CNF") == "BOOT2 = edited\n");
    CHECK(read("new/readme.txt") == "added");
    assets::Unmount();

    // unchanged files are not rebuilt: a table whose sha matches
    const fs::path same = tmp / "same";
    Write(same / "config/a.ini", std::string("x"));
    Write(same / "extracted.tsv", "config/a.ini\tmemfile\t" + KeyHex(3) +
                                      "\t2d711642b726b04401627ca9fbac32f5c8530fb1903cc4db02258717921a4881\tx\n");
    r = modding::RebuildAssets({same}, install, nullptr);
    CHECK(r.ok && r.written == 0);
    CHECK(!fs::exists(install / "assets"));  // no edits: the overrides are gone
    // bad input is reported, not rebuilt
    const fs::path bad = tmp / "bad";
    Write(bad / "textures/x.png", std::string("not a png"));
    Write(bad / "extracted.tsv", "textures/x.png\ttexture\t" + KeyHex(1) + "\t" + KeyHex(0) + "\tx\n");
    r = modding::RebuildAssets({bad}, install, nullptr);
    CHECK(!r.ok && r.failed == 1);
    CHECK(!modding::RebuildAssets({tmp / "nothing"}, install, nullptr).ok);
}

static int TestData(const fs::path& tmp) {
    const char* inst = std::getenv("FSW_TEST_INSTALL");
    if (!inst || !*inst) return 77;
    const fs::path out = tmp / "extract";
    modding::ExtractOptions o;
    o.textures = o.sounds = false;
    auto r = modding::ExtractAssets(inst, out, o, nullptr);
    std::printf("%s\n", r.message.c_str());
    CHECK(r.ok && r.written > 50);
    CHECK(fs::exists(out / "extracted.tsv") && fs::exists(out / "assets.ini"));
    bool cameraIni = false, text = false;
    for (const auto& e : fs::recursive_directory_iterator(out)) {
        cameraIni |= e.path().filename() == "camera.ini";
        text |= e.path().extension() == ".txt" && e.path().parent_path().filename() == "LANGUAGE";
    }
    CHECK(cameraIni && text);
    // the untouched folder rebuilds to nothing (into a scratch install, never the game's folder)
    const fs::path scratch = tmp / "scratch";
    Write(scratch / "fsw_install.ini", std::string("[install]\n"));
    r = modding::RebuildAssets({out}, scratch, nullptr);
    CHECK(r.ok && r.written == 0);
    return 0;
}

// Language packages (assets/languages.h): a language mod folder (languages/<Folder>/ only, no extracted.tsv) becomes
// the override build's own package; the game lists it, reads its table (English for the keys it lacks), plays its
// speech only while it is the language, and its movie by name.
static void TestLanguages(const fs::path& tmp) {
    const fs::path install = tmp / "lang-install", mod = tmp / "lang-mod";
    Write(install / "fsw_install.ini", std::string("[install]\ngame = fsw\n"));
    std::vector<uint8_t> eng;
    std::string error;
    CHECK(modding::TextToLng("#lng 2\n0x00000010\tPlay\n0x00000011\tQuit\n", &eng, &error));
    Write(install / "LANGUAGE/TEXT_ENG.LNG", eng);
    Write(install / "Languages/English/language.ini",
          std::string("[language]\nname = English\ncode = ENG\nlocale = en\ntext = LANGUAGE/TEXT_ENG.LNG\n"));
    Write(mod / "languages/Faroese/language.ini", std::string("[language]\nname = F\xC3\xB8royskt\ncode = FAO\nlocale = fo\nfallback = English\n"));
    Write(mod / "languages/Faroese/text.txt", std::string("#lng 1\n0x00000010\tSp\xC3\xA6l\n"));
    Write(mod / ("languages/Faroese/speech/" + KeyHex(9) + ".wav"), Wav(22050, 1, {5, 6, 7, 8}));
    Write(mod / "languages/Faroese/movies/attract1.pss", std::string("movie"));
    auto r = modding::RebuildAssets({mod}, install, nullptr);
    CHECK(r.ok && r.written == 4);  // table, speech, movie, language.ini
    CHECK(fs::exists(install / "assets/override-lang-faroese.fswp"));

    MMI::SetBOLTPath(install);  // (mounts the overrides)
    const auto packs = assets::ListLanguagePacks(install);
    CHECK(packs.size() == 2 && packs[0].code == "ENG" && packs[1].code == "FAO" && packs[1].fallback == "English");
    CHECK(packs.size() == 2 && packs[1].text == "Languages/Faroese/Text.lng" && packs[1].source("text") == "mod" &&
          packs[1].movie("ATTRACT1.PSS") == "Languages/Faroese/Movies/ATTRACT1.PSS");
    // the game's side: a new language (TLanguage past the original's), its table, the English fallback
    LocationRescanLanguages();
    const int fao = LanguageFromCode("fao");
    CHECK(fao >= kLanguageCustom && LanguageFromLocale("fo_FO.UTF-8") == fao && std::string(LanguageCode(fao)) == "FAO");
    CHECK(std::string(LanguageDisplayName(fao)) == "F\xC3\xB8royskt");
    const auto available = AvailableLanguages();
    // (English and the mod; Japanese / Korean menus come along when the port's CJK fonts are there)
    CHECK(!available.empty() && available.front() == kLanguageEnglish && available.back() == fao &&
          std::find(available.begin(), available.end(), int(kLanguageGerman)) == available.end());
    CHECK(PickLanguage(0, fao, available) == fao && PickLanguage(0, kLanguageGerman, available) == kLanguageEnglish);
    LocationCleanup();
    CHECK(SetupLanguage(fao) && LocationCurrLanguage() == fao);
    CHECK(LocationToUtf8(LocationGetString(0x10)) == "Sp\xC3\xA6l" && LocationToUtf8(LocationGetString(0x11)) == "Quit");
    CHECK(LocationLanguageMovie("attract1.pss") == "Languages/Faroese/Movies/ATTRACT1.PSS");
    // speech: only while the language is active
    uint8_t key[32];
    Key(9, key);
    assets::SoundPcm snd;
    CHECK(assets::AssetLanguage() == "FAO" && assets::FindSoundOverride(key, &snd) && snd.pcm.size() == 4);
    LocationSwitchLanguage(kLanguageEnglish);
    CHECK(assets::AssetLanguage() == "ENG" && !assets::FindSoundOverride(key, &snd));
    CHECK(LocationToUtf8(LocationGetString(0x10)) == "Play" && LocationLanguageMovie("ATTRACT1.PSS").empty());
    LocationCleanup();
    assets::Unmount();
    MMI::SetBOLTPath({});
    LocationRescanLanguages();
}

int main(int argc, char** argv) {
    const fs::path tmp = fs::temp_directory_path() /
                         ("fsw_asset_tool_tests_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    fs::create_directories(tmp);
    int rc = 0;
    if (argc > 1 && std::string(argv[1]) == "--data") {
        rc = TestData(tmp);
    } else {
        TestLng();
        TestConvert();
        TestRebuild(tmp);
        TestLanguages(tmp);
    }
    std::error_code ec;
    fs::remove_all(tmp, ec);
    if (rc == 77) {
        std::printf("SKIPPED: FSW_TEST_INSTALL is not set\n");
        return 77;
    }
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "ok", failures);
    return failures ? 1 : 0;
}
