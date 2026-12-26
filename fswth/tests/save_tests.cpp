// A save from its writing to the mission that goes on from it: a mission is played and saved; then the save is loaded
// through the menus and the same input given, twice. Time, scripts and random numbers must go on where they were, and both
// loaded missions must be the same, bit for bit. A loaded mission is not quite the one that went on, in the original
// neither: bodies at rest wake up, men's matrices are made anew from their heading, men in vehicles become active, the
// camera cuts.
#include <cstdio>
#include <cstring>
#include <map>

#include "engine/tests/unread_file.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraAfterEffects.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Messages.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/saves.h"
#include "fswth/tests/driver.h"
#include "fswth/tests/heap_places.h"
#include "fswth/tests/state_parts.h"
#include "fswth/utility/CBitStream.h"

using namespace fswth;
using namespace fswth::driver;
using namespace fsw::tests;

namespace {

uint32_t Now() {
    return static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
}

// The same for the same time
void PlayFrame() {
    const uint32_t i = Now() / 33;
    g_Pad.leftX = static_cast<int16_t>(i % 200 < 100 ? 20000 : -12000);
    g_Pad.leftY = static_cast<int16_t>(i % 90 < 60 ? 30000 : 0);
    g_Pad.rightX = static_cast<int16_t>(i % 150 < 30 ? 25000 : 0);
    Frame(i % 40 < 3 ? (i % 80 < 3 ? static_cast<int>(gamepad::A) : static_cast<int>(gamepad::X)) : -1);
}

std::vector<unsigned char> TakeSave() {
    CBitStream stream(320000);
    CSettings::Get().SaveSaveStream(&stream);
    const auto *data = static_cast<const unsigned char *>(stream.GetBuffer());
    return {data, data + stream.TellByte()};
}

}  // namespace

//   th_save_tests [LEVEL [FRAMES]]    the level counts the entries of the page Restart; it is saved after so many frames
int main(int argc, char **argv) {
    const int level = argc > 1 ? std::atoi(argv[1]) : 5;
    const int frames = argc > 2 ? std::atoi(argv[2]) : 300;
    Install();
    const std::filesystem::path user = NewUserFolder();
    int failures = 0;
    const auto expect = [&](const char *what, int is, int wanted) {
        if (is != wanted) {
            std::printf("%s: %d, expected %d\n", what, is, wanted);
            failures++;
        }
        return is == wanted;
    };
    const auto same = [&](const char *what, const std::vector<unsigned char> &a, const std::vector<unsigned char> &b) {
        size_t at = 0;
        while (at < a.size() && at < b.size() && a[at] == b[at])
            at++;
        if (a.size() == b.size() && at == a.size())
            return;
        std::printf("%s: other from byte %zu on (%zu and %zu bytes)\n", what, at, a.size(), b.size());
        failures++;
    };
    const char *const pictures = std::getenv("TH_TEST_PICTURES");
    if (!expect("start", Start(user, pictures ? std::filesystem::path(pictures) / "x" : std::filesystem::path()), true))
        End(failures, user);
    CProfileManager::Get().SetAllChaptersDone();
    Reach(NETSTATE_PLAYMENU, gamepad::A, 1);
    Press(DOWN);
    Press(RIGHT);
    Press(gamepad::A);
    expect("Restart", State(), NETSTATE_RESTART);
    for (int i = 0; i < 12 && Selected() < level; i++)
        Press(DOWN);
    Press(gamepad::A);
    Press(gamepad::A);
    expect("the menu again", State(), NETSTATE_PLAYMENU);
    Press(LEFT);
    Press(UP);
    if (!expect("the mission", Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A), true))
        End(failures, user);
    for (int i = 0; i < frames; i++)
        PlayFrame();

    const std::vector<unsigned char> save = TakeSave();
    same("a second save", save, TakeSave());
    CSettings::Get().Save(true, false);
    expect("a save in the profile", CProfileManager::Get().HasSave(), true);
    // The mission's own save points overwrite it.
    const std::filesystem::path kept = user.string() + "_kept";
    const auto copy = std::filesystem::copy_options::recursive | std::filesystem::copy_options::overwrite_existing;
    files::Settle();
    std::filesystem::copy(user, kept, copy);
    // A loaded mission starts with a step of 30 ms, so this one goes on with the same.
    CReplayManager::Get()._fLockedFramerate = 33.3f;
    Frame();
    CReplayManager::Get()._fLockedFramerate = -1.0f;
    const uint32_t went = Now();
    const StateParts then = TakeParts();

    std::vector<unsigned char> loaded;
    std::map<uint32_t, StateParts> second;
    const auto toMenu = [&] {
        g_Pad = {};
        Press(START, 60);
        Press(RIGHT);
        Press(DOWN);
        Press(gamepad::A);
        for (int button : {DOWN, RIGHT})
            if (Selected() == 0)  // no
                Press(button);
        if (!expect("the menus", Reach(NETSTATE_MAINMENU, gamepad::A), true))
            End(failures, user);
        Frames(60);
        if (!expect("play menu", Reach(NETSTATE_PLAYMENU, gamepad::A, 1), true))
            End(failures, user);
        Frames(30);
    };
    for (int run = 0; run < 2; run++) {
        toMenu();
        std::filesystem::copy(kept, user, copy);
        expect("Continue", Selected(), 0);
        if (run && heap_places::Refuse(size_t{4} << 20)) {  // no memory for the level, this once: the save is as it was
            Press(gamepad::A, 0);
            for (int i = 0; i < 2000 && State() != NETSTATE_DOWNLOADEDLEVELCORRUPT; i++)
                Frame();
            expect("no memory", heap_places::HasRefused() && GetLevelFailure() == LevelFailure::MEMORY, true);
            expect("the play menu after it", Reach(NETSTATE_PLAYMENU, gamepad::A), true);
            Frames(30);
            expect("Continue after it", Selected(), 0);
        }
        Press(gamepad::A, 0);
        for (int i = 0; i < 2000 && State() != NETSTATE_SINGLEPLAYERLOOP; i++)
            Frame(State() == NETSTATE_INTROMOVIE && i % 20 < 3 ? static_cast<int>(gamepad::A) : -1);
        if (!expect("the mission again", State(), NETSTATE_SINGLEPLAYERLOOP))
            End(failures, user);
        expect("its time", static_cast<int>(Now()), static_cast<int>(went));
        StateParts parts = TakeParts();
        for (int part : {1, 4, 5, 6, 7})  // script and seeds
            if (parts.parts[part] != then.parts[part]) {
                std::printf("%s: other than when it was saved\n", StateParts::NAMES[part]);
                failures++;
            }
        const std::vector<unsigned char> now = TakeSave();
        if (run)
            same("the save after the second loading", loaded, now);
        loaded = now;
        // The unsteady hand of the camera is not part of a save, and the orders go to where the cursor is in its picture.
        g_CameraAfterEffects->Clear();
        CRandomManager::Get()._cameraRand._seed = 1;
        bool apart = false;
        for (int i = 0; i < 300 && !apart; i++) {
            if (run)
                apart = !ShowDifference(Now(), TakeParts(), second[Now()]);
            else
                second[Now()] = TakeParts();
            PlayFrame();
        }
        expect("the second time otherwise", apart, false);
    }
    // The men of a loaded mission on foot hear of the bullets that hit them
    CCore *apMen[256];
    const unsigned int men = CAIManager::Get().GetHumanTargetList(apMen, 256);
    int hit = 0, deaf = 0;
    for (unsigned int i = 0; i < men; i++) {
        CAISoldier *const pMan = apMen[i]->_pActor->GetSoldierPtr();
        if (!pMan || pMan->_pVehicle || pMan->_pSoldier->IsEnteringVehicle() || pMan->_pSoldier->IsExitingVehicle() ||
                pMan->DeathQueued() || pMan->_pSoldier->_DmgState != DMG_NONE)
            continue;
        pMan->_pSoldier->_bIsInvincible = false;
        MCharacterBulletHit kHit{nullptr, DMG_IMMOBILE, BODYPART_TORSO, DAMAGE_SCORE_TYPE(7)};
        DispatchMsg(kHit, pMan->GetID(), ZeroID(0));
        (pMan->DeathQueued() ? hit : deaf)++;
    }
    std::printf("%d men of the loaded mission can be hit\n", hit);
    expect("men that no bullet hurts", deaf, 0);
    expect("men that can be hit", hit > 3, true);

    // A save of another version says so; one that is none, that it can't be loaded.
    toMenu();
    const auto refuse = [&](const char *what, uint32_t begin, uint32_t version, CLoadSaveManager::TReadable wanted) {
        std::filesystem::copy(kept, user, copy);
        CBitStream stream(320000);
        CProfileManager::Get().GetSavedGame(&stream);
        stream.SeekBit(64);
        if (begin)
            stream.WriteI32(begin);
        else
            stream.ReadI32();
        stream.WriteI32(version);
        stream.SeekBit((320000 - 20) * 8);  // the signature follows
        expect(what, CProfileManager::Get().SaveSavedGame(&stream), true);
        Press(gamepad::A, 60);
        expect(what, State(), NETSTATE_SAVECORRUPTMSG);
        expect(what, CLoadSaveManager::s_Last, wanted);
        if (pictures)
            display::TakePicture(std::filesystem::path(pictures) / (std::string(what) + ".png")), Frames(2);
        expect(what, Reach(NETSTATE_PLAYMENU, gamepad::B, 3), true);
        Frames(30);
    };
    refuse("an older save", 0, CLoadSaveManager::SAVE_VERSION - 1, CLoadSaveManager::OLDER);
    refuse("a newer save", 0, CLoadSaveManager::SAVE_VERSION + 1, CLoadSaveManager::NEWER);
    refuse("a save without a version", 0x53424f53, 0, CLoadSaveManager::OLDER);
    refuse("no save", 0x12345678, 0, CLoadSaveManager::DAMAGED);
#ifndef _WIN32
    // One that can't be read now says so and stays.
    std::filesystem::copy(kept, user, copy);
    const std::filesystem::path file = saves::Path(CProfileManager::Get()._currentProfile._name.GetString()) / "FSW2SAVE";
    for (const Unread how : {Unread::LOOK, Unread::READ}) {
        const UnreadFile unread(file, how);
        CProfileManager::ForgetSave();
        Press(gamepad::A, 60);
        expect("a save that can't be read", State(), NETSTATE_SAVECORRUPTMSG);
        expect("what it is", CLoadSaveManager::s_Last, CLoadSaveManager::UNREADABLE);
        if (pictures)
            display::TakePicture(std::filesystem::path(pictures) / "a save that can't be read.png"), Frames(2);
        expect("the play menu after it", Reach(NETSTATE_PLAYMENU, gamepad::B, 3), true);
        Frames(30);
        expect("it stays", unread.IsUntouched(), true);
    }
    // It is read on the page and again at the end of the loading. Without the second time the mission would begin at its start,
    // and the first save there would take the place of this one.
    Press(gamepad::A, 0);
    for (int i = 0; i < 200 && State() == NETSTATE_PLAYMENU; i++)
        Frame();
    const UnreadFile unread(file, Unread::LOOK);
    expect("loading", State() != NETSTATE_PLAYMENU && State() != NETSTATE_SAVECORRUPTMSG && State() != NETSTATE_SINGLEPLAYERLOOP, true);
    for (int i = 0; i < 2000 && State() != NETSTATE_SINGLEPLAYERLOOP; i++)
        Frame(State() == NETSTATE_INTROMOVIE && i % 20 < 3 ? static_cast<int>(gamepad::A) : -1);
    expect("the mission of a save that can't be read any more", State(), NETSTATE_SINGLEPLAYERLOOP);
    expect("where it was saved", static_cast<int>(Now()), static_cast<int>(went));
    expect("it stays too", unread.IsUntouched(), true);
#endif
    std::filesystem::remove_all(kept);
    End(failures, user);
}
