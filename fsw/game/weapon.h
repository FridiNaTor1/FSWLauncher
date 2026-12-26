#pragma once
// The soldiers' weapons (C:/FSW/FSW/Objects/Weapons/CWeapon.cpp, Managers/CPropManager.cpp; SLES_531.14), as far
// as they are ported: the descriptors from the world file, attachment to the owner's gun joint, ammunition and
// world-impact effects for a resolved round.
//
//   CPropManager::AddWeaponDescriptor 0x1961d0  a copy of the WLDWeapon (0x18) appended to the list (+0x2c first,
//                                      +0x28 last, next +0x18); the grenade types get a master weapon at once
//                                      (0x13346d8f -> +0x48, 0xadbd6e0c -> +0x4c, 0x7bac92f6 -> +0x50, 0xb9e462c8 ->
//                                      +0x54, 0x879ebba -> +0x58; CreateWeapon(descriptor) when the slot is empty)
//   CPropManager::FindWeapon 0x195f88  the first descriptor of the type (list order)
//   CPropManager::CreateWeapon 0x196048 / 0x196098  new CWeapon (0x1b0) + InitInstance(descriptor)
//   CWeapon::InitInstance 0x136ef8     LoadMesh(this, +4, true); +0x148 = 60 / rate; +0x154 / +0x158 = +0xc / +0x10;
//                                      +0x168 = +4 of the object = the type; local identity; the "muzzle" / "shell"
//                                      (and "laser": CLaserAim) objects lose their mesh and their hidden bit; the
//                                      type's ammunition kind / clip (+0x188 / +0x18c); the "projectile" object's
//                                      hidden bit; an "M4" mesh that is not the 0x2b2b4a49 type, and a
//                                      "GB_prp_MGM4_01" that is not 0x8dea7aba, detach their "grenade" object
//   CWeapon::ChangeOwner 0x137508      +0x190 owner, +0x194 the owner's AI actor, +0x15c the owner's
//                                      "sld1_ac_gun_joint"; the weapon (re)attached there with an identity local
#include <cstdint>
#include <memory>
#include <unordered_map>
#include <vector>

#include "game/level_data.h"
#include "game/ragdoll.h"
#include "game/zero_world.h"

class CSoundController;

namespace fsw::effects {
struct LaserAimLink;
}  // namespace fsw::effects

namespace fsw::game {

class CHuman;
class CVehicle;
class CAISoldier;
class CProp;
class CCoverZone;
struct CSceneLight;
namespace rifle { struct Shown; }
class CAnimProp;

class CWeapon {
public:
    void InitInstance(ZeroWorld& w, const LevelWeapon& d);  // 0x136ef8
    void ChangeOwner(ZeroWorld& w, CHuman* owner);          // 0x137508
    int node = -1;              // the weapon's ZeroObject
    uint32_t typeCrc = 0;       // +0x168 (and +4)
    float fireInterval = 0;     // +0x148 (60 / rounds per minute)
    float coverDamageScale = 0, hitProbabilityScale = 1;  // +0x154 / +0x158
    int muzzle = -1, shell = -1, projectile = -1;  // +0x110, +0x114, +0x11c
    int ammoKind = 0, clipSize = 0;  // +0x188 (TItem), +0x18c
    int clip = 0;                    // +0x160 (rounds in the clip)
    uint32_t objectFlags = 0;   // +0xa0 (bit 1: set for the grenade kinds; its reader is not ported)
    CHuman* owner = nullptr;    // +0x190
    int gunJoint = -1;          // +0x15c
    bool clipEmpty = false;     // +0x164 (Use 0x1376b0 sets it on a failed reload)
    bool lowAmmo = false;       // +0x165 (the last reserve rounds went into the clip)
    int fireMode = 1;           // +0x14c (Reset: 1; the point fire sets 3 for the weapons it always aims, 0 after)
    int bulletType = 1;         // +0x150 (TBulletType; Reset: 1)
    bool envDamage = false;     // +0x16e (SetEnvDamage 0x489f50)
    bool stationary = false;    // IsStationary (vtable 0x164): CStationaryWeapon
    uint32_t instanceName = 0;  // +4 (the instance name a CStationaryWeapon's record gives; CEquippedTrigger)
    int restoreParent = -1;     // +0x124 (EquipWeapon: the parent `node` leaves; UnEquipWeapon reattaches it)
    // CSoldier::DropWeapon 0x11c5c8: on the ground, `node` is a scene object of its own with the Havok box
    // CHavokManager::CreateBox 0x184c20 made for it (stepped by CPropManager::UpdateDroppedWeapons); GrabWeapon
    // 0x11c450 removes both and puts the weapon back on the owner's gun joint
    bool dropped = false;
    CRagdoll droppedBody;
    scene::Vec3 target{};       // +0x128 (SetTarget 0x139c88; the RPG's release: 5 x this)
    // +0x120: the round the RPG is loaded with (CProjectileManager::GrabGrenade 0x1918c8 onto the muzzle): a clone
    // of `loadedModel` (the RPG master's "projectile" object), -1 none
    int loaded = -1, loadedModel = -1;
    // +0x1a0: the CLaserAim of a weapon with a "laser" object (InitInstance; FireBulletFX aims it)
    // (a copy of a weapon has none; the weapon going away leaves the effect without its weapon)
    struct LaserHandle {
        std::shared_ptr<effects::LaserAimLink> link;
        LaserHandle() = default;
        LaserHandle(const LaserHandle&) {}
        LaserHandle& operator=(const LaserHandle&) { return *this; }
        ~LaserHandle();
        effects::LaserAimLink* operator->() const { return link.get(); }
        explicit operator bool() const { return link != nullptr; }
    } laser;
    // +0x17c: the muzzle light FireBulletFX keeps a reference to (a copy of a weapon has none; a light the scene
    // manager deleted at a reset is forgotten, not released)
    struct LightHandle {
        CSceneLight* light = nullptr;
        uint32_t generation = 0;
        LightHandle() = default;
        LightHandle(const LightHandle&) {}
        LightHandle& operator=(const LightHandle&) { return *this; }
        ~LightHandle() { Drop(); }
        CSceneLight* Get() const;
        void Drop();  // the held reference released (~CWeapon 0x136e28, FireBulletFX on a hidden / culled weapon)
    } muzzleLight;
    const rifle::Shown* ShownInHands() const;  // (a headset's player holds it himself)
    // FireBulletFX 0x138338 after FireGun: a hidden or culled weapon (ZeroObject +0x18 bits 32 / 33 / 35) lets its
    // light go; otherwise the held light is put at the muzzle and started again (time 0, placed once), or a new
    // CreateDynamicLight at the muzzle is held: soldiers (GetVehiclePtr 0) colour (1, 0.6, 0.2) radius 1.75 life
    // 0.2, vehicles (1, 0.8, 0.4) radius 7 life 0.1
    static void MuzzleLight(LightHandle& held, const scene::Vec3& muzzle, bool vehicle, bool hiddenOrCulled);
    // the weapon object hidden (flag 2 / 11) or outside the last drawn view (UpdateObjects' cull bits)
    static bool HiddenOrCulled(ZeroWorld* w, int node);
    // CHumanScript::AddWound 0x2e18b0: a script kills a man of the other sides, who counts as his own shooter
    static void ScriptedHit(CAISoldier& target);
    // BulletHit 0x1395f8 after the damage message: outside the lessons blood at the hit body part, away from `from`
    // (the shooter's muzzle; nullptr, an explosion: the camera). `impact` (flag 2): with the round's sound and effect.
    static void Bleed(const CAISoldier& target, int part, int damage, const scene::Vec3* from = nullptr,
                      bool impact = false);
    // 0x1399b8. The caller supplies whether the undistorted ray crosses smoke.
    scene::Vec3 DistortBullet(const scene::Vec3& from, const scene::Vec3& to, float variance,
                              bool throughSmoke) const;
    // The world cast for a shot whose gameplay hit resolution has selected no character.
    struct BulletTrace {
        scene::Vec3 end{};
        scene::Vec3 normal{};
        uint32_t material = 0;
        int body = -1;
        bool hit = false;
        bool solverHit = false;
        int hitNode = -1;
    };
    BulletTrace TraceBullet(const scene::Vec3& origin, const scene::Vec3& target, float variance,
                            bool throughSmoke) const;
    enum class RoundUse { fired, reloaded, empty };
    // The ammunition branch of Use (0x1376b0) for a primary firearm. A reload fills the clip in this use.
    RoundUse UseBulletAmmo(const CAISoldier* target);
    // the same with the target's position (GetWorldPos, slot 10) for the close opponent shot (null: no target).
    // `reloaded`: an empty clip was refilled; the round still goes out (Use 0x1376b0 goes on to fire it)
    RoundUse UseBulletAmmoAt(const scene::Vec3* targetPos);
    // Use's empty-clip branch: the owner's ReloadWeapon and the MAINoAmmo / MAILowAmmo stress; false: no rounds
    bool ReloadForUse();
    struct WorldRound {
        RoundUse use;
        BulletTrace trace{};
    };
    // Use a round whose hit resolution selected the world path. The caller supplies the muzzle position, aim
    // point and dispersion inputs after deciding whether the weapon can fire this tick.
    // `resolve`: FireBulletLogic 0x137e28 runs for a round without a target (between the ammunition and the effects)
    WorldRound UseWorldRound(const scene::Vec3& origin, const scene::Vec3& aim, float variance, bool throughSmoke,
                             bool tracers, const CAISoldier* target = nullptr, bool resolve = false);
    void TestBulletInAISpheres(scene::Vec3 muzzle, scene::Vec3 aim, const CAISoldier& target,
                               const CAISoldier* shooter, const CVehicle* vehicle) const;
    // CBulletManager::TestBulletInAISpheres 0x1796e8 with a target actor at `targetPos` (its GetWorldPos); `out`: the
    // target's IsOut (slot 34), `targetActive`: its CAIActor +0x64 bit 1, `targetActor`: the soldier itself when the
    // target is one
    void TestBulletInAISpheres(scene::Vec3 muzzle, scene::Vec3 aim, scene::Vec3 targetPos, bool out, bool targetActive,
                               const CAISoldier* targetActor, const CAISoldier* shooter, const CVehicle* vehicle) const;
    // Use 0x1376b0 for a soldier's round at a vehicle actor (FireGun's target a CAIVehicle): the ammunition, then
    // FireBulletLogic 0x137e28 when `resolve` (not blind), then FireBulletFX's world half when `playEffects`
    RoundUse UseVehicleTargetRound(const scene::Vec3& origin, const scene::Vec3& aim, float variance, bool throughSmoke,
                                   bool tracers, bool playEffects, bool resolve, const CVehicle& target);
    // FireBulletLogic 0x137e28 for a round without a target (after the ammunition, before FireBulletFX)
    void ResolveUntargetedRound(bool throughSmoke);
    void UseVehicleRound(const scene::Vec3& origin, const scene::Vec3& aim, const CVehicle& vehicle,
                         CAISoldier* target, bool firstRound = true, bool vehicleTarget = false);
    RoundUse UseCharacterRound(const scene::Vec3& origin, const scene::Vec3& aim, float variance, bool throughSmoke,
                              bool tracers, bool playEffects, CAISoldier& target);
    float GetBulletRate() const;  // 0x139ec8, seconds to the next round
    int ReserveAmmo() const;
    bool OutOfAmmo() const;     // 0x139d98
    bool IsSAW() const;
    bool UsesTracers() const {
        return !IsSAW() && typeCrc != 0xe4e3865eu && typeCrc != 0x8dea7abau;
    }
    void UpdateFireSound();
    void StopFireSound(bool playTail = true);

private:
    // FireBulletFX 0x138338's world half: the trace, the shot and impact effects and, with `target` given, the struck
    // object's TakeHit (1, or 0 for a round fired at someone: `*target`)
    BulletTrace FireWorldRoundEffects(const scene::Vec3& origin, const scene::Vec3& aim, float variance,
                                      bool throughSmoke, bool tracers, const bool* targeted = nullptr,
                                      const CAISoldier* target = nullptr);
public:
    // FireBulletFX: GetHitObject's object, its parents up to the first game object (here: a generic prop or vehicle),
    // TakeHit(damage, the hit point)
    static CProp* StrikeObject(ZeroWorld* world, const BulletTrace& trace, int damage);
private:
    void DamageCover(CCoverZone& cover, const scene::Vec3& from, CAISoldier* shooter) const;
    void HitSoldier(const scene::Vec3& origin, const scene::Vec3& aim, CAISoldier& target,
                    CAISoldier* shooter, bool tracers, bool playEffects);
    // BulletHit 0x1395f8 (the wound and body part rolls, the damage state); the body part (+0x174)
    int BulletHit(CAISoldier& target, CAISoldier* shooter, const scene::Vec3& origin);
    // FireBulletFX 0x138338 for a hit soldier: the round ends at the hit bone
    void HitSoldierEffects(const scene::Vec3& origin, const scene::Vec3& aim, CAISoldier& target, int part,
                           bool tracers);
    // FireBulletFX 0x138338 of a soldier's round: the hit soldier's effects when FireBulletLogic left a hit on a
    // soldier, else the world half (`requestTarget`: FireBulletFX's argument, the request's target actor); then the
    // VO of the round (0x1393f8) and FireBulletLogic's result cleared
    void FireBulletFX(const scene::Vec3& origin, const scene::Vec3& aim, float variance, bool throughSmoke,
                      bool tracers, const CAISoldier* requestTarget, bool targeted);
    void RoundVO();
    // what FireBulletLogic 0x137e28 leaves for the next FireBulletFX: the target actor (+0x178, dropped when the
    // damage roll passed against a target dead or knocked out), the hit (+0x16d), the body part (+0x174)
    struct PendingRound {
        CAISoldier* soldier = nullptr;
        const CVehicle* vehicle = nullptr;
        bool hit = false;
        int part = 0;
    } m_round;
    void FinishRoundEffects();
    void PlayFireSound();
    scene::Vec3 FireSoundPosition() const;
    void ReleaseShell(ZeroWorld& world) const;  // 0x13a0c8
    bool HasUnlimitedAmmo() const;
    std::shared_ptr<CSoundController> fireLoop;
    uint32_t fireTail = 0;
};

// `node` is the weapon object CWeapon::ChangeOwner moves (+0x118, "gun_body"); `root` the instance (its name, the
// gunner geometry).
class CStationaryWeapon : public CWeapon {
public:
    bool InitInstance(ZeroWorld& world, const LevelStationaryWeapon& record);
    scene::Vec3 GetGunnerPosition() const;                    // 0x13a648
    scene::Vec3 GetGunnerOrientation() const { return direction; }  // 0x13a7d8
    void SetGunnerOrientation(const scene::Vec3& dir);       // 0x13a6d8
    ZeroWorld* world = nullptr;
    int root = -1, body = -1, position = -1;
    scene::Vec3 direction;  // +0x1bc (flat, unit)
    float distance = 0;     // +0x1b8
};

class CPropManager {
public:
    static CPropManager* Get();
    void Reset();
    bool AddStationaryWeapon(ZeroWorld& world, const LevelStationaryWeapon& record);
    const auto& StationaryWeapons() const { return m_stationary; }
    CStationaryWeapon* FindStationaryWeapon(uint32_t name) const;  // 0x196170
    void AddGenericProp(CProp& prop);
    void RegisterAnimation(CAnimProp& prop) { m_animations.push_back(&prop); }
    CAnimProp* FindAnimationInstance(uint32_t name) const;
    void DeactivateAnimProp(uint32_t name);
    void UpdateAnimations(float dt);
    void InteractWithSoldier(const scene::Vec3& position);
    void InteractWithGrenade(const scene::Vec3& position);
    void InteractByRadius(const scene::Vec3& position, float radius, float seconds);
    void AddAnimProp(const LevelProp& prop);
    const LevelProp* FindAnimProp(uint32_t name) const;
    const std::vector<CProp*>& GenericProps() const { return m_genericProps; }
    // CSceneManager's breakable list (+0 count, +4 newest, +8 oldest; CProp::InitInstance and CBuilding::InitInstance
    // add to it): the generic props and the world object's "|prp_" objects in creation order
    void AddBreakable(CProp& prop) { m_breakables.push_back(&prop); }
    const std::vector<CProp*>& Breakables() const { return m_breakables; }
    void LoadHealthModifiers();
    float GetHealthModifier(uint32_t mesh) const;
    CProp* FindGenericProp(uint32_t name) const;
    void AddWeaponDescriptor(ZeroWorld& w, const LevelWeapon& d);  // 0x1961d0
    const LevelWeapon* FindWeapon(uint32_t type) const;            // 0x195f88
    CWeapon* CreateWeapon(ZeroWorld& w, const LevelWeapon& d);     // 0x196048
    CWeapon* CreateWeapon(ZeroWorld& w, uint32_t type);            // 0x196098 (null: no descriptor)
    const std::vector<LevelWeapon>& Descriptors() const { return m_descriptors; }
    CWeapon* grenadeMaster[5] = {};  // +0x48 .. +0x58
    // The Havok world's step (CHavokManager::Update 0x18a450) for the dropped weapons' boxes; their objects follow
    // the bodies
    void UpdateDroppedWeapons(ZeroWorld& w, float dt);

private:
    std::vector<LevelWeapon> m_descriptors;
    std::vector<std::unique_ptr<CStationaryWeapon>> m_stationary;
    std::vector<std::unique_ptr<CWeapon>> m_weapons;  // every CWeapon created (the original's heap objects)
    std::unordered_map<uint32_t, float> m_healthModifiers;
    std::vector<CProp*> m_genericProps;
    std::vector<CProp*> m_breakables;
    std::vector<LevelProp> m_animProps;
    std::vector<CAnimProp*> m_animations;
};

}  // namespace fsw::game
