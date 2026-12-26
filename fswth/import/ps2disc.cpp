#include "import/ps2disc.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <mutex>

#include "bolt/bolt.h"
#include "import/cinematic.h"
#include "import/corrections.h"
#include "interface/crc.h"
#include "media/ps2movie.h"
#include "media/vag.h"
#include "platform/fs_util.h"

namespace fswth::import {
namespace fs = std::filesystem;

namespace {
std::string Lower(std::string_view s) {
    std::string out(s);
    for (char& c : out) c = c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? char(c + 32) : c;
    return out;
}
std::string Upper(std::string s) {
    for (char& c : s) if (c >= 'a' && c <= 'z') c = char(c - 32);
    return s;
}
bool ReadFile(const fs::path& path, std::vector<uint8_t>& data) {
    std::error_code ec;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in || !fs::is_regular_file(path, ec)) return false;
    data.resize(size_t(in.tellg()));
    in.seekg(0);
    return bool(in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())));
}
// "SLUS_212.50" of SYSTEM.CNF: the third letter is the region's (U and K English only, E five languages, P Japan). The
// German disc is an E too, its films and its texts are the European ones': only its number tells.
const char* Mark(const std::string& cnf) {
    if (cnf.find("SLES_539.09") != std::string::npos) return "german.sku";
    return cnf.find("SLES") != std::string::npos ? "europe.sku" : "us.sku";
}
}  // namespace

struct Ps2Disc::Lib {
    fs::path root;
    MMI::BOLTLib* lib = nullptr;
    std::vector<std::string> names;  // member i + 1
    std::string mark;
    std::mutex mutex;  // the archive has one read position; the sound thread asks too
    ~Lib() { MMI::CloseBOLTLib(&lib); }
};
struct Ps2Disc::Found {
    uint32_t member = 0;
    fs::path file;
    bool list = false, mark = false;
};

Ps2Disc::Ps2Disc() = default;
Ps2Disc::~Ps2Disc() = default;

bool Ps2Disc::open(const fs::path& root) {
    m_lib.reset();
    std::error_code ec;
    std::vector<uint8_t> cnf;
    if (!fs::is_regular_file(root / "FSW.BLT", ec) || !fs::is_directory(root / "CINEMATI", ec) || !ReadFile(root / "SYSTEM.CNF", cnf)) return false;
    auto lib = std::make_unique<Lib>();
    lib->root = root;
    lib->mark = Mark(std::string(cnf.begin(), cnf.end()));
    if (!MMI::OpenBOLTLib(&lib->lib, MMI::DefaultBOLTProcs(), fsw::pathToUtf8(root / "FSW.BLT"))) return false;
    const auto* names = static_cast<const MMI::BOLTVarStrings*>(MMI::GetBOLTMember(lib->lib, 0));
    for (int i = 0; names && i < names->count; ++i) lib->names.push_back(Lower(names->str[i]));
    if (lib->names.empty()) return false;
    m_lib = std::move(lib);
    return true;
}

Ps2Disc::Found Ps2Disc::find(std::string_view name) const {
    Found out;
    if (!m_lib) return out;
    std::string path = Lower(name);
    while (!path.empty() && (path[0] == '/' || path[0] == '.')) path.erase(0, 1);
    const size_t slash = path.find('/');
    if (slash == std::string::npos) return out.mark = path == m_lib->mark, out;
    const std::string folder = path.substr(0, slash);
    std::string file = path.substr(slash + 1);
    const size_t dot = file.rfind('.');
    if (dot == std::string::npos) return out;
    std::string stem = file.substr(0, dot), type = file.substr(dot);
    if (folder == "cinematics" && type == ".cin") {
        fs::path p = m_lib->root / "CINEMATI" / (Upper(stem.substr(0, 8)) + ".CIN");
        std::error_code ec;
        if (fs::is_regular_file(p, ec)) out.file = std::move(p);
        return out;
    }
    if (folder == "campaigns" && file == "campaigns.ini") return out.list = true, out;
    if (folder == "campaigns" && type == ".cam") {
        if (stem.starts_with("fsw2_")) stem.erase(0, 5);
    } else if ((folder != "chapters" || type != ".pak") && (folder != "audio" || type != ".mma")) {
        return out;
    }
    const auto at = std::find(m_lib->names.begin(), m_lib->names.end(), stem.substr(0, 8) + type);
    if (at != m_lib->names.end()) out.member = uint32_t(at - m_lib->names.begin()) + 1;
    return out;
}

bool Ps2Disc::exists(std::string_view name) const {
    const Found f = find(name);
    return f.member || f.list || f.mark || !f.file.empty();
}

fs::path Ps2Disc::path(std::string_view name) const { return find(name).file; }

std::unique_ptr<fsw::media::Movie> OpenPs2Attract(const fs::path& root, char language) {
    auto movie = std::make_unique<fsw::media::Ps2Movie>();
    for (const char letter : {language, '1', 'G', 'J'})
        if (movie->openPss(root / "VIDEO" / (std::string("ATTRACT") + letter + ".PSS"))) return movie;
    return nullptr;
}

std::unique_ptr<fsw::media::Movie> Ps2Disc::film(std::string_view name, bool clean, char language) const {
    if (!m_lib) return nullptr;
    std::string stem = Lower(name);
    stem = stem.substr(stem.rfind('/') + 1);
    stem.resize(std::min(stem.rfind('.'), stem.size()));
    if (stem.starts_with("attract")) return OpenPs2Attract(m_lib->root, language);  // where the others have two
    auto movie = std::make_unique<fsw::media::Ps2Movie>();
    // Every film's pictures stand before its sound, and the sound says whose it is ("SR_1_clean_24k_"). So the archives of all
    // the regions are read alike; the program's own table is another one in each, and Europe's shows drill 4 for drill 16.
    std::error_code ec;
    for (const auto& file : fs::directory_iterator(m_lib->root / "BOLT", ec)) {
        if (!Upper(fsw::pathToUtf8(file.path().filename())).starts_with("MMIVID")) continue;
        MMI::BOLTLib* lib = nullptr;
        if (!MMI::OpenBOLTLib(&lib, MMI::DefaultBOLTProcs(), fsw::pathToUtf8(file.path()))) continue;
        uint32_t found = 0;  // the sound's member
        MMI::AudioSampleInfo info;
        for (uint32_t i = 1; i < 256; ++i)
            if (MMI::ReadMemberVagInfo(lib, i, &info) && Lower(info.name).starts_with(stem + "_")) {
                const bool cleaned = Lower(info.name).find("_clean") != std::string::npos;
                if (!found || cleaned == clean) found = i;
            }
        MMI::CloseBOLTLib(&lib);
        if (!found || !movie->openIpu(file.path(), found - 1, found)) continue;
        // Compared with the Xbox's films every picture has the middle 555.3 of its 640 columns, and in its 256 rows the 480
        // come out flatter: 215 of them hold a story film, 256 a drill, 288 the fifth drill. The console fills its screen with
        // it and shows everybody up to a third too wide. These rows give the Xbox's shapes over the whole width; what is
        // left out is black. The middle of the Xbox's picture is at row 126.4.
        // The thirteenth drill is stored as the fifth until a cut in it, then as the others.
        const auto middle = [](int rows) { return fsw::media::Ps2Movie::Rows{(253 - rows) / 2, rows}; };
        const int rows = !stem.starts_with("battledrill") ? 187 : stem == "battledrill_05" ? 250 : 222;
        const int cut = stem == "battledrill_13" ? 1979 : 0;
        if (movie->width == 512 && movie->height == 256) movie->showRows(middle(rows), cut, middle(250));
        return movie;
    }
    return nullptr;
}

bool Ps2Disc::read(std::string_view name, std::vector<uint8_t>& data) const {
    const Found f = find(name);
    if (f.mark) return data.clear(), true;
    if (!f.file.empty()) {
        if (!ReadFile(f.file, data)) return false;
        CinematicFile::fromPs2(data);
        // (only a release for the PS2 has scenes of another version)
        const std::string file = Lower(name);
        const size_t from = file.find_last_of("/\\") + 1;
        if (std::string error; !CorrectScenes(data, CalcLowerCRC(file.substr(from, file.rfind('.') - from).c_str()), BuiltInCorrections(), &error))
            std::fprintf(stderr, "%s: %s\n", file.c_str(), error.c_str());
        return true;
    }
    if (f.member) {
        const std::lock_guard lock(m_lib->mutex);
        return MMI::ReadBOLTMemberData(m_lib->lib, f.member, &data);
    }
    std::vector<uint8_t> list;
    if (!f.list || !ReadFile(m_lib->root / "CAMPAIGN" / "CAMPAIGN.INI", list)) return false;
    // one name per line; the Xbox's have the game's name before the level's
    data.clear();
    std::string line;
    const auto add = [&] {
        if (!line.empty() && !Lower(line).starts_with("fsw2")) line.insert(0, "FSW2_");
        data.insert(data.end(), line.begin(), line.end());
        line.clear();
    };
    for (uint8_t c : list) {
        if (c != '\r' && c != '\n') {
            line += char(c);
            continue;
        }
        add();
        data.push_back(c);
    }
    add();
    return true;
}

bool Ps2Disc::start(std::string_view name, size_t bytes, std::vector<uint8_t>& data, uint64_t& size) const {
    const Found f = find(name);
    if (!f.file.empty()) return ReadStart(f.file, bytes, data, size);
    if (!f.member) return false;
    const std::lock_guard lock(m_lib->mutex);
    const auto* member = MMI::SetupMemberInfo(m_lib->lib, f.member);
    if (!member) return false;
    size = member->entry.size;
    data.resize(std::min<size_t>(bytes, 256));  // (a packed member may be short)
    return m_lib->lib->stream.LibRead(member->entry.offset, data.data(), data.size());
}

bool ReadStart(const fs::path& file, size_t bytes, std::vector<uint8_t>& data, uint64_t& size) {
    std::ifstream in(file, std::ios::binary | std::ios::ate);
    if (!in) return false;
    size = uint64_t(in.tellg());
    data.resize(size_t(std::min<uint64_t>(size, bytes)));
    in.seekg(0);
    return bool(in.read(reinterpret_cast<char*>(data.data()), std::streamsize(data.size())));
}

static fs::path FindInstalled(const fs::path& root, std::string_view name) {
    fs::path path = root;
    for (size_t at = 0; at < name.size();) {
        const size_t end = std::min(name.find('/', at), name.size());
        const std::string part = Lower(name.substr(at, end - at));
        at = end + 1;
        std::error_code ec;
        fs::path found;
        for (const auto& e : fs::directory_iterator(path, ec))
            if (Lower(fsw::pathToUtf8(e.path().filename())) == part) {
                found = e.path();
                break;
            }
        if (found.empty()) return found;
        path = found;
    }
    return path;
}

std::vector<uint8_t> ReadInstalled(const fs::path& root, std::string_view name) {
    std::vector<uint8_t> data;
    Ps2Disc disc;
    if (disc.open(root)) return disc.read(name, data) ? data : std::vector<uint8_t>{};
    ReadFile(FindInstalled(root, name), data);
    return data;
}

bool StartInstalled(const fs::path& root, std::string_view name, size_t bytes, std::vector<uint8_t>& data, uint64_t& size) {
    Ps2Disc disc;
    return disc.open(root) ? disc.start(name, bytes, data, size) : ReadStart(FindInstalled(root, name), bytes, data, size);
}
}  // namespace fswth::import
