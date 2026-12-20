#pragma once
// The install folder's exclusive lock (install, repair, pack, uninstall): two launchers (or the GUI and the command
// line) never write the same folder at once.
#include <filesystem>

#ifdef _WIN32
#include "platform/fs_util.h"
#else
#include <fcntl.h>
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fsw::install {
// Holds an exclusive lock on the install folder while an install, repair or uninstall runs, so two launchers (or the
// GUI and the command line) never write the same folder at once.
class FolderLock {
public:
    bool acquire(const std::filesystem::path& dir) {
#if !defined(_WIN32)
        m_fd = ::open(dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
        if (m_fd < 0) return false;
        if (::flock(m_fd, LOCK_EX | LOCK_NB) != 0) {
            ::close(m_fd);
            m_fd = -1;
            return false;
        }
#else
        m_lock = CreateFileW((dir / L".fsw-install.lock").c_str(), GENERIC_WRITE, 0, nullptr,
                             CREATE_NEW, FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
        if (m_lock == INVALID_HANDLE_VALUE) return false;
#endif
        return true;
    }
    ~FolderLock() { release(); }
    void release() {
#ifdef _WIN32
        if (m_lock != INVALID_HANDLE_VALUE) CloseHandle(m_lock);
        m_lock = INVALID_HANDLE_VALUE;
#else
        if (m_fd >= 0) ::close(m_fd);
        m_fd = -1;
#endif
    }

private:
#ifdef _WIN32
    HANDLE m_lock = INVALID_HANDLE_VALUE;
#else
    int m_fd = -1;
#endif
};

}  // namespace fsw::install
