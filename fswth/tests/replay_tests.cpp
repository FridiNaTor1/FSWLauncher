// A replay from its recording to its end: a mission is played, the replay saved from the pause menu under a typed name,
// chosen in the menus and played. It must run through to the time it was saved at; the hash of the state in it is compared
// every second, and a difference ends the playback at once. The profile's gore option is
// changed in between: the recording's own counts. Then the same with a mission that goes on from a save.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <map>

#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/hash_log.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"
#include "fswth/tests/state_parts.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"

using namespace fswth;
using namespace fswth::driver;

namespace {

// Somewhere to go, a few steps away
ZeroVector3 Near(const ZeroVector3 &from) {
    ZeroList<CAICell *> cells;
    CAICellmap::Get().GetFullCellList(cells);
    ZeroVector3 best = from;
    for (auto *node = cells.GetFirst(); node; node = node->GetNext()) {
        const ZeroVector3 pos = node->info->GetPos();
        const float away = std::hypot(pos.x - from.x, pos.z - from.z);
        if (away < 12.0f && std::fabs(pos.y - from.y) < 2.0f && away > std::hypot(best.x - from.x, best.z - from.z))
            best = pos;
    }
    return best;
}

}  // namespace

//   th_replay_tests [DIR [LEVEL]]    pictures of both into DIR; the level counts the entries of the page Restart; the environment's TH_TEST_HASHES names a file for the
//                            hashes of every second (tools/th/hashparts.py)
int main(int argc, char **argv) {
    const char *pictures = argc > 1 ? argv[1] : nullptr;
    const int level = argc > 2 ? std::atoi(argv[2]) : 5;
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
    if (!expect("start", Start(user, pictures ? std::filesystem::path(pictures) / "x" : std::filesystem::path()), true))
        End(failures, user);
    CProfileManager::Get().SetAllChaptersDone();
    if (const char *file = std::getenv("TH_TEST_HASHES"))
        hash_log::Open(file);
    // campaign 0, chapter 1, levels from 2 on; the first of them has no co-op and no replays
    Reach(NETSTATE_PLAYMENU, gamepad::A, 1);
    Press(DOWN);
    Press(RIGHT);
    Press(gamepad::A);
    expect("Restart", State(), NETSTATE_RESTART);
    for (int i = 0; i < 12 && Selected() < level; i++)
        Press(DOWN);
    Press(gamepad::A);
    expect("the level's difficulty", State(), NETSTATE_DIFFICULTY);
    Press(gamepad::A);
    expect("the menu again", State(), NETSTATE_PLAYMENU);
    Press(LEFT);
    Press(UP);
    if (!expect("the mission", Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A), true))
        End(failures, user);
    // pictures of the recording and of the playback at the same times
    uint32_t taken = 0;
    const auto picture = [&](const char *name) {
        const uint32_t second = static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs()) / 1000;
        if (pictures && second % 4 == 2 && second != taken) {
            taken = second;
            display::TakePicture(std::filesystem::path(pictures) / (name + std::to_string(second) + ".png"));
        }
    };
    std::map<uint32_t, StateParts> recorded;
    bool apart = false;
    CReplayManager &replays = CReplayManager::Get();
    CProfileManager &profiles = CProfileManager::Get();
    // walk, look around, give orders; a man sent ahead to scout with the radar held open, which sorts the team's men anew:
    // a playback has to know of it, though it is no order
    int whole = 0;
    const auto play = [&](int frames, int held) {
        recorded.clear();
        whole = 0;
        for (int i = 0; i < frames || (whole < held && i < frames + 6000); i++) {
            CCore *const pViewed = CHUDCmd::Get().GetViewedCore();
            CAITeam *const pTeam = pViewed && pViewed->GetAISoldier() ? pViewed->GetAISoldier()->GetTeam() : nullptr;
            if (i % 200 == 40 && pTeam && pTeam->GetLeader())
                CNetCommands::Get().SendMoveFast(pTeam->GetRoot()->_Label, MCommandOrder::SPECIAL_ORDER_CMDORD, BUDDY_TEAM_NONE,
                        ZeroVector3(0.0f, 0.0f, 1.0f), nullptr, Near(pTeam->GetLeader()->GetFeetPos()), false,
                        ZeroVector3(0.0f, 0.0f, 1.0f), false, nullptr, 0xffffffffu);
            const bool bRadar = i % 100 >= 50;
            g_HUDStateMachine->_HUDStateTeamRadar._bRadarLocked = bRadar;
            whole += bRadar && pTeam && pTeam->IsBuddyTeam() && !pTeam->GetRoot()->_bBuddiesMoved;
            picture("recorded");
            recorded[static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs())] = TakeParts();
            g_Pad.leftX = static_cast<int16_t>(i % 200 < 100 ? 20000 : -12000);
            g_Pad.leftY = static_cast<int16_t>(i % 90 < 60 ? 30000 : 0);
            g_Pad.rightX = static_cast<int16_t>(i % 150 < 30 ? 25000 : 0);
            Frame(i % 40 < 3 ? (i % 80 < 3 ? static_cast<int>(gamepad::A) : static_cast<int>(gamepad::X)) : -1);
        }
        g_Pad = {};
        g_HUDStateMachine->_HUDStateTeamRadar._bRadarLocked = false;
        std::printf("the radar was held over a divided team for %d steps\n", whole);
        expect("the radar over a divided team", whole > 0, true);
        expect("recording", replays._pRecordData != nullptr, true);
    };
    // on the pause page; the time it was saved at
    const auto saveReplay = [&](const char *name, int count) {
        const uint32_t end = static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
        Press(DOWN);
        Press(gamepad::A);
        expect("the name", State(), NETSTATE_REPLAYNAMESELECTION);
        Type(name);
        Key(SDL_SCANCODE_RETURN);
        expect("saved", State(), NETSTATE_REPLAYSAVED);
        expect("replays", profiles._currentProfile._ReplayCount, count);
        Press(gamepad::A);
        expect("pause menu", State(), NETSTATE_SINGLEPLAYERPAUSEMENU);
        return end;
    };
    const auto pause = [&] {
        while (State() == NETSTATE_HINT)
            Press(gamepad::A);
        for (int i = 0; i < 4 && State() == NETSTATE_SINGLEPLAYERLOOP; i++)
            Press(START, 60);
        expect("pause", State(), NETSTATE_SINGLEPLAYERPAUSEMENU);
    };
    // from the pause page to the play menu
    const auto leave = [&] {
        // quit is the second of the second column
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
    };
    const auto openReplays = [&] {
        Press(UP);
        Press(RIGHT);
        expect("Replays", Selected(), 2);
        Press(gamepad::A);
        expect("the replay's page", State(), NETSTATE_REPLAYSELECTION);
    };
    // The profile's option, as another copy or player has it
    const auto setGore = [](bool bGore) {
        CUIVideoSettings &video = CUIVideoSettings::Get();
        video._videoOptions._bGore = bGore;
        video.SaveChanges();
        video.ApplyChanges();
    };
    const auto playBack = [&](uint32_t end, bool bGore) {
        // the level's film comes first here too
        if (!expect("the replay's mission", Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A), true))
            End(failures, user);
        expect("playback", replays._pPlaybackData != nullptr, true);
        expect("the option of the profile", CUIVideoSettings::Get()._videoOptions._bGore, !bGore);
        expect("the option of the recording", CGameWorld::_bGoreOption, bGore);
        // The state follows from the commands alone, not from what is in the picture
        g_bLookAway = true;
        uint32_t last = 0;
        for (int i = 0; i < 20000 && replays._pPlaybackData; i++) {
            last = static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
            picture("played");
            if (const auto then = recorded.find(last); !apart && then != recorded.end())
                apart = !ShowDifference(last, TakeParts(), then->second);
            Frame();
        }
        g_bLookAway = false;
        expect("the playback's end", static_cast<int>(last), static_cast<int>(end));
        // the player takes over where it ended
        expect("recording again", replays._pRecordData != nullptr, true);
        CUIVideoSettings::Get().ApplyChanges();
        expect("the recording's option still", CGameWorld::_bGoreOption, bGore);
        // a hint that playing back kept hidden (CActivatePopup::Show) comes up now, as it was there while recording
        expect("mission goes on", State() == NETSTATE_HINT ? NETSTATE_SINGLEPLAYERLOOP : State(), NETSTATE_SINGLEPLAYERLOOP);
    };

    play(600, 120);
    pause();
    uint32_t end = saveReplay("TEST 1", 1);
    leave();
    setGore(false);
    openReplays();
    // One of the version before, which has no lines, is not begun: the page says that it can't be loaded
    {
        const ZeroWideStrT<64> name(profiles._currentProfile._replays[0]._name);
        CBitStream good(0x100000), old(0x100000);
        expect("the replay's file", profiles.GetReplay(&good, name), true);
        CReplayHeader header;
        std::memcpy(static_cast<void *>(&header), good.GetBuffer(), sizeof header);
        const uint32_t size = header._kData._linesAt + header._kData._linesSize;
        expect("it has lines", header._kData._linesSize >= 8 && header._kData._linesSize < 0x10000, true);
        good.SeekByte(size);
        header._lVersion--;
        old.WriteData(good.GetBuffer(), size);
        std::memcpy(old.GetBuffer(), static_cast<const void *>(&header), sizeof header);
        expect("the old one's file", profiles.SaveStream(&old, name._buf, profiles._currentProfile), true);
        Press(gamepad::A);
        expect("the old one", State(), NETSTATE_REPLAYCORRUPTMSG);
        expect("no playback", replays._pPlaybackData == nullptr, true);
        Press(gamepad::A);
        expect("the replay's page again", State(), NETSTATE_REPLAYSELECTION);
        expect("the file again", profiles.SaveStream(&good, name._buf, profiles._currentProfile), true);
    }
    playBack(end, true);

    // A recording that goes on from a save begins with it
    while (State() == NETSTATE_HINT)
        Press(gamepad::A);
    CSettings::Get().Save(true, false);
    expect("a save", profiles.HasSave(), true);
    const uint32_t saved = static_cast<uint32_t>(ZeroTime::GetSimTime().GetTimeMs());
    pause();
    leave();
    if (!expect("the mission from the save", Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A), true))
        End(failures, user);
    expect("the profile's option", CGameWorld::_bGoreOption, false);
    expect("it goes on", ZeroTime::GetSimTime().GetTimeMs() >= saved, true);
    play(300, 60);
    pause();
    end = saveReplay("TEST 2", 2);
    leave();
    setGore(true);
    // Neither it nor a long one costs the profile, which is read as at the program's start
    const auto chooseProfile = [&](int count, bool bLeftOut = false) {
        while (State() == NETSTATE_PLAYMENU)
            Press(gamepad::B);
        expect("its entry", SelectEntry(4), true);
        Press(gamepad::A);
        expect("the profiles", State(), NETSTATE_PROFILESELECTION);
        expect("the only one", SelectEntry(1), true);
        Press(gamepad::A, 60);
        if (bLeftOut) {
            expect("the page about what was left out", State(), NETSTATE_PROFILECORRUPT);
            Press(gamepad::A, 60);
        }
        expect("no page about a corrupt profile", State(), NETSTATE_MAINMENU);
        expect("the profile's replays", profiles._currentProfile._ReplayCount, count);
        SelectEntry(0);
        expect("play menu", Reach(NETSTATE_PLAYMENU, gamepad::A, 1), true);
    };
    chooseProfile(2);
    CBitStream large(400000);
    large.SeekByte(390000);
    wchar name[] = {'L', 'O', 'N', 'G', 0};
    expect("a long one", profiles.SaveReplay(&large, ZeroWideStrT<64>(name)), true);
    chooseProfile(3);
    // A damaged one is left out
    for (const auto &entry : std::filesystem::recursive_directory_iterator(user))
        if (entry.is_regular_file() && entry.file_size() > 390000)
            std::filesystem::resize_file(entry.path(), 1000);
    chooseProfile(2, true);
    openReplays();
    Press(DOWN);
    playBack(end, false);
    End(failures, user);
}
