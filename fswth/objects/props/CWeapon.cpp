#include "fswth/objects/props/CWeapon.h"

#include <cstdio>

#include "fswth/ai/CAIGesticulator.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/effects/CLaserAim.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Messages.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCheatCodeManager.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CLoadSaveManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/buildings/Building.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static const float PRECISION_CONE_TAN_DEFAULT = 0.03f;
[[maybe_unused]] static const char *PRECISION_FIRE_CURSOR_DEFAULT = "HUD_wpn_sniping_01";
float CWeapon::SMOKE_ARC = 120.0f;
float CWeapon::SMOKE_DELAY = 0.5f;
float CWeapon::SMOKE_DETONATION = 0.3f;
static bool s_NoCannonSoundHack;
const int CMountedWeapon::_LoadSaveType = CLoadSaveManager::Get().AttachCreator(CMountedWeapon::LoadSaveCreateInstance, "CMountedWeapon");
static CWeaponParams g_M4Params = {
        .name = CRC("m4"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m4"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4AirstrikeParams = {
        .name = CRC("m4_airstrike"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bLaserAim = true,
        .bAirStrike = true, .bDrawStreaks = true, .shotSound = CRC("weapons::wpn_m4_sshot"),
        .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4, .minBurstCount = 3, .maxBurstCount = 5,
        .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f,
        .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m4"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4_1Params = {
        .name = CRC("m4_1"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m4"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4_2Params = {
        .name = CRC("m4_2"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m4"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4GRParams = {
        .name = CRC("m4_m203"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_M203,
        .velocity = 25.0f, .projType = CProjectile::PR_M4GRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_SHOOT_M203, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.m4m203"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4GR_1Params = {
        .name = CRC("m4_m203_1"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_M203,
        .velocity = 25.0f, .projType = CProjectile::PR_M4GRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_SHOOT_M203, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.m4m203"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4GR_2Params = {
        .name = CRC("m4_m203_2"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_M203,
        .velocity = 25.0f, .projType = CProjectile::PR_M4GRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_SHOOT_M203, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.m4m203"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_SAWParams = {
        .name = CRC("saw"), .clipSize = 200, .mesh = CRC("us_saw"), .bCanSuppress = true,
        .loopSound = CRC("weapons::wpn_saw_loop"), .tailSound = CRC("weapons::wpn_saw_end"),
        .muzzleEffect = CRC("muzzle_flash_saw"), .bulletType = AMMO_M4, .minBurstCount = 3, .maxBurstCount = 5,
        .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f,
        .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_SAW, TRIGGER_RELOAD_SAW_OC, TRIGGER_RELOAD_SAW_OC_LOW, TRIGGER_RELOAD_SAW_OC_LF, TRIGGER_RELOAD_SAW_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SPRAY,
        .viewedName = CRC("weaponnames.saw"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_HKG3Params = {
        .name = CRC("hkg3"), .clipSize = 20, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.hkg3"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_HKG3AirstrikeParams = {
        .name = CRC("hkg3_airstrike"), .clipSize = 20, .mesh = CRC("gb_wpn_m4_grenade"), .bLaserAim = true,
        .bAirStrike = true, .bDrawStreaks = true, .shotSound = CRC("weapons::wpn_m4_sshot"),
        .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4, .minBurstCount = 3, .maxBurstCount = 5,
        .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f,
        .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.hkg3"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_HKG3GRParams = {
        .name = CRC("hkg3_grenade"), .clipSize = 20, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_M203,
        .velocity = 25.0f, .projType = CProjectile::PR_M4GRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_SHOOT_M203, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.hkg3gr"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4MilesParams = {
        .name = CRC("m4_miles"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m4"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M4GRMilesParams = {
        .name = CRC("m4_m203_miles"), .clipSize = 30, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M4,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_M203,
        .velocity = 25.0f, .projType = CProjectile::PR_M4GRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_SHOOT_M203, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.m4"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_SAWMilesParams = {
        .name = CRC("saw_miles"), .clipSize = 200, .mesh = CRC("us_saw"), .bCanSuppress = true,
        .loopSound = CRC("weapons::wpn_saw_loop"), .tailSound = CRC("weapons::wpn_saw_end"),
        .muzzleEffect = CRC("muzzle_flash_saw"), .bulletType = AMMO_M4, .minBurstCount = 15, .maxBurstCount = 15,
        .minBurstCountSuppress = 15, .maxBurstCountSuppress = 15, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f,
        .bulletRate = 0.1f, .bulletRadius = 0.1f, .firepower = 1.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_SAW, TRIGGER_RELOAD_SAW_OC, TRIGGER_RELOAD_SAW_OC_LOW, TRIGGER_RELOAD_SAW_OC_LF, TRIGGER_RELOAD_SAW_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SPRAY,
        .viewedName = CRC("weaponnames.saw"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_AK47Params = {
        .name = CRC("ak47"), .clipSize = 30, .mesh = CRC("gb_wpn_ak47_01"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_ak47"), .bulletType = AMMO_AK47,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_OF, TRIGGER_RELOAD_OF_OC, TRIGGER_RELOAD_OF_OC_LOW, TRIGGER_RELOAD_OF_OC_LF, TRIGGER_RELOAD_OF_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.ak47"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_AK47_1Params = {
        .name = CRC("ak47_1"), .clipSize = 30, .mesh = CRC("gb_wpn_ak47_01"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_ak47"), .bulletType = AMMO_AK47,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_OF, TRIGGER_RELOAD_OF_OC, TRIGGER_RELOAD_OF_OC_LOW, TRIGGER_RELOAD_OF_OC_LF, TRIGGER_RELOAD_OF_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.ak47"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_AK47_2Params = {
        .name = CRC("ak47_2"), .clipSize = 30, .mesh = CRC("gb_wpn_ak47_01"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_ak47"), .bulletType = AMMO_AK47,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_OF, TRIGGER_RELOAD_OF_OC, TRIGGER_RELOAD_OF_OC_LOW, TRIGGER_RELOAD_OF_OC_LF, TRIGGER_RELOAD_OF_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.ak47"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_RPKParams = {
        .name = CRC("rpk"), .clipSize = 200, .mesh = CRC("us_saw"), .bCanSuppress = true,
        .loopSound = CRC("weapons::wpn_saw_loop"), .tailSound = CRC("weapons::wpn_saw_end"),
        .muzzleEffect = CRC("muzzle_flash_saw"), .bulletType = AMMO_AK47, .minBurstCount = 15, .maxBurstCount = 15,
        .minBurstCountSuppress = 15, .maxBurstCountSuppress = 15, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f,
        .bulletRate = 0.1f, .bulletRadius = 0.1f, .firepower = 1.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_SAW, TRIGGER_RELOAD_SAW_OC, TRIGGER_RELOAD_SAW_OC_LOW, TRIGGER_RELOAD_SAW_OC_LF, TRIGGER_RELOAD_SAW_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SPRAY,
        .viewedName = CRC("weaponnames.rpk"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_RPG7Params = {
        .name = CRC("rpg7"), .mesh = CRC("gb_wpn_rpg7_01"), .bulletType = AMMO_NONE, .minBurstDelay = 0.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_rpg7_rocket_01"), .projectileType = AMMO_RPG7,
        .velocity = 25.0f, .projType = CProjectile::PR_RPGGRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_RPG, TRIGGER_RELOAD_RPG_OC, TRIGGER_RELOAD_RPG_OC_LOW, TRIGGER_RELOAD_RPG_OC_LF, TRIGGER_RELOAD_RPG_OC_RT},
        .shootAnim = TRIGGER_SHOOT_RPG, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.rpg7"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_RPG7EmptyParams = {
        .name = CRC("rpg7_empty"), .mesh = CRC("gb_wpn_rpg7_01"), .bulletType = AMMO_NONE, .minBurstDelay = 0.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_rpg7_rocket_01"), .projectileType = AMMO_RPG7,
        .velocity = 25.0f, .projType = CProjectile::PR_RPGGRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_RPG, TRIGGER_RELOAD_RPG_OC, TRIGGER_RELOAD_RPG_OC_LOW, TRIGGER_RELOAD_RPG_OC_LF, TRIGGER_RELOAD_RPG_OC_RT},
        .shootAnim = TRIGGER_SHOOT_RPG, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.rpg7"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_RPG27Params = {
        .name = CRC("rpg27"), .mesh = CRC("gb_wpn_rpg27_01"), .bLaserAim = true, .bulletType = AMMO_NONE,
        .minBurstDelay = 0.0f, .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_rpg27_rocket_01"),
        .projectileType = AMMO_RPG27, .velocity = 25.0f, .projType = CProjectile::PR_RPGGRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_RPG, TRIGGER_RELOAD_RPG_OC, TRIGGER_RELOAD_RPG_OC_LOW, TRIGGER_RELOAD_RPG_OC_LF, TRIGGER_RELOAD_RPG_OC_RT},
        .shootAnim = TRIGGER_SHOOT_RPG, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.rpg27"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M82Params = {
        .name = CRC("m82a1"), .clipSize = 10, .mesh = CRC("gb_wpn_m82a1_01"), .bSniper = true, .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_ak47"), .bulletType = AMMO_M82,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_M82, TRIGGER_RELOAD_M82_OC, TRIGGER_RELOAD_M82_OC_LOW, TRIGGER_RELOAD_M82_OC_LF, TRIGGER_RELOAD_M82_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m82a1"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M24Params = {
        .name = CRC("m24"), .clipSize = 5, .mesh = CRC("gb_wpn_m4_grenade"), .bSniper = true, .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M24,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m24"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_M1014Params = {
        .name = CRC("m1014"), .clipSize = 6, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_M1014,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.m1014"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_SMAWParams = {
        .name = CRC("smaw"), .mesh = CRC("gb_wpn_rpg7_01"), .bulletType = AMMO_NONE, .minBurstDelay = 0.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_rpg7_rocket_01"), .projectileType = AMMO_RPG7,
        .velocity = 25.0f, .projType = CProjectile::PR_RPGGRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD_SMAW, TRIGGER_RELOAD_SMAW_OC, TRIGGER_RELOAD_SMAW_OC_LOW, TRIGGER_RELOAD_SMAW_OC_LF, TRIGGER_RELOAD_SMAW_OC_RT},
        .shootAnim = TRIGGER_SHOOT_RPG, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.smaw"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_Mini50Params = {
        .name = CRC("mini50"), .clipSize = 60, .mesh = CRC("gb_wpn_m4_grenade"), .bDrawStreaks = true,
        .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"), .bulletType = AMMO_MINI50,
        .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f, .bulletRadius = 0.1f, .firepower = 1.0f,
        .precisionTimer = 2.5f, .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED,
        .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SPRAY,
        .viewedName = CRC("weaponnames.mini50"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_HKPSG1Params = {
        .name = CRC("hkpsg1"), .clipSize = 6, .mesh = CRC("gb_wpn_m4_grenade"), .bSniper = true,
        .bDrawStreaks = true, .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"),
        .bulletType = AMMO_M1014, .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3,
        .maxBurstCountSuppress = 5, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f,
        .bulletRadius = 0.1f, .firepower = 1.0f, .precisionTimer = 2.5f, .projectileType = AMMO_NONE,
        .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.hkpsg1"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_DragunovParams = {
        .name = CRC("dragunov"), .clipSize = 5, .mesh = CRC("gb_wpn_m4_grenade"), .bLaserAim = true, .bSniper = true,
        .bDrawStreaks = true, .shotSound = CRC("weapons::wpn_m4_sshot"), .muzzleEffect = CRC("muzzle_flash_m4"),
        .bulletType = AMMO_M24, .minBurstCount = 3, .maxBurstCount = 5, .minBurstCountSuppress = 3,
        .maxBurstCountSuppress = 5, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.2f,
        .bulletRadius = 0.1f, .firepower = 1.0f, .precisionTimer = 2.5f, .projectileType = AMMO_NONE,
        .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_RELOAD, TRIGGER_RELOAD_OC, TRIGGER_RELOAD_OC_LOW, TRIGGER_RELOAD_OC_LF, TRIGGER_RELOAD_OC_RT},
        .shootAnim = TRIGGER_NONE, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_SNIPE,
        .viewedName = CRC("weaponnames.dragunov"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_SA7Params = {
        .name = CRC("sa7"), .mesh = CRC("gb_wpn_rpg7_01"), .bulletType = AMMO_NONE, .minBurstDelay = 0.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_rpg7_rocket_01"), .projectileType = AMMO_RPG7,
        .velocity = 25.0f, .projType = CProjectile::PR_RPGGRENADE,
        .projectileSound = CRC("weapons::wpn_m203_grenade_launch"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_SHOOT_M203, .horizLimit = 45, .vertLimit = 45, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.sa7"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_HumveeGunParams = {
        .name = CRC("humvee_gun"), .clipSize = 30, .mesh = CRC("gb_wpn_emplacedmk19_01"), .bInfiniteAmmo = true,
        .bDrawStreaks = true, .shotSound = CRC("weapons::wpn_m4_sshot"),
        .muzzleEffect = CRC("muzzle_flash_crewserve"), .bulletType = AMMO_MOUNTED_BULLETS, .minBurstCount = 15,
        .maxBurstCount = 15, .minBurstCountSuppress = 15, .maxBurstCountSuppress = 15, .minBurstDelay = 0.5f,
        .maxBurstDelay = 1.0f, .bulletRate = 0.1f, .bulletRadius = 0.1f, .firepower = 4.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE_OC, IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE, IDLE_GNR_HUMVEE_OC, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_NONE, .horizLimit = 30, .vertLimit = 15, .precisionType = PRECISIONFIRE_SPRAY,
        .viewedName = CRC("weaponnames.hmmvmg"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_CrewserveParams = {
        .name = CRC("crewserve"), .clipSize = 30, .mesh = CRC("gb_wpn_emplacedm2hb_01"), .bInfiniteAmmo = true,
        .bDrawStreaks = true, .shotSound = CRC("weapons::wpn_m4_sshot"),
        .muzzleEffect = CRC("muzzle_flash_crewserve"), .bulletType = AMMO_MOUNTED_BULLETS, .minBurstCount = 15,
        .maxBurstCount = 15, .minBurstCountSuppress = 15, .maxBurstCountSuppress = 15, .minBurstDelay = 0.5f,
        .maxBurstDelay = 1.0f, .bulletRate = 0.1f, .bulletRadius = 0.1f, .firepower = 4.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_NONE, .horizLimit = 15, .vertLimit = 15, .precisionType = PRECISIONFIRE_SPRAY,
        .viewedName = CRC("weaponnames.mg"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_PKMBParams = {
        .name = CRC("pkmb"), .clipSize = 100, .mesh = CRC("gb_wpn_emplacedpkmb_01"), .bInfiniteAmmo = true,
        .bDrawStreaks = true, .loopSound = CRC("weapons::wpn_tech_gun_loop"),
        .tailSound = CRC("weapons::wpn_tech_gun_end"), .muzzleEffect = CRC("muzzle_flash_m4"),
        .bulletType = AMMO_MOUNTED_BULLETS, .minBurstCount = 15, .maxBurstCount = 15, .minBurstCountSuppress = 15,
        .maxBurstCountSuppress = 15, .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.1f,
        .bulletRadius = 0.1f, .firepower = 4.0f, .precisionTimer = 2.5f, .projectileType = AMMO_NONE,
        .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_GNR, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_NONE, .horizLimit = 15, .vertLimit = 15, .precisionType = PRECISIONFIRE_SPRAY,
        .viewedName = CRC("weaponnames.mg"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_BradleyMachineGunParams = {
        .name = CRC("bradley_machinegun"), .clipSize = 30, .mesh = CRC("machinegun"), .bInfiniteAmmo = true,
        .bDrawStreaks = true, .loopSound = CRC("weapons::wpn_bradley_machinegun_loop"),
        .muzzleEffect = CRC("muzzle_flash_bradley"), .bulletType = AMMO_MOUNTED_BULLETS, .minBurstCount = 15,
        .maxBurstCount = 15, .minBurstCountSuppress = 15, .maxBurstCountSuppress = 15, .minBurstDelay = 0.5f,
        .maxBurstDelay = 1.0f, .bulletRate = 0.1f, .bulletRadius = 0.3f, .firepower = 4.0f, .precisionTimer = 2.5f,
        .projectileType = AMMO_NONE, .projType = CProjectile::PR_UNDEFINED, .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_NONE, .precisionType = PRECISIONFIRE_SPRAY, .viewedName = CRC("weaponnames.bradleymg"),
        .precisionCursor = CRC("hud_wpn_sniping_01"), .precisionConeTan = 0.03f};
static CWeaponParams g_BradleyCannonParams = {
        .name = CRC("bradley_cannon"), .clipSize = 5, .mesh = CRC("cannon"), .bulletType = AMMO_NONE,
        .minBurstCount = 5, .maxBurstCount = 5, .minBurstCountSuppress = 5, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.1f, .bulletRadius = 0.1f, .firepower = 4.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_BRADLEY_SHELLS,
        .velocity = 200.0f, .projType = CProjectile::PR_BRADLEYSHELL,
        .projectileSound = CRC("weapons::wpn_bradley_maingun_fire"),
        .projectileMuzzleEffect = CRC("muzzle_flash_tank"), .ShotsPerVolley = 5,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_NONE, .precisionType = PRECISIONFIRE_LAUNCH,
        .viewedName = CRC("weaponnames.bradleycannon"), .precisionCursor = CRC("hud_wpn_sniping_01"),
        .precisionConeTan = 0.03f};
static CWeaponParams g_BMPCannonParams = {
        .name = CRC("bmp_cannon"), .clipSize = 1, .mesh = CRC("machinegun"), .bulletType = AMMO_NONE,
        .minBurstCount = 5, .maxBurstCount = 5, .minBurstCountSuppress = 5, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.1f, .bulletRadius = 0.1f, .firepower = 4.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_BMP_SHELLS,
        .velocity = 200.0f, .projType = CProjectile::PR_BMPSHELL, .projectileSound = CRC("weapons::tank_gun"),
        .projectileMuzzleEffect = CRC("muzzle_flash_tank"), .ShotsPerVolley = 1,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_NONE, .precisionType = PRECISIONFIRE_LAUNCH, .viewedName = CRC("weaponnames.bmpcannon"),
        .precisionCursor = CRC("hud_wpn_sniping_01"), .precisionConeTan = 0.03f};
static CWeaponParams g_SmokeLauncherParams = {
        .name = CRC("smoke_launcher"), .clipSize = 1, .mesh = CRC("smoke_dischargers"), .bulletType = AMMO_NONE,
        .minBurstCount = 5, .maxBurstCount = 5, .minBurstCountSuppress = 5, .maxBurstCountSuppress = 5,
        .minBurstDelay = 0.5f, .maxBurstDelay = 1.0f, .bulletRate = 0.1f, .bulletRadius = 0.1f, .firepower = 4.0f,
        .precisionTimer = 2.5f, .projectile = CRC("gb_wpn_m203grenade_01"), .projectileType = AMMO_BMP_SHELLS,
        .velocity = 100.0f, .projType = CProjectile::PR_SMOKEGRENADE,
        .projectileSound = CRC("vehicles::bradley_smoke"), .projectileMuzzleEffect = CRC("muzzle_flash_tank"),
        .ShotsPerVolley = 4,
        .idlePostures = {IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE, IDLE_NONE},
        .reloadAnims = {TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE, TRIGGER_NONE},
        .shootAnim = TRIGGER_NONE, .precisionType = PRECISIONFIRE_LAUNCH, .viewedName = CRC("weaponnames.bmpcannon"),
        .precisionCursor = CRC("hud_wpn_sniping_01"), .precisionConeTan = 0.03f};
static CWeaponParams *g_WeaponParams[WEAPON_COUNT] = {nullptr,
        &g_M4Params, &g_M4AirstrikeParams, &g_M4_1Params, &g_M4_2Params, &g_M4GRParams, &g_M4GR_1Params,
        &g_M4GR_2Params, &g_SAWParams, &g_HKG3Params, &g_HKG3AirstrikeParams, &g_HKG3GRParams, &g_M4MilesParams,
        &g_M4GRMilesParams, &g_SAWMilesParams, &g_AK47Params, &g_AK47_1Params, &g_AK47_2Params, &g_RPKParams,
        &g_RPG7Params, &g_RPG7EmptyParams, &g_RPG27Params, &g_M82Params, &g_M24Params, &g_M1014Params, &g_SMAWParams,
        &g_Mini50Params, &g_HKPSG1Params, &g_DragunovParams, &g_SA7Params, &g_HumveeGunParams, &g_CrewserveParams,
        &g_PKMBParams, &g_BradleyMachineGunParams, &g_BradleyCannonParams, &g_BMPCannonParams,
        &g_SmokeLauncherParams};

static WEAPON_TYPE FindType(CRC name) {
    for (int type = WEAPON_M4; type < WEAPON_COUNT; type++) {
        if (g_WeaponParams[type]->name == name)
            return static_cast<WEAPON_TYPE>(type);
    }
    return WEAPON_NONE;
}

static constexpr int MAX_COUNT = 99;
// Bullets may exceed it
static bool HasLimit(AMMO_TYPE type) { return type >= AMMO_FRAGGRENADE; }

static bool IsUnlimited(AMMO_TYPE type) {
    CCheatCodeManager &kCheats = CCheatCodeManager::Get();
    if (type == AMMO_FRAGGRENADE || type == AMMO_SMOKEGRENADE)
        return CGameWorld::_bUnlimitedGrenades || kCheats.IsCheatSet(CCheatCodeManager::eUnlimitedGrenades);
    return CGameWorld::_bUnlimitedAmmo || kCheats.IsCheatSet(CCheatCodeManager::eUnlimitedAmmo);
}

CInventory::CInventory() {
    for (int i = 0; i < 18; i++)
        _Count[i] = _MaxCount[i] = 0;
}

void CInventory::InitAddAmmo(AMMO_TYPE type, int count) {
    int total = _MaxCount[type] + count;
    if (HasLimit(type) && total > MAX_COUNT)
        total = MAX_COUNT;
    if (total < 0)
        total = 0;
    _MaxCount[type] = _Count[type] = total;
}

void CInventory::InitRemoveAmmo(AMMO_TYPE type, int count) {
    _MaxCount[type] -= count;
    if (_MaxCount[type] < 0)
        _MaxCount[type] = 0;
    if (_Count[type] > _MaxCount[type])
        _Count[type] = _MaxCount[type];
}

void CInventory::InitSetAmmo(AMMO_TYPE type, int count) {
    if (HasLimit(type) && count > MAX_COUNT)
        count = MAX_COUNT;
    _MaxCount[type] = _Count[type] = count;
}

void CInventory::AddAmmoCASEVAC(AMMO_TYPE type, int count) {
    if (_Count[type] >= _MaxCount[type])
        return;
    _Count[type] += count;
    if (_Count[type] > _MaxCount[type])
        _Count[type] = _MaxCount[type];
}

void CInventory::AddAmmo(AMMO_TYPE type, int count) {
    const int limit = HasLimit(type) ? MAX_COUNT : _MaxCount[type];
    _Count[type] += count;
    if (_Count[type] > limit)
        _Count[type] = limit;
}

int CInventory::GetCount(AMMO_TYPE type) const {
    if (type == AMMO_NONE)
        return 0;
    return IsUnlimited(type) ? _MaxCount[type] : _Count[type];
}

int CInventory::GetMaxCount(AMMO_TYPE type) const {
    return type == AMMO_NONE ? 0 : _MaxCount[type];
}

bool CInventory::GetAmmo(AMMO_TYPE type, int count) {
    if (IsUnlimited(type) && _MaxCount[type] > 0)
        return true;
    if (!_Count[type])
        return false;
    _Count[type] -= count;
    if (_Count[type] < 0)
        _Count[type] = 0;
    return true;
}

bool CInventory::LowOnAmmo(AMMO_TYPE type) const {
    return _Count[type] < 10;
}

void CInventory::Save(CBitStream *pStream) {
    for (int i = 0; i < 18; i++) {
        pStream->WriteI32(_Count[i]);
        pStream->WriteI32(_MaxCount[i]);
    }
}

void CInventory::Load(CBitStream *pStream) {
    for (int i = 0; i < 18; i++) {
        _Count[i] = pStream->ReadI32();
        _MaxCount[i] = pStream->ReadI32();
    }
}

AMMO_TYPE CInventory::FindGrenadeAmmo(GRENADE_TYPE type) {
    if (type == GRENADE_FRAG)
        return AMMO_FRAGGRENADE;
    return type == GRENADE_SMOKE ? AMMO_SMOKEGRENADE : AMMO_NONE;
}

AMMO_TYPE CInventory::FindWeaponAmmo(WEAPON_TYPE type, bool projectile) {
    return projectile ? g_WeaponParams[type]->projectileType : g_WeaponParams[type]->bulletType;
}

static bool CanUseAmmo(CAITeam *team, int ammo) {
    if (ammo == AMMO_M4 || ammo == AMMO_AK47 || ammo == AMMO_FRAGGRENADE || ammo == AMMO_SMOKEGRENADE)
        return true;
    for (auto *pNode = team->_Soldiers.first; pNode; pNode = pNode->next) {
        const CWeaponParams *pParams = pNode->info->GetSoldier()->_pPrimaryWeapon->_pParams;
        if (pParams->bulletType == ammo || pParams->projectileType == ammo)
            return true;
    }
    return false;
}

void CInventory::Split(CAITeam *team1, CAITeam *team2) {
    CInventory *pFirst = new CInventory, *pSecond = new CInventory;
    for (int i = 0; i < 18; i++) {
        const bool use1 = CanUseAmmo(team1, i), use2 = CanUseAmmo(team2, i);
        if (use1 == use2) {
            pSecond->_Count[i] = _Count[i] / 2;
            pSecond->_MaxCount[i] = _MaxCount[i] / 2;
        } else if (use2) {
            pSecond->_Count[i] = _Count[i];
            pSecond->_MaxCount[i] = _MaxCount[i];
        }
        pFirst->_Count[i] = _Count[i] - pSecond->_Count[i];
        pFirst->_MaxCount[i] = _MaxCount[i] - pSecond->_MaxCount[i];
        _Count[i] = _MaxCount[i] = 0;
    }
    team1->_pInventory = pFirst;
    team1->_Flags |= 0x2000;
    team2->_pInventory = pSecond;
    team2->_Flags |= 0x2000;
}

void CInventory::Combine(CAITeam *team1, CAITeam *team2) {
    const CInventory &a = *team1->_pInventory, &b = *team2->_pInventory;
    for (int i = 0; i < 18; i++) {
        _MaxCount[i] = a._MaxCount[i] + b._MaxCount[i];
        _Count[i] = a._Count[i] + b._Count[i];
        if (_Count[i] > _MaxCount[i])
            _Count[i] = _MaxCount[i];
    }
}

CWeapon::CWeapon(WEAPON_TYPE type)
    : _pMuzzleObject(nullptr), _pShellObject(nullptr), _pLight(nullptr), _bBulletFired(false), _Type(type),
      _pParams(g_WeaponParams[type]), _Ammo{}, _pInventory(nullptr), _FiringMode(FIRING_POINT), _NextBendForce(0.0f),
      _BulletCount(0), _BulletTime(0.0f), _BurstTime(0.0f), _BurstDelay(0.0f), _pTarget(nullptr),
      _pSoundController(nullptr), _pSoundSource(nullptr), _NumVolleys(0), _CurShot(0), _pProjectile(nullptr),
      _pLaserAim(nullptr) {
    if (type != WEAPON_NONE)
        _Ammo[0] = _pParams->clipSize;
}

CWeapon::~CWeapon() {
    if (_pSoundController)
        _pSoundController->Release();
    if (_pSoundSource)
        _pSoundSource->Release();
    if (_pProjectile) {
        _pProjectile->Attach(nullptr);
        _pProjectile->Kill();
        _pProjectile->Release();
    }
    if (_pLight)
        _pLight->Release();
    if (_pLaserAim) {
        _pLaserAim->Enable(false);
        _pLaserAim->_pWeapon = nullptr;
    }
}

void CWeapon::InitInstance() {
    LoadMesh(this, _pParams->mesh, true);
    if (GetChild())
        GetChild()->SetLocalMatrix(GetIdentityMatrix());
    id = _pParams->name;
    _pMuzzleObject = Find(CRC("muzzle"));
    _pShellObject = Find(CRC("shell"));
    if (_Type == WEAPON_M4 || _Type == WEAPON_M4_1 || _Type == WEAPON_M4_2 || _Type == WEAPON_M4_AIRSTRIKE
            || _Type == WEAPON_HKG3 || _Type == WEAPON_HKG3_AIRSTRIKE) {
        if (ZeroObject *pGrenade = Find(CRC("grenade")))
            pGrenade->SetHidden(true);
    }
    if (_Type == WEAPON_M82) {
        if (ZeroObject *pBipod = Find(CRC("bipod_open")))
            pBipod->SetHidden(true);
    }
    if (IsProjectileWeapon())
        _FiringMode = FIRING_PROJECTILE;
    ZeroObject *pMuzzle = Find(CRC("muzzle"));
    if (pMuzzle && _pParams->bLaserAim) {
        pMuzzle->SetHidden(false);
        pMuzzle->AttachMesh(nullptr);
        _pLaserAim = new CLaserAim(this, pMuzzle);
        CEffectsManager::Get().AttachEffect(_pLaserAim);
    }
    _pTarget = nullptr;
    _NextBendForce = 0.0f;
}

void CWeapon::InitInstance(CVehicle *pVeh) {
    // The weapon takes the place of the vehicle's node of its name, the node goes below it
    ZeroObject *pNode = pVeh->Find(_pParams->mesh);
    Attach(pNode->parent);
    Release();
    pNode->AddRef();
    pNode->Detach();
    pNode->Attach(this);
    pNode->Release();
    SetLocalMatrix(static_cast<const ZeroMatrix &>(pNode->_LocalMtx));
    pNode->SetLocalMatrix(GetIdentityMatrix());
    UpdateWorldMatrix(true);
    id = _pParams->name;
    _pMuzzleObject = Find(CRC("muzzle"));
    if (!_pMuzzleObject)
        _pMuzzleObject = Find(CRC("CannonBarrelFlashBig"));
    _pShellObject = Find(CRC("shell"));
    _NextBendForce = 0.0f;
}

void CWeapon::SetInventory(CInventory *inventory) {
    _pInventory = inventory;
}

void CWeapon::LoadSmokeLauncher() {
    ZeroFile file("tanks.ini", "rb");
    if (!file)
        return;
    if (!file.ReadSectionToken("[SmokeLauncher]", "SMOKE_ARC", " = %f", &SMOKE_ARC))
        SMOKE_ARC = 120.0f;
    if (!file.ReadSectionToken("[SmokeLauncher]", "SMOKE_DETONATION", " = %f", &SMOKE_DETONATION))
        SMOKE_DETONATION = 0.3f;
    if (!file.ReadSectionToken("[SmokeLauncher]", "SMOKE_DELAY", " = %f", &SMOKE_DELAY))
        SMOKE_DELAY = 0.3f;
}

void CWeapon::DistortBullet(const ZeroVector3 &kFrom, ZeroVector3 &kTarget, float fVariance, bool bSuppress) {
    if (fVariance <= 0.0f)
        return;
    if (CParticleManager::Get().TraceLine(kFrom, kTarget, nullptr, nullptr))
        fVariance += 10.0f;
    ZeroRandom &kRand = CRandomManager::Get().GetProjectileRand();
    const ZeroVector3 kPath = kTarget - kFrom;
    const float fAngle = kRand.GetRandFloat() * 3.1415927f;
    const float fOffset = kPath.GetLength() * kRand.GetRandFloat() * fVariance * 0.0075f;
    const ZeroVector3 kDir = kPath.GetNormalize();
    const ZeroVector3 kSide(-kDir.z, 0.0f, kDir.x);
    kTarget += kSide * (Zero_sin(fAngle) * fOffset) + ZeroVector3(0.0f, -(Zero_cos(fAngle) * fOffset), 0.0f);
}

void CWeapon::ReleaseShell() {
    if (_pShellObject)
        CEffectsManager::Get().CreateShell(_pShellObject->GetWorldPositionFast(),
                _pMuzzleObject->GetWorldDirectionFast(), _pShellObject->GetWorldDirectionFast(), 1.0f);
}

void CWeapon::EnableLaser(bool bEnable) {
    if (_pLaserAim)
        _pLaserAim->Enable(bEnable);
}

bool CWeapon::IsLaserEnabled() {
    return _pLaserAim && _pLaserAim->_bEnabled;
}

ZeroVector3 CWeapon::GetLaserTarget() {
    return _pLaserAim ? _pLaserAim->_laserDest : ZeroVector3(0.0f, 0.0f, 0.0f);
}

void CWeapon::FireVisualBullet() {
    if (_pLaserAim && _pTarget)
        _pLaserAim->SetTarget(_pTarget);
    const ZeroVector3 &kMuzzle = GetMuzzlePos();
    const ZeroVector3 kDirection = (_Target - kMuzzle).GetNormalize();
    const ZeroVector3 kFrom = kMuzzle + kDirection * 1.5f;
    ZeroVector3 kDistortedTarget = _Target + kDirection * 100.0f;
    DistortBullet(kFrom, kDistortedTarget, _FiringMode == FIRING_PRECISION ? 0.0f : 10.0f, false);
    const bool bFlash = CreateFlash(kMuzzle);
    ReleaseShell();
    CGameObject *pSkipObject = nullptr;
    if (_pTarget && _pTarget->_pActor) {
        if (CAIVehicle *pVehicle = _pTarget->_pActor->GetVehiclePtr())
            pSkipObject = pVehicle->GetVehicle();
    }
    FirePhysicalBullet(kFrom, kDistortedTarget, static_cast<short>(static_cast<int>(_pParams->firepower)) * 2,
            _pParams->bulletRadius, &kDistortedTarget, pSkipObject, true);
    const bool bStreak = _pParams->bulletRadius > 0.1f
            || (_pParams->bDrawStreaks && CRandomManager::Get().GetEffectsRand().GetRandFloat() < 0.3f);
    CEffectsManager::Get().FireGun(kMuzzle, kDistortedTarget, bStreak, _pParams->muzzleEffect, false, bFlash);
}

bool CWeapon::FirePhysicalBullet(const ZeroVector3 &kFrom, const ZeroVector3 &kTo, const int lDamage,
        const float fBulletRadius, ZeroVector3 *pHitPos, CGameObject *pSkipObject, bool bPlaySound) {
    CHavokUtils::CCastResult kResult(0x3f);
    if (!CHavokUtils::CastRay(kFrom, kTo, kResult, HK_LAYER_RAYCAST_BULLET, 0))
        return false;
    if (kResult._pObject) {
        CHavokUtils::ActivateBullet(kResult._pObject);
        // The object that owns the part that was hit
        ZeroObject *pObject = kResult._pObject;
        while (!pObject->IsTypeID(CBuilding::rtti.typeId) && !pObject->IsTypeID(CProp::rtti.typeId)
                && !pObject->IsTypeID(CAnimProp::rtti.typeId) && !pObject->IsTypeID(CHuman::rtti.typeId)
                && !(pObject->_Flags & 0x600) && pObject->parent)
            pObject = pObject->GetParent();
        if (pObject != pSkipObject && pObject->IsTypeID(CGameObject::rtti.typeId))
            static_cast<CGameObject *>(pObject)->ApplyDamage(DAMAGE_NORMAL, lDamage, kResult._kPoint, DAMAGE_ST_BULLET, nullptr);
    }
    CEffectsManager::Get().BulletHit(kFrom, kResult._kPoint, kResult._kNormal, kResult._eMaterial, fBulletRadius, bPlaySound);
    if (kResult._pBody) {
        const ZeroVector3 kImpulse = (kResult._kPoint - kFrom).GetNormalize() * 100.0f * fBulletRadius;
        kResult._pBody->activate();
        kResult._pBody->applyPointImpulse(hkVector4(kImpulse.x, kImpulse.y, kImpulse.z),
                hkVector4(kResult._kPoint.x, kResult._kPoint.y, kResult._kPoint.z));
    }
    if (pHitPos)
        *pHitPos = kResult._kPoint;
    return true;
}

bool CWeapon::CreateFlash(const ZeroVector3 &kMuzzle) {
    if (_Flags & (FLAG_GPU_CULLED | FLAG_LOD_CULLED | FLAG_HIDDEN)) {
        if (_pLight)
            _pLight->Release();
        _pLight = nullptr;
        return false;
    }
    const ZeroColorValue kColor = IsMounted() ? ZeroColorValue(1.0f, 0.8f, 0.4f, 1.0f) : ZeroColorValue(1.0f, 0.6f, 0.2f, 1.0f);
    if (!_pLight) {
        _pLight = CSceneManager::Get().CreateLight(kColor, nullptr, kMuzzle, IsMounted() ? 7.0f : 1.75f,
                IsMounted() ? 0.1f : 0.2f);
        _pLight->AffectDynamic(true);
        _pLight->AffectStatic(true);
        _pLight->AddRef();
        return true;
    }
    _pLight->Reset(kMuzzle);
    _pLight->SetColors(kColor, ZeroColorValue(0.0f, 0.0f, 0.0f, 0.0f));
    return true;
}

void CWeapon::FireBullet() {
    FireVisualBullet();
    _BulletCount--;
    if (_pTarget && _pTarget->_pActor) {
        if (CAIVehicle *pVehicle = _pTarget->_pActor->GetVehiclePtr())
            pVehicle->GetVehicle()->ApplyDamage(DAMAGE_NORMAL, static_cast<int>(_pParams->firepower * 2.0f), DAMAGE_ST_BULLET, nullptr);
    }
    if (!_pParams->bInfiniteAmmo) {
        if (_Ammo[0] > 0)
            _Ammo[0]--;
        else if (_pInventory)
            _pInventory->GetAmmo(_pParams->bulletType, 1);
    }
    if (_FiringMode == FIRING_PRECISION)
        CSoundEngine::Get().Play(_pParams->shotSound);
    else if (_pSoundSource && _pParams->shotSound.crc)
        _pSoundSource->Play(_pParams->shotSound);
}

void CWeapon::EndBurst() {
    _BulletTime = 0.0f;
    _BurstTime = 0.0f;
    if (_pSoundController) {
        _pSoundController->Stop(true);
        _pSoundController->Release();
        _pSoundController = nullptr;
    }
    if (_pSoundSource)
        _pSoundSource->Release();
    _pSoundSource = nullptr;
}

void CWeapon::Update(float dt) {
    if (_BurstTime > 0.0f)
        _BurstTime -= dt;
    if (_BurstTime <= 0.0f) {
        EndBurst();
        return;
    }
    if (_BulletTime <= 0.0f) {
        if (!_BulletCount)
            return;
        FireBullet();
        if (_BulletCount > 0) {
            _BulletTime += _pParams->bulletRate;
        } else {
            if (_pSoundController) {
                _pSoundController->Stop(true);
                _pSoundController->Release();
                _pSoundController = nullptr;
            }
            if (_pSoundSource && _pParams->tailSound.crc)
                _pSoundSource->Play(_pParams->tailSound);
        }
    }
    _BulletTime -= dt;
}

bool CWeapon::IsBusy() const {
    return _BurstTime > 0.0f;
}

bool CWeapon::IsReallyBusy() const {
    return _BurstTime > _BurstDelay;
}

int CWeapon::GetAmmo(AMMO_INDEX index) const {
    if (index == AMMO_CURRENT)
        index = _FiringMode == FIRING_PROJECTILE ? AMMO_PROJECTILES : AMMO_BULLETS;
    return _Ammo[index];
}

int CWeapon::GetClipSize() const {
    return _pParams ? _pParams->clipSize : 0;
}

void CWeapon::SetFiringMode(FIRING_MODE mode) {
    _FiringMode = mode;
}

void CWeapon::RefillClip() {
    int count = _pParams->clipSize - _Ammo[0];
    if (count <= 0)
        return;
    const int available = _pInventory->GetCount(_pParams->bulletType);
    if (available < count)
        count = available;
    _pInventory->GetAmmo(_pParams->bulletType, count);
    _Ammo[0] += count;
}

bool CWeapon::NeedRefill() {
    return _Ammo[0] < _pParams->clipSize;
}

PRECISIONFIRE_TYPE CWeapon::GetPrecisionFireType() {
    return g_WeaponParams[_Type]->precisionType;
}

CRC CWeapon::GetViewedName() {
    return g_WeaponParams[_Type]->viewedName;
}

CProjectile *CWeapon::CreateProjectile(CCore *pOwner, int filterGroup) {
    if (!_pParams->projectile.crc)
        return nullptr;
    return CProjectileManager::Get().GrabProjectile(pOwner, GetMuzzlePos(), _pParams->projType, _pParams->projectile, filterGroup);
}

void CWeapon::LoadProjectile(CProjectile *projectile) {
    _Ammo[1] = 1;
    if (_pInventory)
        _pInventory->GetAmmo(_pParams->projectileType, 1);
    _pProjectile = projectile;
    projectile->Attach(_pMuzzleObject);
    projectile->AddRef();
}

bool CWeapon::FireGun(const ZeroVector3 &target, CCore *pTarget, CSoundSource *source) {
    _NextBendForce = 0.0f;
    _Target = target;
    _pTarget = pTarget;
    if (_BurstTime > 0.0f)
        return _BulletCount > 0 && _BulletTime <= 0.0f;
    ZeroRandom &kRand = CRandomManager::Get().GetProjectileRand();
    _BurstDelay = kRand.GetRandFloat() * (_pParams->maxBurstDelay - _pParams->minBurstDelay) + _pParams->minBurstDelay;
    const bool bSuppress = _FiringMode == FIRING_SUPPRESSION;
    const int min = bSuppress ? _pParams->minBurstCountSuppress : _pParams->minBurstCount;
    const int max = bSuppress ? _pParams->maxBurstCountSuppress : _pParams->maxBurstCount;
    _BulletCount = min + static_cast<int>(kRand.GetRand(max - min + 1));
    _BurstTime = static_cast<float>(_BulletCount) * _pParams->bulletRate + _BurstDelay;
    _BulletTime = 0.0f;
    if (source) {
        _pSoundSource = source;
        source->AddRef();
        if (_pParams->loopSound.crc)
            _pSoundController = source->PlayControlled(_pParams->loopSound);
    }
    return true;
}

bool CWeapon::FireProjectile(CCore *pOwner, const ZeroVector3 &target) {
    if (!_pProjectile)
        return false;
    const ZeroVector3 vMuzzleDir = (target - GetMuzzlePos()).GetNormalize();
    // A push to a random side, for shells that a miss bends off
    const ZeroVector3 vSide = ZeroVector3(-vMuzzleDir.z, 0.0f, vMuzzleDir.x).GetNormalize();
    const float fAngle = CRandomManager::Get().GetProjectileRand().GetRandFloat() * 6.2831855f;
    const ZeroVector3 vLateral = ZeroQuaternion(vMuzzleDir, fAngle).RotateVector(vSide) * _NextBendForce;
    _NextBendForce = 0.0f;
    CProjectileManager::Get().FireProjectile(_pProjectile, GetMuzzlePos(), vMuzzleDir * _pParams->velocity, target, vLateral);
    _pProjectile->Release();
    _pProjectile = nullptr;
    _Ammo[1] = 0;
    if (_pParams->projectileSound.crc && ((!_CurShot && !s_NoCannonSoundHack) || _Type == WEAPON_SMOKE_LAUNCHER))
        pOwner->GetSoundSource()->Play(_pParams->projectileSound);
    if (_pParams->projectileMuzzleEffect.crc)
        CEffectsManager::Get().FireGun(GetMuzzlePos(), target, false, _pParams->projectileMuzzleEffect, false, true);
    if (++_CurShot == _pParams->ShotsPerVolley) {
        _NumVolleys++;
        _CurShot = 0;
    }
    return true;
}

const ZeroVector3 &CWeapon::GetMuzzlePos() {
    static const ZeroVector3 pos0(0.0f, 0.0f, 0.0f);
    ZeroObject *pMuzzle = _pMuzzleObject;
    if (!pMuzzle && _Type == WEAPON_SMOKE_LAUNCHER) {
        char sLauncher[32];
        std::snprintf(sLauncher, sizeof(sLauncher), "Smoke%d", _CurShot + 1);
        pMuzzle = Find(CRC(sLauncher));
    }
    return pMuzzle ? pMuzzle->GetWorldPositionFast() : pos0;
}

const ZeroVector3 &CWeapon::GetMuzzleDir() {
    static const ZeroVector3 pos0(0.0f, 0.0f, 0.0f);
    return _pMuzzleObject ? _pMuzzleObject->GetWorldDirectionFast() : pos0;
}

void CWeapon::AbortFire() {
    EndBurst();
}

TTriggerAnim CWeapon::GetReloadAnim(TReloadType type) const {
    if (_FiringMode == FIRING_PROJECTILE && (_Type == WEAPON_M4GR || _Type == WEAPON_M4GR_1 || _Type == WEAPON_M4GR_2
            || _Type == WEAPON_M4GR_MILES || _Type == WEAPON_HKG3GR))
        return TRIGGER_NONE;
    return _pParams->reloadAnims[type];
}

TIdlePosture CWeapon::GetIdlePosture(TWeaponPosture height) const {
    return _pParams->idlePostures[height];
}

void CWeapon::BulletHit(CAISoldier *pVictim, CCore *pShooterCore, CWeapon *pWeapon, uint32_t Flags,
        CBulletHitResult *pResult, DAMAGE_SCORE_TYPE eDamageScoreType) {
    CAISoldier *pShooter = pShooterCore && pShooterCore->_pActor ? pShooterCore->_pActor->GetSoldierPtr() : nullptr;
    if (!(pVictim->_ActorFlags & 2))
        return;
    CRulesManager &kRules = CRulesManager::Get();
    const bool bSlowDeath = kRules._bSlowDeath[pVictim->_Side] && pVictim->_pSoldier->GetSoldier();
    const TDamageState eState = bSlowDeath ? DMG_IMMOBILE : DMG_DEAD;
    const TBodyPart eBodyPart = kRules.ChooseBodypart(pVictim, eState);
    if (pResult) {
        pResult->_DmgState = eState;
        pResult->_Bodypart = eBodyPart;
    }
    SendMsg(MCharacterBulletHit{pShooterCore, eState, eBodyPart, eDamageScoreType}, pVictim->GetID(),
            pShooter ? pShooter->GetID() : ZeroID(0));
    const ZeroVector3 &kHit = pVictim->_pSoldier->GetBoneFromBodyPart(eBodyPart)->GetWorldPositionFast();
    const ZeroObject *pSource = pWeapon ? pWeapon->_pMuzzleObject : static_cast<const ZeroObject *>(ZeroVideo::GetVideo()->_pCamera);
    const ZeroVector3 &kFrom = pSource->GetWorldPositionFast();
    const ZeroVector3 kDirection = (kHit - kFrom).GetNormalize();
    if (Flags & 2)
        CEffectsManager::Get().BulletHit(kFrom, kHit, kDirection, HK_MATERIAL_FLESH, 0.1f, true);
    else
        CEffectsManager::Get().CreateBloodSplash(kHit, kDirection, false);
}

const CWeaponParams *CWeapon::GetParams(WEAPON_TYPE type) {
    return g_WeaponParams[type];
}

void CWeapon::UpdateWeaponParams(WLDWeapon *pDesc) {
    const WEAPON_TYPE type = FindType(pDesc->Name);
    if (type == WEAPON_NONE)
        return;
    CWeaponParams &kParams = *g_WeaponParams[type];
    kParams.clipSize = pDesc->ClipSize;
    kParams.mesh = pDesc->Mesh;
    kParams.icon = pDesc->Icon;
    kParams.bLaserAim = pDesc->HasLaserAim;
    kParams.bInfiniteAmmo = pDesc->HasInfiniteAmmo;
    kParams.bDrawStreaks = pDesc->DrawStreaks;
    kParams.shotSound = pDesc->ShotSound;
    kParams.loopSound = pDesc->LoopSound;
    kParams.tailSound = pDesc->TailSound;
    kParams.muzzleEffect = pDesc->MuzzleEffect;
    kParams.minBurstCount = pDesc->MinBurstCount;
    kParams.maxBurstCount = pDesc->MaxBurstCount;
    kParams.minBurstCountSuppress = pDesc->MinBurstCountSuppress;
    kParams.maxBurstCountSuppress = pDesc->MaxBurstCountSuppress;
    kParams.minBurstDelay = pDesc->MinBurstDelay;
    kParams.maxBurstDelay = pDesc->MaxBurstDelay;
    kParams.bulletRate = pDesc->BulletRate;
    kParams.firepower = pDesc->Firepower;
    kParams.precisionTimer = pDesc->PrecisionTimer;
    kParams.precisionCursor = pDesc->PrecisionCursor;
    kParams.precisionConeTan = pDesc->PrecisionCone;
    kParams.projectile = pDesc->ProjectileMesh;
    kParams.velocity = pDesc->Velocity;
    kParams.projectileSound = pDesc->ProjectileSound;
    kParams.horizLimit = pDesc->HorizLimit;
    kParams.vertLimit = pDesc->VertLimit;
    CCampaignManager *pCampaigns = CCampaignManager::_pCampaignManager;
    if (CRulesManager::Get()._Difficulty >= DIFFICULTY_HARD && !pCampaigns->IsVSMultiplayer()) {
        if (type == WEAPON_M4_1)
            kParams.precisionTimer = 3.0f;
        else if (type == WEAPON_M4 || type == WEAPON_M4_AIRSTRIKE || type == WEAPON_AK47 || type == WEAPON_HKG3
                || type == WEAPON_HKG3_AIRSTRIKE)
            kParams.precisionTimer = 2.0f;
    } else if (type == WEAPON_DRAGUNOV && pCampaigns->GetCampaign(CSettings::_pSettings->_currentCampaign)._bMultiplayer) {
        kParams.precisionTimer = 2.0f;
    }
}

CWeapon *CWeapon::CreateWeapon(WEAPON_TYPE type) {
    // Weapons of soldiers have no save ID of their own
    const bool bEnabled = CLoadSave::_bEnabled;
    CLoadSave::_bEnabled = false;
    CWeapon *pWeapon = new CWeapon(type);
    CLoadSave::_bEnabled = bEnabled;
    pWeapon->InitInstance();
    return pWeapon;
}

CWeapon *CWeapon::CreateWeapon(CRC name) {
    const WEAPON_TYPE type = FindType(name);
    return type == WEAPON_NONE ? nullptr : CreateWeapon(type);
}

CWeapon *CWeapon::CreateVehicleWeapon(CRC name, CVehicle *pVeh) {
    const WEAPON_TYPE type = FindType(name);
    if (type == WEAPON_NONE)
        return nullptr;
    CWeapon *pWeapon = new CWeapon(type);
    pWeapon->InitInstance(pVeh);
    pWeapon->UnregisterSaveID();
    return pWeapon;
}

void CWeapon::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteI32(_Ammo[0]);
        pStream->WriteI32(_Ammo[1]);
        pStream->WriteI32(_FiringMode);
        pStream->WriteI32(_BulletCount);
        pStream->WriteF32(_BulletTime);
        pStream->WriteF32(_BurstDelay);
        pStream->WriteVector3(_Target);
        pStream->WriteF32(_NextBendForce);
        CLoadSave::SavePtr(pStream, _pProjectile);
    } else if (pass == LSP_LOAD) {
        _Ammo[0] = pStream->ReadI32();
        _Ammo[1] = pStream->ReadI32();
        _FiringMode = static_cast<FIRING_MODE>(pStream->ReadI32());
        _BulletCount = pStream->ReadI32();
        _BulletTime = pStream->ReadF32();
        _BurstDelay = pStream->ReadF32();
        _Target = pStream->ReadVector3();
        _NextBendForce = pStream->ReadF32();
        _pProjectile = static_cast<CProjectile *>(CLoadSave::LoadPtr(pStream));
        if (_pProjectile) {
            _pProjectile->Attach(_pMuzzleObject);
            _pProjectile->AddRef();
        }
    }
}

CMountedWeapon::CMountedWeapon(WEAPON_TYPE type)
    : CWeapon(type), _pUser(nullptr), _pGunJoint(nullptr), _pGunObject(nullptr), _pGunnerObject(nullptr) {}

void CMountedWeapon::InitInstance() {
    CWeapon::InitInstance();
    _pGunnerObject = Find(CRC("gunner_position"));
    _pGunObject = Find(CRC("gun"));
}

const ZeroMatrix &CMountedWeapon::GetFeetPos() {
    return _pGunnerObject->_WorldMtx;
}

void CMountedWeapon::SetUser(CCore *user) {
    if (_pUser) {
        if (CSoldier *pSoldier = _pUser->GetSoldier()) {
            *pSoldier->_Rot = ZeroQuaternion();
            pSoldier->_bPhysical = true;
        }
    }
    _pUser = user;
    _pGunJoint = nullptr;
    if (user) {
        if (CSoldier *pSoldier = user->GetSoldier()) {
            _pGunJoint = pSoldier->Find(CRC("sld1_ac_gun_joint"));
            pSoldier->_bPhysical = false;
        }
    }
}

// The gunner stands at his place and faces along the gun
void CMountedWeapon::PlaceUser(bool bRequestDirection) {
    if (!_pUser || !_pUser->_pActor)
        return;
    const ZeroMatrix &mGunner = _pGunnerObject->_WorldMtx;
    const float yaw = Zero_atan2(mGunner.right___.x, mGunner.right___.z);
    ZeroMatrix mUser = YawMatrix(yaw);
    mUser.posit___ = mGunner.posit___;
    if (CSoldier *pSoldier = _pUser->GetSoldier()) {
        *pSoldier->_Rot = ZeroQuaternion(mGunner * mUser.GetInverse());
        pSoldier->_CurAngle = yaw;
        if (bRequestDirection)
            pSoldier->_RequestedDir = yaw;
        pSoldier->SetInitialPosition(_pGunnerObject->GetWorldPositionFast());
    }
}

void CMountedWeapon::Update(float dt) {
    CWeapon::Update(dt);
    if (!_pUser || !_pUser->_pActor)
        return;
    PlaceUser(true);
    // The gun follows the gunner's hands: the turn on its mount, the rest in its own node
    const ZeroMatrix mHands = _pGunJoint->_WorldMtx * _WorldMtx.GetInverse();
    const float yaw = mHands.CalcYawPitchRollAngles().x;
    ZeroObject *pMount = _pGunObject->GetParent();
    ZeroMatrix mMount = YawMatrix(yaw);
    mMount.posit___ = pMount->_LocalMtx.posit___;
    pMount->SetLocalMatrix(mMount);
    ZeroMatrix mGun = mHands * YawMatrix(-yaw);
    mGun.posit___ = _pGunObject->_LocalMtx.posit___;
    _pGunObject->SetLocalMatrix(mGun);
    pMount->UpdateWorldMatrix(true);
}

void CMountedWeapon::PreRender() {
    PlaceUser(false);
}

CMountedWeapon *CMountedWeapon::CreateMountedWeapon(CRC name) {
    const WEAPON_TYPE type = FindType(name);
    if (type == WEAPON_NONE)
        return nullptr;
    CMountedWeapon *pWeapon = new CMountedWeapon(type);
    pWeapon->InitInstance();
    return pWeapon;
}

void CMountedWeapon::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CWeapon::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pUser);
    } else if (pass == LSP_LINK_LOAD) {
        _pUser = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        if (_pUser && _pUser->GetSoldier())
            _pGunJoint = _pUser->GetSoldier()->Find(CRC("sld1_ac_gun_joint"));
    }
}

bool CWeapon::HasLaser() {
    return _pLaserAim != nullptr;  // inlined
}

void CWeapon::RemoveLaser() {
    // inlined
    if (_pLaserAim) {
        _pLaserAim->Enable(false);
        _pLaserAim->_pWeapon = nullptr;
        _pLaserAim = nullptr;
    }
}

int CWeapon::GetNumVolleys() {
    return _NumVolleys;  // inlined
}

int CWeapon::GetCurShot() {
    return _CurShot;  // inlined
}

void CWeapon::SetTarget(const ZeroVector3 &target, CCore *pTarget) {
    _Target = target;  // inlined
    _pTarget = pTarget;
}

float CWeapon::GetSmokeLauncherArc() {
    return SMOKE_ARC;  // inlined
}

float CWeapon::GetSmokeLauncherDetonationTime() {
    return SMOKE_DETONATION;  // inlined
}

float CWeapon::GetSmokeLauncherDelay() {
    return SMOKE_DELAY;  // inlined
}

CInventory *CWeapon::GetInventory() const {
    return _pInventory;  // inlined
}

WEAPON_TYPE CWeapon::GetType() const {
    return _Type;  // inlined
}

FIRING_MODE CWeapon::GetFiringMode() const {
    return _FiringMode;  // inlined
}

void CWeapon::SetLaserAim(bool aim) {}

ZeroObject *CWeapon::GetMuzzle() {
    return _pMuzzleObject;  // inlined
}

bool CWeapon::HasProjectile() {
    return _pProjectile != nullptr;  // inlined
}

void CWeapon::SetNextBendForce(float value) {
    _NextBendForce = value;  // inlined
}

const CWeaponParams *CWeapon::GetParams() {
    return _pParams;  // inlined
}

CInventory::~CInventory() {}

CCore *CMountedWeapon::GetUser() {
    return _pUser;  // inlined
}

bool CWeapon::IsProjectileWeapon() {
    return _pParams->bulletType == AMMO_NONE;
}

bool CWeapon::IsMounted() const {
    return false;
}

bool CMountedWeapon::IsMounted() const {
    return true;
}

CLoadSave *CMountedWeapon::LoadSaveCreateInstance() {
    return new CMountedWeapon(WEAPON_NONE);
}

int CMountedWeapon::GetLoadSaveTypeID() const {
    return _LoadSaveType;
}

}  // namespace fswth
