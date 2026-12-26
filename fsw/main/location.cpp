#include "main/location.h"
#include "russian_lng.h"
#include "import/pc/files.h"
#include "import/pc/menu_text.h"

#include <cctype>
#include <cstdio>
#include <cstring>

#include <memory>
#include <string_view>
#include <vector>

#include "assets/languages.h"
#include "bolt/mmifile.h"
#include "interface/location_table.h"
#include "main/level.h"
#include "main/menu_text.h"
#include "main/settings.h"
#include "main/sharp_fonts.h"
#include "mmi/system.h"
#include "platform/iso9660.h"
#include "utility/direct_file.h"

namespace {
const char* const kLanguageNames[] = {"Error", "English", "Japanese", "German", "French",
                                        "Spanish", "Italian", "Korean", "Chinese", "Portuguese", "Russian"};  // 0x4f4cf8
int sCurrentLanguage = 0;  // 0x70dd68
int sTableLanguage = 0;    // the loaded table's (another one for a menu-only language)
CLocationStringTable sLocationStrings;   // 0x7121e8
CLocationStringTable sOverrideStrings;
fsw::pc::MenuText sMenuText;
fsw::pc::MenuText sBranded, sBrandedOverrides;
// A PC / Xbox install's level imported from a PS2 install (import/pc/files.h): the PS2 table of the same language,
// asked only for keys the install's table and the PC menu text lack (the level's own text: objectives, locator
// names, tips). Loaded while such a level is the current one.
CLocationStringTable sImportStrings;
std::vector<uint8_t> sImportData;

// Preserve the install's lookup keys, offsets and format placeholders. Only
// strings containing the service name need storage outside the loaded table.
// "FSW GameSpy" (the account wording) becomes plain "WarriorSpy" too.
void BrandService(std::u16string& text) {
    for (const std::u16string_view name : {std::u16string_view(u"fsw gamespy"), std::u16string_view(u"gamespy")}) {
        for (size_t i = 0; i + name.size() <= text.size(); ++i) {
            size_t j = 0;
            for (; j < name.size(); ++j) {
                char16_t c = text[i + j];
                if (c >= u'A' && c <= u'Z') c += u'a' - u'A';
                if (c != name[j]) break;
            }
            if (j == name.size()) text.replace(i, j, u"WarriorSpy");
        }
    }
}

void BrandTable(const CLocationStringTable& table, fsw::pc::MenuText& replacements) {
    replacements.clear();
    for (uint32_t i = 0; i < table.SearchCount(); ++i) {
        const auto entry = table.EntryAt(i);
        if (!entry.offset || entry.offset >= table.StringAreaSize()) continue;
        const auto limit = (table.StringAreaSize() - entry.offset) / 2;
        const auto* source = table.StringAt(entry.offset);
        size_t length = 0;
        while (length < limit && source[length]) ++length;
        if (length == limit) continue;
        std::u16string text(source, length);
        BrandService(text);
        if (text != source) replacements.emplace(entry.key, std::move(text));
    }
}

std::unique_ptr<uint8_t[]> sTextData;    // 0x70dd64
// Language packages: the table the package names as its fallback (keys its own table lacks), and whether the current
// language is a package's own (a new language: its table goes before the port's menu text, which is English then).
CLocationStringTable sFallbackStrings;
std::vector<uint8_t> sFallbackData;
bool sCustomLanguage = false;

struct PackEntry {
    int id = 0;
    fsw::assets::LanguagePack pack;
};
const PackEntry* PackOf(int language);
const std::vector<PackEntry>& Packs();

// A logical file of the install (a language package's table), read whole.
bool ReadInstallFile(const std::string& logical, std::vector<uint8_t>* out) {
    fsw::iso::ImageFile file;
    if (logical.empty() || !file.open(MMI::GetBOLTPath() / logical) || !file.size() || file.size() > (16u << 20))
        return false;
    out->resize(size_t(file.size()));
    return file.read(0, out->data(), out->size());
}

// FUN_0015c460: reads the whole file and sets the table up on it.
bool LoadTable(CLocationStringTable* table, CDirectFile* f) {
    const long size = f->GetSize();
    if (size <= 0) return false;
    std::unique_ptr<uint8_t[]> data(new uint8_t[size_t(size)]);
    if (f->Read(data.get(), uint32_t(size)) == size && table->SetupWithData(data.get(), uint32_t(size))) {
        sTextData = std::move(data);
        return true;
    }
    return false;
}
}  // namespace

const char* LocationGetLanguageName(int language) {
    if (const PackEntry* e = language >= kLanguageCustom ? PackOf(language) : nullptr) return e->pack.folder.c_str();
    if (language < 0 || language >= int(std::size(kLanguageNames))) return kLanguageNames[0];
    return kLanguageNames[language];
}

int LocationCurrLanguage() { return sCurrentLanguage; }
int LocationTableLanguage() { return sTableLanguage; }

bool LocationBreaksBefore(char16_t c, int language, int tableLanguage) {
    // The original tests the language and c > 0xff. The port can mix two languages' text (a menu-only language over
    // another table), so without Japanese menus only the CJK range counts.
    if (language != kLanguageJapanese && (tableLanguage != kLanguageJapanese || c < 0x2e80)) return false;
    if (c <= 0xff || (c >= 0x1100 && c <= 0x11ff) || (c >= 0x3130 && c <= 0x318f) || (c >= 0xac00 && c <= 0xd7a3)) return false;
    static constexpr std::u16string_view kNotAtLineStart = u"”　、。んゝン・ー！／：＞？＿～￣ぁぃぅぇぉっゃゅょァィゥェォッャュョ";
    static_assert(kNotAtLineStart.size() == 35);
    return kNotAtLineStart.find(c) == std::u16string_view::npos;
}

namespace {
struct LanguageInfo {
    int language;
    const char* code;    // fsw.ini
    const char* locale;  // ISO 639-1
    const char* name;    // its own name, UTF-8
};
// Menu order: English first, then the PS2 language menu's order, then the PC's Asian languages.
constexpr LanguageInfo kLanguages[] = {
    {kLanguageEnglish, "ENG", "en", "English"}, {kLanguageFrench, "FRE", "fr", "Fran\u00e7ais"},
    {kLanguageGerman, "GER", "de", "Deutsch"}, {kLanguageSpanish, "SPA", "es", "Espa\u00f1ol"},
    {kLanguageItalian, "ITA", "it", "Italiano"}, {kLanguageJapanese, "JPN", "ja", "\u65e5\u672c\u8a9e"},
    {kLanguageRussian, "RUS", "ru", "Русский"},
    {kLanguageKorean, "KOR", "ko", "\ud55c\uad6d\uc5b4"},
};
int BuiltinFromCode(const std::string& code) {
    std::string c;
    for (char ch : code) c += char(std::toupper(static_cast<unsigned char>(ch)));
    for (const auto& l : kLanguages)
        if (c == l.code) return l.language;
    return 0;
}

std::vector<PackEntry> sPacks;
std::filesystem::path sPacksRoot;
bool sPacksScanned = false;

const std::vector<PackEntry>& Packs() {
    const auto& root = MMI::GetBOLTPath();
    if (sPacksScanned && root == sPacksRoot) return sPacks;
    sPacksScanned = true;
    sPacksRoot = root;
    sPacks.clear();
    int next = kLanguageCustom;
    for (auto& pack : fsw::assets::ListLanguagePacks(root)) {
        PackEntry e;
        e.id = BuiltinFromCode(pack.code);
        if (!e.id) e.id = next++;
        e.pack = std::move(pack);
        MMI::BootLog("language package %s: %s (%d), text %s%s%s", e.pack.folder.c_str(), e.pack.code.c_str(), e.id,
                     e.pack.text.empty() ? "-" : e.pack.text.c_str(), e.pack.fallback.empty() ? "" : ", fallback ",
                     e.pack.fallback.c_str());
        sPacks.push_back(std::move(e));
    }
    return sPacks;
}

const PackEntry* PackOf(int language) {
    if (language <= 0) return nullptr;
    for (const auto& e : Packs())
        if (e.id == language) return &e;
    return nullptr;
}
}  // namespace

void LocationRescanLanguages() { sPacksScanned = false; }

int LanguageFromCode(const std::string& code) {
    if (const int builtin = BuiltinFromCode(code)) return builtin;
    std::string c;
    for (char ch : code) c += char(std::toupper(static_cast<unsigned char>(ch)));
    for (const auto& e : Packs())
        if (e.pack.code == c) return e.id;
    return 0;
}

const char* LanguageCode(int language) {
    for (const auto& l : kLanguages)
        if (l.language == language) return l.code;
    if (const PackEntry* e = PackOf(language)) return e->pack.code.c_str();
    return "";
}

const char* LanguageDisplayName(int language) {
    for (const auto& l : kLanguages)
        if (l.language == language) return l.name;
    if (const PackEntry* e = PackOf(language)) return e->pack.name.c_str();
    return LocationGetLanguageName(language);
}

int LanguageFromLocale(const std::string& locale) {
    if (locale.size() < 2) return 0;
    const char a = char(std::tolower(static_cast<unsigned char>(locale[0])));
    const char b = char(std::tolower(static_cast<unsigned char>(locale[1])));
    for (const auto& l : kLanguages)
        if (l.locale[0] == a && l.locale[1] == b) return l.language;
    for (const auto& e : Packs())  // a new language's package (its locale)
        if (e.pack.locale.size() >= 2 && e.pack.locale[0] == a && e.pack.locale[1] == b) return e.id;
    return 0;
}

bool LocationFontsCover(int language) {
    // The game's fonts hold one byte per character (Latin-1): the PC's Japanese / Korean tables need the port's
    // own fonts (the sharp fonts' glyph cache, main/sharp_fonts.h).
    if (language == kLanguageJapanese || language == kLanguageKorean || language == kLanguageRussian)
        return fsw::sharpfonts::CoversLanguage(language);
    return true;
}

namespace {
// QoL: an install without the language's table (Japanese / Korean on PS2 Europe, English on the PS2 Japan disc) still
// offers it for the menus: the port's menu text (main/menu_text.h) over the install's own table (BaseLanguage).
bool MenuOnlyLanguage(int language) {
    return language == kLanguageEnglish ||
           ((language == kLanguageJapanese || language == kLanguageKorean) && fsw::sharpfonts::CoversLanguage(language));
}

bool HasTable(int language) {
    if (const PackEntry* e = PackOf(language)) return !e->pack.text.empty() && e->pack.source("text") != "port";
    // (opened without CDirectFile: a language the disc does not have is no error)
    const std::string path = LanguageFilePath(language);
    MMI::MMIFILE file(0x8000);
    if (!(fsw::pc::installed() ? file.OpenNative(fsw::pc::filePath(path.c_str())) : file.Open(CDirectFilePath(path.c_str()).c_str(), "rb")))
        return false;
    uint32_t count = 0;
    return file.GetFileSize() >= 12 && file.Read(&count, 4) == 4 && count > 0;
}

// The table under a menu-only language: English, else the disc's own language.
int BaseLanguage() {
    for (const auto& l : kLanguages)
        if (HasTable(l.language)) return l.language;
    return kLanguageEnglish;
}
}  // namespace

std::vector<int> AvailableLanguages() {
    std::vector<int> result;
    if (const auto& packs = Packs(); !packs.empty()) {
        // the language packages: the built-in languages in menu order, then the new ones by folder
        for (const auto& l : kLanguages) {
            if (!LocationFontsCover(l.language)) continue;
            if (PackOf(l.language) || l.language == kLanguageRussian || MenuOnlyLanguage(l.language))
                result.push_back(l.language);
        }
        for (const auto& e : packs)
            if (e.id >= kLanguageCustom) result.push_back(e.id);
        return result;
    }
    for (const auto& l : kLanguages) {
        if (!LocationFontsCover(l.language)) continue;
        if (l.language == kLanguageRussian) {
            result.push_back(l.language);
            continue;
        }
        if (HasTable(l.language) || MenuOnlyLanguage(l.language)) result.push_back(l.language);
    }
    return result;
}

int PickLanguage(int wanted, int system, const std::vector<int>& available) {
    auto has = [&](int language) {
        for (int a : available)
            if (a == language) return language != 0;
        return false;
    };
    if (has(wanted)) return wanted;
    if (has(system)) return system;
    if (has(kLanguageEnglish) || available.empty()) return kLanguageEnglish;
    return available.front();
}

bool LocationSwitchLanguage(int language) {
    LocationCleanup();
    if (SetupLanguage(language)) return true;
    return SetupLanguage(kLanguageEnglish);
}

std::string CDirectFilePath(const char* path) {
    // _splitpath: drive (up to ':'), folder (up to the last separator, inclusive), name, extension (from the last '.')
    const char* p = path;
    if (std::strlen(p) >= 2 && p[1] == ':') p += 2;
    const char* base = p;
    for (const char* q = p; *q; ++q)
        if (*q == '/' || *q == '\\') base = q + 1;
    std::string dir(p, base);
    const char* dot = std::strrchr(base, '.');
    std::string name = dot ? std::string(base, dot) : std::string(base);
    const std::string ext = dot ? std::string(dot) : std::string();
    const std::string full = name;
    if (name.find("training") != std::string::npos) name = "train" + (full.size() > 8 ? full.substr(8) : std::string());
    if (name.find("Chapter") != std::string::npos) name = "chap" + (full.size() > 7 ? full.substr(7) : std::string());
    if (full.find("Epilogue") != std::string::npos) name = "DL" + (full.size() > 8 ? full.substr(8) : std::string());
    std::string folder = dir.empty() ? std::string() : dir.substr(1);
    if (folder.size() > 8) folder.resize(8);
    if (name.size() > 8) name.resize(8);
    return folder + "\\" + name + ext;
}

std::string LanguageFilePath(int language) {
    char path[256];
    std::snprintf(path, sizeof path, "d:\\Language\\Text_%s.lng", LocationGetLanguageName(language));
    return path;
}

namespace {
void SetupImportTable(int language) {
    sImportStrings.Clear();
    sImportData.clear();
    const LoadedLevel* level = CurrentLevel();
    if (!fsw::pc::installed() || !level || level->pak.Pc() || level->path.empty()) return;
    // the PS2 disc's name of the table (CDirectFilePath: LANGUAGE/TEXT_ENG.LNG), under the import's folder
    // (the import has its disc's languages only: English for another one, else the Asian disc's own)
    fsw::iso::ImageFile file;
    bool open = false;
    for (int l : {language, int(kLanguageEnglish), int(kLanguageJapanese), int(kLanguageKorean)})
        if (!open) open = file.open(fsw::pc::ps2Path(CDirectFilePath(LanguageFilePath(l).c_str()))) && file.size();
    if (!open || file.size() > (16u << 20)) return;
    sImportData.resize(size_t(file.size()));
    if (!file.read(0, sImportData.data(), sImportData.size()) ||
        !sImportStrings.SetupWithData(sImportData.data(), uint32_t(sImportData.size()))) {
        sImportStrings.Clear();
        sImportData.clear();
        return;
    }
    MMI::BootLog("SetupLanguage: %u strings of the imported PS2 table for %s", sImportStrings.Count(), level->path.c_str());
}
}  // namespace

namespace {
// SetupLanguage's steps after the table is loaded (the port's menu text, branding, the PS2 import table).
void LanguageLoaded(int language) {
    if (fsw::pc::installed()) {
        const auto* missions = CUIMissionDataManager::Get();
        sMenuText = fsw::pc::menuText(sLocationStrings, language, missions->GetMissionCRCFromShortName("DL1") != 0);
    }
    SetupImportTable(language);
    BrandTable(sLocationStrings, sBranded);
    for (auto& [key, text] : sMenuText) BrandService(text);
    fsw::menutext::Setup(sCustomLanguage ? int(kLanguageEnglish) : language);
    sCurrentLanguage = sTableLanguage = language;
    fsw::assets::SetAssetLanguage(LanguageCode(language));
    fsw::sharpfonts::LanguageChanged();
}

int LanguageByName(const std::string& name) {
    if (const int id = LanguageFromCode(name)) return id;
    for (int i = 1; i < int(std::size(kLanguageNames)); ++i)
        if (fsw::iso::normalizePath(name) == fsw::iso::normalizePath(kLanguageNames[i])) return i;
    for (const auto& e : Packs())
        if (fsw::iso::normalizePath(e.pack.folder) == fsw::iso::normalizePath(name)) return e.id;
    return 0;
}

// A language package's table (and its fallback's): true when the package names a table that loads.
bool SetupPackLanguage(int language, const PackEntry& e, int* size) {
    std::vector<uint8_t> data;
    const PackEntry* fallback = nullptr;
    if (!e.pack.fallback.empty()) {
        const int f = LanguageByName(e.pack.fallback);
        if (f && f != language) fallback = PackOf(f);
    }
    std::string textPath = e.pack.text;
    if (textPath.empty() && fallback) textPath = fallback->pack.text;  // (a speech-only package)
    if (!ReadInstallFile(textPath, &data)) {
        MMI::BootLog("SetupLanguage(%d %s): the package's table %s cannot be read", language, e.pack.folder.c_str(),
                     textPath.c_str());
        return false;
    }
    std::unique_ptr<uint8_t[]> owned(new uint8_t[data.size()]);
    std::memcpy(owned.get(), data.data(), data.size());
    if (!sLocationStrings.SetupWithData(owned.get(), uint32_t(data.size()))) {
        LocationCleanup();
        return false;
    }
    sTextData = std::move(owned);
    if (size) *size = int(data.size());
    if (fallback && fallback->pack.text != textPath && ReadInstallFile(fallback->pack.text, &sFallbackData) &&
        !sFallbackStrings.SetupWithData(sFallbackData.data(), uint32_t(sFallbackData.size()))) {
        sFallbackStrings.Clear();
        sFallbackData.clear();
    }
    sCustomLanguage = language >= kLanguageCustom;
    MMI::BootLog("SetupLanguage(%d %s): package %s, %s, %zu bytes, %u strings%s%s", language,
                 LocationGetLanguageName(language), e.pack.folder.c_str(), textPath.c_str(), data.size(),
                 sLocationStrings.Count(), fallback ? ", fallback " : "", fallback ? fallback->pack.folder.c_str() : "");
    LanguageLoaded(language);
    return true;
}
}  // namespace

bool SetupLanguage(int language, int* size) {
    if (const PackEntry* e = PackOf(language)) {
        if (SetupPackLanguage(language, *e, size)) return true;
        if (language >= kLanguageCustom) return false;
    }
    if (language == kLanguageRussian) {
        if (!sLocationStrings.SetupWithData(russian_lng, sizeof russian_lng)) return false;
        if (size) *size = sizeof russian_lng;
        LanguageLoaded(language);
        return true;
    }
    const std::string game = LanguageFilePath(language);
    CDirectFile file(game.c_str(), !MenuOnlyLanguage(language) || HasTable(language));
    const long bytes = file.IsOpen() ? file.GetSize() : 0;
    if (bytes > 0 && LoadTable(&sLocationStrings, &file)) {
        if (size) *size = int(bytes);
        MMI::BootLog("SetupLanguage(%d %s): %s -> %s, %ld bytes, %u strings", language, LocationGetLanguageName(language),
                     game.c_str(), (fsw::pc::installed() ? fsw::pc::filePath(game) :
                         MMI::MakePlatformFilePath(CDirectFilePath(game.c_str()).c_str())).generic_string().c_str(),
                     bytes, sLocationStrings.Count());
        LanguageLoaded(language);
        return true;
    }
    if (bytes > 0) LocationCleanup();  // (the table refused the data)
    const int base = bytes <= 0 && MenuOnlyLanguage(language) ? BaseLanguage() : language;
    if (base != language && SetupLanguage(base, size)) {
        fsw::menutext::Setup(language);
        sCurrentLanguage = language;
        sTableLanguage = base;
        fsw::assets::SetAssetLanguage(LanguageCode(language));
        fsw::sharpfonts::LanguageChanged();
        MMI::BootLog("SetupLanguage(%d %s): no table; the menus' text over %s", language,
                     LocationGetLanguageName(language), LocationGetLanguageName(base));
        return true;
    }
    MMI::BootLog("SetupLanguage(%d %s): cannot load [%s] (the original stops with CDirectStream::FatalError)", language,
                 LocationGetLanguageName(language), CDirectFilePath(game.c_str()).c_str());
    return false;
}

std::vector<uint8_t> LocationLanguageFont(int language) {
    std::vector<uint8_t> data;
    if (const PackEntry* e = PackOf(language); e && !e->pack.font.empty() && ReadInstallFile(e->pack.font, &data)) return data;
    // LoadAsianFont 0x16bec8: "Language\\Japanese.fon"; the Xbox's "D:\\Language\\Japanese.font"
    if (language != kLanguageJapanese && language != kLanguageKorean) return data;
    const std::string path = std::string("d:\\Language\\") + LocationGetLanguageName(language) + (fsw::pc::installed() ? ".font" : ".fon");
    CDirectFile file(path.c_str(), true);
    const long size = file.IsOpen() ? file.GetSize() : 0;
    data.resize(size_t(size));
    if (file.Read(data.data(), uint32_t(size)) != size) data.clear();
    return data;
}

bool LocationSetup() {
    const int chosen = CSettings::Get()->language;
    if (chosen != 0 && SetupLanguage(chosen)) return true;
    // (the original calls FUN_0015c418(1, 1) here, a pure "is language 1 in region set 1" table check whose result it
    // drops)
    return SetupLanguage(kLanguageEnglish);
}

void LocationCleanup() {
    fsw::menutext::Clear();
    sFallbackStrings.Clear();
    sFallbackData.clear();
    sCustomLanguage = false;
    sMenuText.clear();
    sImportStrings.Clear();
    sImportData.clear();
    sBranded.clear();
    sLocationStrings.Clear();
    sTextData.reset();
}

void LocationOverridesSetup(const uint8_t* data, uint32_t size) {
    sOverrideStrings.Clear();
    if (data) sOverrideStrings.SetupWithData(data, size);
    BrandTable(sOverrideStrings, sBrandedOverrides);
}

const char16_t* LocationGetString(uint32_t key) {
    bool found;
    const char16_t* s = sOverrideStrings.Find(key, &found);
    if (found) {
        const auto it = sBrandedOverrides.find(key);
        return it == sBrandedOverrides.end() ? s : it->second.c_str();
    }
    // a new language (a mod's package): its own table first, over the port's (English) menu text
    if (sCustomLanguage) {
        s = sLocationStrings.Find(key, &found);
        if (found) return s;
    }
    // The port's menu text (QoL: the same menus on every install, main/menu_text.h)
    if (const char16_t* text = fsw::menutext::Find(key)) return text;
    if (const auto it = sBranded.find(key); it != sBranded.end()) return it->second.c_str();
    s = sLocationStrings.Find(key, &found);
    if (!found) {
        const auto it = sMenuText.find(key);
        if (it != sMenuText.end()) return it->second.c_str();
        if (const char16_t* imported = sImportStrings.Find(key, &found); found) return imported;
        if (const char16_t* fallback = sFallbackStrings.Find(key, &found); found) return fallback;
    }
    return s;
}

bool LocationStringExitsts(uint32_t key) {
    return sOverrideStrings.CLocationHash::Find(key) != 0 || sLocationStrings.CLocationHash::Find(key) != 0 ||
           sImportStrings.CLocationHash::Find(key) != 0 || sFallbackStrings.CLocationHash::Find(key) != 0 ||
           sMenuText.contains(key) || fsw::menutext::Has(key);
}

bool LocationFormatStringArray(char16_t* dst, uint32_t dstLen, const char16_t* fmt, const char16_t* const* args,
                               uint32_t n) {
    if (!dst || dstLen == 0) return false;
    *dst = 0;
    if (!fmt || !args) return false;
    char16_t* const end = dst + dstLen;
    if (n > 9) n = 9;
    char16_t c = *fmt;
    for (;;) {
        if (c == 0) {
            *dst = 0;
            return true;
        }
        if (c != u'%') {
            *dst++ = c;
            ++fmt;
        } else {
            const char16_t a = fmt[1];
            if (a == 0) {
                *dst = 0;
                return false;
            }
            if (a == u'%' || uint16_t(a - u'1') > 8) {
                *dst++ = a;  // "%%" -> '%'; '%' before anything but 1..9 is dropped
                fmt += 2;
            } else {
                fmt += 2;
                const uint32_t idx = uint32_t(a - u'1');
                const char16_t* s = idx < n ? args[idx] : nullptr;
                if (s && *s) {
                    *dst = *s;
                    for (;;) {
                        ++dst;
                        ++s;
                        if (dst >= end) {
                            end[-1] = 0;
                            return false;
                        }
                        if (*s == 0) break;
                        *dst = *s;
                    }
                }
            }
        }
        if (dst >= end) {
            end[-1] = 0;
            return false;
        }
        c = *fmt;
    }
}

void LocationLoadSettingsLanguage(int settingsLanguage) {
    if (settingsLanguage != kLanguageEnglish) {
        LocationCleanup();
        // A saved European language may be absent after switching discs.
        if (!SetupLanguage(settingsLanguage)) SetupLanguage(kLanguageEnglish);
    }
}

std::string LocationLanguageMovie(const char* movieName) {
    const PackEntry* e = PackOf(sCurrentLanguage);
    return e && movieName ? e->pack.movie(movieName) : std::string();
}
