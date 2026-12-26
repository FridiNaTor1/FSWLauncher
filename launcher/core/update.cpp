// See update.h.
#include "update.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>

#include "install.h"
#include "json.h"
#include "settings.h"
#include "zip.h"
#include "platform/fs_util.h"
#include "platform/settings_ini.h"
#include "version.h"

#ifdef _WIN32
#include <windows.h>
#else
#include <csignal>
#ifdef __APPLE__
#include <cerrno>
#include <spawn.h>
#include <stdio.h>
extern char** environ;
#endif
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace fsw::update {
namespace {
std::string environment(const char* key) {
#ifdef _WIN32
    wchar_t buffer[32768];
    const std::wstring name = pathFromUtf8(key).wstring();
    const DWORD n = GetEnvironmentVariableW(name.c_str(), buffer, DWORD(std::size(buffer)));
    if (n == 0 || n >= std::size(buffer)) return {};
    return pathToUtf8(fs::path(std::wstring(buffer, n)));
#else
    const char* value = std::getenv(key);
    return value ? value : "";
#endif
}
std::string lower(std::string s) {
    for (auto& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
    return s;
}
[[noreturn]] void fail(const std::string& message) { throw std::runtime_error(message); }

// The kind written in a package's fsw-package.ini ("" when there is none).
std::string packageKind(const fs::path& folder) {
    std::string text;
    if (!ini::readFile(folder / kPackageMarker, text)) return {};
    const ini::Document doc = ini::parse(text);
    const std::string* kind = doc.find("package", "kind");
    return kind ? *kind : std::string();
}

bool processAlive(uint64_t pid) {
#ifdef _WIN32
    HANDLE h = OpenProcess(SYNCHRONIZE, FALSE, DWORD(pid));
    if (!h) return false;
    const bool alive = WaitForSingleObject(h, 0) == WAIT_TIMEOUT;
    CloseHandle(h);
    return alive;
#else
    return kill(pid_t(pid), 0) == 0;
#endif
}

// A rename that waits for files another program holds open (Windows: antivirus scanners, a game still closing).
bool move(const fs::path& from, const fs::path& to, std::string& error, int attempts) {
    for (int i = 0;; ++i) {
#ifdef _WIN32
        if (MoveFileExW(from.c_str(), to.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        const DWORD code = GetLastError();
        const bool locked = code == ERROR_SHARING_VIOLATION || code == ERROR_ACCESS_DENIED || code == ERROR_LOCK_VIOLATION;
        error = pathToUtf8(to.filename()) + (locked ? " is in use by another program" : " cannot be replaced (error " + std::to_string(code) + ")");
        if (!locked || i + 1 >= attempts) return false;
#else
        std::error_code ec;
        fs::rename(from, to, ec);
        if (!ec) return true;
        error = pathToUtf8(to.filename()) + " cannot be replaced: " + ec.message();
        if (ec != std::errc::device_or_resource_busy || i + 1 >= attempts) return false;
#endif
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
}

// Every file of the new package into the folder; the replaced ones go to backup first. On a failure everything done
// is undone, in reverse.
void swapFolder(const Plan& plan, const fs::path& backup, const Log& log, int attempts) {
    std::vector<fs::path> files;
    for (auto it = fs::recursive_directory_iterator(plan.source); it != fs::recursive_directory_iterator(); ++it) {
        std::error_code ec;
        const bool link = it->is_symlink(ec), dir = !link && it->is_directory(ec);
        if (!dir) files.push_back(it->path().lexically_relative(plan.source));
    }
    std::sort(files.begin(), files.end());
    struct Step {
        fs::path relative;
        bool replaced;
    };
    std::vector<Step> done;
    std::vector<fs::path> createdDirs;
    std::string error;
    try {
        for (const auto& relative : files) {
            if (lower(pathToUtf8(*relative.begin())) == ".update") continue;
            const fs::path oldFile = plan.target / relative, newFile = plan.source / relative, saved = backup / relative;
            std::vector<fs::path> missing;
            for (fs::path d = oldFile.parent_path(); !d.empty() && d != plan.target && !fs::exists(fs::symlink_status(d)); d = d.parent_path())
                missing.push_back(d);
            fs::create_directories(oldFile.parent_path());
            createdDirs.insert(createdDirs.end(), missing.begin(), missing.end());
            const bool replaced = fs::exists(fs::symlink_status(oldFile));
            if (replaced) {
                fs::create_directories(saved.parent_path());
                if (!move(oldFile, saved, error, attempts)) fail(error);
            }
            if (!move(newFile, oldFile, error, attempts)) {
                std::string ignored;
                if (replaced) move(saved, oldFile, ignored, attempts);
                fail(error);
            }
            done.push_back({relative, replaced});
        }
    } catch (const std::exception& e) {
        log(std::string("Update failed: ") + e.what() + "; restoring the previous version");
        bool restored = true;
        for (auto it = done.rbegin(); it != done.rend(); ++it) {
            std::string ignored;
            restored = move(plan.target / it->relative, plan.source / it->relative, ignored, attempts) && restored;
            if (it->replaced) restored = move(backup / it->relative, plan.target / it->relative, ignored, attempts) && restored;
        }
        std::error_code ec;
        for (const auto& d : createdDirs) fs::remove(d, ec);  // (only when empty)
        fail(std::string(e.what()) + (restored ? ". The previous version was kept." : ". Some files could not be restored: download the launcher again."));
    }
    log("Replaced " + std::to_string(done.size()) + " files");
}

// The AppImage: the new file renamed over the old one (atomic; the running launcher keeps the old one open).
void swapAppImage(const Plan& plan, const Log& log) {
    std::error_code ec;
    const auto perms = fs::status(plan.target, ec).permissions();
    if (!ec) fs::permissions(plan.source, perms | fs::perms::owner_exec | fs::perms::owner_read, ec);
    std::string error;
    if (!move(plan.source, plan.target, error, 1)) fail(error + ". The previous version was kept.");
    log("Replaced " + pathToUtf8(plan.target));
}

#ifdef __APPLE__
// The archive hash covers the whole download. Also check the extracted bundle
// before the exchange, so a damaged executable or resource cannot strand the user.
bool signedApp(const fs::path& app) {
    std::string program = "/usr/bin/codesign", path = app.string();
    char* args[] = {program.data(), const_cast<char*>("--verify"), const_cast<char*>("--deep"),
                    const_cast<char*>("--strict"), path.data(), nullptr};
    pid_t pid;
    if (posix_spawn(&pid, program.c_str(), nullptr, nullptr, args, environ)) return false;
    int status;
    pid_t result;
    do { result = waitpid(pid, &status, 0); } while (result < 0 && errno == EINTR);
    return result == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0;
}
#endif

// Each zip contains one package folder.
fs::path onlyFolder(const fs::path& dir) {
    fs::path found;
    for (const auto& e : fs::directory_iterator(dir)) {
        if (!e.is_directory() || !found.empty()) fail("The update package has an unexpected layout.");
        found = e.path();
    }
    if (found.empty()) fail("The update package is empty.");
    return found;
}
}  // namespace

// ------------------------------------------------------------ versions
std::string currentVersion() {
    if (!environment(kApiUrlEnv).empty())
        if (auto v = environment(kTestVersionEnv); !v.empty()) return v;
    return VersionString();
}

bool checksAllowed() { return ReleaseBuild() || !environment(kApiUrlEnv).empty(); }

std::vector<int> versionParts(std::string v) {
    if (!v.empty() && (v[0] == 'v' || v[0] == 'V')) v.erase(0, 1);
    std::vector<int> parts;
    size_t i = 0;
    while (i < v.size()) {
        if (!std::isdigit(static_cast<unsigned char>(v[i]))) return {};
        long n = 0;
        while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i]))) n = std::min(n * 10 + (v[i++] - '0'), 1000000000L);
        parts.push_back(int(n));
        if (i == v.size() || v[i] != '.') break;
        ++i;
    }
    return parts;
}

int compareVersions(const std::string& a, const std::string& b) {
    const auto x = versionParts(a), y = versionParts(b);
    for (size_t i = 0; i < std::max(x.size(), y.size()); ++i) {
        const int p = i < x.size() ? x[i] : 0, q = i < y.size() ? y[i] : 0;
        if (p != q) return p < q ? -1 : 1;
    }
    return 0;
}

// ------------------------------------------------------------ releases
Release parseRelease(const std::string& apiJson, const std::string& manifestJson) {
    const auto release = json::parse(apiJson);
    if (!release || !release->isObject()) fail("The update server sent something unexpected.");
    Release r;
    r.tag = release->str("tag_name");
    r.notes = release->str("body");
    r.page = release->str("html_url");
    r.date = release->str("published_at");
    std::map<std::string, std::string> assets;
    if (const json::Value* list = release->find("assets"); list && list->isArray())
        for (const auto& a : list->items)
            if (!a.str("name").empty()) assets[a.str("name")] = a.str("browser_download_url");
    const auto m = json::parse(manifestJson);
    if (!m || !m->isObject() || versionParts(m->str("version")).empty()) fail("The latest release's update information is damaged.");
    r.version = m->str("version");
    r.commit = m->str("commit");
    if (!m->str("date").empty()) r.date = m->str("date");
    if (!m->str("notes").empty()) r.notes = m->str("notes");  // (CHANGELOG.md's section; the API's body adds the downloads)
    if (r.tag.empty()) r.tag = "v" + r.version;
    if (compareVersions(r.tag, r.version) != 0) fail("The latest release's update information is damaged.");
    if (const json::Value* packages = m->find("packages"); packages && packages->isObject())
        for (const auto& [key, p] : packages->members) {
            Package package{key, p.str("file"), lower(p.str("sha256")), {}, p.u64("size").value_or(0)};
            if (auto a = assets.find(package.file); a != assets.end()) package.url = a->second;
            r.packages[key] = package;
        }
    if (const json::Value* updater = m->find("updater"); updater && updater->isObject())
        for (const auto& [kind, key] : updater->members)
            if (key.isString()) r.updater[kind] = key.text;
    return r;
}

Release fetchLatest(const std::atomic<bool>* cancel) {
    const std::string url = environment(kApiUrlEnv).empty() ? kApiUrl : environment(kApiUrlEnv);
    std::string api;
    net::get({.url = url, .body = &api, .api = true, .cancel = cancel});
    const auto release = json::parse(api);
    if (!release || !release->isObject()) fail("The update server sent something unexpected.");
    std::string manifestUrl;
    if (const json::Value* list = release->find("assets"); list && list->isArray())
        for (const auto& a : list->items)
            if (a.str("name") == kManifestName) manifestUrl = a.str("browser_download_url");
    if (manifestUrl.empty()) fail("The latest release has no update information.");
    std::string manifest;
    net::get({.url = manifestUrl, .body = &manifest, .maxBody = 1u << 20, .cancel = cancel});
    return parseRelease(api, manifest);
}

// ------------------------------------------------------------ this installation
#ifdef __ANDROID__
std::string (*checkPackage)(const std::string&) = nullptr;
#endif

const char* kindKey(Kind kind) {
    switch (kind) {
    case Kind::MacBundle: return "macos-arm64";
    case Kind::AppImage: return "linux-appimage";
    case Kind::WindowsPortable: return "windows-portable";
    case Kind::AndroidPackage: return "android-package";
    default: return "";
    }
}

Kind kindFromKey(const std::string& key) {
    for (Kind k : {Kind::AppImage, Kind::WindowsPortable, Kind::MacBundle, Kind::AndroidPackage})
        if (key == kindKey(k)) return k;
    return Kind::Unsupported;
}

Install detectInstall() {
    Install in;
    const fs::path exe = executableDir();
#ifndef __APPLE__
    std::error_code ec;
#endif
    const char* notPackage = "This copy of the launcher was not installed from a release package (a build from source or another "
                             "package). Update it the way you installed it.";
#ifdef _WIN32
    if (exe.empty() || packageKind(exe) != kindKey(Kind::WindowsPortable) || !fs::is_regular_file(exe / "fsw-launcher.exe", ec)) {
        in.reason = notPackage;
        return in;
    }
    in.kind = Kind::WindowsPortable;
    in.target = exe;
    in.staging = exe / ".update";
#elif defined(__APPLE__)
    const auto contents = exe.parent_path();
    const auto app = contents.parent_path();
    if (exe.filename() != "MacOS" || contents.filename() != "Contents" || app.extension() != ".app" ||
        packageKind(contents / "Resources") != kindKey(Kind::MacBundle)) {
        in.reason = notPackage;
        return in;
    }
    in.kind = Kind::MacBundle;
    in.target = app;
    // A unique private sibling is created only when Download is pressed.
#elif defined(__ANDROID__)
    if (!checksAllowed()) {
        in.reason = notPackage;
        return in;
    }
    in.kind = Kind::AndroidPackage;
    in.target = in.staging = launcher::configDir() / "update";
#else
    const std::string appimage = environment("APPIMAGE");
    if (appimage.empty() || !fs::is_regular_file(pathFromUtf8(appimage), ec) || packageKind(exe) != kindKey(Kind::AppImage)) {
        in.reason = notPackage;
        return in;
    }
    in.kind = Kind::AppImage;
    in.target = pathFromUtf8(appimage);
    in.staging = in.target.parent_path() / ".fsw-launcher-update";
#endif
    return in;
}

std::optional<Package> packageFor(const Release& r, const Install& in) {
    if (in.kind == Kind::Unsupported) return std::nullopt;
    std::string key = kindKey(in.kind);
    if (auto u = r.updater.find(key); u != r.updater.end()) key = u->second;
    else return std::nullopt;  // (only kinds the manifest names update themselves)
    auto p = r.packages.find(key);
    if (p == r.packages.end() || p->second.url.empty() || p->second.sha256.size() != 64 || p->second.file.empty() ||
        p->second.file.find_first_of("/\\") != std::string::npos || p->second.file[0] == '.')
        return std::nullopt;
    return p->second;
}

// ------------------------------------------------------------ staging
void savePlan(const Plan& p, const fs::path& file) {
    ini::Document doc;
    doc.set("plan", "kind", kindKey(p.kind));
    doc.set("plan", "source", pathToUtf8(p.source));
    doc.set("plan", "target", pathToUtf8(p.target));
    doc.set("plan", "staging", pathToUtf8(p.staging));
    doc.set("plan", "version", p.version);
    doc.set("plan", "from_version", p.fromVersion);
    if (!ini::writeFileAtomic(file, ini::serialize(doc, "FSW launcher update plan (launcher/core/update.h)"))) fail("Cannot write " + pathToUtf8(file));
}

Plan loadPlan(const fs::path& file) {
    std::string text;
    if (!ini::readFile(file, text)) fail("Cannot read the update plan " + pathToUtf8(file));
    const ini::Document doc = ini::parse(text);
    auto get = [&](const char* key) {
        const std::string* v = doc.find("plan", key);
        return v ? *v : std::string();
    };
    Plan p;
    p.kind = kindFromKey(get("kind"));
    p.source = pathFromUtf8(get("source"));
    p.target = pathFromUtf8(get("target"));
    p.staging = pathFromUtf8(get("staging"));
    p.version = get("version");
    p.fromVersion = get("from_version");
    if (p.kind == Kind::Unsupported || p.source.empty() || p.target.empty() || p.staging.empty()) fail("Invalid update plan");
    return p;
}

Plan stage(const Release& r, Install in, const net::Progress& progress, const std::atomic<bool>* cancel, const Log& log) {
    const auto package = packageFor(r, in);
    if (!package) fail(in.kind == Kind::Unsupported ? in.reason : "The latest release has no package for this kind of installation.");
    std::error_code ec;
#ifndef _WIN32
    if (in.kind == Kind::MacBundle) {
        std::string dir = (in.target.parent_path() / ".fsw-update.XXXXXX").string();
        if (!mkdtemp(dir.data())) fail("Cannot stage the update beside the app. Move it to a writable folder first.");
        in.staging = dir;
    } else
#endif
    {
        fs::remove_all(in.staging, ec);
        fs::create_directories(in.staging, ec);
    }
    if (ec) fail("The launcher cannot write to its folder, so it cannot update itself there [" + pathToUtf8(in.staging.parent_path()) + "]");
    struct StagingCleanup {
        fs::path dir;
        ~StagingCleanup() {
            std::error_code ignored;
            if (!dir.empty()) fs::remove_all(dir, ignored);
        }
    } cleanup{in.staging};
    const fs::path download = in.staging / pathFromUtf8(package->file), part = in.staging / pathFromUtf8(package->file + ".part");
    // (the download, the installer's copy and the installed one)
    if (in.kind == Kind::AndroidPackage && fs::space(in.staging, ec).available < 3 * package->size) fail("Not enough free space for the update.");
    log("Downloading " + package->file + " (" + r.version + ")");
    net::get({.url = package->url, .file = part, .progress = progress, .cancel = cancel});
    if (package->size && fs::file_size(part, ec) != package->size) {
        fail("The download is incomplete. Nothing was changed; try again later.");
    }
    log("Checking SHA-256");
    if (lower(install::hashFile(part, [&](uint64_t) { return !(cancel && cancel->load()); })) != package->sha256) {
        fail(cancel && cancel->load() ? "Cancelled" : "The download is damaged (its SHA-256 does not match the release). Nothing was changed.");
    }
    fs::rename(part, download, ec);
    if (ec) fail("Cannot write the download [" + pathToUtf8(download) + "]");
    Plan plan{in.kind, {}, in.target, in.staging, r.version, currentVersion()};
    if (in.kind == Kind::AppImage) {
        plan.source = download;
        fs::permissions(download, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read |
                                      fs::perms::others_exec, ec);
    } else if (in.kind == Kind::AndroidPackage) {
        plan.source = download;
#ifdef __ANDROID__
        if (const std::string wrong = checkPackage ? checkPackage(download.string()) : "Unsupported"; !wrong.empty()) fail(wrong);
#endif
    } else {
        log("Unpacking");
        std::string error;
        const fs::path unpacked = in.staging / "new";
        if (!zip::unpack(download, unpacked, &error, cancel)) {
            fail("Cannot unpack the update package [" + error + "]");
        }
        fs::remove(download, ec);
        plan.source = onlyFolder(unpacked);
        if (in.kind == Kind::MacBundle) {
            const auto contents = plan.source / "Contents";
            bool ok = plan.source.filename() == "FSWLauncher.app" && packageKind(contents / "Resources") == kindKey(in.kind);
            // zip::unpack writes ordinary files. Only the four known programs need execute permission.
            for (const char* name : {"fsw-launcher", "fsw", "fswth", "ffmpeg"}) {
                const auto file = contents / "MacOS" / name;
                if (!fs::is_regular_file(file, ec)) { ok = false; break; }
                fs::permissions(file, fs::perms::owner_exec | fs::perms::group_exec | fs::perms::others_exec,
                                fs::perm_options::add, ec);
                if (ec) { ok = false; break; }
            }
            if (!ok) {
                fail("The update package has an unexpected layout.");
            }
        } else if (!fs::is_regular_file(plan.source / "fsw-launcher.exe", ec) || packageKind(plan.source) != kindKey(in.kind)) {
            fail("The update package has an unexpected layout.");
        }
    }
    savePlan(plan, in.staging / "plan.ini");
    log("Ready: " + pathToUtf8(plan.source));
    cleanup.dir.clear();
    return plan;
}

// ------------------------------------------------------------ the swap
void apply(const Plan& plan, const Log& log, int attempts) {
    if (plan.kind == Kind::AppImage) return swapAppImage(plan, log);
    if (plan.kind == Kind::MacBundle) {
#ifdef __APPLE__
        if (!signedApp(plan.source)) fail("The new app failed signature verification. The previous version was kept.");
        if (renamex_np(plan.source.c_str(), plan.target.c_str(), RENAME_SWAP))
            fail("Cannot replace the app. The previous version was kept.");
        return;
#else
        fail("This package requires macOS.");
#endif
    }
    if (plan.kind == Kind::AndroidPackage) fail("Android's installer replaces this package.");  // (ui/platform.h installUpdate)
    const fs::path backup = plan.staging / "previous";
    std::error_code ec;
    fs::remove_all(backup, ec);
    swapFolder(plan, backup, log, attempts);
}

void startLauncher(const Plan& plan) {
#ifdef _WIN32
    const fs::path exe = plan.target / "fsw-launcher.exe";
    std::wstring line = L"\"" + exe.wstring() + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    const std::wstring dir = plan.target.wstring();
    if (CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(), &startup, &process)) {
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
    }
#elif defined(__APPLE__)
    auto program = (plan.target / "Contents/MacOS/fsw-launcher").string();
    char* argv[] = {program.data(), nullptr};
    pid_t pid;
    if (posix_spawn(&pid, program.c_str(), nullptr, nullptr, argv, environ))
        std::fprintf(stderr, "Cannot restart %s\n", program.c_str());
#else
    std::string program = plan.target.string();
    const std::string dir = plan.target.parent_path().string();
    char* argv[] = {program.data(), nullptr};
    const pid_t pid = fork();
    if (pid == 0) {
        if (fork() != 0) _exit(0);
        setsid();
        for (int fd = 3; fd < 1024; ++fd) close(fd);
        if (chdir(dir.c_str()) != 0) {
        }
        // (the AppImage runtime sets these again for the new image)
        unsetenv("APPIMAGE");
        unsetenv("APPDIR");
        unsetenv("ARGV0");
        unsetenv("OWD");
        execv(argv[0], argv);
        _exit(127);
    }
    if (pid > 0) {
        int status = 0;
        waitpid(pid, &status, 0);
    }
#endif
}

#ifdef _WIN32
void launchHelper(const Plan& plan, bool restart) {
    const fs::path helper = plan.staging / "helper";
    std::error_code ec;
    fs::remove_all(helper, ec);
    fs::create_directories(helper);
    for (const auto& e : fs::directory_iterator(plan.source)) {
        const std::string name = lower(pathToUtf8(e.path().filename()));
        if (name == "fsw-launcher.exe" || e.path().extension() == ".dll")
            fs::copy_file(e.path(), helper / e.path().filename(), fs::copy_options::overwrite_existing);
    }
    const fs::path exe = helper / "fsw-launcher.exe";
    std::wstring line = L"\"" + exe.wstring() + L"\" --apply-update \"" + (plan.staging / "plan.ini").wstring() + L"\" --wait-pid " +
                        std::to_wstring(GetCurrentProcessId()) + (restart ? L" --restart" : L"");
    STARTUPINFOW startup{};
    startup.cb = sizeof startup;
    PROCESS_INFORMATION process{};
    const std::wstring dir = helper.wstring();
    if (!CreateProcessW(exe.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, dir.c_str(), &startup, &process))
        fail("Cannot start the updater.");
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
}
#endif

int applyMain(const std::vector<std::string>& args) {
    Plan plan;
    uint64_t waitPid = 0;
    bool restart = false;
    int attempts = 40;
    try {
        if (args.size() < 2) fail("usage: --apply-update PLAN [--wait-pid PID] [--restart] [--attempts N]");
        plan = loadPlan(pathFromUtf8(args[1]));
        for (size_t i = 2; i < args.size(); ++i) {
            if (args[i] == "--wait-pid" && i + 1 < args.size()) waitPid = std::stoull(args[++i]);
            else if (args[i] == "--restart") restart = true;
            else if (args[i] == "--attempts" && i + 1 < args.size()) attempts = std::max(1, std::stoi(args[++i]));
            else fail("unknown argument " + args[i]);
        }
    } catch (const std::exception& e) {
        std::cerr << "--apply-update: " << e.what() << "\n";
        return 2;
    }
    std::ofstream logFile(plan.staging / "update.log", std::ios::app);
    const Log log = [&](const std::string& line) {
        logFile << line << std::endl;
        std::cout << line << std::endl;
    };
    // the launcher that started this has a minute to close
    for (int i = 0; waitPid && processAlive(waitPid) && i < 600; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    bool ok = true;
    std::string message;
    if (waitPid && processAlive(waitPid)) {
        ok = false;
        message = "The launcher did not close, so it was not updated.";
        log(message);
    } else {
        try {
            log("Updating " + pathToUtf8(plan.target) + " to " + plan.version);
            apply(plan, log, attempts);
            log("Updated");
        } catch (const std::exception& e) {
            ok = false;
            message = e.what();
            log(message);
        }
    }
    writeResult(plan, ok, message);
    if (restart) startLauncher(plan);
    return ok ? 0 : 1;
}

void finish(const Plan& plan, bool restart) {
#ifdef _WIN32
    try {
        launchHelper(plan, restart);
    } catch (const std::exception& e) {
        writeResult(plan, false, e.what());
        if (restart) startLauncher(plan);
    }
#else
    std::ofstream logFile(plan.staging / "update.log", std::ios::app);
    const Log log = [&](const std::string& line) { logFile << line << std::endl; };
    bool ok = true;
    std::string message;
    try {
        log("Updating " + pathToUtf8(plan.target) + " to " + plan.version);
        apply(plan, log);
        log("Updated");
    } catch (const std::exception& e) {
        ok = false;
        message = e.what();
        log(message);
    }
    writeResult(plan, ok, message);
#ifdef __APPLE__
    // After a successful exchange this private directory contains the old bundle.
    logFile.close();
    std::error_code ec;
    fs::remove_all(plan.staging, ec);
#endif
    if (restart) startLauncher(plan);
#endif
}

// ------------------------------------------------------------ results
fs::path resultFile() { return launcher::configDir() / "update-result.ini"; }

void writeResult(const Plan& plan, bool ok, const std::string& message) {
    ini::Document doc;
    doc.set("update", "ok", ok ? "1" : "0");
    doc.set("update", "version", plan.version);
    doc.set("update", "from_version", plan.fromVersion);
    doc.set("update", "message", message);
    std::error_code ec;
    fs::create_directories(resultFile().parent_path(), ec);
    ini::writeFileAtomic(resultFile(), ini::serialize(doc, "The launcher's last self-update (launcher/core/update.h)"));
}

std::optional<Result> takeResult() {
    std::string text;
    if (!ini::readFile(resultFile(), text)) return std::nullopt;
    std::error_code ec;
    fs::remove(resultFile(), ec);
    const ini::Document doc = ini::parse(text);
    auto get = [&](const char* key) {
        const std::string* v = doc.find("update", key);
        return v ? *v : std::string();
    };
    Result r;
    r.ok = get("ok") == "1";
    r.version = get("version");
    r.fromVersion = get("from_version");
    r.message = get("message");
    if (r.version.empty()) return std::nullopt;
#ifdef __ANDROID__
    if (r.ok && compareVersions(currentVersion(), r.version) < 0) r.ok = false, r.message = "The update was not installed.";
#endif
    return r;
}

void cleanup(const Install& in) {
    if (in.staging.empty()) return;
    std::error_code ec;
    if (fs::exists(in.staging, ec)) fs::remove_all(in.staging, ec);
}
}  // namespace fsw::update
