#pragma once
// Cross-save on WarriorSpy (owner 2026-12-15): one cloud slot per account holding one whole profile (its record,
// checkpoints and replays: CProfileManager::PackProfile; device settings stay on the device). The requests run on
// the encrypted account channel with the account's name and password (network/account.h cloudRequest); these
// calls block and run on a worker thread of the profile menu (ui/shell.cpp).
#include "network/account.h"

#include <cstdint>
#include <string>
#include <vector>

namespace fsw::crosssave {
struct Result {
    warriorspy::AccountStatus status = warriorspy::AccountStatus::BadRequest;
    std::string error;  // a connection / protocol failure (status stays BadRequest)
    bool present = false;
    warriorspy::CloudInfo cloud;
    std::vector<uint8_t> bundle;  // Download
    bool ok() const { return error.empty() && status == warriorspy::AccountStatus::Ok; }
};
// This build's platform name as the slot records it ("Linux", "Windows", "macOS", "Android", "PS Vita")
const char* Platform();
Result Info(const std::string& nick, const std::string& password);
Result Upload(const std::string& nick, const std::string& password, const std::vector<uint8_t>& bundle,
              const std::string& profile, int64_t saved);
Result Download(const std::string& nick, const std::string& password);
// "2026-12-15 21:04" in local time ("-" for 0)
std::string FormatTime(int64_t unixSeconds);
}
