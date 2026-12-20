#include "import/pc/files.h"
#include "assets/vfs.h"
#include "bolt/mmifile.h"
#include "platform/iso9660.h"
#include "platform/settings_ini.h"
#include <algorithm>
#include <cctype>

namespace fsw::pc {
std::string levelName(std::string_view logical) {
    constexpr std::string_view prefix = "Epilogue";
    if (logical.starts_with(prefix)) return "DL" + std::string(logical.substr(prefix.size()));
    return std::string(logical);
}

bool installed() {
    return assets::IsFile(MMI::GetBOLTPath() / "Chapters" / "Shell.pak");
}
std::filesystem::path filePath(std::string_view relative) {
    namespace fs = std::filesystem;
    if (relative.size() >= 2 && relative[1] == ':') relative.remove_prefix(2);
    while (!relative.empty() && (relative.front() == '/' || relative.front() == '\\')) relative.remove_prefix(1);
    std::string name(relative);
    std::replace(name.begin(), name.end(), '\\', '/');
    fs::path result = MMI::GetBOLTPath();
    // The install's names may differ in case; a packed install's logical files are listed with the loose ones.
    for (const auto& component : fs::path(name)) {
        if (component == "." || component == ".." || component.empty() || component.has_root_path()) return {};
        const auto wanted = component.string();
        std::string match;
        for (const auto& found : assets::List(result))
            if (std::equal(wanted.begin(), wanted.end(), found.begin(), found.end(),
                    [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); })) {
                match = found;
                break;
            }
        if (match.empty()) return {};
        result /= match;
        std::error_code ec;
        if (fs::is_symlink(result, ec)) return {};
    }
    return result;
}
namespace {
// The import's marker, read once per data folder.
struct Ps2Import {
    std::filesystem::path root;
    bool read = false;
    std::vector<std::string> levels;
};
const Ps2Import& ps2Import() {
    static Ps2Import cached;
    const auto& root = MMI::GetBOLTPath();
    if (cached.read && cached.root == root) return cached;
    cached = {root, true, {}};
    if (!installed()) return cached;
    iso::ImageFile file;
    if (!file.open(root / "PS2" / "fsw_ps2import.ini") || !file.size() || file.size() > (1u << 20)) return cached;
    std::string text(file.size(), '\0');
    if (!file.read(0, text.data(), text.size())) return cached;
    const auto doc = ini::parse(text);
    // `levels`: the levels the import provides, comma separated (an upgrade, launcher/core/upgrade.h); `level`: the
    // one level of an Epilogue 3 import made before upgrades existed
    if (const auto* levels = doc.find("import", "levels")) {
        for (size_t at = 0; at <= levels->size();) {
            const size_t comma = std::min(levels->find(',', at), levels->size());
            std::string name = levels->substr(at, comma - at);
            while (!name.empty() && name.back() == ' ') name.pop_back();
            while (!name.empty() && name.front() == ' ') name.erase(name.begin());
            if (!name.empty()) cached.levels.push_back(name);
            at = comma + 1;
        }
    } else if (const auto* level = doc.find("import", "level")) {
        cached.levels.push_back(*level);
    }
    return cached;
}
}  // namespace

bool ps2Imported() { return !ps2Import().levels.empty(); }

std::filesystem::path ps2Path(std::string_view discPath) {
    return MMI::MakePlatformFilePath(("PS2/" + std::string(discPath)).c_str());
}

bool ps2Level(std::string_view levelName) {
    for (const auto& level : ps2Import().levels)
        if (std::equal(level.begin(), level.end(), levelName.begin(), levelName.end(),
                [](unsigned char a, unsigned char b) { return std::tolower(a) == std::tolower(b); }))
            return true;
    return false;
}

std::vector<uint8_t> readFile(std::string_view relative) {
    iso::ImageFile file;
    if (!file.open(filePath(relative)) || !file.size() || file.size() > (512u << 20)) return {};
    std::vector<uint8_t> data(file.size());
    if (!file.read(0, data.data(), data.size())) return {};
    return data;
}
}  // namespace fsw::pc
