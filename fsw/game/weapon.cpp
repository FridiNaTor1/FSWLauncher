#include "dev_switch.h"
#include "game/rifle.h"
#include "game/weapon.h"

#include "effects/laser_aim.h"
#include "game/scene_manager.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>

#include "mmi/controller.h"
#include "mmi/system.h"
#include "utility/zero_file.h"

#include "effects/camera_gfx.h"
#include "effects/effects_manager.h"
#include "game/ai.h"
#include "game/ai_cellmap.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/input_map.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/rules_manager.h"
#include "interface/crc.h"
#include "main/settings.h"
#include "managers/cheat_code_manager.h"
#include "managers/random_manager.h"
#include "sound/sound_engine.h"

namespace fsw::game {

namespace {
// ZeroObject +0x18 bit 33 (= +0x1c bit 1): hidden
constexpr uint32_t kHidden = 2;

// CWeapon::InitInstance's switch on the type: the ammunition kind (+0x188) and the clip (+0x18c)
struct AmmoOfType {
    uint32_t type;
    int kind, clip;
};
constexpr AmmoOfType kAmmo[] = {
    {0x13346d8fu, 1, 1},    {0xadbd6e0cu, 2, 1},    {0x7bac92f6u, 3, 1},    {0x34aa3671u, 4, 1},
    {0xb9e462c8u, 6, 1},    {0x0879ebbau, 7, 1},    {0xe1ff9411u, 5, 0xb4}, {0x215dff0fu, 5, 0x1e},
    {0xbdf93bb2u, 5, 0x1e}, {0x69f06a2cu, 5, 0x1e}, {0xab99537cu, 0, 0xb4}, {0x3d5c0e39u, 0, 0xb4},
    {0x8dea7abau, 0, 0x1e}, {0xc6cf8dc3u, 0, 0x1e}, {0xe4e3865eu, 0, 0x1e}, {0x2b2b4a49u, 0, 0x1e},
    {0x44ee7983u, 0, 0x1e},
};
// AddWeaponDescriptor: the grenade types that get a master weapon (+0x48 ..)
constexpr uint32_t kGrenadeMasters[5] = {0x13346d8fu, 0xadbd6e0cu, 0x7bac92f6u, 0xb9e462c8u, 0x0879ebbau};
}  // namespace

CWeapon::LaserHandle::~LaserHandle() {
    if (link) link->weapon = nullptr;
}

CSceneLight* CWeapon::LightHandle::Get() const {
    return light && generation == CSceneManager::LightGeneration() ? light : nullptr;
}

void CWeapon::LightHandle::Drop() {
    CSceneManager::Release(Get());
    light = nullptr;
}

bool CWeapon::HiddenOrCulled(ZeroWorld* w, int node) {
    if (!w || node < 0) return true;
    const auto& n = w->NodeAt(node);
    const auto& scene = w->Scene();
    return (n.flags & 11) != 0 || (scene.cull && !scene.BoundVisible(w->World(node).Translation(), n.radius));
}

void CWeapon::MuzzleLight(LightHandle& held, const scene::Vec3& muzzle, bool vehicle, bool hiddenOrCulled) {
    if (hiddenOrCulled) {
        held.Drop();
        return;
    }
    if (CSceneLight* l = held.Get()) {
        CSceneManager::Restart(l, muzzle);
        return;
    }
    static const float kSoldier[4] = {1.0f, 0.6f, 0.2f, 1.0f}, kVehicle[4] = {1.0f, 0.8f, 0.4f, 1.0f};
    CSceneLight* l = vehicle ? CSceneManager::Get()->CreateDynamicLight(kVehicle, muzzle, 7.0f, 0.1f)
                             : CSceneManager::Get()->CreateDynamicLight(kSoldier, muzzle, 1.75f, 0.2f);
    CSceneManager::AddRef(l);
    held.light = l;
    held.generation = CSceneManager::LightGeneration();
}

void CWeapon::InitInstance(ZeroWorld& w, const LevelWeapon& d) {
    node = w.LoadMesh(-1, d.meshCrc, true);
    if (node < 0) return;
    fireInterval = 60.0f / d.rate;
    coverDamageScale = d.coverDamageScale;
    hitProbabilityScale = d.hitProbabilityScale;
    typeCrc = d.typeCrc;
    w.NodeAt(node).nameCrc = d.typeCrc;
    w.SetLocal(node, scene::Mat4{});
    muzzle = w.Find(node, CalcStrID("muzzle"));
    shell = w.Find(node, CalcStrID("shell"));
    projectile = w.Find(node, CalcStrID("projectile"));
    // the muzzle flash and shell ejection points: shown, without a mesh (AttachObject<ZeroMesh>(+0x18, null))
    for (int o : {muzzle, shell}) {
        if (o < 0) continue;
        w.NodeAt(o).flags &= ~kHidden;
        w.NodeAt(o).mesh = -1;
    }
    // the laser sight's object, likewise, and its CLaserAim (into CEffectsManager's effect list)
    if (laser) laser->weapon = nullptr;
    laser.link = nullptr;
    if (const int l = w.Find(node, CalcStrID("laser")); l >= 0) {
        w.NodeAt(l).flags &= ~kHidden;
        w.NodeAt(l).mesh = -1;
        laser.link = effects::LaserAim::Create(this, &w, l);
    }
    for (const AmmoOfType& a : kAmmo)
        if (a.type == typeCrc) ammoKind = a.kind, clipSize = a.clip;
    if (clip > clipSize) clip = clipSize;
    // the grenade kinds (1..3) and 0x879ebba: +0xa0 bit 1; otherwise the projectile object is hidden for the
    // 0xb9e462c8 / 0x34aa3671 types and shown for the rest
    if ((ammoKind >= 1 && ammoKind <= 3) || typeCrc == 0x0879ebbau) {
        objectFlags |= 2;
    } else if (projectile >= 0) {
        if (typeCrc == 0xb9e462c8u || typeCrc == 0x34aa3671u)
            w.NodeAt(projectile).flags |= kHidden;
        else
            w.NodeAt(projectile).flags &= ~kHidden;
    }
    // the M4's grenade launcher only on the M203 type; the same for the MGM4
    if ((d.meshCrc == CalcStrCRC("M4") && typeCrc != 0x2b2b4a49u) ||
        (d.meshCrc == CalcStrCRC("GB_prp_MGM4_01") && typeCrc != 0x8dea7abau)) {
        if (const int g = w.Find(node, CalcStrID("grenade")); g >= 0) w.Detach(g);
    }
}

void CWeapon::ChangeOwner(ZeroWorld& w, CHuman* o) {
    if (owner != o) StopFireSound(false);
    owner = o;
    if (!o || node < 0) return;
    // (+0x194: the owner's AI actor, for the firing code)
    gunJoint = w.Find(o->node, CalcStrCRC("sld1_ac_gun_joint"));
    if (w.NodeAt(node).parent >= 0) {
        w.Detach(node);
        w.SetLocal(node, scene::Mat4{});
    }
    if (gunJoint >= 0) w.Attach(node, gunJoint);
}

scene::Vec3 CWeapon::DistortBullet(const scene::Vec3& from, const scene::Vec3& to, float variance,
                                  bool throughSmoke) const {
    if (throughSmoke || CPhysicsManager::TraceParticles(from, to)) variance += 10.0f;
    if (variance <= 0.0f) return to;

    const scene::Vec3 ray = to - from;
    const float length = std::sqrt(scene::Dot(ray, ray));
    const float scale = variance / 100.0f;
    const float horizontalScale = bulletType == 2 ? scale * 5.0f : scale;
    ZeroRandom& random = *CRandomManager::Get()->GetProjectileRand();
    const auto offset = [&random, length](float axisScale) {
        return random.GetRandCentered() * axisScale * length * 0.25f;
    };
    return {to.x + offset(horizontalScale), to.y + offset(scale), to.z + offset(horizontalScale)};
}

CWeapon::BulletTrace CWeapon::TraceBullet(const scene::Vec3& origin, const scene::Vec3& target, float variance,
                                         bool throughSmoke) const {
    const scene::Vec3 direction = scene::Normalize(target - origin);
    const scene::Vec3 from = origin + direction * 1.5f;
    const scene::Vec3 to = DistortBullet(from, target + direction * 100.0f, variance, throughSmoke);
    BulletTrace trace;
    trace.hit = CHavokUtils::CastRay(from, to, &trace.material, &trace.end, &trace.normal, nullptr, 3, &trace.body,
                                     &trace.solverHit);
    if (trace.hit && (trace.material & 0xffffu) != 0xffffu) {
        const auto& physics = *CHavokManager::Get();
        trace.hitNode = trace.body >= 0 ? physics.Bodies()[size_t(trace.body)].node
                                       : physics.GetOrderedObject(trace.material);
    }
    if (!trace.hit) {
        trace = {};
        trace.end = from + direction * 400.0f;
    }
    return trace;
}

// CStationaryWeapon::InitInstance 0x13a2c8 and Setup 0x13a3c0.
// Scene roots retain the instance name, independent of the type and mesh.
bool CStationaryWeapon::InitInstance(ZeroWorld& w, const LevelStationaryWeapon& record) {
    const auto& d = record.weapon;
    root = w.LoadMesh(-1, d.meshCrc, true);
    if (root < 0) return false;
    world = &w;
    stationary = true;
    instanceName = record.name;
    w.NodeAt(root).nameCrc = record.name;
    w.SetLocal(root, record.matrix);
    typeCrc = d.typeCrc;
    fireInterval = 60.f / d.rate;
    coverDamageScale = d.coverDamageScale;
    hitProbabilityScale = d.hitProbabilityScale;
    CSceneManager::Get()->AddSceneObject(w, root, 2);
    body = w.Find(root, CalcStrID("gun_body"));
    position = w.Find(root, CalcStrID("gunnerposition"));
    muzzle = w.Find(root, CalcStrID("muzzle"));
    shell = w.Find(root, CalcStrID("shell"));
    // +0x118: the object the gunner holds (ChangeOwner puts it on his gun joint)
    node = body >= 0 ? body : root;
    if (position >= 0) {
        // +0x1bc..: root - gunner position; x and z over their flat length (+0x1b8), the height difference raw
        direction = w.World(root).Translation() - w.World(position).Translation();
        distance = std::sqrt(direction.x * direction.x + direction.z * direction.z);
        const float inv = distance != 0 ? 1.f / distance : 0.f;
        direction.x *= inv;
        direction.z *= inv;
    }
    ammoKind = typeCrc == 0x0879ebba ? 7 : 0;
    return true;
}

scene::Vec3 CStationaryWeapon::GetGunnerPosition() const {
    const scene::Vec3 at = world && root >= 0 ? world->World(root).Translation() : scene::Vec3{};
    return at - direction * distance;
}

// The flat direction; the height component becomes 0 (the 64-bit store over +0x1bc / +0x1c0).
void CStationaryWeapon::SetGunnerOrientation(const scene::Vec3& dir) {
    const float l = std::sqrt(dir.x * dir.x + dir.z * dir.z);
    const float inv = l != 0 ? 1.f / l : 0.f;
    direction = {dir.x * inv, 0.f, dir.z * inv};
}

CStationaryWeapon* CPropManager::FindStationaryWeapon(uint32_t name) const {
    for (const auto& s : m_stationary)
        if (s->instanceName == name) return s.get();
    return nullptr;
}

bool CPropManager::AddStationaryWeapon(ZeroWorld& w, const LevelStationaryWeapon& record) {
    auto object = std::make_unique<CStationaryWeapon>();
    if (!object->InitInstance(w, record)) return false;
    m_stationary.push_back(std::move(object));
    return true;
}

CPropManager* CPropManager::Get() {
    static CPropManager s;
    return &s;
}

void CPropManager::UpdateDroppedWeapons(ZeroWorld& w, float dt) {
    for (auto& weapon : m_weapons) {
        if (!weapon->dropped || weapon->node < 0 || weapon->droppedBody.motion.empty() ||
            weapon->droppedBody.Sleeping())
            continue;
        for (int i = 0, n = CRagdoll::Steps(); i < n; ++i)
            weapon->droppedBody.Step(*CHavokManager::Get(), CRagdoll::StepTime(dt));
        const auto& m = weapon->droppedBody.motion.front().world;
        w.SetLocal(weapon->node, m);
        if (weapon->droppedBody.Sleeping())
            MMI::BootLog("DropWeapon: %08x at rest at %.2f %.2f %.2f", weapon->typeCrc, m.m[3][0], m.m[3][1], m.m[3][2]);
    }
}

void CPropManager::Reset() {
    m_healthModifiers.clear();
    m_genericProps.clear();
    m_breakables.clear();
    m_animProps.clear();
    m_animations.clear();
    m_descriptors.clear();
    for (auto& weapon : m_weapons) weapon->StopFireSound(false);
    m_weapons.clear();
    m_stationary.clear();
    for (CWeapon*& m : grenadeMaster) m = nullptr;
}

// AddAnimProp 0x195dd8 / FindAnimProp 0x195f28. Exact name only,
// first registration wins. Script lookups need the root, independent
// of animated mesh playback.
void CPropManager::AddAnimProp(const LevelProp& prop) {
    m_animProps.push_back(prop);
}

const LevelProp* CPropManager::FindAnimProp(uint32_t name) const {
    for (const auto& prop : m_animProps)
        if (prop.nameCrc == name) return &prop;
    return nullptr;
}

CAnimProp* CPropManager::FindAnimationInstance(uint32_t name) const {
    for (auto* prop : m_animations)
        if (prop->world->NodeAt(prop->node).nameCrc == name) return prop;
    return nullptr;
}

void CPropManager::DeactivateAnimProp(uint32_t name) {
    if (auto* prop = FindAnimationInstance(name)) prop->ActivateAnimation(false);
}

// CPropManager::Update 0x1964d0 follows the effects pass.
void CPropManager::UpdateAnimations(float dt) {
    for (auto* prop : m_animations) prop->UpdateAnimation(dt);
}

// 0x196840 and 0x196958 compare all three coordinates of the root.
void CPropManager::InteractWithSoldier(const scene::Vec3& position) {
    for (auto* prop : m_animations) {
        if (!prop->fast || !prop->shortProp) continue;
        const auto offset = prop->world->World(prop->node).Translation() - position;
        if (Dot(offset, offset) < 0.25f) prop->Interact(2.5f);
    }
}

void CPropManager::InteractWithGrenade(const scene::Vec3& position) {
    InteractByRadius(position, 10, 0.25f);
}

// 0x196600
void CPropManager::InteractByRadius(const scene::Vec3& position, float radius, float seconds) {
    for (auto* prop : m_animations) {
        if (!prop->fast) continue;
        const auto offset = prop->world->World(prop->node).Translation() - position;
        if (Dot(offset, offset) < radius * radius) prop->Interact(seconds);
    }
}

void CPropManager::AddGenericProp(CProp& prop) {
    m_genericProps.push_back(&prop);
}

// LoadHealthModifiers 0x195b30. Keys are mesh names, shared by all instances.
void CPropManager::LoadHealthModifiers() {
    ZeroFile file("health.ini", "rt");
    m_healthModifiers.clear();
    bool reading = false;
    char line[256];
    while (file.Gets(line, sizeof line)) {
        if (!reading) {
            reading = CalcLowerCRC(line) == CalcLowerCRC("[Health]");
            continue;
        }
        char* equals = std::strchr(line, '=');
        if (!equals) continue;
        char* end = equals;
        while (end > line && end[-1] == ' ') --end;
        if (end == line) continue;
        *end = 0;
        const float health = std::strtof(equals + 1, nullptr);
        if (health >= 1 && health <= 32767) m_healthModifiers.emplace(CalcStrCRC(line), health);
    }
}

// 0x195cf0
float CPropManager::GetHealthModifier(uint32_t mesh) const {
    const auto it = m_healthModifiers.find(mesh);
    return it == m_healthModifiers.end() ? 100.0f : it->second;
}

CProp* CPropManager::FindGenericProp(uint32_t name) const {
    const uint32_t instanceName = CalcLowerCRC("_inst", name);
    for (CProp* prop : m_genericProps) {
        const uint32_t crc = prop->world->NodeAt(prop->node).nameCrc;
        if (crc == name || crc == instanceName) return prop;
    }
    return nullptr;
}

void CPropManager::AddWeaponDescriptor(ZeroWorld& w, const LevelWeapon& d) {
    m_descriptors.push_back(d);
    for (int i = 0; i < 5; ++i)
        if (d.typeCrc == kGrenadeMasters[i] && !grenadeMaster[i]) grenadeMaster[i] = CreateWeapon(w, d);
}

const LevelWeapon* CPropManager::FindWeapon(uint32_t type) const {
    for (const LevelWeapon& d : m_descriptors)
        if (d.typeCrc == type) return &d;
    return nullptr;
}

CWeapon* CPropManager::CreateWeapon(ZeroWorld& w, const LevelWeapon& d) {
    m_weapons.push_back(std::make_unique<CWeapon>());
    m_weapons.back()->InitInstance(w, d);
    return m_weapons.back().get();
}

CWeapon* CPropManager::CreateWeapon(ZeroWorld& w, uint32_t type) {
    const LevelWeapon* d = FindWeapon(type);
    return d ? CreateWeapon(w, *d) : nullptr;
}

int CWeapon::ReserveAmmo() const {
    const CInven* reserve = owner ? owner->GetInven() : nullptr;
    return reserve ? reserve->GetQuantity(ammoKind) : 0;
}

bool CWeapon::HasUnlimitedAmmo() const {
    return typeCrc == 0x124b3899u || typeCrc == 0xcc84ca49u;
}

bool CWeapon::IsSAW() const {
    return typeCrc == 0xab99537cu || typeCrc == 0x3d5c0e39u || typeCrc == 0xe1ff9411u;
}

CWeapon::RoundUse CWeapon::UseBulletAmmo(const CAISoldier* target) {
    if (!target) return UseBulletAmmoAt(nullptr);
    const scene::Vec3 position = target->GetWorldPos();
    return UseBulletAmmoAt(&position);
}

CWeapon::RoundUse CWeapon::UseBulletAmmoAt(const scene::Vec3* targetPos) {
    if (!owner || HasUnlimitedAmmo()) return RoundUse::fired;
    CAISoldier* shooter = owner->aiSoldier;
    if (clip > 0) {
        const bool closeOpponentShot = shooter && shooter->side == 1 && targetPos &&
            CAISoldier::CloseToPoint(shooter->GetWorldPos(), *targetPos, CRulesManager::Get()->rangeShort);
        if (!closeOpponentShot) --clip;
        return RoundUse::fired;
    }
    if (rifle::manualReload(*this)) return RoundUse::empty;
    return ReloadForUse() ? RoundUse::reloaded : RoundUse::empty;
}

// Use 0x1376b0 with an empty clip: the owner's ReloadWeapon (vtable 0x204); none: MAINoAmmo to the owner's AI
// soldier (HandleMsg 0x24bca8: STRESS_OUTOFAMMO) and +0x164; the last rounds: MAILowAmmo (0x24bc70: STRESS_LOWAMMO)
// and +0x165, not for the grenade kinds 1..3. The use then goes on with the new clip (no round taken from it).
bool CWeapon::ReloadForUse() {
    bool low = false;
    bool reloaded = false;
    if (auto* soldier = dynamic_cast<CSoldier*>(owner)) {
        reloaded = soldier->ReloadWeapon(this, &low);
    } else if (CInven* inventory = owner->GetInven()) {
        // (CCivilian::ReloadWeapon 0x104470 for an armed civilian: the clip from the inventory)
        const int reserve = inventory->GetQuantity(ammoKind);
        clip = std::min(clipSize, reserve);
        low = reserve <= clipSize;
        reloaded = clip > 0;
        if (reloaded) inventory->Remove(ammoKind, clip);
    }
    CAISoldier* shooter = owner->aiSoldier;
    if (!reloaded) {
        if (shooter) shooter->AddStress(CAITuning::Get()->stressOutofammo);
        clipEmpty = true;
        return false;
    }
    if (low && !(0 < ammoKind && ammoKind < 4)) {
        if (shooter) shooter->AddStress(CAITuning::Get()->stressLowammo);
        lowAmmo = true;
    }
    return true;
}

CWeapon::WorldRound CWeapon::UseWorldRound(const scene::Vec3& origin, const scene::Vec3& aim, float variance,
                                         bool throughSmoke, bool tracers, const CAISoldier* target, bool resolve) {
    WorldRound round{UseBulletAmmo(target)};
    if (round.use != RoundUse::empty) {
        if (resolve && !target) ResolveUntargetedRound(throughSmoke);
        const bool targeted = target != nullptr;
        if (m_round.hit && m_round.soldier) {
            // a hit FireBulletLogic left without effects (an explicit request during a burst) shows on this round
            HitSoldierEffects(origin, aim, *m_round.soldier, m_round.part, tracers);
        } else {
            round.trace = FireWorldRoundEffects(origin, aim, variance, throughSmoke, tracers, &targeted, target);
        }
        RoundVO();
    }
    return round;
}

CWeapon::BulletTrace CWeapon::FireWorldRoundEffects(const scene::Vec3& origin, const scene::Vec3& aim, float variance,
                                                    bool throughSmoke, bool tracers, const bool* targeted,
                                                    const CAISoldier* target) {
    if (laser) laser->SetTarget(target);  // FireBulletFX 0x138338: CLaserAim::SetTarget(the round's target)
    const BulletTrace trace = TraceBullet(origin, aim, variance, throughSmoke);
    effects::EffectsManager& fx = *effects::EffectsManager::Get();
    const rifle::Shown* held = ShownInHands();
    fx.FireGun(origin, trace.end, tracers, typeCrc, held ? &held->muzzle : nullptr, held ? &held->ahead : nullptr);
    if (owner) MuzzleLight(muzzleLight, held ? held->muzzle : origin, false, !held && HiddenOrCulled(owner->world, node));
    if (trace.hit && trace.material != 0xffffffffu) {
        const int material = int((trace.material & 0xffffu) >> 12);
        // Flesh effects take a resolved character hit with a body part. World casts only supply surface effects.
        if (material != 0xf)
            fx.BulletHit(origin, trace.end, typeCrc, !trace.solverHit || trace.hitNode >= 0, nullptr, trace.normal, material,
                         trace.body >= 0 || trace.solverHit);
    }
    FinishRoundEffects();
    if (targeted) StrikeObject(owner ? owner->world : nullptr, trace, *targeted ? 0 : 1);
    return trace;
}

// CSceneManager::GetHitObject 0x1a3888: the shape's object in the Havok manager's table (+0xa4), which
// CHavokManager::AddShapeObjectToLut fills with the topmost object above the shape (itself included) that is a CProp or
// named "...|prp_..." (the breakable list: the props and the world object's "|prp_" objects)
CProp* CWeapon::StrikeObject(ZeroWorld* world, const BulletTrace& trace, int damage) {
    if (!world || trace.hitNode < 0) return nullptr;
    CProp* struck = nullptr;
    for (int hit = trace.hitNode; hit >= 0; hit = world->NodeAt(hit).parent) {
        for (auto* prop : CPropManager::Get()->Breakables()) {
            if (prop->world != world || prop->node != hit) continue;
            struck = prop;
            break;
        }
    }
    if (struck) struck->TakeBulletHit(damage, trace.end);
    return struck;
}

CWeapon::RoundUse CWeapon::UseCharacterRound(const scene::Vec3& origin, const scene::Vec3& aim, float variance,
                                           bool throughSmoke, bool tracers, bool playEffects, CAISoldier& target) {
    const RoundUse use = UseBulletAmmo(&target);
    if (use == RoundUse::empty) return use;
    const CRulesManager& rules = *CRulesManager::Get();
    CRandomManager& random = *CRandomManager::Get();
    CAISoldier* shooter = owner ? owner->aiSoldier : nullptr;
    CCoverZone* cover = nullptr;
    CCoverZone* hitZone = nullptr;
    // FireBulletLogic 0x137e28: a human shooter whose +0x208 is off rolls nothing (no hit, no cover damage)
    const bool inflicts = !owner || owner->inflictsDamage;
    const CRulesManager::ShotConditions conditions{CRulesManager::CurrentDifficulty(), throughSmoke};
    const bool rolls = inflicts && shooter && target.human && (target.actorFlags & 2);
    const auto result = rolls ? rules.RollCharacterRound(*shooter, target, conditions, bulletType,
                                                          *random.GetProjectileRand(), &cover, &hitZone)
                              : CRulesManager::CharacterRound::missed;
    // (FireBulletLogic asks GetHitProbability before the +0x208 test: its coverage query goes through the rules cache)
    if (!rolls && shooter) (void)rules.GetHitProbability(*shooter, &target, conditions);
    if (cover) DamageCover(*cover, shooter->GetWorldPos(), shooter);
    // FireBulletLogic 0x137e28: a US shooter with +0x98 bit 21 whose round got through the target's cover tells his
    // team (MVOMacroEvent 0xb22fe735, the team from vtable 0x124 GetTeam)
    if (hitZone && shooter->side == 0 && (shooter->flags98 & 0x200000))
        CAIVOManager::Get()->Send({0xb22fe735u, shooter->team, nullptr, nullptr, {}});
    m_round = {};
    if (result != CRulesManager::CharacterRound::targetOut) m_round.soldier = &target;
    if (result == CRulesManager::CharacterRound::hit && (target.actorFlags & 2)) {
        m_round.hit = true;
        m_round.part = BulletHit(target, shooter, origin);
    }
    if (playEffects) FireBulletFX(origin, aim, variance, throughSmoke, tracers, &target, true);
    return use;
}

void CWeapon::FireBulletFX(const scene::Vec3& origin, const scene::Vec3& aim, float variance, bool throughSmoke,
                           bool tracers, const CAISoldier* requestTarget, bool targeted) {
    if (m_round.hit && m_round.soldier) {
        HitSoldierEffects(origin, aim, *m_round.soldier, m_round.part, tracers);
    } else {
        FireWorldRoundEffects(origin, aim, variance, throughSmoke, tracers, &targeted, requestTarget);
    }
    RoundVO();
}

// FireBulletFX 0x138338's end (0x1393f8), for the target FireBulletLogic kept: a damaging round marks the shooter's
// contact (FindThreatByActor 0x241538, CAIThreat +0x60 bit 6) and, the first time, a US shooter sends MVOMacroEvent
// 0x8d1dbec9 (the shooter, his team: GetTeam vtable 0x124); a round that did not damage it sends a US soldier's
// micro event 0x2fe2cb34 to every VO bucket (not for a suppressing round, and not with g_AIGenericVO 0x70efc5,
// 0 in the image; CAIVOManager +0x40 bit 0: MicroEvent's enabled test)
void CWeapon::RoundVO() {
    const PendingRound round = m_round;
    m_round = {};
    CAISoldier* shooter = owner ? owner->aiSoldier : nullptr;
    if (!shooter || (!round.soldier && !round.vehicle)) return;
    static const bool devRounds = fsw::DevSwitch("FSW_DEV_ROUNDS") != nullptr;  // dev only
    if (devRounds)
        MMI::BootLog("round vo: v=%u shooter %08x target %08x hit %d", unsigned(MMI::BOLTVBlankCount), shooter->name,
                     round.soldier ? round.soldier->name : round.vehicle ? round.vehicle->actorName : 0u,
                     int(round.hit));
    if (round.hit) {
        CAIThreat* threat = shooter->threatTracker.FindThreatByActor(round.soldier, round.vehicle);
        if (!threat || threat->hitReported) return;
        threat->hitReported = true;
        if (shooter->side == 0) CAIVOManager::Get()->Send({0x8d1dbec9u, shooter->team, shooter, nullptr, {}});
    } else if (shooter->side == 0 && bulletType != 2) {
        CAIVOManager::Get()->MicroEvent(0x2fe2cb34u, nullptr, shooter);
    }
}

// CBulletManager 0x1796e8 tests the original segment before the hit roll.
void CWeapon::TestBulletInAISpheres(scene::Vec3 muzzle, scene::Vec3 aim, const CAISoldier& target,
                                    const CAISoldier* shooter, const CVehicle* vehicle) const {
    TestBulletInAISpheres(muzzle, aim, target.GetWorldPos(), target.IsDeadOrKnockedOut(), (target.actorFlags & 2) != 0,
                          &target, shooter, vehicle);
}

void CWeapon::TestBulletInAISpheres(scene::Vec3 muzzle, scene::Vec3 aim, scene::Vec3 targetPos, bool out,
                                    bool targetActive, const CAISoldier* targetActor, const CAISoldier* shooter,
                                    const CVehicle* vehicle) const {
    if (out) return;
    const auto& rules = *CRulesManager::Get();
    const auto segment = aim - muzzle;
    const float length2 = scene::Dot(segment, segment);
    for (auto* actor : CAIManager::Get()->GetHumanTargetList()) {
        if (actor == shooter || actor->IsDeadOrKnockedOut()) continue;
        if (actor != targetActor) {
            // 0x1796e8: the distance to the target counts as 0 unless both the target and this actor are active
            // (CAIActor +0x64 bit 1)
            const auto separation = actor->GetWorldPos() - targetPos;
            const float distance2 =
                targetActive && (actor->actorFlags & 2) ? scene::Dot(separation, separation) : 0.0f;
            if (!(distance2 < 16)) continue;
        }
        const auto offset = actor->GetWorldPos() - muzzle;
        const float t = length2 > 0 ? std::clamp(scene::Dot(offset, segment) / length2, 0.0f, 1.0f) : 0;
        const auto delta = offset - segment * t;
        if (scene::Dot(delta, delta) < rules.vfrDetectionradius * rules.vfrDetectionradius) {
            // BulletSphereHit 0x1799e0 adjusts the residual beyond either endpoint.
            const float fraction = length2 > 0 ? scene::Dot(delta, segment) / length2 : 0;
            const auto point = actor->GetWorldPos() - delta * (1 - fraction);
            actor->threatTracker.Incoming(*actor, {shooter, bulletType, point, vehicle}, coverDamageScale);
        }
    }
}

CWeapon::RoundUse CWeapon::UseVehicleTargetRound(const scene::Vec3& origin, const scene::Vec3& aim, float variance,
                                                bool throughSmoke, bool tracers, bool playEffects, bool resolve,
                                                const CVehicle& target) {
    const scene::Vec3 root = target.world->World(target.node).Translation();  // CAIVehicle::GetWorldPos 0x49b570
    const RoundUse use = UseBulletAmmoAt(&root);
    if (use == RoundUse::empty) return use;
    CAISoldier* shooter = owner ? owner->aiSoldier : nullptr;
    if (resolve && shooter) {
        const CRulesManager& rules = *CRulesManager::Get();
        const CRulesManager::ShotConditions conditions{CRulesManager::CurrentDifficulty(), throughSmoke};
        // FireBulletLogic 0x137e28: the AI spheres around the vehicle (IsOut: +0x6c), then the rolls for a shooter
        // whose +0x208 is on (its GetHitProbability first has no side effect against a vehicle). A passed roll
        // changes nothing on the vehicle: FireBulletFX takes the world path for a target that is no soldier.
        TestBulletInAISpheres(origin, aim, root, target.out, (target.actorFlags & 2) != 0, nullptr, shooter, nullptr);
        const auto result = owner->inflictsDamage
            ? rules.RollRoundAtVehicle(*shooter, target, conditions, bulletType,
                                       *CRandomManager::Get()->GetProjectileRand())
            : CRulesManager::CharacterRound::missed;
        m_round = {};
        if (result != CRulesManager::CharacterRound::targetOut) m_round.vehicle = &target;
        m_round.hit = result == CRulesManager::CharacterRound::hit;
    }
    // FireBulletFX 0x138338 with a target: the struck object takes TakeHit(0)
    if (playEffects) FireBulletFX(origin, aim, variance, throughSmoke, tracers, nullptr, true);
    return use;
}

// (TestBulletInAISpheres without a target tests nobody: CRulesManager +0x30 is 1, the constructor's)
void CWeapon::ResolveUntargetedRound(bool throughSmoke) {
    m_round = {};
    CAISoldier* shooter = owner ? owner->aiSoldier : nullptr;
    if (!shooter) return;
    CRulesManager::Get()->RollRoundWithoutTarget(*shooter, owner->inflictsDamage,
                                                 {CRulesManager::CurrentDifficulty(), throughSmoke},
                                                 *CRandomManager::Get()->GetProjectileRand());
}

void CWeapon::UseVehicleRound(const scene::Vec3& origin, const scene::Vec3& aim, const CVehicle& vehicle,
                              CAISoldier* target, bool firstRound, bool vehicleTarget) {
    if (firstRound) {
        // FireBulletLogic 0x137e28 reports the original segment before the aim roll.
        if (target) TestBulletInAISpheres(origin, aim, *target, nullptr, &vehicle);
        const auto root = vehicle.world->World(vehicle.node).Translation();
        CCoverZone* cover = nullptr;
        const auto result = CRulesManager::Get()->RollVehicleRound(vehicle.side, root, target,
                                                                   {CRulesManager::CurrentDifficulty()}, bulletType,
                                                                   *CRandomManager::Get()->GetProjectileRand(), &cover);
        if (cover) DamageCover(*cover, root, nullptr);
        static const bool devRounds = fsw::DevSwitch("FSW_DEV_ROUNDS") != nullptr;  // dev only: each burst's roll
        if (devRounds)
            MMI::BootLog("vehicle round: v=%u unit %08x target %08x at %.2f %.2f %.2f result %d cover %d",
                         unsigned(MMI::BOLTVBlankCount), vehicle.actorName, target ? target->name : 0u,
                         double(aim.x), double(aim.y), double(aim.z), int(result), cover ? 1 : 0);
        if (result == CRulesManager::CharacterRound::hit) {
            HitSoldier(origin, aim, *target, nullptr, UsesTracers(), true);
            return;
        }
    }

    // FireBulletFX 0x138338 runs on every emission. GetHitObject's
    // shape lookup is the native body node. Walk up to its owning prop.
    const auto trace = FireWorldRoundEffects(origin, aim, 15.f, false, UsesTracers(), nullptr, target);
    StrikeObject(vehicle.world, trace, target || vehicleTarget ? 0 : 1);
}

// FireBulletLogic 0x137e28: the cover zone takes the weapon's cover damage scale (+0x154) times COVERDAMAGE_SUPPRESS
// for suppressing rounds (bullet type 2) or COVERDAMAGE_POINT otherwise; a point round also tells the VO.
void CWeapon::DamageCover(CCoverZone& cover, const scene::Vec3& from, CAISoldier* shooter) const {
    const auto& rules = *CRulesManager::Get();
    cover.ApplyDamage(coverDamageScale * (bulletType == 2 ? rules.coverdamageSuppress : rules.coverdamagePoint), from);
    if (bulletType != 2) CAIVOManager::Get()->Send({0x2aa27d3bu, nullptr, shooter, nullptr, {}});
}

void CWeapon::HitSoldier(const scene::Vec3& origin, const scene::Vec3& aim, CAISoldier& target,
                         CAISoldier* shooter, bool tracers, bool playEffects) {
    if (!(target.actorFlags & 2)) return;
    const int part = BulletHit(target, shooter, origin);
    if (playEffects) HitSoldierEffects(origin, aim, target, part, tracers);
}

int CWeapon::BulletHit(CAISoldier& target, CAISoldier* shooter, const scene::Vec3& origin) {
    const auto& rules = *CRulesManager::Get();
    auto& random = *CRandomManager::Get();
    // BulletHit 0x1395f8 skips the wound roll above world Y 3.
    const int damage = target.GetFeetPos().y > 3.f ? (target.side == 0 ? 4 : 6)
        : rules.ChooseWound(target, shooter, CRulesManager::CurrentDifficulty(), *random.GetAIRand());
    const int part = rules.ChooseBodyPart(damage, *random.GetAIRand());
    target.QueueDamageState(damage, shooter, 1);
    Bleed(target, part, damage, &origin);
    return part;
}

// CHuman::GetBoneFromBodyPart maps the result to a collision segment's first joint.
static int BodyPartJoint(const CHuman& human, int part) {
    constexpr int segments[] = {10, 5, 8, 6, 9, 7, 3, 1, 4};
    return human.collBones[segments[part]].a;
}

// AddWound 0x2e18b0 calls BulletHit 0x1395f8 with the man as target and shooter, his own weapon and flag 1: no wound
// roll, the body part's draw from the AI's stream, MCharacterBulletHit, whose damage state the next Idle applies and
// tells the squads, and outside the lessons blood at the bone, away from his weapon (without one from the camera).
// Only an active man; seen or not makes no difference. One who is down already bleeds and draws again, but
// SetDamageState 0x2462b8 leaves him as he lies.
void CWeapon::ScriptedHit(CAISoldier& target) {
    if (!(target.actorFlags & 2) || !target.body) return;
    const int part = CRulesManager::ChooseBodyPart(6, *CRandomManager::Get()->GetAIRand());
    if (target.body->bodyState < 4) target.QueueDamageState(6, &target, 1, true);
    const auto* weapon = target.human ? target.human->weapons[0] : nullptr;
    auto* world = weapon && weapon->owner ? weapon->owner->world : nullptr;
    const int end = weapon ? (weapon->muzzle >= 0 ? weapon->muzzle : weapon->node) : -1;
    const scene::Vec3 from = world && end >= 0 ? world->World(end).Translation() : scene::Vec3{};
    Bleed(target, part, 6, world && end >= 0 ? &from : nullptr);
}

void CWeapon::Bleed(const CAISoldier& target, int part, int damage, const scene::Vec3* from, bool impact) {
    if (CSettings::Get()->missionIndex >= 0 || !target.body || !target.body->world) return;
    const int joint = BodyPartJoint(*target.body, part);
    if (joint < 0) return;
    const auto world = [w = target.body->world, joint] { return w->World(joint); };
    const scene::Vec3 bone = world().Translation();
    const scene::Vec3 source = from ? *from : CCameraManager::Get()->CurrentMatrix().Translation();
    auto& effects = *effects::EffectsManager::Get();
    if (impact) effects.BulletHit(source, bone, 0, true, world, {}, 0xf, false, -1, part, damage > 3);
    else effects.CreateBloodSplash(bone, scene::Normalize(bone - source), part, damage > 3, world);
}

void CWeapon::HitSoldierEffects(const scene::Vec3& origin, const scene::Vec3& aim, CAISoldier& target, int part,
                                bool tracers) {
    if (laser) laser->SetTarget(&target);  // FireBulletFX 0x138338
    const int joint = BodyPartJoint(*target.human, part);
    const scene::Vec3 end = joint >= 0 && target.human->world ?
        target.human->world->World(joint).Translation() : aim;
    // FireBulletFX 0x138338 (a hit soldier): blood on the lens at the hit bone (CCameraGFX::AddBlood with the
    // camera manager's current camera); (the ragdoll's SetInitialImpulse); a US soldier neither knocked out nor
    // dead (IsKOd / IsDead, vtable 0x10c / 0x104) who is the local player's (CNetFacade::IsLocalPlayerSoldier:
    // every soldier outside a network game) shakes the pad
    effects::CCameraGFX::AddBloodToViews(end, effects::CCameraGFX::Blood);
    target.human->PlayDamage();  // (vtable 0x1ec unless the body state is 6)
    // the ragdoll (+0x210) keeps the round's push for its activation: 5 x the unit vector from the muzzle to
    // the hit bone at the bone (CRagdoll::SetInitialImpulse 0x14e110); a soldier above world Y 3 (a roof) is
    // pushed back the other way in x and z
    auto push = scene::Normalize(end - origin) * 5.0f;
    if (target.GetFeetPos().y > 3.0f) {
        push.x = -push.x;
        push.z = -push.z;
    }
    target.human->ragdoll.SetInitialImpulse(end, push);
    CInputMapManager::SoldierHitRumble(target);
    const rifle::Shown* held = ShownInHands();
    effects::EffectsManager::Get()->FireGun(origin, end, tracers, typeCrc, held ? &held->muzzle : nullptr, held ? &held->ahead : nullptr);
    if (owner) MuzzleLight(muzzleLight, held ? held->muzzle : origin, false, !held && HiddenOrCulled(owner->world, node));
    Bleed(target, part, 0, &origin, true);  // (0x138dfc: BulletHit 0x180df8 with material 15, no kill)
    FinishRoundEffects();
}

void CWeapon::FinishRoundEffects() {
    if (owner && owner->aiSoldier && owner->world && muzzle >= 0) {
        PlayFireSound();
        ReleaseShell(*owner->world);
    }
}

scene::Vec3 CWeapon::FireSoundPosition() const {
    if (owner->bodyState < 3 && owner->aiSoldier->side != 1 && owner->effectors[0] >= 0)
        return owner->world->World(owner->effectors[0]).Translation();
    return owner->GetHeadPos();
}

void CWeapon::PlayFireSound() {
    CSoundEngine& sound = *CSoundEngine::Get();
    if (!sound.IsSetUp()) return;
    if (fireLoop && fireLoop->bolt) return;

    const bool training = CSettings::Get()->missionIndex >= 0;
    const char* loop = nullptr;
    const char* tail = nullptr;
    uint32_t shot = 0;
    switch (typeCrc) {
    case 0x44ee7983u:
    case 0x2b2b4a49u:
    case 0xe4e3865eu:
    case 0x8dea7abau:
        if (fireMode == 3) {
            loop = "Weapons::wpn_auto_miles_loop";
            tail = "Weapons::wpn_auto_miles_tail";
        } else {
            shot = training ? 0x23017d74u : 0xd2af9ad3u;
        }
        break;
    case 0xab99537cu:
    case 0x3d5c0e39u:
    case 0xe1ff9411u:
        loop = training ? "Weapons::wpn_saw_loop_miles" : "Weapons::wpn_saw_loop";
        tail = training ? "Weapons::wpn_saw_endseg_miles" : "Weapons::wpn_saw_end";
        break;
    case 0x215dff0fu:
        if (fireMode == 3) {
            loop = "Weapons::wpn_ak47_loop";
            tail = "Weapons::wpn_saw_end";
            break;
        }
        [[fallthrough]];
    case 0xbdf93bb2u: shot = 0x1ad182d3u; break;
    case 0x69f06a2cu: shot = 0x1fb65dadu; break;
    case 0xc6cf8dc3u: shot = 0xcb974b3cu; break;
    // FireBulletFX 0x138338: the emplaced / crew-served guns
    case 0x124b3899u:
        if (fireMode == 3) {
            loop = "Weapons::wpn_tech_gun_loop";
            tail = "Weapons::wpn_tech_gun_end";
        } else {
            shot = 0xa401a57eu;
        }
        break;
    case 0x742eded2u:
        loop = "Weapons::wpn_saw_loop";
        tail = "Weapons::wpn_saw_end";
        break;
    case 0xcc84ca49u:
        if (fireMode == 3) {
            loop = "Weapons::wpn_machinegun_heavy_loop";
            tail = "Weapons::wpn_machinegun_heavy_tail";
        } else {
            shot = 0xa401a57eu;
        }
        break;
    default: break;
    }
    if (loop) {
        fireTail = CalcLowerCRC(tail);
        const uint32_t cue = CalcLowerCRC(loop);
        RecordCRCName(fireTail, "Weapons::");
        RecordCRCName(cue, "Weapons::");
        fireLoop = sound.PlayControlledOn(owner->GetSoundSource(), cue, -1.0f, true);
    } else if (shot) {
        RecordCRCName(shot, "Weapons::");
        sound.PlayControlledOn(owner->GetSoundSource(), shot, -1.0f, true);
    }
}

void CWeapon::UpdateFireSound() {
    if (fireLoop) fireLoop->position = FireSoundPosition();
}

void CWeapon::StopFireSound(bool playTail) {
    if (!fireLoop) return;
    if (fireLoop->bolt) {
        fireLoop->Stop(true);
        if (playTail && fireTail)
            CSoundEngine::Get()->PlayControlledOn(owner->GetSoundSource(), fireTail, -1.0f, true);
    }
    fireLoop.reset();
    fireTail = 0;
}

const rifle::Shown* CWeapon::ShownInHands() const { return rifle::shown.weapon == this ? &rifle::shown : nullptr; }

void CWeapon::ReleaseShell(ZeroWorld& world) const {
    if (rifle::shown.weapon == this) {
        ++rifle::shown.rounds;
        if (fsw::DevSwitch("FSW_DEV_XR_LOG")) std::fprintf(stderr,"XR round, v %u, %d left\n",unsigned(MMI::BOLTVBlankCount),clip);
        effects::EffectsManager::Get()->CreateShell(rifle::shown.port, rifle::shown.ahead, rifle::shown.side, 1.0f);
        return;
    }
    const scene::Mat4& muzzleMatrix = world.World(muzzle);
    const scene::Vec3 direction = muzzleMatrix.Row(0);
    if (shell >= 0) {
        const scene::Mat4& ejector = world.World(shell);
        effects::EffectsManager::Get()->CreateShell(ejector.Translation(), direction, ejector.Row(0), 1.0f);
    } else {
        const scene::Vec3 position = muzzleMatrix.Translation() - direction * 0.5f;
        const scene::Vec3 velocity = scene::Cross(direction, {0.0f, 1.0f, 0.0f});
        effects::EffectsManager::Get()->CreateShell(position, direction, velocity, 1.0f);
    }
}

float CWeapon::GetBulletRate() const {
    if (fireMode == 3 || IsSAW() || HasUnlimitedAmmo()) return fireInterval;
    const uint32_t draw = CRandomManager::Get()->GetProjectileRand()->GetRand();
    return 60.0f / float(300u + draw % 100u);
}

bool CWeapon::OutOfAmmo() const {
    if (clip<=0 && rifle::manualReload(*this) && !HasUnlimitedAmmo()) return true;
    if (!clipEmpty || HasUnlimitedAmmo()) return false;
    return ReserveAmmo() < 1;
}

}  // namespace fsw::game
