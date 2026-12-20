// See languages.h.
#include "assets/languages.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <mutex>

#include "assets/vfs.h"
#include "platform/iso9660.h"
#include "platform/settings_ini.h"
#include "platform/sha256.h"

namespace fsw::assets {

namespace {
std::string upper(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}
std::string lowerAscii(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
}  // namespace

std::string LanguagePack::source(std::string_view part) const {
    for (const auto& [k, v] : sources)
        if (ini::equalNoCase(k, part)) return v;
    return {};
}

std::string LanguagePack::movie(std::string_view name) const {
    const std::string key = upper(name);
    for (const auto& [k, v] : movies)
        if (k == key) return v;
    return {};
}

bool ParseLanguagePack(std::string_view folder, std::string_view text, LanguagePack* out) {
    const ini::Document doc = ini::parse(text);
    LanguagePack p;
    p.folder = std::string(folder);
    auto get = [&](const char* key) {
        const std::string* v = doc.find("language", key);
        return v ? *v : std::string();
    };
    p.name = get("name");
    p.code = upper(get("code"));
    p.locale = lowerAscii(get("locale"));
    p.text = get("text");
    p.font = get("font");
    p.fallback = get("fallback");
    if (p.name.empty()) p.name = p.folder;
    if (const ini::Section* s = doc.section("movies"))
        for (const auto& e : s->entries)
            if (!e.value.empty()) p.movies.emplace_back(upper(e.key), e.value);
    if (const ini::Section* s = doc.section("sources"))
        for (const auto& e : s->entries) p.sources.emplace_back(lowerAscii(e.key), e.value);
    // a code of letters / digits only (it is an fsw.ini value and part of the speech keys)
    if (p.code.empty() || p.code.size() > 16) return false;
    for (char c : p.code)
        if (!std::isalnum(static_cast<unsigned char>(c))) return false;
    if (p.text.empty() && p.fallback.empty()) return false;
    *out = std::move(p);
    return true;
}

std::string SerializeLanguagePack(const LanguagePack& p) {
    ini::Writer w;
    w.comment("A language package of Full Spectrum Warrior (notes/ASSETS.md section 9).");
    w.section("language");
    w.value("name", p.name);
    w.value("code", p.code);
    if (!p.locale.empty()) w.value("locale", p.locale);
    if (!p.text.empty()) w.value("text", p.text);
    if (!p.font.empty()) w.value("font", p.font);
    if (!p.fallback.empty()) w.value("fallback", p.fallback);
    if (!p.movies.empty()) {
        w.section("movies");
        for (const auto& [k, v] : p.movies) w.value(k, v);
    }
    if (!p.sources.empty()) {
        w.section("sources");
        for (const auto& [k, v] : p.sources) w.value(k, v);
    }
    return w.str();
}

std::string LanguageInfoPath(std::string_view folder) {
    return std::string(kLanguagesDir) + "/" + std::string(folder) + "/" + kLanguageInfoName;
}

std::string LanguagePackGroup(std::string_view folder) { return "lang-" + lowerAscii(folder); }

std::vector<LanguagePack> ListLanguagePacks(const std::filesystem::path& root) {
    std::vector<LanguagePack> out;
    if (root.empty()) return out;
    std::vector<std::string> folders = List(root / kLanguagesDir);
    std::sort(folders.begin(), folders.end(), [](const std::string& a, const std::string& b) {
        return lowerAscii(a) < lowerAscii(b);
    });
    for (const std::string& folder : folders) {
        iso::ImageFile f;
        if (!f.open(root / kLanguagesDir / folder / kLanguageInfoName) || !f.size() || f.size() > (1u << 20)) continue;
        std::string text(size_t(f.size()), '\0');
        if (!f.read(0, text.data(), text.size())) continue;
        LanguagePack p;
        if (!ParseLanguagePack(folder, text, &p)) continue;
        bool dup = false;  // (two folders with one code: the first)
        for (const auto& q : out) dup |= q.code == p.code;
        if (!dup) out.push_back(std::move(p));
    }
    return out;
}

void LanguageSoundKey(std::string_view code, const uint8_t key[32], uint8_t out[32]) {
    Sha256 h;
    h.update("FSWLANG1", 9);  // with its NUL
    const std::string c = upper(code);
    h.update(c.data(), c.size());
    h.update("", 1);
    h.update(key, 32);
    h.digest(out);
}

namespace {
std::mutex gLanguageMutex;
std::string gLanguage;
}  // namespace

void SetAssetLanguage(std::string_view code) {
    std::lock_guard lock(gLanguageMutex);
    gLanguage = upper(code);
}

std::string AssetLanguage() {
    std::lock_guard lock(gLanguageMutex);
    return gLanguage;
}

}  // namespace fsw::assets
