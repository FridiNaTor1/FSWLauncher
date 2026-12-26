#pragma once
// What the simulation knows about a player's screen: the man in view, the state of the HUD, the cursors, the camera and
// the buttons the scripts wait for. The original reads all of that from the HUD of its own console, also with other
// consoles in the game, where every one of them sees something else. Here each player's own machine sends it with the
// commands whenever it changes, and the simulation reads what arrived: the same on every machine.
// One player alone is read directly, as in the original. A recording of him then holds what was read (the same record, only
// what is new in it) between the commands, and a playback reads that instead of the screen of the one who watches.
#include <algorithm>

#include "fswth/fwd.h"
#include "fswth/hud/hudstate/HUDState.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

namespace player_view {

// The HUD's states that the scripts ask for
enum class State : uint8_t {
    Other, Dummy, Gps, Grenade, Precision, TeamInactive, TeamMovementCursor, TeamRadar, TeamTargetSector, VehicleInactive,
    VehicleMove, VehicleTarget, VehiclePrecision,
};

enum Flag : uint32_t {
    SPECTATOR = 1u << 0,
    RADIAL = 1u << 1,           // a radial menu is open
    PRECISION_LOCK = 1u << 2,   // the precision shot is as steady as it gets
    OBJECTIVE_TEXT = 1u << 3,   // the box with the objective is shown
    ZOOM = 1u << 4,
    MOVE_CURSOR = 1u << 5,
    MOVE_CURSOR_EXIT = 1u << 6, // on the level's exit, with everything done
    GRENADE_CURSOR = 1u << 7,
    TARGET_CURSOR = 1u << 8,
    TARGET_CURSOR_M203 = 1u << 9,
    RADAR_LOCKED = 1u << 10,    // the radar for the whole team stays open
};

// The places that change with every step: who asks for one of them says so, for the recording's sake.
enum Place : uint32_t {
    CURSOR = 1u << 0,
    GRENADE = 1u << 1,
    AIM = 1u << 2,
    CAMERA = 1u << 3,
};

struct View {
    uint32_t playerID;     // CNetPlayer::_UniqueID, 0 for one player alone
    uint32_t flags;
    CCore *pViewed;        // the man in view; null when he is gone
    State state;
    HUDSuperstate superstate;
    CRC cRadial;
    int cursorType;        // TCursorType
    ZeroVector3 cursorPos; // the movement cursor's place on the ground
    ZeroVector3 grenadePos;
    ZeroVector3 aimFrom, aim;  // CTargetBoxInfo::_ReferencePoint and _Center
    ZeroVector3 cameraPos, cameraFront;

    bool Has(Flag flag) const { return flags & flag; }
    CAITeam *GetNonRootTeam() const;
    CAITeam *GetTeam() const;  // as HUDFacade::GetCurrentTeam
    int LocalIndex() const;    // which of the players at this machine, -1 for none
};

State StateFromName(CRC cName);

// Several players in the command stream, here or at other machines
bool Several();
// One player alone: the HUD as it is. Several: the views that arrived, in the order of the players.
const View *Begin(uint32_t places = 0);
const View *End();

template <typename F>
bool Any(F &&test, uint32_t places = 0) {
    const View *const pBegin = Begin(places);
    return std::any_of(pBegin, End(), test);
}

// The view of the player who controls this man; null when nobody does, or nothing has arrived yet
const View *Of(const CCore *pCore);
// A player who leads that team has it in view
bool IsViewed(const CAITeam *pTeam);
bool IsViewed(const CCore *pCore);

// Before a net turn's commands go out: the turn player's view, if it has changed
void Send();
void Process(const CNetCommandPlayerView &command);
void Remove(uint32_t playerID);
// The buttons of the turn player that the scripts wait for (CScriptManager): kept until they are sent
void Press(int button, int buttonAttempt, int analog);
// One player alone. Noted: an order the scripts hear of before its turn (CCreateAITrigger). false: a playback, which has its own
bool Note(const void *pOrder, uint32_t size);
// Where the scripts look for buttons and orders: a playback has caught up with its recording then
void CatchUp();
// The next in the playback's data is not a view any more. bAll: also those that were read later than now
void Skip(bool bAll);
// Before a mission and after a loaded save: everybody sends anew
void Reset();
uint32_t HashState();

}  // namespace player_view

struct CNetCommandPlayerView {
    CNetCommandPlayerView();

    const unsigned char _type;
    uint8_t _state;
    uint8_t _superstate;
    int8_t _cursorType;
    uint32_t _playerID;
    uint32_t _flags;
    uint32_t _viewed;  // CNetObject
    CRC _cRadial;
    int8_t _button, _buttonAttempt, _analog, _unused;  // CScriptManager::TUIActionID
    ZeroVector3 _cursorPos, _grenadePos, _aimFrom, _aim, _cameraPos, _cameraFront;
};

}  // namespace fswth
