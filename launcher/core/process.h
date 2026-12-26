#pragma once
// Starting the game runtime and opening folders in the system's file manager. POSIX (posix_spawn, xdg-open / open) and
// Windows (CreateProcess, ShellExecute) branches. Android: the game is an activity (android/launcher_platform.cpp).
#include <filesystem>
#include <string>
#include <vector>

namespace fsw::launcher {
struct LauncherSettings;
// The runtime's command line (the contract in launcher/README.md): `<runtime> --data <install dir> --settings <fsw.ini>`.
std::vector<std::string> runtimeArguments(const std::filesystem::path& installDir, const std::filesystem::path& settingsFile,
                                          const LauncherSettings* options = nullptr);

class ChildProcess {
public:
    ~ChildProcess();
    // Starts `program` with `args` (not through a shell). False with `error` set when it cannot.
    bool start(const std::filesystem::path& program, const std::vector<std::string>& args, std::string* error);
    // True while it runs; reaps it when it ended (exitCode() then holds its status).
    bool running();
    int exitCode() const { return m_exitCode; }

private:
#ifdef _WIN32
    void* m_process = nullptr;
#else
    int m_pid = -1;
#endif
    int m_exitCode = 0;
};

// Opens a folder in the file manager (detached). False when no opener could be started.
bool openFolder(const std::filesystem::path& folder);
}  // namespace fsw::launcher
