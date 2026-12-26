#pragma once
// A profile kept at WarriorSpy: one for each account, apart from the first game's (loadsave/profile_bundle.h is what is
// sent). Nothing here waits: a request works on a thread of its own, with a file in the user's folder instead of memory.
#include <filesystem>
#include <memory>
#include <string>

#include "fsw/network/account.h"
#include "fswth/loadsave/profile_bundle.h"

namespace fswth::cloud_save {

struct Answer {
    bool bReached = false;      // false: no server, or the transfer broke off
    bool bUnavailable = false;  // the server would put it into the first game's slot, or doesn't know the title: nothing was sent
    fsw::warriorspy::AccountStatus status = fsw::warriorspy::AccountStatus::BadRequest;
    bool bPresent = false;
    fsw::warriorspy::CloudInfo info;
    bool bUnreadable = false;   // the profile here can't be read now: nothing was sent
    // A download: what is in it, unpacked and checked, for profile_bundle::Install
    profile_bundle::Result unpacked = profile_bundle::Result::Failed;
    CProfile profile;
    std::filesystem::path folder;
};

// Dropped before it is done, it breaks off and leaves nothing behind.
class Request {
public:
    static std::unique_ptr<Request> Ask();
    static std::unique_ptr<Request> Upload(profile_bundle::Source source);
    static std::unique_ptr<Request> Download();
    ~Request();
    Request(const Request &) = delete;
    bool IsDone() const;
    int GetPercent() const;
    Answer &GetAnswer();  // once it is done

private:
    struct State;
    using Work = void (*)(State &state, const std::string &server);
    explicit Request(std::shared_ptr<State> state) : _state(std::move(state)) {}
    static std::unique_ptr<Request> Start(std::shared_ptr<State> state, Work work);
    std::shared_ptr<State> _state;
};

// Whether an account can be asked for: the one that is signed in, or the one this device signs in by itself
bool HasAccount();
// The server refused it. True: it was this device's key, and a sign-in with the password makes another one.
bool ForgetAccount();
// The other title's profile: a server that doesn't keep them apart
bool IsForeign(const fsw::warriorspy::CloudInfo &info);
// What the server shows of a profile's name: its first 15 letters
std::string GetLabel(const wchar *name);

}  // namespace fswth::cloud_save
