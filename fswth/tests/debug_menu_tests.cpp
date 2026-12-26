// The debug menu in a running mission: names, the original's lists through its own menu, what the commands do, and that a
// mission in which one changed the game keeps no score and no replay, also after a saved game.
#include <SDL.h>

#include <cstdio>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"
#include "fswth/runtime/debug_commands.h"
#include "fswth/runtime/debug_menu.h"
#include "fswth/runtime/debug_names.h"
#include "fswth/runtime/debug_overlays.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/tests/driver.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/CRealtimeTuner.h"

using namespace fswth;
using namespace fswth::driver;

static int failures = 0;

static bool Expect(const char *what, bool is) {
    if (!is) {
        std::printf("%s: failed\n", what);
        failures++;
    }
    return is;
}

static bool Has(const std::string &text, const char *part) {
    return text.find(part) != std::string::npos;
}

static bool SavedMark() {
    CBitStream stream(65536);
    CScoreManager &scores = CScoreManager::Get();
    scores.LoadSave(&stream, LSP_TYPE_SAVE);
    const int targets = scores._scoreTargetList.GetCount();
    scores._bDebugUsed = !scores._bDebugUsed;
    stream.SeekBit(0);
    scores._scoreTargetList.DeleteAll();
    scores.LoadSave(&stream, LSP_TYPE_LOAD);
    Expect("score targets after loading", scores._scoreTargetList.GetCount() == targets);
    return scores._bDebugUsed;
}

int main(int, char **) {
    using debug_commands::Run;
    Install();
    const std::filesystem::path user = NewUserFolder();
    if (!Expect("start", Start(user)))
        End(failures, user);
    CProfileManager::Get().SetAllChaptersDone();
    Reach(NETSTATE_PLAYMENU, gamepad::A, 1);
    Press(DOWN);
    Press(RIGHT);
    Press(gamepad::A);
    for (int i = 0; i < 12 && Selected() < 5; i++)
        Press(DOWN);
    Press(gamepad::A);
    Press(gamepad::A);
    Press(LEFT);
    Press(UP);
    if (!Expect("the mission", Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A)))
        End(failures, user);
    Frames(60);

    // looking
    CScoreManager &scores = CScoreManager::Get();
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(CFactionManager::Get().GetLocalAlpha(), false);
    CCore *men[8] = {};
    if (!Expect("team alpha", pTeam && pTeam->GetSoldiersDeep(men, 8, 0) > 1))
        End(failures, user);
    CCore *pCore = men[1];
    CAISoldier *pMan = pCore->GetAISoldier();
    Expect("list factions", Has(Run("list factions"), "FACT_"));
    const std::string name = debug_names::Text(pCore);
    Expect("a man's name", !name.empty() && name[0] != '#' && name[0] != '-');
    Expect("a name and back", debug_names::Value(name.c_str()) == pCore->_cCoreName);
    Expect("an unknown name and back", debug_names::Value(debug_names::Text(CRC("no such name here"))) == CRC("no such name here"));
    Expect("list cores", Has(Run("list cores"), name.c_str()));
    Expect("list objectives", !Run("list objectives").empty());
    Expect("core", Has(Run("core " + name), "health"));
    Expect("help", Has(Run("help"), "teleport"));
    Expect("unknown command", !Run("nonsense").empty());
    debug_menu::SetOpen(true);
    Expect("open", debug_menu::IsOpen());
    for (const char *line : {"menu original on", "menu choose All Cores", "menu key enter", "menu key back"}) {
        debug_menu::Post(line);
        Frames(2);
    }
    const uint32_t effects = CRandomManager::Get().GetEffectsRand()._seed;
    for (const debug_overlays::Overlay &overlay : debug_overlays::All())
        Expect(overlay.name, Has(Run(std::string("draw ") + overlay.name + " on"), " is on") && *overlay.value);
    ZeroCamera *pCamera = ZeroVideo::GetVideo()->GetCamera();
    for (int i = 0; i < 3; i++)
        debug_overlays::Render(pCamera);
    Expect("drawing takes no random numbers", CRandomManager::Get().GetEffectsRand()._seed == effects);
    Frames(5);
    for (const debug_overlays::Overlay &overlay : debug_overlays::All())
        Run(std::string("draw ") + overlay.name + " off");
    debug_menu::SetOpen(false);
    Expect("closed", !debug_menu::IsOpen());
    Expect("looking leaves no mark", !scores._bDebugUsed && !SavedMark());
    scores._bDebugUsed = false;

    // the original's console and tuner, by their keys
    SDL_Event event{};
    const auto key = [&event](SDL_Keycode code, uint16_t mod = 0) {
        for (const uint32_t type : {SDL_KEYDOWN, SDL_KEYUP}) {
            event = {};
            event.type = type;
            event.key.keysym.sym = code;
            event.key.keysym.mod = mod;
            debug_menu::HandleEvent(event);
        }
        Frames(1);
    };
    const auto type = [&event](const char *pText) {
        event = {};
        event.type = SDL_TEXTINPUT;
        std::snprintf(event.text.text, sizeof event.text.text, "%s", pText);
        debug_menu::HandleEvent(event);
        Frames(1);
    };
    ZeroConsole &console = ZeroConsole::Get();
    key(SDLK_BACKQUOTE, KMOD_LCTRL);
    Expect("the console opens", debug_menu::IsOpen() && console.IsActive());
    type("vehicle.phy");
    key(SDLK_TAB);
    Expect("tab completes", console._InputBuffer == "vehicle.physdisplay");
    type(" on");
    key(SDLK_RETURN);
    Expect("a variable of the console", s_bDebugDisplay && !console._InputBuffer.GetLength());
    key(SDLK_UP);
    Expect("the last line again", console._InputBuffer == "vehicle.physdisplay on");
    key(SDLK_ESCAPE);
    s_bDebugDisplay = false;
    type("time");
    key(SDLK_RETURN);
    Expect("our commands in it", console._Scrollback.GetFirst() && console._Scrollback.GetFirst()->info.BeginsWith("frame"));
    key(SDLK_BACKQUOTE, KMOD_LCTRL);
    Expect("the console closes", !debug_menu::IsOpen() && !console.IsActive());
    Expect("its commands from ours", Has(Run("cinematic.animations"), "true"));
    Expect("still no mark", !scores._bDebugUsed);
    CRealtimeTuner &tuner = CRealtimeTuner::Get();
    key(SDLK_F9);
    debug_menu::Post("menu original tuner");
    Frames(1);
    const int closed = tuner._DisplayList.GetCount();
    key(SDLK_RIGHT);
    Expect("the tuner's group opens", tuner.GetActive() && closed == 1 && tuner._DisplayList.GetCount() == 24);
    Expect("that changes nothing", !scores._bDebugUsed);
    key(SDLK_DOWN);
    const float speed = CPhysicalVehicleMoveToPoint::MAX_SPEED;
    key(SDLK_RIGHT);
    Expect("a value goes up", CPhysicalVehicleMoveToPoint::MAX_SPEED > speed && scores._bDebugUsed);
    key(SDLK_LEFT);
    key(SDLK_F9);
    Expect("the tuner closes", !tuner.GetActive());
    scores._bDebugUsed = false;

    // the window by pad: both sticks for a second, then the pad is the menu's own
    const auto pad = [](uint32_t buttons, int steps) {
        bool bTaken = true;
        for (int i = 0; i < steps; i++) {
            fsw::input::InputFrame input;
            input.pad[0].connected = true;
            input.pad[0].buttons = static_cast<decltype(input.pad[0].buttons)>(buttons);
            debug_menu::TakeInput(input);
            bTaken &= !input.pad[0].buttons && input.pad[0].connected;
            debug_menu::Build(640, 480);
            Frames(1);
        }
        return bTaken;
    };
    debug_menu::Post("menu original off");
    Frames(1);
    pad(0, 1);  // what closed it must be let go first
    Expect("closed, the game gets the pad", !pad(fsw::input::kCross, 1));
    pad(0, 1);
    pad(fsw::input::kL3 | fsw::input::kR3, 29);
    Expect("not yet a second", !debug_menu::IsOpen());
    pad(fsw::input::kL3 | fsw::input::kR3, 2);
    Expect("both sticks open the menu", debug_menu::IsOpen());
    pad(0, 2);
    debug_menu::Post("menu page Draw");
    Frames(1);
    pad(0, 3);
    const auto on = [] {
        int count = 0;
        for (const debug_overlays::Overlay &overlay : debug_overlays::All())
            count += *overlay.value;
        return count;
    };
    bool bTaken = true;
    for (int i = 0; i < 4 && !on(); i++) {
        for (const uint32_t button : {fsw::input::kDown, fsw::input::kCross})
            bTaken &= pad(button, 2) && pad(0, 2);
    }
    Expect("down and A choose what to draw", on() == 1);
    Expect("the game gets nothing of it", bTaken);
    for (const debug_overlays::Overlay &overlay : debug_overlays::All())
        *overlay.value = false;
    pad(fsw::input::kL3 | fsw::input::kR3, 31);
    pad(0, 1);
    Expect("both sticks close it", !debug_menu::IsOpen());
    Expect("no mark by pad", !scores._bDebugUsed);

    // not online
    auto &network = CNetManager::Get()._state;
    const auto offline = network;
    network = MULTIPLAYER_GAME_STATE_IN_GAME;
    Expect("a game online", !debug_commands::MayChange());
    Expect("no kill online", Has(Run("kill " + name), "not online") && !pMan->IsOut());
    Expect("no original command online", Has(Run("cinematic.disablekillcam"), "not online"));
    Run("switch.NoUSDamage true");
    Run("switch NoUSDamage on");
    Expect("no switch online", !debug_commands::Switches()[0].value[0]);
    Expect("looking online", Has(Run("list cores"), name.c_str()));
    network = offline;
    Expect("no mark online", !scores._bDebugUsed);
    CBitStream playback(64);
    CReplayManager &replays = CReplayManager::Get();
    CBitStream *pNone = replays._pPlaybackData;
    replays._pPlaybackData = &playback;
    Expect("no kill in a replay", Has(Run("kill " + name), "not in a replay") && !scores._bDebugUsed);
    replays._pPlaybackData = pNone;

    // changing
    Run("cinematic.animations false");
    Expect("films' animations off", !CCinematicManager::Get()._bEnableAnimations && scores._bDebugUsed);
    Run("kill " + name);
    // Some time later the mission takes his body away, and him with it
    const auto isDown = [&] { return pCore->GetAISoldier() == pMan && pMan->IsOut() && !pMan->GetWeapon(); };
    for (int i = 0; i < 90 && !isDown(); i++)
        Frames(1);
    if (!Expect("killed", isDown()))
        End(failures, user);
    Expect("marked", scores._bDebugUsed);
    Expect("marked in a saved game", SavedMark());
    scores._bDebugUsed = true;
    Expect("no score", !CProfileManager::Get().UpdateCurrentScores());
    Expect("no replay", CReplayManager::Get()._pRecordData && !CReplayManager::Get().Save(false));
    Run("revive " + name);
    Frames(200);
    Expect("revived", pCore->GetAISoldier() == pMan && !pMan->IsOut() && pMan->GetWeapon() && pMan->GetTeam() == pTeam);
    Run("invincible " + name);
    Run("kill " + name);
    Frames(30);
    Expect("invincible", !pMan->IsOut());
    Run("invincible " + name + " off");
    Run("seed 5");
    CRandomManager five;
    five.SetSeeds(5);
    Expect("random numbers from a number", CRandomManager::Get().GetAIRand()._seed == five.GetAIRand()._seed);
    Run("immobilize " + name);
    const auto isLying = [&] { return pMan->IsOut() && pMan->_pSoldier->GetSoldier()->IsInPickUpPosition(); };
    for (int i = 0; i < 600 && !isLying(); i++)
        Frames(1);
    const bool bFetched = Has(Run("pick-up " + name), "ordered");
    const auto isCarried = [&] {
        for (int i = pTeam->GetSoldiersDeep(men, 8, 0) - 1; i >= 0; i--)
            if (CAISoldier *pOther = men[i]->GetAISoldier(); pOther && pOther->_pSoldier->GetSoldier()->_pCarriedBody == pCore)
                return true;
        return false;
    };
    for (int i = 0; i < 1800 && !isCarried(); i++)
        Frames(1);
    Expect("fetched by his team", bFetched && isCarried());
    const ZeroVector3 beside = pMan->GetFeetPos();
    Expect("an explosion", Has(Run("explosion nonsense 0 0 0"), "launcher") &&
            Has(Run("explosion grenade " + std::to_string(beside.x) + " " + std::to_string(beside.y - 50.0f) + " " + std::to_string(beside.z)), "grenade at"));
    Run("revive " + name);
    Frames(200);
    Run("switch NoUSDamage on");
    Run("kill " + name);
    Frames(30);
    Expect("nobody of the player's dies", !pMan->IsOut());
    Run("switch NoUSDamage off");
    Run("restart");
    Frames(200);
    if (Expect("the mission again", Reach(NETSTATE_SINGLEPLAYERLOOP, gamepad::A)))
        Expect("without the mark", !scores._bDebugUsed && CCinematicManager::Get()._bEnableAnimations);
    End(failures, user);
}
