// The cloud save (loadsave/profile_bundle.h, network/cloud_save.h, ui/menusystem/CloudMenu.h).
//   th_cloud_tests                        a profile packed, unpacked and installed; bundles that are damaged, hostile or of
//                                         another version
//   th_cloud_tests fuzz SECONDS           bundles changed at random, most of them with a digest that is right
//   th_cloud_tests device USER PICTURES STEP...
//                                         the whole program as one device: tools/warriorspy/th_cloud.py, which starts
//                                         the server, lists the steps and reads what is printed
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <optional>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "engine/platform/sha256.h"
#include "engine/tests/unread_file.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/profile_bundle.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/saves.h"
#include "fswth/tests/driver.h"
#include "fswth/ui/menusystem/CloudMenu.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

using namespace fswth;
using namespace fswth::driver;
using namespace fsw::tests;
using profile_bundle::Result;
namespace fs = std::filesystem;

namespace {

std::string ReadBytes(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void WriteBytes(const fs::path &file, const std::string &bytes) {
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes;
}

std::u16string Wide(std::string_view text) {
    return {text.begin(), text.end()};
}

// A new profile of that name is the current one, with two saves, one of a game played together, and a replay
void MakeProfile(const std::string &name, unsigned char value, uint32_t size = 20000) {
    CProfileManager &profiles = CProfileManager::Get();
    if (!profiles.CreateNewProfile())
        std::puts("no new profile");
    profiles._newProfile._name.Set(name.c_str());
    profiles.AddNewProfile(true);
    const auto save = [&](const char *file, uint32_t bytes) {
        std::vector<unsigned char> data(bytes);
        for (uint32_t i = 0; i < bytes; i++)
            data[i] = static_cast<unsigned char>(value + i * 7 + (i >> 8));
        CBitStream stream(bytes + 64);
        stream.WriteData(data.data(), bytes);
        profiles.SaveStream(&stream, file, profiles._currentProfile);
    };
    CProfile &profile = profiles._currentProfile;
    save("SAVE", size);
    profile.AddSave("SAVE");
    save("COOP", size / 2);
    profile.AddSave("COOP");
    profile._SaveMultiplayer[1] = true;
    save("SAVE_R", size / 4);
    profile.AddReplacementSave("SAVE_R");
    CBitStream replay(size + 64);
    replay.SeekByte(size);
    profiles.SaveReplay(&replay, ZeroWideStrT<64>(u"REPLAY"));
    profile.SetChapterDone(value % 8u);
    profile._gameSettings._lastSPLevel = CRC(value);
    profile._options._audiooptions._musicVolume = static_cast<float>(value) / 255.0f;
    profile._options._videoptions._gamma = 240 + value % 10u;
    profiles.SaveSelectedProfile();
    files::Settle();
}

using Files = std::vector<std::pair<std::string, std::string>>;

Files ReadFolder(const fs::path &folder) {
    Files files;
    std::error_code ec;
    for (const auto &entry : fs::directory_iterator(folder, ec))
        files.emplace_back(entry.path().filename().string(), ReadBytes(entry.path()));
    std::ranges::sort(files);
    return files;
}

// What the profile itself says of the device is not the same everywhere, and the one from before stays at home.
Files WithoutProfile(Files files) {
    std::erase_if(files, [](const auto &file) { return file.first == "Profile" || file.first == "Profile.before"; });
    return files;
}

struct Failures {
    int count = 0;
    template <typename A, typename B>
    bool operator()(const std::string &what, const A &is, const B &wanted) {
        if (is == wanted)
            return true;
        std::printf("FAILED: %s\n", what.c_str());
        count++;
        return false;
    }
};

// ---- Without the program: as much of it as a profile needs ----
void Prepare(const fs::path &user) {
    files::SetDataFolder(Install());
    files::SetUserFolder(user);
    SetUnportedQuiet(true);
    CSettings::Init();
    CCampaignManager::Init(true);
    if (!CCampaignManager::Get()._campaignCount) {
        std::puts("no campaigns");
        std::exit(1);
    }
    CProfileManager::_pProfileManager = new CProfileManager;
    CProfileManager::Get().SetUp(true);
}

void Put32(std::string &bytes, size_t at, uint32_t value) {
    for (int i = 0; i < 4; i++)
        bytes[at + static_cast<size_t>(i)] = static_cast<char>(value >> 8 * i);
}

uint32_t Take32(const std::string &bytes, size_t at) {
    uint32_t value = 0;
    for (size_t i = 0; i < 4; i++)
        value |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[at + i])) << 8 * i;
    return value;
}

// The digest at the end fits again
std::string Seal(std::string bytes) {
    bytes.resize(std::max<size_t>(bytes.size(), 32) - 32);
    fsw::Sha256 hash;
    hash.update(bytes.data(), bytes.size());
    uint8_t digest[32];
    hash.digest(digest);
    return bytes + std::string(reinterpret_cast<const char *>(digest), sizeof digest);
}

// Where in a bundle what stands (profile_bundle.h)
constexpr size_t VERSION_AT = 8, PROFILE_VERSION_AT = 12, SIZE_AT = 16, COUNT_AT = 20, PROFILE_AT = 24 + 1 + 7 + 4;

// Changes the profile in a bundle, with a signature and a digest that are right
template <typename Change>
std::string WithProfile(const std::string &bundle, const Change &change) {
    std::vector<unsigned char> bytes(bundle.begin() + PROFILE_AT, bundle.begin() + PROFILE_AT + sizeof(CProfile));
    CProfile profile;
    std::memcpy(static_cast<void *>(&profile), bytes.data(), sizeof profile);
    change(profile);
    CProfileManager::Sign(profile);
    std::string out = bundle;
    std::memcpy(out.data() + PROFILE_AT, static_cast<const void *>(&profile), sizeof profile);
    return Seal(out);
}

template <typename T>
void Garble(T &value, unsigned char with = 0xff) {
    std::memset(static_cast<void *>(&value), with, sizeof value);
}

int TestBundles(const fs::path &user) {
    Failures expect;
    Prepare(user);
    CProfileManager &profiles = CProfileManager::Get();
    MakeProfile("OTHER", 3);
    MakeProfile("ALPHA", 101);
    const fs::path file = user / "bundle", folder = user / "unpacked", home = saves::Path(u"ALPHA");
    WriteBytes(home / "Leaderboards", "waiting here");
    const Files own = ReadFolder(home);

    profile_bundle::Source source;
    if (!expect("found", profile_bundle::Find(u"ALPHA", source), true) || !expect("packed", profile_bundle::Pack(source, file), Result::Done))
        return expect.count;
    profile_bundle::Source nobody;
    expect("not there", profile_bundle::Find(u"NOBODY", nobody), false);
    const std::string good = ReadBytes(file);
    std::printf("a bundle of %zu bytes\n", good.size());
    // A file that is missing or damaged is left out of a bundle. With one that can't be read now none is made: the save on the
    // server would lose what is still there.
    for (const auto &[name, bytes] : own) {
        if (name == "Leaderboards" || name == "Profile.before")
            continue;
        const auto pack = [&] {
            fs::remove(file);
            return profile_bundle::Find(u"ALPHA", source) ? profile_bundle::Pack(source, file) : Result::Damaged;
        };
        const bool bProfile = name == "Profile";  // then the one before it is taken
        WriteBytes(home / name, bytes.substr(0, bytes.size() / 2));
        expect(name + ", a damaged file", pack() == Result::Done && (bProfile || ReadBytes(file).size() + bytes.size() < good.size()), true);
        fs::remove(home / name);
        expect(name + ", a missing file", pack() == Result::Done && (bProfile || ReadBytes(file).size() + bytes.size() < good.size()), true);
        WriteBytes(home / name, bytes);
#ifndef _WIN32
        for (const Unread how : {Unread::LOOK, Unread::READ}) {
            const UnreadFile unread(home / name, how);
            expect(name + ", a file that can't be read now", pack(), bProfile ? Result::Damaged : Result::Unreadable);
            expect("no bundle", fs::exists(file), false);
            expect("it stays", unread.IsUntouched(), true);
        }
#endif
        expect(name + ", the file again", pack() == Result::Done && ReadBytes(file) == good, true);
    }
#ifndef _WIN32
    {
        fs::remove(home / "Profile");
        const UnreadFile before(home / "Profile.before", Unread::LOOK);
        expect("no profile, and the one before it can't be read", profile_bundle::Find(u"ALPHA", source), false);
    }
    {
        WriteBytes(file, good);
        const UnreadFile unread(file, Unread::LOOK);
        CProfile profile;
        expect("a bundle that can't be read isn't called damaged", profile_bundle::Unpack(file, folder, profile), Result::Failed);
    }
#endif
    for (const auto &[name, bytes] : own)
        WriteBytes(home / name, bytes);
    expect("all of it again", ReadFolder(home) == own && profile_bundle::Find(u"ALPHA", source), true);
    const auto unpack = [&](const std::string &bytes) {
        WriteBytes(file, bytes);
        CProfile profile;
        const Result result = profile_bundle::Unpack(file, folder, profile);
        std::error_code ec;
        if (result != Result::Done && fs::exists(folder, ec))
            expect("nothing is left of a refused one", false, true);
        return result;
    };
    expect("unpacked", unpack(good), Result::Done);
    Files wanted = WithoutProfile(own);
    std::erase_if(wanted, [](const auto &entry) { return entry.first == "Leaderboards"; });
    expect("its files are the profile's, without the results that wait on this device", ReadFolder(folder) == wanted, true);
    expect("the saves and the replay are among them", wanted.size() >= 4, true);

    // Cut or changed at every place of its beginning and at many of the rest
    int accepted = 0;
    for (size_t at = 0; at < good.size(); at += at < 400 ? 1 : 1009) {
        accepted += unpack(good.substr(0, at)) == Result::Done;
        std::string bad = good;
        bad[at] = static_cast<char>(bad[at] ^ 0x41);
        accepted += unpack(bad) == Result::Done;
    }
    accepted += unpack(good + "x") == Result::Done;
    expect("cut or changed ones that were taken", accepted, 0);

    // Of another version, sealed as it should be
    const auto with32 = [&](size_t at, uint32_t value) {
        std::string bytes = good;
        Put32(bytes, at, value);
        return Seal(bytes);
    };
    expect("a newer bundle", unpack(with32(VERSION_AT, profile_bundle::VERSION + 1)), Result::Newer);
    expect("an older bundle", unpack(with32(VERSION_AT, 0)), Result::Older);
    expect("a newer profile", unpack(with32(PROFILE_VERSION_AT, PROFILE_VERSION + 1)), Result::Newer);
    expect("an older profile", unpack(with32(PROFILE_VERSION_AT, PROFILE_VERSION - 1)), Result::Older);
    expect("a size of its own", unpack(with32(SIZE_AT, sizeof(CProfile) + 4)), Result::Damaged);
    expect("no files", unpack(with32(COUNT_AT, 0)), Result::Damaged);
    expect("four thousand million files", unpack(with32(COUNT_AT, 0xffffffff)), Result::Damaged);
    expect("a file of four gigabytes", unpack(with32(PROFILE_AT - 4, 0xffffffff)), Result::Damaged);

    // Hostile profiles: whole, signed and sealed
    expect("changed without harm", unpack(WithProfile(good, [](CProfile &p) { p._options._videoptions._gamma = 9; })), Result::Done);
    const auto hostile = [&](const char *what, const auto &change) {
        expect(what, unpack(WithProfile(good, change)), Result::Damaged);
    };
    hostile("a name without an end", [](CProfile &p) { Garble(p._name, 0x41), p._name._bufSize = 17; });
    hostile("no name", [](CProfile &p) { p._name.Set(u""); });
    hostile("a name's length", [](CProfile &p) { p._name._bufSize = 5000; });
    hostile("the settings' folder as its name", [](CProfile &p) { p._name.Set(u"Profile-Settings"); });
    hostile("too many saves", [](CProfile &p) { p._SaveCount = 13; });
    hostile("fewer than no saves", [](CProfile &p) { p._SaveCount = -1; });
    hostile("too many replacements", [](CProfile &p) { p._ReplacementSaveCount = 100; });
    hostile("too many replays", [](CProfile &p) { p._ReplayCount = 9; });
    hostile("a save's name without an end", [](CProfile &p) { Garble(p._SaveName[3]); });
    hostile("a replay's name without an end", [](CProfile &p) { Garble(p._replays[2]._name, 0x41); });
    hostile("a volume that is no number", [](CProfile &p) { Garble(p._options._audiooptions._musicVolume); });
    hostile("a switch that is neither on nor off", [](CProfile &p) { Garble(p._options._videoptions._bSubtitles, 7); });
    hostile("a difficulty", [](CProfile &p) { Garble(p._difficulty, 5); });
    hostile("a game's name without an end", [](CProfile &p) { Garble(p._gameSettings._gameName, 0x41); });
    // Files that lie somewhere else, or are none of the profile's
    const size_t first = PROFILE_AT + sizeof(CProfile);  // the first file: the length of its name
    for (const char *name : {"../x", "..", "/tmp/x", "C:\\x", "Profile", "Leaderboards", "SAVE ", "strange", ""}) {
        const size_t length = static_cast<unsigned char>(good[first]);
        std::string bytes = good.substr(0, first) + static_cast<char>(std::strlen(name)) + name + good.substr(first + 1 + length);
        expect(std::string("a file called ") + name, unpack(Seal(bytes)), Result::Damaged);
    }
    std::string twice = good.substr(0, good.size() - 32);
    twice += good.substr(first, good.size() - 32 - first);
    Put32(twice, COUNT_AT, static_cast<uint32_t>(2 * wanted.size() + 1));
    expect("each file twice", unpack(Seal(twice + std::string(32, '\0'))), Result::Damaged);
    // Names that a profile could lead astray with
    unpack(WithProfile(good, [](CProfile &p) { std::strcpy(p._SaveName[0], "../../x"); }));
    expect("nothing outside", fs::exists(user.parent_path() / "x") || fs::exists(user / "x"), false);

    // Installed over the profile that is played, which has gone on meanwhile
    CProfile profile;
    const auto install = [&](const std::string &bytes) {
        WriteBytes(file, bytes);
        const Result result = profile_bundle::Unpack(file, folder, profile);
        return result == Result::Done ? profile_bundle::Install(folder, profile) : result;
    };
    profiles._currentProfile._gameSettings._lastSPLevel = CRC(55u);
    profiles._currentProfile._options._videoptions._gamma = 77;
    profiles._currentScore._levelName = CRC(101u);  // of a mission that the other device's profile has no score of
    profiles._currentScore._avgPerformance = 12.0f;
    profiles.SaveSelectedProfile();
    files::Settle();
    const Files before = ReadFolder(home);
    const Files other = ReadFolder(saves::Path(u"OTHER"));
    expect("installed", install(good), Result::Done);
    files::Settle();
    expect("it is the one that is played", profiles._currentProfile._gameSettings._lastSPLevel == CRC(101u), true);
    expect("without the score from before", profiles._currentScore._avgPerformance, 0.0f);
    expect("the picture is this device's", profiles._currentProfile._options._videoptions._gamma, 77u);
    expect("the music is the profile's", profiles._currentProfile._options._audiooptions._musicVolume, 101.0f / 255.0f);
    const auto withoutScore = [](Files all) {  // where the played one's mission is written down at once
        std::erase_if(all, [](const auto &entry) { return entry.first == "Score"; });
        return WithoutProfile(all);
    };
    expect("its files, and the results that wait here", withoutScore(ReadFolder(home)) == withoutScore(own), true);
    fs::path aside = home;
    aside += ".replaced";
    expect("the one from before is kept whole", ReadFolder(aside) == before, true);
    expect("the other profile", ReadFolder(saves::Path(u"OTHER")) == other, true);
    expect("profiles in the list", profiles.GetProfileCount(), 3u);  // with Default
    expect("nothing is damaged", CProfileManager::GetLeftOut().empty() && !profiles._bCurrentProfileCorrupt, true);
    expect("again", install(good), Result::Done);
    aside += "2";
    expect("a second one beside the first", fs::exists(aside), true);
    // Large and small letters
    expect("another spelling", install(WithProfile(good, [](CProfile &p) { p._name.Set(u"Alpha"); })), Result::Done);
    expect("takes the place of the first", profiles.GetProfileCount(), 3u);
    expect("and is played", Narrow(profiles._currentProfile._name._buf), "Alpha");
    // A list with a file that has no name, which is the folder's
    expect("a file without a name", install(WithProfile(good, [](CProfile &p) {
        p._name.Set(u"Alpha");
        p._SaveName[p._SaveCount++][0] = '\0';
    })), Result::Done);
    expect("is taken from the list", CProfileManager::GetFiles(profiles._currentProfile).size(), CProfileManager::GetFiles(profile).size() - 1);
    // Bytes between the profile's members, which a copy of it doesn't have
    alignas(CProfile) unsigned char zeros[sizeof(CProfile)] = {}, ones[sizeof(CProfile)];
    std::memset(ones, 1, sizeof ones);
    new (zeros) CProfile;
    new (ones) CProfile;
    std::string between = ReadBytes(saves::Path(u"Alpha") / "Profile");
    for (size_t i = 0; i < between.size(); i++)
        if (zeros[i] != ones[i])
            between[i] = 1;
    const XCALCSIG_SIGNATURE signature = CProfileManager::CalcSignature(between.data() + sizeof signature, static_cast<uint32_t>(between.size() - sizeof signature));
    std::memcpy(between.data(), &signature, sizeof signature);
    WriteBytes(saves::Path(u"Alpha") / "Profile", between);
    files::Settle();
    profiles._currentProfile.SetChapterDone(5);
    profiles.SaveSelectedProfile();
    files::Settle();
    expect("the profile from before it was saved is whole", ReadBytes(saves::Path(u"Alpha") / "Profile.before") == between, true);
    // A new one, while another is played
    profiles.SetSelectedProfile(u"OTHER");
    expect("a new one", install(WithProfile(good, [](CProfile &p) { p._name.Set(u"BRAVO"); })), Result::Done);
    expect("stands in the list", profiles.GetProfileCount(), 4u);
    expect("with all its files", WithoutProfile(ReadFolder(saves::Path(u"BRAVO"))) == wanted, true);
    expect("the played one stays", Narrow(profiles._currentProfile._name._buf), "OTHER");
#ifndef _WIN32
    // Where nothing can be written what was there stays
    if (geteuid()) {
        const Files left = ReadFolder(saves::Path(u"BRAVO"));
        WriteBytes(file, WithProfile(good, [](CProfile &p) { p._name.Set(u"BRAVO"); }));
        expect("unpacked once more", profile_bundle::Unpack(file, folder, profile), Result::Done);
        const fs::path parent = saves::Path(u"BRAVO").parent_path();
        fs::permissions(parent, fs::perms::owner_read | fs::perms::owner_exec);
        expect("a disk that takes nothing", profile_bundle::Install(folder, profile), Result::Failed);
        fs::permissions(parent, fs::perms::owner_all);
        expect("what was there stays", ReadFolder(saves::Path(u"BRAVO")) == left, true);
        expect("and is in the list", profiles.GetProfileCount(), 4u);
    }
#endif
    // As many as fit
    for (int i = 0; profiles.GetProfileCount() < std::size(profiles._profiles); i++)
        install(WithProfile(good, [&](CProfile &p) { p._name.Set(Wide("MAN" + std::to_string(i)).c_str()); }));
    expect("one too many", install(WithProfile(good, [](CProfile &p) { p._name.Set(u"TOOMANY"); })), Result::NoRoom);
    expect("one that is there goes on", install(WithProfile(good, [](CProfile &p) { p._name.Set(u"MAN0"); })), Result::Done);
    expect("nothing is left lying", fs::exists(folder), false);
    return expect.count;
}

// Every bundle that is taken is installed too and its profile selected.
int Fuzz(const fs::path &user, int seconds) {
    Prepare(user);
    MakeProfile("ALPHA", 101, 600);
    const fs::path file = user / "bundle", folder = user / "unpacked";
    profile_bundle::Source source;
    if (!profile_bundle::Find(u"ALPHA", source) || profile_bundle::Pack(source, file) != Result::Done)
        return 1;
    const std::string good = ReadBytes(file);
    const unsigned seed = std::random_device()();
    std::mt19937 random(seed);
    const auto upTo = [&](size_t n) { return random() % static_cast<uint32_t>(n); };
    int tried = 0, taken = 0;
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(seconds);
    for (; std::chrono::steady_clock::now() < end; tried++) {
        const auto change = [&](std::string &bytes, size_t from, size_t to) {
            for (uint32_t n = 1 + upTo(4); n--;) {
                const size_t at = from + upTo(to - from);
                static constexpr unsigned char EDGES[] = {0, 1, 0x7f, 0x80, 0xfe, 0xff};
                bytes[at] = static_cast<char>(upTo(2) ? EDGES[upTo(6)] : random());
            }
        };
        std::string bytes = good;
        switch (upTo(9)) {
        case 0: change(bytes, 0, bytes.size()); break;  // as it came
        case 1: bytes.resize(upTo(bytes.size())); break;
        case 2: bytes.resize(32 + upTo(bytes.size() - 32)), bytes = Seal(bytes); break;
        case 3: change(bytes, 0, PROFILE_AT), bytes = Seal(bytes); break;
        case 4: change(bytes, PROFILE_AT + sizeof(CProfile), bytes.size()), bytes = Seal(bytes); break;
        case 5: {  // a piece twice or left out
            const size_t from = upTo(bytes.size()), size = upTo(300);
            upTo(2) ? bytes.insert(upTo(bytes.size()), good.substr(from, size)) : bytes.erase(from, size);
            bytes = Seal(bytes);
            break;
        }
        case 6: {  // the scores and priorities, signed as they should be
            const size_t start = PROFILE_AT + sizeof(CProfile);
            size_t at = start;
            for (uint32_t n = upTo(2); n--;)
                at += 1 + static_cast<unsigned char>(bytes[at]) + 4 + Take32(bytes, at + 1 + static_cast<unsigned char>(bytes[at]));
            at += 1 + static_cast<unsigned char>(bytes[at]);
            const size_t size = Take32(bytes, at) - sizeof(XCALCSIG_SIGNATURE);
            change(bytes, at + 4, at + 4 + size);
            std::string data = bytes.substr(at + 4, size);
            const XCALCSIG_SIGNATURE signature = CProfileManager::CalcSignature(data.data(), static_cast<uint32_t>(size));
            std::memcpy(bytes.data() + at + 4 + size, &signature, sizeof signature);
            bytes = Seal(bytes);
            break;
        }
        default:
            bytes = WithProfile(good, [&](CProfile &profile) {
                std::string raw(sizeof profile, '\0');
                std::memcpy(raw.data(), static_cast<const void *>(&profile), sizeof profile);
                change(raw, 0, raw.size());
                std::memcpy(static_cast<void *>(&profile), raw.data(), sizeof profile);
            });
        }
        WriteBytes(file, bytes);
        CProfile profile;
        if (profile_bundle::Unpack(file, folder, profile) != Result::Done)
            continue;
        taken++;
        if (profile_bundle::Install(folder, profile) == Result::Done)
            CProfileManager::Get().SetSelectedProfile(profile._name._buf);
        // back to the beginning
        files::Settle();
        std::vector<fs::path> own;
        for (const auto &entry : fs::directory_iterator(source.folder.parent_path()))
            if (entry.path() != source.folder && entry.path().filename().string().find("Settings") == std::string::npos)
                own.push_back(entry.path());
        for (const fs::path &path : own)
            fs::remove_all(path);
        CProfileManager::Get().EnumerateProfiles();
    }
    std::printf("seed %u: %d bundles, %d taken\n", seed, tried, taken);
    return !taken;
}

// ---- One device ----
std::string s_Pictures;

void Wait(int frames) {
    for (int i = 0; i < frames; i++) {
        Frame();
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
}

[[noreturn]] void Give(const std::string &what) {
    std::printf("FAILED: %s (page %d)\n", what.c_str(), State());
    End(1, {});
}

void WaitFor(enetstate page) {
    const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(60);
    while (State() != page) {
        if (std::chrono::steady_clock::now() > end)
            Give("page " + std::to_string(page) + " does not come");
        Wait(1);
    }
    Wait(20);
}

std::string Shown() {
    static std::string s_All;
    s_All.clear();
    CUIFont::s_pWatcher = [](const CUIFont &, const wchar *str, int len, float, float, int, int, int, int) {
        for (int i = 0; i < len; i++)
            s_All += str[i] < 0x80 ? static_cast<char>(str[i]) : '?';
        s_All += ' ';
    };
    Frame();
    CUIFont::s_pWatcher = nullptr;
    std::ranges::replace(s_All, '\n', ' ');
    return s_All;
}

void Picture(const std::string &name) {
    if (s_Pictures == "-")
        return;
    Wait(100);  // the change of the pages is over
    display::TakePicture(fs::path(s_Pictures) / (name + ".png"));
    Frame();
    Frame();
}

void ToProfiles() {
    if (State() == NETSTATE_PROFILESELECTION)
        return;
    if (State() != NETSTATE_MAINMENU || !SelectEntry(4))
        Give("no way to the profiles");
    Press(gamepad::A);
    WaitFor(NETSTATE_PROFILESELECTION);
}

void SelectProfile(const std::string &name) {
    ToProfiles();
    CProfileManager &profiles = CProfileManager::Get();
    for (unsigned int i = 0; i < profiles.GetProfileCount(); i++)
        if (Narrow(profiles.GetProfileName(i)) == name && SelectEntry(static_cast<int>(i) + 1))
            return;
    Give("no profile " + name);
}

void WriteWord(const std::string &text) {
    Press(gamepad::A);
    WaitFor(NETSTATE_GAMESPY_REGISTRATION);
    Type(text.c_str());
    Press(gamepad::A);  // the cursor stands on "Accept"
    WaitFor(NETSTATE_GAMESPY_LOGIN);
}

// From the page of the accounts, in capitals
void SignIn(const std::string &name, const std::string &password, bool bNew) {
    WaitFor(NETSTATE_CHOOSEACCOUNT);
    Press(gamepad::A);
    WaitFor(NETSTATE_GAMESPY_LOGIN);
    if (Selected() != 0)
        SelectEntry(0);
    WriteWord(name);
    WriteWord(password);
    if (bNew)
        Press(DOWN);
    Press(gamepad::A);
}

int Device(const fs::path &user, int count, char **steps) {
    if (!live_service::UseDevelopmentServer(user)) {
        std::puts("no server: tools/warriorspy/th_cloud.py starts one");
        return 77;
    }
    live_service::Begin(user / "warriorspy-accounts.txt");
    if (!Start(user, s_Pictures == "-" ? fs::path() : fs::path(s_Pictures) / "page"))
        Give("no main menu");
#ifndef _WIN32
    std::optional<UnreadFile> unread;
#endif
    for (int i = 0; i < count; i++) {
        std::vector<std::string> words{""};
        for (const char *c = steps[i]; *c; c++)
            *c == ':' ? words.emplace_back() : words.back() += *c, void();
        words.resize(4);
        const std::string &step = words[0];
        std::printf("STEP %s\n", steps[i]);
        if (step == "make") {
            MakeProfile(words[1], static_cast<unsigned char>(std::atoi(words[2].c_str())), words[3].empty() ? 20000 : static_cast<uint32_t>(std::atoi(words[3].c_str())));
            std::printf("FOLDER %s\n", saves::Path(Wide(words[1]).c_str()).string().c_str());
        } else if (step == "play") {
            CProfileManager::Get().SetSelectedProfile(Wide(words[1]).c_str());
        } else if (step == "upload" || step == "uploadkey") {
            SelectProfile(words[1]);
            Wait(10);
            Picture("profiles" + words[2]);
            step == "upload" ? Press(gamepad::LEFT_TRIGGER) : Key(SDL_SCANCODE_PAGEUP);
        } else if (step == "download" || step == "downloadkey") {
            ToProfiles();
            step == "download" ? Press(gamepad::RIGHT_TRIGGER) : Key(SDL_SCANCODE_PAGEDOWN);
        } else if (step == "signin" || step == "create") {
            SignIn(words[1], words[2], step == "create");
        } else if (step == "answer") {  // the page has asked, or tells what became of it
            WaitFor(NETSTATE_CLOUDSAVE);
            const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(120);
            while (cloud_menu::GetLegend() == eBack && State() == NETSTATE_CLOUDSAVE) {
                if (std::chrono::steady_clock::now() > end)
                    Give("no answer");
                Wait(1);
            }
            Wait(8);
            std::printf("TEXT %s\n", Shown().c_str());
        } else if (step == "yes" || step == "no") {
            if (cloud_menu::GetLegend() != eAcceptAndBack || Selected() != 1 || (step == "no" && !SelectEntry(0)))
                Give("no question");
            Press(gamepad::A, 0);
        } else if (step == "ok") {
            Press(gamepad::A);
            WaitFor(NETSTATE_PROFILESELECTION);
            const int selected = Selected();
            std::printf("CURSOR %s\n", selected > 0 ? Narrow(CProfileManager::Get().GetProfileName(static_cast<unsigned>(selected - 1))).c_str() : "-");
#ifndef _WIN32
        } else if (step == "unread" || step == "breaks") {
            unread.emplace(saves::Path(Wide(words[1]).c_str()) / words[2], step == "unread" ? Unread::LOOK : Unread::READ);
        } else if (step == "readable") {
            if (!unread->IsUntouched())
                Give("somebody touched it");
            unread.reset();
#endif
        } else if (step == "back") {
            Press(gamepad::B);
        } else if (step == "wait") {
            Wait(std::atoi(words[1].c_str()));
        } else if (step == "page") {
            std::printf("PAGE %d\n", State());
        } else if (step == "picture") {
            Picture(words[1]);
        } else if (step == "language") {
            LocationSetLanguage(static_cast<TLanguage>(std::atoi(words[1].c_str())));
        } else if (step == "current") {
            const CProfileManager &profiles = CProfileManager::Get();
            std::printf("CURRENT %s %08x %d\n", Narrow(profiles._currentProfile._name._buf).c_str(),
                    static_cast<uint32_t>(profiles._currentProfile._gameSettings._lastSPLevel.crc), profiles._currentProfile._SaveCount);
        } else {
            Give("what is " + step);
        }
    }
    live_service::End();
    End(0, {});
}

}  // namespace

int main(int argc, char **argv) {
    const std::string mode = argc > 1 ? argv[1] : "";
    Install();
    if (mode == "device" && argc > 3) {
        s_Pictures = argv[3];
        return Device(argv[2], argc - 4, argv + 4);
    }
    const fs::path user = NewUserFolder();
    const int failures = mode == "fuzz" ? Fuzz(user, argc > 2 ? std::atoi(argv[2]) : 10) : TestBundles(user);
    std::error_code ignored;
    fs::remove_all(user, ignored);
    std::printf("%d failures\n", failures);
    std::fflush(nullptr);
    std::_Exit(failures != 0);
}
