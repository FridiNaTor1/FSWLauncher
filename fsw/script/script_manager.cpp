#include "script/script_manager.h"
#include "network/session.h"
#include "main/cycle.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <map>
#include <set>

#include "game/rules_manager.h"
#include "game/ai.h"
#include "game/report.h"
#include "game/ai_cellmap.h"
#include "effects/effects_manager.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/objects.h"
#include "game/objective_manager.h"
#include "script/checkpoint.h"
#include "game/weapon.h"
#include "game/hud_cmd.h"
#include "game/kbm_input.h"
#include "game/hud_dpad.h"
#include "game/hud_widgets.h"
#include "game/movement_cursor.h"
#include "game/target_cursor.h"
#include "interface/crc.h"
#include "main/location.h"
#include "main/settings.h"
#include "managers/random_manager.h"
#include "script/training.h"
#include "mmi/controller.h"
#include "mmi/system.h"
#include "script/script.h"
#include "script/triggers.h"
#include "sound/sound_engine.h"
#include "ui/shell.h"
#include "zero/zero_time.h"
#include "platform/vita_parts.h"
#include <optional>

namespace fsw::script {

CScriptManager* CScriptManager::Get() {
    static CScriptManager m;
    return &m;
}

// 0x2ecab8 (the constructor) / 0x2ece18 (the destructor): a new mission starts from the constructor's state
void CScriptManager::Reset() {
    ResetSavePoints();
    // the actions hold conditions; the scripts own the triggers they keep: actions first, then the scripts
    m_actions.clear();
    m_initial.clear();
    m_behaviorHost = nullptr;
    m_behaviors.clear();
    m_restore = {};
    m_casualties.clear();
    m_scripts.clear();
    m_humanTargets.clear();
    m_boxGroups.clear();
    m_usedBoxGroups = 0;
    m_updatingExpressions = false;
    m_levelTriggers.clear();
    cheatMode = false;
    completedBehaviors.clear();
    setUpBehaviors.clear();
    restoringBehaviors = false;
    m_explosions.clear();
    m_manual.clear();
    m_enabled.clear();
    m_last = nullptr;
    m_spawns.clear();
    m_blockedEdges.clear();
    m_actorMoves.clear();
    m_triggerBoxes.clear();
    m_proximityTriggers.clear();
    m_paths.clear();
    std::memset(m_lock, 0, sizeof m_lock);
    locksOn = false;
    lossCinematic = 0;
    lossDelay = 10.f;
    aidDisabled = false;
    movementRestricted = false;
    for (auto& rule : movementRules) rule = {};
    movementLockedText = true;
    lastDigital = lockedTried = lastAnalog = 0;
    targetPos = {};
    CScript::ResetPresentation();
}

// ---- scripts

// 0x2ee2f0
void CScriptManager::AttachScript(std::unique_ptr<CScript> s) {
    if (s) m_scripts.push_back(std::move(s));
}

// 0x2ee408
CScript* CScriptManager::CreateNewScript(uint32_t crc, bool active) { return CreateScript(crc, active); }

// 0x2ef270
CScript* CScriptManager::GetScript(uint32_t crc) const {
    for (const auto& s : m_scripts)
        if (s->crc == crc) return s.get();
    return nullptr;
}

// 0x2ee4c8: native producers call the implemented script message handlers directly.
void CScriptManager::Setup() {}

// 0x2ee888 (a script attached while this runs is not visited: the original walks the list it started with)
void CScriptManager::Activate() {
    const size_t n = m_scripts.size();
    for (size_t i = 0; i < n; ++i) m_scripts[i]->SetActive(m_scripts[i]->activeAtStart);
    m_initial.clear();
    std::map<std::pair<uint32_t, uint32_t>, uint32_t> counts;
    for (auto& a : m_actions) {
        auto& state = m_initial.emplace_back();
        // Earlier checkpoints key save registrations by occurrence.
        // Keep that key even now that GetScript can find the owner.
        state.owner = a->owner && a->crc != ActionCRC("CActivateSave::OnRegister") ? a->owner->crc : 0;
        state.callback = a->crc;
        state.occurrence = counts[{state.owner, state.callback}]++;
        a->slot = m_initial.size();
    }
    // A save can be selected by a script halfway through activation.
    // Wait for the remaining owners and their condition trees to exist.
    if (m_restore) {
        auto restore = std::move(m_restore);
        m_restore = {};
        restore();
    }
    MMI::BootLog("CScriptManager::Activate: %zu scripts, %d actions, %d enabled expressions", m_scripts.size(),
                 ActionCount(), EnabledCount());
}

// 0x2eec58 (the +0x108 list: the scripts' OnRender)
void CScriptManager::Render() {
    for (const auto& s : m_scripts)
        if (s->active) s->OnRender();
}

// MAISoldierDied 0x2edd70 and MAISoldierRevived 0x2ede58.
void CScriptManager::SoldierDied(game::CAISoldier* actor) {
    if (actor->side == 0) m_casualties.push_back(actor);
}

void CScriptManager::SoldierRevived(game::CAISoldier* actor) {
    std::erase(m_casualties, actor);
}

// CMissionScript::OnLose 0x2e38a0 and OnNoAid 0x2e6a58 share
// the loss latch, fade and restart path with CEndGame.
void CScriptManager::LoseMission(game::CAISoldier* actor, uint32_t clip, float delay, bool noAid) {
    if (aidDisabled) return;
    aidDisabled = true;
    for (const auto& script : m_scripts)
        if (dynamic_cast<CMissionScript*>(script.get())) KillAllScriptActions(script.get());
    auto* cinema = game::CCinematicManager::Get();
    const float duration = noAid ? 5.f : delay + (cinema->IsDone() ? 0.f : 3.5f);
    if (!actor) actor = FindCharacterByRole(4, game::kTeam0);
    cinema->StartCinematic(actor, clip ? clip : CalcStrCRC("E_DefaultEndGame"), false, true, nullptr,
                           noAid ? .1f : 1.f, false, true);
    if (!noAid) {
        constexpr uint32_t cues[] = {0x37f5f3f8, 0x0fba4e45, 0x0b7b53f2, 0xbf9557e8,
                                     0xbb544a5f, 0xb6176c86, 0xb2d67131};
        const auto cue = cues[CRandomManager::Get()->GetMissionRand()->GetRand(7)];
        if (CSettings::Get()->levelCRC != 0x42c9dc47) {
            CInteractiveMusic::Get()->Stop();
            CInteractiveMusic::Get()->Play(cue);
        }
    }
    CreateScriptAction(nullptr, ActionCRC("CMissionScript::OnOuttro"), [this] {
        CScript::FadeOut(.25f);
        CreateScriptAction(nullptr, ActionCRC("CMissionScript::OnStop"), [] {
            ReloadFailedMission();
            return 0;
        }, !CreateTrigger<CFadingTrigger>());
        return 0;
    }, CreateTrigger<CTimerTrigger>(duration, false, true, false));
}

// ---- expressions and actions

static bool HasExplosionListener(const std::vector<std::weak_ptr<CExpression>>& enabled) {
    return std::any_of(enabled.begin(), enabled.end(), [](const auto& weak) {
        auto e = weak.lock();
        return e && e->updateRefs > 0 && dynamic_cast<CExplosionTrigger*>(e.get());
    });
}

void CScriptManager::EnableExpression(CExpression* e) {
    // The event list only ages while listeners run. A new first listener
    // must not inherit a partial tick from an earlier behavior.
    if (!m_explosions.empty() && dynamic_cast<CExplosionTrigger*>(e) && !HasExplosionListener(m_enabled))
        m_explosions.clear();
    m_enabled.push_back(e->weak_from_this());
    if (auto* manual = dynamic_cast<CManualTrigger*>(e))
        m_manual.emplace(manual->crc, e->weak_from_this());
}

void CScriptManager::DisableExpression(CExpression* e) {
    if (auto* manual = dynamic_cast<CManualTrigger*>(e)) {
        auto [it, end] = m_manual.equal_range(manual->crc);
        while (it != end) {
            auto entry = it->second.lock();
            if (!entry || entry.get() == e) it = m_manual.erase(it);
            else ++it;
        }
    }
    for (auto it = m_enabled.begin(); it != m_enabled.end(); ++it) {
        if (it->lock().get() == e) {
            m_enabled.erase(it);
            return;
        }
    }
}

// CManualTriggerParser::Create 0x2f5fc0. World consumers share a named
// leaf. Independent script handles with the same name receive the same writes.
void CScriptManager::AddManualTrigger(const game::LevelManualTrigger& trigger) {
    m_levelTriggers.emplace_back(trigger.name, CreateManualTrigger(trigger.initial, true, trigger.name));
}

std::vector<game::LevelManualTrigger> CScriptManager::ManualStates() const {
    std::vector<game::LevelManualTrigger> states;
    for (const auto& [name, trigger] : m_levelTriggers)
        if (dynamic_cast<const CManualTrigger*>(trigger.get())) states.push_back({name, trigger.get()->Evaluate()});
    return states;
}

std::vector<std::pair<uint32_t, float>> CScriptManager::TimerStates() const {
    std::vector<std::pair<uint32_t, float>> states;
    for (const auto& [name, trigger] : m_levelTriggers)
        if (const auto* timer = dynamic_cast<CTimerTrigger*>(trigger.get()))
            states.emplace_back(name, timer->elapsed);
    return states;
}

void CScriptManager::RestoreTimer(uint32_t name, float elapsed) {
    for (auto& [id, trigger] : m_levelTriggers)
        if (id == name)
            if (auto* timer = dynamic_cast<CTimerTrigger*>(trigger.get())) timer->elapsed = elapsed;
}

CTrigger CScriptManager::CreateProximityTrigger(uint32_t name) const {
    for (const auto& prox : m_proximityTriggers)
        if (prox.name == name && prox.selector)
            return CreateTrigger<CProximityTrigger>(prox.origin, prox.selector, prox.radius);
    return {};
}

// Active vehicle behaviors are set up after the actors have loaded. A
// timer advances once per script update even when several streams test it.
void CScriptManager::BindVehicleTriggers(const game::LevelData& data) {
    m_proximityTriggers = data.proximityTriggers;
    const auto bind = [&](const game::LevelTriggerTerm& term) {
        if (FindLevelTrigger(term.name)) return;
        CTrigger trigger;
        for (const auto& timer : data.timerTriggers)
            if (timer.name == term.name) {
                trigger = CreateTrigger<CTimerTrigger>(timer.seconds, timer.repeat, true, false);
                break;
            }
        if (!trigger.e) trigger = CreateProximityTrigger(term.name);
        // CSeeTriggerParser::Create 0x2f5b60 and CCoverTriggerParser::Create
        // 0x2f5f10 resolve actors before the first active target snapshot.
        const auto resolve = [](uint32_t name) -> const game::CAISoldier* {
            if (name)
                for (const auto* actor : game::CAIManager::Get()->AllSoldiers())
                    if (actor->name == name) return actor;
            return nullptr;
        };
        for (const auto& sight : data.seeTriggers)
            if (sight.name == term.name && sight.selector) {
                if (const auto* actor = resolve(sight.observer))
                    trigger = CreateTrigger<CSeeTrigger>(actor, sight.selector);
                break;
            }
        for (const auto& detected : data.detectedTriggers)
            if (detected.name == term.name && detected.actor) {
                if (const auto* actor = resolve(detected.actor); actor && actor->human) {
                    trigger = CreateTrigger<CDetectedTrigger>(actor->human->detected);
                } else {
                    for (auto* vehicle : game::CAIManager::Get()->GetVehicleTargetList())
                        if (vehicle->actorName == detected.actor) {
                            trigger = CreateTrigger<CDetectedTrigger>(vehicle->detected);
                            break;
                        }
                }
                break;
            }
        for (const auto& bullet : data.bulletTriggers)
            if (bullet.name == term.name) {
                if (const auto* actor = resolve(bullet.actor))
                    trigger = CreateTrigger<CBulletTrigger>(actor, bullet);
                break;
            }
        for (const auto& stress : data.stressTriggers)
            if (stress.name == term.name) {
                if (const auto* actor = resolve(stress.actor))
                    trigger = CreateTrigger<CStressLevelTrigger>(actor, stress.threshold);
                break;
            }
        for (const auto& engaged : data.engagedTriggers)
            if (engaged.name == term.name) {
                if (const auto* actor = resolve(engaged.actor))
                    trigger = CreateTrigger<CEngagedTrigger>(actor, engaged.mode);
                break;
            }
        for (const auto& cover : data.coverTriggers)
            if (cover.name == term.name) {
                if (const auto* actor = resolve(cover.actor))
                    trigger = CreateTrigger<CCoverTrigger>(actor, cover.threshold);
                break;
            }
        for (const auto& event : data.explosionTriggers)
            if (event.name == term.name) {
                trigger = CreateTrigger<CExplosionTrigger>(event);
                break;
            }
        if (trigger) {
            trigger.get()->AddUpdateRef();
            m_levelTriggers.emplace_back(term.name, std::move(trigger));
        }
    };
    for (const auto& cinema : data.triggeredCinemas) {
        if (cinema.kill.name) bind(cinema.kill);
        for (const auto& term : cinema.triggers) bind(term);
    }
    for (const auto& activation : data.animationActivations)
        for (const auto& term : activation.triggers) bind(term);
    for (const auto& activation : data.physicsActivations)
        for (const auto& term : activation.triggers) bind(term);
    for (const auto& path : data.scriptedFlights)
        for (const auto& term : path.triggers) bind(term);
    for (const auto& loss : data.losses)
        for (const auto& term : loss.triggers) bind(term);
    for (const auto& edge : data.cellEdges)
        for (const auto& term : edge.triggers) bind(term);
    for (const auto& change : data.vehicleChanges)
        for (const auto& term : change.triggers) bind(term);
    for (const auto& vehicle : data.vehicleDestructions)
        for (const auto& term : vehicle.triggers) bind(term);
    // CPermanentTrigger::OnActivate (0x2d85c0) resolves every term.
    // A missing event would also discard alternative box conditions.
    for (const auto& setter : data.permanentTriggers)
        for (const auto& term : setter.triggers) bind(term);
    for (const auto& actor : data.actorMoves) {
        for (const auto& term : actor.triggers) bind(term);
        for (const auto& term : actor.preActivate) bind(term);
        if (actor.reactivation) bind({actor.reactTrigger});
    }
    for (const auto& move : data.vehicleMoves)
        for (const auto& term : move.triggers) bind(term);
    for (const auto& effect : data.vehicleEffects)
        for (const auto& term : effect.triggers) bind(term);
    for (const auto& bmp : data.vehicleBMPs)
        for (const auto& term : bmp.triggers) bind(term);
}

namespace {
// CTechnicalVehicle is a behavior on the crew member. Vehicle playback
// and attachment have their own lifetimes (CFSWTechnicalVehicle::Update).
class CTechnicalVehicle final : public CScript {
public:
    CTechnicalVehicle(game::CAISoldier* unit, const game::LevelActorMove& move)
        : actor(unit), target(move.target) {
        crc = move.name;
        activeAtStart = true;
    }
    const char* Name() const override { return "CTechnicalVehicle"; }

    void OnActivate(bool on) override {  // 0x2cc5f8
        if (!on) return;
        HumanKillAIActions(actor);
        SetHumanActive(actor, true);
        actor->body->invincible = true;
        actor->vehicleAvoidance = false;
        sight = CreateTrigger<CSeeTrigger>(actor, target);
        Watch();
        CreateAction(&CTechnicalVehicle::VehicleDown, "CTechnicalVehicle::OnVehicleDown",
                     CreateTrigger<CDownTrigger>(CalcStrCRC("VH_Technical_01")));
    }

    void Resume(uint32_t callback) {
        if (callback == ActionCRC("CTechnicalVehicle::OnFire")) Watch();
        else if (callback == ActionCRC("CTechnicalVehicle::OnNoEnemy")) WatchLoss();
        else if (callback == ActionCRC("CTechnicalVehicle::OnLurk"))
            CreateAction(&CTechnicalVehicle::Lurk, "CTechnicalVehicle::OnLurk", CreateManualTrigger(true, true, 0));
    }

private:
    game::CAISoldier* actor;
    uint32_t target;
    CTrigger sight;
    const game::CAISoldier* lastSeen = nullptr;
    scene::Vec3 direction{};
    void Watch() { CreateAction(&CTechnicalVehicle::Fire, "CTechnicalVehicle::OnFire", sight); }
    void WatchLoss() { CreateAction(&CTechnicalVehicle::NoEnemy, "CTechnicalVehicle::OnNoEnemy", !sight); }

    int VehicleDown() {  // 0x2cc8c0
        actor->body->invincible = false;
        return 0;
    }
    int Fire() {  // 0x2ccaa0
        const auto* seen = static_cast<CSeeTrigger*>(sight.get())->seen;
        if (!seen || actor->IsDeadOrKnockedOut()) return 0;
        const float cone = .75f;
        HumanPointFire(actor, seen->GetFeetPos(), false, false, 0, &cone);
        lastSeen = seen;
        WatchLoss();
        return 0;
    }
    // Registered at 0x2ccdf8. Activation and loss both arm Fire
    // directly, so a restored Lurk must replace that listener.
    int Lurk() {  // 0x2cc8f0
        KillAction(&CTechnicalVehicle::Fire, "CTechnicalVehicle::OnFire", true);
        const auto origin = actor->GetFeetPos();
        if (lastSeen) direction = lastSeen->GetFeetPos() - origin;
        const auto point = HumanGenerateTargetPointFromRay(origin, direction);
        HumanSuppressiveFire(actor, point);  // 0x2cca3c
        Watch();
        return 0;
    }
    int NoEnemy() {  // 0x2ccb80
        HumanKillAIActions(actor);
        Watch();
        return 0;
    }
};

// Setup 0x2d5458, OnActivate 0x2d54c8. Position may name a
// single locator or a path. StartPosition is always a locator.
class CActivateExplosion final : public CScript {
public:
    CActivateExplosion(const game::LevelScriptedFlight& path, CTrigger gate)
        : desc(path), condition(std::move(gate)) {
        crc = desc.name;
        activeAtStart = true;
    }
    const char* Name() const override { return "CActivateExplosion"; }
    void OnActivate(bool on) override {
        if (on) Listen();
    }
private:
    game::LevelScriptedFlight desc;
    CTrigger condition;
    int index = 0;
    void Listen(float delay = 0) {
        CreateAction(&CActivateExplosion::Explode, "CActivateExplosion::OnExplode", condition, delay);
    }
    int Explode() {  // 0x2d56a8
        auto* scripts = CScriptManager::Get();
        const auto* start = scripts->GetSpawnLocator(desc.start);
        const auto* end = scripts->GetSpawnLocator(desc.end);
        if (!end) {
            const auto* route = scripts->GetPath(desc.end);
            if (!route || route->locators.empty()) return 0;
            const int point = desc.randomized ?
                int(CRandomManager::Get()->GetMissionRand()->GetRand(uint32_t(route->locators.size()))) : index;
            end = route->GetLocator(point);
        }
        if (!end) return 0;
        const auto origin = start ? start->pos : end->pos;
        const auto velocity = start ? end->pos - origin : scene::Vec3{0, -1, 0};
        if (desc.invisible && desc.type != 0xb9e462c8)
            effects::EffectsManager::Get()->CreateExplosion(end->pos, 9, ~0u, velocity);
        else
            game::CAIManager::Get()->FireScriptedEffect(desc.type, origin, velocity);
        // PAL installs a falling-edge listener only while the series
        // has another event. It never tests the parsed Reactivate byte.
        if (++index < desc.count) {
            Listen(desc.interval);
            CreateAction(&CActivateExplosion::Reactivate, "CActivateExplosion::OnReactivate", !condition);
        }
        return 0;
    }
    int Reactivate() {  // 0x2d5ab0
        KillAction(&CActivateExplosion::Reactivate, "CActivateExplosion::OnReactivate", true);
        index = 0;
        Listen();
        return 0;
    }
};

// CPermanentTrigger with Update enabled tracks both edges (0x2d85c0).
// Each transition installs only the opposite listener.
class CPermanentTrigger final : public CScript {
public:
    CPermanentTrigger(const game::LevelPermanentTrigger& setter, CTrigger gate)
        : condition(std::move(gate)), target(setter.target), value(setter.value), delay(setter.delay) {
        crc = setter.name;
        activeAtStart = setter.active;
        cheat = setter.cheat;
    }
    const char* Name() const override { return "CPermanentTrigger"; }
    void OnActivate(bool on) override {
        if (on && condition.e && (!cheat || CScriptManager::Get()->cheatMode)) Listen(condition.e->Evaluate());
    }
    void Resume(uint32_t callback) {
        if (callback == ActionCRC("CPermanentTrigger::OnTrigger")) Listen(true);
        else if (callback == ActionCRC("CPermanentTrigger::OnUnTrigger")) Listen(false);
        else if (callback == ActionCRC("CPermanentTrigger::OnSetTrigger")) Trigger();
    }
private:
    CTrigger condition;
    uint32_t target;
    bool value, cheat;
    float delay;
    void Listen(bool rising) {
        if (rising) CreateAction(&CPermanentTrigger::Trigger, "CPermanentTrigger::OnTrigger", condition);
        else CreateAction(&CPermanentTrigger::Unset, "CPermanentTrigger::OnUnTrigger", !condition);
    }
    int Trigger() {  // 0x2d87c0
        CreateAction(&CPermanentTrigger::Set, "CPermanentTrigger::OnSetTrigger", condition, delay);
        return 0;
    }
    int Set() {  // 0x2d8820
        CScriptManager::Get()->SetManualTrigger(value, target);
        Listen(false);
        return 0;
    }
    int Unset() {  // 0x2d88b0
        CScriptManager::Get()->SetManualTrigger(!value, target);
        Listen(true);
        return 0;
    }
};

// CActivateSave::OnActivate 0x2d70a0 and OnRegister 0x2d7290.
// The unregister condition starts listening only after registration.
class CActivateSave final : public CScript {
public:
    CActivateSave(const game::LevelSavePoint& desc, CTrigger gate, CTrigger off)
        : box(desc.box), label(desc.label), condition(std::move(gate)), disable(std::move(off)) {
        crc = desc.name;
        activeAtStart = desc.active;
        cheat = desc.cheat;
    }
    const char* Name() const override { return "CActivateSave"; }
    void OnActivate(bool on) override {
        if (on && condition.e && (!cheat || CScriptManager::Get()->cheatMode))
            CreateAction(&CActivateSave::Register, "CActivateSave::OnRegister", condition);
    }
private:
    uint32_t box;
    bool cheat;
    std::string label;
    CTrigger condition, disable;
    int Register() {
        if (!CScriptManager::Get()->completedBehaviors.insert(box).second) return 0;
        RegisterSavePoint(this, box, Checkpoint::Report, label);
        MMI::BootLog("CActivateSave: registered %s box=%08x", label.c_str(), box);
        if (disable) CreateAction(&CActivateSave::Unregister, "CActivateSave::OnUnregister", disable);
        return 0;
    }
    int Unregister() {
        DisableSavePoint(box);
        return 0;
    }
};

// CActivateCinematic 0x2d33a8. While the condition holds, a movement
// order or a team entering the box can start the same scene once.
class CActivateCinematic final : public CScript {
public:
    CActivateCinematic(const game::LevelTriggeredCinema& desc, CTrigger gate, CTrigger stop)
        : scene(desc), condition(std::move(gate)), kill(std::move(stop)),
          box(scene.box ? CreateTrigger<CBoxTrigger>(scene.box) : CTrigger{}) {
        crc = scene.name;
        activeAtStart = scene.active;
    }
    const char* Name() const override { return "CActivateCinematic"; }
    void OnActivate(bool on) override {
        if (!on || !condition.e) return;
        const bool report = SelectedReportSlot() >= 0;
        if (scene.saveAfter && ResumeCheckpoint(Checkpoint::Oscar)) {
            // CMissionScript::OnActivate pushed CAM_INTROPOS. The saved
            // scene is already over, so return control to the squad camera.
            RestoreCamera(false);
            if (scene.end) CScriptManager::Get()->SetManualTrigger(true, scene.end);
            FadeSet(0);
            if (!report) MMI::BootLog("CActivateCinematic: resumed Oscar");
            return;
        }
        if (kill) CreateAction(&CActivateCinematic::Stop, "CActivateCinematic::OnKill", kill);
        if (scene.cursor) WaitForBox();
        else CreateAction(&CActivateCinematic::Enter, "CActivateCinematic::OnPlay", condition, scene.delay);
    }
private:
    game::LevelTriggeredCinema scene;
    CTrigger condition, kill, box;

    int Stop() {
        CScriptManager::Get()->KillAllScriptActions(this);
        return 0;
    }

    // LoadSave 0x2d3800 restores the armed box on the movement cursor.
    void WaitForBox() {
        CScriptManager::Get()->CreateRegistration(ActionCRC("CActivateCinematic::OnActivateBoxTrigger"),
                                                  [this] { return Arm(); }, condition, this);
    }
    int Arm() {
        if (CScriptManager::Get()->completedBehaviors.contains(scene.name)) return 0;
        game::CMovementCursor::Get()->AddCinemaTrigger(scene.box, [this](int team) { Play(team); });
        CreateAction(&CActivateCinematic::Disarm, "CActivateCinematic::OnDeactivateBoxTrigger", !condition);
        CreateAction(&CActivateCinematic::Enter, "CActivateCinematic::OnPlay", box && condition);
        return 0;
    }
    int Disarm() {
        game::CMovementCursor::Get()->RemoveCinemaTrigger(scene.box);
        KillAction(&CActivateCinematic::Enter, "CActivateCinematic::OnPlay", true);
        WaitForBox();
        return 0;
    }
    int Enter() {
        if (CScriptManager::Get()->completedBehaviors.contains(scene.name)) return 0;
        auto* area = static_cast<CBoxTrigger*>(box.get());
        if (area && !scene.cursor) area->Update(0);
        Play(area ? area->enteredTeam : 0);
        return 0;
    }
    void Play(int team) {
        if (scene.root) {
            // OnPlay 0x2d3d08 resolves a named actor first, then team role 4.
            for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
                if (actor->name != scene.root) continue;
                Start(actor);
                return;
            }
            // OnPlay 0x2d3d08 resolves AIRSTRIKE_CALL through GetCalled.
            const auto teamCrc = scene.root == CalcStrCRC("AIRSTRIKE_CALL")
                ? game::CMovementCursor::Get()->supportCaller : scene.root;
            if (teamCrc) Start(FindCharacterByRole(4, teamCrc));
            return;
        }
        auto* squad = game::CAIManager::Get()->GetTeamFromUI(team);
        if (squad) Start(squad->leader);
    }
    void Start(game::CAISoldier* root) {
        if (!root) return;
        if (scene.name && !scene.reactivate && !scene.timedReactivate)
            CScriptManager::Get()->completedBehaviors.insert(scene.name);
        if (scene.cursor) game::CMovementCursor::Get()->RemoveCinemaTrigger(scene.box);
        KillAction(&CActivateCinematic::Enter, "CActivateCinematic::OnPlay", true);
        if (scene.cursor) KillAction(&CActivateCinematic::Disarm, "CActivateCinematic::OnDeactivateBoxTrigger", true);
        // OnPlay 0x2d3d08 checks IsAlpha on the resolved actor's team.
        const auto clip = scene.bravoCinematic && root->team && !root->team->IsAlpha()
                            ? scene.bravoCinematic : scene.cinematic;
        // ParseLine 0x2d44c8 stores bResetPos at +0x289 and bEventCinematic
        // at +0x28b. OnPlay inverts the latter to force the level table.
        game::CCinematicManager::Get()->StartCinematic(root, clip, scene.reset, scene.mode,
                                                       nullptr, 1.0f, !scene.event, true);
        CreateAction(&CActivateCinematic::End, "CActivateCinematic::OnCinemaEnded",
                     CreateTrigger<CCinematicTrigger>(clip));
        if (scene.pause)
            CreateAction(&CActivateCinematic::Pause, "CActivateCinematic::OnPause",
                         CreateTrigger<CCinematicPausedTrigger>(scene.cinematic));
    }
    // 0x2d3b48. The level may finish at a pause inside the clip.
    int Pause() {
        CScriptManager::Get()->SetManualTrigger(true, scene.pause);
        return 0;
    }
    // 0x2d42a0. An unlocked solo chapter queues the checkpoint
    // after publishing the end trigger.
    int End() {
        if (scene.end) CScriptManager::Get()->SetManualTrigger(true, scene.end);
        // Reactivate waits for a falling edge. TimedReactivate instead
        // allows another play while the original condition stays true.
        if (scene.reactivate)
            CreateAction(&CActivateCinematic::Rearm, "CActivateCinematic::OnWaitForReactivate", !condition);
        else if (scene.timedReactivate)
            CreateAction(&CActivateCinematic::Enter, "CActivateCinematic::OnPlay",
                         condition && CreateTrigger<CTimerTrigger>(scene.reactivateTime, false, true, false));
        if (scene.saveAfter && CurrentChapterUnlocked())
            CreateAction(&CActivateCinematic::Save, "CActivateCinematic::Save", CreateManualTrigger(true, true, 0));
        return 0;
    }
    int Rearm() {  // 0x2d4410
        CreateAction(&CActivateCinematic::Enter, "CActivateCinematic::OnPlay", condition, scene.delay);
        return 0;
    }
    int Save() {
        if (SaveCheckpoint(Checkpoint::Oscar)) MMI::BootLog("CActivateCinematic: saved Oscar");
        return 0;
    }
};
}  // namespace

// A level trigger term (CBehavior::SetupTriggerFromParsed 0x2ddad0 and the other descriptors' parsed lists): a down
// target, a trigger box, else a bound level trigger; empty when it names none of them
CTrigger CScriptManager::ResolveTrigger(const game::LevelTriggerTerm& term) const {
    if (!term.name) return {};
    if (term.downTarget) {
        for (const auto* actor : game::CAIManager::Get()->GetHumanTargetList())
            if (actor->name == term.downTarget) return CreateTrigger<CDownTrigger>(actor);
        if (game::CPropManager::Get()->FindGenericProp(term.downTarget))
            return CreateTrigger<CDownTrigger>(term.downTarget);
        return {};
    }
    if (GetTriggerBox(term.name)) return CreateTrigger<CBoxTrigger>(term.name);
    for (const auto& [name, trigger] : m_levelTriggers)
        if (name == term.name) return trigger;
    return {};
}

// The terms joined in order (negate 1, AND 2, OR 4); no terms: always true; a missing term: empty
CCondition CScriptManager::CombineTriggers(const std::vector<game::LevelTriggerTerm>& terms) const {
    CCondition condition;
    if (terms.empty()) condition = CreateManualTrigger(true, true, 0);
    for (const auto& term : terms) {
        auto value = ResolveTrigger(term);
        if (!value.e) return {};
        if (term.flags & 1) value = !value;
        if (!condition.e) condition = value;
        else if (term.flags & 2) condition = condition && value;
        else if (term.flags & 4) condition = condition || value;
    }
    return condition;
}

// CActivateCursor 0x2d4c58, 0x2d4f60, 0x2d5068. The hide action
// starts listening only after the area has been registered.
void CScriptManager::BindCursorTriggers(const game::LevelData& data) {
    const auto resolve = [&](const game::LevelTriggerTerm& term) { return ResolveTrigger(term); };
    const auto combine = [&](const auto& desc) { return CombineTriggers(desc.triggers); };
    // CActivateCellEdge::OnActivate 0x2d2e98 / 0x2d2fd0. Even an
    // unconditional edge waits for the script action pass.
    for (const auto& edge : data.cellEdges) {
        auto gate = combine(edge);
        if (!gate.e) continue;
        CreateScriptAction(nullptr, edge.name, [this, point = edge.point, block = edge.block] {
            BlockEdge(point, block);
            return 0;
        }, gate);
    }
    // CBehavior::OnActivate 0x2dd170, CChangeBehavior::OnChange
    // 0x2d92b0 and CDeadBehavior::OnActivate 0x2da410. Actor activation
    // and the delayed change are independent actions on the same box.
    struct ActorBehaviors final : CScript {
        const char* Name() const override { return "CMoveAndFire"; }
    };
    // CDeadBehavior::OnActivate 0x2da410: ThrowDude queues the ragdoll's first impulse (SetInitialImpulse at the
    // unit's position): Force along the direction to the TargetPoint locator. A man of our side is knocked out, anyone
    // else killed (AddWound 0x2e18b0: BulletHit's flag 1); the next Idle does it and tells the squads. CAISoldier::
    // SetDamageState 0x2462b8 leaves a man who is down already as he lies: a checkpoint's "heart attack" also reaches
    // the enemies the player has shot, and a body set up again from the kneeling idle would leap off its place at 30 m/s.
    const auto downActor = [this](game::CAISoldier* actor, const game::LevelActorMove& move) {
        if (!(actor->actorFlags & 2)) SetHumanActive(actor, true);
        if (move.throwDude && actor->body)
            if (const auto* target = GetSpawnLocator(move.targetPoint)) {
                const auto from = actor->GetWorldPos();
                actor->body->ragdoll.SetInitialImpulse(from, scene::Normalize(target->pos - from) * move.force);
            }
        if (actor->side) game::CWeapon::ScriptedHit(*actor);
        else if (actor->body && actor->body->bodyState < 4) actor->QueueDamageState(4, nullptr, 0, true);
    };
    const auto behaviorHost = [this] {
        if (!m_behaviorHost) {
            auto host = std::make_unique<ActorBehaviors>();
            m_behaviorHost = host.get();
            AttachScript(std::move(host));
        }
        return m_behaviorHost;
    };
    // CBehavior::OnActivateCallback 0x2dd038 reads CRulesManager +0x34 (a replay's own difficulty when one plays)
    const bool hard = game::CRulesManager::CurrentDifficulty() != game::CRulesManager::Difficulty::easy;
    for (const auto& move : data.actorMoves) {
        if (!(hard ? move.hard && move.behaviorHard : move.easy && move.behaviorEasy)) continue;
        if (move.technicalCrew) {
            for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
                if (actor->name != move.unit || !actor->human) continue;
                AttachScript(std::make_unique<CTechnicalVehicle>(actor, move));
                break;
            }
            continue;
        }
        if (!move.changeTargets.empty()) {
            if (move.downDelay >= 0) continue;  // ActivateOF owns the down response
            auto gate = combine(move);
            if (!gate.e) continue;
            // CChangeBehavior::OnChange 0x2d92b0 resets the chosen behavior
            // directly, bypassing its normal activation gate. Its Unit owns
            // the action even when the change itself names no actor.
            auto change = [this, downActor, host = behaviorHost(), targets = move.changeTargets] {
                const auto index = CRandomManager::Get()->GetMissionRand()->GetRand(uint32_t(targets.size()));
                const auto* next = GetActorMove(targets[index]);
                if (!next) return 0;
                for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
                    if (actor->name != next->unit || !actor->body) continue;
                    if (next->scriptedDown) downActor(actor, *next);
                    else if (actor->human) host->StartActorBehavior(actor, next->name);
                    break;
                }
                return 0;
            };
            // OnPreActivate 0x2dcf50 waits without delay. OnActivate
            // 0x2d91a0 then waits on the same expression a second time.
            CreateRegistration(move.name, [this, change, gate, delay = move.changeDelay] {
                CreateScriptAction(nullptr, ActionCRC("CChangeBehavior::OnChange"), change, gate, delay);
                return 0;
            }, gate);
            continue;
        }
        if (move.patrolPath && !GetPath(move.patrolPath)) continue;
        if (!move.scriptedDown && !move.deactivate && !move.triggers.empty()) {
            auto gate = combine(move);
            if (!gate.e) continue;
            auto* behaviors = behaviorHost();
            for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
                if (actor->name != move.unit || !(move.moveToPoint || move.teleport ? actor->body : actor->human)) continue;
                if ((move.moveToPoint || move.teleport) && !GetSpawnLocator(move.locator)) continue;
                CreateScriptAction(nullptr, move.name, [actor, behaviors, key = move.name] {
                    if (!(actor->actorFlags & 2)) SetHumanActive(actor, true);
                    behaviors->StartActorBehavior(actor, key);
                    return 0;
                }, gate);
                break;
            }
            continue;
        }
        if (!move.activationTrigger && move.triggers.empty()) continue;
        auto gate = move.triggers.empty() ? resolve({move.activationTrigger}) : combine(move);
        if (!gate.e) continue;
        for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
            const bool down = move.scriptedDown;
            if (actor->name != move.unit || !actor->body || (!actor->human && !down)) continue;
            CreateScriptAction(nullptr, move.name, [actor, down, downActor, dead = move, hide = move.deactivate] {
                if (down) downActor(actor, dead);
                else SetHumanActive(actor, !hide);
                return 0;
            }, gate, move.changeDelay);
            break;
        }
    }
    // CActivateAnimProp::Setup 0x2d1eb8, OnActivateProp 0x2d2010.
    // CAnimationTrigger::Update 0x2fd1c0 reads the playing byte (+0xd4).
    // OnPropDone is gated on that byte, even for clips that hold the last pose.
    struct AnimationTrigger final : CExpression {
        explicit AnimationTrigger(game::CAnimProp* p) : prop(p) {}
        bool Update(float) override { return prop->playing; }
        game::CAnimProp* prop;
    };
    for (const auto& activation : data.animationActivations) {
        auto* prop = game::CPropManager::Get()->FindAnimationInstance(activation.prop);
        if (!prop) continue;
        prop->ActivateAnimation(false);
        if (activation.hidden) prop->world->NodeAt(prop->node).flags |= 2u;
        CreateScriptAction(nullptr, activation.name, [this, prop, id = activation.prop] {
            prop->ActivateAnimation(true);
            CreateScriptAction(nullptr, CalcStrCRC("CActivateAnimProp::OnPropDone"), [this, id] {
                SetManualTrigger(true, id);
                return 0;
            }, CreateTrigger<AnimationTrigger>(prop));
            return 0;
        }, combine(activation));
    }
    // CActivatePhysics::Setup 0x2d6958 and OnPhysics 0x2d69d0.
    // Door panels start fixed in CProp::SetupChassis (zero strength).
    for (const auto& activation : data.physicsActivations) {
        auto* prop = game::CPropManager::Get()->FindGenericProp(CalcLowerCRC("_inst", activation.prop));
        if (!prop) continue;
        CreateScriptAction(nullptr, activation.name, [prop, &data, doors = activation.doors, force = activation.force] {
            prop->ForceActivateHierarchy(doors ? &data : nullptr);
            if (doors) prop->ActivateDoorSprings(force);
            return 0;
        }, combine(activation));
    }
    for (const auto& path : data.scriptedFlights) {
        auto gate = combine(path);
        if (gate) AttachScript(std::make_unique<CActivateExplosion>(path, gate));
    }
    // CVehicleBlowUp::OnActivate 0x2d0a50. Keep the previous actor
    // registered so CDownTrigger and pending playback can observe it.
    const auto destroy = [&](const auto& desc, const CCondition& condition, uint32_t name, float delay) {
        auto* vehicle = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(desc.unit));
        if (!vehicle || !condition.e) return;
        CreateScriptAction(nullptr, name, [vehicle, mesh = desc.wreck, fx = desc.particles, sound = desc.sound] {
            if (vehicle->out || !vehicle->world || vehicle->node < 0) return 0;
            const auto pose = vehicle->world->World(vehicle->node);
            vehicle->Kill();  // the unit's CVehicleScript::Kill 0x305060 (smoke when the chapter loaded one)
            effects::EffectsManager::Get()->CreateExplosion(pose.Translation(), 4, ~0u, {0, 1, 0}, fx, sound);
            if (auto* wreck = mesh ? game::CPropManager::Get()->FindGenericProp(mesh) : nullptr) {
                vehicle->world->NodeAt(vehicle->node).flags |= 2;
                wreck->world->SetLocal(wreck->node, pose);
                wreck->world->NodeAt(wreck->node).flags &= ~2u;
            }
            return 0;
        }, condition, delay);
    };
    for (const auto& desc : data.vehicleDestructions)
        if (desc.enabled) destroy(desc, combine(desc), desc.name, 0);
    // CVehicleChange::OnActivate 0x2dc888, OnChange 0x2dc9f0.
    // The target can be inactive and can follow the change in the file.
    for (const auto& change : data.vehicleChanges) {
        auto condition = combine(change);
        if (!condition.e) continue;
        for (const auto& desc : data.vehicleDestructions)
            if (desc.unit == change.unit && desc.name == change.target)
                destroy(desc, condition, change.name, change.delay);
        // OnChange: KillAIActions, the current behaviour deactivates and the target behaviour of any CBehaviorVehicle
        // kind activates: a move, an attack / area fire effect or a BMP (Chapter 1's Bradley turns to OP_SideStreet2
        // once OP_SideStreet1 has left his box)
        const auto isTarget = [&](const auto& d) { return d.unit == change.unit && d.name == change.target; };
        if (std::none_of(data.vehicleMoves.begin(), data.vehicleMoves.end(), isTarget) &&
            std::none_of(data.vehicleEffects.begin(), data.vehicleEffects.end(), isTarget) &&
            std::none_of(data.vehicleBMPs.begin(), data.vehicleBMPs.end(), isTarget))
            continue;
        if (auto* vehicle = dynamic_cast<game::CVehicle*>(game::CPropManager::Get()->FindGenericProp(change.unit)))
            CreateScriptAction(nullptr, change.name, [vehicle, target = change.target] {
                vehicle->ChangeBehavior(target);
                return 0;
            }, condition, change.delay);
    }
    // CActivateReport::OnActivate 0x2d6cb0 installs a one-shot action.
    for (const auto& radio : data.reports) {
        auto condition = combine(radio);
        if (!condition.e) continue;
        CreateScriptAction(nullptr, radio.name, [this, name = radio.name, report = radio.report,
                                                 reminder = radio.reminder] {
            if (completedBehaviors.insert(name).second)
                game::CAIVOReportManager::Get()->Select(report, reminder);
            return 0;
        }, condition);
    }
    // SetActive 0x4cdc30. Keep dormant scripts addressable by their
    // descriptor name without installing actions or markers at load.
    struct DeferredBehavior final : CScript {
        std::function<void()> bind;
        const char* Name() const override { return "DeferredBehavior"; }
        void OnActivate(bool on) override { if (on) bind(); }
    };
    const auto defer = [this](uint32_t name, bool active, std::function<void()> bind) {
        auto script = std::make_unique<DeferredBehavior>();
        script->crc = name;
        script->activeAtStart = active;
        script->bind = std::move(bind);
        AttachScript(std::move(script));
    };
    // CActivateObjective::Setup 0x2d6060 and OnActivateObjective 0x2d6670.
    auto* objectives = game::CObjectiveManager::Get();
    std::vector<uint32_t> states;
    for (const auto& goal : data.objectives)
        if (goal.state) states.push_back(goal.state);
    for (const auto& goal : data.objectives) {
        auto condition = combine(goal);
        if (!condition.e) continue;
        auto setup = [this, goal, condition, objectives, states] {
            const auto* locator = GetSpawnLocator(goal.locator);
            bool added = false;
            if (locator) added = objectives->AddObjective(goal.name, &locator->pos, goal.description, goal.brief);
            else {
                for (const auto* actor : game::CAIManager::Get()->AllSoldiers()) {
                    if (actor->name != goal.locator || !actor->body) continue;
                    added = objectives->AddObjectObjective(goal.name, &actor->body->curPos, goal.description, goal.brief);
                    break;
                }
            }
            if (!added && !locator) {
                for (const auto* vehicle : game::CAIManager::Get()->GetVehicleTargetList()) {
                    if (vehicle->actorName != goal.locator) continue;
                    added = objectives->AddObjectObjective(goal.name, nullptr, goal.description, goal.brief, goal.locator);
                    break;
                }
            }
            if (!added) return;
            CreateScriptAction(nullptr, goal.name, [this, objectives, states, name = goal.name,
                                                   exclusive = goal.exclusive, state = goal.state] {
                if (name && !completedBehaviors.insert(name).second) return 0;
                if (exclusive) objectives->DeActivateAllObjectives();
                objectives->ActivateObjective(name, false);
                for (const auto other : states)
                    SetManualTrigger(false, other);
                if (state) SetManualTrigger(true, state);
                return 0;
            }, condition);
        };
        if (goal.active) setup();
        else defer(goal.name, false, std::move(setup));
    }
    // CActivateStrikeCursor 0x2d7768, 0x2d7878. Listen for confirmation
    // only after the level's trigger list has enabled the target zone.
    for (const auto& strike : data.strikeCursors) {
        auto condition = combine(strike);
        if (!condition.e || !GetTriggerBox(strike.area) || !FindLevelTrigger(strike.target)) continue;
        CreateRegistration(ActionCRC("CActivateStrikeCursor::OnActivateCursor"),
                           [this, area = strike.area, target = strike.target] {
            auto* cursor = game::CMovementCursor::Get();
            cursor->supportArea = area;
            cursor->supportAvailable = true;
            cursor->supportRequested = false;
            cursor->supportCaller = 0;
            CreateScriptAction(nullptr, ActionCRC("CActivateStrikeCursor::OnCursorHit"), [this, target] {
                SetManualTrigger(true, target);
                return 0;
            }, CreateTrigger<CSpecialAssetTrigger>());
            return 0;
        }, condition);
    }
    // CResumeCinematic::OnResume 0x2d8ca8
    for (const auto& resume : data.resumeCinemas) {
        auto condition = combine(resume);
        if (condition) CreateScriptAction(nullptr, resume.name, [] {
            game::CCinematicManager::Get()->Continue();
            return 0;
        }, condition);
    }
    // CPermanentTrigger::OnActivate 0x2d85c0 gates by difficulty and
    // supplies a true condition when UseTriggerList is off.
    // CPermanentTrigger::OnTrigger 0x2d87c0 and OnSetTrigger 0x2d8820.
    for (const auto& setter : data.permanentTriggers) {
        const bool eligible = (hard ? setter.hard : setter.easy) && FindLevelTrigger(setter.target);
        auto condition = eligible ? combine(setter) : CCondition{};
        if (!condition.e && setter.active && !setter.cheat) continue;
        if (setter.update) {
            AttachScript(std::make_unique<CPermanentTrigger>(setter, condition));
            continue;
        }
        auto setup = [this, setter, condition] {
            if (setter.cheat && !cheatMode) return;
            CreateScriptAction(nullptr, setter.name, [this, target = setter.target, value = setter.value] {
                SetManualTrigger(value, target);
                return 0;
            }, condition, setter.delay);
        };
        if (setter.active && !setter.cheat) setup();
        else defer(setter.name, setter.active, std::move(setup));
    }
    for (const auto& point : data.savePoints) {
        const bool eligible = (hard ? point.hard : point.easy) && GetTriggerBox(point.box);
        auto gate = eligible ? combine(point) : CCondition{};
        if (gate.e || !point.active || point.cheat)
            AttachScript(std::make_unique<CActivateSave>(point, gate, resolve(point.disable)));
    }
    for (const auto& desc : data.triggeredCinemas) {
        auto condition = desc.root || GetTriggerBox(desc.box) ? combine(desc) : CCondition{};
        if (condition.e || !desc.active)
            AttachScript(std::make_unique<CActivateCinematic>(desc, condition, resolve(desc.kill)));
    }
    // CActivateCasevac::OnActivate 0x2d2430, OnRegister 0x2d2750.
    // Unregistration only listens after the station opens.
    for (const auto& station : data.stations) {
        if (!GetTriggerBox(station.box)) continue;
        auto gate = combine(station);
        auto disable = resolve(station.disable);
        CreateRegistration(ActionCRC("CActivateCasevac::OnRegister"), [this, station, disable] {
            game::CAISoldier* medic = nullptr;
            if (station.medic)
                for (auto* actor : game::CAIManager::Get()->AllSoldiers())
                    if (actor->name == station.medic) medic = actor;
            // Setup 0x2d23b8: CPropManager::FindGenericProp(AmmoBox + "_inst")
            game::CProp* box = station.ammoBox ? game::CPropManager::Get()->FindGenericProp(station.ammoBox) : nullptr;
            game::CMovementCursor::RegisterCasevac(station.box, medic, box, station.autoHeal, station.autoRefill,
                                                   station.ammoCount);
            if (disable) CreateScriptAction(nullptr, ActionCRC("CActivateCasevac::OnUnregister"), [box = station.box] {
                game::CMovementCursor::UnregisterCasevac(box);
                return 0;
            }, disable);
            return 0;
        }, gate);
    }
    // CEndGame::OnActivate 0x2d8128 snapshots the previous ending.
    // OnSetLose 0x2d8230 replaces it even for passive descriptors.
    for (const auto& loss : data.losses) {
        auto gate = combine(loss);
        if (!gate.e) continue;
        const auto restore = [this, clip = lossCinematic, delay = lossDelay] {
            lossCinematic = clip;
            lossDelay = delay;
            return 0;
        };
        const auto apply = [this, gate, restore, clip = loss.cinematic, delay = loss.delay,
                            immediate = loss.immediate] {
            lossCinematic = clip;
            lossDelay = delay;
            if (immediate) LoseMission(nullptr, clip, delay);
            // OnUnsetLose 0x2d82c8 waits for the condition to clear.
            CreateScriptAction(nullptr, ActionCRC("CEndGame::OnUnsetLose"), restore, !gate, delay);
            return 0;
        };
        const auto key = ActionCRC("CEndGame::OnSetLose");
        if (loss.immediate) CreateScriptAction(nullptr, key, apply, gate);
        else CreateRegistration(key, apply, gate);
    }
    // CWinBehavior::OnActivate 0x2d8e60 and OnStop 0x2d8f20.
    for (const auto& win : data.wins) {
        auto trigger = combine(win);
        if (!trigger.e) continue;
        CreateScriptAction(nullptr, CalcStrCRC("CWinBehavior::OnStop"), [next = win.nextLevel] {
            LoadNextCampaignMission(next);
            return 0;
        }, trigger);
    }
    for (const auto& desc : data.noGo) {
        if (!GetTriggerBox(desc.area)) continue;
        auto condition = combine(desc);
        if (!condition.e) continue;
        // CActivateCursor::OnActivate 0x2d4f60 registers the box as
        // an exit and marks the level complete only when its condition fires.
        if (desc.exitName) {
            CreateRegistration(desc.exitName, [this, area = desc.area, name = desc.exitName, hide = resolve(desc.hide)] {
                auto* cursor = game::CMovementCursor::Get();
                cursor->LevelComplete(true);
                cursor->AddExitTrigger([box = CBoxTrigger(area)](const scene::Vec3& p) { return box.PointInside(p); }, name);
                if (hide.e)
                    CreateScriptAction(nullptr, CalcStrCRC("CActivateCursor::OnHide"), [name] {
                        game::CMovementCursor::Get()->RemoveExitTrigger(name);
                        return 0;
                    }, hide);
                return 0;
            }, condition);
            continue;
        }
        game::CMovementCursor::NoGo zone{desc.area, desc.cinematic, desc.permanent, desc.eventCinematic};
        CreateRegistration(CalcStrCRC("CActivateCursor::OnActivate"), [this, zone, hide = resolve(desc.hide)] {
            game::CMovementCursor::Get()->AddNoGo(zone);
            if (hide.e)
                CreateScriptAction(nullptr, CalcStrCRC("CActivateCursor::OnHide"), [zone] {
                    game::CMovementCursor::Get()->RemoveNoGo(zone.area, zone.permanent);
                    return 0;
                }, hide);
            return 0;
        }, condition);
    }
}

// CExplosion::CreateExplosion 0x2b6438 queues the effect's adjusted position.
// The list is shared. Each CExplosionTrigger::Update 0x2fea78 tests the
// entire list before aging it, even on a match.
void CScriptManager::NotifyExplosion(const scene::Vec3& pos, float radius, int type) {
    // Local behavior triggers can appear and disappear during playback.
    if (HasExplosionListener(m_enabled)) m_explosions.push_back({pos, radius, type, 0.05f});
}

bool CScriptManager::TestExplosions(const scene::Vec3* center, float radius, int type, float dt) {
    bool matched = false;
    for (auto& event : m_explosions) {
        if (type == 7 && event.type == 6) event.type = 7;
        if (center && (type == -1 || type == event.type)) {
            const auto d = *center - event.pos;
            if (scene::Dot(d, d) < radius * radius + event.radius * event.radius) matched = true;
        }
        event.remaining -= dt;
    }
    std::erase_if(m_explosions, [](const auto& event) { return event.remaining <= 0; });
    return matched;
}

const CExpression* CScriptManager::FindLevelTrigger(uint32_t name) const {
    for (const auto& [crc, trigger] : m_levelTriggers)
        if (crc == name) return trigger.get();
    return nullptr;
}

// 0x2efb00 visits all enabled instances, including leaves without update refs.
int CScriptManager::SetManualTrigger(bool value, uint32_t name) {
    int count = 0;
    // The multimap preserves enable order for duplicate names. Entries
    // are weak so dropping the last script handle still removes the leaf.
    auto [it, end] = m_manual.equal_range(name);
    while (it != end) {
        if (auto trigger = it->second.lock()) {
            trigger->Set(value);
            ++count;
            ++it;
        } else {
            it = m_manual.erase(it);
        }
    }
    return count;
}

int CScriptManager::GetManualTrigger(uint32_t name, int& value) const {
    int count = 0, set = 0;
    auto [it, end] = m_manual.equal_range(name);
    for (; it != end; ++it)
        if (const auto trigger = it->second.lock(); trigger && trigger->enabled) {
            ++count;
            if (trigger->Evaluate()) ++set;
        }
    value = 0;
    if (!set) return count;
    if (set != count) return -1;
    value = set;
    return count;
}

CTrigger CScriptManager::CreateNamedTrigger(uint32_t name) const {
    if (auto trigger = ResolveTrigger({name}); trigger.e) return trigger;
    return CreateManualTrigger(false, true, name);
}

int CScriptManager::EnabledCount() const {
    int n = 0;
    for (const auto& w : m_enabled) n += !w.expired();
    return n;
}

// 0x2ede90: only expressions actively used by script conditions receive the message.
void CScriptManager::NotifyMoveActionDone(uint32_t team, int formation, const scene::Vec3& position,
                                          const scene::Vec3& facing) {
    for (const auto& weak : m_enabled) {
        const auto expression = weak.lock();
        if (expression && expression->updateRefs > 0) {
            if (auto* trigger = dynamic_cast<CAIMoveActionDoneTrigger*>(expression.get()))
                trigger->OnMoveDone(team, {formation, position, facing});
        }
    }
}

// 0x2ee110: MAICASEVAC to the expressions in use.
void CScriptManager::NotifyCasevac(game::CAITeam*, game::CAISoldier* soldier) {
    for (const auto& weak : m_enabled) {
        const auto expression = weak.lock();
        if (expression && expression->updateRefs > 0)
            if (auto* trigger = dynamic_cast<CCasevacTrigger*>(expression.get())) trigger->OnCasevac(soldier);
    }
}

// 0x2ee070: a kill clears the move completion after action cleanup has run.
void CScriptManager::NotifyActionsKilled(uint32_t actor) {
    for (const auto& weak : m_enabled) {
        const auto expression = weak.lock();
        if (expression && expression->updateRefs > 0) {
            if (auto* trigger = dynamic_cast<CAIMoveActionDoneTrigger*>(expression.get())) trigger->OnActionsKilled(actor);
        }
    }
}

// CreateScriptAction<T> (the template in each module): the callback looked up by its CRC, an action only when the
// condition holds an expression; the condition gets a reference and an update reference
void CScriptManager::CreateScriptAction(CScript* owner, uint32_t crc, Callback fn, const CCondition& cond, float delay) {
    if (!cond.e || !fn) return;
    auto a = std::make_unique<Action>();
    a->delay = delay;
    a->cond = cond;
    a->owner = owner;
    a->crc = crc;
    a->fn = std::move(fn);
    cond.e->AddUpdateRef();
    m_actions.push_back(std::move(a));
}

void CScriptManager::CreateRegistration(uint32_t crc, Callback fn, const CCondition& cond, CScript* owner) {
    if (!cond.e || !fn) return;
    CreateScriptAction(owner, crc, std::move(fn), cond);
    auto& action = *m_actions.back();
    action.registration = true;
    // A disarmed box can start listening again under its original key.
    if (!owner || !owner->crc) return;
    for (size_t i = 0; i < m_initial.size(); ++i)
        if (m_initial[i].owner == owner->crc && m_initial[i].callback == crc) {
            action.slot = i + 1;
            break;
        }
}

// An active registration has replaced its original action with its
// release listener (or stays installed for the rest of the mission).
// Carry the slot forward so a released station stays absent on reload.
CScriptManager::Action* CScriptManager::Install(Action& a) {
    const auto count = m_actions.size();
    a.fn();
    if (!a.slot) return nullptr;
    if (count == m_actions.size()) {
        m_initial[a.slot - 1].bound = true;
        return nullptr;
    }
    // The release is registered first. A cinema also registers OnPlay.
    auto* release = m_actions[count].get();
    release->slot = a.slot;
    release->release = true;
    return release;
}

// EXP1/EXP2 and ACTS (Save 0x2eda48, Load 0x2ed738). Level setup
// reconstructs the expression trees. Walk in operand order, retaining
// shared leaves instead of creating extra clocks on load.
static void ConditionLeaves(CExpression* e, std::vector<CTimerTrigger*>& timers,
                            std::vector<CManualTrigger*>& switches) {
    if (auto* timer = dynamic_cast<CTimerTrigger*>(e)) timers.push_back(timer);
    else if (auto* trigger = dynamic_cast<CManualTrigger*>(e)) switches.push_back(trigger);
    else if (auto* both = dynamic_cast<CExpAnd*>(e)) {
        ConditionLeaves(both->left.get(), timers, switches);
        ConditionLeaves(both->right.get(), timers, switches);
    } else if (auto* either = dynamic_cast<CExpOr*>(e)) {
        ConditionLeaves(either->left.get(), timers, switches);
        ConditionLeaves(either->right.get(), timers, switches);
    } else if (auto* neg = dynamic_cast<CExpNot*>(e)) ConditionLeaves(neg->child.get(), timers, switches);
}

void CScriptManager::TrackBehavior(CScript* host, uint32_t actor, uint32_t key, int waypoint, uint32_t method) {
    if (host == m_behaviorHost) m_behaviors[actor] = {key, waypoint, method};
}

std::vector<CScriptManager::ActionState> CScriptManager::SaveActions() const {
    auto states = m_initial;
    for (const auto& a : m_actions) {
        if (a->killed) continue;
        // CBehavior::LoadSave 0x2dce50. Activation actions are consumed
        // when the behavior starts. Its actor listeners now own the wait.
        if (!a->slot) {
            if (a->owner && a->owner == m_behaviorHost && m_behaviors.contains(a->crc)) {
                auto& saved = states.emplace_back();
                const auto [key, point, method] = m_behaviors.at(a->crc);
                saved.behavior = key;
                saved.waypoint = point;
                saved.owner = a->crc;
                saved.callback = method;
                // An uninterrupted path submits all its points at once.
                // The body owns the index until the last locator fires.
                const auto* move = GetActorMove(key);
                if (move && move->patrolPath && move->waypointDelay <= 0 && point >= 0 &&
                    method == ActionCRC("CMoveAlongPath::OnArrived")) {
                    for (auto* actor : game::CAIManager::Get()->AllSoldiers())
                        if (actor->name == a->crc && actor->body && actor->body->curWaypoint >= 0)
                            saved.waypoint += actor->body->curWaypoint;
                }
            } else if (dynamic_cast<CPermanentTrigger*>(a->owner) || dynamic_cast<CTechnicalVehicle*>(a->owner) ||
                       dynamic_cast<Lesson5*>(a->owner) || (a->owner && a->owner->ResumesActions())) {
                states.emplace_back().owner = a->owner->crc;
                states.back().callback = a->crc;
            } else continue;
            states.back().continuation = true;
        }
        auto& state = a->slot ? states[a->slot - 1] : states.back();
        state.pending = true;
        state.bound = a->release;
        state.accum = a->accum;
        std::vector<CTimerTrigger*> timers;
        std::vector<CManualTrigger*> switches;
        ConditionLeaves(a->cond.get(), timers, switches);
        for (auto* timer : timers) state.timers.push_back(timer->elapsed);
        for (auto* trigger : switches) state.switches.push_back(trigger->value);
    }
    return states;
}

void CScriptManager::RestoreActions(const std::vector<ActionState>& states) {
    const auto restore = [](Action* a, const ActionState& state) {
        a->fresh = false;
        a->accum = state.accum;
        std::vector<CTimerTrigger*> timers;
        std::vector<CManualTrigger*> switches;
        ConditionLeaves(a->cond.get(), timers, switches);
        if (timers.size() == state.timers.size())
            for (size_t i = 0; i < timers.size(); ++i) timers[i]->elapsed = state.timers[i];
        if (switches.size() == state.switches.size())
            for (size_t i = 0; i < switches.size(); ++i) switches[i]->Set(state.switches[i]);
    };
    const auto count = m_actions.size();
    for (size_t index = 0; index < count; ++index) {
        auto* a = m_actions[index].get();
        if (!a->slot) continue;
        const auto& key = m_initial[a->slot - 1];
        const auto it = std::find_if(states.begin(), states.end(), [&](const auto& state) {
            return !state.continuation && state.owner == key.owner && state.callback == key.callback &&
                   state.occurrence == key.occurrence;
        });
        if (it == states.end()) continue;
        if (it->bound && a->registration) {
            a->killed = true;
            a = Install(*a);
            if (!a) continue;
        } else if (!it->pending) {
            a->killed = true;
            continue;
        }
        restore(a, *it);
    }
    // Recreate the active phase only. Earlier callbacks may have fired
    // other scripts or changed an objective and must not run again.
    std::map<uint32_t, size_t> listeners;
    std::set<CScript*> resumed;
    for (const auto& state : states) {
        if (!state.continuation) continue;
        if (state.behavior) {
            if (!m_behaviorHost) continue;
            // The first behavior records used the actor as the callback
            // key and left the host unnamed.
            const auto unit = state.owner ? state.owner : state.callback;
            const auto method = state.owner ? state.callback : 0;
            auto [pos, first] = listeners.try_emplace(unit, m_actions.size());
            if (first) {
                const auto* move = GetActorMove(state.behavior);
                if (!move || move->unit != unit) continue;
                for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
                    if (actor->name != unit || !actor->body || !(actor->actorFlags & 2)) continue;
                    restoringBehaviors = true;
                    m_behaviorHost->StartActorBehavior(actor, state.behavior, state.waypoint, method);
                    restoringBehaviors = false;
                    break;
                }
            }
            const auto index = pos->second++;
            if (index < m_actions.size() && m_actions[index]->owner == m_behaviorHost &&
                m_actions[index]->crc == unit) restore(m_actions[index].get(), state);
        } else if (auto* lesson = dynamic_cast<Lesson5*>(GetScript(state.owner))) {
            const auto previous = m_actions.size();
            lesson->BindWait(state.callback, !state.switches.empty());
            if (m_actions.size() > previous) restore(m_actions.back().get(), state);
        } else if (auto* crew = dynamic_cast<CTechnicalVehicle*>(GetScript(state.owner))) {
            const auto previous = m_actions.size();
            crew->Resume(state.callback);
            if (m_actions.size() > previous) restore(m_actions.back().get(), state);
        } else if (auto* trigger = dynamic_cast<CPermanentTrigger*>(GetScript(state.owner))) {
            KillAllScriptActions(trigger);
            const auto previous = m_actions.size();
            trigger->Resume(state.callback);
            if (m_actions.size() > previous) restore(m_actions.back().get(), state);
        } else if (auto* script = GetScript(state.owner); script && script->ResumesActions()) {
            if (resumed.insert(script).second) script->ResumeActions();
        }
    }
    std::erase_if(m_actions, [&](const auto& a) {
        if (!a->killed) return false;
        Remove(*a);
        return true;
    });
}

// KillScriptAction<T>: the actions of this instance with this callback are marked; Update removes them
void CScriptManager::KillScriptAction(CScript* owner, uint32_t crc, bool all) {
    for (auto& a : m_actions) {
        if (a->owner != owner || a->crc != crc) continue;
        a->killed = true;
        if (!all) return;
    }
}

void CScriptManager::SetupAllBehaviors() {
    if (!m_behaviorHost) return;
    for (const auto& move : m_actorMoves)
        for (auto* actor : game::CAIManager::Get()->AllSoldiers())
            if (actor->name == move.unit && actor->body) m_behaviorHost->SetupBehavior(actor, move);
}

bool CScriptManager::DevStartBehavior(uint32_t key) {
    const auto* move = GetActorMove(key);
    // a name that is no actor behaviour: the level's manual trigger of that name is set
    if (!move) return SetManualTrigger(true, key) > 0;
    if (!m_behaviorHost) return false;
    for (auto* actor : game::CAIManager::Get()->AllSoldiers()) {
        if (actor->name != move->unit || !actor->body) continue;
        if (!(actor->actorFlags & 2)) SetHumanActive(actor, true);
        return m_behaviorHost->StartActorBehavior(actor, key);
    }
    return false;
}

void CScriptManager::KillAllScriptActions(CScript* owner) {
    for (auto& a : m_actions)
        if (a->owner == owner) a->killed = true;
}

std::vector<uint32_t> CScriptManager::PendingActions() const {
    std::vector<uint32_t> r;
    for (const auto& a : m_actions)
        if (!a->killed) r.push_back(a->crc);
    return r;
}

// 0x2f4a20: true keeps the action
bool CScriptManager::Process(Action& a, float dt) {
    if (a.cond.e->IsDisabled()) return true;
    if (a.cond.e->Evaluate()) {
        m_last = a.cond.e.get();  // SetLastExpression 0x2ef448
        a.accum += dt;
    } else if (a.accum > 0.0f) {
        a.accum += dt;
    }
    if (a.accum <= a.delay) return true;
    a.accum = 0.0f;
    static const bool traceOwners = std::getenv("FSW_TRACE_SCRIPT_OWNERS") != nullptr;
#ifdef __vita__
    // Avoid a synchronous memory-card write during the action loop when the log buffer flushes.
    const bool trace = vita::parts::traceScripts || traceOwners;
#else
    constexpr bool trace = true;
#endif
    const char* n = trace || fsw::cycle::devScript ? InvertCRC(a.crc) : nullptr;
    if (traceOwners)
        MMI::BootLog("script: t=%u v=%u %s owner=%u", ZeroTime::GetTimeMs(), unsigned(MMI::BOLTVBlankCount),
                     n ? n : "?", a.owner ? unsigned(a.owner->crc) : 0u);
    else if (trace)
        MMI::BootLog("script: t=%u v=%u %s", ZeroTime::GetTimeMs(), unsigned(MMI::BOLTVBlankCount), n ? n : "?");
    if (n && fsw::cycle::devScript) fsw::cycle::devScript(n);
    if (a.registration && a.slot) {
        Install(a);
        return false;
    }
    return a.fn() != 0;
}

void CScriptManager::Remove(Action& a) {
    if (a.cond) a.cond.e->RemUpdateRef();
}

// 0x2ee900: every enabled expression with update references
// takes its Update; then the actions in list order: a new one only loses its flag this time, a killed one goes, the
// others are processed (a false result removes them). The next action is read before the current one runs, so an
// action the last one creates waits for the next Update. Then CTrainingManager::Update.
void CScriptManager::Update(float dt) {
    clock += dt;
    // 0x2ee900 fills +0x1c0 before expressions run. During initial
    // Activate the count at +0x3c0 is still zero.
    FSW_VITA_TICK(Targets, game::CAIManager::Get()->GetHumanTargetList(m_humanTargets));
    if (m_humanTargets.size() > 128) m_humanTargets.resize(128);
#ifdef __vita__
    std::optional<vita::parts::Timer> part(std::in_place, vita::parts::Expressions);
#endif
    m_usedBoxGroups = 0;
    m_updatingExpressions = true;
    for (size_t i = 0; i < m_enabled.size();) {
        ExprPtr e = m_enabled[i].lock();
        if (!e) {
            m_enabled.erase(m_enabled.begin() + std::ptrdiff_t(i));
            continue;
        }
        if (e->updateRefs > 0 && e->IsEnabled()) e->value = e->Update(dt);
        ++i;
    }
    m_updatingExpressions = false;
#ifdef __vita__
    part.reset();
    part.emplace(vita::parts::Actions);
#endif
    for (size_t i = 0; i < m_actions.size();) {
        const bool last = i + 1 == m_actions.size();
        Action* a = m_actions[i].get();
        bool keep = true;
        if (a->fresh) a->fresh = false;
        else if (a->killed) keep = false;
        else keep = Process(*a, dt);
        if (!keep) {
            // (the callback may have added actions: find this one again)
            for (size_t j = 0; j < m_actions.size(); ++j) {
                if (m_actions[j].get() != a) continue;
                Remove(*a);
                m_actions.erase(m_actions.begin() + std::ptrdiff_t(j));
                if (j < i) --i;
                break;
            }
        } else {
            ++i;
        }
        if (last) break;
    }
#ifdef __vita__
    part.reset();
#endif
    FSW_VITA_TICK(Training, game::CTrainingManager::Get()->Update(dt));
}

// ---- control locks

namespace {
// CTargetCursor::Get()+0x44 (the target cursor is up), +0x40 its mode; CGrenadeCursor::Get()[0] (the grenade cursor),
// +0x37c its kind, +0x368 its target; MovementCursor()+0xd8 (the cursor is active), +0xdc its state
bool TargetCursorUp() { return game::CTargetCursor::Get()->active; }
bool GrenadeCursorUp() {
    return game::CameraInput().grenadeCursorActive;
}
bool MovementCursorActive() {
    return game::CMovementCursor::Get()->state != game::CMovementCursor::kStateOff;
}
// In team view FACING (8: R3, the keyboard's key) turns the team as Cross does, and with keyboard and mouse ACTION (9)
// opens the fire sector, the pad's Square (CHUDInactiveState::HandleButton). The PC's Lesson 1 waits for FACING by an
// action of its own (GetDigitalIndex 0x10234590 case 8 -> 0x1a, OnExpectFaceA 0x102a1890 unlocks it); here both keep
// the pad's numbers.
bool TeamView() { return game::CHUDCmd::Get()->State() == &game::CHUDInactiveState::s_Instance; }
bool KeyboardTeamView() { return game::kbm::KeyboardPointer() && TeamView(); }
}  // namespace

// 0x2ef518: THUDButtonID (CHUDCmd's remapped button 1..14) and THUDButtonEvent (1 up, 2 repeat, 3 up after a hold;
// only 1 and 2 count) -> TUIActionID, -1 for none
int CScriptManager::GetDigitalIndex(int button, int event) {
    const bool up = event == 1, repeat = event == 2;
    if (!up && !repeat) return -1;
    switch (button) {
    case 1: return kActDPadUp;
    case 2: return kActDPadDown;
    case 3: return kActDPadLeft;
    case 4: return kActDPadRight;
    case 6: return TargetCursorUp() ? kActButton6Target : kActButton6;
    case 7: return kActL3;
    case 8: return TeamView() ? kActMoveCursor : kActR3;
    case 9:
        if (KeyboardTeamView()) return kActButton11;
        if (GrenadeCursorUp()) {
            const auto& cursor = game::CHUDCmd::Get()->grenade;
            if (cursor.count) targetPos = cursor.points[cursor.count - 1];
            const int item = game::CHUDDPad::Get()->grenadeItem;
            return item >= 1 && item <= 3 ? kActGrenade1 + item - 1 : -1;
        }
        if (TargetCursorUp() && game::CTargetCursor::Get()->kind == 7) {
            targetPos = game::CTargetCursor::Get()->GetTargetPos();
            return kActTargetFire;
        }
        if (MovementCursorActive() && game::CMovementCursor::Get()->mode == game::CMovementCursor::kModeTarget)
            return kActCursorAtWaypoint;
        if (TargetCursorUp()) return repeat ? kActTargetRepeat : kActTargetPress;
        if (MovementCursorActive()) return repeat ? kActMoveCursorRepeat : kActMoveCursorHold;
        return kActMoveCursor;
    case 10: return repeat ? kActButton10Repeat : kActButton10;
    case 11: return repeat ? kActButton11Repeat : kActButton11;
    case 12: return repeat ? kActSwitchTeamRepeat : kActSwitchTeam;
    case 13: return kActR2;
    case 14: return kActL2;
    default: return -1;
    }
}

// 0x2ef7c0: THUDAxes 1 left stick (the cursor's when the grenade or target cursor is up), 2 right stick, 3 R1, 4 L1
int CScriptManager::GetAnalogIndex(int axes) const {
    switch (axes) {
    case 1: return GrenadeCursorUp() || TargetCursorUp() ? kActLeftStickCursor : kActLeftStick;
    case 2: return kActRightStick;
    case 3: return kActR1;
    case 4: return kActL1;
    default: return -1;
    }
}

// QoL: a lesson locks both ways out of the GPS while it speaks about it. Lesson 3 locks them for the M203 as well and
// waits for the grenade cursor. Who has the GPS open by then leaves it with the held Square that he is told to press, if
// a recon flight can be had just now; hands in a headset have no such key and stood there for ever. With nobody speaking
// and no recon to ask for, the GPS closes.
bool CScriptManager::KeepsGPSForNothing() const {
    return game::CHUDCmd::Get()->State() == &game::CHUDGPSState::s_Instance && m_lock[kActR2] && m_lock[kActButton10] &&
           m_lock[kActButton11] && game::CCinematicManager::Get()->IsDone();
}

// 0x2ef860: with the locks on, the action becomes the last digital one; a locked action plays the refusal sound, puts
// "button locked" (or "movement locked" for the cursor's hold while +0xbb) into the info text for half a second, and
// moves to +0xd4 (+0xd0 becomes 0x20)
bool CScriptManager::GetDigitalIsLocked(int button, int event) {
    if (!locksOn) return false;
    const int index = GetDigitalIndex(button, event);
    if (index == -1) return false;
    lastDigital = index;
    if (m_lock[index] && (index == kActR2 || index == kActButton10) && KeepsGPSForNothing()) return false;
    if (m_lock[index]) {
        CScript::PlaySoundControlled(CalcLowerCRC("Menu::hud_cancel"));  // uGpffffad04 (CUIMisc's setup)
        const char* key = lastDigital == kActMoveCursorHold && movementLockedText ? "code.info.movement_locked"
                                                                                  : "code.info.button_locked";
        game::HUDInfoText().SetForeText(LocationGetString(CalcStrCRC(key)), 0.5f);
        lockedTried = lastDigital;
        lastDigital = kActButton6Target;
    }
    return m_lock[index] != 0;
}

// 0x2ef980: an unlocked analog action becomes the last analog one when it matters: R1 while held (CHUDCmd +0x114
// bit 5), the cursor's stick out of the dead zone, L1 while held (bit 7), the right / left stick out of the dead zone
bool CScriptManager::GetAnalogIsLocked(int axes, bool outside) {
    if (!locksOn) return false;
    const int index = GetAnalogIndex(axes);
    if (index == -1) return false;
    if (!m_lock[index]) {
        const uint32_t hf = game::CHUDCmd::Get()->flags;
        if (((hf >> 5) & 1) && index == kActR1) lastAnalog = kActR1;
        else if (outside && index == kActLeftStickCursor) lastAnalog = kActLeftStickCursor;
        else if (((hf >> 7) & 1) && index == kActL1) lastAnalog = kActL1;
        else if (outside && (index == kActRightStick || index == kActLeftStick)) lastAnalog = index;
    }
    return m_lock[index] != 0;
}

// 0x2efa70 (unlocking the left stick also drops CHUDCmd's Cross-held bit 0x4000)
void CScriptManager::LockInput(int id, bool locked) {
    locksOn = true;
    if (id < 0 || id >= kActCount) return;
    m_lock[id] = locked;
    if (!locked && id == kActLeftStick) game::CHUDCmd::Get()->flags &= ~0x4000u;
}

// 0x2efad0
void CScriptManager::LockAll(bool locked) {
    locksOn = locked;
    std::memset(m_lock, locked ? 1 : 0, sizeof m_lock);
}

// ---- level data

// 0x2efd90. Repeated requests still update the map but the saved
// locator list contains each block once.
void CScriptManager::BlockEdge(uint32_t point, bool block) {
    const auto* locator = GetSpawnLocator(point);
    if (!locator) return;
    game::CAICellmap::Get()->BlockEdge(locator->pos, block);
    auto it = std::find(m_blockedEdges.begin(), m_blockedEdges.end(), point);
    if (block && it == m_blockedEdges.end()) m_blockedEdges.push_back(point);
    if (!block && it != m_blockedEdges.end()) m_blockedEdges.erase(it);
}

// 0x2eed80: a locator whose name holds "ghost_wall" puts a ghost wall on the nearest edge of its cell
// (CAICellmap::BlockEdge(position, true, true): CHavokManager::AddGhostWall only, the AI edge stays open)
void CScriptManager::AddSpawnLocator(const scene::Mat4& m, uint32_t crc) {
    CSpawnLocator l;
    l.pos = {m.m[3][0], m.m[3][1], m.m[3][2]};
    l.dir = {m.m[0][0], m.m[0][1], m.m[0][2]};
    l.crc = crc;
    m_spawns.push_back(l);
    const char* name = InvertCRC(crc);
    if (name && std::strstr(name, "ghost_wall")) game::CAICellmap::Get()->BlockEdge(l.pos, true, true);
}

void CScriptManager::AddPath(CPath p) { m_paths.push_back(std::move(p)); }

const game::LevelActorMove* CScriptManager::GetActorMove(uint32_t crc) const {
    for (const auto& move : m_actorMoves)
        if (move.name == crc) return &move;
    return nullptr;
}

const game::LevelActorMove* CScriptManager::GetDownChange(uint32_t unit) const {
    for (const auto& move : m_actorMoves)
        if (move.unit == unit && move.downDelay >= 0) return &move;
    return nullptr;
}

// 0x2ef458. The original also receives the formation facing but tests only position.
bool CScriptManager::GetMovementIsValid(const scene::Vec3& position, int cursorType) const {
    if (!movementRestricted) return true;
    const auto& rule = movementRules[game::CHUDCmd::Get()->GetCurrTeam() != 1];
    if (rule.type == 0x12) return true;
    return rule.type == cursorType && rule.box && CBoxTrigger(rule.box).PointInside(position);
}

void CScriptManager::AddTriggerBox(const game::LevelTriggerBox& box) { m_triggerBoxes.push_back(box); }

const game::LevelTriggerBox* CScriptManager::GetTriggerBox(uint32_t crc) const {
    for (const auto& box : m_triggerBoxes)
        if (box.nameCrc == crc) return &box;
    return nullptr;
}

// 0x2eef68 / 0x2ef000: the list from its head (the first added)
const CSpawnLocator* CScriptManager::GetSpawnLocator(uint32_t crc) const {
    for (const CSpawnLocator& l : m_spawns)
        if (l.crc == crc) return &l;
    return nullptr;
}
const CSpawnLocator* CScriptManager::GetSpawnLocator(const char* name) const {
    return GetSpawnLocator(CalcStrID(name));
}

// 0x2ef178 / 0x2ef210 (from the head as well)
const CPath* CScriptManager::GetPath(uint32_t crc) const {
    for (const CPath& p : m_paths)
        if (p.crc == crc) return &p;
    return nullptr;
}
const CPath* CScriptManager::GetPath(const char* name) const { return GetPath(CalcStrID(name)); }

}  // namespace fsw::script
