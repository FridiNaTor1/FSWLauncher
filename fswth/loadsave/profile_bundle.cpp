#include "fswth/loadsave/profile_bundle.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <iterator>
#include <memory>
#include <set>
#include <string_view>
#include <system_error>
#include <vector>

#include "engine/platform/file_time.h"
#include "engine/platform/fs_util.h"
#include "engine/platform/log.h"
#include "engine/platform/sha256.h"
#include "engine/platform/whole_file.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/saves.h"

namespace fswth::profile_bundle {

namespace fs = std::filesystem;

namespace {

constexpr char MAGIC[8] = "FTHPROF", PROFILE_FILE[] = "Profile", BEFORE_FILE[] = "Profile.before", RESULTS_FILE[] = "Leaderboards";
constexpr uint32_t LARGEST = 0x100000;  // a file; a replay has up to half of it
constexpr size_t DIGEST = 32, LONGEST_NAME = 200;

using Bytes = std::vector<unsigned char>;
using File = std::unique_ptr<std::FILE, int (*)(std::FILE *)>;

File OpenFile(const fs::path &path, bool bWrite) {
#ifdef _WIN32
    return {_wfopen(path.c_str(), bWrite ? L"wb" : L"rb"), std::fclose};
#else
    return {std::fopen(path.c_str(), bWrite ? "wb" : "rb"), std::fclose};
#endif
}

// Missing also for one that isn't whole: it is left out, as when the profile is loaded
fsw::FileRead ReadPart(const fs::path &path, Bytes &data) {
    std::string bytes;
    const fsw::FileRead read = fsw::readWholeFile(path, bytes);
    data.assign(bytes.begin(), bytes.end());
    return read == fsw::FileRead::Whole && (data.size() > LARGEST || !CProfileManager::IsSigned(data)) ? fsw::FileRead::Missing : read;
}

class Writer {
public:
    explicit Writer(const fs::path &path) : _file(OpenFile(path, true)), _bGood(_file != nullptr) {}
    void Put(const void *data, size_t size) {
        _hash.update(data, size);
        _bGood = _bGood && std::fwrite(data, 1, size, _file.get()) == size;
    }
    void Put32(uint32_t value) {
        const unsigned char bytes[4] = {static_cast<unsigned char>(value), static_cast<unsigned char>(value >> 8),
                static_cast<unsigned char>(value >> 16), static_cast<unsigned char>(value >> 24)};
        Put(bytes, sizeof bytes);
    }
    void Put(std::string_view name, const void *data, size_t size) {
        const auto length = static_cast<unsigned char>(name.size());
        Put(&length, 1);
        Put(name.data(), name.size());
        Put32(static_cast<uint32_t>(size));
        Put(data, size);
    }
    bool Finish() {
        unsigned char digest[DIGEST];
        _hash.digest(digest);
        _bGood = _bGood && std::fwrite(digest, 1, sizeof digest, _file.get()) == sizeof digest;
        return _file && std::fclose(_file.release()) == 0 && _bGood;
    }

private:
    File _file;
    bool _bGood;
    fsw::Sha256 _hash;
};

class Reader {
public:
    explicit Reader(const fs::path &path) : _file(OpenFile(path, false)) {}
    bool Get(void *data, size_t size) {
        if (!_file || std::fread(data, 1, size, _file.get()) != size)
            return false;
        _hash.update(data, size);
        return true;
    }
    bool IsBroken() const { return !_file || std::ferror(_file.get()); }  // the disk doesn't give what is in it
    bool Get32(uint32_t &value) {
        unsigned char bytes[4];
        if (!Get(bytes, sizeof bytes))
            return false;
        value = bytes[0] | bytes[1] << 8 | bytes[2] << 16 | static_cast<uint32_t>(bytes[3]) << 24;
        return true;
    }
    bool Get(std::string &name, Bytes &data) {
        unsigned char length;
        uint32_t size;
        if (!Get(&length, 1))
            return false;
        name.resize(length);
        if (!Get(name.data(), length) || !Get32(size) || size > LARGEST)
            return false;
        data.resize(size);
        return Get(data.data(), size);
    }
    // The digest is right and nothing comes after it
    bool Finish() {
        unsigned char is[DIGEST], wanted[DIGEST];
        _hash.digest(is);
        return std::fread(wanted, 1, DIGEST, _file.get()) == DIGEST && !std::memcmp(is, wanted, DIGEST) && std::fgetc(_file.get()) == EOF;
    }

private:
    File _file;
    fsw::Sha256 _hash;
};

// A name for a file on every system, of the profile's own ones
bool IsFileName(const std::string &name) {
    if (name.empty() || name.size() > LONGEST_NAME || name.front() == ' ' || name.front() == '.' || name.back() == ' ' || name.back() == '.')
        return false;
    for (const char *own : {PROFILE_FILE, BEFORE_FILE, RESULTS_FILE})
        if (!str::CompareNoCase(name.c_str(), own))
            return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return c >= ' ' && c < 0x7f && !std::strchr("\\/:*?\"<>|", c); });
}

std::string Small(std::string name) {
    std::transform(name.begin(), name.end(), name.begin(), [](char c) { return str::Lower(c); });
    return name;
}

template <typename C, size_t N>
bool Ends(const C (&text)[N]) {
    return std::find(text, text + N, C(0)) != text + N;
}

bool IsVolume(float volume) {
    return std::isfinite(volume) && volume >= 0.0f && volume <= 1.0f;
}

// Bytes are taken as they are into the class, so all that the game relies on is looked at first.
bool IsSane(const Bytes &data) {
    if (data.size() != sizeof(CProfile))
        return false;
    static_assert(alignof(CProfile) <= alignof(std::max_align_t));
    const CProfile &profile = *reinterpret_cast<const CProfile *>(data.data());
    const auto isBool = [](const bool &flag) { return *reinterpret_cast<const unsigned char *>(&flag) <= 1; };
    const COptions &options = profile._options;
    const CGameSettings &settings = profile._gameSettings;
    const wchar *const name = profile._name._buf;
    if (profile._name._bufSize != 17 || std::find(name, name + 17, u'\0') == name + 17 || !name[0])
        return false;
    for (const bool *flag : {&options._videoptions._bDynamicShadows, &options._videoptions._bBloom, &options._videoptions._bDynamicLights,
                 &options._videoptions._bWindowedMode, &options._videoptions._bSubtitles, &options._videoptions._bGore,
                 &options._audiooptions._bUseSpeakers, &options._audiooptions._bProfanity, &options._controllerOptions._bInvertCameraHorizontal,
                 &options._controllerOptions._bInvertCameraVertical, &options._controllerOptions._bRumble, &options._controllerOptions._bToggleAB,
                 &settings._allowSpectators, &settings._allowManualSlotSelection, &settings._automaticallyRecycle, &settings._bOnlyPrivate})
        if (!isBool(*flag))
            return false;
    for (const float volume : {options._audiooptions._soundVolume, options._audiooptions._musicVolume, options._audiooptions._voiceVolume,
                 options._audiooptions._moviesVolume})
        if (!IsVolume(volume))
            return false;
    const auto isDifficulty = [](TProfileDifficulty value) { return static_cast<unsigned>(value) <= eIron; };
    if (!isDifficulty(profile._difficulty) || !isDifficulty(settings._mpDifficulty) || !Ends(settings._gameName))
        return false;
    if (profile._SaveCount < 0 || profile._SaveCount > 12 || profile._ReplacementSaveCount < 0 || profile._ReplacementSaveCount > 12 ||
            profile._ReplayCount > 8)
        return false;
    for (int i = 0; i < 12; i++)
        if (!isBool(profile._SaveMultiplayer[i]) || !Ends(profile._SaveName[i]) || !Ends(profile._ReplacementSaveName[i]))
            return false;
    for (const CReplay &replay : profile._replays)
        if (!Ends(replay._name) || !isDifficulty(replay._difficulty))
            return false;
    return true;
}

void KeepOfDevice(COptions &options, const COptions &here) {
    CVideoOptions &video = options._videoptions;
    const bool bSubtitles = video._bSubtitles, bGore = video._bGore;
    video = here._videoptions;
    video._bSubtitles = bSubtitles;
    video._bGore = bGore;
    options._audiooptions._bUseSpeakers = here._audiooptions._bUseSpeakers;
}

}  // namespace

int64_t GetSaved(const wchar *name) {
    int64_t newest = 0;
    std::error_code ec;
    for (fs::directory_iterator it(saves::Path(name), ec), end; !ec && it != end; it.increment(ec)) {
        std::error_code status;
        const fs::file_time_type time = fs::last_write_time(it->path(), status);
        if (!status)
            newest = std::max(newest, fsw::unixTime(time));
    }
    return newest;
}

bool Find(const wchar *name, Source &source) {
    source.folder = saves::Path(name);
    source.saved = GetSaved(name);
    const fsw::FileRead read = CProfileManager::ReadProfile(name, PROFILE_FILE, source.profile);
    if (read == fsw::FileRead::Missing)  // one that can't be read now is newer than the one before it
        return CProfileManager::ReadProfile(name, BEFORE_FILE, source.profile) == fsw::FileRead::Whole;
    return read == fsw::FileRead::Whole;
}

Result Pack(const Source &source, const fs::path &bundle, const Stop &bStop) {
    // First what there is
    std::vector<std::string> names;
    std::set<std::string> known;
    Bytes data;
    for (const std::string &name : CProfileManager::GetFiles(source.profile)) {
        if (bStop && bStop())
            return Result::Failed;
        if (!IsFileName(name) || !known.insert(Small(name)).second)
            continue;
        const fsw::FileRead read = ReadPart(source.folder / name, data);
        if (read == fsw::FileRead::Failed)
            return Result::Unreadable;  // the server's save would lose it
        if (read == fsw::FileRead::Whole)
            names.push_back(name);
    }
    Writer out(bundle);
    out.Put(MAGIC, sizeof MAGIC);
    out.Put32(VERSION);
    out.Put32(PROFILE_VERSION);
    out.Put32(sizeof(CProfile));
    out.Put32(static_cast<uint32_t>(names.size() + 1));
    // Signed anew: the bytes between its members got lost when it was copied.
    data.resize(sizeof(CProfile));
    std::memcpy(data.data(), static_cast<const void *>(&source.profile), sizeof(CProfile));
    CProfileManager::Sign(*reinterpret_cast<CProfile *>(data.data()));
    out.Put(PROFILE_FILE, data.data(), data.size());
    for (const std::string &name : names) {
        const fsw::FileRead read = bStop && bStop() ? fsw::FileRead::Missing : ReadPart(source.folder / name, data);
        if (read != fsw::FileRead::Whole)
            return read == fsw::FileRead::Failed ? Result::Unreadable : Result::Failed;  // written to meanwhile
        out.Put(name, data.data(), data.size());
    }
    return out.Finish() ? Result::Done : Result::Failed;
}

static Result UnpackInto(Reader &in, const fs::path &folder, CProfile &profile, const Stop &bStop) {
    char magic[sizeof MAGIC];
    uint32_t version, profileVersion, profileSize, count;
    if (!in.Get(magic, sizeof magic) || std::memcmp(magic, MAGIC, sizeof magic) || !in.Get32(version) || !in.Get32(profileVersion))
        return Result::Damaged;
    if (version > VERSION || profileVersion > PROFILE_VERSION)
        return Result::Newer;
    if (version < VERSION || profileVersion < PROFILE_VERSION)
        return Result::Older;
    std::string name;
    Bytes data;
    if (!in.Get32(profileSize) || profileSize != sizeof(CProfile) || !in.Get32(count) || !count || !in.Get(name, data) ||
            name != PROFILE_FILE || !IsSane(data) || !CProfileManager::Decode(data, profile) ||
            !str::CompareNoCase(profile._name.GetString(), static_cast<const wchar *>(u"Profile-Settings")))
        return Result::Damaged;
    std::set<std::string> wanted;
    for (const std::string &file : CProfileManager::GetFiles(profile))
        if (IsFileName(file))
            wanted.insert(Small(file));
    for (uint32_t i = 1; i < count; i++) {
        if (bStop && bStop())
            return Result::Failed;
        if (!in.Get(name, data) || !wanted.erase(Small(name)) || !CProfileManager::IsSigned(data))
            return Result::Damaged;
        if (!fsw::writeWholeFile(folder / name, data.data(), data.size()))
            return Result::Failed;
    }
    return in.Finish() ? Result::Done : Result::Damaged;
}

Result Unpack(const fs::path &bundle, const fs::path &folder, CProfile &profile, const Stop &bStop) {
    std::error_code ec;
    fs::remove_all(folder, ec);
    if (!fs::create_directories(folder, ec))
        return Result::Failed;
    Reader in(bundle);
    Result result = UnpackInto(in, folder, profile, bStop);
    if (result != Result::Done && in.IsBroken())
        result = Result::Failed;
    if (result != Result::Done)
        fs::remove_all(folder, ec);
    return result;
}

Result Install(const fs::path &folder, CProfile profile) {
    CProfileManager &profiles = CProfileManager::Get();
    std::error_code ec;
    const auto giveUp = [&](Result result, const char *why) {
        fsw::log::print("cloud save: not installed: %s %s", why, ec.message().c_str());
        fs::remove_all(folder, ec);
        return result;
    };
    // Large and small letters are the same in names: the one that is there may be written differently.
    const auto end = profiles._profiles + profiles._profileCount;
    const auto same = std::find_if(profiles._profiles, end, [&](const ZeroWideStrT<17> &name) { return name.CompareCaseInsensitive(profile._name._buf); });
    if (same == end && profiles._profileCount >= std::size(profiles._profiles))
        return giveUp(Result::NoRoom, "no place");
    CProfile here;
    if (same == end || CProfileManager::ReadProfile(same->_buf, PROFILE_FILE, here) != fsw::FileRead::Whole)
        here = profiles._currentProfile;
    KeepOfDevice(profile._options, here._options);
    CProfileManager::ForgetSave();
    CProfileManager::Sign(profile);
    if (!fsw::writeWholeFile(folder / PROFILE_FILE, &profile, sizeof profile))
        return giveUp(Result::Failed, "profile");
    const fs::path target = saves::Path(profile._name._buf);
    fs::path aside;
    if (same != end) {
        // The results that still wait for the leaderboards are this device's
        const fs::path results = saves::Path(same->_buf) / RESULTS_FILE;
        if (files::Look((saves::Folder(same->_buf) + RESULTS_FILE).c_str()) != files::Found::No && !fs::copy_file(results, folder / RESULTS_FILE, ec))
            return giveUp(Result::Failed, "results");
        aside = saves::SetAside(same->_buf, "replaced");
        if (aside.empty())
            return giveUp(Result::Failed, "the old profile");
    } else if (fs::exists(target, ec)) {
        saves::SetAside(profile._name._buf, "replaced");  // a folder without a profile
    }
    fs::rename(folder, target, ec);
    if (ec) {
        std::error_code ignored;
        if (!aside.empty())
            fs::rename(aside, saves::Path(same->_buf), ignored);
        return giveUp(Result::Failed, "folder");
    }
    fsw::log::print("cloud save: a profile was installed%s%s", aside.empty() ? "" : ", the old one is ",
            aside.empty() ? "" : fsw::pathToUtf8(aside.filename()).c_str());
    files::Settle();  // whoever keeps in mind what is in the folder asks anew
    const bool bCurrent = profiles._currentProfile._name.CompareCaseInsensitive(profile._name._buf);
    profiles.EnumerateProfiles();
    if (bCurrent) {
        profiles._currentScore = CScore();  // a score of the same mission would be taken for the new profile's
        profiles.SetSelectedProfile(profile._name._buf);
    }
    return Result::Done;
}

}  // namespace fswth::profile_bundle
