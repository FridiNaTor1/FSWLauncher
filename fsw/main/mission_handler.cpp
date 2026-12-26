#include "dev_switch.h"
#include "game/point.h"
#include "game/rifle.h"
#include "main/cycle.h"
#include "scene/det_math.h"
#ifdef __vita__
#include "scene/preload.h"
#include "platform/vita_platform.h"
#include "platform/vita_video.h"
#endif

#include "platform/frame_profile.h"
#include "main/mission_handler.h"
#include "ui/live_menu.h"
#include "ui/map_zoom.h"
#include "network/session.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "game/ai_cellmap.h"
#include "game/ai.h"
#include "game/objects.h"
#include "game/spatial_hud.h"
#include "game/avatar.h"
#include "game/vr_instructor.h"
#include "game/ai_actions.h"
#include "game/ai_fire.h"
#include "game/ai_voice.h"
#include "game/target_cursor.h"
#include "game/camera.h"
#include "game/hud_compass.h"
#include "game/hud_designators.h"
#include "game/hud_dpad.h"
#include "game/cinematic.h"
#include "main/content.h"
#include "game/dev_orders.h"
#include "game/dev_player.h"
#include "managers/replay_manager.h"
#include "game/physics.h"
#include "effects/effects_level.h"
#include "effects/effects_manager.h"
#include "game/hud_widgets.h"
#include "game/hud_cmd.h"
#include "game/hud_gps.h"
#include "game/input_map.h"
#include "game/kbm_input.h"
#include "game/movement_cursor.h"
#include "game/objective_manager.h"
#include "game/objects.h"
#include "game/weapon.h"
#include "game/orator.h"
#include "game/rules_manager.h"
#include "interface/crc.h"
#include "game/mission.h"
#include "game/special_assets.h"
#include "main/boot.h"
#include "main/controller_reconnect.h"
#include "main/level.h"
#include "main/mission_load.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "script/checkpoint.h"
#include "script/script.h"
#include "script/script_manager.h"
#include "render/display_list.h"
#include "render/frame_layout.h"
#include "sound/sound_engine.h"
#include "ui/shell.h"
#include "ui/ui_core.h"
#include "ui/ui_kbm.h"
#include "ui/ui_menu.h"
#include "ui/ui_video.h"
#include "zero/input.h"
#include "zero/zero_time.h"
#include "ui/touch_ui.h"
#include "platform/vita_parts.h"
#include <optional>
#include "ui/vita_touch.h"
#if defined(__linux__)
#include <dlfcn.h>
#endif

namespace MissionHandler {
namespace coop = fsw::coop;

namespace {
std::unique_ptr<fsw::game::MissionLevel> gMission;
std::string gError;

// Scripted shots temporarily borrow the primary camera. Save the player's
// aim because the soldier may move during the shot.
struct ViewAim {
    int target = -1;
    float azimuth = 0, inclination = 0;
    bool suspended = false;
};
ViewAim primaryAim;

bool ShowBothViews() {
    return coop::Split() && !MenuManager()->IsActive() && !fsw::script::CScript::BordersVisible() &&
           !fsw::game::CCinematicManager::Get()->ControlsCamera() &&
           (fsw::game::CCameraManager::Get()->Active() == fsw::game::kCamMain ||
            fsw::game::CHUDCmd::Get()->gpsShown);
}

bool gPaused = false;      // gp-0x7b5c (cGpffff84a4)
bool gShutdown = false;    // gp-0x7b5b (bGpffff84a5)
// CReplayManager +0x12c (the step of this frame, CReplayManager::Update) and +0x130 (the step of the last
// ProcessGame, CReplayManager::EndFrame; 33 ms from CReplayManager::Init): ProcessGame's simulation dt
CReplayManager gReplay;
// CReplayDisplay::HandleMsg 0x2111c8, Update 0x210d10. The live
// aggregate pad stays active while the recorded devices are stopped.
class CReplayDisplay final : public fsw::game::CInputCaptor {
public:
    // 0x2111c0: the viewer consumes axis messages without changing playback.
    int OnAxisMove(const fsw::game::MAxisMove&) override { return 3; }

    int OnButtonDown(const fsw::game::MButtonMsg& msg) override {
        if (MenuManager()->IsActive()) return 2;
        if (msg.button == 0x13c) {
            countdown = 0;
            SetupPauseMenu(true);
        } else if (msg.button == 0x143) {
            SetSpeed(speed == 1 ? 5 : 1);
        } else if (msg.button == 0x140) {
            if (frozen) Thaw();
            else countdown = 2;
        }
        return 2;
    }

    void Update() {
        if (!countdown || --countdown) return;
        CSoundEngine::Get()->Pause(CSoundEngine::kEffects);
        CSoundEngine::Get()->Pause(CSoundEngine::kSpeech);
        frozen = true;
        MMI::BootLog("Replay frozen at %u ms", ZeroTime::GetTimeMs());
    }

    void Thaw() {
        if (!frozen) return;
        CSoundEngine::Get()->Resume(CSoundEngine::kEffects);
        CSoundEngine::Get()->Resume(CSoundEngine::kSpeech);
        frozen = false;
        SetSpeed(1);
        MMI::BootLog("Replay thawed at %u ms", ZeroTime::GetTimeMs());
    }

    // Stop(false) 0x197120 is consumed by UpdateState 0x197758
    // after the pause menu has released its input capture.
    bool jumpPending = false;

    void Detach() {
        jumpPending = false;
        auto* map = fsw::game::CInputMapManager::Get();
        if (map->GetCapture(11) == this) map->SetCapture(11, nullptr);
        countdown = 0;
        speed = 1;
        Thaw();
    }

    int Speed() const { return speed; }
    bool ShowPause() const { return frozen || countdown > 0; }
    bool Frozen() const { return frozen; }

private:
    void SetSpeed(int value) {
        if (speed == value) return;
        speed = value;
        MMI::BootLog("Replay speed %d at %u ms", speed, ZeroTime::GetTimeMs());
    }

    int speed = 1;
    int countdown = 0;
    bool frozen = false;
};
CReplayDisplay gReplayDisplay;
CLoadSaveFile gPendingReplay;
bool gSavesDisabledShown = false;  // gp-0x7b53 (cGpffff84ad): ProcessCommon's saves-disabled check, once
std::string gCheckpointStart;
uint32_t gReplayStepMs = 0, gReplayLastStepMs = 0x21;
uint32_t gMenuClock = 0;   // ProcessMenu's previous ZeroTime::GetSysClock (iGpffffaa08)
bool gMenuClockSet = false;
// dev only: FSW_DEV_ORDERS (game/dev_orders.h) and the mission's logic tick they count in
std::vector<fsw::game::DevOrder> gDevOrders;
std::vector<fsw::game::DevTeamOrder> gDevTeamOrders;
#ifndef __vita__
std::unique_ptr<fsw::game::DevPlayer> gDevPlayer;
#endif
int gDevTick = 0;

// dev only: FSW_DEV_RANDTRACE=FROM:TO logs each draw of the two streams the co-op hash covers (AI 1, sky 7) in those
// mission ticks: "randtrace t=TICK rSTREAM seed HASH at OFFSET", the caller's offset in the executable (addr2line
// names it). Two machines' logs part at the first draw one of them made and the other did not.
int gRandFrom = -1, gRandTo = -1;
void RandTrace(const ZeroRandom* r, const void* caller) {
    if (gDevTick < gRandFrom || gDevTick > gRandTo) return;
    auto* m = CRandomManager::Get();
    const int which = r == m->GetAIRand() ? 1 : r == m->GetSkyRand() ? 7 : -1;
    if (which < 0) return;
    uintptr_t offset = uintptr_t(caller);
#if defined(__linux__)
    Dl_info info{};
    if (dladdr(caller, &info) && info.dli_fbase) offset -= uintptr_t(info.dli_fbase);
#endif
    std::fprintf(stderr, "randtrace t=%d r%d seed %08x at %lx\n", gDevTick, which, unsigned(m->HashState()),
                 (unsigned long)offset);
}
// dev only: FSW_DEV_EFFECTS (effects/effects_level.h)
std::vector<fsw::effects::DevEffect> gDevEffects;
// dev only (no counterpart in the original): FSW_DEV_CAMERA="TICK:X,Y,Z:TX,TY,TZ;..." views the level from X,Y,Z
// towards TX,TY,TZ through the event camera (CEventCamera::CutTo, made the active camera) from logic tick TICK on,
// re-asserted every tick until the next entry, so headless shots can show an enemy the squad's camera does not
struct DevCamera {
    int tick = 0;
    fsw::scene::Vec3 pos, lookAt;
};
std::vector<DevCamera> gDevCameras;
bool ParseDevCameras(const char* spec, std::vector<DevCamera>* out) {
    std::vector<DevCamera> list;
    for (const char* p = spec; *p;) {
        DevCamera c;
        int used = 0;
        if (std::sscanf(p, "%d:%f,%f,%f:%f,%f,%f%n", &c.tick, &c.pos.x, &c.pos.y, &c.pos.z, &c.lookAt.x,
                        &c.lookAt.y, &c.lookAt.z, &used) != 7)
            return false;
        list.push_back(c);
        p += used;
        if (*p == ';') ++p;
        else if (*p) return false;
    }
    *out = std::move(list);
    return true;
}
// dev only (no counterpart in the original; the PCSX2 rig's --unlock poke and its tracers): FSW_DEV_UNLOCK=1 keeps the
// lesson's control locks off (CScriptManager +0xb9 cleared every tick, as tools/pcsx2/ordercap.py --unlock does);
// FSW_DEV_TRACE=FROM:TO[:STEP] logs the cursor and the first eight humans (creation order = the PS2 table 0x711a90)
// every STEP logic ticks, as "trace: v=<VBlank> cursor ..." / "trace: v=<VBlank> human ..." lines
bool gDevUnlock = false;
int gDevTraceFrom = -1, gDevTraceTo = -1, gDevTraceStep = 1;
bool gDevTraceAllHumans = false;  // FSW_DEV_TRACE_ALL_HUMANS=1 includes later teams and NPCs
std::vector<bool> gDevTracePath;
const void* gDevTraceAction = nullptr;

// dev only: FSW_DEV_STEPS=<tools/pcsx2/ordercap.py output> gives each tick ProcessGame's step of the PCSX2 run (its
// "R" lines: CReplayManager +0x130 at the tick's first read; or "S <tick> <ms> ..." lines) instead of the port's own
// clock, so that the timers,
// the camera's 0.01 s sub-steps and the cursor advance by the original's (17..80 ms) steps. A "S" line's third field
// is the AI generator's seed after that tick (CRandomManager +4): with FSW_DEV_FORCESEEDS=1 it becomes the port's seed
// before the next tick (to step past AI draws the port does not make yet); the ctest routes only compare it
// (ai_tests --route) since CAISoldier::Idle / Bored make every draw up to the move order
std::vector<int> gDevSteps;  // [MissionHandler::_nFrames] = ms (0: none)
std::vector<std::pair<bool, uint32_t>> gDevSeeds;  // [MissionHandler::_nFrames] = the AI seed after that tick
// Optional M <tick> <x> <y> <z> cursor samples in FSW_DEV_STEPS. Only steer an already open cursor.
std::vector<std::pair<bool, fsw::scene::Vec3>> gDevCursor;
void LoadDevSteps() {
    gDevCursor.clear();
    gDevSteps.clear();
    gDevSeeds.clear();
    const char* path = fsw::DevSwitch("FSW_DEV_STEPS");
    if (!path || !*path) return;
    std::FILE* f = std::fopen(path, "r");
    if (!f) return;
    const char* fs = fsw::DevSwitch("FSW_DEV_FORCESEEDS");
    const bool force = fs && *fs == '1';
    char line[512];
    int tick = -1;
    while (std::fgets(line, sizeof line, f)) {
        unsigned seed = 0;
        int draws = 0, first = 0;
        int t = 0, ms = 0;
        fsw::scene::Vec3 target;
        if (line[0] == 'M' && std::sscanf(line + 2, "%d %f %f %f", &t, &target.x, &target.y, &target.z) == 4 &&
            t >= 0 && t < 1000000) {
            if (size_t(t) >= gDevCursor.size()) gDevCursor.resize(size_t(t) + 1);
            gDevCursor[size_t(t)] = {true, target};
        }
        const int n = line[0] == 'S' ? std::sscanf(line + 2, "%d %d %x", &t, &ms, &seed) : 0;
        if (n >= 2 && t >= 0) {  // (the tests' compact form)
            if (size_t(t) >= gDevSteps.size()) gDevSteps.resize(size_t(t) + 1, 0);
            gDevSteps[size_t(t)] = ms;
            if (n == 3 && force) {  // (FSW_DEV_FORCESEEDS=1: the AI seed set to the run's after the tick)
                if (size_t(t) >= gDevSeeds.size()) gDevSeeds.resize(size_t(t) + 1, {false, 0u});
                gDevSeeds[size_t(t)] = {true, seed};
            }
        } else if (line[0] == 'T') tick = std::atoi(line + 2);
        else if (line[0] == 'R' && std::sscanf(line + 2, "%x %d %d", &seed, &draws, &first) == 3 && tick >= 0) {
            if (size_t(tick) >= gDevSteps.size()) gDevSteps.resize(size_t(tick) + 1, 0);
            gDevSteps[size_t(tick)] = first;
        }
    }
    std::fclose(f);
}

// dev only: FSW_DEV_THREATWATCH=I,J,... logs, after each tick and only when they change, the listed humans' position /
// idle posture and their trackers' contacts (as the reference rig's per-tick threat capture: "H i x y z idle n",
// "K i <target human> <rating> <flags> <direct LOS> <time left>", "A i <assigned target human>"); from the tick
// FSW_DEV_THREATWATCH_FULL the contacts' current / last known positions and "E i <feet> <head cache> hc <idle>"
void DevThreatWatch(fsw::game::MissionLevel& m) {
    static const std::vector<int> sel = [] {
        std::vector<int> v;
        if (const char* e = fsw::DevSwitch("FSW_DEV_THREATWATCH"))
            for (const char* p = e; *p;) {
                char* end = nullptr;
                const long i = std::strtol(p, &end, 10);
                if (end == p) break;
                v.push_back(int(i));
                p = *end ? end + 1 : end;
            }
        return v;
    }();
    if (sel.empty()) return;
    static std::vector<std::pair<std::string, std::string>> prev;
    std::vector<const fsw::game::CHuman*> humans;
    for (auto& o : m.sim.objects)
        if (auto* h = dynamic_cast<fsw::game::CHuman*>(o.get())) humans.push_back(h);
    auto index = [&](const fsw::game::CAISoldier* s) {
        for (size_t i = 0; i < humans.size(); ++i)
            if (s && humans[i]->aiSoldier == s) return int(i);
        return -1;
    };
    std::vector<std::pair<std::string, std::string>> now;
    static const int fullFrom = [] {
        const char* e = fsw::DevSwitch("FSW_DEV_THREATWATCH_FULL");
        return e ? std::atoi(e) : -1;
    }();
    const bool full = fullFrom >= 0 && gDevTick >= fullFrom;
    char b[512];
    for (int i : sel) {
        if (i < 0 || size_t(i) >= humans.size()) continue;
        const auto* h = humans[size_t(i)];
        const auto* s = h->aiSoldier;
        if (s) {
            std::string k;
            for (const auto& c : s->threatTracker.Contacts()) {
                const unsigned flags = (c.lost ? 1u : 0u) | (c.unselectable ? 2u : 0u) | (c.peeking ? 0x10u : 0u) |
                                       (c.shared ? 0x20u : 0u) | (c.hitReported ? 0x40u : 0u);
                if (full) std::snprintf(b, sizeof b, "%sK %d %d %.9g %08x %d %.9g %.4f %.4f %.4f %.4f %.4f %.4f",
                                        k.empty() ? "" : " | ", i, index(c.target), double(c.rating), flags,
                                        c.directLOS ? 1 : 0, double(c.timeLeft), double(c.current.x),
                                        double(c.current.y), double(c.current.z), double(c.lastKnown.x),
                                        double(c.lastKnown.y), double(c.lastKnown.z));
                else std::snprintf(b, sizeof b, "%sK %d %d %.9g %08x %d %.9g", k.empty() ? "" : " | ", i,
                                   index(c.target), double(c.rating), flags, c.directLOS ? 1 : 0, double(c.timeLeft));
                k += b;
            }
            std::snprintf(b, sizeof b, "K %d", i);
            if (!k.empty()) now.emplace_back(b, k);
            const auto* assigned = s->ActiveTeam() ? s->ActiveTeam()->threatPool.GetAssignedThreat(*s) : nullptr;
            std::snprintf(b, sizeof b, "A %d %d", i, assigned ? index(assigned->target) : -1);
            now.emplace_back(std::string(b, 3 + (i >= 10 ? 2 : 1)), b);
        }
        if (full) {
            const auto feet = s ? s->GetFeetPos() : h->lodPos;
            std::snprintf(b, sizeof b, "E %d %.4f %.4f %.4f %.4f %.4f %.4f hc %d", i, double(feet.x), double(feet.y),
                          double(feet.z), double(h->headCache.x), double(h->headCache.y), double(h->headCache.z),
                          h->headCacheIdle);
            now.emplace_back(std::string(b, 3 + (i >= 10 ? 2 : 1)), b);
        }
        std::snprintf(b, sizeof b, "H %d %.2f %.2f %.2f idle %d", i, double(h->lodPos.x), double(h->lodPos.y),
                      double(h->lodPos.z), h->GetIdlePosture());
        now.emplace_back(std::string(b, 3 + (i >= 10 ? 2 : 1)), b);
    }
    for (const auto& [k, v] : now) {
        auto it = std::find_if(prev.begin(), prev.end(), [&](const auto& p) { return p.first == k; });
        if (it == prev.end() || it->second != v) MMI::BootLog("tw: %d %s", gDevTick, v.c_str());
    }
    for (const auto& [k, v] : prev)
        if (std::none_of(now.begin(), now.end(), [&](const auto& p) { return p.first == k; }))
            MMI::BootLog("tw: %d gone %s", gDevTick, k.c_str());
    prev = std::move(now);
}

void DevTrace(fsw::game::MissionLevel& m) {
    if (gDevTraceFrom < 0 || gDevTick < gDevTraceFrom || gDevTick > gDevTraceTo) return;
    if ((gDevTick - gDevTraceFrom) % gDevTraceStep) return;
    const unsigned v = unsigned(MMI::BOLTVBlankCount);
    const fsw::game::CMovementCursor* c = fsw::game::CMovementCursor::Get();
    MMI::BootLog("trace: v=%u t=%d rand %08x camera %08x sky %08x", v, gDevTick,
                 CRandomManager::Get()->GetAIRand()->Seed(), CRandomManager::Get()->GetCameraRand()->Seed(),
                 CRandomManager::Get()->GetSkyRand()->Seed());
    // Same position, forward and up rows as the lesson capture, including idle cursor frames.
    const auto& view = fsw::game::CCameraManager::Get()->CurrentMatrix().m;
    MMI::BootLog("trace: v=%u t=%d view %.7f %.7f %.7f %.7f %.7f %.7f %.7f %.7f %.7f", v, gDevTick,
                 double(view[3][0]), double(view[3][1]), double(view[3][2]),
                 double(view[0][0]), double(view[0][1]), double(view[0][2]),
                 double(view[1][0]), double(view[1][1]), double(view[1][2]));
    // CMainCamera::PreUpdate samples the target nodes before the flyby and follow filters.
    const auto& mainCam = *fsw::game::CCameraManager::Get()->Main();
    MMI::BootLog("trace: v=%u t=%d follow %d viewed %d target %d point %.6f %.6f %.6f filtered %.6f %.6f %.6f "
                 "reference %d point %.6f %.6f %.6f filtered %.6f %.6f %.6f radius %.6f vertical %.6f", v, gDevTick,
                 mainCam.state, mainCam.viewed, mainCam.viewedTarget,
                 double(mainCam.viewPoint.x), double(mainCam.viewPoint.y), double(mainCam.viewPoint.z),
                 double(mainCam.viewFiltered.x), double(mainCam.viewFiltered.y), double(mainCam.viewFiltered.z),
                 mainCam.reference, double(mainCam.refPoint.x), double(mainCam.refPoint.y), double(mainCam.refPoint.z),
                 double(mainCam.refFiltered.x), double(mainCam.refFiltered.y), double(mainCam.refFiltered.z),
                 double(mainCam.radius), double(mainCam.vertExtra));
    MMI::BootLog("trace: v=%u t=%d orbit %.6f %.6f autolook %.6f of %.6f direct %d", v, gDevTick,
                 double(mainCam.azimuth), double(mainCam.inclination), double(mainCam.physics.azimuthOffset),
                 double(mainCam.info.autolook), int(mainCam.Direct()));
    MMI::BootLog("trace: v=%u t=%d cursor %.5f %.5f %.5f state %d type %d camera %.5f %.5f %.5f", v, gDevTick,
                 double(c->loc.pos.x), double(c->loc.pos.y), double(c->loc.pos.z), c->state, c->type,
                 double(c->camRow2.x), double(c->camRow2.y), double(c->camRow2.z));
    MMI::BootLog("trace: v=%u t=%d camera seed %08x", v, gDevTick,
                 unsigned(CRandomManager::Get()->GetCameraRand()->Seed()));
    for (const auto& p : fsw::game::CAIManager::Get()->Released())
        MMI::BootLog("trace: v=%u t=%d projectile %u item %d %.4f %.4f %.4f vel %.4f %.4f %.4f", v, gDevTick, p.id,
                     p.item, double(p.position.x), double(p.position.y), double(p.position.z), double(p.velocity.x),
                     double(p.velocity.y), double(p.velocity.z));
    int i = 0;
    for (auto& o : m.sim.objects) {
        auto* h = dynamic_cast<fsw::game::CHuman*>(o.get());
        if (!h) continue;
        if (!gDevTraceAllHumans && i >= 8) break;
        if (size_t(i) >= gDevTracePath.size()) gDevTracePath.resize(size_t(i) + 1);
        const auto* s = dynamic_cast<fsw::game::CSoldier*>(h);
        MMI::BootLog("trace: v=%u t=%d human %d %.5f %.5f %.5f facing %.5f waypoints %d", v, gDevTick, i,
                     double(h->lodPos.x), double(h->lodPos.y), double(h->lodPos.z), double(h->curAngle),
                     s ? int(s->path.size()) : 0);
        if (gDevTraceAllHumans)
            MMI::BootLog("trace: v=%u t=%d body %d %08x state %d", v, gDevTick, i,
                         s && s->aiSoldier ? unsigned(s->aiSoldier->name) : 0u, h->bodyState);
        if (s && s->aiSoldier && (i == 0 || i == 4)) {
            const auto* ai = s->aiSoldier;
            MMI::BootLog("trace: v=%u t=%d gesture %d %d %d %d %.6f", v, gDevTick, i,
                         int(ai->gestureState), ai->gestures.empty() ? -1 : ai->gestures.front(),
                         s->queue.empty() ? -1 : s->queue.front().trigger,
                         s->queue.empty() ? 0.0 : double(s->queue.front().time));
        }
        if (h->animHead && h->animHead->lipAnim >= 0)
            MMI::BootLog("trace: v=%u t=%d lip %d %d %.6f", v, gDevTick, i, h->animHead->LipRecordId(),
                         double(h->animHead->lipTime));
        if (s && !s->path.empty() && !gDevTracePath[size_t(i)]) {
            std::string pts;
            char b[64];
            for (const auto& w : s->path) {
                std::snprintf(b, sizeof b, " %.5f %.5f %.5f", double(w.pos.x), double(w.pos.y), double(w.pos.z));
                pts += b;
            }
            MMI::BootLog("trace: v=%u t=%d path %d %d%s", v, gDevTick, i, int(s->path.size()), pts.c_str());
        }
        gDevTracePath[size_t(i)] = s && !s->path.empty();
        ++i;
    }
    if (auto* se = CSoundEngine::Get(); se->IsSetUp())
        MMI::BootLog("trace: v=%u t=%d sound sources %zu active, 3D load %.4f", v, gDevTick, se->ActiveSources(),
                     double(se->GetSourceLoad()));
    // the vehicles' world positions (tools/pcsx2/vehicletrace.py writes the same from PCSX2)
    for (auto& o : m.sim.objects)
        if (auto* veh = dynamic_cast<fsw::game::CVehicle*>(o.get()); veh && veh->world && veh->node >= 0) {
            const auto& w = veh->world->World(veh->node);
            const char* name = InvertCRC(veh->world->NodeAt(veh->node).nameCrc);
            MMI::BootLog("trace: v=%u t=%d vehicle %s %.4f %.4f %.4f x %.4f %.4f engine %08x %s %.4f", v, gDevTick,
                         name ? name : "?", double(w.m[3][0]), double(w.m[3][1]), double(w.m[3][2]),
                         double(w.m[0][0]), double(w.m[0][2]), veh->DrivesCue(), veh->EngineSource() ? "on" : "off",
                         double(veh->SpeedParameter()));
        }
    {
        // the HUD's state and its viewed / selected soldiers as indices of the humans (-1 none)
        const fsw::game::CHUDCmd* hc = fsw::game::CHUDCmd::Get();
        auto index = [&](const fsw::game::CAISoldier* a) {
            int k = 0;
            for (auto& o : m.sim.objects) {
                auto* h = dynamic_cast<fsw::game::CHuman*>(o.get());
                if (!h) continue;
                if (a && static_cast<const fsw::game::CHuman*>(a->human) == h) return k;
                ++k;
            }
            return -1;
        };
        MMI::BootLog("trace: v=%u t=%d hud %s %08x %d %d team %d", v, gDevTick, hc->state ? hc->state->Name() : "-",
                     hc->flags, index(hc->viewed), index(hc->selected), hc->currTeam);
        const auto* guide = fsw::game::CHUDDPad::Get();
        MMI::BootLog("trace: v=%u t=%d dpad %d %d %.7f %.7f", v, gDevTick, guide->team,
                     guide->mode == 0 ? guide->selected : guide->selectedGrenade,
                     double(guide->tilt[0]), double(guide->tilt[1]));
        MMI::BootLog("trace: v=%u t=%d busy %d %.6f", v, gDevTick, hc->busyIndicator.Phase(),
                     double(hc->busyIndicator.Scale()));
    }
    {
        // the target cursor (state, yaw, pitch, the box's origin / direction / cosine)
        const fsw::game::CTargetCursor* tc = fsw::game::CTargetCursor::Get();
        if (tc->active)
            MMI::BootLog("trace: v=%u t=%d tcursor %d %.5f %.5f box %.5f %.5f %.5f dir %.5f %.5f %.5f cos %.7f", v,
                         gDevTick, tc->State(), double(tc->yaw), double(tc->pitch), double(tc->box.pos.x),
                         double(tc->box.pos.y), double(tc->box.pos.z), double(tc->box.dir.x), double(tc->box.dir.y),
                         double(tc->box.dir.z), double(tc->box.cosine));
        // the soldiers' fire sector cones and stop postures (the first eight humans)
        int k = 0;
        for (auto& o : m.sim.objects) {
            auto* h = dynamic_cast<fsw::game::CSoldier*>(o.get());
            if (!h) continue;
            if (k >= 8) break;
            const fsw::game::CAISoldier* s = h->aiSoldier;
            if (k == 0 && h->world && h->effectors[0] >= 0) {
                const fsw::scene::Vec3 n = h->world->World(h->effectors[0]).Translation();
                MMI::BootLog("trace: v=%u t=%d head %d %.5f %.5f %.5f cache %.5f %.5f %.5f %d", v, gDevTick, k,
                             double(n.x), double(n.y), double(n.z), double(h->headCache.x), double(h->headCache.y),
                             double(h->headCache.z), h->headCacheIdle);
            }
            if (s && s->coneOn)
                MMI::BootLog("trace: v=%u t=%d cone %d %.7f %.5f %.5f %.5f posture %d", v, gDevTick, k,
                             double(s->coneCos), double(s->coneDir.x), double(s->coneDir.y), double(s->coneDir.z),
                             h->GetIdlePosture());
            else if (s)  // the stop posture also before the cone (a soldier can kneel before his sector is set)
                MMI::BootLog("trace: v=%u t=%d posture %d %d", v, gDevTick, k, h->GetIdlePosture());
            ++k;
        }
    }
    for (const auto& a : fsw::game::CAIManager::Get()->Actions()) {
        if (auto* reaction = dynamic_cast<const fsw::game::CAISoldierSelfPreservationAction*>(a.get())) {
            MMI::BootLog("trace: v=%u t=%d reaction actor=%08x phase=%d delay=%.5f children=%zu",
                         v, gDevTick, reaction->actor.soldier->name, int(reaction->phase),
                         double(reaction->delay), reaction->subs.size());
            continue;
        }
        if (auto* order = dynamic_cast<const fsw::game::CAISoldierFireAction*>(a.get())) {
            if (order->subs.empty()) continue;
            const auto* fire = order->subs.front().get();
            const auto* point = dynamic_cast<const fsw::game::CAISoldierPointFireAction*>(fire);
            const char* kind = point ? "point" :
                dynamic_cast<const fsw::game::CAISoldierCoverFireAction*>(fire) ? "wall" : "corner";
            MMI::BootLog("trace: v=%u t=%d soldierfire step=%u %s flags=%x start=%u bits=%x cone=%.7f",
                         v, gDevTick, unsigned(order->step), kind, fire->flags, unsigned(fire->start),
                         point ? point->bits : 0u, point ? double(point->cone) : 0.0);
            continue;
        }
        if (auto* fa = dynamic_cast<const fsw::game::CAITeamFireAction*>(a.get()); fa && fa != gDevTraceAction) {
            gDevTraceAction = fa;
            MMI::BootLog("trace: v=%u t=%d fire %.5f %.5f %.5f box %.5f %.5f %.5f dir %.5f %.5f %.5f cos %.7f bits %08x",
                         v, gDevTick, double(fa->points[1].x), double(fa->points[1].y), double(fa->points[1].z),
                         double(fa->box.pos.x), double(fa->box.pos.y), double(fa->box.pos.z), double(fa->box.dir.x),
                         double(fa->box.dir.y), double(fa->box.dir.z), double(fa->cosine), fa->bits);
            continue;
        }
        if (auto* tu = dynamic_cast<const fsw::game::CAITeamTurnAction*>(a.get()); tu && tu != gDevTraceAction) {
            gDevTraceAction = tu;
            MMI::BootLog("trace: v=%u t=%d turn %.5f %.5f %.5f delays %.5f %.5f %.5f %.5f %.5f", v, gDevTick,
                         double(tu->dir.x), double(tu->dir.y), double(tu->dir.z), double(tu->delays[0]),
                         double(tu->delays[1]), double(tu->delays[2]), double(tu->delays[3]), double(tu->delays[4]));
            continue;
        }
        auto* f = dynamic_cast<const fsw::game::CAITeamMoveFormationAction*>(a.get());
        if (!f || f == gDevTraceAction) continue;
        gDevTraceAction = f;
        MMI::BootLog("trace: v=%u t=%d action %.5f %.5f %.5f", v, gDevTick, double(f->pos.x), double(f->pos.y),
                     double(f->pos.z));
    }
}
}  // namespace

void Init() {}

// Validate before leaving the shell. Restore seeds only after the new
// mission has consumed its normal setup draws, at the recording boundary.
bool QueueReplay(CLoadSaveFile file) {
    if (file.hasSave || !file.missionCRC) return false;
    CRandomManager seeds;
    CReplayManager reader;
    if (!reader.StartPlayback(file.replay, seeds)) return false;
    gPendingReplay = std::move(file);
    return true;
}

// PerMissionInit 0x16abe8 (playback) and 0x16ac7c (recording).
static bool StartMissionStream(std::string& error) {
    if (CSettings::Get()->saveType == 2) {
        if (gPendingReplay.missionCRC != CSettings::Get()->levelCRC ||
            !gReplay.StartPlayback(gPendingReplay.replay, *CRandomManager::Get())) {
            error = "Missing or invalid mission replay";
            return false;
        }
        if (gReplay.Multiplayer()) fsw::coop::BeginReplay();
        fsw::game::CInput::SetCapture(11, &gReplayDisplay);
        MMI::BootLog("Replay playback: duration %u ms", gReplay.EndTime());
    } else {
        gReplay.StartRecording(*CRandomManager::Get(), fsw::coop::Active() && fsw::coop::Hosting(),
                               fsw::game::CRagdoll::longFalls && !fsw::coop::Active());
    }
    gPendingReplay = {};
    return true;
}

bool Enter(const char* levelName, const char* lightmapPath) {
    gError.clear();
    LoadedLevel* L = CurrentLevel();
    if (!L) {
        gError = "no level loaded";
        return false;
    }
    gMission = std::make_unique<fsw::game::MissionLevel>();
    gMission->farPlane = g_PS2farPlane;
    gDevOrders.clear();
    // Keep the cycler's stop time across repeated losses, but start each order list at tick zero.
    const bool retry = fsw::cycle::retryOrders;
    fsw::cycle::retryOrders = false;
    fsw::cycle::previousAttemptTicks = retry ? fsw::cycle::previousAttemptTicks + gDevTick : 0;
    gDevTick = 0;
    if (const char* t = fsw::DevSwitch("FSW_DEV_RANDTRACE"); t && std::sscanf(t, "%d:%d", &gRandFrom, &gRandTo) == 2)
        ZeroRandomTrace = RandTrace;
    // '|' separates the lists of the run's missions. Without it FSW_DEV_ORDERS serves every mission, FSW_DEV_TEAMORDERS the first.
    static int missionOfRun = -1;
    if (!retry) ++missionOfRun;
    const auto ordersOfMission = [](const char* variable, bool everyMission) {
        const char* value = fsw::DevSwitch(variable);
        std::string_view list = value ? value : "";
        if (list.find('|') == list.npos) return std::string(everyMission || missionOfRun == 0 ? list : "");
        for (int i = 0; i < missionOfRun; ++i) {
            const auto bar = list.find('|');
            list = bar == list.npos ? std::string_view{} : list.substr(bar + 1);
        }
        return std::string(list.substr(0, list.find('|')));
    };
    if (const auto o = ordersOfMission("FSW_DEV_ORDERS", true); !o.empty() && !fsw::game::ParseDevOrders(o.c_str(), &gDevOrders))
        MMI::BootLog("FSW_DEV_ORDERS: malformed, ignored");
    gDevTeamOrders.clear();
    if (const auto o = ordersOfMission("FSW_DEV_TEAMORDERS", false); !o.empty() && !fsw::game::ParseDevTeamOrders(o.c_str(), &gDevTeamOrders))
        MMI::BootLog("FSW_DEV_TEAMORDERS: malformed, ignored");
    fsw::cycle::scriptedOrders = !gDevTeamOrders.empty();
#ifndef __vita__
    gDevPlayer = fsw::game::DevPlayer::Create(missionOfRun);
    if (gDevPlayer) fsw::cycle::scriptedOrders = true;
#endif
    LoadDevSteps();
    gDevCameras.clear();
    if (const char* o = fsw::DevSwitch("FSW_DEV_CAMERA"); o && *o && !ParseDevCameras(o, &gDevCameras))
        MMI::BootLog("FSW_DEV_CAMERA: malformed, ignored");
    gDevEffects.clear();
    if (const char* o = fsw::DevSwitch("FSW_DEV_EFFECTS"); o && *o && !fsw::effects::ParseDevEffects(o, &gDevEffects))
        MMI::BootLog("FSW_DEV_EFFECTS: malformed, ignored");
    gDevUnlock = false;
    if (const char* u = fsw::DevSwitch("FSW_DEV_UNLOCK"); u && *u == '1') gDevUnlock = true;
    gDevTraceFrom = gDevTraceTo = -1;
    gDevTraceStep = 1;
    gDevTracePath.clear();
    const char* allHumans = fsw::DevSwitch("FSW_DEV_TRACE_ALL_HUMANS");
    gDevTraceAllHumans = allHumans && *allHumans == '1';
    gDevTraceAction = nullptr;
    if (const char* t = fsw::DevSwitch("FSW_DEV_TRACE"); t && *t) {
        int a = -1, b = -1, st = 1;
        if (std::sscanf(t, "%d:%d:%d", &a, &b, &st) >= 2 && a >= 0 && b >= a && st > 0)
            gDevTraceFrom = a, gDevTraceTo = b, gDevTraceStep = st;
        else
            MMI::BootLog("FSW_DEV_TRACE: malformed, ignored");
    }
    // LoadGame 0x15c3e0 (inside PerMissionInit): ZeroTime::Start(0); the clock stays paused until Enter's Resume
    ZeroTime::Init();
    ZeroTime::Start(0);
    // The original restarts the program for every level, with the input on. Lesson 5 ends with it off, and only another
    // lesson turns it on again by itself: Chapter 1 behind it didn't.
    fsw::coop::ForEachView([] { fsw::game::CInput::SetEnable(true); });
    gCheckpointStart.clear();
    if (CSettings::Get()->saveType == 2) gCheckpointStart = std::move(gPendingReplay.replayStart);
    // PerMissionInit 0x16ac7c: a replay's header difficulty is the game's (CRulesManager +0x34); the behaviours'
    // Easy / Hard choice reads it, so set it before the world loads
    fsw::game::CRulesManager::SetLoadedDifficulty(CSettings::Get()->saveType == 2 ? int(gPendingReplay.difficulty) : -1);
    gSavesDisabledShown = false;
    if (!fsw::LoadMission(L->pak, levelName, true, gMission.get(), lightmapPath, StartMissionStream)) {
        gError = gMission->error;
        return false;
    }
    L->ReleaseImportData();
    gMission->world.Scene().ReserveNodes(2048);
#ifdef __vita__
    // MissionHandler::Enter still has the game clock paused here.
    fsw::scene::PreloadTextures(gMission->world.Scene(), [](fsw::render::TextureId id) {
        return fsw::render::Textures().uploadNow(id);
    });
#endif
    // the video camera (ZeroVideo::s_pVideo + 0xd0) the soldiers' LOD distances are measured from; the mission index
    // UpdateHuman reads (CUIMissionDataManager::GetMissionIndex(CSettings +0x1004))
    fsw::game::SetVideoCamera(&gMission->camera);
    fsw::game::SetMissionIndex(CUIMissionDataManager::Get()->GetMissionIndex(CSettings::Get()->levelCRC));
    fsw::game::CCameraManager* cm = fsw::game::CCameraManager::Get();
    const int viewed = cm->Main()->ViewedObject();
    MMI::BootLog("MissionHandler::Enter: %s: %zu scene objects, %zu game objects; camera %d on %s", levelName,
                 fsw::game::CSceneManager::Get()->Objects().size(), gMission->sim.objects.size(), cm->Viewed(),
                 viewed >= 0 && InvertCRC(gMission->world.NodeAt(viewed).nameCrc)
                     ? InvertCRC(gMission->world.NodeAt(viewed).nameCrc)
                     : "nothing");
    MMI::BootLog("MissionHandler::Enter: %zu scripts, %d script actions waiting",
                 fsw::script::CScriptManager::Get()->Scripts().size(), fsw::script::CScriptManager::Get()->ActionCount());
    CRandomManager* rm = CRandomManager::Get();
    MMI::BootLog("MissionHandler::Enter: AI random seed %08x, camera %08x, effects %08x", rm->GetAIRand()->Seed(),
                 rm->GetCameraRand()->Seed(), rm->GetEffectsRand()->Seed());
    if (const char* q = fsw::DevSwitch("FSW_DEV_NAMES")) {  // dev: names of CRCs
        for (const char* p = q; *p;) {
            char* e = nullptr;
            const unsigned long c = std::strtoul(p, &e, 16);
            if (e == p) break;
            MMI::BootLog("name %08lx %s", c, InvertCRC(uint32_t(c)) ? InvertCRC(uint32_t(c)) : "?");
            p = *e ? e + 1 : e;
        }
    }
    // PerMissionInit 0x16acc0
    for (const auto& object : gMission->sim.objects)
        if (auto* vehicle = dynamic_cast<fsw::game::CVehicle*>(object.get())) vehicle->InitLoaded();
    if (fsw::stereo::enabled)
        for (int team : {1, 2, 3})
            if (const auto* t = fsw::game::CAIManager::Get()->GetTeamFromUI(team))
                for (const auto* s : t->soldiers)
                    if (s->human) {
                        fsw::game::avatar::dress(*s->human);
                        if (CSettings::Get()->missionIndex >= 0) fsw::game::instructor::dress(*s->human);  // (a lesson)
                    }
    if (fsw::DevSwitch("FSW_DEV_HKBODIES")) {  // dev: the rigid bodies CreateHKFromObject made
        for (const auto& b : fsw::game::CHavokManager::Get()->Bodies()) {
            const fsw::scene::Vec3 t = b.matrix.Translation();
            std::string up;
            for (int p = gMission->world.NodeAt(b.node).parent; p >= 0; p = gMission->world.NodeAt(p).parent) {
                char x[12];
                std::snprintf(x, sizeof x, " %08x", gMission->world.NodeAt(p).nameCrc);
                up += x;
            }
            MMI::BootLog("hkbody%s | %08x %.3f %.3f %.3f shapes %zu ud %x", up.c_str(), gMission->world.NodeAt(b.node).nameCrc,
                         double(t.x), double(t.y), double(t.z), b.shapes.size(), b.userData);
        }
    }
    gPaused = false;
    gShutdown = false;
    gReplayStepMs = 0;
    gReplayLastStepMs = 0x21;
    gMenuClockSet = false;
    ControllerReconnectManager::Get()->SetSupressed(false);  // FUN_0016ccd0 after the load
    ZeroTime::Resume();
    return true;
}

// 0x1731e8
void Pause(bool on) {
    if (gPaused == on) return;
    gPaused = on;
    CSoundEngine* e = CSoundEngine::Get();
    if (on) {
        e->Pause(CSoundEngine::kMusic);
        e->Pause(CSoundEngine::kEffects);
        e->Pause(CSoundEngine::kSpeech);
        gReplay.Freeze();
        ZeroTime::Pause();
    } else {
        e->Resume(CSoundEngine::kMusic);
        e->Resume(CSoundEngine::kEffects);
        e->Resume(CSoundEngine::kSpeech);
        gReplay.Thaw();
        ZeroTime::Resume();
    }
    MMI::BootLog("MissionHandler::Pause(%d) at ZeroTime %u ms", on ? 1 : 0, ZeroTime::GetTimeMs());
}

bool IsPaused() { return gPaused; }
bool PlayingReplay() { return gReplay.Playing(); }
void JumpIntoReplay() { gReplayDisplay.jumpPending = gReplay.Playing(); }

void MarkCheckpointStart(const std::string& snapshot) { gCheckpointStart = snapshot; }
const std::string& ReplayStart() { return gCheckpointStart; }

// SetHeaderInfo 0x1a9088 and the replay-only branch of SaveReplay
// 0x1ab3d8. A recording from mission start has no checkpoint payload.
bool CaptureReplay(CLoadSaveFile& file, bool checkpoint) {
    // A host stream cannot reconstruct a second local pad or a guest viewpoint.
    if (checkpoint && (fsw::coop::Split() || fsw::coop::ContinuingSolo() ||
                       (fsw::coop::Active() && !gReplay.Multiplayer()))) return false;
    if (!gMission || !gReplay.Recording()) return false;
    const auto* profiles = CProfileManager::Get();
    const int index = profiles->GetCurrentProfileIdx();
    if (index < 0 || index >= profiles->GetProfileCount()) return false;
    const auto* settings = CSettings::Get();
    file = {};
    file.replayStart = gCheckpointStart;
    file.missionCRC = file.pakCRC = settings->levelCRC;
    if (settings->levelCRC == CSettings::s_TrainingCRC) file.trainingNo = settings->missionIndex;
    file.downloadableIndex = 0;
    std::snprintf(file.profile, sizeof file.profile, "%s", profiles->GetCurrentProfile());
    file.difficulty = uint32_t(fsw::game::CRulesManager::CurrentDifficulty());  // SetHeaderInfo: CRulesManager +0x34
    if (checkpoint) {
        // OnReport runs after RecordInput. Include this tick without freezing
        // the live recorder or changing the next step.
        auto copy = gReplay;
        copy.Freeze();
        file.replay = copy.Save(ZeroTime::GetTimeMs());
    } else file.replay = gReplay.Save(ZeroTime::GetTimeMs());
    return !file.replay.empty();
}

namespace {

// 0x1732c8
void ProcessCommon(bool viewerInputUpdated) {
    bool playing = gReplay.Playing() && !ZeroTime::IsPaused();
    if (playing) {
        using Result = CReplayManager::Result;
        const auto time = ZeroTime::GetTimeMs();
        uint32_t elapsed = 0;
        const bool jump = gReplayDisplay.jumpPending;
        const bool multiplayer = gReplay.Multiplayer();
        auto result = Result::End;
        if (!jump) {
            if (multiplayer && time < gReplay.EndTime() && !fsw::coop::AdvanceReplay(time, gReplay))
                result = Result::Invalid;
            else result = gReplay.ReadFrame(time, *CRandomManager::Get(), &elapsed);
        }
        if (multiplayer && (result != Result::Frame || !gReplay.Multiplayer())) fsw::coop::EndReplay();
        if (result != Result::Frame) {
            if (result == Result::End && (jump || time == gReplay.EndTime()) && gReplay.ContinueRecording()) {
                MMI::BootLog(jump ? "Replay jump-in at %u ms" : "Replay playback: complete at %u ms", time);
                // ProcessCommon 0x1732c8 after a jump-in: on a profile that has not unlocked the chapter, or at
                // another difficulty than the profile's, the save points go (CSavePointManager::DisableSavePoints)
                const auto* profiles = CProfileManager::Get();
                const int idx = profiles->GetCurrentProfileIdx();
                const int profileDifficulty =
                    idx >= 0 && idx < profiles->GetProfileCount() ? profiles->GetCurrentDifficulty() : 0;
                if (jump && !gSavesDisabledShown && !fsw::coop::Cooperative() &&
                    (!ChapterCRCUnlocked(CSettings::Get()->levelCRC) ||
                     int(fsw::game::CRulesManager::CurrentDifficulty()) != profileDifficulty)) {
                    gSavesDisabledShown = true;
                    fsw::script::DisableSavePoints();
                    UIMessageBox(0, CalcStrCRC("menu.warnings.general.SavesDisabled"), 1);
                    MMI::BootLog("Replay jump-in: save points disabled (chapter locked or other difficulty)");
                }
            } else {
                // UpdatePlayback already advanced time before testing sync.
                // Abort leaves UpdateSinglePlayer to run in the same tick.
                if (elapsed) ZeroTime::Update(elapsed);
                MMI::BootLog("Replay playback: invalid or out of sync at %u ms", ZeroTime::GetTimeMs());
                gReplay.Abort();
            }
            gReplayDisplay.Detach();
            CSettings::Get()->saveType = 0;
            playing = false;
        }
    }
    if (fsw::coop::Active()) ZeroTime::Update(66);
    else if (playing) ZeroTime::Update(gReplay.Step());
    else ZeroTime::Update();
    // UpdateRecord 0x197a78 replaces the first measured step after
    // FreezeEnd with the step saved at the blocking menu boundary.
    if (const auto resumed = gReplay.ResumeStep()) {
        ZeroTime::SetTimeMs(ZeroTime::GetTimeMs() - ZeroTime::GetStepMs());
        ZeroTime::Update(resumed);
    }
    gReplayStepMs = ZeroTime::GetStepMs();
    const bool record = !ZeroTime::IsPaused() && gReplay.Recording() &&
                        gReplay.UpdateRecord(gReplayStepMs, ZeroTime::GetTimeMs(), *CRandomManager::Get());
    const float step = ZeroTime::GetStep();
    if (!viewerInputUpdated) Input::Update();
    // (IFace::Process: the debug interface)
    // CInput::Update: the devices' messages; device 5's go to its captor (CHUDCmd in the game, nothing under a menu)
    if (playing) {
        auto* map = fsw::game::CInputMapManager::Get();
        const auto& pad = gReplay.PlaybackInput();
        map->UpdateFrom(pad.axes.data(), pad.buttons.data(), step);
    } else {
        fsw::game::CInput::Update(step);
        fsw::game::kbm::CameraTick(ZeroTime::IsPaused() ? 0.0f : step);
    }
    uint32_t rifle = fsw::game::rifle::take();
    uint64_t point = fsw::game::point::take();
    if (playing) rifle = gReplay.PlaybackInput().rifle, point = gReplay.PlaybackInput().point;
    if (!ZeroTime::IsPaused()) {
        const bool enabled = playing || fsw::game::CInput::GetEnable();
        fsw::game::rifle::submit(enabled ? rifle : 0);
        fsw::game::point::submit(enabled ? point : 0);
    }
    if (record && fsw::game::CInput::GetEnable()) {
        const auto* settings = CSettings::Get();
        const auto* map = fsw::game::CInputMapManager::Get();
        auto input = map->RecordingSnapshot(gReplay.PlaybackInput());
        input.rifle = rifle;
        input.point = point;
        gReplay.RecordInput(input, settings->cameraH, settings->cameraV);
    }
    // Network turns are consumed in Tick before advancing the simulation.
    { fsw::profile::Scope timer(fsw::profile::Audio); CSoundEngine::Get()->Update(step); }
    CInteractiveMusic::Get()->Update(step);
}

// 0x173980: the simulation half (the drawing half is Render). The simulation runs only while ZeroTime is not paused.
void ProcessGame(fsw::MapZoom* loading) {
    fsw::game::MissionLevel& m = *gMission;
    if (!ZeroTime::IsPaused()) {
        // CReplayManager::BeginFrame
        float step = ZeroTime::GetStep();
        float dt = float(double(gReplayLastStepMs) / 1000.0);
        // (the run's CReplayManager +0x130 is the replay's step: ZeroTime's step of the tick before; the camera's
        // ZeroTime step of this tick is the next record's: its steadycam draws match PCSX2's tick by tick only so)
        if (size_t(gDevTick + 1) < gDevSteps.size() && gDevSteps[size_t(gDevTick + 1)] > 0)
            step = dt = float(double(gDevSteps[size_t(gDevTick + 1)]) / 1000.0);
        if (size_t(gDevTick + 2) < gDevSteps.size() && gDevSteps[size_t(gDevTick + 2)] > 0)
            step = float(double(gDevSteps[size_t(gDevTick + 2)]) / 1000.0);
        if (gDevTick >= 0 && size_t(gDevTick) < gDevSeeds.size() && gDevSeeds[size_t(gDevTick)].first)
            CRandomManager::Get()->GetAIRand()->SetSeed(gDevSeeds[size_t(gDevTick)].second);
#ifndef __vita__
        // GXM displays whole ticks. No Vita consumer interpolates the previous locals or poses.
        fsw::game::SaveTickState(m);
#endif
        m.renderStep = dt;  // (ProcessGame passes the same step to CSceneManager::RenderAll)
        { fsw::profile::Scope timer(fsw::profile::Script); fsw::script::CScriptManager::Get()->Update(dt); }
        auto* cameras = fsw::game::CCameraManager::Get();
        if (coop::Split() && !MenuManager()->IsActive()) {
            auto* main = cameras->Main();
            if (!ShowBothViews()) {
                primaryAim.suspended = true;
            } else if (primaryAim.suspended) {
                if (primaryAim.target >= 0 && primaryAim.target == main->ViewedObject()) {
                    main->azimuth = primaryAim.azimuth;
                    main->inclination = primaryAim.inclination;
                    main->azimuthVel = main->inclVel = 0;
                }
                primaryAim.suspended = false;
            } else if (!fsw::game::CHUDCmd::Get()->gpsShown) {
                primaryAim = {main->ViewedObject(), main->azimuth, main->inclination, false};
            }
        }
        if (!gDevCameras.empty()) {
            const DevCamera* use = nullptr;
            for (const auto& c : gDevCameras)
                if (c.tick <= gDevTick) use = &c;
            if (use) {
                cameras->SetEventCam(use->pos, use->lookAt);
                cameras->SetActiveCamera(fsw::game::kCamEvent);
            }
        }
        FSW_VITA_TICK(Cameras, cameras->SimUpdate(step));
        const fsw::scene::Mat4* secondView = nullptr;
        // VisUpdate 0x2327c0 uses the displayed rotation. Sample it even on skipped draws.
        auto listener = cameras->VisualMatrix();
        if (ShowBothViews()) {
            coop::PlayerScope bravo(coop::Player::Two);
            auto* camera = fsw::game::CCameraManager::Get();
            camera->SimUpdate(step);
            secondView = &camera->CurrentMatrix();
            for (int i = 0; i < 3; ++i)
                listener.m[3][i] = (listener.m[3][i] + secondView->m[3][i]) * .5f;
        }
        CSoundEngine::Get()->SetListener(listener);
        fsw::game::CAIVOManager::Get()->ProcessMessages();
        if (gReplay.Playing()) gReplayDisplay.Update();
        // MapZoom::Display uses the replay clock in solo play (0x173980).
        // Display exits on entry to stage 22, one tick after stage 21 wraps.
        const bool mapZoomActive = loading && loading->BlocksPause();
        if (loading) {
            if (loading->HoldingMap()) loading->SetDoneLoading();
            loading->Advance(fsw::coop::Active() ? step : dt);
        }
#ifndef __vita__
        if (gDevPlayer) gDevPlayer->Tick(gDevTick, step, &gDevTeamOrders);
#endif
        if (!gDevOrders.empty()) fsw::game::ApplyDevOrders(m.sim, gDevOrders, gDevTick);
        if (!gDevTeamOrders.empty()) fsw::game::ApplyDevTeamOrders(gDevTeamOrders, gDevTick);
        FSW_VITA_TICK(Cellmap, fsw::game::CAICellmap::Get()->UpdateDirtyCells());  // ProcessGame: CAICellmap::Update 0x281208 before the AI
        { fsw::profile::Scope timer(fsw::profile::Decisions); fsw::game::CAIManager::Get()->Update(dt); }  // 0x299ed0
        fsw::game::CRulesManager::Get()->AdvanceRoundClock(dt);  // 0x19c8c8, after AI and before HUD
        if (!gDevEffects.empty())
            fsw::effects::ApplyDevEffects(gDevEffects, gDevTick, fsw::game::CCameraManager::Get()->CurrentMatrix());
        if (gDevUnlock) fsw::script::CScriptManager::Get()->locksOn = false;
        ++gDevTick;
#ifdef __vita__
        std::optional<fsw::vita::parts::Timer> part(std::in_place, fsw::vita::parts::HudCinematic);
#endif
        coop::ForEachView([&] { fsw::game::CHUDCmd::Get()->Update(dt); });
        // (CSubtitleManager::Update: the subtitles are off by default)
        fsw::game::CCinematicManager::Get()->Update(dt);
#ifdef __vita__
        part.reset();
#endif
        fsw::effects::StartParkedVehicleParticles();  // CHavokManager::Update, before CPhysicalWorld::Evolve
        // GameSimWorld::PhysicsUpdate 0x16a5a0 -> CPhysicalWorld::Evolve 0x30fa70 steps characters
        // before updating particles with the camera manager's current camera (vtable +0x7c).
        // (dev only: the original's effects seeds and steps of a traced run)
        const float pdt = gDevEffects.empty() ? dt : fsw::effects::ApplyDevSeeds(gDevTick - 1, dt);
        FSW_VITA_TICK(Havok, fsw::game::CHavokManager::Get()->AdvanceWorld(pdt * fsw::game::CPhysicsManager::TimeScale()));
        if (0.0001f < pdt) {
            const float physicsStep = pdt * fsw::game::CPhysicsManager::TimeScale();
            FSW_VITA_TICK(Objects, for (auto& o : m.sim.objects) o->Update(physicsStep));
            m.poses.Start(m.sim.objects.Animated());
            fsw::game::CPropManager::Get()->UpdateDroppedWeapons(m.world, physicsStep);
            // the casualty ragdolls' cosmetic steps the soldiers' updates asked for, then their published poses
            FSW_VITA_TICK(Ragdolls, fsw::game::UpdateCosmeticRagdolls(m.sim.objects.Humans(), physicsStep,
                                                                       gReplay.LongFalls()));
            FSW_VITA_TICK(Particles,
                fsw::game::EvolveParticleGroups(physicsStep);  // CPhysicalWorld::Evolve's particle groups (window shards)
                fsw::effects::ParticleManager::Get()->Update(physicsStep,
                                                             fsw::game::CCameraManager::Get()->CurrentMatrix()));
            m.poses.Finish();
        }
        // CSpecialAssetManager::Update 0x1a0df8, (CBulletManager::Update: later task), CEffectsManager::Update (with
        // the replayed step too)
#ifdef __vita__
        part.emplace(fsw::vita::parts::Assets);
#endif
        fsw::game::CSpecialAssetManager::Get()->Update(gDevEffects.empty() ? dt : pdt);
        fsw::effects::EffectsManager::Get()->Update(gDevEffects.empty() ? dt : pdt, cameras->CurrentMatrix(),
                                                   secondView);
#ifdef __vita__
        part.reset();
#endif
        fsw::effects::TraceDevEffects(gDevTick - 1);
        if (0.0001f < pdt) FSW_VITA_TICK(PropAnimations, fsw::game::CPropManager::Get()->UpdateAnimations(pdt));
        // GameFeature::SimulateAll in key order: 0x1092 CMovementCursor::Update (FUN_00205ac0),
        // 0x1097 CUIMessageManager::DispatchMessages, 0x1099 CUIInputManagerImp::Update (Start: the pause menu)
#ifdef __vita__
        part.emplace(fsw::vita::parts::Cursor);
#endif
        int outputWidth = 0, outputHeight = 0;
        ui::kbm::OutputSize(&outputWidth, &outputHeight);
        if (ShowBothViews()) {
            const auto view = fsw::render::SplitViewport(outputWidth, outputHeight, coop::layout, false);
            const auto other = fsw::render::SplitViewport(outputWidth, outputHeight, coop::layout, true);
            outputWidth = view.width;
            outputHeight = view.height;
            coop::PlayerScope bravo(coop::Player::Two);
            fsw::game::CMovementCursor::Get()->Update(dt, m.secondCamera, other.width, other.height);
        }
        auto* cursor = fsw::game::CMovementCursor::Get();
        cursor->Update(dt, m.camera, outputWidth, outputHeight);
        if (cursor->state && size_t(gDevTick) < gDevCursor.size() && gDevCursor[size_t(gDevTick)].first) {
            cursor->AttemptMoveTo(gDevCursor[size_t(gDevTick)].second);
            cursor->DetermineCursorType();
        }
        UIInputManager()->Update(dt, mapZoomActive);
        DevTrace(m);
        DevThreatWatch(m);
        fsw::game::UpdateHUDFlash(dt);
#ifdef __vita__
        part.emplace(fsw::vita::parts::Flags);
#endif
        // 0x173e1c passes a fixed step even when the replay step varies.
        m.sim.flags.Update(m.world, (1.f / 30.f) * fsw::game::CPhysicsManager::TimeScale());
#ifdef __vita__
        part.emplace(fsw::vita::parts::Designators);
#endif
        const bool both = ShowBothViews();
        coop::ForEachView([&] {
            if (coop::Split() && coop::Index() && !both) return;
            const auto& camera = coop::Split() && coop::Index() ? m.secondCamera : m.camera;
            // DrawInterfaces' CUICompass::Render decides the objective in view and sets the compass / objective boxes
            // after this frame's HUD update; the port does that half here (the drawing half in Render)
            if (!MenuManager()->IsActive())
                fsw::game::CUICompass::Get()->Update(fsw::game::CCameraManager::Get()->CurrentMatrix(), camera.halfW,
                                                     camera.halfH);
            // CHUDDesignatorManager::Submit's logic half (CHUDDesignator::PerFrameUpdate with the video camera)
            if (!MenuManager()->IsActive()) {
                fsw::game::DesignatorView v;
                v.world = fsw::game::CCameraManager::Get()->CurrentMatrix();
                const float cot = fsw::scene::det::Cos(camera.fov * 0.5f) / fsw::scene::det::Sin(camera.fov * 0.5f);
                v.projSide = cot * camera.zoom;
                v.projUp = v.projSide * 1.3333334f;
                // (the HUD's 2D space keeps CreateViewport's 1.1 / 1.07; the picture's own scales come from the Field
                // of view option: the markers stay on their soldiers)
                v.projSide *= camera.viewZoomX / 1.1f;
                v.projUp *= camera.viewZoomY / 1.07f;
                if (0 < outputWidth && 0 < outputHeight)
                    v.hExtend = fsw::render::ComputeFrameLayout(outputWidth, outputHeight).hExtend;
                fsw::game::CHUDDesignatorManager::Get()->PerFrameUpdate(v);
                // dev: FSW_TRACE_DESIGNATORS=<VBlank> logs the designators then (tools: compare with the PCSX2 manager)
                static const long traceAt = [] {
                    const char* e = std::getenv("FSW_TRACE_DESIGNATORS");
                    return e && *e ? std::atol(e) : -1L;
                }();
                if (0 <= traceAt && long(MMI::BOLTVBlankCount) == traceAt) {
                    fsw::game::CHUDDesignatorManager* dm = fsw::game::CHUDDesignatorManager::Get();
                    for (int i = 0; i < dm->Count(); ++i) {
                        const fsw::game::CHUDDesignator& d = dm->At(i);
                        MMI::BootLog("trace: v=%u designator %d x %d y %d col %08x arrow %08x dir %d text %08x anim %x "
                                     "team %d status %x", unsigned(MMI::BOLTVBlankCount), i, d.x, d.y, d.colour,
                                     d.arrowColour, d.dir, d.text, d.anim, int(d.team), d.status);
                        if (d.soldier && d.soldier->human)
                            MMI::BootLog("trace: designator %d lod %.3f %.3f %.3f cur %.3f %.3f %.3f body %d", i,
                                         double(d.soldier->human->lodPos.x), double(d.soldier->human->lodPos.y),
                                         double(d.soldier->human->lodPos.z), double(d.soldier->human->curPos.x),
                                         double(d.soldier->human->curPos.y), double(d.soldier->human->curPos.z),
                                         d.soldier->human->bodyState);
                    }
                }
            }
        });
#ifdef __vita__
        part.reset();
#endif
        fsw::script::CScript::UpdateText(dt);
        fsw::script::CScript::UpdateFade(dt);
        fsw::script::CScript::UpdateBorders(dt);
        std::erase_if(m.sim.ambient, [dt](auto& sound) { return !sound.Update(dt, ZeroTime::GetTime()); });
        // CReplayManager::EndFrame: +0x130 = +0x12c
        gReplayLastStepMs = gReplayStepMs;
    }
    MenuManager()->processGameOnce = false;
    // ProcessGame 0x17429c, once even if a script stops the cue later.
    if (!m.sim.musicStarted && ZeroTime::GetTime() > 5.0f) {
        CInteractiveMusic::Get()->Play(0);
        MMI::BootLog("world audio: %u ms, %zu ambient sources, music %08x, intensity %d",
                     ZeroTime::GetTimeMs(), m.sim.ambient.size(), m.data.musicCue, CSoundEngine::Get()->Variable(0));
        m.sim.musicStarted = true;
    }
}

// 0x1734c8 (false, false): the menus over the game
void ProcessMenu() {
    // the menu step: ZeroTime::GetSysClock since the last call, 1..33 ms
    const uint32_t clock = ZeroTime::GetSysClock();
    if (!gMenuClockSet) {
        gMenuClock = clock;
        gMenuClockSet = true;
    }
    const int ms = std::clamp(int(clock - gMenuClock), 1, 0x21);
    gMenuClock = clock;
    // a menu stack that does not block yet blocks now (single player)
    if (!fsw::coop::Cooperative() && MenuManager()->GetMenuCount() != 0 && !MenuManager()->IsBlocking())
        MenuManager()->SetFlags(3);
    ui::AdvanceClock(uint32_t(ms));
    UIInputManager()->Update(float(ms) * 0.001f);  // CUIInputManagerImp::ShellProcess
    if (RebootPending()) return;
    // (CUIMessage::Update)
    MenuManager()->ShellUpdate(uint32_t(ms));
    // the drawing (BeginScene, CUIMenuManagerImplement::ShellProcess(camera), ControllerReconnectManager::Render,
    // EndScene): Render
    ControllerReconnectManager::Get()->Update(float(ms) * 0.001f);
}

}  // namespace

void Tick(fsw::MapZoom* loading) {
    if (!gMission) return;
    if (fsw::coop::Active()) {
        const auto result = fsw::coop::Advance(ZeroTime::GetTimeMs(), CRandomManager::Get()->HashState(), &gReplay);
        if (result == fsw::coop::Frame::PartnerWait) {
            // 0x172d80 still processes the menu while frame lock holds.
            UpdatePartnerWait(true, ZeroTime::GetSysClock(), fsw::script::CScript::IsMoviePlaying() ? 11 : 15 + 11);
            Input::Update();
            ProcessMenu();
            return;
        }
        if (result == fsw::coop::Frame::Advance) UpdatePartnerWait(false, 0);
        if (result == fsw::coop::Frame::MovieTimeout) return OnlinePartnerLeft(true);
        if (result == fsw::coop::Frame::PartnerLeft) return OnlinePartnerLeft();
        if (result == fsw::coop::Frame::End) return ExitOnlineMission();
        if (result == fsw::coop::Frame::Wait) return;
    }
    const bool viewing = gReplay.Playing();
    if (viewing) {
        Input::Update();
        fsw::game::CInputMapManager::Get()->UpdateReplay(ZeroTime::GetStep());
        if (gReplayDisplay.Frozen() && !MenuManager()->IsActive()) {
            if (!gPaused) return;
            gReplayDisplay.Thaw();
        }
    }
    // UpdateFrame 0x197808 and ShouldRender 0x1974e0 group recorded
    // simulation steps into one display interval. Never scale a step.
    const int frames = viewing && !MenuManager()->IsActive() ? gReplayDisplay.Speed() : 1;
    for (int i = 0; i < frames; ++i) {
        // A pending replay movie pauses the clock if already set at entry.
        if (MenuManager()->IsBlocking() || fsw::script::CScript::IsFakeMovie()) Pause(true);
        else if (gPaused) Pause(false);
        // (CNetManager::FrameLock_Begin: single player always goes on)
        FSW_VITA_TICK(Common, ProcessCommon(viewing));
        // Process 0x172d80 checks again after ProcessGame. Complete a
        // replay movie before consuming another recorded frame, even at 5x.
        if (!MenuManager()->IsBlocking() && !fsw::script::CScript::IsFakeMovie()) ProcessGame(loading);
        if (fsw::script::CScript::IsFakeMovie()) fsw::script::CScript::MovieDone();
        if (!gReplay.Playing() || gReplayDisplay.Frozen() || MenuManager()->IsActive() ||
            gShutdown || RebootPending()) break;
    }
    if (MenuManager()->IsActive()) {
        // the frame the pause menu opened in: ProcessGame once more (ZeroTime pauses at the next Process)
        if (MenuManager()->processGameOnce) ProcessGame(loading);
        ProcessMenu();
    } else {
        ControllerReconnectManager::Get()->Update(ZeroTime::GetStep());  // (Render draws it)
    }
    // (CUIErrorHandler::Poll, CUILiveManager: online only; ProcessSavepoints: the save task)
}

void Render(const fsw::MapZoom* loading) {
    fsw::game::MissionLevel& m = *gMission;
    const bool both = ShowBothViews();
    int w = 0, h = 0;
    ui::kbm::OutputSize(&w, &h);
    if (w <= 0 || h <= 0) w = int(fsw::render::kFrameWidth), h = int(fsw::render::kFrameHeight);
    fsw::render::Display& d = fsw::render::GetDisplay();
    const bool draw = MMI::WillPresent();
#ifdef __vita__
    // A full-screen movie (Chapter 1's intro, the finale) hides the paused 3D view the original draws behind it:
    // only its upkeep runs (as on an undrawn tick), so the movie's frames do not wait for the world's GPU time.
    const bool scene = draw && !TakeFullScreenVideo();
#else
    const bool scene = draw;
#endif
#ifdef __vita__
    if (fsw::vita::perf::detailed) {
        fsw::vita::parts::drawing = draw;
        ++fsw::vita::parts::renders[draw];
    }
#endif
    if (draw) d.BeginFrame();
    auto renderView = [&](bool second) {
        auto& camera = second ? m.secondCamera : m.camera;
        { FSW_VITA_PART(Camera); fsw::game::CCameraManager::Get()->VisUpdate(&camera); }
        const auto view = both ? fsw::render::SplitViewport(w, h, coop::layout, second)
                               : fsw::render::Viewport{0, 0, w, h};
        fsw::scene::RenderStats st;
        // The original renders the game inside ProcessGame; with a menu up (or MenuManager +4) it skips the HUD
        // (DrawInterfaces, the GPS, subtitles: the HUD task) and ends that frame with XBVideo::TakeSnapshot, which the
        // menus, drawn after it, show darkened (CUIMenu::Render). Under a blocking menu ProcessGame no longer runs and the
        // snapshot stays; the paused game's state does not change, so the port draws the scene again for the same picture.
        const auto layout = fsw::render::ComputeFrameLayout(view.width, view.height);
#ifdef __vita__
        // Every view goes to the world builder. Small ones used to stay here, on all lanes; since the builder makes its
        // own items and leaves out what is hidden, it has time for them, and this thread keeps 10 to 20 ms per tick.
        // [vita] defer_from: the visible objects from which a view goes there, unless the tick is late.
        m.world.Scene().deferWorldFrom = -1;
        if (draw && !both && fsw::vita::parts::deferWorld)
            m.world.Scene().deferWorldFrom =
                fsw::vita::lateFrame(fsw::vita::lagUs(), MMI::VBlankRate()) ? 0 : fsw::vita::parts::deferFrom;
#endif
        if (fsw::stereo::enabled && draw) {
            using namespace fsw;
            auto* hud = game::CHUDCmd::Get();
            stereo::anchor = {};
            xr::currentTeam = hud->GetCurrTeam();
            xr::charlie = coop::CanCommand(3) && game::CAIManager::Get()->GetTeamFromUI(3);
            xr::magnification=1;
            const bool gps = hud->State() == &game::CHUDGPSState::s_Instance;
            if (!both && scene && (!loading || (loading->DoneZooming() && !loading->BlocksPause())) &&
                !game::CCinematicManager::Get()->ControlsCamera() && !MenuManager()->IsActive() && !script::CScript::BordersVisible() &&
                (game::CCameraManager::Get()->Active() == game::kCamMain || gps || game::CCameraManager::Get()->GPSFlyin()) &&
                hud->viewed && hud->viewed->human) {
                static float eyes=1;
                if (!gps) xr::magnification=eyes=xr::ownZoom(eyes,game::CCameraManager::Get()->Main()->GetZoom());
                if (fsw::DevSwitch("FSW_DEV_XR_LOG")) {
                    static float last=1;
                    if (xr::magnification!=last) {
                        last=xr::magnification;
                        std::fprintf(stderr,"XR camera zoom %.3f hand %d\n",last,xr::scopeHand);
                    }
                }
                game::avatar::place(*hud->viewed->human, camera.local, m.world.Scene().Number(), d.shownSerial() + 1);
                game::instructor::update();
            }
        }
        fsw::game::DrawMission(m, d.list(), layout, &st, scene);
        if (!scene) return;
        d.list().setMarkerCamera(m.world.Scene().ListCamera(d.list()));
        if (fsw::stereo::immersive())
            fsw::game::avatar::self(*fsw::game::CHUDCmd::Get()->viewed->human,d.list()), fsw::game::instructor::draw(d.list());
#ifdef __vita__
        if (fsw::vita::perf::detailed) {
            fsw::vita::parts::triangles += st.triangles;
            fsw::vita::parts::visible += st.visibleObjects;
            fsw::vita::parts::objects += st.objects;
        }
#endif
        FSW_VITA_PART(Hud);
        fsw::game::CTrainingManager::Get()->SubmitArrows(m.world, d.list(), &st);
        // DrawInterfaces 0x30b050 (no menu up): CHUDCmd::Submit / the cursors (their tasks), the camera-relative pass
        // (FUN_0030af30: the training icons and CHUDCmd::SubmitCameraRelative's widgets), CUICompass (not yet)
        // CHUDGPSManager::Submit (no menu up): the GPS in a soldier's hand
        // DrawInterfaces 0x30b050 skips its passes while the cinematic borders are visible.
        if (!MenuManager()->IsActive() && !fsw::script::CScript::BordersVisible()) {
            fsw::game::CObjectiveManager::Get()->SubmitIndicators(m.world, d.list(), &st);
            fsw::game::CTrainingManager::Get()->Cursor().Submit(m.world, d.list(), &st);
            fsw::game::CMovementCursor::Get()->Submit(d.list(), &st);
            fsw::game::CTargetCursor::Get()->Submit(m.world, d.list(), &st);
            fsw::game::CHUDCmd::Get()->grenade.Submit(m.world, d.list(), &st);
            fsw::game::CHUDGPSManager::Get()->Submit(d.list());
            using namespace fsw;
            if (stereo::immersive()) {
                auto* cursor = game::CMovementCursor::Get();
                if (xr::options.classic) {
                    render::DisplayList panel;
                    cursor->SubmitCameraRelative(panel);
                    game::SubmitHUD(panel);
                    game::spatial::read(d.list(),panel);
                } else {
                    // What is there (a corner, cover, a man down) stands over the place; the empty frame would only darken it.
                    game::spatial::Symbol what;
                    cursor->SubmitCameraRelative(what.icon,false);
                    if (what.any()) {
                        const render::PointedScope pointed(d.list(),cursor->FollowsHand());
                        what.over(d.list(),cursor->loc.pos);
                    }
                    game::SubmitHUD(d.list());
                }
                game::SubmitHeadset(d.list());
            } else {
                game::CMovementCursor::Get()->SubmitCameraRelative(d.list());
                game::SubmitHUD(d.list());
            }
        }
    };
    if (draw && both) d.list().beginSplit(coop::layout);
    renderView(false);
    if (both) {
        if (draw) d.list().secondView();
        coop::PlayerScope bravo(coop::Player::Two);
        renderView(true);
        if (draw) d.list().endSplit();  // Shared subtitles, fades and script text use the whole display.
    }
    if (!draw) {
        if (MenuManager()->IsActive()) {
            g_PauseBackground = 1;
            MenuManager()->ShellProcess();
        }
        return;
    }
    const auto layout = fsw::render::ComputeFrameLayout(w, h);
#ifdef __vita__
    fsw::vita::parts::Timer overlay(fsw::vita::parts::Overlay);
#endif
    if (!MenuManager()->IsActive()) {
        fsw::render::DisplayList messages;
        auto& target = fsw::stereo::immersive() ? messages : d.list();
        fsw::game::HUDSubtitles.Submit({&target});
        ui::SetDrawList(&target);
        ui::live::RenderIndicator();  // after the subtitles (ProcessGame 0x1732c8)
        ui::SetDrawList(nullptr);
        if (fsw::stereo::immersive()) fsw::game::spatial::read(d.list(),messages);
    }
    fsw::script::CScript::RenderBorders(d.list(), layout);
    fsw::script::CScript::RenderFade(d.list(), layout);
    if (!MenuManager()->IsActive()) {
        fsw::render::DisplayList messages;
        auto& target = fsw::stereo::immersive() ? messages : d.list();
        fsw::script::CScript::RenderText(target);
        if (gReplay.Playing()) fsw::game::SubmitReplay({&target}, ZeroTime::GetTimeMs(), gReplay.EndTime(),
                                gReplayDisplay.ShowPause(), gReplayDisplay.Speed() > 1);
        if (fsw::stereo::immersive()) fsw::game::spatial::read(d.list(),messages);
    }
    if (MenuManager()->IsActive()) {
        if (g_PauseBackground == 0) g_PauseBackground = 1;  // XBVideo::TakeSnapshot
        ui::SetDrawList(&d.list());
        MenuManager()->ShellProcess();
        ui::SetDrawList(nullptr);
    }
    // ControllerReconnectManager::Render 0x176de0: after the menus (Process with no menu up, ProcessMenu with one)
    if (fsw::stereo::immersive()) {
        fsw::render::DisplayList messages;
        ControllerReconnectManager::Get()->Render(messages,layout);
        fsw::game::spatial::read(d.list(),messages);
    } else ControllerReconnectManager::Get()->Render(d.list(), layout);
    // QoL (Android): the touch controls' buttons over the HUD (ui/touch_ui.h; nothing while loading)
    if (!fsw::stereo::immersive() && (!loading || (loading->DoneZooming() && !loading->BlocksPause()))) ui::touch::Draw(d.list(), layout);
    if (loading && !MenuManager()->IsActive()) loading->DrawFade();
#ifdef __vita__
    // QoL (Vita): the GPS / REPORT touch icons over the HUD (ui/vita_touch.h; nothing while the map zoom loads)
    ui::vitatouch::Draw(d.list(), layout, loading && !(loading->DoneZooming() && !loading->BlocksPause()));
    if (fsw::cycle::panel) {
        ui::SetDrawList(&d.list());
        fsw::cycle::panel();
        ui::SetDrawList(nullptr);
    }
#endif
    { FSW_VITA_PART(EndFrame); d.EndFrame(); }  // (inside Overlay: the report subtracts it)
}

bool Process(fsw::MapZoom* loading) {
    if (!gMission) return false;
    { fsw::profile::Scope timer(fsw::profile::Tick); Tick(loading); }
    if (RebootPending()) return false;
    if (loading && loading->HoldingMap() && fsw::coop::WaitingForStart()) {
        // MapZoomInnerLoopForceRefresh (0x228d60). An empty PAL feedback
        // buffer has no text panel. After eight seconds it suppresses
        // the label and squares and accepts the local pad's cancel button.
        const bool cancel = fsw::coop::CanCancelLoad();
        Input::Update(1);
        // Consume releases while cancellation is disabled too. An earlier
        // tap must not be delivered as a cancel when the wait expires.
        short axes[Input::kAxes];
        bool buttons[Input::kButtons];
        Input::Query(.001f, axes, buttons);
        if (cancel && buttons[Input::kButtonBase + Input::kFace9]) {
            ExitOnlineMission();
            return false;
        }
        return loading->ProgressUpdate(cancel);
    }
    { fsw::profile::Scope timer(fsw::profile::List); Render(loading); }
    if (!MMI::WaitVSync()) return false;
    return !gShutdown && !RebootPending();
}

void Shutdown() { gShutdown = true; }

void Exit() {
    // Loading polls OpenXR before the next mission owns a viewed soldier.
    fsw::stereo::anchor = {};
    if (fsw::render::acquireStores) fsw::render::acquireStores();
    MenuManager()->ClearMenuStack();
    fsw::game::CRulesManager::SetLoadedDifficulty(-1);
    fsw::game::SetVideoCamera(nullptr);
    fsw::game::SetMissionIndex(0xffffffffu);
    fsw::game::CCinematicManager::Get()->Reset();
    gReplayDisplay.Detach();
    gReplay = {};
    CInteractiveMusic::Get()->Stop();
    if (gMission) for (auto& sound : gMission->sim.ambient) sound.Stop();
    primaryAim = {};
    // FreeLevel (0x16dc58) discards the level pools and reinstates the globals
    // together. Drop every owner of an emitter (chapter scripts, projectiles,
    // world objects) before resetting its pool, or its destructor will return
    // the old list to the next mission.
    fsw::script::CScriptManager::Get()->Reset();
    fsw::game::CAIVOManager::Get()->Reset();
    fsw::game::CAIOratorManager::Get()->Reset();
    fsw::game::CAIManager::Get()->Reset();
    fsw::game::SetSoldierSpawner({});
    fsw::game::SetRagdollHumans(nullptr);
    gMission.reset();
    fsw::game::CPropManager::Get()->Reset();
    fsw::effects::ShutdownLevel();
    fsw::game::CHavokManager::Get()->Reset();
    fsw::game::CSceneManager::Get()->Reset();
    fsw::game::instructor::forget();
    coop::ForEachView([] {
        fsw::game::CMovementCursor::Get()->SetWorld(nullptr);
        fsw::game::CCameraManager::Get()->Reset();
        fsw::game::CHUDGPSManager::Destroy();
        fsw::game::CHUDCmd::Get()->Reset();  // (the soldier it views is gone, and loading pictures read the input)
    });
    fsw::game::CHUDGPSManager::SetLevelWorld(nullptr);
    ZeroTime::Pause();
}

const std::string& Error() { return gError; }

}  // namespace MissionHandler

bool RunMission(const char* levelName, const char* lightmapPath, fsw::MapZoom& loading) {
    // Both FUN_0016ccd0 and CScript::StartMovie (0x2ea0c8) wait for
    // GetDoneZooming. Enter can launch a movie or a blocking save prompt
    // synchronously, so finish before handing the display to either.
    if (!loading.Finish(fsw::coop::Active())) {
        fsw::coop::Finish();
        return true;
    }
    // (the load and the map zoom are done; Enter's own message boxes, e.g. an unlocked bonus, come after it)
    if (fsw::cycle::devTick) fsw::cycle::devTick(-1);
    if (!MissionHandler::Enter(levelName, lightmapPath)) return false;
    // (SetupLighting runs inside SetupMission; FreeTMP: the port has no temporary heap)
    if (fsw::coop::Active())
        fsw::coop::Loaded(fsw::ContentVersion(MissionHandler::gMission->data, fsw::game::CCinematicManager::Get()));
    g_IsInGame = 1;
    while (MissionHandler::Process(&loading)) {
        if (fsw::cycle::mission) fsw::cycle::mission(MissionHandler::gDevTick);
        if (fsw::cycle::devTick) fsw::cycle::devTick(MissionHandler::gDevTick);
    }
    g_IsInGame = 0;
    MissionHandler::Exit();
    fsw::coop::Finish();
    return true;
}
