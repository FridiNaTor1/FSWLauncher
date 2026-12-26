#include "fswth/network/cloud_save.h"

#include <atomic>
#include <chrono>
#include <cstdio>
#include <mutex>
#include <optional>
#include <random>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include "engine/platform/file_time.h"
#include "engine/platform/fs_util.h"
#include "engine/platform/log.h"
#include "engine/platform/sha256.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/files.h"
#include "network/account_store.h"
#include "network/socket.h"
#include "network/warriorspy.h"

namespace fswth::cloud_save {

namespace fs = std::filesystem;
namespace spy = fsw::warriorspy;
using spy::AccountStatus;
using spy::CloudOp;

static constexpr char TEMPORARY[] = ".cloud-", VERSION_MARK[] = "fswth ";

struct Request::State {
    std::string host;
    spy::RunAccount account;
    profile_bundle::Source source;
    fs::path file, folder;
    std::atomic<bool> bStop{false}, bDone{false};
    std::atomic<int> percent{0};
    std::mutex mutex;
    Answer answer;
};

static std::optional<spy::RunAccount> GetAccount() {
    if (std::optional<spy::RunAccount> account = spy::rememberedAccount())
        return account;
    if (std::optional<spy::StoredAccount> stored = spy::accountStore().automaticAccount(spy::host))
        return spy::RunAccount{std::move(stored->nick), {}, std::move(stored->key)};
    return {};
}

bool HasAccount() {
    return GetAccount().has_value();
}

bool ForgetAccount() {
    const std::optional<spy::RunAccount> account = GetAccount();
    spy::forgetAccount();
    if (!account || account->key.empty())
        return false;
    spy::accountStore().keyEnded(spy::host, account->key);
    return true;
}

bool IsForeign(const spy::CloudInfo &info) {
    return !info.version.starts_with(VERSION_MARK);
}

std::string GetLabel(const wchar *name) {
    std::string label;
    for (; *name && label.size() < 15; name++)
        label += *name < 0x100 ? static_cast<char>(*name) : '?';
    return label;
}

// What a run that ended in the middle of a transfer left behind
static void CleanUp() {
    std::error_code ec;
    std::vector<fs::path> old;
    const int64_t now = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
    for (fs::directory_iterator it(files::UserFolder(), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code status;
        const fs::file_time_type time = fs::last_write_time(it->path(), status);
        if (fsw::pathToUtf8(it->path().filename()).starts_with(TEMPORARY) && !status && now - fsw::unixTime(time) > 3600)
            old.push_back(it->path());
    }
    for (const fs::path &path : old)
        fs::remove_all(path, ec);
}

static std::FILE *OpenFile(const fs::path &path, bool bWrite) {
#ifdef _WIN32
    std::FILE *const pFile = _wfopen(path.c_str(), bWrite ? L"wb" : L"rb");
#else
    std::FILE *const pFile = std::fopen(path.c_str(), bWrite ? "wb" : "rb");
#endif
    if (!pFile)
        throw std::runtime_error("the bundle's file can't be opened");
    return pFile;
}

using File = std::unique_ptr<std::FILE, int (*)(std::FILE *)>;

static spy::CloudReply Call(const spy::RunAccount &account, const std::string &host, const std::string &server, CloudOp op,
        const spy::CloudInfo &info = {}, const spy::CloudStream &stream = {}) {
    return spy::cloudRequest(server, host, op, live_service::kTitle, account.requestName(), account.requestSecret(), info, stream);
}

static void Take(Answer &answer, spy::CloudReply &reply) {
    answer.bReached = true;
    answer.status = reply.status;
    answer.bPresent = reply.present;
    answer.info = std::move(reply.info);
}

std::unique_ptr<Request> Request::Start(std::shared_ptr<State> state, Work work) {
    files::Settle();
    static std::once_flag cleaned;
    std::call_once(cleaned, CleanUp);
    std::unique_ptr<Request> request(new Request(state));
    const std::optional<spy::RunAccount> account = GetAccount();
    if (!account) {
        state->answer.bReached = true;
        state->answer.status = AccountStatus::Denied;
        state->bDone = true;
        return request;
    }
    state->account = *account;
    state->host = spy::host;
    const fs::path base = files::UserFolder() / (TEMPORARY + std::to_string(std::random_device()()));
    state->file = state->folder = base;
    state->file += ".bundle";
    state->folder += ".profile";
    const auto run = [state, work] {
        try {
            const std::string server = spy::addressText(spy::resolveAddress(state->host, 0));
            if (spy::cloudPerTitle(server, state->host, live_service::kTitle)) {
                work(*state, server);
            } else {
                state->answer.bReached = true;
                state->answer.bUnavailable = true;
            }
        } catch (const std::exception &error) {
            state->answer.bReached = false;
            fsw::log::print("cloud save: %s", error.what());
        }
        std::error_code ec;
        fs::remove(state->file, ec);
        const std::lock_guard lock(state->mutex);
        if (state->bStop)
            fs::remove_all(state->folder, ec);
        state->bDone = true;
    };
    try {
        std::thread(run).detach();
    } catch (const std::system_error &error) {
        fsw::log::print("cloud save: %s", error.what());
        state->bDone = true;
    }
    return request;
}

Request::~Request() {
    const std::lock_guard lock(_state->mutex);
    _state->bStop = true;
    std::error_code ec;
    if (_state->bDone && !_state->folder.empty())
        fs::remove_all(_state->folder, ec);
}

bool Request::IsDone() const {
    return _state->bDone;
}

int Request::GetPercent() const {
    return _state->percent;
}

Answer &Request::GetAnswer() {
    return _state->answer;
}

std::unique_ptr<Request> Request::Ask() {
    return Start(std::make_shared<State>(), [](State &state, const std::string &server) {
        spy::CloudReply reply = Call(state.account, state.host, server, CloudOp::Info);
        Take(state.answer, reply);
    });
}

static auto MakeProgress(std::atomic<bool> &bStop, std::atomic<int> &percent) {
    return [&bStop, &percent](size_t done, size_t of) {
        if (bStop)
            throw std::runtime_error("broken off");
        percent = static_cast<int>(static_cast<uint64_t>(done) * 100 / of);
    };
}

std::unique_ptr<Request> Request::Upload(profile_bundle::Source source) {
    auto state = std::make_shared<State>();
    state->source = std::move(source);
    return Start(std::move(state), [](State &state, const std::string &server) {
        const profile_bundle::Result packed = profile_bundle::Pack(state.source, state.file, [&] { return state.bStop.load(); });
        if (packed == profile_bundle::Result::Unreadable) {
            state.answer.bReached = state.answer.bUnreadable = true;
            return;
        }
        if (packed != profile_bundle::Result::Done)
            throw std::runtime_error("the profile can't be packed");
        const File file(OpenFile(state.file, false), std::fclose);
        fsw::Sha256 hash;
        std::string piece(0x10000, '\0');
        spy::CloudInfo info;
        while (const size_t size = std::fread(piece.data(), 1, piece.size(), file.get())) {
            hash.update(piece.data(), size);
            info.size += size;
        }
        if (std::ferror(file.get()))
            throw std::runtime_error("the bundle can't be read");
        info.sha256.resize(32);
        hash.digest(reinterpret_cast<uint8_t *>(info.sha256.data()));
        info.platform = spy::clientPlatform();
        info.version = VERSION_MARK + spy::clientVersion();
        info.profile = GetLabel(state.source.profile._name._buf);
        info.saved = state.source.saved;
        std::rewind(file.get());
        spy::CloudStream stream;
        stream.read = [&](uint64_t, size_t size) {  // one piece after the other
            std::string next(size, '\0');
            next.resize(std::fread(next.data(), 1, size, file.get()));
            return next;
        };
        stream.progress = MakeProgress(state.bStop, state.percent);
        spy::CloudReply reply = Call(state.account, state.host, server, CloudOp::Upload, info, stream);
        Take(state.answer, reply);
    });
}

std::unique_ptr<Request> Request::Download() {
    return Start(std::make_shared<State>(), [](State &state, const std::string &server) {
        {
            File file(OpenFile(state.file, true), std::fclose);
            spy::CloudStream stream;
            stream.write = [&](std::string_view piece) {
                if (std::fwrite(piece.data(), 1, piece.size(), file.get()) != piece.size())
                    throw std::runtime_error("the bundle can't be written");
            };
            stream.progress = MakeProgress(state.bStop, state.percent);
            spy::CloudReply reply = Call(state.account, state.host, server, CloudOp::Download, {}, stream);
            if (std::fclose(file.release()) != 0)
                throw std::runtime_error("the bundle can't be written");
            Take(state.answer, reply);
        }
        if (state.answer.status == AccountStatus::Ok && !IsForeign(state.answer.info)) {
            state.answer.unpacked = profile_bundle::Unpack(state.file, state.folder, state.answer.profile, [&] { return state.bStop.load(); });
            state.answer.folder = state.folder;
        }
    });
}

}  // namespace fswth::cloud_save
