// fsw-launcher: the Full Spectrum Warrior launcher. Without arguments it opens the window (ui/app.cpp); the headless
// commands below serve scripts and tests. Exit codes (also in launcher/README.md):
//   0 done / install verified        1 verification failed (missing, incomplete or damaged install)
//   2 bad command line               3 disc image rejected (not the supported disc, unreadable, damaged)
//   4 I/O error or not enough space  5 cancelled (SIGINT/SIGTERM)
#include <atomic>
#include <chrono>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <thread>
#include <vector>

#include "core/install.h"
#include "core/assets.h"
#include "core/prepare.h"
#include "core/epilogue3.h"
#include "core/upgrade.h"
#include "core/vita.h"
#include "core/process.h"
#include "platform/fs_util.h"
#include "core/settings.h"
#ifndef __ANDROID__
#include "core/update.h"
#endif
#include "version.h"

#ifdef FSW_LAUNCHER_GUI
#include "ui/app.h"
#endif

namespace {
namespace fs = std::filesystem;
using namespace fsw;

enum Exit { kOk = 0, kVerifyFailed = 1, kUsage = 2, kDiscRejected = 3, kIoError = 4, kCancelled = 5 };

std::atomic<bool> g_interrupted{ false };
extern "C" void onSignal(int) { g_interrupted = true; }

void usage(std::FILE* out) {
    std::fprintf(out,
                 "fsw-launcher %s: Full Spectrum Warrior launcher\n"
                 "\n"
                 "  fsw-launcher                                 open the launcher window\n"
                 "  fsw-launcher --install <iso|GOG.exe|PC folder> [--dest <dir>] [--keep-plain] [--compress ...]\n"
                 "                                               install or repair from a local source, then pack it\n"
                 "                                               into the native packages (as --pack; --keep-plain or\n"
                 "                                               the launcher's \"Keep plain files\": no pack step). The\n"
                 "                                               default folder is the one in the settings\n"
                 "                                               (Ten Hammers: an Xbox or PS2 image, Steam's folder, GOG's installer;\n"
                 "                                               it has its own install folder and stays plain files)\n"
                 "  fsw-launcher --prepare [<dir>]              rebuild prepared level graphics from this install\n"
                 "  fsw-launcher --verify-vita <data/FSW or data/FSWTH>\n"
                 "  fsw-launcher --prepare-vita <install> <output>     the Vita's data folder of either game\n"
                 "  fsw-launcher --verify [<dir>]                check every installed file against the manifest\n"
                 "  fsw-launcher --repair [<dir>] [--source <iso|folder|GOG.exe>]...\n"
                 "                                               repair the install from every source it was made from\n"
                 "                                               (an upgraded install: the release it has and the ones\n"
                 "                                               it was upgraded with; the paths it recorded, or --source)\n"
                 "  fsw-launcher --check <source>                identify the source\n"
                 "  fsw-launcher --uninstall [<dir>]             remove the installed files\n"
                 "  fsw-launcher --pack [<dir>] [--compress none|media|all] [--target desktop|android|vita --out <dir>]\n"
                 "                                               convert an install into the native packages (shared\n"
                 "                                               library + per-level packages); default media: only\n"
                 "                                               the streamed audio / video packages are compressed;\n"
                 "                                               --target vita writes the Vita data folder (as\n"
                 "                                               --prepare-vita) to --out\n"
                 "  fsw-launcher --extract-assets [<folder>] [--data <dir>] [--kinds textures,sounds,text,config,files|all]\n"
                 "                                               the game's assets as editable files (PNG, WAV, text,\n"
                 "                                               .ini); default folder <install>/mods/edit\n"
                 "  fsw-launcher --rebuild-assets [<folder>...] [--data <dir>]\n"
                 "                                               the edited files into the install's override packages;\n"
                 "                                               default: every <install>/mods/<name>, then mods/edit\n"
                 "  fsw-launcher --upgrade-with <source> [--dest <dir>] [--preview] [--keep-plain] [--compress ...]\n"
                 "                                               upgrade the one install with another release you own\n"
                 "                                               (disc image, PC folder, GOG installer or an older\n"
                 "                                               launcher's install folder): every level, texture, model\n"
                 "                                               and sound that is better there, every level the install\n"
                 "                                               lacks (epilogues); --preview lists the gains only\n"
                 "  fsw-launcher --import-epilogue3 <PS2 install> [--dest <dir>]\n"
                 "                                               the same as --upgrade-with <PS2 install>\n"
                 "  fsw-launcher --print-manifest <iso>          write the manifest header for a disc (developers)\n"
                 "  fsw-launcher --check-update                  look for a newer release (release packages do this at\n"
                 "                                               start; FSW_UPDATE_URL points it at a test server)\n"
                 "  fsw-launcher --update [--restart]            the same, then download, check and install it in place\n"
                 "                                               (AppImage, Mac app, Windows portable). On Windows the swap\n"
                 "                                               finishes after exit. Use --restart to reopen the launcher.\n"
                 "  fsw-launcher --quiet ...                     no progress lines\n"
                 "\n"
                 "Exit codes: 0 ok, 1 verification failed, 2 usage, 3 disc image rejected, 4 I/O error or no space,\n"
                 "5 cancelled.\n",
                 VersionString());
}

// One progress line on stderr, at most every 250 ms (and at the end of each file).
class ProgressPrinter {
public:
    explicit ProgressPrinter(bool quiet) : m_quiet(quiet) {}
    bool operator()(const install::Progress& p) {
        if (g_interrupted) return false;
        if (m_quiet) return true;
        const auto now = std::chrono::steady_clock::now();
        if (p.file == m_lastFile && now - m_last < std::chrono::milliseconds(250)) return true;
        m_last = now;
        m_lastFile = p.file;
        static const char* phases[] = { "check", "copy", "verify", "finish" };
        static const char* packPhases[] = { "pack", "pack", "pack-verify", "pack-finish" };
        const double percent = p.bytesTotal ? 100.0 * double(p.bytesDone) / double(p.bytesTotal) : 100.0;
        std::fprintf(stderr, "[%5.1f%%] %-6s %zu/%zu %s\n", percent,
                     p.preparing ? "prepare" : (p.packing ? packPhases : phases)[static_cast<int>(p.phase)],
                     std::min(p.fileIndex + 1, p.fileCount), p.fileCount, p.file.c_str());
        return true;
    }

private:
    bool m_quiet;
    std::chrono::steady_clock::time_point m_last{};
    std::string m_lastFile = "\x01";
};

fs::path settingsInstallDir() {
    auto s = launcher::loadLauncherSettings();
    launcher::migrateInstall(s);  // an older launcher's per-release folder becomes the one install
    return launcher::dataDir(s);
}

int runVerify(const fs::path& dir, bool quiet) {
    ProgressPrinter printer(quiet);
    const auto progress = [&](const install::Progress& p) { return printer(p); };
    const install::VerifyReport report = install::holdsTh(dir) ? install::verifyAll(dir, progress)
                                                               : install::verify(dir, progress, install::installedManifest(dir));
    for (const install::FileState& f : report.bad) {
        static const char* kinds[] = { "ok", "missing", "wrong size", "wrong SHA-256" };
        std::printf("BAD  %s (%s)\n", f.path.c_str(), kinds[static_cast<int>(f.kind)]);
    }
    std::printf("%s: %s\n", dir.string().c_str(), install::describe(report).c_str());
    if (report.kind == install::VerifyReport::Kind::Cancelled) return kCancelled;
    const auto imported = install::checkImportedLevels(dir, true, [&](const install::Progress& p) { return printer(p); });
    if (imported.kind != install::VerifyReport::Kind::NotInstalled) {
        for (const auto& f : imported.bad) std::printf("BAD  PS2/%s\n", f.path.c_str());
        std::printf("PS2 levels: %s\n", install::describe(imported).c_str());
        if (imported.kind == install::VerifyReport::Kind::Cancelled) return kCancelled;
        if (imported.kind != install::VerifyReport::Kind::Ok) return kVerifyFailed;
    }
    return report.kind == install::VerifyReport::Kind::Ok ? kOk : kVerifyFailed;
}

// --repair: every source the install was made from (upgrade.h repair); --install of the primary's source into an
// upgraded install goes here too, so the PS2 levels are repaired as well.
int runRepair(const fs::path& dir, const std::vector<fs::path>& sources, const install::InstallOptions& options, bool quiet) {
    ProgressPrinter printer(quiet);
    const auto start = std::chrono::steady_clock::now();
    for (const auto& s : install::repairSources(dir))
        std::printf("%s%s: %s\n", s.release->name, s.levels ? " (PS2 levels)" : "",
                    s.path.empty() ? "source not recorded" : s.path.string().c_str());
    std::string packNote;
    const auto r = install::repair(dir, sources, options, [&](const install::Progress& p) { return printer(p); }, &packNote);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%s (%zu written, %.1f MB in %.1f s)\n", r.message.c_str(), r.filesWritten, double(r.bytesWritten) / (1 << 20), seconds);
    switch (r.status) {
    case install::Status::Ok: return kOk;
    case install::Status::Cancelled: return kCancelled;
    case install::Status::DiscRejected: return kDiscRejected;
    case install::Status::BadData: return kVerifyFailed;
    default: return kIoError;
    }
}

// The pack step's options for an install or import: the settings' "Keep plain files", --keep-plain, --compress.
bool installOptions(const std::string& compress, bool keepPlain, install::InstallOptions& options) {
    options.keepPlain = keepPlain || launcher::loadLauncherSettings().keepPlainFiles;
    if (compress == "none") options.pack.compress = install::PackOptions::Compress::None;
    else if (compress == "all") options.pack.compress = install::PackOptions::Compress::All;
    else if (!compress.empty() && compress != "media") return false;
    return true;
}

// --upgrade-with (and --import-epilogue3, its old name for a PS2 install as the source): the preview, then the upgrade.
// Without a folder the source tells which game's install it is for.
int runUpgrade(const fs::path& source, const fs::path& dest, const install::InstallOptions& options, bool preview, bool quiet) {
    const bool th = dest.empty() ? install::holdsTh(source) || install::checkDisc(source, install::thManifest()).kind == install::DiscCheck::Kind::Supported
                                 : install::holdsTh(dest);
    const fs::path dir = !dest.empty() ? dest : th ? launcher::thInstallDir(launcher::loadLauncherSettings()) : settingsInstallDir();
    const install::UpgradeSource src = install::identifyUpgradeSource(source, th);
    if (!src.release) {
        std::printf("%s\n", src.error.c_str());
        return kDiscRejected;
    }
    const install::InstallState state = install::installState(dir);
    if (!state.primary) {
        std::printf("%s: no verified install to upgrade.\n", dir.string().c_str());
        return kVerifyFailed;
    }
    const install::UpgradePlan plan = install::planUpgrade(state, *src.release);
    const std::string language = launcher::loadGameSettings().effectiveLanguage();
    std::printf("Install: %s%s. Source: %s%s.\n", state.primary->name, state.imported ? " (+ PS2 levels)" : "",
                src.release->name, src.installFolder ? " (install folder)" : "");
    if (!plan.worthwhile()) {
        std::printf("%s\n", plan.blocked.starts_with("Nothing") ? install::nothingToGainText(language).c_str() : plan.blocked.c_str());
        return preview ? kOk : kDiscRejected;
    }
    std::printf("What you gain:\n");
    for (const auto& line : install::describeGains(plan, language)) std::printf("  %s\n", line.c_str());
    if (preview) return kOk;
    ProgressPrinter printer(quiet);
    auto progress = [&](const install::Progress& p) { return printer(p); };
    const uint64_t before = install::folderBytes(dir);
    const auto start = std::chrono::steady_clock::now();
    std::string packNote;
    const auto r = install::upgrade(source, dir, options, progress, nullptr, &packNote);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%s (%.1f s; install %.1f MB -> %.1f MB)\n", r.message.c_str(),
                seconds, double(before) / (1 << 20), double(install::folderBytes(dir)) / (1 << 20));
    switch (r.status) {
    case install::Status::Ok: return kOk;
    case install::Status::Cancelled: return kCancelled;
    case install::Status::DiscRejected: return kDiscRejected;
    case install::Status::BadData: return kVerifyFailed;
    default: return kIoError;
    }
}

int runPack(const fs::path& dir, const std::string& compress, bool quiet) {
    ProgressPrinter printer(quiet);
    const auto start = std::chrono::steady_clock::now();
    install::PackOptions options;
    if (compress == "none") options.compress = install::PackOptions::Compress::None;
    else if (compress == "all") options.compress = install::PackOptions::Compress::All;
    else if (!compress.empty() && compress != "media") return usage(stderr), kUsage;
    auto progress = [&](const install::Progress& p) { return printer(p); };
    const auto packed = install::pack(dir, options, progress);
    install::Result r{packed.status, packed.message};
    if (launcher::loadGameSettings().prepared) r = install::finishPrepared(std::move(r), dir, progress);
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%s (%.1f s)\n", r.message.c_str(), seconds);
    switch (r.status) {
    case install::Status::Ok: return kOk;
    case install::Status::Cancelled: return kCancelled;
    case install::Status::BadData: return kVerifyFailed;
    default: return kIoError;
    }
}

// --extract-assets / --rebuild-assets: the runtime does the work (it has the importers), with its output on ours.
int runAssetTool(const std::vector<std::string>& args) {
    const bool extract = args[0] == "--extract-assets";
    fs::path dir;
    std::string kinds;
    std::vector<fs::path> folders;
    for (size_t i = 1; i < args.size(); ++i) {
        if (args[i] == "--data" && i + 1 < args.size()) dir = pathFromUtf8(args[++i]);
        else if (args[i] == "--kinds" && i + 1 < args.size() && extract) kinds = args[++i];
        else if (args[i].rfind("--", 0) == 0) return usage(stderr), kUsage;
        else folders.push_back(pathFromUtf8(args[i]));
    }
    if (dir.empty()) dir = settingsInstallDir();
    std::error_code ec;
    if (extract && folders.size() > 1) return usage(stderr), kUsage;
    if (!fs::is_regular_file(dir / "fsw_install.ini", ec)) {
        std::fprintf(stderr, "%s: no installed game\n", pathToUtf8(dir).c_str());
        return kIoError;
    }
    if (folders.empty()) folders = extract ? std::vector<fs::path>{install::editFolder(dir)} : install::modFolders(dir);
    if (folders.empty()) {
        std::fprintf(stderr, "nothing to rebuild: extract the assets first (--extract-assets)\n");
        return kUsage;
    }
    const fs::path runtime = launcher::findRuntime(launcher::loadLauncherSettings());
    if (runtime.empty()) {
        std::fprintf(stderr, "the game runtime (fsw) was not found next to the launcher\n");
        return kIoError;
    }
    launcher::ChildProcess child;
    std::string error;
    if (!child.start(runtime, extract ? install::extractArguments(dir, folders[0], kinds) : install::rebuildArguments(dir, folders),
                     &error)) {
        std::fprintf(stderr, "%s\n", error.c_str());
        return kIoError;
    }
    while (child.running()) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    return child.exitCode() == 0 ? kOk : child.exitCode() == 2 ? kUsage : kIoError;
}

int installResult(const install::Result& r, std::chrono::steady_clock::time_point start) {
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::printf("%s (%zu written, %zu kept, %.1f MB in %.1f s)\n", r.message.c_str(), r.filesWritten, r.filesKept,
                double(r.bytesWritten) / (1 << 20), seconds);
    switch (r.status) {
    case install::Status::Ok: break;
    case install::Status::Cancelled: return kCancelled;
    case install::Status::DiscRejected:
    case install::Status::BadData: return kDiscRejected;
    case install::Status::NoSpace:
    case install::Status::IoError:
    case install::Status::Busy: return kIoError;
    }
    return kOk;
}

int runInstall(const fs::path& iso, const fs::path& dest, const install::InstallOptions& options, bool quiet) {
    ProgressPrinter printer(quiet);
    const auto start = std::chrono::steady_clock::now();
    // Ten Hammers' files tell themselves apart: its folder, image or installer goes into its own install folder.
    if (install::checkDisc(iso, install::thManifest()).kind == install::DiscCheck::Kind::Supported) {
        const auto progress = [&](const install::Progress& p) { return printer(p); };
        const fs::path folder = dest.empty() ? launcher::thInstallDir(launcher::loadLauncherSettings()) : dest;
        if (install::hasUpgradeRecord(folder) && install::holdsTh(folder)) return runRepair(folder, {iso}, options, quiet);
        auto r = install::install(iso, folder, progress, install::thManifest());
        if (options.prepareGraphics) r = install::finishPrepared(std::move(r), folder, progress);
        return installResult(r, start);
    }
    const auto check = install::checkDisc(iso);
    const auto folder = dest.empty() ? settingsInstallDir() : dest;
    if (check.kind == install::DiscCheck::Kind::Supported) {
        const install::InstallState state = install::installState(folder);
        if (state.primary && &state.primary->manifest() != &check.dataManifest()) {
            std::printf("%s holds %s already: upgrade it with this release instead (--upgrade-with).\n",
                        folder.string().c_str(), state.primary->name);
            return kDiscRejected;
        }
    }
    if (install::hasUpgradeRecord(folder)) return runRepair(folder, {iso}, options, quiet);
    const install::Result r = install::installPacked(iso, folder, options, [&](const install::Progress& p) { return printer(p); });
    const int code = installResult(r, start);
    if (code == kOk) {
        // Remember the image, like an install from the window does.
        launcher::LauncherSettings s = launcher::loadLauncherSettings();
        std::error_code ec;
        s.lastImage = fs::absolute(iso, ec);
        launcher::saveLauncherSettings(s);
    }
    return code;
}

#ifndef __ANDROID__
// --check-update / --update [--restart] (launcher/core/update.h). 0 done (up to date or updated), 1 the update failed
// (the old version kept), 4 the check failed (offline, no update information).
int runUpdate(bool install, bool restart) {
    namespace up = update;
    std::printf("fsw-launcher %s\n", VersionLabel().c_str());
    up::Release release;
    try {
        release = up::fetchLatest();
    } catch (const std::exception& e) {
        std::printf("Cannot check for updates: %s\n", e.what());
        return kIoError;
    }
    const std::string current = up::currentVersion();
    const bool newer = up::compareVersions(release.version, current) > 0;
    std::printf("latest release %s (%s)%s\n", release.version.c_str(), release.date.c_str(),
                newer ? ": newer than this version" : ": this version is up to date");
    const up::Install in = up::detectInstall();
    if (in.kind == up::Kind::Unsupported) std::printf("%s\n", in.reason.c_str());
    else if (auto p = up::packageFor(release, in)) std::printf("package for this %s: %s (%llu bytes)\n", up::kindKey(in.kind), p->file.c_str(),
                                                               static_cast<unsigned long long>(p->size));
    else std::printf("the release has no package for this %s\n", up::kindKey(in.kind));
    if (!install || !newer) return kOk;
    up::Plan plan;
    try {
        plan = up::stage(release, in, {}, nullptr, [](const std::string& line) { std::printf("%s\n", line.c_str()); });
    } catch (const std::exception& e) {
        std::printf("Update failed: %s\n", e.what());
        return kVerifyFailed;
    }
#ifdef _WIN32
    up::finish(plan, restart);
    std::printf("staged; the updater finishes after this program exits\n");
    return kOk;
#else
    up::finish(plan, restart);
    const auto result = up::takeResult();
    if (!result || !result->ok) {
        std::printf("Update failed: %s\n", result ? result->message.c_str() : "no result");
        return kVerifyFailed;
    }
    std::printf("updated to %s\n", plan.version.c_str());
    return kOk;
#endif
}
#endif
}  // namespace

int main(int argc, char** argv) {
#ifndef __ANDROID__
    // test hook (tools/release/test_update.py): with a test update server set, note every start and its version, so a
    // test sees the updated launcher come back
    if (const char* started = std::getenv("FSW_UPDATE_TEST_STARTED"); started && *started && std::getenv(update::kApiUrlEnv)) {
        if (std::FILE* f = std::fopen(started, "a")) {
            std::fprintf(f, "started %s\n", update::currentVersion().c_str());
            std::fclose(f);
        }
    }
    // the Windows updater (a copy of the new launcher in <package>\.update\helper) and tests: before anything else
    if (argc >= 3 && !std::strcmp(argv[1], "--apply-update")) return update::applyMain(std::vector<std::string>(argv + 1, argv + argc));
#endif
    if (argc == 3 && !std::strcmp(argv[1], "--verify-vita")) {
        const fs::path root = argv[2];
        std::ifstream file(root / vita::inventory, std::ios::binary);
        const auto hash = [&](const std::string& path) { return install::hashFile(root / path); };
        bool ok = vita::verify(file, hash);
        if (!ok) file.clear(), file.seekg(0), ok = vita::verifyTh(file, hash);
        std::puts(ok ? "Vita data verified." : "Missing, incompatible or damaged Vita data.");
        return ok ? kOk : kVerifyFailed;
    }
    if (argc == 4 && !std::strcmp(argv[1], "--prepare-vita")) {
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
        auto result = vita::prepare(argv[2], argv[3], [](const auto&) { return !g_interrupted; });
        std::puts(result.message.c_str());
        return result.status == install::Status::Ok ? kOk :
               result.status == install::Status::Cancelled ? kCancelled : kIoError;
    }
    if (argc >= 2 && (!std::strcmp(argv[1], "--extract-assets") || !std::strcmp(argv[1], "--rebuild-assets")))
        return runAssetTool(std::vector<std::string>(argv + 1, argv + argc));
    std::vector<std::string> args(argv + 1, argv + argc);
    bool quiet = false, keepPlain = false;
    bool preview = false;
    std::string command, compress, commandArg, dest, target, out;
    std::vector<std::string> guiArgs;
    std::vector<fs::path> repairFrom;
    for (size_t i = 0; i < args.size(); ++i) {
        const std::string& a = args[i];
        auto next = [&](bool optional) -> std::string {
            if (i + 1 < args.size() && (optional ? args[i + 1].rfind("--", 0) != 0 : true)) return args[++i];
            return {};
        };
        if (a == "--help" || a == "-h") {
            usage(stdout);
            return kOk;
        } else if (a == "--version") {
            std::printf("fsw-launcher %s\n", VersionLabel().c_str());
            return kOk;
#ifndef __ANDROID__
        } else if (a == "--check-update" || a == "--update") {
            bool restart = false;
            for (size_t j = i + 1; j < args.size(); ++j) {
                if (args[j] == "--restart" && a == "--update") restart = true;
                else return usage(stderr), kUsage;
            }
            return runUpdate(a == "--update", restart);
#endif
        } else if (a == "--quiet") {
            quiet = true;
        } else if (a == "--keep-plain") {
            keepPlain = true;
        } else if (a == "--preview") {
            preview = true;
        } else if (a == "--install" || a == "--check" || a == "--install-iso" || a == "--check-iso" || a == "--print-manifest") {
            if (!command.empty()) return usage(stderr), kUsage;
            command = a;
            commandArg = next(false);
            if (commandArg.empty()) return usage(stderr), kUsage;
        } else if (a == "--target" || a == "--out") {
            (a == "--target" ? target : out) = next(false);
            if ((a == "--target" ? target : out).empty()) return usage(stderr), kUsage;
        } else if (a == "--compress") {
            compress = next(false);
            if (compress.empty()) return usage(stderr), kUsage;
        } else if (a == "--import-epilogue3" || a == "--upgrade-with") {
            if (!command.empty()) return usage(stderr), kUsage;
            command = a;
            commandArg = next(false);
            if (commandArg.empty()) return usage(stderr), kUsage;
        } else if (a == "--source") {
            const std::string s = next(false);
            if (s.empty()) return usage(stderr), kUsage;
            repairFrom.push_back(s);
        } else if (a == "--prepare" || a == "--verify" || a == "--uninstall" || a == "--pack" || a == "--repair") {
            if (!command.empty()) return usage(stderr), kUsage;
            command = a;
            commandArg = next(true);
        } else if (a == "--dest") {
            dest = next(false);
            if (dest.empty()) return usage(stderr), kUsage;
        } else {
            guiArgs.push_back(a);
        }
    }

    if (!command.empty()) {
        if (!guiArgs.empty()) {
            std::fprintf(stderr, "unknown argument: %s\n", guiArgs.front().c_str());
            return kUsage;
        }
        std::signal(SIGINT, onSignal);
        std::signal(SIGTERM, onSignal);
        install::InstallOptions options;
        options.prepareGraphics = launcher::loadGameSettings().prepared;
        if (!installOptions(compress, keepPlain, options)) return usage(stderr), kUsage;
        if (command == "--install" || command == "--install-iso") return runInstall(commandArg, dest, options, quiet);
        if (command == "--import-epilogue3" || command == "--upgrade-with")
            return runUpgrade(commandArg, dest, options, preview, quiet);
        if (preview) return usage(stderr), kUsage;
        if (!dest.empty()) return usage(stderr), kUsage;
        if (command == "--repair")
            return runRepair(commandArg.empty() ? settingsInstallDir() : fs::path(commandArg), repairFrom, options, quiet);
        if (!repairFrom.empty()) return usage(stderr), kUsage;
        if (command == "--prepare") {
            ProgressPrinter print(quiet);
            const auto result = install::prepare(commandArg.empty() ? settingsInstallDir() : fs::path(commandArg),
                                                  [&](const auto& p) { return print(p); });
            std::puts(result.message.c_str());
            return result.status == install::Status::Ok ? kOk :
                   result.status == install::Status::Cancelled ? kCancelled : kIoError;
        }
        if (command == "--pack") {
            const fs::path dir = commandArg.empty() ? settingsInstallDir() : fs::path(commandArg);
            // notes/ASSETS.md section 5: desktop and Android read the same packages; the Vita gets its own layout
            if (target == "vita") {
                if (out.empty()) return usage(stderr), kUsage;
                auto result = vita::prepare(dir, out, [](const auto&) { return !g_interrupted; });
                std::puts(result.message.c_str());
                return result.status == install::Status::Ok ? kOk : result.status == install::Status::Cancelled ? kCancelled : kIoError;
            }
            if (!target.empty() && target != "desktop" && target != "android") return usage(stderr), kUsage;
            return runPack(dir, compress, quiet);
        }
        if (command == "--verify") return runVerify(commandArg.empty() ? settingsInstallDir() : fs::path(commandArg), quiet);
        if (command == "--uninstall") {
            const fs::path dir = commandArg.empty() ? settingsInstallDir() : fs::path(commandArg);
            std::string error;
            if (!install::uninstall(dir, &error, install::installedManifest(dir))) {
                std::fprintf(stderr, "%s\n", error.c_str());
                return kIoError;
            }
            std::printf("Removed the install in %s.\n", dir.string().c_str());
            return kOk;
        }
        if (command == "--check" || command == "--check-iso") {
            install::DiscCheck check = install::checkDisc(commandArg, install::thManifest());
            if (check.kind != install::DiscCheck::Kind::Supported) check = install::checkDisc(commandArg);
            std::printf("%s\n", install::describe(check).c_str());
            return check.kind == install::DiscCheck::Kind::Supported ? kOk : kDiscRejected;
        }
        if (command == "--print-manifest") {
            std::string out, error;
            if (!install::writeManifestHeader(commandArg, out, &error)) {
                std::fprintf(stderr, "%s\n", error.c_str());
                return kDiscRejected;
            }
            std::fputs(out.c_str(), stdout);
            return kOk;
        }
    }
#ifdef FSW_LAUNCHER_GUI
    return fsw::ui::runApp(guiArgs);
#else
    if (!guiArgs.empty()) std::fprintf(stderr, "unknown argument: %s\n", guiArgs.front().c_str());
    usage(stderr);
    return kUsage;
#endif
}
