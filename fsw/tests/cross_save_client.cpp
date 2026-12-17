// One device for the cross-save test (tools/warriorspy/crosssave.py runs two of these, each with its own HOME and
// save folder, against a local WarriorSpy server):
//   cross_save_client <server> --known FILE --saves DIR <nick> <pass> <command> [profile]
//   info                 prints "info <present 0/1> <size> <profile> <saved> <platform> <version>"
//   upload <profile>     packs the profile (ui/profile.h PackProfile) and uploads it: "uploaded <bytes> <files>"
//   download             downloads and installs the account's profile: "installed <profile> <index> <bytes>"
//   pack <profile> [out] no server: "packed <bytes> <files>" (the size the slot would hold); `out`: the bundle
// Every refusal prints "status <n> <message>" and exits 2; a connection failure prints "error <what>" and exits 3.
#include "mmi/system.h"
#include "network/account.h"
#include "network/warriorspy.h"
#include "ui/cross_save.h"
#include "ui/profile.h"

#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace ws = fsw::warriorspy;

namespace {
int report(const fsw::crosssave::Result& r) {
    if (!r.error.empty()) {
        std::cout << "error " << r.error << std::endl;
        return 3;
    }
    std::cout << "status " << int(r.status) << ' ' << ws::accountMessage(r.status) << std::endl;
    return 2;
}
}  // namespace

int main(int argc, char** argv) {
    std::vector<std::string> args(argv + 1, argv + argc);
    if (args.empty()) return 1;
    ws::host = args[0];
    args.erase(args.begin());
    while (args.size() >= 2 && args[0].starts_with("--")) {
        if (args[0] == "--known") ws::knownServers = args[1];
        else if (args[0] == "--saves") CProfileManager::SetSaveRoot(args[1]);
        else return 1;
        args.erase(args.begin(), args.begin() + 2);
    }
    if (args.size() < 3) return 1;
    const std::string nick = args[0], password = args[1], command = args[2];
    MMI::SetVSyncHook([] { return false; });
    CProfileManager* pm = CProfileManager::Get();
    pm->ReadProfileInfo(false);
    if ((command == "upload" && args.size() == 4) || (command == "pack" && (args.size() == 4 || args.size() == 5))) {
        const int i = pm->FindProfile(args[3].c_str());
        if (i < 0) {
            std::cout << "error no profile " << args[3] << std::endl;
            return 3;
        }
        int64_t saved = 0;
        const auto bundle = pm->PackProfile(i, &saved);
        size_t files = 0;
        CProfile peek;
        if (bundle.empty() || !CProfileManager::PeekBundle(bundle, &peek, &files)) {
            std::cout << "error cannot pack " << args[3] << std::endl;
            return 3;
        }
        if (command == "pack") {
            if (args.size() == 5)
                std::ofstream(args[4], std::ios::binary)
                    .write(reinterpret_cast<const char*>(bundle.data()), std::streamsize(bundle.size()));
            std::cout << "packed " << bundle.size() << ' ' << files << std::endl;
            return 0;
        }
        const auto r = fsw::crosssave::Upload(nick, password, bundle, pm->Profile(i).name, saved);
        if (!r.ok()) return report(r);
        std::cout << "uploaded " << bundle.size() << ' ' << files << std::endl;
        return 0;
    }
    if (command == "info" && args.size() == 3) {
        const auto r = fsw::crosssave::Info(nick, password);
        if (!r.ok()) return report(r);
        std::cout << "info " << (r.present ? 1 : 0) << ' ' << r.cloud.size << ' ' << r.cloud.profile << ' '
                  << r.cloud.saved << ' ' << r.cloud.platform << ' ' << r.cloud.version << std::endl;
        return 0;
    }
    if (command == "download" && args.size() == 3) {
        const auto r = fsw::crosssave::Download(nick, password);
        if (!r.ok()) return report(r);
        const int i = pm->InstallProfile(r.bundle);
        if (i < 0) {
            std::cout << "error install " << i << std::endl;
            return 3;
        }
        std::cout << "installed " << pm->Profile(i).name << ' ' << i << ' ' << r.bundle.size() << std::endl;
        return 0;
    }
    return 1;
}
