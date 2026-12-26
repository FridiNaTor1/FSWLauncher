#include "prepare.h"
#include "prepared_set.h"

#include "assets/vfs.h"
#include "bolt/mmifile.h"
#include "upgrade.h"
#include "epilogue3.h"
#include "import/pc/files.h"
#include "main/fswfile.h"
#include "main/pakview.h"
#include "platform/fs_util.h"
#include "prepared/level.h"
#include "prepared/bank.h"

#include <algorithm>
#include <fstream>
#include <set>

namespace fsw::install {
namespace {
// Keep generated files out of the logical source library and the override layers.
struct Mount {
    fs::path previous = MMI::GetBOLTPath();
    explicit Mount(const fs::path& root) {
        ResetFSWFileSystem();
        assets::SetOverridesEnabled(false);
        MMI::SetBOLTPath(root);
    }
    ~Mount() {
        ResetFSWFileSystem();
        assets::SetOverridesEnabled(true);
        MMI::SetBOLTPath(previous);
        MMI::ReleaseTextureScratch();
    }
};

std::string stamp(const fs::path& root) {
    std::string result = "FSWL " + std::to_string(prepared::version);
    if (holdsTh(root)) result += " TH" + thPreparedVersion();
    for (const char* name : {kMarkerName, kUpgradeRecord}) {
        std::ifstream file(root / name, std::ios::binary | std::ios::ate);
        if (!file && std::string_view(name) == kUpgradeRecord) break;
        if (!file || file.tellg() < 1 || file.tellg() > (1 << 20)) return {};
        prepared::Buffer marker(static_cast<size_t>(file.tellg()));
        if (!file.seekg(0).read(reinterpret_cast<char*>(marker.data()), marker.size())) return {};
        result += " " + std::to_string(prepared::identify(marker).checksum);
    }
    return result;
}

// Check the small import marker without mounting the full game on
// launcher startup. Use the same names when checking the archive.
bool coversImport(const fs::path& root, const std::set<std::string>& files) {
    const auto expected = importedPaks(root);
    if (expected.empty()) return false;
    for (const auto& name : expected)
        if (!files.contains(prepared::fileName(name, false))) return false;
    return true;
}

bool generated(std::string_view name) {
    if (name.ends_with(".pak.fswl") && (name.starts_with("disc-") || name.starts_with("direct-"))) return true;
    for (const auto& level : thLevels())
        if (level == name) return true;
    return false;
}
}  // namespace

Partial::~Partial() {
    std::error_code ec;
    fs::remove(path, ec);
}

Result PreparedSet::open(const fs::path& root) {
    if (!lock.acquire(root)) return {Status::Busy, "Cannot lock the install for preparation."};
    const auto id = stamp(root);
    if (id.empty()) return {Status::BadData, "Missing install marker."};
    dir = root / "prepared";
    if (fs::is_symlink(dir)) return {Status::IoError, "Invalid prepared directory."};
    inventory = id + "\n";
    return {};
}

Result PreparedSet::add(const std::string& name, const std::string& input, prepared::Source source,
                        const std::function<bool(std::ostream&, const Poll&)>& write, const Poll& poll) {
    bool cancelled = false;
    const Poll next = [&] { return !cancelled && !(cancelled = !poll()); };
    if (!next()) return {Status::Cancelled, "Preparation cancelled."};
    Partial tmp{dir / (name + ".part")};
    fs::remove(tmp.path);
    std::ofstream out(tmp.path, std::ios::binary);
    if (!out || !write(out, next)) {
        if (cancelled) return {Status::Cancelled, "Preparation cancelled."};
        return {Status::IoError, "Cannot prepare " + input};
    }
    out.close();
    std::ifstream in(tmp.path, std::ios::binary);
    prepared::Reader reader;
    if (!out || !reader.open(in, source) || !reader.verify([&](size_t) { return next(); })) {
        if (cancelled) return {Status::Cancelled, "Preparation cancelled."};
        return {Status::IoError, "Cannot verify " + name};
    }
    in.close();
    const auto size = fs::file_size(tmp.path);
    // Levels refer to offsets in the shared bank published below.
    // Once any level changes, the previous inventory cannot certify
    // the set, even when the new files have exactly the old sizes.
    if (!count) fs::remove(dir / "levels.txt");
    if (!atomicReplace(tmp.path, dir / name)) return {Status::IoError, "Cannot publish " + name};
    list(name, size);
    ++count;
    return {};
}

void PreparedSet::list(const std::string& name, uint64_t size) {
    inventory += name + ' ' + std::to_string(size) + '\n';
    bytes += size;
}

Result PreparedSet::finish() {
    Partial tmp{dir / "levels.txt.part"};
    fs::remove(tmp.path);
    std::ofstream marker(tmp.path);
    marker << inventory << "end\n";
    marker.close();
    if (!marker || !atomicReplace(tmp.path, dir / "levels.txt"))
        return {Status::IoError, "Cannot publish prepared inventory."};
    return {Status::Ok, "Prepared " + std::to_string(count) + " levels (" + std::to_string(bytes >> 20) + " MiB).", count, 0, bytes};
}

std::vector<std::string> discPaks(bool imported) {
    auto names = ListFSWPaks();
    std::vector<std::string> result;
    std::set<std::string> files;
    for (auto& name : names) {
        const int member = FindFSWFile(name.c_str());
        if (member < 1) return {};
        const auto* info = MMI::SetupMemberInfo(MMI::FSW_Ptr, MMI::BOLTId(0, member));
        if (!info) return {};
        // An upgrade retains the names and numbers of dropped members.
        // A failed read of a retained member must still abort preparation.
        if (imported && !info->entry.size) continue;
        const auto file = prepared::fileName(name, false);
        if (file.empty() || !files.insert(file).second) return {};
        result.push_back(std::move(name));
    }
    const auto& root = MMI::GetBOLTPath();
    if (imported && hasEpilogue3(root) && !coversImport(root, files)) return {};
    return result;
}

// The cache directory may contain unrelated files. Only remove generated names.
bool removePrepared(const fs::path& root, std::string* error) {
    const auto dir = root / "prepared";
    std::error_code ec;
    if (!fs::exists(dir, ec) || fs::is_symlink(dir, ec)) return true;
    for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
        if (!it->is_regular_file(ec) || it->is_symlink(ec)) continue;
        auto name = it->path().filename().u8string();
        if (name.ends_with(u8".part")) name.resize(name.size() - 5);
        if (name == u8"levels.txt" || name == u8"images.fswl" ||
            generated({reinterpret_cast<const char*>(name.data()), name.size()}))
            fs::remove(it->path(), ec);
        if (ec) break;
    }
    if (ec) {
        if (error) *error = "Cannot remove prepared levels. " + ec.message();
        return false;
    }
    fs::remove(dir, ec);  // leave any other files alone
    return true;
}

bool preparedCurrent(const fs::path& root) {
    const auto dir = root / "prepared";
    std::error_code ec;
    if (fs::is_symlink(dir, ec) || fs::file_size(dir / "levels.txt", ec) > (1 << 20) || ec) return false;
    std::ifstream in(dir / "levels.txt");
    std::string mark, name;
    if (!std::getline(in, mark) || mark.empty() || mark != stamp(root)) return false;
    uint64_t size;
    std::set<std::string> files;
    bool level = false;
    while (in >> name) {
        if (name == "end") {
            if (!level || (in >> name) || !in.eof() || in.bad()) return false;
            return !hasEpilogue3(root) || (files.contains("direct-shell.pak.fswl") && coversImport(root, files));
        }
        if (name != "images.fswl") {
            if (!generated(name)) return false;
            level = true;
        }
        if (!(in >> size) || !size || !files.insert(name).second ||
            name.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789-_.") != std::string::npos ||
            fs::file_size(dir / name, ec) != size || ec) return false;
    }
    return false;
}

Result prepare(const fs::path& root, const ProgressFn& progress) try {
    if (holdsTh(root)) return prepareTh(root, progress);
    PreparedSet set;
    if (auto r = set.open(root); r.status != Status::Ok) return r;
    Mount mount(root);
    struct Input { std::string name; bool direct; };
    std::vector<Input> inputs;
    const bool pcInstall = pc::installed();
    if (!pcInstall || assets::IsFile(root / "PS2/FSW.BLT") || hasEpilogue3(root)) {
        for (const auto& name : discPaks(pcInstall)) inputs.push_back({name, false});
        if (inputs.empty()) return {Status::BadData, "Cannot list the levels in FSW.BLT."};
    }
    if (pcInstall) {
        for (const auto& name : assets::List(root / "Chapters"))
            if (assets::NormalizePath(name).ends_with(".PAK")) inputs.push_back({"Chapters/" + name, true});
    }
    if (inputs.empty()) return {Status::BadData, "No levels to prepare."};
    const auto& dir = set.dir;
    fs::create_directories(dir);
    Partial bankFile{dir / "images.fswl.part"};
    fs::remove(bankFile.path);
    std::fstream images(bankFile.path, std::ios::binary | std::ios::in | std::ios::out | std::ios::trunc);
    prepared::ImageBank bank(images);
    Progress p;
    p.phase = Progress::Phase::Copying;
    p.preparing = true;
    p.fileCount = p.bytesTotal = inputs.size();
    bool cancelled = false;
    auto poll = [&] {
        if (progress && !progress(p)) cancelled = true;
        return !cancelled;
    };
    for (p.fileIndex = 0; p.fileIndex < inputs.size(); ++p.fileIndex) {
        const auto& input = inputs[p.fileIndex];
        p.file = input.name;
        p.bytesDone = p.fileIndex;
        if (!poll()) return {Status::Cancelled, "Preparation cancelled."};
        auto data = input.direct ? pc::readFile(input.name) : ReadFSWFile(input.name.c_str());
        const auto source = prepared::identify(data);
        const auto name = prepared::fileName(input.name, input.direct);
        PakView pak;
        if (name.empty() || !pak.Load(std::move(data)) || input.direct != bool(pak.Pc()))
            return {Status::BadData, "Cannot import " + input.name};
        auto r = set.add(name, input.name, source, [&](std::ostream& out, const auto& next) {
            return prepared::writeLevel(out, pak, source, bank, next);
        }, poll);
        if (r.status != Status::Ok) return r;
    }
    const size_t count = set.count;
    if (!count) return {Status::BadData, "No usable levels."};
    p.phase = Progress::Phase::Verifying;
    p.file = "images.fswl";
    if (!poll()) return {Status::Cancelled, "Preparation cancelled."};
    if (bank.size()) {
        // Advance through the last level's share of the progress bar
        // while checking the shared chains. Keep the level count intact.
        p.bytesTotal = count * bank.size();
        p.bytesDone = p.bytesTotal - bank.size();
        if (!bank.verify([&](size_t n) {
            p.bytesDone += n;
            return poll();
        })) {
            if (cancelled) return {Status::Cancelled, "Preparation cancelled."};
            return {Status::IoError, "Cannot verify shared images."};
        }
        images.close();
        if (!images || !atomicReplace(bankFile.path, dir / "images.fswl"))
            return {Status::IoError, "Cannot publish shared images."};
        set.list("images.fswl", bank.size());
    }
    auto done = set.finish();
    if (done.status != Status::Ok) return done;
    p.phase = Progress::Phase::Finishing;
    p.file = "levels.txt";
    p.bytesDone = p.bytesTotal;
    poll();
    return done;
} catch (const std::exception& e) {
    return {Status::IoError, std::string("Preparation failed. ") + e.what()};
}

Result finishPrepared(Result done, const fs::path& dest, const ProgressFn& progress, std::string* note) {
    if (done.status != Status::Ok || preparedCurrent(dest) ||
        quickCheckAll(dest).kind != VerifyReport::Kind::Ok) return done;
    auto r = prepare(dest, progress);
    if (r.status == Status::Cancelled) done.status = Status::Cancelled;
    if (r.status != Status::Ok) r.message += " The game can use the original files.";
    done.message += " " + r.message;
    if (note) {
        if (!note->empty()) *note += ' ';
        *note += r.message;
    }
    return done;
}
}  // namespace fsw::install
