// See languages.h.
#include "languages.h"
#include "russian_lng.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <set>

#include "platform/fs_util.h"
#include "platform/iso9660.h"
#include "platform/settings_ini.h"
#include "upgrade.h"

namespace fsw::install {
namespace {
std::string lowerStr(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}
constexpr KnownLanguage kKnown[] = {
    {"English", "ENG", "en", "English"},         {"French", "FRE", "fr", "Français"},
    {"German", "GER", "de", "Deutsch"},          {"Italian", "ITA", "it", "Italiano"},
    {"Spanish", "SPA", "es", "Español"},    {"Japanese", "JPN", "ja", "日本語"},
    {"Korean", "KOR", "ko", "한국어"}, {"Russian", "RUS", "ru", "Русский"},
};
// table / font stem -> language folder
const KnownLanguage* fromStem(std::string_view stem) {
    static const std::pair<const char*, const char*> kStems[] = {
        {"eng", "English"}, {"english", "English"}, {"fre", "French"},    {"french", "French"},
        {"ger", "German"},  {"german", "German"},   {"ita", "Italian"},   {"italian", "Italian"},
        {"spa", "Spanish"}, {"spanish", "Spanish"}, {"japanese", "Japanese"}, {"korean", "Korean"},
        {"jap", "Japanese"}, {"kor", "Korean"},  // the PS2 discs' 8.3 names (TEXT_JAP.LNG)
    };
    for (const auto& [s, folder] : kStems)
        if (stem == s) return knownLanguage(folder);
    return nullptr;
}
std::string upperStr(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = char(std::toupper(static_cast<unsigned char>(c)));
    return out;
}
// Reads a logical file of an install / release folder: its packages first, else the plain file.
bool readLogical(const fs::path& dir, const assets::Library* lib, const std::string& path, std::vector<char>* out) {
    if (lib)
        if (auto index = lib->find(path)) {
            auto f = lib->open(*index);
            out->resize(size_t(f->size()));
            return f->read(0, out->data(), out->size());
        }
    std::ifstream in(dir / path, std::ios::binary);
    if (!in) return false;
    out->assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    return !in.bad();
}
std::shared_ptr<assets::Library> loadPackages(const fs::path& dest) {
    std::error_code ec;
    if (!fs::is_regular_file(dest / assets::kFolder / assets::kIndexName, ec)) return nullptr;
    return assets::Library::Load(dest / assets::kFolder, assets::kIndexName);
}
}  // namespace

std::span<const uint8_t> russianTable() { return russian_lng; }

std::vector<assets::Source> languageSources(const assets::LanguagePack& pack) {
    std::vector<assets::Source> sources;
    const auto group = assets::LanguagePackGroup(pack.folder);
    if (pack.text == kRussianTable && pack.source("text") == "port") {
        const auto bytes = russianTable();
        sources.push_back(assets::BytesSource({bytes.begin(), bytes.end()}, pack.text, group));
    }
    const auto text = assets::SerializeLanguagePack(pack);
    sources.push_back(assets::BytesSource({text.begin(), text.end()}, assets::LanguageInfoPath(pack.folder), group));
    for (auto& source : sources) source.flags = assets::kDerived;
    return sources;
}

std::span<const KnownLanguage> knownLanguages() { return kKnown; }

const KnownLanguage* knownLanguage(std::string_view key) {
    for (const auto& k : kKnown)
        if (ini::equalNoCase(key, k.folder) || ini::equalNoCase(key, k.code)) return &k;
    return nullptr;
}

std::vector<ReleaseLanguage> releaseLanguages(const Manifest& m) {
    std::vector<ReleaseLanguage> out;
    auto entry = [&](const KnownLanguage* k) -> ReleaseLanguage& {
        for (auto& l : out)
            if (l.folder == k->folder) return l;
        out.push_back({k->folder, {}, {}, {}});
        return out.back();
    };
    // tables: English first, then the others; a copy of an earlier table (the Xbox USA disc's four English tables) and
    // a placeholder are none
    std::vector<const ManifestFile*> tables;
    for (const ManifestFile& f : m.files) {
        const std::string p = lowerStr(f.path);
        if (p.ends_with(".lng") && p.find("text_") != std::string::npos && f.size >= 1024) tables.push_back(&f);
    }
    auto stemOf = [](const ManifestFile* f) {
        const std::string p = lowerStr(f->path);
        const size_t at = p.rfind("text_") + 5;
        return p.substr(at, p.size() - at - 4);
    };
    std::stable_sort(tables.begin(), tables.end(), [&](auto* a, auto* b) {
        const auto* ka = fromStem(stemOf(a));
        const auto* kb = fromStem(stemOf(b));
        return (ka && std::string_view(ka->folder) == "English") > (kb && std::string_view(kb->folder) == "English");
    });
    std::set<std::string> seen;
    for (const ManifestFile* f : tables)
        if (const KnownLanguage* k = fromStem(stemOf(f)); k && seen.insert(f->sha256).second) entry(k).text = f->path;
    for (const ManifestFile& f : m.files) {
        const std::string p = lowerStr(f.path);
        if (p.starts_with("language/") && (p.ends_with(".font") || p.ends_with(".fon"))) {
            const KnownLanguage* k = fromStem(p.substr(9, p.rfind('.') - 9));
            for (auto& l : out)
                if (k && l.folder == k->folder) l.font = f.path;
        }
    }
    // the PS2 attract loop per language (CVideoObject::Load: ATTRACT1.PSS with the language's letter); only a disc
    // with more than one of them has per-language movies
    std::vector<std::pair<const KnownLanguage*, std::string>> attract;
    for (const ManifestFile& f : m.files) {
        const std::string p = lowerStr(f.path);
        if (p.size() == std::string("video/attract1.pss").size() && p.starts_with("video/attract") && p.ends_with(".pss")) {
            const char letter = p[13];
            const char* folder = letter == '1' ? "English" : letter == 'f' ? "French" : letter == 'g' ? "German"
                               : letter == 'i' ? "Italian" : letter == 's' ? "Spanish" : nullptr;
            if (folder) attract.push_back({knownLanguage(folder), f.path});
        }
    }
    if (attract.size() > 1)
        for (const auto& [k, path] : attract)
            for (auto& l : out)
                if (l.folder == k->folder) l.movies.push_back({"ATTRACT1.PSS", path});
    return out;
}

std::string languageGroup(const Manifest& m, std::string_view path) {
    for (const auto& l : releaseLanguages(m)) {
        if (ini::equalNoCase(l.text, path) || (!l.font.empty() && ini::equalNoCase(l.font, path)))
            return assets::LanguagePackGroup(l.folder);
        for (const auto& [name, p] : l.movies)
            if (ini::equalNoCase(p, path)) return assets::LanguagePackGroup(l.folder);
    }
    return {};
}

std::vector<assets::LanguagePack> mergeLanguagePacks(const Manifest& primary, std::string_view primaryId,
                                                     const std::vector<assets::LanguagePack>& existing) {
    std::vector<assets::LanguagePack> out;
    auto findExisting = [&](const std::string& folder) -> const assets::LanguagePack* {
        for (const auto& e : existing)
            if (ini::equalNoCase(e.folder, folder)) return &e;
        return nullptr;
    };
    for (const auto& l : releaseLanguages(primary)) {
        const KnownLanguage* k = knownLanguage(l.folder);
        assets::LanguagePack p;
        p.folder = l.folder;
        p.name = k->name, p.code = k->code, p.locale = k->locale;
        p.text = l.text;
        p.font = l.font;
        p.movies = l.movies;
        p.sources = {{"text", std::string(primaryId)}, {"speech", std::string(primaryId)}};
        if (!l.movies.empty()) p.sources.push_back({"movies", std::string(primaryId)});
        if (const auto* e = findExisting(l.folder)) {
            for (const auto& [name, path] : e->movies)
                if (p.movie(name).empty()) p.movies.push_back({name, path});
            if (l.movies.empty() && !e->source("movies").empty()) p.sources.push_back({"movies", e->source("movies")});
        }
        out.push_back(std::move(p));
    }
    // The project supplies text only. The default sound banks and movies are English.
    if (!out.empty()) {
        const auto& k = *knownLanguage("RUS");
        assets::LanguagePack p;
        p.folder = k.folder;
        p.name = k.name;
        p.code = k.code;
        p.locale = k.locale;
        p.text = kRussianTable;
        p.fallback = "English";
        p.sources = {{"text", "port"}, {"speech", std::string(primaryId)}};
        out.push_back(std::move(p));
    }
    // the install's own languages the primary lacks (kept by an upgrade, mods built into the install)
    for (const auto& e : existing) {
        bool have = false;
        for (const auto& p : out) have |= ini::equalNoCase(p.folder, e.folder);
        if (!have) out.push_back(e);
    }
    return out;
}

InstallLanguages installLanguages(const fs::path& dest, const assets::Library* lib) {
    InstallLanguages r;
    std::set<std::string> seen;
    std::error_code ec;
    const fs::path root = dest / assets::kLanguagesDir;
    if (fs::is_directory(root, ec))
        for (auto it = fs::recursive_directory_iterator(root, ec); !ec && it != fs::recursive_directory_iterator();
             it.increment(ec))
            if (it->is_regular_file(ec) && !it->path().filename().string().ends_with(".part")) {
                std::string rel = pathToUtf8(fs::relative(it->path(), dest, ec));
                std::replace(rel.begin(), rel.end(), '\\', '/');
                if (seen.insert(lowerStr(rel)).second) r.loose.push_back(rel);
            }
    if (lib)
        for (size_t i = 0; i < lib->fileCount(); ++i) {
            const auto& info = lib->info(uint32_t(i));
            if (info.flags & assets::kInternal) continue;
            const std::string p = lowerStr(info.path);
            if (p.starts_with("languages/") && seen.insert(p).second) r.packaged.push_back(info.path);
        }
    // language.ini of each folder
    std::vector<std::string> inis;
    for (const auto* list : {&r.loose, &r.packaged})
        for (const auto& p : *list) {
            const auto parts = lowerStr(p);
            const size_t a = parts.find('/'), b = parts.find('/', a + 1);
            if (b != std::string::npos && parts.substr(b + 1) == lowerStr(assets::kLanguageInfoName)) inis.push_back(p);
        }
    std::sort(inis.begin(), inis.end());
    for (const auto& p : inis) {
        std::vector<char> text;
        if (!readLogical(dest, lib, p, &text)) continue;
        const size_t a = p.find('/'), b = p.find('/', a + 1);
        assets::LanguagePack pack;
        if (assets::ParseLanguagePack(p.substr(a + 1, b - a - 1), std::string_view(text.data(), text.size()), &pack))
            r.packs.push_back(std::move(pack));
    }
    return r;
}

std::vector<assets::LanguagePack> currentLanguages(const fs::path& dest) {
    const Manifest& m = installedManifest(dest);
    const Release* r = releaseOf(m);
    const auto lib = loadPackages(dest);
    const InstallLanguages have = installLanguages(dest, lib.get());
    return mergeLanguagePacks(m, r ? r->id : "", have.packs);
}

std::vector<assets::LanguagePack> playableLanguages(const fs::path& dest) {
    std::vector<assets::LanguagePack> out = currentLanguages(dest);
    std::error_code ec;
    if (!fs::is_regular_file(dest / assets::kFolder / assets::kOverrideIndexName, ec)) return out;
    const auto over = assets::Library::Load(dest / assets::kFolder, assets::kOverrideIndexName);
    if (!over) return out;
    for (auto& pack : installLanguages(dest / assets::kFolder, over.get()).packs) {
        auto same = std::find_if(out.begin(), out.end(), [&](const assets::LanguagePack& p) { return ini::equalNoCase(p.code, pack.code); });
        if (same != out.end()) *same = std::move(pack);
        else out.push_back(std::move(pack));
    }
    return out;
}

bool languagesLoose(const fs::path& dest) { return !installLanguages(dest, nullptr).loose.empty(); }

bool unpackLanguages(const fs::path& dest, std::string* error) {
    const auto lib = loadPackages(dest);
    if (!lib) return true;
    for (const auto& p : installLanguages(dest, lib.get()).packaged) {
        std::vector<char> bytes;
        std::error_code ec;
        if (fs::exists(dest / p, ec)) continue;
        if (!readLogical(dest, lib.get(), p, &bytes)) {
            if (error) *error = "The packages lack " + p + ".";
            return false;
        }
        fs::create_directories((dest / p).parent_path(), ec);
        std::ofstream out(dest / p, std::ios::binary);
        if (!out.write(bytes.data(), std::streamsize(bytes.size()))) {
            if (error) *error = "Cannot write " + (dest / p).string() + ".";
            return false;
        }
    }
    return true;
}

std::vector<LanguagePart> languagesToKeep(const std::vector<assets::LanguagePack>& have,
                                          const std::vector<assets::LanguagePack>& primary) {
    std::vector<LanguagePart> out;
    for (const auto& h : have) {
        const assets::LanguagePack* p = nullptr;
        for (const auto& q : primary)
            if (ini::equalNoCase(q.folder, h.folder)) p = &q;
        LanguagePart part;
        part.folder = h.folder;
        part.text = !p && !h.text.empty();
        if (part.text) part.textSource = h.source("text");
        for (const auto& [name, path] : h.movies)
            if (!p || p->movie(name).empty()) part.movies.push_back(name);
        if (!part.movies.empty()) part.movieSource = h.source("movies");
        if (part.text || !part.movies.empty()) out.push_back(std::move(part));
    }
    return out;
}

Status writeLanguageParts(const fs::path& from, const std::vector<assets::LanguagePack>& have,
                          const std::vector<LanguagePart>& parts, const fs::path& to, std::string* error) {
    const auto lib = loadPackages(from);
    auto fail = [&](std::string what) {
        if (error) *error = std::move(what);
        return Status::IoError;
    };
    std::error_code ec;
    // what `to` holds already (a language package kept earlier gets the new parts added)
    const auto toLib = loadPackages(to);
    const InstallLanguages already = installLanguages(to, toLib.get());
    for (const auto& part : parts) {
        const assets::LanguagePack* h = nullptr;
        for (const auto& q : have)
            if (ini::equalNoCase(q.folder, part.folder)) h = &q;
        if (!h) continue;
        const std::string dir = std::string(assets::kLanguagesDir) + "/" + h->folder;
        fs::create_directories(to / dir, ec);
        assets::LanguagePack kept;
        kept.folder = h->folder, kept.name = h->name, kept.code = h->code, kept.locale = h->locale;
        for (const auto& a : already.packs)
            if (ini::equalNoCase(a.folder, h->folder)) kept = a;
        auto copy = [&](const std::string& logical, const std::string& target) {
            std::vector<char> bytes;
            if (!readLogical(from, lib.get(), logical, &bytes)) return false;
            fs::create_directories((to / target).parent_path(), ec);
            std::ofstream out(to / target, std::ios::binary);
            return bool(out.write(bytes.data(), std::streamsize(bytes.size())));
        };
        if (part.text) {
            const std::string target = dir + "/Text.lng";
            if (!copy(h->text, target)) return fail("Cannot keep the " + h->folder + " text (" + h->text + ").");
            kept.text = target;
            kept.sources.push_back({"text", part.textSource});
            if (!h->font.empty()) {
                const std::string font = dir + "/Font" + lowerStr(h->font.substr(h->font.rfind('.')));
                if (!copy(h->font, font)) return fail("Cannot keep the " + h->folder + " font (" + h->font + ").");
                kept.font = font;
            }
            if (h->folder != "English") kept.fallback = "English";  // (keys of the new primary's menus and levels)
        } else if (kept.text.empty()) {
            kept.fallback = "English";
        }
        for (const auto& name : part.movies) {
            const std::string target = dir + "/Movies/" + upperStr(name);
            if (!copy(h->movie(name), target)) return fail("Cannot keep the " + h->folder + " movie " + name + ".");
            std::erase_if(kept.movies, [&](const auto& m) { return m.first == upperStr(name); });
            kept.movies.push_back({upperStr(name), target});
        }
        if (!part.movies.empty()) kept.sources.push_back({"movies", part.movieSource});
        if (!ini::writeFileAtomic(to / dir / assets::kLanguageInfoName, assets::SerializeLanguagePack(kept)))
            return fail("Cannot write " + (to / dir / assets::kLanguageInfoName).string() + ".");
    }
    return Status::Ok;
}

}  // namespace fsw::install
