#include "fswth/runtime/files.h"

#include <cerrno>
#include <cstring>
#include <fstream>
#include <map>
#include <optional>
#include <string>
#include <utility>

#include "engine/platform/file_writer.h"
#ifdef __vita__
#include "engine/platform/vita_platform.h"
#endif
#include "engine/platform/whole_file.h"
#include "fswth/import/ps2disc.h"

namespace fswth::files {

namespace fs = std::filesystem;

static fs::path dataFolder, userFolder;
static import::Ps2Disc disc;  // the data folder is an installed PS2 disc

void SetDataFolder(const fs::path &folder) {
    dataFolder = folder;
    disc.open(folder);
}

void SetUserFolder(const fs::path &folder) {
#ifdef __vita__
    fsw::vita::recoverSaves(folder);  // a file whose replacing was cut off has its old one beside it
#endif
    userFolder = folder;
}

const fs::path &DataFolder() {
    return dataFolder;
}

const fs::path &UserFolder() {
    return userFolder;
}

static char Lower(char c) {
    return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c;
}

static bool SameName(const std::string &a, const std::string &b) {
    if (a.size() != b.size())
        return false;
    for (size_t i = 0; i < a.size(); i++)
        if (Lower(a[i]) != Lower(b[i]))
            return false;
    return true;
}

static bool IsTemporary(const char *name) {
    return SameName(std::string(name).substr(0, 7), "Z:\\TEMP");
}

static bool IsUserFile(const char *name) {
    if (IsTemporary(name))
        return true;
    return name[0] && name[1] == ':' && std::string("UuTt").find(name[0]) != std::string::npos;
}

static uint32_t g_nBehind, g_nTogether, g_nGroups;  // Behinds that live and Togethers; the number of those that belong together
static bool g_bAlways;

static fsw::FileWriter &Writer() {
    static fsw::FileWriter &writer = *new fsw::FileWriter;  // the program's end doesn't destroy it: Settle
    return writer;
}

Together::Together() {
    if (!g_nTogether++)
        g_nGroups++;
}

Together::~Together() {
    g_nTogether--;
}

Behind::Behind() {
    g_nBehind++;
}

Behind::~Behind() {
    g_nBehind--;
}

void WriteBehind(bool bAlways) {
    g_bAlways = bAlways;
}

static bool IsBehind() {
    return g_nBehind || g_bAlways;
}

// What the game knows of the user's files since it last asked for them or wrote them. On the Vita who writes behind gets his
// answers from here: each question to its card takes milliseconds, and far longer while it is written to. No other program runs
// beside the game there, and what may have happened while the system's pages were open is asked for anew. Everywhere else the
// system has the answers at hand, and somebody else can change the files (a second game, the launcher): there the disk is asked.
#ifdef __vita__
static bool g_bKeepsKnown = true;
#else
static bool g_bKeepsKnown = false;
#endif

void KeepKnown(bool bKeeps) {
    g_bKeepsKnown = bKeeps;
}

bool KeepsKnown() {
    return g_bKeepsKnown;
}

struct Known {
    fs::path path;
    bool there = false;
    std::optional<std::vector<unsigned char>> data;  // of the small ones
};
static constexpr size_t SMALL = 0x10000;
static std::map<std::string, Known> g_Known;  // by the name in small letters

static std::string KeyOf(const char *name) {
    std::string key = name;
    for (char &c : key)
        c = c == '/' ? '\\' : Lower(c);
    return key;
}

static const Known *GetKnown(const char *name) {
    if (!g_bKeepsKnown || !IsBehind() || !IsUserFile(name) || IsTemporary(name))
        return nullptr;
#ifdef __vita__
    static unsigned returns;
    if (std::exchange(returns, fsw::vita::returns) != fsw::vita::returns) {
        g_Known.clear();
        return nullptr;
    }
#endif
    const auto known = g_Known.find(KeyOf(name));
    return known == g_Known.end() ? nullptr : &known->second;
}

static void Remember(const char *name, const fs::path &path, bool there, const std::vector<unsigned char> *data = nullptr) {
    if (!g_bKeepsKnown || !IsUserFile(name) || IsTemporary(name))
        return;
    Known &known = g_Known[KeyOf(name)] = {path, there, {}};
    if (data && data->size() <= SMALL)
        known.data = *data;
}

// A file, or all in a folder
static void Forget(const char *name) {
    const std::string key = KeyOf(name);
    std::erase_if(g_Known, [&](const auto &known) { return known.first.starts_with(key); });
}

void Settle() {
    Writer().Wait();
    g_Known.clear();
}

bool TakeFailure(fs::path &file, std::vector<unsigned char> &data) {
    fsw::FileWriter::File failed;
    if (!Writer().TakeFailure(failed))
        return false;
    g_Known.clear();
    file = std::move(failed.path);
    data = std::move(failed.data);
    return true;
}

// The name as the disc has it, or nullptr when it is not looked for there
static const char *DiscName(const char *name) {
    if (!disc || IsUserFile(name))
        return nullptr;
    return name[0] && name[1] == ':' ? name + 2 : name;
}

// `pSure`: becomes false if a folder on the way couldn't be read, where the name may stand in other letters
static fs::path Find(const char *name, bool *pSure = nullptr) {
    if (const char *onDisc = DiscName(name))
        if (fs::path path = disc.path(onDisc); !path.empty())
            return path;
    if (const Known *known = GetKnown(name))
        return known->path;
    fs::path path = IsUserFile(name) ? userFolder : dataFolder;
    if (name[0] && name[1] == ':')
        name += 2;
    std::string part;
    for (;; name++) {
        if (*name && *name != '\\' && *name != '/') {
            part += *name;
            continue;
        }
        if (part == "..")
            part.clear();  // nothing leaves the folder
        if (!part.empty()) {
            std::error_code ec;
            fs::path next = path / fsw::pathFromUtf8(part);
            if (!fs::exists(next, ec)) {
                fs::directory_iterator entry(path, ec);
                for (; !ec && entry != fs::directory_iterator(); entry.increment(ec))
                    if (SameName(fsw::pathToUtf8(entry->path().filename()), part)) {
                        next = entry->path();
                        break;
                    }
                if (pSure && ec && ec != std::errc::no_such_file_or_directory && ec != std::errc::not_a_directory)
                    *pSure = false;
            }
            path = next;
            part.clear();
        }
        if (!*name)
            return path;
    }
}

fs::path Resolve(const char *name) {
    if (IsUserFile(name) && !IsTemporary(name)) {
        Writer().Wait();
        Forget(name);
    }
    return Find(name);
}

std::FILE *Open(const char *name) {
    const char *onDisc = DiscName(name);
    std::vector<unsigned char> data;
    const fs::path path = onDisc ? disc.path(onDisc) : fs::path();
    if (onDisc && (path.empty() || SameName(path.extension().string(), ".cin")) && disc.read(onDisc, data)) {
        // out of the archive, or a file that is read otherwise than it lies there; it is gone when it is closed
#ifdef _WIN32
        std::FILE *file = _wfopen((userFolder / "unpacked.tmp").c_str(), L"w+bTD");
#else
        std::FILE *file = std::tmpfile();
        if (!file) {  // an Android app has no folder of the system's for it
            const fs::path here = userFolder / "unpacked.tmp";
            file = std::fopen(here.c_str(), "w+b");
            std::error_code ec;
            fs::remove(here, ec);
        }
#endif
        if (file && (std::fwrite(data.data(), 1, data.size(), file) != data.size() || std::fseek(file, 0, SEEK_SET))) {
            std::fclose(file);
            return nullptr;
        }
        return file;
    }
#ifdef _WIN32
    return _wfopen(Resolve(name).c_str(), L"rb");
#else
    return std::fopen(Resolve(name).c_str(), "rb");
#endif
}

std::unique_ptr<fsw::media::Movie> OpenDiscMovie(const char *name, bool clean, char language) {
    const char *onDisc = DiscName(name);
    if (!disc && SameName(fs::path(Resolve(name)).filename().string(), "Attract3.bik"))
        return import::OpenPs2Attract(dataFolder, language);
    return onDisc ? disc.film(onDisc, clean, language) : nullptr;
}

bool IsPs2() {
    std::error_code ec;
    return disc || fs::is_directory(dataFolder / "BOLT", ec);
}

bool IsPs2Attract(const char *name) {
    const std::string file = fs::path(Resolve(name)).filename().string();
    return SameName(file, "Attract3.bik") || (IsPs2() && SameName(file.substr(0, 7), "Attract"));
}

std::vector<int> GetAttractFilms() {
    if (disc)
        return {3};
    std::vector<int> films;
    for (const int film : {1, 2}) {
        const std::string name = "D:\\Video\\Attract" + std::to_string(film) + ".bik";
#ifdef __vita__
        const bool there = HasPreparedMovie(name.c_str());
#else
        const bool there = Exists(name.c_str());
#endif
        if (there)
            films.push_back(film);
    }
    if (import::OpenPs2Attract(dataFolder, '1'))
        films.push_back(3);
    return films;
}

// What becomes of a user's file that is still being written; Unknown: it is as on the disk
static fsw::FileWriter::Will Ask(const char *name, const fs::path &path, std::vector<unsigned char> *data) {
    if (!IsUserFile(name) || IsTemporary(name))
        return fsw::FileWriter::Will::Unknown;
    if (IsBehind())
        return Writer().Find(path, data);
    Writer().Wait();
    return fsw::FileWriter::Will::Unknown;
}

static Found LookOnDisk(const char *name, const fs::path &path, bool bSure) {
    std::error_code ec;
    fs::file_type type = fs::status(path, ec).type();
#ifdef __vita__
    // One whose replacing broke off lies beside its place
    if (type == fs::file_type::not_found && IsUserFile(name) && !IsTemporary(name)) {
        const bool bBeside = fs::exists(fsw::vita::previous(path), ec);
        if (ec || (bBeside && !fsw::vita::recover(path)))
            return Found::Unknown;
        if (bBeside)
            type = fs::status(path, ec).type();
    }
#endif
    switch (type) {
    case fs::file_type::regular: return Found::Yes;
    case fs::file_type::none:
    case fs::file_type::unknown: return Found::Unknown;
    case fs::file_type::not_found: return bSure ? Found::No : Found::Unknown;
    default: return Found::No;  // a folder
    }
}

Found Look(const char *name) {
    if (const char *onDisc = DiscName(name); onDisc && disc.exists(onDisc))
        return Found::Yes;
    bool bSure = true;
    const fs::path path = Find(name, &bSure);
    if (const auto will = Ask(name, path, nullptr); will != fsw::FileWriter::Will::Unknown)
        return will == fsw::FileWriter::Will::BeThere ? Found::Yes : Found::No;
    if (const Known *known = GetKnown(name))
        return known->there ? Found::Yes : Found::No;
    const Found found = LookOnDisk(name, path, bSure);
    if (found != Found::Unknown)
        Remember(name, path, found == Found::Yes);
    return found;
}

bool Exists(const char *name) {
    return Look(name) == Found::Yes;
}

fsw::FileRead Load(const char *name, std::vector<unsigned char> &data) {
    using enum fsw::FileRead;
    if (const char *onDisc = DiscName(name); onDisc && disc.exists(onDisc))
        return disc.read(onDisc, data) ? Whole : Failed;
    bool bSure = true;
    const fs::path path = Find(name, &bSure);
    if (const auto will = Ask(name, path, &data); will != fsw::FileWriter::Will::Unknown)
        return will == fsw::FileWriter::Will::BeThere ? Whole : Missing;
    const Known *known = GetKnown(name);
    if (known && (known->data || !known->there)) {
        if (known->data)
            data = *known->data;
        return known->there ? Whole : Missing;
    }
    // The name of a user's file can be damaged and a folder's, and a folder can be opened too
    if (!known && IsUserFile(name) && !IsTemporary(name)) {
        const Found found = LookOnDisk(name, path, bSure);
        if (found == Found::No)
            Remember(name, path, false);
        if (found != Found::Yes)
            return found == Found::No ? Missing : Failed;
    }
    errno = 0;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in)
        return errno == ENOENT || errno == ENOTDIR ? Missing : Failed;
    data.resize(static_cast<size_t>(in.tellg()));
    in.seekg(0);
    in.read(reinterpret_cast<char *>(data.data()), static_cast<std::streamsize>(data.size()));
    if (!in) {  // it broke off in the middle
        data.clear();
        return Failed;
    }
    Remember(name, path, true, &data);
    return Whole;
}

bool Read(const char *name, std::vector<unsigned char> &data) {
    return Load(name, data) == fsw::FileRead::Whole;
}

bool ReadStart(const char *name, size_t bytes, std::vector<unsigned char> &data, uint64_t &size) {
    if (const char *onDisc = DiscName(name); onDisc && disc.exists(onDisc))
        return disc.start(onDisc, bytes, data, size);
    return import::ReadStart(Resolve(name), bytes, data, size);
}

std::unique_ptr<char[]> ReadPart(const char *name, uint64_t offset, uint64_t size) {
    const auto fits = [&](uint64_t all) { return offset <= all && size <= all - offset; };
    std::vector<unsigned char> whole;
    std::unique_ptr<char[]> part;
    if (const char *onDisc = DiscName(name); onDisc && disc.path(onDisc).empty() && disc.read(onDisc, whole)) {  // packed there
        if (!fits(whole.size()))
            return nullptr;
        part = std::make_unique_for_overwrite<char[]>(static_cast<size_t>(size));
        std::memcpy(part.get(), whole.data() + offset, static_cast<size_t>(size));
        return part;
    }
    std::ifstream in(Resolve(name), std::ios::binary | std::ios::ate);
    if (!in || !fits(static_cast<uint64_t>(in.tellg())))
        return nullptr;
    part = std::make_unique_for_overwrite<char[]>(static_cast<size_t>(size));
    if (!in.seekg(static_cast<std::streamoff>(offset)) || !in.read(part.get(), static_cast<std::streamsize>(size)))
        return nullptr;
    return part;
}

bool Write(const char *name, const std::vector<unsigned char> &data) {
    if (!IsUserFile(name))
        return false;
    const bool bTemporary = IsTemporary(name);
    if (IsBehind() && !bTemporary) {
        const fs::path path = Find(name);
        Remember(name, path, true, &data);
        Writer().Add({path, data, g_nTogether ? g_nGroups : 0});
        return true;
    }
    // Writing down to the disk takes its time, on the Vita's card most of all: not for what is there already
    if (std::vector<unsigned char> before; !bTemporary && Read(name, before) && before == data)
        return true;
    const fs::path path = Resolve(name);
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    return fsw::writeWholeFile(path, data.data(), data.size(), !bTemporary);
}

bool Remove(const char *name) {
    if (IsBehind() && IsUserFile(name) && !IsTemporary(name)) {
        const bool bThere = Exists(name);
        if (bThere) {
            const fs::path path = Find(name);
            Remember(name, path, false);
            Writer().Add({path, {}, g_nTogether ? g_nGroups : 0, true});
        }
        return bThere;
    }
    std::error_code ec;
    return IsUserFile(name) && fs::remove(Resolve(name), ec);
}

}  // namespace fswth::files
