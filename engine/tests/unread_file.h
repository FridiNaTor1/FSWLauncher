#pragma once
// A file that is there and can't be read, as on a memory card that doesn't answer, for as long as this lives. Then it is
// there again as it was. Until then it lies one folder further up.
#include <filesystem>
#include <string>
#include <system_error>

namespace fsw::tests {
#ifndef _WIN32

enum class Unread {
    LOOK,  // not even what it is can be told: a link to itself
    READ,  // it opens and breaks off before its end: a file of the system's that is shorter than it says, where there is one
};

class UnreadFile {
public:
    UnreadFile(const std::filesystem::path &file, Unread how) : _file(file), _aside(file.parent_path().parent_path() / ("aside-" + file.filename().string())), _link(file.filename()) {
        std::error_code ec;
        if (constexpr const char *SHORT = "/sys/devices/system/cpu/online"; how == Unread::READ && std::filesystem::file_size(SHORT, ec) > 100 && !ec)
            _link = SHORT;
        std::filesystem::rename(_file, _aside, ec);
        std::filesystem::create_symlink(_link, _file, ec);
    }
    ~UnreadFile() {
        std::error_code ec;
        std::filesystem::remove(_file, ec);
        std::filesystem::rename(_aside, _file, ec);
    }
    UnreadFile(const UnreadFile &) = delete;
    // Nobody has written it, given it another name or taken it away
    bool IsUntouched() const {
        std::error_code ec;
        return std::filesystem::read_symlink(_file, ec) == _link && !ec;
    }

private:
    std::filesystem::path _file, _aside, _link;
};

#endif
}  // namespace fsw::tests
