#include "game/hud_cmd.h"
#include "dev_switch.h"
#include "scene/det_math.h"

#include "network/session.h"
#include "network/team_order.h"
#include "ui/live_menu.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "effects/fog_of_war.h"
#include "game/ai.h"
#include "game/report.h"
#include "game/inven.h"
#include "game/ai_fire.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "game/camera.h"
#include "game/hud_config.h"
#include "game/hud_compass.h"
#include "game/kbm_input.h"
#include "game/hud_designators.h"
#include "game/cinematic.h"
#include "game/hud_dpad.h"
#include "game/hud_gps.h"
#include "game/hud_widgets.h"
#include "game/movement_cursor.h"
#include "game/point.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/scene_manager.h"
#include "mmi/system.h"
#include "game/target_cursor.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/location.h"
#include "main/settings.h"
#include "script/script.h"
#include "script/script_manager.h"
#include "sound/sound_engine.h"

namespace fsw::game {

CHUDInactiveState CHUDInactiveState::s_Instance;
CHUDMoveCursorState CHUDMoveCursorState::s_Instance;
CHUDSoldierInactiveState CHUDSoldierInactiveState::s_Instance;
CHUDSoldierTargetingState CHUDSoldierTargetingState::s_Instance;
CHUDTeamTargetingState CHUDTeamTargetingState::s_Instance;
CHUDGrenadeState CHUDGrenadeState::s_Instance;
CHUDGPSState CHUDGPSState::s_Instance;

namespace {
constexpr int kMovementCursorCommand = 29;

int ObjectOf(const CAISoldier* s) { return s && s->human ? s->human->node : -1; }

// CHUDCmd::PlayUIDenyVO 0x1f3ff0. Dispatch on the same simulation turn for both players.
void PlayUIDenyVO(const CHUDCmd& h, uint32_t event) {
    auto* team = CAIManager::Get()->GetTeamFromUI(h.GetCurrTeam());
    if (!team) return;
    if (coop::QueuedOrders()) coop::Queue(coop::UIDenyVO(team->crc, event));
    else CAIVOManager::Get()->Send({event, team, nullptr, nullptr, {}});
}

void PlaySelectSound() {
    CSoundEngine::Get()->Play(CalcStrCRC("Menu::hud_select"), -1.0f, true);
}

void PlayConfirmSound() {
    CSoundEngine::Get()->Play(CalcStrCRC("Menu::hud_confirm"), -1.0f, true);
}

void PlayDenySound() {
    CSoundEngine::Get()->Play(CalcStrCRC("Menu::hud_deny"), -1.0f, true);
}

// FUN_001f8420: the main camera is flying (states 3 and 7)
bool CameraFlying() {
    const CMainCamera* c = CCameraManager::Get()->Main();
    return c->state == 3 || c->state == 7;
}
}  // namespace

static bool CanOpenGrenadeCursor(const CHUDCmd& h);
static bool g_pcItem = false;  // CHUDCmd::PcCommand is passing an item to the grenade state as its D-pad

// ---- CHUDCmd

CHUDCmd* CHUDCmd::Get() {
    static CHUDCmd h[2];
    return &h[coop::Index()];
}

void CHUDCmd::Reset() { *this = CHUDCmd{}; }

// 0x1f1600
void CHUDCmd::EarlySetup() {
    if (state) return;
    state = CHUDTeamState::GetInitialState();
    state->Enter(*this);
}

// 0x1f5120 (single player, no replay: the default team)
void CHUDCmd::SetupFinalize(ZeroWorld& w) {
    world = &w;
    busyIndicator.Init(w);
    currTeam = GetDefaultTeam();
    if (const CAITeam* t = CAIManager::Get()->GetTeamFromUI(currTeam)) {
        selected = viewed = t->leader;
        if (viewed && ObjectOf(viewed) >= 0) CCameraManager::Get()->Main()->SwitchViewTo(w, ObjectOf(viewed), 0);
    }
    CMovementCursor::Get()->team = currTeam;
    effects::CFogOfWar::Get()->SetTeam(currTeam);
    CHUDDesignatorManager::Get()->uiTeam = currTeam;
    HUDInfoText().SetBackTextForTeam(currTeam);
}

// 0x1f17d0: the current state's Update (the widgets, subtitles, designators, objectives: HUD task)
void CHUDCmd::Update(float dt) {
    if (!state) return;
    kbm::HudTick(dt);  // QoL: the PC version's mouse-pointer edge scroll (FUN_10304620; game/kbm_input.h)
    if (kbm::UsingPointer() && kbm::Player().movementCursorReleased) {
        // (on the GPS it asks for the recon as the pad's Square does: the scripts lock that and wait for it)
        if (state != &CHUDGPSState::s_Instance || !script::CScriptManager::Get()->GetDigitalIsLocked(11, 1))
            state->HandleButton(*this, 1, kMovementCursorCommand);
    }
    // the PC's TAKE_COVER (down) and grenade / indirect commands (up), which have no PS2 button
    if (kbm::UsingPointer()) {
        for (int id = 18; id <= 22; ++id) {
            if (!state) break;
            if (id == 18 && (kbm::Player().pcDown & 1u)) PcCommand(0, id);
            if (id != 18 && ((kbm::Player().pcUp >> (id - 18)) & 1u)) PcCommand(1, id);
        }
        auto& p = kbm::Player();
        p.pcUp = p.pcDown = 0;
        p.movementCursorReleased = false;
    }
    cancelTimer -= dt;
    if (cancelTimer < 0.0f) cancelTimer = 0.0f;
    time += dt;
    UpdateTeamsInfo(dt);
    state->Update(*this, dt);
    CHUDDPad::Get()->Update(dt, currTeam);
    busyIndicator.Update((teamFlags[GetCurrTeam() & 3] & 5) != 0, dt);
    CHUDDesignatorManager::Get()->Update(dt);
    if (!coop::Split() || !coop::Index()) CAIVOReportManager::Get()->Update();
    // CHUDRadioFlash::Update 0x20e828. All three lights start together.
    radioDuration = std::max(0.0f, radioDuration - dt);
    if (!radioDuration) radioLit = false;
    else if ((radioPhase -= dt) < 0) {
        radioLit = !radioLit;
        radioPhase = radioLit ? .1f : .2f;
    }
    CHUDGPSManager::Get()->Update(dt);
    if (!coop::Split() || !coop::Index()) HUDSubtitles.Update(dt);
    HUDInfoText().Update(dt);
    HUDCompassBox().Update(dt);
    HUDObjectiveBox().Update(dt);
    CHUDIncomingFireIndMgr::Get()->Update(dt);
    CTargetCursor::Get()->Update(dt);
    // (CSavePointManager, CHUDCASEVACManager, CHUDObjectiveIndicator: their tasks)
    if (!coop::Split() || !coop::Index()) {
        CObjectiveManager::Get()->Update(dt);
        ui::live::UpdateIndicator(dt);  // 0x1f1ab0
    }
}

// QoL (keyboard and mouse): the PC's HUD commands 18..22 (FSW.dll 2004-10-07). CHUDTeamState::DefaultHandleButton
// 0x10307720: TAKE_COVER on its down event is ProcessCancel's take cover; FRAG / M203 / SMOKE / INDIRECT open the
// grenade state when IsOKToOpenGrenadeCursor (M203: the team has a grenadier; INDIRECT: support available, HUD flag
// 0x8000) and pass the command on (else PlayUIDenyVO CANNOTOBEY); CHUDGrenadeState::HandleButton 0x10305bd0 picks the
// item (19 frag, 20 M203, 21 smoke, 22 indirect: the PS2 grenade state's D-pad Left, Down, Right, Up);
// CHUDGPSState::HandleButton 0x10305460: 19 the page like ACTION, 20 the recon request.
void CHUDCmd::PcCommand(int event, int id) {
    // These shortcuts bypass CHUDInactiveState::HandleButton (0x1f84f0).
    if (flags & 0x1000) return;
    // The scripts' locks and what their steps wait for: the pad's buttons for the same (take cover: Circle held, the
    // special items: Square held, an item: its arm of the D-pad)
    auto* sm = script::CScriptManager::Get();
    static constexpr int kItemButton[5] = {0, 3, 2, 4, 1};  // 19..22 -> the PS2 grenade state's D-pad
    const auto deny = [&] { PlayUIDenyVO(*this, 0x7903df66u); };
    if (state == &CHUDGPSState::s_Instance) {
        if (event != 1) return;
        if (id == 19) state->HandleButton(*this, 1, 9);
        else if (id == 20) RequestRecon();
        return;
    }
    if (state == &CHUDGrenadeState::s_Instance) {
        if (event == 1 && id >= 19) {
            if (sm->GetDigitalIsLocked(kItemButton[id - 18], 1)) return;
            g_pcItem = true;
            state->HandleButton(*this, 1, kItemButton[id - 18]);
            g_pcItem = false;
        }
        return;
    }
    if (state->GetSuperstate() != 1) return;
    if (id == 18) {
        const uint32_t f = teamFlags[GetCurrTeam() & 3];
        if (sm->GetDigitalIsLocked(10, 2)) return;
        if ((f & 4) || IsCurrTeamIncapacitated()) return;
        SendTeamTakeCover();
        ChangeState(CHUDTeamState::GetInitialState());
        return;
    }
    if (event != 1 || sm->GetDigitalIsLocked(11, 2)) return;
    bool ok = CanOpenGrenadeCursor(*this);
    if (id == 20) ok = ok && GetAISoldier(2);
    // CHUDTeamState::DefaultHandleButton 0x10307720: INDIRECT only with the HUD hack flag 0x8000 (the support
    // missions' scripts set it)
    if (id == 22) ok = ok && (flags & 0x8000u) && GetCurrTeam() != 3 && CMovementCursor::MissionAreas()->supportAvailable;
    if (!ok) {
        deny();
        return;
    }
    ChangeState(&CHUDGrenadeState::s_Instance);
    // (a lesson that only teaches the menu keeps the items locked: the key has opened it, no refusal)
    if (state == &CHUDGrenadeState::s_Instance && !(sm->locksOn && sm->IsLocked(kItemButton[id - 18]))) PcCommand(1, id);
}

// 0x1f5be0: per team (1..3) the atomic busy bit 2
// and bit 1 (busy or CAITeam::IsBusyDeep); the order bit 0: set by an order; while the team's move action depth
// (+0xe0) is 0 the 3 s timer runs it out, once the team moved (bit 5) it clears as the depth returns to 0. (The
// CASEVAC bit 4: with CASEVAC.)
void CHUDCmd::UpdateTeamsInfo(float dt) {
    const CAIManager* ai = CAIManager::Get();
    for (int ui = 1; ui <= 3; ++ui) {
        const CAITeam* t = ai->GetTeamFromUI(ui);
        if (!t) continue;
        uint32_t& f = teamFlags[ui];
        f &= ~6u;
        if (ai->IsBusyAtomic(*t)) f |= 6u;
        else if (ai->IsTeamBusy(*t)) f |= 2u;
        const bool idle = t->moveActionDepth == 0;
        if ((f >> 5) & 1) {
            if (idle) f &= ~1u;
        }
        if (f & 1) {
            if (idle) {
                orderTimer[ui] -= dt;
                if (orderTimer[ui] < 0.0f) {
                    orderTimer[ui] = 0.0f;
                    f &= ~1u;
                }
                f &= ~0x20u;
            } else {
                f |= 0x20;
            }
        } else if (idle) {
            f &= ~0x20u;
        } else {
            f |= 0x20;
        }
    }
}

// 0x1f20d0: at a valid cursor position, without an interaction (+0x1bf0): the destination markers and the portal
// info (the cursor's drawing: not ported), then (no special order) CNetCommands::SendMoveFast (team, the cursor's
// position, its formation orientation flag and facing, type 0xd) -> CNetCommands::ProcessMoveFast 0x226408 ->
// MCommandOrder to CAIManager::HandleMsg (single player: at once); the team's bits 0 and 2, its 3 s timer, the
// leader viewed and selected, the UI's confirm sound. An invalid position: the deny sound (gp-0x52f8).
void CHUDCmd::SendCommandOrder(bool bound, bool suppress) {
    CMovementCursor* mc = CMovementCursor::Get();
    if (!mc->IsAtValidPos()) return PlayDenySound();
    MCommandOrder m;
    m.special = mc->type == CMovementCursor::kTypeDeadOrInjured && mc->deadOrInjured;
    if (m.special) m.interaction = mc->deadOrInjured;
    m.team = currTeam ? currTeam : GetDefaultTeam();
    m.fast = !bound;
    if (bound) m.target = {CTargetCursor::Get()->GetTargetBoxInfo(), suppress};  // 0x1f24d0
    m.pos = mc->loc.pos;
    m.formOrientSet = mc->formOrientSet;
    m.facing = mc->facing;
    m.typeD = mc->type == 0xd;
    teamFlags[GetCurrTeam() & 3] |= 1;  // (before the message: CNetManager queues it for the next frame in a net game)
    if (coop::QueuedOrders()) coop::Queue(coop::Encode(m));
    else CAIManager::Get()->HandleCommandOrder(m);
    orderTimer[m.team & 3] = 3.0f;      // FUN_001f1580
    teamFlags[GetCurrTeam() & 3] |= 2;
    if (CAITeam* t = CAIManager::Get()->GetTeamFromUI(currTeam); t && t->leader && !IsSoldierIncapacitated(t->leader)) {
        if (t->leader != viewed) SetViewedAISoldier(t->leader, false, true);
        if (t->leader != selected) SetSelectedAISoldier(t->leader);
    }
    PlayConfirmSound();
}

void CHUDCmd::SendTeamTakeCover() {
    if (coop::QueuedOrders()) coop::Queue(coop::Encode(coop::TeamOrder::Cover, GetCurrTeam()));
    else CAIManager::Get()->HandleTakeCoverOrder(GetCurrTeam());
    PlayConfirmSound();
    auto& stateFlags = teamFlags[GetCurrTeam() & 3];
    stateFlags = (stateFlags & ~1u) | 2u;
}

void CHUDCmd::SendCancelOrder() {
    if (coop::QueuedOrders()) coop::Queue(coop::Encode(coop::TeamOrder::Cancel, GetCurrTeam()));
    else CAIManager::Get()->HandleCancelOrder(GetCurrTeam());
    uint32_t& flagsForTeam = teamFlags[GetCurrTeam() & 3];
    flagsForTeam = (flagsForTeam & ~1u) | 2u;
    PlayConfirmSound();
    cancelTimer = 2.0f;
}

static scene::Vec3 CameraHeading() {
    scene::Vec3 dir{0, 0, 0};
    if (CCamera* c = CCameraManager::Get()->GetCamera(kCamMain)) {
        const scene::Mat4& m = c->GetWorldMatrix();
        const float l = std::sqrt(m.m[0][0] * m.m[0][0] + m.m[0][2] * m.m[0][2]);
        const float inv = l == 0.0f ? 0.0f : 1.0f / l;
        dir = {m.m[0][0] * inv, 0.0f, m.m[0][2] * inv};
    }
    return dir;
}

// 0x1f6820, shared by the team and individual views.
static bool CanOpenGrenadeCursor(const CHUDCmd& h) {
    if (h.currTeam == 3 || !h.CurrTeamCanOrder() || !h.viewed || !h.viewed->team) return false;
    if (!CAIManager::Get()->IsBounding(h.GetCurrTeam())) return true;
    auto* fire = GetFireActionPtr(h.viewed->team);
    return !fire || fire->InPosition();
}

static void CancelSuppression(CAISoldier& actor) {
    auto* fire = actor.team ? GetFireActionPtr(actor.team) : nullptr;
    if (!fire || !fire->IsSuppress()) return;
    CAIVOManager::Get()->Send({0xedebe2aau, actor.team, nullptr, nullptr, {}});
    CAIManager::Get()->KillTeamActions(actor.team);
}

// SendSoldierFireOrder 0x1f2fb8, ProcessSoldierReorient
// 0x227320 and the single-player MSoldierFireOrder handler 0x29ebf0.
static void SendSoldierFireOrder(CHUDCmd& h, const CTargetBoxInfo* box = nullptr) {
    auto* s = h.selected;
    if (!s || !s->human || s->IsDeadOrKnockedOut()) return;
    PlayConfirmSound();
    if (coop::QueuedOrders()) {
        coop::Queue(box ? coop::Encode(coop::SoldierOrder::Point, s->name, *box)
                        : coop::Encode(coop::SoldierOrder::Turn, s->name, CameraHeading()));
        return;
    }
    ApplySoldierOrder(*s, box ? coop::SoldierOrder::Point : coop::SoldierOrder::Turn,
                      box ? scene::Vec3{} : CameraHeading(), box ? *box : CTargetBoxInfo{});
}

void ApplySoldierOrder(CAISoldier& actor, coop::SoldierOrder type, scene::Vec3 direction, const CTargetBoxInfo& target) {
    using coop::SoldierOrder;
    auto* s = &actor;
    if (!s->human || s->IsDeadOrKnockedOut()) return;
    if (type == SoldierOrder::GPSBegin || type == SoldierOrder::GPSEnd) {
        CancelSuppression(*s);
        s->KillActions(true, nullptr, false);
        s->SetStopPosture(type == SoldierOrder::GPSBegin ? 0x26 : 2, false, true);
        return;
    }
    if (type == SoldierOrder::Recon) {
        // Both local HUDs tick in split mode. Close the requesting player's GPS.
        const auto player = coop::Active() ? (coop::Hosting() ? coop::Player::One : coop::Player::Two)
                                           : coop::current;
        coop::PlayerScope local(player);
        CHUDCmd::Get()->HandleRequestReconPass(s);
        return;
    }
    if (type == SoldierOrder::Special) {
        const auto point = GenerateTargetPointFromRay(target.pos, target.dir, nullptr, true, true, 100.0f);
        CAIManager::Get()->HandleSoldierFireOrder(*s, point, target.cosine);
        return;
    }
    const auto* box = type == SoldierOrder::Point ? &target : nullptr;
    if (s->team && (!(s->team->flags200 & 0x200) || s->threatTracker.FireStatus() == 3)) {
        CAIVOManager::Get()->Send({0x42941681u, s->team, nullptr, nullptr, {}});
        return;
    }
    if (!s->KillActions(true, nullptr, false)) return;
    CancelSuppression(*s);
    if (box) {
        if (s->role != 4) CAIVOManager::Get()->Send({0x97f38bc7u, s->team, s, nullptr, {}});
        const auto point = GenerateTargetPointFromRay(box->pos, box->dir, nullptr, true, true, 100.0f);
        auto action = std::make_unique<CAISoldierFireAction>();
        if (action->Setup(*s, point, box->cosine, false)) CAIManager::Get()->AddAction(std::move(action), true);
        return;
    }
    s->SetStopFacing(direction);
    s->flags98 &= ~uint64_t(0x20000);
}

// 0x1f2d80: the main camera's (TCameraID 1) world matrix row 0 (its forward) flattened and normalised ->
// CNetCommands::SendTeamReorient 0x224eb0 -> ProcessTeamReorient 0x226d70 -> MTurnInPlaceOrder to CAIManager::HandleMsg
// (single player: at once); the team's bit 0 cleared, bit 1 set
void CHUDCmd::SendTeamReorientOrder() {
    if (fsw::DevSwitch("FSW_DEV_XR_LOG")) MMI::BootLog("reorient team %d", GetCurrTeam());
    const auto dir = CameraHeading();
    if (coop::QueuedOrders()) coop::Queue(coop::Encode(GetCurrTeam(), dir));
    else CAIManager::Get()->HandleTurnInPlaceOrder(currTeam ? currTeam : GetDefaultTeam(), dir);
    teamFlags[GetCurrTeam() & 3] &= ~1u;
    teamFlags[GetCurrTeam() & 3] |= 2;
    PlayConfirmSound();  // both HUD callers, 0x1f8704 and 0x1f9c2c
}

// 0x1f2998: the target cursor's box, "busy" = the team's order bit 0 or busy bit 2 -> CNetCommands::SendFirePoint /
// SendFireSuppress -> ProcessFirePoint 0x226518 / ProcessFireSuppress 0x226638 -> MFireOrder to CAIManager::HandleMsg
// (single player: at once); the team's bit 1, the UI confirm sound (UI_CONFIRM_SOUND)
void CHUDCmd::SendFireOrder(int type) {
    MFireOrder m;
    m.box = CTargetCursor::Get()->GetTargetBoxInfo();
    m.team = currTeam ? currTeam : GetDefaultTeam();
    const uint32_t f = teamFlags[m.team & 3];
    m.busy = (f & 1) || ((f >> 2) & 1);
    m.type = type != 0 ? 1 : 0;
    if (coop::QueuedOrders()) coop::Queue(coop::Encode(m));
    else CAIManager::Get()->HandleFireOrder(m);
    teamFlags[GetCurrTeam() & 3] |= 2;
    PlayConfirmSound();  // 0x1f2aec
}

void CHUDCmdOrderFailed(int team, uint32_t cinematic, bool eventCinematic) {
    coop::PlayerScope owner(coop::Split() ? coop::Owner(team) : coop::current);
    CHUDCmd::Get()->teamFlags[team & 3] &= ~1u;
    if (!cinematic) return;
    const auto* squad = CAIManager::Get()->GetTeamFromUI(team);
    if (squad && squad->leader)
        CCinematicManager::Get()->StartCinematic(squad->leader, cinematic, false, false, nullptr, 1, !eventCinematic, true);
}

// 0x1f1650: CHUDConfig::SetupUsingDefaults, the "CONSOLE" font into the HUD's text widgets, CHUDObjectiveBox::Setup
// (CHUDSubtitleManager, the movement / target cursors, CHUDGPSManager, the radio flashes,
// CHUDCASEVACManager, CSavePointManager, CHUDObjectiveIndicator: their tasks), then +0x114 bit 0
void CHUDCmd::InitHandlerSetup() {
    HUDWidgetsSetup();
    // RuntimeInitialize 0x1f6478: (CHUDBusyIndicator::Init,) CHUDDesignatorManager::Setup (the radio flashes, the
    // cover indicator: their tasks)
    CHUDDesignatorManager::Get()->Reset();
    CHUDDesignatorManager::Get()->Setup();
    CHUDIncomingFireIndMgr::Get()->Reset();
    // CHUDGPSManager::Setup (a new mission's: the manager cleared first, CHUDGPSManager::Clear 0x492f08)
    CHUDGPSManager::Destroy();
    CHUDGPSManager::Get()->Setup();
    flags |= 1;
}

// 0x1f1cf8
void CHUDCmd::ChangeState(CHUDCmdStateBase* s) {
    if (!state || !s || s == state) return;
    const int to = s->GetSuperstate(), from = state->GetSuperstate();
    state->Exit(*this);
    if (to != from) state->ExitSuperstate(*this);
    state = s;
    if (to != from) s->EnterSuperstate(*this);
    s->Enter(*this);
}

// 0x1f2070: R1 held -> the soldier states
void CHUDCmd::ChangeToInitialState() {
    ChangeState(IsSoldierModeTrigger() ? CHUDSoldierState::GetInitialState() : CHUDTeamState::GetInitialState());
}

void CHUDCmd::SetCineractiveMode(bool on) {
    if (on == ((flags & 0x1000) != 0)) return;
    CMainCamera* camera = CCameraManager::Get()->Main();
    if (on) camera->HandleAxes(0.0f, 0.0f, 0.0f);
    camera->flags &= ~8u;
    if (on) {
        ChangeState(CHUDTeamState::GetInitialState());
        // A movie skip may have pressed Cross in the inactive state. Its release
        // is consumed by the cinematic, so drop the pending hold here.
        flags &= ~0x4000u;
        flags |= 0x1800;
    } else {
        flags &= ~0x1800u;
        CHUDDesignatorManager::Get()->zoom = false;
        CHUDDPad::Get()->hidden = false;
        CUICompass::Get()->enabled = true;
        CTargetCursor::Get()->SetZoom(false);
        HUDInfoText().Show();
    }
    CHuman::s_noTransparencies = on;  // CHuman::_bNoTransparencies: no near-camera fade in a cineractive scene
}

int CHUDCmd::GetUIRole(const CAISoldier* s) const {
    if (!s || !s->human) return 4;
    const CSoldier* h = s->human;
    const CWeapon* w0 = h->weapons[0];
    if (!w0) return 4;
    // CWeapon::IsSAW 0x137d30 (slot 43): the three SAW types
    const uint32_t t = w0->typeCrc;
    if (t == 0xab99537cu || t == 0x3d5c0e39u || t == 0xe1ff9411u) return 3;
    if (h->weapons[1]) return 2;
    if (h->radio >= 0) return 4;  // (+0x654 the radio object; the port keeps its node, -1 none)
    return s->role != 4 ? 1 : 4;
}

CAISoldier* CHUDCmd::GetAISoldier(int uiRole) const {
    const CAITeam* t = CAIManager::Get()->GetTeamFromUI(currTeam);
    if (!t) return nullptr;
    // CAITeam::GetSoldiersDeep (the buddy teams add nothing): the list head first
    for (CAISoldier* s : t->soldiers)
        if (s && GetUIRole(s) == uiRole) return s;
    return nullptr;
}

const char16_t* HUDSoldierDisplayName(const CAISoldier* s) {
    static const char16_t kEmpty[1] = {0};  // 0x70e808
    if (!s || !s->human) return kEmpty;
    const std::string key = "display." + s->human->name;
    return LocationGetString(CalcStrCRC(key.c_str()));
}

// 0x1f1eb0
bool CHUDCmd::SwitchTeams(int team, bool silent) {
    if (!coop::CanCommand(team)) return false;
    if (team == currTeam) return true;
    CAITeam* t = CAIManager::Get()->GetTeamFromUI(team);
    if (!t || !t->leader) return false;
    currTeam = team;
    SetViewedAISoldier(t->leader, false, true);
    SetSelectedAISoldier(t->leader);
    if (IsSoldierIncapacitated(t->leader)) ChangeState(CHUDTeamState::GetInitialState());
    if (!silent) {
        const uint32_t event = team == 2 ? 0x673ee262u : team == 3 ? 0x2ca18371u : 0x16781f84u;
        CAIVOManager::Get()->Dispatch({event, t, nullptr, nullptr, {}});
    }
    CMovementCursor::Get()->team = currTeam;
    effects::CFogOfWar::Get()->SetTeam(currTeam);
    CHUDDesignatorManager::Get()->uiTeam = currTeam;
    HUDInfoText().SetBackTextForTeam(currTeam);
    return true;
}

// DisplayIncapacitated 0x1f66e0. Both message handlers use the
// character's display name, including when a new leader has taken over.
void CHUDCmd::DisplayIncapacitated(CAISoldier* casualty) {
    if (casualty->side || !UIGetTeamID(casualty->team) || !casualty->human) return;
    const auto key = casualty->IsDeadOrKnockedOut() ? 0x8f5e0f92u : 0x316b6805u;
    const char16_t* args[] = {HUDSoldierDisplayName(casualty)};
    char16_t text[128];
    if (LocationFormatStringArray(text, 128, LocationGetString(key), args, 1))
        HUDInfoText().SetForeText(text, HUDConfig().Float(kHcfInfoForeTime));
}

// 0x1f4e38. The observer's team (GetTeam, slot 36) by name: a soldier of the viewed team turns the info text's team
// line red (THUDConfigColor 3 for float 6 seconds) and lights the side marker of a shooter off screen; another US
// team's designator flashes instead. Other teams: nothing.
void CHUDCmd::HandleBulletDetected(const CAISoldier& observer, const scene::Vec3& source) {
    const int team = UIGetTeamID(observer.team);
    if (team < 1 || team > 3) return;
    if (team != currTeam) {
        CHUDDesignatorManager::Get()->IncomingFire(team);
        return;
    }
    const CHUDConfig& k = HUDConfig();
    HUDInfoText().flashColour = k.Colour(kHccIncomingFire);
    HUDInfoText().flashTime = k.Float(kHcfIncomingFireTime);
    CHUDIncomingFireIndMgr::Get()->IncomingFire(CHUDDesignatorManager::Get()->View(), source);
}

// MAISoldierDied 0x1f4820, CorrectForIncapacitation 0x1f6598.
void CHUDCmd::CorrectForIncapacitation(CAISoldier* casualty) {
    auto* team = CAIManager::Get()->GetTeamFromUI(currTeam);
    if (!team || casualty->team != team) return;
    if (viewed == casualty) {
        if (!team->leader) return;
        SetViewedAISoldier(team->leader, false, true);
        SetSelectedAISoldier(team->leader);
        if (IsSoldierIncapacitated(team->leader)) ChangeState(CHUDTeamState::GetInitialState());
        else ChangeToInitialState();
    } else if (selected == casualty) SetSelectedAISoldier(viewed);
}

// GetDistanceBetnTeamAndDead 0x1f5df8: the squared distance from the UI team's leader (his +0xa8) to `p`; -1 with no
// team, no leader or a full team (GetSoldiersDeep: 4, Charlie 2)
static float DistanceBetnTeamAndDead(int uiTeam, const scene::Vec3& p) {
    const CAITeam* t = CAIManager::Get()->GetTeamFromUI(uiTeam);
    if (!t || !t->leader || int(t->soldiers.size()) == (uiTeam == 3 ? 2 : 4)) return -1.0f;
    const auto d = t->leader->cachePos - p;
    return scene::Dot(d, d);
}

// FindTeam 0x1f5f10: the team to put the replacement in, from the casualty's team and the room near its leader (no
// leader: the casualty's +0xa8)
static uint32_t FindReplacementTeam(const CAITeam& team, const CAISoldier& casualty) {
    const auto& at = team.leader ? team.leader->cachePos : casualty.cachePos;
    const float a = DistanceBetnTeamAndDead(1, at), b = DistanceBetnTeamAndDead(2, at),
                c = DistanceBetnTeamAndDead(3, at);
    switch (team.crc) {
    case kTeam1:
        if (0 <= b) return kTeam1;
        if (0 <= a) return kTeam0;
        return 0 <= c ? kTeam2 : kTeam1;
    case kTeam0:
        if (0 <= a) return kTeam0;
        if (0 <= b) return kTeam1;
        return 0 <= c ? kTeam2 : kTeam0;
    case kTeam2:
        if (0 <= c) return kTeam2;
        if (0 < a && 0 < b) return b < a ? kTeam1 : kTeam0;
        if (0 < a) return kTeam0;
        return 0 < b ? kTeam1 : kTeam2;
    default:
        return team.crc;
    }
}

// CreateSoldierDescriptor 0x1f6108: a zeroed WLDSoldier (so 0 for the hit / damage probabilities and the cover
// modifiers) with the identity matrix at (-81, 0.1, -89), US_ch_usdesert_04 with US_ch_usHead_04, active, US; the
// name and fire team of the target team (AlphaR 0, BravoR 1, CharlieR 2), the loadout by how many soldiers the team
// has now
static LevelCharacter CreateSoldierDescriptor(uint32_t teamCrc) {
    LevelCharacter r;
    r.matrix = scene::PoseMatrix({0, 0, 0, 1}, {-81.0f, 0.1f, -89.0f});
    r.meshCrc = CalcStrCRC("US_ch_usdesert_04");
    r.headCrc = CalcStrCRC("US_ch_usHead_04");
    r.active = true;
    r.side = 0;
    r.baseHitProbability = r.baseDamageProbability = 0;
    int uiTeam = 1;
    if (teamCrc == kTeam0) {
        r.nameCrc = CalcStrCRC("AlphaR"), r.flags = 0;
    } else if (teamCrc == kTeam1) {
        r.nameCrc = CalcStrCRC("BravoR"), r.flags = 1, uiTeam = 2;
    } else {
        r.nameCrc = CalcStrCRC("CharlieR"), r.flags = 2, uiTeam = 3;
    }
    const CAITeam* t = CAIManager::Get()->GetTeamFromUI(uiTeam);
    if (!t) return r;
    struct Loadout {
        uint32_t role, grenades, weapon, second;
    };
    static const Loadout kLoadouts[4] = {{4, 4, 0x44ee7983u, 0xadbd6e0cu}, {3, 4, 0x3d5c0e39u, 0x13346d8fu},
                                         {2, 2, 0x2b2b4a49u, 0x34aa3671u}, {1, 0x1e, 0x44ee7983u, 0x7bac92f6u}};
    if (t->soldiers.size() < 4) {
        const auto& l = kLoadouts[t->soldiers.size()];
        r.role = l.role, r.grenades = int32_t(l.grenades), r.weaponCrc = l.weapon, r.grenadeCrc = l.second;
        r.clips = 8;
    }
    return r;
}

void CHUDCmd::HandleCasevac(CAITeam* team, CAISoldier* soldier) {
    // the dead one (IsDead, slot 32) loses the actor's active bit (+0x64 bit 1); with a team (GetTeam) he is replaced
    if (!team || !soldier || !soldier->body || soldier->body->bodyState != 6) return;
    soldier->actorFlags &= ~2u;
    if (!soldier->team) return;
    LevelCharacter r = CreateSoldierDescriptor(FindReplacementTeam(*team, *soldier));
    auto* body = soldier->body;
    if (body->world && body->node >= 0) {
        const auto at = body->world->World(body->node).Translation();
        r.matrix.m[3][0] = at.x, r.matrix.m[3][1] = at.y, r.matrix.m[3][2] = at.z;
    }
    r.role = uint32_t(soldier->role);
    r.nameCrc = soldier->name;
    const CSoldier* h = soldier->human;
    r.weaponCrc = h && h->weapons[0] ? h->weapons[0]->typeCrc : 0;
    r.grenadeCrc = h && h->weapons[1] ? h->weapons[1]->typeCrc : 0;
    CSoldier* made = SpawnSoldier(r);
    MMI::BootLog("CHUDCmd::HandleMsg(MAICASEVAC): %08x replaced (%s, team %u, role %u, weapon %08x) at %.2f %.2f %.2f",
                 soldier->name, made ? "made" : "no spawner", r.flags, r.role, r.weaponCrc, r.matrix.m[3][0],
                 r.matrix.m[3][1], r.matrix.m[3][2]);
    if (made && made->aiSoldier)
        coop::ForEachView([&] { CHUDDesignatorManager::Get()->DynamicCreateDesignator(made->aiSoldier); });
    // MovementCursor +0x1be0 = 0: the cursor's cached human target list (+0x1be4, filled by DetermineDeadOrInjured
    // 0x209af8 / DetermineInteraction 0x209d88) is rebuilt with the replacement in it. The port's cursor reads
    // CAISoldier::GetHumanTargetList live (movement_cursor.cpp), so there is no cache to reset.
    // CSoldier::Cleanup (vtable 0x294): the scene object goes
    if (body->world && body->node >= 0) CSceneManager::Get()->RemoveObject(*body->world, body->node);
}

// 0x1f3468
void CHUDCmd::SetViewedAISoldier(CAISoldier* s, bool, bool flyby) {
    if (!s) return;
    viewed = s;
    if (ObjectOf(s) < 0 || !world) return;
    CCameraManager::Get()->Main()->SwitchViewTo(*world, ObjectOf(s), flyby ? 4 : 2);
    // (the movement cursor in state 1 goes to state 3 at the soldier: with the cursor)
}

// 0x1f3548
void CHUDCmd::SetSelectedAISoldier(CAISoldier* s) {
    if (!s) return;
    selected = s;
    CHUDDPad::Get()->SetSelectedSoldier(HUDGetUIRole(selected));
    CHUDDesignatorManager::Get()->selected = s;
}

// 0x1f5a18: both MSoldierSelected and MSoldierViewed ask the selected role to acknowledge.
void CHUDCmd::SoldierSelectVO(CAISoldier* s) {
    if (!s || !s->team || (flags & 0x1000)) return;
    constexpr uint32_t events[] = {0x29d5d1cau, 0x720161d1u, 0x55402eedu, 0xa2b32ef1u};
    const int role = GetUIRole(s);
    if (role >= 1 && role <= 4) CAIVOManager::Get()->Dispatch({events[role - 1], s->team, s, nullptr, {}});
}

// 0x1f35b8: null, or the soldier's IsIncapacitated (vtable +0x114)
bool CHUDCmd::IsSoldierIncapacitated(const CAISoldier* s) const {
    return !s || s->IsDeadOrKnockedOut();
}

bool CHUDCmd::CurrTeamCanOrder() const {
    const uint32_t f = teamFlags[GetCurrTeam() & 3];
    return !((f >> 2) & 1) && !IsCurrTeamIncapacitated() && !(f & 1);
}

// R3 (8) is the team's facing in team view, as on the PC; the PS2's input never sends it, so everywhere else it stays
// without effect (soldier view's handler would fire).
bool CHUDCmd::IgnoresButton(int b) const { return b == 8 && state != &CHUDInactiveState::s_Instance; }

// 0x1f40a8 (CScriptManager::GetDigitalIsLocked with event 0: never locked, it only counts ups and repeats)
int CHUDCmd::OnButtonDown(const MButtonMsg& m) {
    if (!state) return 3;
    if (!(flags & 1)) return 2;
    if (m.button == 0x13d && ((flags >> 7) & 1)) return 4;
    const int b = RemapButton(m.button);
    if (IgnoresButton(b)) return 3;
    if (script::CScriptManager::Get()->GetDigitalIsLocked(b, 0)) return 4;
    if (b) state->HandleButton(*this, 0, b);
    return 3;
}

// A locked button refused (the up and the repeat): a locked Cross also drops the movement cursor
int CHUDCmd::RefuseLockedButton(int b) {
    if (b == 9 && state == &CHUDMoveCursorState::s_Instance) ChangeToInitialState();
    return 4;
}

// 0x1f4168
int CHUDCmd::OnButtonUp(const MButtonMsg& m) {
    if (!state) return 3;
    if (!(flags & 1)) return 2;
    if (m.button == 0x145 && ((flags >> 7) & 1)) return 4;
    const int b = RemapButton(m.button);
    if (IgnoresButton(b)) return 3;
    const int event = m.count ? 3 : 1;
    if (script::CScriptManager::Get()->GetDigitalIsLocked(b, event)) return RefuseLockedButton(b);
    if (b) state->HandleButton(*this, event, b);
    return 3;
}

// 0x1f4288
int CHUDCmd::OnButtonRepeat(const MButtonMsg& m) {
    if (!state) return 3;
    if (!(flags & 1)) return 2;
    if (m.count != 1) return 3;
    const int b = RemapButton(m.button);
    if (IgnoresButton(b)) return 3;
    if (script::CScriptManager::Get()->GetDigitalIsLocked(b, 2)) return RefuseLockedButton(b);
    if (b) state->HandleButton(*this, 2, b);
    return 3;
}

// 0x1f4368
int CHUDCmd::OnAxisMove(const MAxisMove& m) {
    if (!state) return 3;
    if (!(flags & 1)) return 2;
    const int a = RemapAxes(m.axis);
    if (a == 0) return 2;
    // the lesson scripts' locks: the left / right stick count once either of its axes is out of the 0.55 dead zone
    bool outside = false;
    if (a == 1) outside = std::fabs(leftX) > 0.55f || std::fabs(leftY) > 0.55f;
    else if (a == 2) outside = std::fabs(rightX) > 0.55f || std::fabs(rightY) > 0.55f;
    // QoL, in the lessons only: who lets go of R1 leaves the view of one man, also while the lesson keeps that button locked. Every step of a lesson waits for the
    // end of that view, and the original takes no release then: whoever was in it when the lock came stood there for ever.
    const bool leaves = a == 3 && m.value < 0.45f && state->GetSuperstate() == 2 && CSettings::Get()->levelCRC == CSettings::s_TrainingCRC;
    if (script::CScriptManager::Get()->GetAnalogIsLocked(a, outside) && !leaves) return 4;
    if (a == 3) {  // R1: hysteresis 0.55 up / 0.45 down into flag 0x20 (0x40 = the previous value)
        flags = (flags >> 5) & 1 ? flags | 0x40 : flags & ~0x40u;
        flags = m.value <= ((flags >> 6) & 1 ? 0.45f : 0.55f) ? flags & ~0x20u : flags | 0x20;
    } else if (a == 4) {  // L1: flag 0x80 (0x100 = the previous value)
        flags = (flags >> 7) & 1 ? flags | 0x100 : flags & ~0x100u;
        flags = m.value <= ((flags >> 8) & 1 ? 0.45f : 0.55f) ? flags & ~0x80u : flags | 0x80;
    }
    switch (m.axis) {
    case 0: leftX = m.value; return 3;
    case 1:
        state->HandleAxes(*this, a, leftX, m.value, m.dt);
        leftY = m.value;
        return 3;
    case 2: rightX = m.value; return 3;
    case 3:
        state->HandleAxes(*this, a, rightX, m.value, m.dt);
        rightY = m.value;
        return 3;
    case 4:
    case 5: state->HandleAxes(*this, a, m.value, 0.0f, m.dt); return 3;
    default: return 2;
    }
}

// ---- CHUDCmdStateBase

// 0x1f69d0 (13 R2: RequestGPSMode (granted: the UI sound gp-0x5300); 14 L2: RequestReport)
void CHUDCmdStateBase::BaseHandleButton(CHUDCmd& h, int event, int button) {
    if (unsigned(event - 1) >= 2u) return;
    if ((button == 13 && h.RequestGPSMode()) || (button == 14 && h.RequestReport())) PlayConfirmSound();
    else if (button == 12) ProcessSwitchButton(h, event);
}

// 0x1f6aa8
void CHUDCmdStateBase::BaseHandleAxes(CHUDCmd&, int axes, float x, float y, float dt) {
    CMainCamera* cam = CCameraManager::Get()->Main();
    if (axes == 2) {
        if (kbm::SendingAxes()) return cam->HandlePcAxes(x, y);  // QoL: the mouse has the camera (kbm::CameraTick)
        // the pad's resting stick would put the inclination back to its default
        if (kbm::MouseLooks() || kbm::MouseCamera()) return;
        float sx = x;
        SquareUpInput(x, y, &sx);
        // CCameraManagerImp::HandleAxes 0x498228: the input camera's HandleAxes (in a mission: the main camera)
        cam->HandleAxes(sx, y, dt);
    } else if (axes == 4) {
        // the zoom: camera 1's flag 8 with hysteresis; the designators, the D-pad guide and the compass hide (back on:
        // the compass not in superstate 2), the target cursor zooms. The zoom flag also hides friendly shields.
        auto setZoom = [cam](bool on) {
            if (kbm::MouseCamera()) cam->SetPcZoom(on);
            else cam->flags = on ? cam->flags | 8u : cam->flags & ~8u;
        };
        if (!((cam->flags >> 3) & 1)) {
            if (0.55f < x) {
                setZoom(true);
                CHUDDesignatorManager::Get()->zoom = true;
                CHUDDPad::Get()->hidden = true;
                CUICompass::Get()->enabled = false;
                CTargetCursor::Get()->SetZoom(true);
            }
        } else if (x < 0.45f) {
            setZoom(false);
            CHUDDesignatorManager::Get()->zoom = false;
            CHUDDPad::Get()->hidden = false;
            if (GetSuperstate() != 2) CUICompass::Get()->enabled = true;
            CTargetCursor::Get()->SetZoom(false);
        }
    }
}

// 0x1f6c78 (no replay: up switches Alpha <-> Bravo, a repeat (held) picks the third asset when there is one)
void CHUDCmdStateBase::ProcessSwitchButton(CHUDCmd& h, int event) {
    const int team = h.GetCurrTeam();
    const bool fireTeam = unsigned(team - 1) < 2u;
    if (coop::QueuedOrders() && fireTeam) {
        if (event == 1) return PlayUIDenyVO(h, 0x2b43cb63u);
        if (event == 2 && h.GetDefaultTeam() == 2) {
            PlayDenySound();
            return;
        }
    }
    if (coop::QueuedOrders() && !fireTeam) {
        if (event == 1 || event == 2) ProcessSwitchTeam(h, h.GetDefaultTeam());
        return;
    }
    if (event == 1) {
        ProcessSwitchTeam(h, !fireTeam ? 1 : team != 1 ? 1 : 2);
    } else if (event == 2) {
        if (fireTeam) {
            if (CAIManager::Get()->GetTeamFromUI(3)) ProcessSwitchTeam(h, 3);
            else PlayUIDenyVO(h, 0x608ee237u);
        } else {
            ProcessSwitchTeam(h, 2);
        }
    }
}

// 0x1f6e38 (CHUDInfoText::HideForeText, the UI sound gp-0x5304: HUD / sound tasks)
void CHUDCmdStateBase::ProcessSwitchTeam(CHUDCmd& h, int team) {
    if (!coop::CanCommand(team)) return;
    HUDInfoText().HideForeText();
    CHUDDPad* d = CHUDDPad::Get();
    d->frameTimer = 0;
    d->mode = 0;
    d->frame = 0;
    h.SwitchTeams(team, false);
    h.ChangeState(CHUDTeamState::GetInitialState());
    PlaySelectSound();
}

// ---- CHUDTeamState

CHUDCmdStateBase* CHUDTeamState::GetInitialState() { return &CHUDInactiveState::s_Instance; }

// 0x1f9b08: D-pad role selection and the team's order buttons.
void CHUDTeamState::DefaultHandleButton(CHUDCmd& h, int event, int button) {
    if (unsigned(event - 1) >= 2u) {
        BaseHandleButton(h, event, button);
        return;
    }
    switch (button) {
    case 8:
        if (h.CurrTeamCanOrder()) h.SendTeamReorientOrder();
        else PlayUIDenyVO(h, 0x7903df66u);
        break;
    case 1: SetRole(h, 4, 0xb5b48265u); break;
    case 2: SetRole(h, 2, 0x6e9c4876u); break;
    case 3: SetRole(h, 3, 0xc759a7a1u); break;
    case 4: SetRole(h, 1, 0x4a835ff2u); break;
    case 10: {  // ProcessCancel 0x1f9ed0. A held button requests take cover.
        // PlayUIDenyVO: an atomic or incapacitated team 0x7903df66 (CANNOTOBEY), a press with nothing to cancel
        // (team bit 1 clear) 0x63d0af23
        const uint32_t f = h.teamFlags[h.GetCurrTeam() & 3];
        if ((f & 4) || h.IsCurrTeamIncapacitated()) {
            PlayUIDenyVO(h, 0x7903df66u);
        } else if (event == 2) {
            h.SendTeamTakeCover();
            h.ChangeState(GetInitialState());
        } else if (event == 1) {
            if (f & 2) h.SendCancelOrder();
            else PlayUIDenyVO(h, 0x63d0af23u);
        }
        break;
    }
    case 11:  // IsOKToOpenGrenadeCursor 0x1f6820
        if (event == 2 && CanOpenGrenadeCursor(h))
            h.ChangeState(&CHUDGrenadeState::s_Instance);
        break;
    default: BaseHandleButton(h, event, button); break;
    }
}

// 0x1f9de8: in team view, the camera and the guide both follow the requested role.
void CHUDTeamState::SetRole(CHUDCmd& h, int role, uint32_t text) {
    CAISoldier* s = h.GetAISoldier(role);
    if (!s || h.IsSoldierIncapacitated(h.viewed)) {
        PlayUIDenyVO(h, 0x6d01a552u);
        return;
    }
    h.SetViewedAISoldier(s, false, true);
    h.SetSelectedAISoldier(s);
    // MSoldierViewed (0x1f4d70) skips the body trigger while a foreground action is registered.
    if (!(h.flags & 0x1000) && s->human && !s->IsBusy() && !s->IsProne() && !s->human->IsPlayingTrigger())
        s->human->TriggerAnimation(0x17);
    h.SoldierSelectVO(s);
    HUDInfoText().SetForeText(LocationGetString(text), HUDConfig().Float(kHcfInfoForeTime));
    PlaySelectSound();
}

// 0x1f9ce8: R1 past 0.55 selects the viewed soldier and opens the soldier states (the UI sound gp-0x5304)
void CHUDTeamState::DefaultHandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    if (axes == 3 && 0.55f < x && !h.IsSoldierIncapacitated(h.viewed)) {
        h.SetSelectedAISoldier(h.viewed);
        h.ChangeState(CHUDSoldierState::GetInitialState());
        PlaySelectSound();  // 0x1f9d98, in addition to Enter
        return;
    }
    BaseHandleAxes(h, axes, x, y, dt);
}

// ---- CHUDSoldierState

CHUDCmdStateBase* CHUDSoldierState::GetInitialState() { return &CHUDSoldierInactiveState::s_Instance; }

// CFogOfWar::enable(true), the designators' soldier mode, the compass off
void CHUDSoldierState::EnterSuperstate(CHUDCmd& h) {
    effects::CFogOfWar::Get()->enable(true);
    CHUDDesignatorManager::Get()->soldierMode = true;
    CUICompass::Get()->enabled = false;
    if (h.selected && h.selected->human)
        HUDInfoText().SetForeText(HUDSoldierDisplayName(h.selected), HUDConfig().Float(kHcfInfoForeTime));
    h.SetTimeStamp(4, h.time);
}

// CFogOfWar::enable(false), the target cursor off, the designators' soldier mode off, the compass back on unless the
// main camera zooms (its flag 8)
void CHUDSoldierState::ExitSuperstate(CHUDCmd& h) {
    effects::CFogOfWar::Get()->enable(false);
    CTargetCursor::Get()->SetActiveState(false);
    CHUDDesignatorManager::Get()->soldierMode = false;
    if (!((CCameraManager::Get()->Main()->flags >> 3) & 1)) CUICompass::Get()->enabled = true;
    h.SetSelectedAISoldier(h.viewed);
}

void CHUDSoldierState::DefaultHandleButton(CHUDCmd& h, int event, int button) {
    if (unsigned(event - 1) >= 2u) {
        BaseHandleButton(h, event, button);
        return;
    }
    switch (button) {
    case 1: SetRole(h, 4); break;
    case 2: SetRole(h, 2); break;
    case 3: SetRole(h, 3); break;
    case 4: SetRole(h, 1); break;
    case 8:
        if (h.CurrTeamCanOrder()) {
            SendSoldierFireOrder(h);
            return;
        }
        [[fallthrough]];
    case 10:
        PlayDenySound();
        break;
    case 11:
        if (event == 2 && CanOpenGrenadeCursor(h)) h.ChangeState(&CHUDGrenadeState::s_Instance);
        else PlayDenySound();
        break;
    default: BaseHandleButton(h, event, button); break;
    }
}

// R1 back under 0.45: the team states (the UI sound gp-0x5304)
void CHUDSoldierState::DefaultHandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    if (axes != 3 || 0.45f <= x) {
        BaseHandleAxes(h, axes, x, y, dt);
        return;
    }
    HUDInfoText().HideForeText();
    h.ChangeState(CHUDTeamState::GetInitialState());
    PlaySelectSound();
}

// The D-pad picks the team's soldier of a UI role, at most every 0.2 s (gp-0x734c) after the last pick
void CHUDSoldierState::SetRole(CHUDCmd& h, int role) {
    CAISoldier* s = h.GetAISoldier(role);
    if (!(h.GetTimeStamp(4) <= h.time)) return;
    if (!s || h.IsSoldierIncapacitated(h.viewed)) return PlayDenySound();
    h.SetSelectedAISoldier(s);
    if (s->human) HUDInfoText().SetForeText(HUDSoldierDisplayName(s), HUDConfig().Float(kHcfInfoForeTime));
    h.SoldierSelectVO(s);  // SendSoldierSelected 0x1f33e8 -> MSoldierSelected (single-player dispatch).
    PlaySelectSound();
    h.SetTimeStamp(4, h.time + 0.2f);
}

// ---- CHUDSoldierInactiveState

// 0x1f8f10 (the UI sound gp-0x5304)
void CHUDSoldierInactiveState::Enter(CHUDCmd&) {
    CTargetCursor::Get()->SetActiveState(false);
    PlaySelectSound();
}

void CHUDSoldierInactiveState::HandleButton(CHUDCmd& h, int event, int button) {
    if (button == 11 && event == 1) {
        if (h.CurrTeamCanOrder()) h.ChangeState(&CHUDSoldierTargetingState::s_Instance);
        else PlayDenySound();
        return;
    }
    if (unsigned(event - 1) < 2u && button == 9) {
        if (h.CurrTeamCanOrder()) SendSoldierFireOrder(h);
        else PlayUIDenyVO(h, 0x7903df66u);
        return;
    }
    DefaultHandleButton(h, event, button);
}

// ---- CHUDInactiveState

// 0x1f8498
void CHUDInactiveState::Enter(CHUDCmd& h) {
    CTargetCursor::Get()->SetActiveState(false);
    h.flags &= 0xffffbffbu;
}

// 0x1f84f0
void CHUDInactiveState::HandleButton(CHUDCmd& h, int event, int button) {
    if (h.flags & 0x1000) return;
    if (button == kMovementCursorCommand) {
        if (event == 1 && !(h.flags & 0x10) && h.CurrTeamCanOrder() &&
            !script::CScriptManager::Get()->GetAnalogIsLocked(1, true))
            h.ChangeState(&CHUDMoveCursorState::s_Instance);
        return;
    }
    if ((h.flags >> 4) & 1) {
        if (unsigned(event - 1) >= 2u) return;
        if (!CameraFlying()) return PlayDenySound();
        if (button != 12) {
            if (ObjectOf(h.viewed) >= 0 && h.world) CCameraManager::Get()->Main()->CutTo(*h.world, ObjectOf(h.viewed));
        }
    }
    if (unsigned(event - 1) < 2u) {
        if (button == 9 && kbm::KeyboardPointer()) {
            // the PC (CHUDInactiveState::HandleButton 0x10306630): ACTION opens the team's target cursor
            // (CHUDTeamTargetingState) when the team can take an order (FUN_10302dc0), else PlayUIDenyVO CANNOTOBEY;
            // the reorient is FACING (8)
            h.flags &= ~0x4000u;
            if (!((h.teamFlags[h.GetCurrTeam() & 3] >> 2) & 1) && !h.IsCurrTeamIncapacitated())
                h.ChangeState(&CHUDTeamTargetingState::s_Instance);
            else
                PlayUIDenyVO(h, 0x7903df66u);
            return;
        }
        if (button == 9) {
            h.flags &= ~0x4000u;
            if (h.CurrTeamCanOrder()) h.SendTeamReorientOrder();
            else PlayUIDenyVO(h, 0x7903df66u);
            return;
        }
        if (button == 11 && event == 1) {
            // 0x1f8718 shares the reorient refusal, but this request ignores bit 0.
            if (!((h.teamFlags[h.GetCurrTeam() & 3] >> 2) & 1) && !h.IsCurrTeamIncapacitated()) {
                h.ChangeState(&CHUDTeamTargetingState::s_Instance);
                PlaySelectSound();  // 0x1f8704, even if already in this state
            } else PlayUIDenyVO(h, 0x7903df66u);
            return;
        }
    } else if (event == 0 && button == 9) {
        h.flags |= 0x4000;
        return;
    }
    DefaultHandleButton(h, event, button);
}

// 0x1f8788
void CHUDInactiveState::HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    if ((h.flags & 0x1000) || (axes == 1 && (h.flags & 0x4000))) return;
    if (!((h.flags >> 4) & 1)) {
        if (axes == 1 && h.CurrTeamCanOrder() && (0.55f < std::fabs(x) || 0.55f < std::fabs(y))) {
            h.ChangeState(&CHUDMoveCursorState::s_Instance);
            return;
        }
        DefaultHandleAxes(h, axes, x, y, dt);
        return;
    }
    if (unsigned(axes - 1) < 2u && (0.5f < std::fabs(x) || 0.5f < std::fabs(y)) && CameraFlying()) {
        if (ObjectOf(h.viewed) >= 0 && h.world) CCameraManager::Get()->Main()->CutTo(*h.world, ObjectOf(h.viewed));
    }
    if (axes == 4) DefaultHandleAxes(h, axes, x, y, dt);
}

// ---- CHUDMoveCursorState

// 0x1f8a38: CMovementCursor::SetActiveState(1, the selected soldier's position), SetMode(0)
void CHUDMoveCursorState::Enter(CHUDCmd& h) {
    if (!h.selected) return;
    CMovementCursor* mc = CMovementCursor::Get();
    mc->SetActiveState(CMovementCursor::kStateActive, h.selected->human ? h.selected->human->lodPos : scene::Vec3{});
    mc->SetMode(CMovementCursor::kModeMove);
    if (kbm::KeyboardPointer()) kbm::CentrePointer();  // (the PC's Enter 0x10306890: FUN_10454db0)
}

// 0x1f8ab8
void CHUDMoveCursorState::Exit(CHUDCmd& h) {
    h.flags &= 0xfffff9ffu;
    CMovementCursor* mc = CMovementCursor::Get();
    if (mc->formOrient) mc->formOrientSet = false, mc->formOrient = false;
    if (mc->state != CMovementCursor::kStateOff) mc->SetActiveState(CMovementCursor::kStateOff, mc->GetSoldierPos());
}

// 0x1f8b38
void CHUDMoveCursorState::HandleButton(CHUDCmd& h, int event, int button) {
    if (button == kMovementCursorCommand) {
        if (event == 1) h.ChangeState(CHUDTeamState::GetInitialState());
        return;
    }
    if (button == 9) {
        if (event == 0) {
            CMovementCursor::Get()->HandleAxes(0.0f, 0.0f, 0.0f);
            h.flags |= 0x400;
        } else if (event == 1 || event == 2) {
            if (event == 2 && h.GetCurrTeam() != 3) {
                const auto* team = CAIManager::Get()->GetTeamFromUI(h.GetCurrTeam());
                const auto* leader = team ? team->leader : nullptr;
                const auto delta = CMovementCursor::Get()->loc.pos - (leader ? leader->GetWorldPos() : scene::Vec3{});
                if (!leader || std::sqrt(scene::Dot(delta, delta)) > CAITuning::Get()->movementShortdistance) {
                    h.flags |= 4u;
                    h.ChangeState(&CHUDTeamTargetingState::s_Instance);
                    return;
                }
            }
            h.SendCommandOrder();
            h.ChangeState(CHUDTeamState::GetInitialState());
        }
        return;
    }
    if (button == 7) {
        if (unsigned(event - 1) >= 2u) return;
        h.flags ^= 0x200;
        CMovementCursor* mc = CMovementCursor::Get();
        const bool on = (h.flags & 0x200) != 0;
        if (on == mc->formOrient) return;
        mc->formOrient = on;
        mc->formOrientSet = false;
        return;
    }
    if (button == 10 && event == 1) {
        h.ChangeState(CHUDTeamState::GetInitialState());
        PlaySelectSound();
        return;
    }
    if (button == 11 && event == 1) {
        h.ChangeState(&CHUDTeamTargetingState::s_Instance);
        return;
    }
    DefaultHandleButton(h, event, button);
}

// 0x1f7708
void CHUDGrenadeState::Enter(CHUDCmd& h) {
    auto* d = CHUDDPad::Get();
    d->frameTimer = 0;
    d->mode = 1;
    d->frame = 0;
    h.flags &= ~0x2000u;
    d->SetSelectedGrenade(1);
    if (h.viewed) h.grenade.Open(*h.viewed);
    CTargetCursor::Get()->SetActiveState(false);
    HUDInfoText().SetForeText(LocationGetString(0x17f74081u), HUDConfig().Float(kHcfInfoForeTime));
}

// 0x1f7998
void CHUDGrenadeState::Update(CHUDCmd& h, float dt) {
    if (!h.viewed || !CameraInput().grenadeCursorActive) return;
    if (const auto place = point::place()) h.grenade.PointAt(*h.viewed, *place);
    h.grenade.Update(*h.viewed, dt);
}

// 0x1f8130
void CHUDGrenadeState::HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    if (axes == 1) {
        if (CHUDDPad::Get()->grenadeItem == 3) CMovementCursor::Get()->HandleAxes(x, y, dt);
        else if (CTargetCursor::Get()->active) CTargetCursor::Get()->HandleAxes(x, y, dt);
        else h.grenade.HandleAxes(x, y, dt);
    } else {
        BaseHandleAxes(h, axes, x, y, dt);
    }
}

// 0x1f79c8
void CHUDGrenadeState::Exit(CHUDCmd& h) {
    h.grenade.count = 0;
    CameraInput().grenadeCursorActive = false;
    CameraInput().grenadeCursorState = 0;
    CTargetCursor::Get()->SetActiveState(false);
    auto* d = CHUDDPad::Get();
    d->frameTimer = 0;
    d->mode = 0;
    d->frame = 0;
    h.flags &= ~0x2000u;
    auto* mc = CMovementCursor::Get();
    if (mc->state != CMovementCursor::kStateOff) mc->SetActiveState(CMovementCursor::kStateOff, mc->GetSoldierPos());
    mc->SetMode(CMovementCursor::kModeMove);
}

// 0x1f7a60
void CHUDGrenadeState::HandleButton(CHUDCmd& h, int event, int button) {
    if (button == kMovementCursorCommand && event == 1 && kbm::KeyboardPointer()) {
        HUDInfoText().HideForeText();
        h.ChangeState(&CHUDMoveCursorState::s_Instance);
        return;
    }
    if (event != 1 && event != 2) return;
    if (button >= 1 && button <= 4 && kbm::KeyboardPointer() && !g_pcItem) {
        // the PC (0x10305bd0): SELECT_TL / G / AR / R leave the grenade state for the team's and pick the soldier
        // (the items are FRAG / M203 / SMOKE / INDIRECT, CHUDCmd::PcCommand)
        h.ChangeState(CHUDTeamState::GetInitialState());
        h.State()->HandleButton(h, event, button);
        return;
    }
    auto* mc = CMovementCursor::Get();
    auto* areas = CMovementCursor::MissionAreas();
    if (button == 1 && h.GetCurrTeam() != 3 && h.viewed && areas->supportAvailable) {
        CHUDDPad::Get()->SetSelectedGrenade(3);
        h.grenade.count = 0;
        CTargetCursor::Get()->SetActiveState(false);
        CameraInput().grenadeCursorState = 0;
        CameraInput().grenadeCursorActive = false;
        mc->SetActiveState(CMovementCursor::kStateActive, h.viewed->GetWorldPos());
        mc->SetMode(CMovementCursor::kModeTarget);
        h.flags |= 0x2000;
        if (kbm::KeyboardPointer()) kbm::CentrePointer();
        HUDInfoText().SetForeText(LocationGetString(0xc4125734u), HUDConfig().Float(kHcfInfoForeTime));
        return;
    }
    if (CHUDDPad::Get()->grenadeItem == 3 && button == 9) {
        if (mc->IsTargetPos() && mc->IsAtValidPos()) {
            const auto* team = CAIManager::Get()->GetTeamFromUI(h.GetCurrTeam());
            if (!team) return;
            if (coop::QueuedOrders()) coop::Queue(coop::EncodeIndirect(h.GetCurrTeam(), mc->loc.pos));
            else {
                areas->supportCaller = team->crc;
                areas->supportRequested = true;
                areas->supportAvailable = false;
            }
            h.ChangeToInitialState();
            HUDInfoText().HideForeText();
        } else {
            PlayDenySound();
        }
        return;
    }
    if (button >= 2 && button <= 4 && mc->mode == CMovementCursor::kModeTarget) {
        mc->SetActiveState(CMovementCursor::kStateOff, mc->GetSoldierPos());
        mc->SetMode(CMovementCursor::kModeMove);
        h.flags &= ~0x2000u;
    }
    if (button == 2 && h.GetAISoldier(2)) {
        CHUDDPad::Get()->SetSelectedGrenade(4);
        auto* tc = CTargetCursor::Get();
        auto* camera = CCameraManager::Get()->GetCamera(kCamMain);
        const auto f = camera ? camera->GetWorldMatrix().Row(0) : scene::Vec3{1, 0, 0};
        if (h.viewed) {
            tc->eye = SoldierEyePos(h.viewed);
            tc->pitch = Zero_atan2(f.y, float(scene::det::Hypot(double(f.x), double(f.z))));
        }
        tc->yaw = Zero_atan2(f.z, f.x);
        tc->SetActiveState(true);
        tc->alpha = 1.0f;
        tc->kind = 7;
        h.grenade.count = 0;
        CameraInput().grenadeCursorState = 0;
        CameraInput().grenadeCursorActive = false;
        HUDInfoText().SetForeText(LocationGetString(0x4982cf73u), HUDConfig().Float(kHcfInfoForeTime));
        return;
    }
    if ((button == 3 || button == 4) && h.viewed) {
        CHUDDPad::Get()->SetSelectedGrenade(button == 4 ? 2 : 1);
        CTargetCursor::Get()->SetActiveState(false);
        h.grenade.Open(*h.viewed, button == 4 ? 2 : 1);
        HUDInfoText().SetForeText(LocationGetString(button == 4 ? 0x92acabd3u : 0x17f74081u),
                               HUDConfig().Float(kHcfInfoForeTime));
        return;
    }
    if (button == 9 && CTargetCursor::Get()->active && CTargetCursor::Get()->kind == 7) {
        auto* actor = h.GetAISoldier(2);
        const auto* inv = CInvenManager::Get()->GetTeamInven(h.GetCurrTeam());
        if (actor && inv->GetQuantity(4) && h.CurrTeamCanOrder()) {
            const auto& box = CTargetCursor::Get()->GetTargetBoxInfo();
            const auto point = GenerateTargetPointFromRay(box.pos, box.dir, nullptr, true, true, 100.0f);
            if (coop::QueuedOrders()) coop::Queue(coop::Encode(coop::SoldierOrder::Special, actor->name, box));
            if (coop::QueuedOrders() || CAIManager::Get()->HandleSoldierFireOrder(*actor, point, box.cosine)) {
                HUDInfoText().HideForeText();
                h.ChangeToInitialState();
            }
        }
        return;
    }
    if (button == 9 && h.grenade.count > 1 && h.viewed) {
        const int item = CHUDDPad::Get()->grenadeItem;
        const auto* inv = CInvenManager::Get()->GetTeamInven(h.GetCurrTeam());
        if ((item != 1 && item != 2) || !inv->GetQuantity(item) || !h.CurrTeamCanOrder()) return;
        if (coop::QueuedOrders()) {
            auto bytes = coop::Encode(*h.viewed, h.grenade, item);
            if (bytes.empty()) return;
            coop::Queue(std::move(bytes));
        }
        // CHUDGrenadeState 0x1f2b10 caller: the order is sent and the cursor closes whatever the AI answers.
        if (!coop::QueuedOrders())
            CAIManager::Get()->HandleGrenadeOrder(*h.viewed, h.grenade.points[1], item, h.grenade.tossSlot,
                                                  h.grenade.velocity);
        HUDInfoText().HideForeText();
        h.ChangeToInitialState();
        return;
    }
    if (button == 10 || button == 11) {
        h.ChangeToInitialState();
        HUDInfoText().HideForeText();
    }
}

static void OpenTargetCursor(CHUDCmd& h) {
    CTargetCursor* tc = CTargetCursor::Get();
    const scene::Mat4* cm = nullptr;
    if (CCamera* c = CCameraManager::Get()->GetCamera(kCamMain)) cm = &c->GetWorldMatrix();
    const scene::Vec3 f = cm ? cm->Row(0) : scene::Vec3{1, 0, 0};
    if (h.viewed) {
        tc->eye = SoldierEyePos(h.viewed);  // GetEyePos(false) (vtable +0x5c)
        tc->pitch = Zero_atan2(f.y, float(scene::det::Hypot(double(f.x), double(f.z))));
    }
    tc->yaw = Zero_atan2(f.z, f.x);
    tc->SetActiveState(true);
}

// 0x1f9638. The soldier cursor stays in superstate 2 during role changes.
void CHUDSoldierTargetingState::Enter(CHUDCmd& h) {
    auto* tc = CTargetCursor::Get();
    if (!tc->active) OpenTargetCursor(h);
    Update(h, 0);
    tc->alpha = 1;
    PlaySelectSound();
    HUDInfoText().SetForeText(LocationGetString(0xc00c38c3u), HUDConfig().Float(kHcfInfoForeTime));
}

// SetTargetCursorType 0x1f9a40 reads the selected member's slot 0.
void CHUDSoldierTargetingState::Update(CHUDCmd& h, float) {
    const auto* w = h.selected && h.selected->human ? h.selected->human->weapons[0] : nullptr;
    CTargetCursor::Get()->kind = w && w->IsSAW() ? 5 : 3;
}

void CHUDSoldierTargetingState::HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    if (axes == 1) CTargetCursor::Get()->HandleAxes(x, y, dt);
    else DefaultHandleAxes(h, axes, x, y, dt);
}

// 0x1f9828. Both point and zoom orders reach the ordinary point action
// through MSoldierFireOrder, with a cone local to the selected member.
void CHUDSoldierTargetingState::HandleButton(CHUDCmd& h, int event, int button) {
    if (event == 1 || event == 2) {
        if (button == 9) {
            if (!h.CurrTeamCanOrder()) {
                PlayDenySound();
                return;
            }
            HUDInfoText().HideForeText();
            SendSoldierFireOrder(h, &CTargetCursor::Get()->GetTargetBoxInfo());
            PlayConfirmSound();
            h.ChangeState(GetInitialState());
            return;
        }
        if (button == 10 || (event == 1 && button == 11)) {
            HUDInfoText().HideForeText();
            h.ChangeState(GetInitialState());
            return;
        }
    }
    DefaultHandleButton(h, event, button);
}

// ---- CHUDTeamTargetingState

void CHUDTeamTargetingState::Enter(CHUDCmd& h) {
    OpenTargetCursor(h);
    auto* tc = CTargetCursor::Get();
    if ((h.flags >> 2) & 1) tc->kind = 2;  // (a bounding move's target)
    PlaySelectSound();  // 0x1fa16c
    DisplayCornerFire(h, true);
}

void CHUDTeamTargetingState::Update(CHUDCmd& h, float) {
    // (the original tests the selected soldier and reads the viewed one's eye)
    if (h.selected) CTargetCursor::Get()->eye = SoldierEyePos(h.viewed);
    DisplayCornerFire(h, false);
}

void CHUDTeamTargetingState::Exit(CHUDCmd& h) {
    CTargetCursor::Get()->SetActiveState(false);
    h.flags &= ~4u;
}

void CHUDTeamTargetingState::HandleButton(CHUDCmd& h, int event, int button) {
    if ((h.flags >> 2) & 1) {
        // HandlButton_Bound 0x1fa330
        if ((event == 1 || event == 2) && button >= 9 && button <= 11) {
            HUDInfoText().HideForeText();
            if (button == 9 || event == 1) {
                if (button == 9) h.SendCommandOrder(true, event == 2);
                h.ChangeState(CHUDTeamState::GetInitialState());
                if (button != 9) PlaySelectSound();
                return;
            }
        }
        DefaultHandleButton(h, event, button);
        return;
    }
    HandleButton_Normal(h, event, button);
}

void CHUDTeamTargetingState::HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    if (axes == 1) CTargetCursor::Get()->HandleAxes(x, y, dt);
    else DefaultHandleAxes(h, axes, x, y, dt);
}

// Cross up: the fire point, Cross repeat: suppress; Cross / Circle / Square up otherwise: cancel (UI sound gp-0x5304)
void CHUDTeamTargetingState::HandleButton_Normal(CHUDCmd& h, int event, int button) {
    if (button == kMovementCursorCommand && event == 1 && kbm::KeyboardPointer()) {
        HUDInfoText().HideForeText();
        h.ChangeState(&CHUDMoveCursorState::s_Instance);
        return;
    }
    if (unsigned(event - 1) < 2u) {
        if (button == 9) {
            HUDInfoText().HideForeText();
            h.SendFireOrder(event != 1 ? 1 : 0);
            h.ChangeState(CHUDTeamState::GetInitialState());
            return;
        }
        if (8 < button && button < 12) {
            HUDInfoText().HideForeText();
            if (event == 1) {
                h.ChangeState(CHUDTeamState::GetInitialState());
                PlaySelectSound();
                return;
            }
        }
    }
    DefaultHandleButton(h, event, button);
}

// The info text says whether the aim is corner fire ("0xd3dcd895") or not ("0x6df9525"), on a change or forced
void CHUDTeamTargetingState::DisplayCornerFire(CHUDCmd& h, bool force) {
    const bool corner = IsCornerFire(h.viewed, CTargetCursor::Get()->GetTargetBoxInfo(), false);
    if (!corner) {
        if (h.cornerFireShown || force)
            HUDInfoText().SetForeText(LocationGetString(0x6df9525u), HUDConfig().Float(kHcfInfoForeTime));
    } else if (!h.cornerFireShown || force) {
        HUDInfoText().SetForeText(LocationGetString(0xd3dcd895u), HUDConfig().Float(kHcfInfoForeTime));
    }
    h.cornerFireShown = corner;
}

// 0x1f8e40
void CHUDMoveCursorState::HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    if (axes == 1 && !(h.flags & 0x400)) {
        CMovementCursor::Get()->HandleAxes(x, y, dt);
        return;
    }
    DefaultHandleAxes(h, axes, x, y, dt);
}

// ReportReady 0x1f3ef8 and ClearRadioLights 0x1f4070.
void CHUDCmd::ReportReady(bool on) {
    radioLit = on;
    radioDuration = on ? 30.0f : 0;
    radioPhase = .1f;
}

// 0x1f3b00. The local team order goes straight to HandleMsg 0x1f4ce0.
bool CHUDCmd::RequestReport() {
    auto* team = CAIManager::Get()->GetTeamFromUI(currTeam);
    auto* leader = team ? team->leader : nullptr;
    const bool allowed = CurrTeamCanOrder();
    if (!allowed || !leader || IsSoldierIncapacitated(leader) || !leader->human || leader->human->radio < 0) {
        if (allowed && !team) PlayDenySound();
        else PlayUIDenyVO(*this, allowed ? 0x5cae5fa0u : 0x7903df66u);
        return false;
    }
    if (viewed != leader || selected != leader) {
        SetViewedAISoldier(leader, true, true);
        SetSelectedAISoldier(leader);
    }
    ChangeToInitialState();
    if (coop::QueuedOrders()) coop::Queue(coop::Report(team->crc));
    else CAIVOReportManager::Get()->PlayReport(team);
    return true;
}

// ---- the GPS

// 0x1f3878: not during a cinematic nor right after a cancel (the UI deny sound gp-0x52f8); the current team able to
// take an order and its leader able with a radio (CHuman +0x654): he becomes the viewed, selected and GPS soldier, the
// GPS order goes out and the HUD enters CHUDGPSState (else PlayUIDenyVO 0xe17e0b92 / 0x7903df66)
// 0x1f3830: CNetCommands::SendRequestRecon(the viewed soldier, his position) -> (single player, at once)
// ProcessRequestRecon -> HandleMsg(MRequestReconPass)
bool CHUDCmd::RequestRecon() {
    if (fsw::DevSwitch("FSW_DEV_XR_LOG")) MMI::BootLog("request recon team %d", GetCurrTeam());
    if (viewed && coop::QueuedOrders()) coop::Queue(coop::Encode(coop::SoldierOrder::Recon, viewed->name, viewed->GetWorldPos()));
    else if (viewed) HandleRequestReconPass(viewed);
    return true;
}

// 0x1f4960: with a pass due (+0x31c, or time stamp 1 passed) CSpecialAssetManager::CreateReconPass; made: the
// I_ReconYes cinematic of Alpha's team leader, time stamp 1 two minutes on, MSoldierGPSOrder(false) to the soldier
// and back to the team states when he holds the GPS; else (or no pass due) I_ReconNoGo when time stamp 2 allows
// (then not again for the HUD table's +0x150), else UI_DENY_SOUND
void CHUDCmd::HandleRequestReconPass(CAISoldier* s) {
    auto noGo = [this] {
        if (!(GetTimeStamp(2) <= time)) return false;
        CCinematicManager::Get()->StartCinematic(script::FindCharacterByRole(4, 0x61404271u), CalcStrCRC("I_ReconNoGo"),
                                                 false, false, nullptr, 1.0f, false, true);
        SetTimeStamp(2, time + HUDConfig().Float(kHcfReconNoGoTime));
        return true;
    };
    if (reconAlways || GetTimeStamp(1) < time) {
        if (s && CReconChopper::CreateReconPass(s->GetWorldPos())) {
            CCinematicManager::Get()->StartCinematic(script::FindCharacterByRole(4, 0x61404271u),
                                                     CalcStrCRC("I_ReconYes"), false, false, nullptr, 1, false, true);
            SetTimeStamp(1, time + 120);
            if (s == gpsSoldier) ChangeState(CHUDTeamState::GetInitialState());
            return;
        }
        if (noGo()) return;
    } else if (noGo()) {
        return;
    }
    PlayDenySound();  // UI_DENY_SOUND (0x7107f8's value)
}

bool CHUDCmd::RequestGPSMode() {
    if (!CCinematicManager::Get()->IsDone() || 0.0001f < cancelTimer) {
        PlayDenySound();
        return false;
    }
    if (!CurrTeamCanOrder()) {
        PlayUIDenyVO(*this, 0x7903df66u);
        return false;
    }
    const CAITeam* t = CAIManager::Get()->GetTeamFromUI(currTeam);
    CAISoldier* l = t ? t->leader : nullptr;
    if (IsSoldierIncapacitated(l) || !l->human || l->human->radio < 0) {
        PlayUIDenyVO(*this, 0xe17e0b92u);
        return false;
    }
    gpsSoldier = l;
    SetViewedAISoldier(l, false, false);
    SetSelectedAISoldier(gpsSoldier);
    SendSoldierGPSOrder(true);
    ChangeState(&CHUDGPSState::s_Instance);
    return true;
}

// 0x1f32f8: CNetCommands::SendSoldierGPSOrderBegin / End (0x2258d0 / 0x225920; ProcessSoldierGPSOrderBegin / End
// 0x227918 / 0x227968) -> MSoldierGPSOrder {the GPS soldier, begin} -> CAIManager::HandleMsg 0x29de10: a soldier not
// out (IsOut, vtable 0x114) whose team is suppressing first gets the VO macro 0xedebe2aa and his team's actions killed
// before cancelling the individual actions
// (CAISoldier::KillActions, vtable 0x74) before requesting the animation, then
// SetStopPosture(begin ? 0x26 IDLE_KNL_GPS : 2 IDLE_KNL, false, true). His animation does the rest: the GPS out of
// the pouch (event GrabGPS), the camera's fly-in (BeginGPSFlyin), and when it is put away ReleaseGPS and
// SoldierEndGPS (CSoldier::HandleEvent).
void CHUDCmd::SendSoldierGPSOrder(bool begin) {
    CAISoldier* s = gpsSoldier;
    if (!s || s->IsDeadOrKnockedOut()) return;
    const auto type = begin ? coop::SoldierOrder::GPSBegin : coop::SoldierOrder::GPSEnd;
    if (coop::QueuedOrders()) coop::Queue(coop::Encode(type, s->name));
    else ApplySoldierOrder(*s, type, {}, {});
}

// 0x1f3a48 (the soldier's animation put the GPS away: the GPS camera (10) back to 1, the team states)
void CHUDCmd::SoldierEndGPS(CSoldier* s) {
    if (!s || !gpsSoldier || gpsSoldier->human != s || (flags & 0x1000)) return;
    CCameraManager* cm = CCameraManager::Get();
    if (cm->Active() == kCamBlend) cm->SetActiveCamera(kCamMain);  // (SetActiveCamera(1, 10))
    ChangeState(CHUDTeamState::GetInitialState());
}

// 0x1f72e0: the team's GPS centred on the viewed soldier, the map page; the zoom (main camera flag 8) off; the
// designators in their zoom view, the D-pad guide and the compass hidden, the info text hidden.
void CHUDGPSState::Enter(CHUDCmd& h) {
    CHUDGPS& g = CHUDGPSManager::Get()->ForTeam(h.GetCurrTeam());
    h.gpsShown = 1;
    CCameraManager::Get()->Main()->flags &= ~8u;
    if (h.viewed) g.View(h.viewed->GetWorldPos());
    h.SetTimeStamp(3, h.time + 3.0f);  // (gp-0x7384)
    g.page = 0;
    CHUDDesignatorManager::Get()->zoom = true;
    CHUDDPad::Get()->hidden = true;
    CUICompass::Get()->enabled = false;
    HUDInfoText().HideAll();
}

// 0x1f7418: the GPS order ends, the GPS camera (10) back to 1 unless in cineractive mode (CCinematicManager +0x50); the
// widgets back
void CHUDGPSState::Exit(CHUDCmd& h) {
    h.SendSoldierGPSOrder(false);
    CCameraManager* cm = CCameraManager::Get();
    if (cm->Active() == kCamBlend && !CCinematicManager::Get()->cineractive) cm->SetActiveCamera(kCamMain);
    CHUDDesignatorManager::Get()->zoom = false;
    CHUDDPad::Get()->hidden = false;
    CUICompass::Get()->enabled = true;
    HUDInfoText().Show();
}

// 0x1f74e0 (up / repeat): Cross the map <-> the objectives (from the help: back), Circle / R2 out of the GPS,
// Triangle the help <-> the page before, Square CHUDCmd::RequestRecon
void CHUDGPSState::HandleButton(CHUDCmd& h, int event, int button) {
    if (unsigned(event - 1) >= 2u) return;
    CHUDGPS& g = CHUDGPSManager::Get()->ForTeam(h.GetCurrTeam());
    switch (button) {
    case 9:
        if (g.page == 1) g.page = 0;
        else if (g.page == 0) g.page = 1;
        else if (g.page == 2) g.page = g.prevPage;
        break;
    case 10:
    case 13: h.ChangeToInitialState(); break;
    case 11: h.RequestRecon(); break;
    case kMovementCursorCommand: h.RequestRecon(); break;  // the PC's MOVEMENT_CURSOR (0x10305460: 0x1d)
    case 14:  // the PC's REPORTING (0x10305460: 0xe) is the help; the PS2's L2 does nothing here
        if (!kbm::KeyboardPointer()) break;
        [[fallthrough]];
    case 12:
        if (g.page != 2) {
            g.prevPage = g.page;
            g.page = 2;
        } else {
            g.page = g.prevPage;
        }
        break;
    default: break;
    }
}

// 0x1f7610
void CHUDGPSState::HandleAxes(CHUDCmd& h, int axes, float x, float y, float dt) {
    CHUDGPSManager::Get()->ForTeam(h.GetCurrTeam()).HandleAxes(h, axes, x, y, dt);
}

}  // namespace fsw::game
