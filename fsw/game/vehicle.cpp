// Chapter vehicle movement. The mission supplies a 30 Hz pose
// stream in its memory file system. Playback starts immediately or when its trigger expression is satisfied.
#include "game/objects.h"
#include "scene/det_math.h"

#include "game/cinematic.h"
#include "game/camera.h"
#include "game/physics.h"
#include "script/script.h"
#include "sound/sound_engine.h"
#include "game/hud_designators.h"
#include "game/scene_manager.h"
#include "effects/particles.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <limits>
#include <string>

#include "game/ai.h"
#include "game/ai_tuning.h"
#include "game/weapon.h"
#include "game/ai_cellmap.h"
#include "game/input_map.h"
#include "game/players.h"
#include "main/settings.h"
#include "interface/crc.h"
#include "managers/random_manager.h"
#include "script/script_manager.h"
#include "mmi/system.h"
#include "script/triggers.h"
#include "ui/profile.h"
#include "utility/zero_file.h"

namespace fsw::game {

// CVehicle::GetRadius 0x127c10 calls hkShape::getBoundingSphere 0x3808a8.
// Use the loaded rigid body where the factory reuses one. Otherwise
// the constructors build two translated boxes in vehicle space.
float CVehicle::ShapeRadius(const char* type, const std::vector<int>& indices,
                            const std::vector<LevelHavokShape>& shapes) {
    if (!type) return 0;
    using scene::Vec3;
    Vec3 lo{}, hi{};
    bool empty = true;
    const auto include = [&](Vec3 p) {
        if (empty) lo = hi = p;
        empty = false;
        lo = {std::min(lo.x, p.x), std::min(lo.y, p.y), std::min(lo.z, p.z)};
        hi = {std::max(hi.x, p.x), std::max(hi.y, p.y), std::max(hi.z, p.z)};
    };
    const auto diagonal = [&] { return .5f * std::sqrt(scene::Dot(hi - lo, hi - lo)); };
    const auto pairRadius = [&](Vec3 a, Vec3 halfA, Vec3 b, Vec3 halfB) {
        include(a - halfA);
        include(a + halfA);
        include(b - halfB);
        include(b + halfB);
        return diagonal();
    };
    // CHavokManager::CreateVehicle 0x18b178 (ReusesDescriptorBody / ConstructorBoxes)
    if (!indices.empty() && ReusesDescriptorBody(type)) {
        for (int index : indices) {
            const auto& shape = shapes.at(size_t(index));
            if (shape.type == 0) {
                const Vec3 h = shape.halfExtents;
                for (float x : {-h.x, h.x})
                    for (float y : {-h.y, h.y})
                        for (float z : {-h.z, h.z}) include(scene::TransformPoint({x, y, z}, shape.transform));
            } else if (shape.type == 1) {
                const Vec3 extent{shape.radius, shape.radius, shape.radius};
                include(shape.transform.Translation() - extent);
                include(shape.transform.Translation() + extent);
            } else if (shape.type == 3) {
                for (const auto& vertex : shape.vertices) include(scene::TransformPoint(vertex, shape.transform));
            }
        }
        return diagonal();
    }
    const auto boxes = ConstructorBoxes(type);
    if (boxes.size() == 2)
        return pairRadius(boxes[0].frame.Translation(), boxes[0].half, boxes[1].frame.Translation(), boxes[1].half);
    return 0;
}

bool CVehicle::ReusesDescriptorBody(const char* type) {
    if (!type) return false;
    std::string name(type);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return name.find("technical") != std::string::npos || name.find("tank") != std::string::npos ||
           name.find("train") != std::string::npos;
}

// CHavokManager::CreateVehicle 0x18b178's classes. Only Bradley is case sensitive.
std::vector<BodyHull::Primitive> CVehicle::ConstructorBoxes(const char* type) {
    if (!type) return {};
    using scene::Vec3;
    std::string name(type);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    const auto has = [&](const char* part) { return name.find(part) != std::string::npos; };
    const auto pair = [](Vec3 a, Vec3 halfA, Vec3 b, Vec3 halfB) {
        std::vector<BodyHull::Primitive> boxes(2);
        boxes[0].frame = scene::PoseMatrix({0, 0, 0, 1}, a);
        boxes[0].half = halfA;
        boxes[1].frame = scene::PoseMatrix({0, 0, 0, 1}, b);
        boxes[1].half = halfB;
        return boxes;
    };
    if (has("technical"))  // 0x1424f0
        return pair({0, .1f, 0}, {2.4f, .4f, 1.2f}, {.4f, .35f, 0}, {.5f, .7f, 1.2f});
    if (has("tank")) {  // 0x140460
        if (has("bmp"))
            return pair({0, .2f, 0}, {3, .6f, 1.5f}, {0, .75f, 0}, {.7f, .3f, .7f});
        if (std::strstr(type, "Bradley"))
            return pair({0, .1f, 0}, {3, .8f, 1.5f}, {-.5f, 1.25f, 0}, {.9f, .57f, .9f});
        return pair({.4f, 0, 0}, {3, .45f, 1.5f}, {.1f, .75f, 0}, {1, .45f, 1});
    }
    if (has("truck")) {  // 0x1467e8
        if (has("flatbed"))
            return pair({-1.5f, .6f, 0}, {2.4f, .5f, 1.5f}, {2.4f, .9f, 0}, {1.5f, 1.2f, 1.4f});
        if (has("m923"))
            return pair({-1, .3f, 0}, {3.5f, 1.2f, 1.6f}, {2.9f, -.3f, 0}, {1.4f, .75f, 1.6f});
    }
    return {};
}

CReconChopper* CReconChopper::current = nullptr;

CReconChopper::~CReconChopper() {
    for (auto& r : rotors)
        if (r.loop) r.loop->Stop(true);
    if (current == this) current = nullptr;
}

// 0x130bd0, hidden until a request.
bool CReconChopper::InitInstance(ZeroWorld& w, const LevelProp& r) {
    if (!CAnimProp::InitInstance(w, r)) return false;
    if (!bones.empty()) {
        if (bones.front() >= 0 && bones.front() != node) w.SetLocal(bones.front(), scene::Mat4{});
        bones.front() = node;
    }
    heliRoot = w.Find(node, CalcStrCRC("heli_root"));
    static constexpr const char* names[] = {
        "kiowa_translation", "kiowa_bank_left", "kiowa_left_loop", "kiowa_lloop_straight",
        "kiowa_bank_right", "kiowa_right_loop", "kiowa_rloop_straight"
    };
    for (size_t i = 0; i < std::size(flight); ++i) {
        const int index = set ? set->Find(CalcStrCRC(names[i])) : -1;
        flight[i] = index >= 0 ? &set->anims[size_t(index)] : nullptr;
    }
    w.NodeAt(node).flags |= 2;
    if (r.nameCrc == CalcStrCRC("VH_Recon")) current = this;
    return true;
}

// CSpecialAssetManager::CreateReconPass 0x1a1618.
bool CReconChopper::CreateReconPass(const scene::Vec3& pos) {
    const auto* locator = script::CScriptManager::Get()->GetSpawnLocator("LCRecon_Start");
    return current && locator && current->FlyIn(locator->pos, pos);
}

static float ClipDistance(const scene::Animation& clip) {
    const auto& track = clip.tracks.front();
    const auto delta = scene::TrackPosition(track, 1) - scene::TrackPosition(track, 0);
    return std::sqrt(scene::Dot(delta, delta));
}

// FlyIn 0x1315e0. GPS requests take the right bank and two circuits.
// The first translation starts separately, before the queued translations.
bool CReconChopper::FlyIn(scene::Vec3 start, scene::Vec3 target, int circuits) {
    for (const auto* clip : {flight[0], flight[4], flight[5], flight[6]})
        if (!clip || clip->duration <= 0 || clip->tracks.empty()) return false;
    if (circuits > 0) target.y = start.y;
    const auto delta = target - start;
    const float distance = std::sqrt(scene::Dot(delta, delta));
    const float stride = ClipDistance(*flight[0]);
    if (!(stride > 0 && distance > 0) || !std::isfinite(distance)) return false;
    const int metres = int(distance);
    const int approach = int(float(metres) / stride);
    destination = target;
    direction = scene::Normalize(delta);
    origin = target - direction * (float(approach) * stride);
    pending.assign(size_t(std::max(1, approach)), Approach);
    pending.push_back(Bank);
    pending.insert(pending.end(), size_t(std::max(1, circuits)), Orbit);
    if (circuits > 0) FlyAway(metres);
    phase = Approach;
    elapsed = 0;
    scanned = reported = false;
    world->NodeAt(node).flags &= ~2u;
    ApplyFlightPose();
    // Get3DSource, parented to the chopper, CSoundSource::Play (+0xe4 cleared)
    auto* sound = CSoundEngine::Get();
    auto& r = rotors.emplace_back();
    r.source = sound->Get3DSource();
    r.source->position = world->World(node).Translation();
    r.loop = sound->PlayControlledOn(r.source, CalcStrCRC("Vehicles::heli_loop_recon"), -1, true);
    return true;
}

// 0x131c20. A scripted pass keeps its last circuit queued until the
// mission appends the straightening clip and the departure translations.
void CReconChopper::FlyAway(int metres) {
    if (pending.empty() || pending.back() != Orbit) return;
    pending.push_back(Straighten);
    pending.insert(pending.end(), size_t(std::max(0, metres / 10)), Depart);
}

void CReconChopper::ApplyFlightPose() {
    const auto& clip = *flight[phase == Depart ? 0 : phase - 1];
    const float t = std::min(1.0f, elapsed / clip.duration);
    scene::EvaluatePose(*set, clip, nullptr, t, 0, nullptr, 1, &pose);
    const auto& root = clip.tracks.front();
    scene::Mat4 frame;
    frame.m[0][0] = direction.z;
    frame.m[0][2] = -direction.x;
    frame.m[2][0] = direction.x;
    frame.m[2][2] = direction.z;
    frame.m[3][0] = origin.x;
    frame.m[3][1] = origin.y;
    frame.m[3][2] = origin.z;
    const auto local = scene::PoseMatrix(scene::TrackRotation(root, t), scene::TrackPosition(root, t));
    world->SetLocal(node, scene::Mul(local, frame));
}

// Update 0x131028. Only the first completed circuit refreshes the GPS.
// StartAnimation 0x1314e8 resets the clock before this tick's pose step.
void CReconChopper::Update(float dt) {
    if (phase == Hidden) return;
    const auto& clip = *flight[phase == Depart ? 0 : phase - 1];
    if (elapsed + dt >= clip.duration) {
        if (pending.empty()) {
            elapsed = clip.duration;
            ApplyFlightPose();
            phase = Hidden;
            world->NodeAt(node).flags |= 2;
            // l5next keeps the 3D loop active at the final position.
            MoveRotors();
            return;
        }
        if (phase == Orbit) {
            if (!scanned) coop::ForEachView([&] { CHUDDesignatorManager::Get()->ReconArea(destination); });
            scanned = true;
        } else {
            if (phase == Depart && !reported) {
                CCinematicManager::Get()->StartCinematic(script::FindCharacterByRole(4, 0x61404271u),
                                                         CalcStrCRC("I_ReconDone"), false, false, nullptr, 1, false, true);
                reported = true;
            }
            origin = origin + direction * ClipDistance(clip);
        }
        phase = pending.front();
        if (pending.size() > 1 || phase != Orbit) pending.pop_front();
        elapsed = 0;
    }
    elapsed += dt * CPhysicsManager::TimeScale();
    ApplyFlightPose();
    MoveRotors();
}

void CReconChopper::MoveRotors() {
    for (auto& r : rotors) CSoundEngine::Get()->MoveSource(*r.source, world->World(node).Translation());
}

// CFSWRaycastVehicle::Playback 0x13eef0, UpdateStreamPlaybackCompressedStream
// 0x13f698. Each unchanged channel retains the preceding frame's value.
bool CVehicle::Playback(const char* name) {
    const auto* file = ZeroFile::FindMemFile(name);
    if (!file || file->size < 6) return false;
    CBitStream bits(file->size);
    std::memcpy(bits.Data().data(), file->data, file->size);
    const bool compressed = bits.Read32Bits() == 0x46565354;
    // Playback 0x13eef0 rewinds headerless streams and counts complete 0x220-bit frames.
    if (!compressed) bits.SeekBit(0);
    const size_t count = compressed ? bits.ReadBits(16) : bits.Remaining() / 0x220;
    size_t remaining = bits.Remaining();
    if (!count || count > remaining / 3) return false;
    auto readFloat = [&bits]() {
        const uint32_t word = bits.Read32Bits();
        float value;
        std::memcpy(&value, &word, sizeof value);
        return value;
    };
    std::vector<StreamFrame> poses;
    StreamFrame pose{};
    for (size_t i = 0; i < count; ++i) {
        if (!compressed) {
            // UpdateStreamPlaybackOldStream 0x13f518 uses the position
            // and rotation from four vectors following the steering word.
            pose.steering = readFloat();
            pose.pos = {readFloat(), readFloat(), readFloat()};
            bits.Read32Bits();
            pose.rot = {readFloat(), readFloat(), readFloat(), readFloat()};
            bits.SeekBit(bits.Position() + 8 * 32);
            poses.push_back(pose);
            continue;
        }
        if (remaining < 3) return false;
        remaining -= 3;
        if (bits.ReadBit()) {
            if (remaining < 32) return false;
            remaining -= 32;
            pose.steering = readFloat();
        }
        if (bits.ReadBit()) {
            if (remaining < 96) return false;
            remaining -= 96;
            pose.pos = {readFloat(), readFloat(), readFloat()};
        }
        if (bits.ReadBit()) {
            if (remaining < 128) return false;
            remaining -= 128;
            pose.rot = {readFloat(), readFloat(), readFloat(), readFloat()};
        }
        poses.push_back(pose);
    }
    legacyStream = !compressed;
    streamName = CalcStrCRC(name);
    frames = std::move(poses);
    elapsed = 0;
    MMI::BootLog("Vehicle playback: %s, %zu poses", name, frames.size());
    return true;
}

// CBehaviorVehicle::SetupTriggerFromParsed 0x2de9d8 folds in list order.
// An unbound operand must never become true through negation.
static bool Triggered(const std::vector<LevelTriggerTerm>& terms, float dt) {
    bool result = true;
    for (const auto& term : terms) {
        bool value;
        if (term.downTarget) {
            const CAISoldier* target = nullptr;
            for (const auto* actor : CAIManager::Get()->GetHumanTargetList())
                if (actor->name == term.downTarget) {
                    target = actor;
                    break;
                }
            if (target) value = script::CDownTrigger(target).Update(dt);
            else if (CPropManager::Get()->FindGenericProp(term.downTarget))
                value = script::CDownTrigger(term.downTarget).Update(dt);
            else return false;
        } else if (script::CScriptManager::Get()->GetTriggerBox(term.name)) {
            value = script::CBoxTrigger(term.name).Update(dt);
        } else if (const auto* trigger = script::CScriptManager::Get()->FindLevelTrigger(term.name)) {
            value = trigger->Evaluate();
        } else {
            return false;
        }
        if (term.flags & 1) value = !value;
        if (&term == &terms.front()) result = value;
        else if (term.flags & 2) result = result && value;
        else if (term.flags & 4) result = result || value;
    }
    return result;
}

// Finish 0x27e148 releases the action's contacts. The copied point,
// timeout and current turn belong to the vehicle and survive replacement.
void CVehicle::ClearOrder() {
    bmp.reset();
    bmpConditions.clear();
    lastEnteredBox.reset();
    bmpExplosion.reset();
    recoveryElapsed.reset();
    directPoint.reset();
    threatTracker.SetVehicleOrder(0);
    active = {};
}

CVehicle::BMPState CVehicle::SaveBMP() const {
    BMPState state;
    if (!bmp) return state;
    state.active = true;
    state.name = bmp->name;
    state.recovery = recoveryElapsed;
    state.rotation = rotationElapsed;
    return state;
}

// On the PS2 the loaded CVehBMP keeps its active bit and its triggers (OnActivate does not run again on a load); here
// the behaviour the level starts with is replaced by the saved one. The conditions are read again on the next update.
bool CVehicle::RestoreBMP(const BMPState& state) {
    if (!state.active) {
        bmp.reset();
        bmpConditions.clear();
        lastEnteredBox.reset();
        bmpExplosion.reset();
        recoveryElapsed.reset();
        rotationElapsed = 0;
        return true;
    }
    if (!bmp || bmp->name != state.name) {
        const auto it = std::find_if(bmpScripts.begin(), bmpScripts.end(),
                                     [&](const LevelVehicleBMP& b) { return b.name == state.name; });
        if (it == bmpScripts.end()) return false;
        ActivateBMP(*it);
    }
    recoveryElapsed = state.recovery;
    rotationElapsed = state.rotation;
    return true;
}

// FireBulletFX 0x138338, mode 3. Only the SAW can start mid-burst.
CVehicle::SoundCues CVehicle::EffectSound(uint32_t type, bool first) {
    if (type == 0x742eded2)
        return {CalcLowerCRC("Weapons::wpn_saw_loop"), CalcLowerCRC("Weapons::wpn_saw_end")};
    if (!first) return {};
    if (type == 0x124b3899)
        return {CalcLowerCRC("Weapons::wpn_tech_gun_loop"), CalcLowerCRC("Weapons::wpn_tech_gun_end")};
    if (type == 0xcc84ca49)
        return {CalcLowerCRC("Weapons::wpn_machinegun_heavy_loop"), CalcLowerCRC("Weapons::wpn_machinegun_heavy_tail")};
    return {};
}

CVehicle::~CVehicle() {
    StopEffectSound(false);
    StopSounds();
}

// CFSWRaycastVehicle::SetupSounds 0x13e0e8: nothing for Chapter3_2's armoured SUV (its script plays the peel-out and
// drive-away cues instead)
void CVehicle::SetupSounds(uint32_t accel, uint32_t drives, const char* parameter, bool loop) {
    if (CSettings::Get()->levelCRC == CalcStrCRC("Chapter3_2") && world &&
        world->NodeAt(node).nameCrc == CalcStrCRC("VH_ArmoredSuburban_01_inst"))
        return;
    accelCue = accel;
    drivesCue = drives;
    soundLoop = loop;
    speedName.assign(parameter, std::min<size_t>(std::strlen(parameter), 0x1f));
}

void CVehicle::Activate() {
    actorFlags |= 2u;
    if (world && node >= 0) world->NodeAt(node).flags &= ~2u;
    if (aiCell) aiCell->SetActive(true);
    repin = true;
}

void CVehicle::DeActivate() {
    actorFlags &= ~2u;
    if (world && node >= 0) world->NodeAt(node).flags |= 2u;
    if (aiCell) aiCell->SetActive(false);
    StopSounds();
}

void CVehicle::SetScriptActive(bool on) {
    if (scriptActive == on) return;
    if (on) Activate();
    else DeActivate();
    scriptActive = on;
}

void CVehicle::Kill() {
    StopEffect();
    StopSounds();
    accelCue = drivesCue = 0;
    out = true;
    CreateSmoke();
}

void CVehicle::CreateSmoke() {
    if (!smokeParticles || smoke || !world || node < 0) return;
    smoke = effects::ParticleManager::Get()->CreateEffect(smokeParticles,
        [w = world, n = node] { return w->World(n); }, scene::Mat4{});
    if (!smoke) return;
    smoke->EnableEnvironmentCollisions(1);
    smoke->EnableWindsEx(0xfffffffbu, 0.5f);
    smokeCreated = true;
}

// 0x13e180: the drive loop stopped (at once) and released, the source taken off the vehicle and released
void CVehicle::StopSounds() {
    if (engineSound) engineSound->Stop(false);
    engineSound.reset();
    engineSource.reset();
}

// CFSWRaycastVehicle::UpdateSound 0x13e358
void CVehicle::UpdateSound(const scene::Vec3& velocity, float dt) {
    // (UpdateVisual 0x13d2e8 counts +0x360 while the body is active or a stream plays; the port's body is the stream)
    const float horizontal = std::sqrt(velocity.x * velocity.x + velocity.z * velocity.z);
    activeFrames = StreamPlaying() || horizontal > 0 ? activeFrames + 1 : 0;
    // the object's +0x18 bit 33 (hidden)
    if (!world || node < 0 || (world->NodeAt(node).flags & 2)) {
        StopSounds();
        return;
    }
    auto* engine = CSoundEngine::Get();
    if (!engine->IsSetUp()) return;
    const float speed = horizontal / 10.0f;
    const auto position = world->World(node).Translation();
    bool start = true;
    if (!soundLoop && speed < .01f) {
        // a train standing: its sounds stop after a second
        soundTime += dt;
        if (1.0f < soundTime) StopSounds();
        start = false;
    }
    if (start) {
        // The 64-bit loads at 0x13e47c/0x13e49c test both cue IDs.
        if (!accelCue && !drivesCue) return;
        // the camera's distance (ZeroVideo gp-0x5880 +0xd0: the view's camera; split screen: the nearer view)
        float distance2 = std::numeric_limits<float>::max();
        coop::ForEachView([&] {
            const auto d = CCameraManager::Get()->CurrentMatrix().Translation() - position;
            distance2 = std::min(distance2, scene::Dot(d, d));
        });
        if (2500.0f < distance2) {
            StopSounds();
            return;
        }
        // (GetStreamLoad 0x164ae8 is always 0: the 30 m limit under stream load never applies)
        if (!engineSource) engineSource = engine->Get3DSource();
        engine->MoveSource(*engineSource, position);
        if (engineSound && !engineSound->bolt) engineSound.reset();  // (the controller's +0x2c: its sound ended)
        if (!engineSound) {
            if (!soundLoop && accelCue && !engine->PlayOn(engineSource, accelCue, -1.0f, true)) accelCue = 0;
            if (drivesCue) {
                engineSound = engine->PrepareControlledOn(engineSource, drivesCue, -1.0f, true);
                if (!engineSound) {
                    drivesCue = 0;
                } else {
                    engineSound->SetParameter(speedName.c_str(), 0.0f);
                    engineSound->Play();
                }
            }
        }
        if (!soundLoop) {
            soundTime = 0;
        } else if (4 <= activeFrames && .05f < speed) {
            // setting off: the acceleration after more than 0.05 s slower
            if (accelCue && .05f < soundTime && !engine->PlayOn(engineSource, accelCue, -1.0f, true)) accelCue = 0;
            soundTime = 0;
        } else {
            soundTime += dt;
        }
    }
    if (!engineSound || speedName.empty()) return;
    // the speed parameter follows min(speed, 1) at 1 per second
    const float target = std::clamp(speed, 0.0f, 1.0f);
    if (std::abs(speedParam - target) < dt) speedParam = target;
    else speedParam += speedParam > target ? -dt : dt;
    engineSound->SetParameter(speedName.c_str(), speedParam);
    if (speed <= .1f) return;
    // 0.33 - min(distance to the camera, 50) / 100 of rumble (CCameraManager's camera 1, each view's own pad)
    coop::ForEachView([&] {
        const auto d = CCameraManager::Get()->CurrentMatrix().Translation() - position;
        const float strength = .33f - std::min(std::sqrt(scene::Dot(d, d)), 50.0f) / 100.0f;
        if (0.0f < strength) CInputMapManager::Get()->StartLinearFallofRumble(strength * .1f, 3.0f, strength, 3.0f);
    });
}

// StopSound 0x139fc0 samples GetWorldPos again for the tail.
void CVehicle::StopEffectSound(bool playTail) {
    if (!effectLoop) return;
    effectLoop->Stop(true);
    effectLoop.reset();
    if (playTail && effectTail)
        CSoundEngine::Get()->PlayControlledAt(effectTail, -1, world->World(node).Translation());
    effectTail = 0;
}

// Kill 0x1289e0 also calls CancelFire 0x125410.
void CVehicle::StopEffect() {
    StopEffectSound(true);
    ClearOrder();
    idleHeading.reset();
    anchor = -1;
    firingPoint.reset();
    firingActor = nullptr;
    firingAtVehicle = false;
    firingTime = 0;
    firstRound = false;
}

void CVehicle::StartEffect() {
    anchor = world->Find(node, CalcStrID("CannonBarrelFlash"));
    if (anchor < 0) anchor = world->Find(node, CalcStrID("cannon"));
    idleHeading.reset();
    pointPhase = PointPhase::Waiting;
    forcePoint = allowTurn = false;
    pointShots = 0;
    duration = delay = 0;
}

// CVehicleScript::PointFire 0x304d10 replaces the current action.
// Setup 0x27de78 copies the position, independent of the static path timer.
void CVehicle::PointFire(scene::Vec3 position, bool forced, bool turns, int shots) {
    ClearOrder();
    directPoint = position;
    StartEffect();
    forcePoint = forced;
    allowTurn = turns;
    pointShots = shots;
    MMI::BootLog("Vehicle point: unit %08x pivot %d anchor %d goal %.3f %.3f %.3f",
                 actorName, pivot, anchor, position.x, position.y, position.z);
}

// CAIVehiclePointFireAction::Update 0x27e190 checks PointIsForward
// (0x253ed8) before asking for a left or right turn. CTechnical::StartLTurn
// 0x121f98 maps both variants of each side to the same pre-recorded turn.
void CVehicle::TryLTurn(scene::Vec3 target) {
    if (!crew || StreamPlaying()) return;
    const auto pose = world->World(node);
    const auto forward = pose.Row(0);
    auto delta = target - pose.Translation();
    delta.y = 0;
    if (scene::Dot(forward, scene::Normalize(delta)) >= CAITuning::Get()->scanningFovdot) return;
    const bool right = forward.x * delta.z - forward.z * delta.x < 0;
    if ((right ? forward.z : forward.x) >= -.66f) return;
    if (Playback(right ? "chp1_1_technical_04.stream" : "chp1_1_technical_03.stream"))
        CSoundEngine::Get()->PlayOnReleased3DSource(CalcStrCRC("CinemaFX::ch4_1tech_squeal"), -1, pose.Translation());
}

// CVehStatic::OnAttack 0x2d1640 resolves the script name first, then
// retries with the instance suffix. Keep the ID across actor list changes.
static uint32_t ResolveVehicleOrder(uint32_t id) {
    auto* ai = CAIManager::Get();
    const auto soldiers = ai->GetHumanTargetList();
    auto exists = [&](uint32_t key) {
        for (auto* soldier : soldiers)
            if (soldier->name == key) return true;
        for (auto* vehicle : ai->GetVehicleTargetList())
            if (vehicle->actorName == key) return true;
        return false;
    };
    if (exists(id)) return id;
    const auto* name = InvertCRC(id);
    if (!name) return 0;
    const auto instance = CalcStrCRC((std::string(name) + "_Inst").c_str());
    return exists(instance) ? instance : 0;
}

// CVehStatic::OnFireAtNextPoint 0x2d18e0, CAIVehiclePointFireAction::Update
// 0x27e190. Advance before looking up the first locator, wrapping at the end.
void CVehicle::UpdateEffects(float dt) {
    // CVehStatic::OnActivate 0x2d1588 creates a three-second CTimerTrigger.
    // OnFireAtNextPoint resets it independently of the point action.
    constexpr float pointTime = 3.f;
    for (auto& effect : pending) {
        // CVehStatic::OnAttack 0x2d1640. A cease request can have
        // neither a target nor a duration. Consume it only on activation.
        if (effect.cease) {
            if (!Triggered(effect.triggers, dt)) continue;
            effect = {};
            ClearOrder();
            continue;
        }
        if (!effect.path) continue;
        if (!Triggered(effect.triggers, dt)) continue;
        auto* scripts = script::CScriptManager::Get();
        const bool location = scripts->GetPath(effect.path) || scripts->GetSpawnLocator(effect.path);
        uint32_t target = 0;
        if (!location && !effect.group) {
            target = ResolveVehicleOrder(effect.path);
            if (!target) {
                effect = {};
                continue;
            }
        }
        ClearOrder();
        active = effect;
        effect = {};
        StartEffect();
        if (!location) {
            // The group mask identifies an unlocked order. OnAttack does
            // not pass it to Setup. LateSetup initially faces (0, 0, 1).
            threatTracker.SetVehicleOrder(target);
            directPoint = scene::Vec3{0, 0, 1};
            duration = active.minLength;
            continue;
        }
        waypoint = 0;
        pointElapsed = pointTime;
        if (anchor >= 0) MMI::BootLog("Vehicle effect: unit %08x path %08x anchor %d", active.unit, active.path, anchor);
    }
    // UpdateFiring 0x126230 ticks the vehicle's +0x254 timer before
    // checking for an active order. Replacing the order leaves it running.
    interval -= dt;
    firingTime -= dt;
    scene::Vec3 position;
    const CAISoldier* actor = nullptr;
    bool vehicleTarget = false;
    bool ready = true;
    if (directPoint) {
        position = *directPoint;
        // Setup 0x27de78 stores the force flag separately from the point.
        // Without it the locator sets the initial turn only, even when no
        // actor or group was named in the order.
        std::optional<scene::Vec3> contact;
        if (forcePoint) {
            contact = position;
        } else {
            // LateSetup 0x27dff8 turns toward the box. Update 0x27e190
            // uses the root for the axis but the eye for the contact ray.
            const auto root = world->World(node).Translation();
            const auto eye = root + scene::Vec3{0, 2, 0};  // GetEyePos 0x49b5b8
            const auto* selected = bmp
                ? threatTracker.ChooseThreatInArc(bmp->fovDot, scene::Normalize(position - root), eye)
                : threatTracker.ChooseThreat();
            if (selected) {
                contact = selected->lastKnown;
                actor = selected->target;
                vehicleTarget = selected->vehicle != nullptr;
            }
        }
        ready = false;
        if (pointPhase == PointPhase::Waiting) {
            if (contact) pointPhase = PointPhase::Acquired;
        } else if (pointPhase == PointPhase::Acquired) {
            pointPhase = PointPhase::Tracking;
        } else if (contact) {
            position = *contact;
            if (allowTurn) TryLTurn(position);
            ready = true;
        } else {
            pointPhase = PointPhase::Waiting;
        }
        // Loss returns to state zero without another LateSetup.
        if (!ready && (idleHeading || pivot < 0)) {
            if (idleHeading) TurnTo(*idleHeading, dt);
            if (!idleHeading || heading == *idleHeading) UpdateFiring();
            return;
        }
    } else {
        if (!active.path || anchor < 0) return;
        auto* scripts = script::CScriptManager::Get();
        const auto* path = scripts->GetPath(active.path);
        const auto* point = scripts->GetSpawnLocator(active.path);
        if (!point && (!path || path->locators.empty())) return;
        // CTimerTrigger checks the previous elapsed time before adding dt.
        if (pointElapsed >= pointTime) {
            if (path && !path->locators.empty()) waypoint = (waypoint + 1) % path->locators.size();
            pointElapsed = 0;
            duration = active.minLength;
            delay = 0;
        } else {
            pointElapsed += dt;
        }
        // OnFireAtNextPoint prefers the spawn if both lookups succeed.
        position = point ? point->pos : path->locators[waypoint].pos;
    }
    // The action clock runs even while the child is turning. A nonpositive
    // initial duration means continuous playback until the script replaces it.
    auto sample = [](float base, float limit) {
        return base + (limit - base) * CRandomManager::Get()->GetAIRand()->GetRandCentered();
    };
    if (delay > 0) {
        delay -= dt;
        if (delay <= 0) duration = sample(active.minLength, active.maxLength);
    }
    bool playing = delay <= 0;
    if (playing && duration > 0 && (duration -= dt) <= 0) {
        delay = sample(active.minWait, active.maxWait);
        playing = false;
    }
    // Fire 0x125458 records the request even while the turn is in progress.
    // The vehicle owns the copied point independently of the contact list.
    if (ready && playing && pointShots >= 0) {
        firingPoint = position;
        firingActor = actor;
        firingAtVehicle = vehicleTarget;
        if (firingTime <= 0) firstRound = true;
        // Update 0x27e190: each CVehicle::Fire counts down +0x44; at zero the action ends: no new request, the
        // vehicle's own request keeps firing its burst through UpdateFiring (-1: spent)
        if (pointShots > 0 && --pointShots == 0) pointShots = -1;
    }
    if (pivot >= 0) {
        const auto delta = position - world->World(node).Translation();
        if (delta.x == 0 && delta.z == 0) return;
        const float goal = Zero_atan2(-delta.z, delta.x);
        idleHeading = goal;  // The turn survives cancellation of the point action.
        TurnTo(goal, dt);
        if (heading != goal) return;
    }
    UpdateFiring();
}

// TakeHit 0x129320 counts even a zero-damage impact on a tactical vehicle.
void CVehicle::TakeBulletHit(int, scene::Vec3) {
    if (damageMask & 2) ++bulletHits;
}

// UpdateFiring 0x126230 only checks expiry after a settled turn. The
// first emission starts the timeout, even if the contact has since gone.
void CVehicle::UpdateFiring() {
    if (!firingPoint || anchor < 0 || effectPeriod <= 0) return;
    if (interval <= 0) {
        // AttachToVehicle 0x137628 has no human owner and uses the vehicle
        // anchor as its muzzle. UpdateFiring sets mode 3 and variance 15.
        CWeapon weapon;
        weapon.typeCrc = effectItem;
        weapon.coverDamageScale = effectDamageScale;
        weapon.fireMode = 3;
        const auto origin = world->World(anchor).Translation();
        CAISoldier* target = nullptr;
        if (firingActor) {
            for (auto* soldier : CAIManager::Get()->AllSoldiers())
                if (soldier == firingActor) target = soldier;
        }
        weapon.UseVehicleRound(origin, *firingPoint, *this, target, firstRound, firingAtVehicle);
        // FireBulletFX's muzzle light (GetVehiclePtr set): the weapon object's cull bits read off the vehicle's own
        // object here, as the port's vehicle weapon has no object of its own
        CWeapon::MuzzleLight(muzzleLight, origin, true, CWeapon::HiddenOrCulled(world, node));
        // The temporary 3D source stays at the vehicle root sampled
        // on start. The controller survives action replacement.
        if (!effectLoop && CSoundEngine::Get()->IsSetUp()) {
            const auto cues = EffectSound(effectItem, firstRound);
            if (cues.loop) {
                RecordCRCName(cues.loop, "Weapons::");
                RecordCRCName(cues.tail, "Weapons::");
                effectLoop = CSoundEngine::Get()->PlayControlledAt(cues.loop, -1, world->World(node).Translation());
                effectTail = cues.tail;
            }
        }
        interval = effectPeriod;
        if (firstRound) firingTime = interval * 18.f + .5f;
        firstRound = false;
    }
    if (firingTime < 0) {
        firingPoint.reset();
        StopEffectSound(true);
    }
}

void CVehicle::TurnTo(float goal, float dt) {
    if (heading == goal || pivot < 0) return;
    heading = StepHeading(heading, goal, turnRate, dt);
    // UpdateAiming 0x1254a8 expresses the world yaw in parent space.
    // Preserve the pivot offset even on a translated or tilted parent.
    const auto& child = world->NodeAt(pivot);
    scene::Mat4 inverse, yaw;
    if (child.parent >= 0) scene::Inverse(world->World(child.parent), &inverse);
    yaw.m[0][0] = yaw.m[2][2] = scene::det::Cos(heading);
    yaw.m[2][0] = scene::det::Sin(heading);
    yaw.m[0][2] = -yaw.m[2][0];
    auto local = scene::Mul(yaw, inverse);
    for (int i = 0; i < 3; ++i) local.m[3][i] = child.local.m[3][i];
    world->SetLocal(pivot, local);
}

// OnActivate 0x2cfdb8 installs a fresh timer and independent conditions.
// The list is retained even for a script activated directly by OnFinish.
void CVehicle::ActivateBMP(const LevelVehicleBMP& behavior) {
    ClearOrder();
    bmp = behavior;
    bmpConditions.assign(behavior.triggers.size(), false);
    bmpExplosion = script::CreateTrigger<script::CExplosionTrigger>(
        LevelExplosionTrigger{0, behavior.unit, 3.f, -1}).e;
    bmpExplosion->AddUpdateRef();
    rotationElapsed = 0;
}

// OnRotateTurret 0x2d00e8 resets the timer before testing the conditions.
// Aim 0x1253d8 takes a direction, independent of the vehicle's translation.
void CVehicle::UpdateBMP(float dt) {
    // OnAttackTriggerChange 0x2d0288 rearms each individual leaf for
    // its opposite value. ResetMe 0x2d0210 resets both timers on any edge.
    auto* manager = script::CScriptManager::Get();
    bool changed = false, occupied = false;
    const LevelTriggerBox* selected = nullptr;
    const LevelTriggerBox* fallback = nullptr;
    for (size_t i = 0; i < bmpConditions.size(); ++i) {
        const auto name = bmp->triggers[i].name;
        const auto* trigger = manager->FindLevelTrigger(name);
        const auto* box = manager->GetTriggerBox(name);
        const bool value = box ? script::CBoxTrigger(name).Update(dt) : trigger && trigger->Evaluate();
        if (box && value) {
            if (!bmpConditions[i]) lastEnteredBox = i;
            if (lastEnteredBox == i) selected = box;
            fallback = box;
        }
        changed |= value != bmpConditions[i];
        bmpConditions[i] = value;
        occupied |= value;
    }
    // OnExplosion 0x2d0698 starts DownTime independently of the idle
    // timer. OnRecover 0x2d0730 re-enters the condition change callback.
    const bool interrupted = bmpExplosion && bmpExplosion->Evaluate();
    if (interrupted) {
        bmpExplosion.reset();  // the script action returns false and is removed
        recoveryElapsed = 0;
    } else if (recoveryElapsed) {
        if (*recoveryElapsed >= bmp->downTime) {
            recoveryElapsed.reset();
            changed = true;
        } else {
            *recoveryElapsed += dt;
        }
    }
    if (interrupted || (changed && !occupied)) {
        directPoint.reset();
    }
    if (changed) {
        rotationElapsed = 0;
        if (recoveryElapsed) recoveryElapsed = 0;
        // A positive expression updates +0x210. A negated expression
        // (exit) leaves it alone. If that box is empty, the last true
        // box in list order supplies the point without replacing +0x210.
        if (!interrupted && fallback) {
            const auto* box = selected ? selected : fallback;
            directPoint = box->transform.Translation() + scene::Vec3{0, .5f, 0};
            StartEffect();
        }
    } else if (rotationElapsed >= 6.f) {
        rotationElapsed = 0;
        if (!occupied) {
            auto* random = CRandomManager::Get()->GetMissionRand();
            const float x = random->GetRandCentered();
            const float z = random->GetRandCentered();
            idleHeading = Zero_atan2(-z, x);
        }
    } else {
        rotationElapsed += dt;
    }
}

// UpdateAiming 0x1254a8 tests the tolerance before stepping, even on overshoot.
float CVehicle::StepHeading(float current, float goal, float rate, float dt) {
    const float error = SubtractAngles(current, goal);
    if (std::abs(error) < .01f) return goal;
    return current + (error < 0 ? rate : -rate) * dt;
}

void CVehicle::BindBehaviors(const LevelData& level, const LevelVehicle& vehicle) {
    // InitInstance 0x124e68 seeds the angles from the child's world X axis.
    pivot = world->Find(node, CalcStrCRC("Turret"));
    if (pivot < 0) pivot = world->Find(node, CalcStrCRC("vh_bradley_01|turret"));
    if (pivot >= 0) heading = VectorAngle2D(world->World(pivot).Row(0));
    turnRate = vehicle.turnRate;
    // InitInstance resolves the first matching descriptor. UpdateFiring
    // uses mode 3, so GetBulletRate returns the descriptor interval.
    effectItem = vehicle.weaponType;
    effectPeriod = 0;
    if (effectItem) {
        for (const auto& descriptor : level.weapons) {
            if (descriptor.typeCrc != effectItem) continue;
            effectDamageScale = descriptor.coverDamageScale;
            if (descriptor.rate > 0) effectPeriod = 60.f / descriptor.rate;
            break;
        }
    }
    for (const auto& behavior : level.vehicleBMPs) {
        if (behavior.unit != actorName) continue;
        if (behavior.name) bmpScripts.push_back(behavior);
        if (behavior.enabled) ActivateBMP(behavior);
    }
    for (const auto& move : level.vehicleMoves) {
        if (move.unit != actorName) continue;
        if (move.enabled) moves.push_back(move);
        if (move.name) moveScripts.push_back(move);
    }
    for (const auto& effect : level.vehicleEffects) {
        if (effect.unit != actorName) continue;
        if (effect.enabled) pending.push_back(effect);
        if (effect.name) effectScripts.push_back(effect);
    }
}

// CVehicle::LoadSave 0x127f38 and CBehaviorVehicle::LoadSave 0x2de270.
// Only save descriptor identities. A consumed stream must stay absent.
CVehicle::PlaybackState CVehicle::SavePlayback() const {
    PlaybackState state;
    if (StreamPlaying()) {
        state.stream = streamName;
        state.seconds = elapsed;
        state.next = nextScript;
        state.manual = completion;
    }
    for (const auto& move : moves) state.moves.push_back({move.name, move.triggers.empty()});
    for (const auto& effect : pending)
        if (effect.cease || effect.path) state.effects.push_back({effect.name, effect.triggers.empty()});
    return state;
}

void CVehicle::RestorePlayback(const PlaybackState& state) {
    auto restore = [](auto& queue, const auto& descriptors, const auto& requests) {
        queue.clear();
        for (auto request : requests) {
            const auto it = std::find_if(descriptors.begin(), descriptors.end(),
                                        [&](const auto& d) { return d.name == request.name; });
            if (it == descriptors.end()) continue;
            queue.push_back(*it);
            if (request.immediate) queue.back().triggers.clear();
        }
    };
    restore(moves, moveScripts, state.moves);
    restore(pending, effectScripts, state.effects);
    frames.clear();
    if (!state.stream) return;
    for (const auto& move : moveScripts) {
        if (CalcStrCRC(move.stream.c_str()) != state.stream) continue;
        if (Playback(move.stream.c_str())) {
            elapsed = state.seconds;
            nextScript = state.next;
            completion = state.manual;
        }
        break;
    }
}

// CVehPlaybackStream::OnFinish 0x2d11c0 changes behavior before
// setting Manual. ChangeBehavior 0x2deec0 activates the target directly.
bool CVehicle::ChangeBehavior(uint32_t name) {
    const auto named = [name](const auto& item) { return item.name == name; };
    const auto move = std::find_if(moveScripts.begin(), moveScripts.end(), named);
    const auto effect = std::find_if(effectScripts.begin(), effectScripts.end(), named);
    if (move != moveScripts.end() || effect != effectScripts.end()) {
        ClearOrder();
        if (move != moveScripts.end()) {
            std::erase_if(moves, named);
            moves.insert(moves.begin(), *move);
            moves.front().triggers.clear();
        } else {
            std::erase_if(pending, named);
            pending.push_back(*effect);
            pending.back().triggers.clear();
        }
        return true;
    }
    if (const auto it = std::find_if(bmpScripts.begin(), bmpScripts.end(), named); it != bmpScripts.end()) {
        ActivateBMP(*it);
        return true;
    }
    return false;
}

void CVehicle::FinishPlayback() {
    if (nextScript) {
        ChangeBehavior(nextScript);
        nextScript = 0;
    }
    if (completion) {
        script::CScriptManager::Get()->SetManualTrigger(true, completion);
        completion = 0;
    }
}

void CVehicle::UpdatePlayback(float dt) {
    UpdateEffects(dt);
    // An action may have ended while a request was still pending.
    // Let playback advance the turn only after applying its stream pose.
    const bool idle = !directPoint && !active.path;
    const auto finishTurn = [this, dt] {
        if (idleHeading) TurnTo(*idleHeading, dt);
        if (!idleHeading || heading == *idleHeading) UpdateFiring();
    };
    if (bmp) {
        if (idle) finishTurn();
        UpdateBMP(dt);
    }
    // An empty expression starts immediately. Remove each attempted move exactly once.
    for (auto it = moves.begin(); it != moves.end();) {
        if (!Triggered(it->triggers, dt)) {
            ++it;
            continue;
        }
        const bool started = Playback(it->stream.c_str());
        if (started) {
            nextScript = it->next;
            completion = it->manual;
        }
        it = moves.erase(it);
        if (started) break;
    }
    if (frames.empty()) {
        if (!bmp && idle) finishTurn();
        return;
    }
    elapsed += dt;
    const float frame = elapsed * 30.0f - 1.0f;
    if (frame < 0) {
        if (!bmp && idle) finishTurn();
        return;
    }
    const size_t last = frames.size() - 1;
    const size_t i = std::min(size_t(frame), last);
    auto pose = frames[i];
    if (i < last) {
        const auto& next = frames[i + 1];
        const float weight = frame - float(i);
        if (!legacyStream) pose.steering += (next.steering - pose.steering) * weight;
        const auto delta = next.pos - pose.pos;
        if (scene::Dot(delta, delta) < 100) pose.pos = pose.pos + delta * weight;
        pose.rot = scene::Interpolate(pose.rot, next.rot, weight);
    }
    // OldStream 0x13f518 writes the angle directly. CompressedStream
    // 0x13f698 slews at 0.8 radians/s and halves the remaining error.
    const float change = pose.steering - steering;
    const float step = .8f * dt;
    if (legacyStream) steering = pose.steering;
    else steering += std::abs(change) < step ? change * .5f : std::copysign(step, change);
    const auto matrix = wheels.KeyFrame(world->NodeAt(node).local, scene::PoseMatrix(pose.rot, pose.pos), legacyStream);
    const auto displacement = matrix.Translation() - world->NodeAt(node).local.Translation();
    world->SetLocal(node, matrix);
    // UpdateStream 0x13f268 calls SyncTurret 0x1226e0 after applying
    // the pose. Use the stream's linear speed for the moving-body test.
    // A turn already underway keeps its goal until the child catches up.
    if (pivot >= 0 && !bmp && idle && dt >= .001f) {
        const float threshold = .1f * dt;
        if ((!idleHeading || heading == *idleHeading) &&
            scene::Dot(displacement, displacement) > threshold * threshold) {
            const auto forward = world->World(node).Row(0);
            if (forward.x != 0 || forward.z != 0) idleHeading = VectorAngle2D(forward);
        }
    }
    if (!bmp && idle) finishTurn();
    // (the cell follows through CProp::Update's cell part in CVehicle::Update, not here)
    if (i == last) {
        frames.clear();
        FinishPlayback();
    }
}
}  // namespace fsw::game
