// See process.h.
#include "process.h"
#include "settings.h"

#include "platform/fs_util.h"

#ifdef _WIN32
#include <windows.h>
#include <shellapi.h>
#elif !defined(__ANDROID__)
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>
extern char** environ;
#endif

namespace fsw::launcher {
namespace fs = std::filesystem;

std::vector<std::string> runtimeArguments(const fs::path& installDir, const fs::path& settingsFile,
                                          const LauncherSettings* options) {
    std::vector<std::string> args{ "--data", pathToUtf8(installDir), "--settings", pathToUtf8(settingsFile) };
    if (options && options->vrView) {
        args.emplace_back("--vr");
        if (options->vrView == 2) args.emplace_back("--vr-chase");
        if (options->vrInput == 1) args.emplace_back("--vr-hands");
        if (options->vrInput == 2) args.emplace_back("--vr-controllers");
        if (options->vrSeated) args.emplace_back("--vr-seated");
        if (options->vrSmooth) args.emplace_back("--vr-smooth");
    }
    return args;
}

#ifdef _WIN32
namespace {
std::wstring widen(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), nullptr, 0);
    std::wstring w(size_t(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), w.data(), n);
    return w;
}
// One argument quoted the way CommandLineToArgvW reads it back.
std::wstring quote(const std::wstring& arg) {
    std::wstring out = L"\"";
    size_t slashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') { ++slashes; continue; }
        out.append(c == L'"' ? slashes * 2 + 1 : slashes, L'\\');
        slashes = 0;
        out += c;
    }
    out.append(slashes * 2, L'\\');
    return out + L"\"";
}
}  // namespace

ChildProcess::~ChildProcess() {
    if (m_process) CloseHandle(m_process);
}
bool ChildProcess::start(const fs::path& program, const std::vector<std::string>& args, std::string* error) {
    std::wstring cmd = quote(program.wstring());
    for (const std::string& a : args) cmd += L" " + quote(widen(a));
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(program.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, program.parent_path().c_str(), &si, &pi)) {
        if (error) *error = "cannot start " + pathToUtf8(program);
        return false;
    }
    CloseHandle(pi.hThread);
    m_process = pi.hProcess;
    return true;
}
bool ChildProcess::running() {
    if (!m_process) return false;
    if (WaitForSingleObject(m_process, 0) == WAIT_TIMEOUT) return true;
    DWORD code = 0;
    GetExitCodeProcess(m_process, &code);
    m_exitCode = int(code);
    CloseHandle(m_process);
    m_process = nullptr;
    return false;
}
bool openFolder(const fs::path& folder) {
    return reinterpret_cast<intptr_t>(ShellExecuteW(nullptr, L"open", folder.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}
#elif !defined(__ANDROID__)
ChildProcess::~ChildProcess() {
    // the game keeps running when the launcher closes; reap it if it already ended
    if (m_pid > 0) waitpid(m_pid, nullptr, WNOHANG);
}
bool ChildProcess::start(const fs::path& program, const std::vector<std::string>& args, std::string* error) {
    std::vector<std::string> all;
    all.push_back(program.string());
    all.insert(all.end(), args.begin(), args.end());
    std::vector<char*> argv;
    for (std::string& a : all) argv.push_back(a.data());
    argv.push_back(nullptr);
    pid_t pid = -1;
    if (posix_spawn(&pid, program.c_str(), nullptr, nullptr, argv.data(), environ) != 0) {
        if (error) *error = "cannot start " + program.string();
        return false;
    }
    m_pid = pid;
    return true;
}
bool ChildProcess::running() {
    if (m_pid <= 0) return false;
    int status = 0;
    const pid_t r = waitpid(m_pid, &status, WNOHANG);
    if (r == 0) return true;
    m_exitCode = r == m_pid && WIFEXITED(status) ? WEXITSTATUS(status) : -1;
    m_pid = -1;
    return false;
}
bool openFolder(const fs::path& folder) {
#ifdef __APPLE__
    const char* opener = "/usr/bin/open";
#else
    const char* opener = "xdg-open";
#endif
    std::string target = folder.string();
    char* argv[] = { const_cast<char*>(opener), target.data(), nullptr };
    pid_t pid = -1;
    if (posix_spawnp(&pid, opener, nullptr, nullptr, argv, environ) != 0) return false;
    // xdg-open returns quickly after handing the folder over; reap it so it does not linger as a zombie
    int status = 0;
    waitpid(pid, &status, 0);
    return WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif
}  // namespace fsw::launcher
