#include "script/script.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_cellmap.h"
#include "game/ai_fire.h"
#include "game/target_cursor.h"
#include "game/weapon.h"
#include "game/soldier_tables.h"
#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/objects.h"
#include "interface/crc.h"
#include "main/controller_reconnect.h"
#include "main/level.h"
#include "main/mission_handler.h"
#include "mmi/system.h"
#include "mmi/trig.h"
#include "render/draw2d.h"
#include "sound/sound_engine.h"
#include "ui/map_zoom.h"
#include "ui/ui_menu.h"

namespace fsw::script {

namespace {
struct CScriptMessage {
    std::u16string text;
    float elapsed, duration;
    uint32_t colour;
    int x, y;
};
std::vector<CScriptMessage> g_messages;
uint32_t g_movieScript = 0, g_movieStream = 0;
bool g_fakeMovie = false;
float g_borderAmount = 0.0f;
float g_borderRate = 0.0f;
float g_fadeAmount = 0.0f;  // _FadeAmount
float g_fadeDelta = 0.0f;   // _FadeDelta

std::map<uint32_t, ScriptFactory>& Factories() {
    static std::map<uint32_t, ScriptFactory> f;
    return f;
}
}  // namespace

uint32_t ActionCRC(const char* name) { return CalcStrCRC(name); }

// 0x4cdc30
void CScript::SetActive(bool on) {
    if (active == on) return;
    active = on;
    if (on) OnPreActivate(true);
}

// 0x2e9e78
void CScript::PlaySoundControlled(uint32_t cue) { CSoundEngine::Get()->PlayControlled(cue, -1.0f, true); }

// 0x2eb408: the event camera (2) over the main camera (or the in-game cameras 8 / 9): pushed and made active
bool CScript::ActivateEventCamera() {
    game::CCameraManager* cm = game::CCameraManager::Get();
    const int active = cm->Active();
    // (kEventCameraMatrix = the active camera's matrix: the start of a timed move; the lessons cut)
    if (active == game::kCamMain || active == 8 || active == 9) {
        cm->PushActiveCamera();
        cm->SetActiveCamera(game::kCamEvent);
        return true;
    }
    return active == game::kCamEvent;
}

// 0x2eb320 (time 0: UpdateEventCamera(1, 0) cuts the event camera to the position looking at the target)
bool CScript::PositionEventCamera(const scene::Vec3& pos, const scene::Vec3& target, float time) {
    if (!ActivateEventCamera()) return false;
    // (a timed move from kEventCameraMatrix over `time`: no lesson uses one)
    (void)time;
    game::CCameraManager::Get()->SetEventCam(pos, target);
    return true;
}

// 0x2eb558: the event camera popped; with `takeMatrix` the main camera starts from the event camera's matrix
void CScript::RestoreCamera(bool takeMatrix) {
    game::CCameraManager* cm = game::CCameraManager::Get();
    if (cm->Active() != game::kCamEvent) return;
    cm->PopActiveCamera();
    if (takeMatrix) cm->Main()->SetWorldMatrix(cm->Event()->GetWorldMatrix());
}

// EnableBorders 0x2eb658 / DisableBorders 0x2eb680.
void CScript::SetBorders(bool visible, bool animate) {
    if (animate) {
        g_borderRate = visible ? 1.0f : -1.0f;
    } else {
        g_borderAmount = visible ? 1.0f : 0.0f;
        g_borderRate = 0.0f;
    }
}

bool CScript::BordersVisible() { return g_borderAmount > 0.0f; }

// 0x2eb6a0.
void CScript::UpdateBorders(float dt) {
    const float amount = g_borderAmount + g_borderRate * dt;
    g_borderAmount = std::clamp(amount, 0.0f, 1.0f);
    if (g_borderAmount != amount) g_borderRate = 0.0f;
}

// 0x2eb700. The height and the opacity follow the same animation.
void CScript::RenderBorders(render::DisplayList& list, const render::FrameLayout& layout) {
    if (g_borderAmount == 0.0f) return;
    const float height = 50.0f * g_borderAmount;
    const auto alpha = static_cast<uint8_t>(static_cast<int>(g_borderAmount * 255.0f) >> render::kZeroColourShift);
    const float halfWidth = render::kFrameWidth * 0.5f;
    // At native Vita size the fully extended pair covers 42 rows
    // above and 41 below. Include the outermost pixel centre too.
    // The frame may be recorded after the next border animation step.
    const bool cover = render::clipCinematicTiles && g_borderAmount == 1 && !list.split &&
                       layout.outW == 960 && layout.outH == 544 && layout.rectH == 544 &&
                       render::SideBarWidth(layout) == 0;
    list.cinematicBorders.reset();
    const float left = halfWidth * (1.0f - layout.hExtend) - (cover ? 1.f : 0.f);
    const float right = render::kFrameWidth - left;
    render::DrawState state = render::Display::defaults();
    state.blend = render::Material2D{}.blend;
    state.wide = true;

    auto submit = [&](float y) {
        render::Vertex quad[2];
        quad[0].x = left;
        quad[0].y = render::OrthoToFrame(0.0f, y).y;
        quad[1].x = right;
        quad[1].y = render::OrthoToFrame(0.0f, y + height).y;
        for (auto& v : quad) {
            v.r = v.g = v.b = 0;
            v.a = alpha;
        }
        list.add(state, render::PrimType::Sprites, quad, 2);
    };
    submit(0.0f);
    // The first rectangle can join a preceding sprite draw.
    if (cover) list.cinematicBorders = list.draws().size() - 1;
    submit(render::kOrthoHeight - height);
}

// CScript::ShowText 0x2ea5a0 and CScriptMessage::OnUpdate 0x2e9848
void CScript::ShowText(const char16_t* text, float duration, uint32_t colour, int x, int y) {
    if (text && *text && duration > 0) g_messages.push_back({text, 0, duration, colour, x, y});
}

void CScript::UpdateText(float dt) {
    for (auto& message : g_messages) message.elapsed += dt;
    std::erase_if(g_messages, [](const auto& message) { return message.elapsed >= message.duration; });
}

// 0x2ebdc0 / 0x2e9888. The centre of the orthographic canvas stays fixed on wide displays.
void CScript::RenderText(render::DisplayList& list) {
    if (g_messages.empty()) return;
    const FontRef ref = FontSysGetFont(CalcStrCRC("CONSOLE"));
    if (!ref.font || !ref.surface) return;
    const int height = ref.font->headerByte(5);
    std::vector<Font::Vertex> vertices;
    int line = 0;
    for (const auto& message : g_messages) {
        const float phase = message.elapsed / message.duration;
        const float opacity = std::min({1.0f, phase * 10.0f, (1.0f - phase) * 10.0f});
        const uint32_t colour = (message.colour & 0xffffffu) | (uint32_t(255.0f * opacity) << 24);
        const auto* text = reinterpret_cast<const uint16_t*>(message.text.data());
        const int width = ref.font->Width(text, int(message.text.size()));
        ref.font->Draw(vertices, 320 + message.x - width / 2, 240 - message.y - height / 2 + line * height,
                       text, unsigned(message.text.size()), colour);
        ++line;
    }
    auto material = ref.surface->material;
    material.blend.enable = true;
    material.space = render::Space2D::Ortho;
    render::DrawTriangles2D(list, material, vertices.data(), vertices.size());
}

void CScript::ResetPresentation() {
    g_messages.clear();
    g_movieScript = g_movieStream = 0;
    g_fakeMovie = false;
    SetBorders(false, false);
    FadeSet(0);
}

// StartMovie 0x2ea0c8 and MovieDone 0x2ea348. A blocking menu suspends the mission clock.
uint32_t CScript::MovieStream() { return g_movieStream; }
bool CScript::IsFakeMovie() { return g_fakeMovie; }
bool CScript::IsMoviePlaying() { return g_movieScript != 0; }

void CScript::StartMovie(const char* stream) {
    ControllerReconnectManager::Get()->SetSupressed(true);
    // SetOutroMovieFilename 0x1be3b0 rejoins just the filename and
    // extension from _splitpath 0x4244b8, even on a non-Windows host.
    if (stream) {
        if (*stream && stream[1] == ':') stream += 2;
        for (const char* p = stream; *p; ++p)
            if (*p == '/' || *p == '\\') stream = p + 1;
    }
    g_movieStream = stream ? CalcStrCRC(stream) : 0;
    g_movieScript = crc;
    // StartMovie 0x2ea0c8: playback with a stream sets gp-0x668f.
    // Defer OnMovieDone to Process, without opening the blocking menu.
    g_fakeMovie = MissionHandler::PlayingReplay();
    if (g_fakeMovie) return;
    fsw::MapZoom::Silence();
    if (MenuManager()->LaunchMenu(CalcStrCRC("OutroMovieMenu"), 0, 0, 1))
        MenuManager()->SetFlags(3);
    else
        MovieDone();
}

void CScript::MovieDone() {
    const uint32_t owner = std::exchange(g_movieScript, 0u);
    g_movieStream = 0;
    const bool fake = std::exchange(g_fakeMovie, false);
    if (!owner) return;
    if (!fake) MenuManager()->LaunchMenu(0, 0, 0, 1);
    ControllerReconnectManager::Get()->SetSupressed(false);
    if (auto* script = CScriptManager::Get()->GetScript(owner)) script->OnMovieDone();
}

void CScript::FadeIn(float rate) {
    if (rate > 0.0f) g_fadeDelta = -rate;
}

void CScript::FadeOut(float rate) {
    if (rate > 0.0f) g_fadeDelta = rate;
}

void CScript::FadeSet(float amount) {
    if (amount < 0.0f || amount > 1.0f) return;
    g_fadeDelta = 0.0f;
    g_fadeAmount = amount;
}

float CScript::FadeDelta() { return g_fadeDelta; }
float CScript::FadeAmount() { return g_fadeAmount; }

// (the +0x64 timed fade of FadeTimed: no lesson uses it)
void CScript::UpdateFade(float dt) {
    g_fadeAmount += g_fadeDelta * dt;
    if (g_fadeAmount > 1.0f) {
        g_fadeAmount = 1.0f;
        g_fadeDelta = 0.0f;
    } else if (g_fadeAmount < 0.0f) {
        g_fadeAmount = 0.0f;
        g_fadeDelta = 0.0f;
    }
}

void CScript::RenderFade(render::DisplayList& list, const render::FrameLayout& layout) {
    if (g_fadeAmount == 0.0f) return;
    const auto alpha = static_cast<uint8_t>(static_cast<int>(g_fadeAmount * 255.0f) >> render::kZeroColourShift);
    render::DrawState state = render::Display::defaults();
    state.blend = render::Material2D{}.blend;
    state.wide = true;
    render::Vertex quad[2];
    const float left = render::kFrameWidth * 0.5f * (1.0f - layout.hExtend);  // the whole (wide) frame
    quad[0].x = left;
    quad[0].y = 0.0f;
    quad[1].x = render::kFrameWidth - left;
    quad[1].y = render::kFrameHeight;
    for (auto& v : quad) {
        v.r = v.g = v.b = 0;
        v.a = alpha;
    }
    list.add(state, render::PrimType::Sprites, quad, 2);
}

void RegisterScript(const char* name, ScriptFactory f) { Factories()[CalcStrCRC(name)] = f; }
void UnregisterScript(const char* name) { Factories().erase(CalcStrCRC(name)); }

// 0x2e9a80 + CScript::InitInstance 0x2e9ba0
CScript* CreateScript(uint32_t crc, bool active) {
    const auto it = Factories().find(crc);
    if (it == Factories().end()) {
        MMI::BootLog("CScript::CreateScript: no script %s (%08x)", InvertCRC(crc) ? InvertCRC(crc) : "?", crc);
        return nullptr;
    }
    std::unique_ptr<CScript> s = it->second();
    s->crc = crc;
    s->activeAtStart = active;
    CScript* r = s.get();
    r->OnCreate();
    CScriptManager::Get()->AttachScript(std::move(s));
    return r;
}

// CHumanScript::SetActive 0x2e1d38: a change runs the human's Activate (vtable 0x20c) or DeActivate (0x214)
namespace {
void ApplyHumanActivation(game::CAISoldier* s, bool on) {
    if (!s) return;
    if (!s->human) {  // a civilian (CCivilian vtable 0x20c / 0x214)
        auto* c = dynamic_cast<game::CCivilian*>(s->body);
        if (!c || ((s->actorFlags >> 1) & 1) == unsigned(on)) return;
        if (on) c->Activate();
        else c->DeActivate();
        return;
    }
    if (s->human->physicsActive == on) return;
    if (on) s->human->Activate();
    else s->human->DeActivate();
}

}  // namespace

void CHumanScript::SetActive(bool on) {
    if (active == on) return;
    ApplyHumanActivation(m_actor, on);
    CScript::SetActive(on);
}

namespace {
std::map<uint32_t, HumanScriptFactory>& HumanFactories() {
    static std::map<uint32_t, HumanScriptFactory> factories;
    return factories;
}
}  // namespace

void RegisterHumanScript(const char* name, HumanScriptFactory f) { HumanFactories()[CalcStrCRC(name)] = f; }
void UnregisterHumanScript(const char* name) { HumanFactories().erase(CalcStrCRC(name)); }

void SetHumanActive(game::CAISoldier* actor, bool on) {
    if (!actor) return;
    auto* script = dynamic_cast<CHumanScript*>(CScriptManager::Get()->GetScript(actor->name));
    if (script) script->SetActive(on);
    else ApplyHumanActivation(actor, on);
}

void AttachHumanScript(game::CAISoldier* actor, bool activeAtStart, uint32_t scriptClass) {
    if (!actor) return;
    static const uint32_t kNPCScript = CalcStrCRC("CNPCScript"), kNPCCinematic = CalcStrCRC("CNPCCinematic");
    const auto custom = scriptClass ? HumanFactories().find(scriptClass) : HumanFactories().end();
    // (a chapter's own CNPCScript subclass keeps CNPCScript::Setup)
    if (scriptClass == kNPCScript || scriptClass == kNPCCinematic || custom != HumanFactories().end()) {
        if (!actor->team) actor->flags98 = (actor->flags98 | 0x20000u) & ~(uint64_t(1) << 18);  // 0x2e7f38
        if (scriptClass == kNPCCinematic && actor->body) {  // 0x2e7de0
            actor->body->invincible = true;
            actor->body->inflictsDamage = false;
        }
    }
    std::unique_ptr<CHumanScript> script =
        custom != HumanFactories().end() ? custom->second(actor) : std::make_unique<CHumanScript>(actor);
    script->crc = actor->name;
    script->activeAtStart = activeAtStart;
    CScriptManager::Get()->AttachScript(std::move(script));
}

game::CAISoldier* FindEntityByName(const char* name) {
    const uint32_t crc = CalcStrID(name);
    for (game::CAISoldier* s : game::CAIManager::Get()->AllSoldiers())
        if (s->name == crc) return s;
    return nullptr;
}

// 0x2df548 / CAITeam::FindSoldierByRole 0x251e70 (the team's list from its head; the buddy teams hold the same
// soldiers)
game::CAISoldier* FindCharacterByRole(int role, uint32_t teamCrc) {
    game::CAIManager* ai = game::CAIManager::Get();
    if (role == 5) return ai->SquadLeader();
    if (!teamCrc) return nullptr;
    const game::CAITeam* t = ai->GetTeamByCRC(teamCrc);
    if (!t) return nullptr;
    for (game::CAISoldier* s : t->soldiers)
        if (s->role == role) return s;
    return nullptr;
}

// CHumanScript::MoveAndPath 0x2dfc10 (a locator, the angle -1: the locator's direction with y 0): the actor's AI
// actions killed, a CAISoldierPathAction to the locator queued (a fire posture (12) would add a point fire as well)
bool MoveAndPath(game::CAISoldier* s, const CSpawnLocator* locator, int move, int idle) {
    if (!s || !locator) return false;
    HumanKillAIActions(s);
    auto action = std::make_unique<game::CAISoldierPathAction>();
    const scene::Vec3 facing{locator->dir.x, 0.0f, locator->dir.z};
    if (!action->Setup(0.0f, *s, locator->pos, facing, move, idle, 0, 0, false, nullptr, 0)) return false;
    game::CAIManager::Get()->AddAction(std::move(action), true);
    return true;
}

void HumanKillAIActions(game::CAISoldier* s) {
    if (s) s->KillActions();
}

bool HumanPlayAnimation(game::CAISoldier* s, const char* clip, int posture, const scene::Vec3* facing, bool kill) {
    if (!s || !s->body) return false;
    if (kill) HumanKillAIActions(s);
    const int current = s->body->GetIdlePosture();
    if (posture == -1) posture = current;
    auto action = std::make_unique<game::CAISoldierAnimAction>();
    if (!action->Setup(*s, clip, facing, current, posture, false, false, 1.0f)) return false;
    return game::CAIManager::Get()->AddAction(std::move(action), true);
}

scene::Vec3 HumanGenerateTargetPointFromRay(const scene::Vec3& from, const scene::Vec3& dir) {
    return game::GenerateTargetPointFromRay(from, dir, nullptr, true, false, 100.0f);
}

bool HumanProneFire(game::CAISoldier* s, const scene::Vec3& target) {
    if (!s || !s->human) return false;
    HumanKillAIActions(s);
    s->SetStopPosture(game::IDLE_PRN, false, true);
    // ProneFire 0x2e1210 computes a ray but supplies the incoming point
    // to Setup. Both original captures retain all three coordinates.
    auto action = std::make_unique<game::CAISoldierPointFireAction>();
    if (!action->Setup(*s, target, 0, game::PointFireArgs{})) return false;
    return game::CAIManager::Get()->AddAction(std::move(action), true);
}

bool HumanLowCoverFire(game::CAISoldier* s, scene::Vec3 point, bool hold, int count, bool fromPath) {
    if (!s) return false;
    auto* ai = game::CAIManager::Get();
    HumanKillAIActions(s);
    // CAIManager::SnapPoint 0x29be18 of the feet position
    const auto feet = s->GetFeetPos();
    auto origin = feet;
    game::CAICellmap::EdgeData d;
    if (game::CAICellmap::Get()->GetEdgeDataNearPoint(origin, &feet, nullptr, &d) &&
        d.code != game::CAICellmap::kPosNoOrder && d.code != game::CAICellmap::kPosOpen)
        ai->SnapSelectionPoint(&origin, &d.edge, d.closest, d.code, &d.vertex, &feet, nullptr, nullptr);
    if (s->human && !s->CloseToPoint(origin, feet, 0.1f)) {
        auto approach = std::make_unique<game::CAISoldierPathAction>();
        if (approach->Setup(0, *s, origin, s->GetStopFacing(), 1, s->human->GetIdlePosture(), 0, 0, false, nullptr, 0))
            ai->AddAction(std::move(approach), true);
    }
    if (fromPath) {
        const auto eye = game::SoldierEyePos(s);
        point = HumanGenerateTargetPointFromRay(eye, scene::Normalize(point - eye));
    }
    // the RPG item (0xb9e462c8) when the RPG is in hand now: the firing posture takes the RPG back out after the
    // approach put it away
    static constexpr uint32_t rpgItem = 0xb9e462c8u;
    const bool rpgInHand = s->human && s->human->weapons[0] && s->human->weapons[0]->typeCrc == rpgItem;
    auto action = std::make_unique<game::CAISoldierCoverFireAction>();
    if (!action->SetupStatic(*s, point, origin, hold, fromPath, rpgInHand ? &rpgItem : nullptr, count)) return false;
    return ai->AddAction(std::move(action), true);
}

scene::Vec3 ScriptFireRPG(const scene::Vec3& start, const scene::Vec3& end) {
    const auto* master = game::CPropManager::Get()->grenadeMaster[3];  // TInvenItem 6 -> +0x54
    auto* shooter = FindCharacterByRole(4, 0x61404271u);
    // the master lives in the level's one scene world, the shooter's too
    auto* world = master && master->projectile >= 0 && shooter && shooter->body ? shooter->body->world : nullptr;
    const int model = world ? master->projectile : -1;
    game::CAIManager::Get()->FireRPG(start, end, shooter, world, model);
    return world ? world->World(model).Translation() : start;
}

bool HumanPointFire(game::CAISoldier* s, const scene::Vec3& target, bool standing, bool pointMode, float refire,
                    const float* cone, int count, bool fireAtPoint,
                    bool suppress) {
    if (!s) return false;
    HumanKillAIActions(s);
    const scene::Vec3 eye = game::SoldierEyePos(s);  // the actor's GetEyePos(0) (vtable 0x5c)
    const scene::Vec3 d = target - eye;
    const float l = std::sqrt(scene::Dot(d, d));
    const float inv = l != 0.0f ? 1.0f / l : 0.0f;
    const scene::Vec3 point = HumanGenerateTargetPointFromRay(eye, d * inv);
    game::PointFireArgs a;
    a.standing = standing;
    a.pointMode = pointMode;
    a.bullet = suppress ? 2 : 1;  // CHumanScript::SuppressiveFire 0x2e0918
    // SuppressiveFire's Setup call passes its eleventh argument (sp+8, 0x2e0ab4) as 1: the action's +0x94 bit 5,
    // the ammunition-checked fire that keeps firing at the point without a threat (PCSX2: Ch3 OFE1's bits 0x2e);
    // PointFire 0x2e0698 passes 0 there (0x2e0858)
    a.ammoCheck = suppress;
    a.cone = cone;
    a.refire = refire;
    a.count = count;
    a.fireAtPoint = fireAtPoint;
    auto action = std::make_unique<game::CAISoldierPointFireAction>();
    if (!action->Setup(*s, point, 0, a)) return false;
    game::CAIManager::Get()->AddAction(std::move(action), true);
    return true;
}

bool HumanSuppressiveFire(game::CAISoldier* s, const scene::Vec3& target, bool pointMode, float refire, int count,
                          bool fireAtPoint, float cone) {
    return HumanPointFire(s, target, true, pointMode, refire, &cone, count, fireAtPoint, true);
}

void SetInitialPosition(game::CAISoldier* s, const scene::Vec3& p) {
    game::ZeroWorld* w = game::CHUDCmd::Get()->world;
    if (!s || !s->human || !w) return;
    s->human->SetInitialPosition(*w, p);
}

// CSoldier::SetInitialOrientation 0x11b1e8: the heading atan2(x, z) into the current and requested direction, the
// aim tweak's direction (sin, 0, cos)
void SetInitialOrientation(game::CAISoldier* s, const scene::Vec3& dir) {
    if (!s || !s->human) return;
    game::CSoldier* h = s->human;
    const float a = game::Zero_atan2(dir.x, dir.z);
    h->curAngle = a;
    h->requestedDir = a;
    float sn, cs;
    MMI::Vu0SinCos(a, &sn, &cs);
    h->targetDir = {sn, 0.0f, cs};
}

}  // namespace fsw::script
