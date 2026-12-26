// The whole program from its start: through the menus into a mission, a restart, back to the menus and in again.
// No window, no sound, 33 ms a frame; the buttons are pressed until the wanted state is there.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

#include "fswth/ai/CAIOrator.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CHumanCore.h"
#include "fswth/tests/driver.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/utility/LocationStrings.h"

using namespace fswth;
using namespace fswth::driver;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            failures++; \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
        } \
    } while (0)

int main(int, char **) {
    Install();
    const std::filesystem::path user = NewUserFolder();
    CHECK(Start(user));
    CApplicationManager &manager = CApplicationManager::Get();
    for (int round = 0; round < 2 && !failures; round++) {
        CHECK(Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A));
        const uint32_t start = frame::Count();
        while (frame::Count() < start + 150)
            Frame();
        // ui.ini was read; the men's names came with their records and have a text
        CHECK(s_RINameColor.r == 226 && s_RINameColor.g == 138 && s_RINameColor.b == 12 && s_RINameColor.a == 255);
        int named = 0;
        for (auto *node = CSpawnManager::Get().GetCoreList().GetFirst(); node; node = node->GetNext()) {
            const char *name = node->info->GetDisplayName();
            if (name && *name && *LocationGetString(CRC((std::string("charnames.display.") + name).c_str())))
                named++;
        }
        CHECK(named > 5);
        // Each man of the squad has lines of his own for what the voices' list says he may say
        int men = 0, silent = 0, lines = 0;
        for (auto *node = CSpawnManager::Get()._aiActorList.first; node; node = node->next) {
            CAISoldier *pSoldier = node->info->GetSoldierPtr();
            if (!pSoldier || !pSoldier->_pSoldier || pSoldier->_pCore->_cFaction != CPlayerManager::Get().GetLocalPlayer()->_cFactionName)
                continue;
            int own = 0;
            for (auto bucket = CAIVOManager::Get()._Buckets.GetHead(); bucket; bucket++)
                for (auto who = (*bucket)._Subscribers.GetHead(); who; who++) {
                    char cue[0x80];
                    CAIOrator::BuildCueName(pSoldier, (*who)._CueName, cue);
                    VO_TABLE table;
                    int variation;
                    own += GetSubtitleLine(CRC(cue), table, variation) != nullptr;
                }
            men++;
            lines += own;
            silent += !own && std::strcmp(pSoldier->_pSoldier->_Voice.GetString(), "Stevens");  // only speaks in films
        }
        std::printf("%d men of the squad, %d lines\n", men, lines);
        CHECK(men > 3 && !silent);
        manager.RestartCurrentContext();
        while (frame::Count() < start + 300)
            Frame();
        CHECK(State() == NETSTATE_SINGLEPLAYERLOOP);
        for (int pause = 0; pause < 2; pause++) {
            CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_PAUSE_MENU;  // was the controller's start button
            Press(-1, 60);
            CHECK(State() == NETSTATE_SINGLEPLAYERPAUSEMENU);
            // Over the grey "save replay" to quit, and back by options
            CHECK(Selected() == 0);
            Press(DOWN);
            CHECK(Selected() == 3);
            Press(UP);
            CHECK(Selected() == 2);
            Press(LEFT);
            CHECK(Selected() == 0);
            if (pause == 0) {  // resume
                Press(gamepad::A, 60);
                CHECK(State() == NETSTATE_SINGLEPLAYERLOOP);
            }
        }
        Press(START, 60);
        CHECK(State() == NETSTATE_SINGLEPLAYERLOOP);
        // Pressed while the page comes in: Down counts once it is there
        CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_PAUSE_MENU;
        Press(-1, 2);
        CHECK(CMenuSystem::IsBkgdAnimating());
        Press(DOWN, 1);
        CHECK(CMenuSystem::IsBkgdAnimating());
        Press(-1, 80);
        CHECK(Selected() == 3);
        Press(UP);
        Press(LEFT);
        // Two columns: resume, save replay | quit in the second, below load
        Press(RIGHT);
        Press(DOWN);
        Press(gamepad::A);
        for (int button : {DOWN, RIGHT})
            if (Selected() == 0)  // no
                Press(button);
        CHECK(Selected() == 1);
        Press(gamepad::A);
        CHECK(Reach(NETSTATE_MAINMENU, gamepad::A));
    }
    End(failures, user);
}
