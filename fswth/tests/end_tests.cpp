// The end of a mission: the first one is won or lost by its own script (CWinBehavior) a few seconds after its start, then
// the pages of the score are gone through, up to the next mission or back to the start of this one.
#include <cstdio>
#include <cstring>
#include <string>

#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/scriptbehaviors/CWinBehavior.h"
#include "fswth/tests/driver.h"

using namespace fswth;
using namespace fswth::driver;

namespace {

std::string g_Pictures;
int g_Shown;
enetstate g_Last = NETSTATE_LAST;

// Every new state, and with pictures one of it 40 frames later
void Step(int button = -1) {
    static int age;
    Frame(button);
    if (State() != g_Last) {
        g_Last = State();
        age = 0;
        std::printf("frame %u: state %d, level %08x\n", frame::Count(), g_Last, CSettings::Get()._currentLevel.crc);
    }
    if (++age == 40 && !g_Pictures.empty())
        display::TakePicture(std::filesystem::path(g_Pictures) / (std::to_string(100 + g_Shown++) + "-" + std::to_string(g_Last) + ".png"));
}

void Steps(int count) {
    for (int i = 0; i < count; i++)
        Step();
}

bool EndMission(bool bWon) {
    const CRC player = CFactionManager::Get()._crcSinglePlayerFaction;
    for (auto *node = CScriptManager::Get()._Scripts.GetFirst(); node; node = node->next)
        if (auto *pWin = dynamic_cast<CWinBehavior *>(node->info))
            if (pWin->_factionList.GetCount() && (pWin->_factionList.GetFirst()->info == player) == bWon) {
                pWin->OnEnd();
                return true;
            }
    return false;
}

}  // namespace

//   th_end_tests [won | lost | drill | quit] [--mission N] [--pictures DIR]    N: 0..11
int main(int argc, char **argv) {
    bool bWon = true;
    int mission = -1, choice = 0;  // after a lost mission: retry, quit, the battle drill's film
    for (int i = 1; i < argc; i++) {
        const int after = !std::strcmp(argv[i], "lost") ? 0 : !std::strcmp(argv[i], "quit") ? 1 : !std::strcmp(argv[i], "drill") ? 2 : -1;
        if (after >= 0) {
            bWon = false;
            choice = after;
        }
        if (!std::strcmp(argv[i], "--mission") && i + 1 < argc)
            mission = std::atoi(argv[++i]);
        else if (!std::strcmp(argv[i], "--pictures") && i + 1 < argc)
            g_Pictures = argv[++i];
    }
    Install();
    const std::filesystem::path user = NewUserFolder();
    int failures = 0;
    const auto expect = [&](const char *what, bool is) {
        if (!is) {
            std::printf("failed: %s\n", what);
            failures++;
        }
        return is;
    };
    if (!expect("start", Start(user, g_Pictures.empty() ? std::filesystem::path() : std::filesystem::path(g_Pictures) / "x.png")))
        End(failures, user);
    if (mission >= 0) {
        expect("chosen", ChooseMission(mission));
    }
    if (!expect("mission", Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A)))
        End(failures, user);
    // The opening scene, then a little of the mission
    for (int i = 0; i < 3000 && CHUDCmd::Get().IsFlag(CHUDCmd::CINERACTIVE_MODE); i++)
        Step();
    Steps(150);
    const CRC level = CSettings::Get()._currentLevel;
    expect("the mission has its end", EndMission(bWon));
    if (expect("score", Reach(NETSTATE_SCOREOVERVIEW, -1))) {
        Steps(60);
        for (const auto &[button, state] : {std::pair{gamepad::RIGHT_TRIGGER, NETSTATE_SCOREPERFORMANCE},
                     std::pair{gamepad::RIGHT_TRIGGER, NETSTATE_SCOREMEDALS}, std::pair{gamepad::RIGHT_TRIGGER, NETSTATE_SCOREOVERVIEW}}) {
            Step(button), Step(button);
            Steps(60);
            expect("next page of the score", State() == state);
        }
    }
    // Accept goes on: to the page of the next mission or to what to do after a lost one, and into a mission again
    for (int i = 0; i < 40 && State() != NETSTATE_LEVELLOADING && State() != NETSTATE_BIOS; i++) {
        Steps(60);
        for (; State() == NETSTATE_GAMEFAILEDMSG && choice; choice--)
            Press(DOWN);
        for (int button : {DOWN, RIGHT})
            if (State() == NETSTATE_QUITCONFIRMMENU && Selected() == 0)  // no
                Press(button);
        Step(gamepad::A), Step(gamepad::A);
    }
    if (State() == NETSTATE_BIOS) {  // that was the last mission: what became of the men, then the menu
        Steps(60);
        expect("main menu", Reach(NETSTATE_MAINMENU, gamepad::B, 5));
        End(failures, user);
    }
    Steps(400);
    expect("in a mission", State() == NETSTATE_SINGLEPLAYERLOOP || State() == NETSTATE_HINT);
    expect("which one", (CSettings::Get()._currentLevel == level) != bWon);
    End(failures, user);
}
