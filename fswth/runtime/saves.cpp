#include "fswth/runtime/saves.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <system_error>

#include "engine/platform/fs_util.h"
#include "fswth/runtime/files.h"

namespace fswth::saves {

namespace fs = std::filesystem;

static bool IsPlain(char16_t c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_';
}

static std::string Encode(const std::u16string &name) {
    std::string folder;
    for (size_t i = 0; i < name.size(); i++) {
        if (IsPlain(name[i]) || (name[i] == ' ' && i && i + 1 < name.size())) {
            folder += static_cast<char>(name[i]);
            continue;
        }
        char code[8];
        std::snprintf(code, sizeof code, "%%%04X", name[i]);
        folder += code;
    }
    // CON, NUL, COM1 and so on are devices on Windows
    if (folder.size() == 3 || folder.size() == 4)
        folder += '%';
    return folder;
}

static std::u16string Decode(const std::string &folder) {
    std::u16string name;
    for (size_t i = 0; i < folder.size(); i++) {
        if (folder[i] != '%')
            name += static_cast<unsigned char>(folder[i]);
        else if (i + 4 < folder.size()) {
            name += static_cast<char16_t>(std::strtoul(folder.substr(i + 1, 4).c_str(), nullptr, 16));
            i += 4;
        }
    }
    return name;
}

std::string Folder(const wchar *name) {
    return "U:\\" + Encode(name) + "\\";
}

std::vector<std::u16string> List(bool *pWhole) {
    std::vector<std::u16string> names;
    files::Settle();
    std::error_code ec;
    fs::directory_iterator entry(files::UserFolder(), ec);
    for (; !ec && entry != fs::directory_iterator(); entry.increment(ec)) {
        std::error_code status;
        if (!entry->is_directory(status) && (!status || status == std::errc::no_such_file_or_directory))
            continue;  // what can't be told now may be one
        const std::string folder = fsw::pathToUtf8(entry->path().filename());
        const std::u16string name = Decode(folder);
        if (!name.empty() && Encode(name) == folder)
            names.push_back(name);
    }
    if (pWhole)
        *pWhole = !ec || ec == std::errc::no_such_file_or_directory;
    std::sort(names.begin(), names.end());
    return names;
}

bool Delete(const wchar *name) {
    std::error_code ec;
    return fs::remove_all(files::Resolve(Folder(name).c_str()), ec) > 0 && !ec;
}

fs::path Path(const wchar *name) {
    files::Settle();
    return files::UserFolder() / Encode(name);
}

fs::path SetAside(const wchar *name, const char *why) {
    const fs::path folder = Path(name);
    std::error_code ec;
    if (!fs::exists(folder, ec))
        return {};
    fs::path aside;
    int i = 1;
    do {
        aside = folder;
        aside += std::string(".") + why + (i > 1 ? std::to_string(i) : "");
        i++;
    } while (fs::exists(aside, ec));
    fs::rename(folder, aside, ec);
    return ec ? fs::path() : aside;
}

}  // namespace fswth::saves
