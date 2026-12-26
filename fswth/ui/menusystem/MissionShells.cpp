#include "fswth/ui/menusystem/MissionShells.h"

#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputSysPort.h"
#include "fswth/libraries/menu/input/CUIInputSystem.h"
#include "fswth/main/MissionHandler.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/ui/menusystem/CMenuSystem.h"

namespace fswth::mission_shells {

using local_players::Count;
using local_players::Current;

static int g_Owner;

// The game itself, or a page of a window
static bool IsWindowState(enetstate state) {
    switch (state) {
    case NETSTATE_SINGLEPLAYERLOOP:
    case NETSTATE_MULTIPLAYERLOOP:
    case NETSTATE_HINT:
    case NETSTATE_REPORTING:
    case NETSTATE_OBJECTIVES:
    case NETSTATE_RADARMAP:
    case NETSTATE_SPAWNMAP:
        return true;
    default:
        return false;
    }
}

static bool IsWindowRequest(CMenuSystem::RequestType request) {
    switch (request) {
    case CMenuSystem::REQUEST_NONE:
    case CMenuSystem::REQUEST_HINT_MENU:
    case CMenuSystem::REQUEST_REPORTING_MENU:
    case CMenuSystem::REQUEST_OBJECTIVES_MENU:
    case CMenuSystem::REQUEST_RADAR_MENU:
    case CMenuSystem::REQUEST_SPAWN_MENU:
        return true;
    default:
        return false;
    }
}

Machine::Machine() : Scope(g_Owner, 0) {}

Focus::Focus(int player) : Scope(player, Count() == 1 || (IsOpen() && g_Owner == player) ? 0 : player + 1) {}

bool IsOpen() {
    return Count() > 1 && !IsWindowState(CNetState::_Flow[0]._State);
}

int GetOwner() {
    return g_Owner;
}

bool IsInWindow() {
    return IsOpen() && !MissionHandler::Get()._bPaused && CNetState::Get().IsShared();
}

bool HasInput() {
    const Focus focus(Current());
    return CMenuSystem::Get().HasInput();
}

static void SetOwner(int player) {
    if (g_Owner == player)
        return;
    {
        const Machine before;
        CMenuSystem::Get().ReleaseCaptures();
    }
    g_Owner = player;
    const Machine now;
    CMenuSystem::Get().SetupCaptures();
}

void Init(const char *menus) {
    g_Owner = 0;
    if (Count() == 1)
        return;
    local_players::ForEach([&] {
        CMenuSystem::Init();
        CMenuSystem::Get().SetShellActive(false, false);
        CMenuSystem::Get().SetInGame(true);
        CMenuSystem::Get().LoadMenus(menus);
        *CNetState::_Flow = CNetState::Flow();
    });
}

void Cleanup() {
    if (Count() == 1)
        return;
    SetOwner(0);
    local_players::ForEach([] { CMenuSystem::CleanupShell(); });
}

// A window's page makes way as for the original's interrupts (CStateUpdate::EnterInGameInterrupt)
static void CloseWindow() {
    const enetstate state = CNetState::_Flow->_State;
    if (state == NETSTATE_SINGLEPLAYERLOOP || state == NETSTATE_MULTIPLAYERLOOP || state == NETSTATE_IDLE)
        return;
    g_HUDStateMachine->SetDefaultState();
    CMenuSystem::Get().ActivateInGameShell(false, false);
    CNetState::Get().Update(NETSTATEEVENT_OK, 0, nullptr);
}

void Update(int dt) {
    if (Count() == 1) {
        CMenuSystem::Get().Update(dt);
        return;
    }
    CMenuSystem::RequestType request = CMenuSystem::REQUEST_NONE;
    local_players::ForEach([&] {
        CMenuSystem &menus = CMenuSystem::Get();
        const bool bLost = g_InputSysPort->IsControllerDisconnected();
        if (IsWindowRequest(menus._MenuRequest) && !bLost)
            return;
        if (!IsOpen() && request == CMenuSystem::REQUEST_NONE) {
            SetOwner(Current());
            if (!IsWindowRequest(menus._MenuRequest))
                request = menus._MenuRequest;
        }
        if (!IsWindowRequest(menus._MenuRequest))
            menus._MenuRequest = CMenuSystem::REQUEST_NONE;
    });
    {
        const Machine machine;
        if (request != CMenuSystem::REQUEST_NONE)
            CMenuSystem::Get()._MenuRequest = request;
        CMenuSystem::Get().Update(dt);
    }
    const bool bOpen = IsOpen();
    if (!bOpen)
        SetOwner(0);
    split_screen::ForEachWindow([&] {
        if (bOpen && !IsInWindow()) {
            CUIInputSystem::Get().ClearEvents();  // the game stands still, and so do the windows
            return;
        }
        if (bOpen && g_Owner == Current()) {
            CloseWindow();
            return;
        }
        // Every window begins where the machine's shell is while the game runs
        const CNetState::Flow &machine = CNetState::_Flow[0];
        if (!IsWindowState(CNetState::_Flow->_State)) {
            if (bOpen || (machine._State != NETSTATE_SINGLEPLAYERLOOP && machine._State != NETSTATE_MULTIPLAYERLOOP))
                return;
            *CNetState::_Flow = machine;
        }
        CMenuSystem::Get().Update(dt);
    });
}

}  // namespace fswth::mission_shells
