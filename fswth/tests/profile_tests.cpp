// What a damaged file and a program that ends while it saves do to a profile: the file is left out, named once and kept
// under another name, the rest of the profile works; a program killed at any moment leaves a profile that loads.
#include <chrono>
#include <cstdio>
#include <fstream>
#include <functional>
#include <iterator>
#include <thread>

#ifndef _WIN32
#include <csignal>
#include <sys/resource.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/menu/menu/CUIMenuManager.h"
#include "fswth/libraries/zero/ZeroDirectStream.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/tests/driver.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

using namespace fswth;
using namespace fswth::driver;
namespace fs = std::filesystem;

namespace {

std::string ReadBytes(const fs::path &file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}

void WriteBytes(const fs::path &file, const std::string &bytes) {
    std::ofstream(file, std::ios::binary | std::ios::trunc) << bytes;
}

bool SaveFile(const char *name, unsigned char value, uint32_t size) {
    const std::vector<unsigned char> bytes(size, value);
    CBitStream stream(size + 64);
    stream.WriteData(bytes.data(), size);
    CProfileManager &profiles = CProfileManager::Get();
    return profiles.SaveStream(&stream, name, profiles._currentProfile);
}

void AddFiles(unsigned char value) {
    CProfileManager &profiles = CProfileManager::Get();
    SaveFile("SAVE", value, 200000);
    profiles._currentProfile.AddSave("SAVE");
    SaveFile("SAVE_R", value, 5000);
    profiles._currentProfile.AddReplacementSave("SAVE_R");
    CBitStream replay(300000);
    replay.SeekByte(250000);
    wchar name[] = {'R', 'E', 'P', 'L', 'A', 'Y', 0};
    profiles.SaveReplay(&replay, ZeroWideStrT<64>(name));
}

#ifndef _WIN32
// As much of the program as a profile needs
void Prepare(const fs::path &user) {
    files::SetDataFolder(Install());
    files::SetUserFolder(user);
    SetUnportedQuiet(true);
    CSettings::Init();
    CCampaignManager::_pCampaignManager = new CCampaignManager;
    CProfileManager::_pProfileManager = new CProfileManager;
}

// Saves until it is killed
[[noreturn]] void SaveForever(const fs::path &user) {
    Prepare(user);
    CProfileManager &profiles = CProfileManager::Get();
    profiles.SetUp(true);
    profiles.SetSelectedProfile(0u);
    for (unsigned char i = 0;; i++) {
        profiles._currentProfile._gameSettings._lastSPLevel = CRC(i);
        if (i % 2) {  // as in a mission: a thread of its own writes
            const files::Behind behind;
            AddFiles(i);
            profiles.SaveSelectedProfile();
        }
        AddFiles(i);
        profiles.SaveSelectedProfile();
        profiles.SaveGlobalSettings();
    }
}

constexpr int ALL_THERE = 100;

// 0 or ALL_THERE: everything is whole; `bSaved`: a save and its replacements were there before
[[noreturn]] void CheckProfile(const fs::path &user, bool bSaved) {
    Prepare(user);
    CProfileManager &profiles = CProfileManager::Get();
    if (!profiles.SetUp(true))
        std::_Exit(1);
    profiles.SetSelectedProfile(0u);
    if (profiles._bCurrentProfileCorrupt)
        std::_Exit(2);
    for (const auto &entry : fs::recursive_directory_iterator(user))
        if (entry.path().string().find(".damaged") != std::string::npos)
            std::_Exit(3);
    if (!CProfileManager::GetLeftOut().empty())
        std::_Exit(4);
    // What was there once stays; only a replay is gone while it is written anew
    const CProfile &profile = profiles._currentProfile;
    const bool bAll = profile._SaveCount == 1 && profile._ReplacementSaveCount == 1;
    std::_Exit(bAll ? ALL_THERE : bSaved ? 5 : 0);
}

// As on a full disk, writing ends somewhere in the middle of a file: 0 if what was there stays and the game knows of it
int SaveWithoutSpace(const fs::path &folder) {
    CProfileManager &profiles = CProfileManager::Get();
    const std::string save = ReadBytes(folder / "SAVE"), profile = ReadBytes(folder / "Profile");
    rlimit before;
    getrlimit(RLIMIT_FSIZE, &before);
    const auto limit = [&](rlim_t bytes) {
        const rlimit room{bytes, before.rlim_max};
        setrlimit(RLIMIT_FSIZE, &room);
    };
    std::signal(SIGXFSZ, SIG_IGN);
    int result = 0;
    limit(100000);
    if (SaveFile("SAVE", 2, 200000) || ReadBytes(folder / "SAVE") != save || fs::exists(folder / "SAVE.tmp"))
        result = 1;
    CBitStream large(200000), small(3000);
    large.SeekByte(150000);
    if (profiles.SaveSavedGame(&large) || profiles._bSavedSuccessfully || !profiles._bSavingDone || profiles.HasSave())
        result = 2;
    // Room for the save, but not for the profile that lists it
    limit(5000);
    small.SeekByte(2000);
    if (profiles.SaveSavedGame(&small) || profiles._bSavedSuccessfully || ReadBytes(folder / "Profile") != profile)
        result = 3;
    limit(before.rlim_cur);
    if (!result && (!profiles.SaveSavedGame(&small) || !profiles._bSavedSuccessfully || !profiles.DeleteSavedGame()))
        result = 4;
    return result;
}

int KillWhileSaving(const fs::path &user, int rounds) {
    int failures = 0, written = 0;
    bool bSaved = false;
    std::mt19937 random(1);
    for (int i = 0; i < rounds; i++) {
        const pid_t writer = fork();
        if (!writer)
            SaveForever(user);
        std::this_thread::sleep_for(std::chrono::microseconds(random() % 150000));
        kill(writer, SIGKILL);
        waitpid(writer, nullptr, 0);
        for (const auto &entry : fs::recursive_directory_iterator(user))
            written += entry.path().extension() == ".tmp";
        const pid_t reader = fork();  // with what the writer left, as at the program's next start
        if (!reader)
            CheckProfile(user, bSaved);
        int status = 0;
        waitpid(reader, &status, 0);
        bSaved |= WIFEXITED(status) && WEXITSTATUS(status) == ALL_THERE;
        if (!WIFEXITED(status) || (WEXITSTATUS(status) && WEXITSTATUS(status) != ALL_THERE)) {
            std::printf("killed for the %d. time: the profile's state %d, signal %d\n", i + 1, status >> 8, status & 127);
            failures++;
        }
    }
    std::printf("killed %d times, %d times in the middle of a file\n", rounds, written);
    return failures;
}
#endif

// Parts of a file that another thread reads: what is there, zeros behind its end, two streams with the same open file
int ReadBehind(const fs::path &folder) {
    std::string bytes(300000, 0);
    for (size_t i = 0; i < bytes.size(); i++)
        bytes[i] = static_cast<char>(i * 7 + (i >> 9));
    WriteBytes(folder / "STREAM", bytes);
    ZeroDirectStream first(("U:\\" + folder.filename().string() + "\\STREAM").c_str());
    std::string a(250000, 1), b(100000, 1), c(10, 1);
    {
        ZeroDirectStream second(first);
        first.ReadBehind(a.data(), 20000, 250000);
        second.ReadBehind(b.data(), 250000, 100000);
        if (!first.Read(c.data(), 5, 10) || !first.Finalize() || first.IsBusy() || second.Finalize() || second.IsBusy())
            return 1;
        second.ReadBehind(b.data() + 60000, 0, 40000);
    }
    if (a != bytes.substr(20000, 250000) || b != bytes.substr(250000) + std::string(10000, 0) + bytes.substr(0, 40000) || c != bytes.substr(5, 10))
        return 2;
    return first.IsValid() && first.GetSize() == bytes.size() ? 0 : 3;
}

// Files that a thread of their own writes: in their order, seen at once by whom they belong to, all there for everybody else,
// and a full disk that is only noticed afterwards
int SaveBehind(const fs::path &folder) {
    CProfileManager &profiles = CProfileManager::Get();
    const std::string name = "U:\\" + folder.filename().string() + "\\BEHIND";
    const std::vector<unsigned char> first(200000, 1), second(150000, 2);
    std::vector<unsigned char> data;
    fs::path file;
    if (files::Exists(name.c_str()))
        return 1;
    {
        const files::Behind behind;
        for (int i = 0; i < 20; i++)
            if (!files::Write(name.c_str(), i % 2 ? second : first) || !files::Exists(name.c_str()) || !files::Read(name.c_str(), data)
                    || data != (i % 2 ? second : first))
                return 2;
    }
    if (!files::Read(name.c_str(), data) || data != second || ReadBytes(folder / "BEHIND").size() != second.size() || files::TakeFailure(file, data))
        return 3;
    // On the Vita who writes behind doesn't ask the disk again for a file that was read or written; everybody else does. Elsewhere
    // nobody relies on that: another program may have changed the file
    const std::string known = "U:\\" + folder.filename().string() + "\\KNOWN";
    const std::vector<unsigned char> little(1000, 3);
    for (const bool keeps : {true, false}) {
        files::KeepKnown(keeps);
        if (!files::Write(known.c_str(), little) || !files::Read(known.c_str(), data) || !fs::remove(folder / "KNOWN"))
            return 10;
        for (const bool there : {keeps, false}) {
            {
                const files::Behind behind;
                if (files::Exists(known.c_str()) != there || files::Read(known.c_str(), data) != there || data != little)
                    return 11;
            }
            if (files::Exists(known.c_str()))
                return 12;
        }
        WriteBytes(folder / "KNOWN", "another");
        {
            const files::Behind behind;
            if (!keeps && (!files::Read(known.c_str(), data) || data.size() != 7))
                return 13;
        }
        fs::remove(folder / "KNOWN");
    }
#ifndef _WIN32
    rlimit before;
    getrlimit(RLIMIT_FSIZE, &before);
    const rlimit room{100000, before.rlim_max};
    setrlimit(RLIMIT_FSIZE, &room);
    const std::string profile = ReadBytes(folder / "Profile");
    CBitStream large(200000), small(3000);
    large.SeekByte(150000);
    small.SeekByte(2000);
    profiles._currentProfile._gameSettings._lastSPLevel = CRC(77u);
    {
        const files::Behind behind;
        if (!profiles.SaveSavedGame(&large))
            return 4;
    }
    files::Settle();
    setrlimit(RLIMIT_FSIZE, &before);
    // Neither the save nor the profile that lists it. What is read in between is what was to be written.
    if (!profiles.HandleLateFailure() || profiles.HandleLateFailure() || profiles.HasSave() || ReadBytes(folder / "Profile") != profile)
        return 5;
    {
        const files::Behind behind;
        profiles.SaveSavedGame(&small);
    }
    if (!profiles.HasSave() || profiles.HandleLateFailure() || ReadBytes(folder / "Profile") == profile || !profiles.DeleteSavedGame())
        return 6;
#endif
    // A session: what it wrote last is there for who reads it at once, and before what is written directly after it
    files::WriteBehind(true);
    std::vector<unsigned char> save(60000, 9);
    CBitStream stream(200000), read(320000);
    stream.WriteData(save.data(), static_cast<int>(save.size()));
    const bool bSaved = profiles.SaveSavedGame(&stream) && profiles.HasSave() && profiles.GetSavedGame(&read);
    std::vector<unsigned char> back(save.size());
    read.ReadData(back.data(), static_cast<int>(back.size()));
    files::Write(name.c_str(), first);
    files::WriteBehind(false);
    if (!bSaved || back != save || !files::Write(name.c_str(), second) || ReadBytes(folder / "BEHIND").size() != second.size()
            || !profiles.DeleteSavedGame())
        return 9;
    const files::Behind behind;
    if (!files::Write(name.c_str(), first) || !files::Remove(name.c_str()) || files::Exists(name.c_str()) || files::Read(name.c_str(), data)
            || files::Remove(name.c_str()))
        return 7;
    files::Settle();
    if (fs::exists(folder / "BEHIND"))
        return 8;
    return 0;
}

std::u16string PageText() {
    std::u16string text;
    const std::function<void(CUIControl *)> look = [&](CUIControl *pControl) {
        if (auto *pText = dynamic_cast<CUIStaticTextControl *>(pControl);
                pText && pText->GetKeyCRC() == CRC("ui.shell.profilecorrupt.profilesettingscorrupt"))
            text = pText->GetTextCallback() ? pText->GetTextCallback()(pText->GetKeyCRC()) : u"";
        for (auto it = pControl->_ControlList.GetHead(); it; ++it)
            look(*it);
    };
    look(CStateUpdate::Get()._pCurrentMenu);
    return text;
}

}  // namespace

//   th_profile_tests [KILLS [PICTURE FOLDER]]
int main(int argc, char **argv) {
    const int kills = argc > 1 ? std::atoi(argv[1]) : 40;
    const fs::path pictures = argc > 2 ? argv[2] : "";
    int failures = 0;
    Install();
#ifndef _WIN32
    const fs::path killed = NewUserFolder();
    failures += KillWhileSaving(killed, kills);
#endif
    const fs::path user = NewUserFolder();
    const auto expect = [&](const std::string &what, int is, int wanted) {
        if (is != wanted) {
            std::printf("%s: %d, expected %d\n", what.c_str(), is, wanted);
            failures++;
        }
        return is == wanted;
    };
    if (!expect("start", Start(user, pictures), true))
        End(failures, user);
    CProfileManager &profiles = CProfileManager::Get();
    AddFiles(7);
    profiles.SaveSelectedProfile();
    // twice, so that there is one from before
    profiles._currentProfile._gameSettings._lastSPLevel = CRC(1u);
    profiles.SaveSelectedProfile();
    fs::path folder;
    for (const auto &entry : fs::recursive_directory_iterator(user))
        if (entry.path().filename() == "Profile")
            folder = entry.path().parent_path();
    if (!expect("the profile's folder", !folder.empty(), true))
        End(failures, user);

    const auto choose = [&] {
        while (State() != NETSTATE_MAINMENU)
            Press(gamepad::B);
        expect("its entry", SelectEntry(4), true);
        Press(gamepad::A);
        expect("the profiles", State(), NETSTATE_PROFILESELECTION);
        expect("the only one", SelectEntry(1), true);
        Press(gamepad::A, 60);
    };
    choose();
    expect("a good profile", State(), NETSTATE_MAINMENU);
#ifndef _WIN32
    expect("a full disk", SaveWithoutSpace(folder), 0);
#endif
    expect("files written behind", SaveBehind(folder), 0);
    expect("a file read behind", ReadBehind(folder), 0);
    // A damaged file: its sentence, once; the file as it was, under another name; the main menu
    const auto damage = [&](const std::string &name, CRC sentence) {
        const std::string good = ReadBytes(folder / name), bad = good.substr(0, good.size() / 2);
        if (!expect(name + " is there", !good.empty(), true))
            return;
        WriteBytes(folder / name, bad);
        choose();
        if (expect(name + ": the page", State(), NETSTATE_PROFILECORRUPT)) {
            const std::u16string wanted = LocationGetString(sentence), text = PageText();
            expect(name + ": the sentence", text.starts_with(wanted.substr(0, wanted.find(u'%'))), true);
            if (!pictures.empty())
                display::TakePicture(pictures / (name + ".png"));
            Frame(-1);
            Press(gamepad::A, 60);
        }
        expect(name + ": the main menu", State(), NETSTATE_MAINMENU);
        expect(name + " as it was", ReadBytes(folder / (name + ".damaged")) == bad, true);
        choose();
        expect(name + ": said once", State(), NETSTATE_MAINMENU);
    };
    damage("Priority", "ui.port.leftout.priority");
    damage("Score", "ui.port.leftout.score");
    damage("SAVE_R", "ui.port.leftout.replacements");
    expect("no replacements", profiles._currentProfile._ReplacementSaveCount, 0);
    damage("SAVE", "ui.port.leftout.save");
    expect("no save", profiles._currentProfile._SaveCount, 0);
    expect("the replay", profiles._currentProfile._ReplayCount, 1);
    damage("REPLAY", "ui.port.leftout.replay");
    expect("no replay", profiles._currentProfile._ReplayCount, 0);
    damage("Profile", "ui.port.leftout.profile");
    // Both of the profile's own: nothing of it can be used, and nothing is changed
    WriteBytes(folder / "Profile", "x");
    WriteBytes(folder / "Profile.before", "y");
    choose();
    expect("no profile: the page", State(), NETSTATE_PROFILECORRUPT);
    expect("no profile: the sentence", PageText() == LocationGetString("ui.shell.profilecorrupt.profilesettingscorrupt"), true);
    expect("its files", ReadBytes(folder / "Profile") == "x" && ReadBytes(folder / "Profile.before") == "y", true);
    Press(gamepad::A, 60);
    expect("the profiles again", State(), NETSTATE_PROFILESELECTION);
    End(failures, user);
}
