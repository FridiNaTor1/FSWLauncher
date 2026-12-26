#include "fswth/network/player_view.h"

#include <cmath>
#include <cstddef>
#include <cstring>
#include <vector>

#include "fswth/ai/actors/CAITeam.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/HUDCursorPrecisionFire.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/hud/hud_indicators/HUDRadialMenu.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetObject.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/behaviors/CCreateAITrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CNetCommandPlayerView::CNetCommandPlayerView()
    : _type(0x29), _state(0), _superstate(0), _cursorType(0), _playerID(0), _flags(0), _viewed(0xffffffff), _cRadial(),
      _button(0), _buttonAttempt(0), _analog(0), _unused(0), _cursorPos(0.0f, 0.0f, 0.0f),
      _grenadePos(0.0f, 0.0f, 0.0f), _aimFrom(0.0f, 0.0f, 0.0f), _aim(0.0f, 0.0f, 0.0f), _cameraPos(0.0f, 0.0f, 0.0f),
      _cameraFront(0.0f, 0.0f, 0.0f) {}

namespace player_view {

struct Arrived {
    View view;
    uint32_t viewed;  // CNetObject: the man can be gone by the time somebody asks
};

struct Outgoing {
    int button, buttonAttempt, analog;
    unsigned char last[sizeof(CNetCommandPlayerView)];
    bool bSent;
};

static std::vector<Arrived> g_arrived;
static std::vector<View> g_views;
static View g_live;
static Outgoing g_out[local_players::kMax];

CAITeam *View::GetNonRootTeam() const {
    return pViewed && pViewed->_pActor ? pViewed->_pActor->GetTeam() : nullptr;
}

CAITeam *View::GetTeam() const {
    CAITeam *const pTeam = GetNonRootTeam();
    return pTeam ? pTeam->GetRoot() : nullptr;
}

int View::LocalIndex() const {
    return Several() ? CNetManager::Get()._game.GetLocalIndex(playerID) : 0;
}

State StateFromName(CRC cName) {
    static const struct {
        CRC cName;
        State state;
    } s_Names[] = {
            {CRC("dummy"), State::Dummy}, {CRC("gps"), State::Gps}, {CRC("grenade"), State::Grenade},
            {CRC("precision"), State::Precision}, {CRC("teaminactive"), State::TeamInactive},
            {CRC("teammovementcursor"), State::TeamMovementCursor}, {CRC("spawnmap"), State::TeamRadar},
            {CRC("teamradar"), State::TeamRadar}, {CRC("teamtargetsector"), State::TeamTargetSector},
            {CRC("vehicleinactive"), State::VehicleInactive}, {CRC("vehiclemove"), State::VehicleMove},
            {CRC("vehicletarget"), State::VehicleTarget}, {CRC("vehicleprecision"), State::VehiclePrecision},
    };
    for (const auto &entry : s_Names)
        if (entry.cName == cName)
            return entry.state;
    return State::Other;
}

static State CurrentState() {
    const HUDStateMachine &hud = *g_HUDStateMachine;
    const struct {
        const HUDState *pState;
        State state;
    } states[] = {
            {&hud._HUDStateDummy, State::Dummy}, {&hud._HUDStateGPS, State::Gps}, {&hud._HUDStateGrenade, State::Grenade},
            {&hud._HUDStatePrecision, State::Precision}, {&hud._HUDStateTeamInactive, State::TeamInactive},
            {&hud._HUDStateTeamMovementCursor, State::TeamMovementCursor}, {&hud._HUDStateTeamRadar, State::TeamRadar},
            {&hud._HUDStateTeamTargetSector, State::TeamTargetSector},
            {&hud._HUDStateVehicleInactive, State::VehicleInactive}, {&hud._HUDStateVehicleMove, State::VehicleMove},
            {&hud._HUDStateVehicleTarget, State::VehicleTarget}, {&hud._HUDStateVehiclePrecision, State::VehiclePrecision},
    };
    for (const auto &entry : states)
        if (hud._pState == entry.pState)
            return entry.state;
    return State::Other;
}

// The turn player's screen
static View Live() {
    View view{};
    view.pViewed = CHUDCmd::Get()._pViewedCore;
    view.state = CurrentState();
    view.superstate = g_HUDStateMachine->_pState ? g_HUDStateMachine->GetSuperstate() : HUD_SUPERSTATE_NONE;
    if (g_HUDRadialMenu->_bEnabled) {
        view.flags |= RADIAL;
        view.cRadial = g_HUDRadialMenu->_Prototype->_Name;
    }
    if (view.state == State::Precision && g_HUDCursorPrecisionFire->_Accuracy == 1.0f)
        view.flags |= PRECISION_LOCK;
    if (HUDObjectiveBox->_State == CHUDObjectiveBox::STATE_SHOWN)
        view.flags |= OBJECTIVE_TEXT;
    if (g_CameraManager->_CameraMain._bZoom)
        view.flags |= ZOOM;
    if (g_HUDStateMachine->_HUDStateTeamRadar._bRadarLocked)
        view.flags |= RADAR_LOCKED;
    CMovementCursor &move = MovementCursor();
    if (move._State != CMovementCursor::INACTIVE_ACTST)
        view.flags |= MOVE_CURSOR;
    if (move._bLevelComplete && move.IsLevelExit(move._PresentLocationData._WorldPos))
        view.flags |= MOVE_CURSOR_EXIT;
    view.cursorType = move._CursorType;
    view.cursorPos = move._PresentLocationData._LogicalPos;
    const CGrenadeCursor &grenade = CGrenadeCursor::Get();
    if (grenade._bActive)
        view.flags |= GRENADE_CURSOR;
    view.grenadePos = grenade._kLastTarget;
    const CTargetCursor &target = CTargetCursor::Get();
    if (target._bActive) {
        view.flags |= TARGET_CURSOR;
        if (target._TargetCursorType == HUD_TARGET_M4203)
            view.flags |= TARGET_CURSOR_M203;
    }
    view.aimFrom = target._TargetBoxInfo._ReferencePoint;
    view.aim = target._TargetBoxInfo._Center;
    if (const ZeroCamera *pCamera = ZeroVideo::s_pVideo ? static_cast<ZeroCamera *>(ZeroVideo::s_pVideo->_pCamera) : nullptr) {
        const ZeroMatrix &camera = pCamera->_LocalMtx;
        view.cameraPos = ZeroVector3(camera.posit___.x, camera.posit___.y, camera.posit___.z);
        view.cameraFront = ZeroVector3(camera.front___.x, camera.front___.y, camera.front___.z);
    }
    return view;
}

bool Several() {
    return CNetState::Get().IsSession();
}

static CNetCommandPlayerView ToCommand(const View &view) {
    CNetCommandPlayerView command;
    command._state = static_cast<uint8_t>(view.state);
    command._superstate = static_cast<uint8_t>(view.superstate);
    command._cursorType = static_cast<int8_t>(view.cursorType);
    command._playerID = view.playerID;
    command._flags = view.flags;
    if (view.pViewed && view.pViewed->_pActor)
        command._viewed = CNetObject::Get().GetID(view.pViewed->_pActor);
    command._cRadial = view.cRadial;
    command._cursorPos = view.cursorPos;
    command._grenadePos = view.grenadePos;
    command._aimFrom = view.aimFrom;
    command._aim = view.aim;
    command._cameraPos = view.cameraPos;
    command._cameraFront = view.cameraFront;
    return command;
}

static View ToView(const CNetCommandPlayerView &command) {
    View view{};
    view.playerID = command._playerID;
    view.flags = command._flags;
    view.state = static_cast<State>(command._state);
    view.superstate = static_cast<HUDSuperstate>(command._superstate);
    view.cRadial = command._cRadial;
    view.cursorType = command._cursorType;
    view.cursorPos = command._cursorPos;
    view.grenadePos = command._grenadePos;
    view.aimFrom = command._aimFrom;
    view.aim = command._aim;
    view.cameraPos = command._cameraPos;
    view.cameraFront = command._cameraFront;
    return view;
}

static void Catch(const CNetCommandPlayerView &command) {
    CScriptManager &scripts = CScriptManager::Get();
    if (command._button)
        scripts._CatchButton = static_cast<CScriptManager::TUIActionID>(command._button);
    if (command._buttonAttempt)
        scripts._CatchButtonAttempt = static_cast<CScriptManager::TUIActionID>(command._buttonAttempt);
    if (command._analog)
        scripts._CatchAnalog = static_cast<CScriptManager::TUIActionID>(command._analog);
}

static CCore *CoreOf(uint32_t viewed) {
    CAIActor *const pActor = CNetObject::Get().GetActor(viewed);
    return pActor ? pActor->_pCore : nullptr;
}

// One player's recording. Everything in it says after how many looks at the view it happened: a playback looks as often, and
// what lies next in it may belong to a later look, or to one of the next steps.
namespace recording {

enum Kind { VIEW, BUTTONS, ORDER };
constexpr uint32_t kWords = sizeof(CNetCommandPlayerView) / 4, kButtons = 5;
static_assert(offsetof(CNetCommandPlayerView, _button) == kButtons * 4);
static_assert(offsetof(CNetCommandPlayerView, _cursorPos) == 24 && sizeof(CNetCommandPlayerView) == 96);

static CNetCommandPlayerView g_Last;  // as it is in the recording by now
static uint32_t g_nLooks;             // since the last entry

static CBitStream *Playback() {
    return Several() ? nullptr : CReplayManager::Get().GetPlaybackStream();
}

static CBitStream *Begin(Kind kind) {
    CBitStream *const pStream = Several() ? nullptr : CReplayManager::Get().GetRecordStream();
    if (!pStream)
        return nullptr;
    pStream->WriteStreamCommand(SC_VIEW);
    pStream->WriteBits(kind, 2);
    const bool bMany = g_nLooks > 0xff;
    pStream->WriteBit(bMany);
    pStream->WriteBits(g_nLooks, bMany ? 32 : 8);
    g_nLooks = 0;
    return pStream;
}

// The words of the record that a look at these places needs
static uint32_t WordsOf(uint32_t places) {
    uint32_t words = 0x1f;
    words |= places & CURSOR ? 0x7u << 6 : 0u;
    words |= places & GRENADE ? 0x7u << 9 : 0u;
    words |= places & AIM ? 0x3fu << 12 : 0u;
    words |= places & CAMERA ? 0x3fu << 18 : 0u;
    return words;
}

static void Write(const View &view, uint32_t places) {
    if (!CReplayManager::Get().GetRecordStream())
        return;
    const CNetCommandPlayerView command = ToCommand(view);
    uint32_t now[kWords], last[kWords], changed = 0;
    std::memcpy(now, &command, sizeof command);
    std::memcpy(last, &g_Last, sizeof g_Last);
    const uint32_t words = WordsOf(places);
    for (uint32_t i = 0; i < kWords; i++)
        if (words >> i & 1 && now[i] != last[i])
            changed |= 1u << i;
    if (!changed)
        return;
    CBitStream *const pStream = Begin(VIEW);
    pStream->WriteBits(changed, kWords);
    for (uint32_t i = 0; i < kWords; i++)
        if (changed >> i & 1)
            pStream->WriteBits(last[i] = now[i], 32);
    std::memcpy(static_cast<void *>(&g_Last), last, sizeof g_Last);
}

// false: the next entry belongs to a later look, or there is none
static bool Read(CBitStream &stream, bool bAll) {
    if (stream.PeekCommand() != SC_VIEW)
        return false;
    const uint32_t at = stream.TellBit();
    stream.ReadStreamCommand();
    const uint32_t kind = stream.ReadBits(2), looks = stream.ReadBits(stream.ReadBit() ? 32 : 8);
    if (looks > g_nLooks && !bAll) {
        stream.SeekBit(at);
        return false;
    }
    g_nLooks = 0;
    if (kind == VIEW) {
        uint32_t words[kWords];
        std::memcpy(words, &g_Last, sizeof g_Last);
        const uint32_t changed = stream.ReadBits(kWords);
        for (uint32_t i = 0; i < kWords; i++)
            if (changed >> i & 1)
                words[i] = stream.ReadBits(32);
        std::memcpy(static_cast<void *>(&g_Last), words, sizeof g_Last);
    } else if (kind == BUTTONS) {
        CNetCommandPlayerView pressed;
        pressed._button = static_cast<int8_t>(stream.ReadI8());
        pressed._buttonAttempt = static_cast<int8_t>(stream.ReadI8());
        pressed._analog = static_cast<int8_t>(stream.ReadI8());
        Catch(pressed);
    } else {
        unsigned char order[256] = {};
        const uint32_t size = stream.ReadI8();
        stream.ReadData(order, size);
        CCreateAITrigger::AddLookAhead(order, static_cast<int>(size));
    }
    return true;
}

}  // namespace recording

void Skip(bool bAll) {
    if (CBitStream *const pStream = recording::Playback())
        while (recording::Read(*pStream, bAll)) {}
}

void CatchUp() {
    if (Several())
        return;
    recording::g_nLooks++;
    Skip(false);
}

bool Note(const void *pOrder, uint32_t size) {
    if (recording::Playback())
        return false;
    if (CBitStream *const pStream = recording::Begin(recording::ORDER)) {
        pStream->WriteI8(static_cast<unsigned char>(size));
        pStream->WriteData(pOrder, size);
    }
    return true;
}

static void Refresh(uint32_t places) {
    if (!Several()) {
        CatchUp();
        if (recording::Playback()) {
            g_live = ToView(recording::g_Last);
            g_live.pViewed = CoreOf(recording::g_Last._viewed);
        } else {
            g_live = Live();
            recording::Write(g_live, places);
        }
        return;
    }
    g_views.clear();
    for (const Arrived &arrived : g_arrived) {
        g_views.push_back(arrived.view);
        g_views.back().pViewed = CoreOf(arrived.viewed);
    }
}

const View *Begin(uint32_t places) {
    Refresh(places);
    return Several() ? g_views.data() : &g_live;
}

const View *End() {
    return Several() ? g_views.data() + g_views.size() : &g_live + 1;
}

const View *Of(const CCore *pCore) {
    const View *const pBegin = Begin();
    if (!Several())
        return pBegin;
    const CPlayer *const pPlayer = pCore ? pCore->_pControllingPlayer : nullptr;
    if (!pPlayer)
        return nullptr;
    const View *const pView = std::find_if(pBegin, End(),
            [&](const View &view) { return view.playerID == pPlayer->_playerID._UniqueID; });
    return pView == End() ? nullptr : pView;
}

bool IsViewed(const CAITeam *pTeam) {
    return pTeam && Any([&](const View &view) { return !view.Has(SPECTATOR) && view.GetNonRootTeam() == pTeam; });
}

bool IsViewed(const CCore *pCore) {
    return pCore && Any([&](const View &view) { return !view.Has(SPECTATOR) && view.pViewed == pCore; });
}

void Press(int button, int buttonAttempt, int analog) {
    if (!Several()) {
        if (recording::Playback())
            return;
        CNetCommandPlayerView pressed;
        pressed._button = static_cast<int8_t>(button);
        pressed._buttonAttempt = static_cast<int8_t>(buttonAttempt);
        pressed._analog = static_cast<int8_t>(analog);
        const CScriptManager &scripts = CScriptManager::Get();
        // A stick is pressed in every step
        if (button == scripts._CatchButton * !!button && buttonAttempt == scripts._CatchButtonAttempt * !!buttonAttempt &&
                analog == scripts._CatchAnalog * !!analog)
            return;
        Catch(pressed);
        if (CBitStream *const pStream = recording::Begin(recording::BUTTONS))
            for (const int8_t pushed : {pressed._button, pressed._buttonAttempt, pressed._analog})
                pStream->WriteI8(static_cast<unsigned char>(pushed));
        return;
    }
    Outgoing &out = g_out[local_players::Current()];
    if (button)
        out.button = button;
    if (buttonAttempt)
        out.buttonAttempt = buttonAttempt;
    if (analog)
        out.analog = analog;
}

// Two decimals of a metre: the camera's breathing alone is not worth a message
static ZeroVector3 Rounded(const ZeroVector3 &v, float steps) {
    const auto round = [&](float x) { return std::floor(x * steps + 0.5f) / steps; };
    return ZeroVector3(round(v.x), round(v.y), round(v.z));
}

void Send() {
    const CNetPlayer *const pPlayer = CNetManager::Get()._game.GetLocalPlayer(local_players::Current());
    if (!pPlayer)
        return;
    Outgoing &out = g_out[local_players::Current()];
    const View view = Live();
    CNetCommandPlayerView command = ToCommand(view);
    command._playerID = pPlayer->_UserID._UniqueID;
    command._flags |= pPlayer->_bSpectator ? SPECTATOR : 0u;
    command._button = static_cast<int8_t>(out.button);
    command._buttonAttempt = static_cast<int8_t>(out.buttonAttempt);
    command._analog = static_cast<int8_t>(out.analog);
    const ZeroVector3 none(0.0f, 0.0f, 0.0f);
    command._cursorPos = view.Has(MOVE_CURSOR) ? Rounded(view.cursorPos, 100.0f) : none;
    command._grenadePos = view.Has(GRENADE_CURSOR) ? Rounded(view.grenadePos, 100.0f) : none;
    command._aimFrom = view.Has(TARGET_CURSOR) ? Rounded(view.aimFrom, 100.0f) : none;
    command._aim = view.Has(TARGET_CURSOR) ? Rounded(view.aim, 1000.0f) : none;
    command._cameraPos = Rounded(view.cameraPos, 10.0f);
    command._cameraFront = Rounded(view.cameraFront, 100.0f);
    out.button = out.buttonAttempt = out.analog = 0;
    if (out.bSent && !std::memcmp(&command, out.last, sizeof command))
        return;
    std::memcpy(out.last, &command, sizeof command);
    out.bSent = true;
    CNetCommands::Get().SendPlayerView(command);
}

void Process(const CNetCommandPlayerView &command) {
    auto it = std::find_if(g_arrived.begin(), g_arrived.end(),
            [&](const Arrived &arrived) { return arrived.view.playerID >= command._playerID; });
    if (it == g_arrived.end() || it->view.playerID != command._playerID)
        it = g_arrived.insert(it, Arrived{});
    it->view = ToView(command);
    it->viewed = command._viewed;
    Catch(command);
}

void Remove(uint32_t playerID) {
    std::erase_if(g_arrived, [&](const Arrived &arrived) { return arrived.view.playerID == playerID; });
}

void Reset() {
    g_arrived.clear();
    for (Outgoing &out : g_out)
        out = {};
    std::memcpy(static_cast<void *>(&recording::g_Last), std::vector<char>(sizeof recording::g_Last).data(), sizeof recording::g_Last);
    recording::g_nLooks = 0;
}

uint32_t HashState() {
    uint32_t hash = 0;
    for (const Arrived &arrived : g_arrived) {
        const View &view = arrived.view;
        for (const uint32_t value : {view.playerID, view.flags, arrived.viewed, static_cast<uint32_t>(view.state),
                     static_cast<uint32_t>(view.superstate), view.cRadial.GetCRC()})
            hash = hash * 31u + value;
    }
    return hash;
}

}  // namespace player_view

}  // namespace fswth
