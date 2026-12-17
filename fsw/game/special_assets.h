#pragma once
// CSpecialAssetManager (0x1a0cc0..) and its CMortarStrike (0x12fc40..): the mortar / missile barrage a script calls in
// (Lesson5::CallAirstrike 0x1e0b3c0 -> CreateMortarAttack 0x1a13e8). The recon pass is CReconChopper (vehicle.h); the
// CAirstrikeChopper of CreateAirStrike is only reached by a type 5 projectile, which no PAL weapon fires.
#include <cstdint>
#include <memory>
#include <vector>

#include "scene/scene_math.h"

namespace fsw::game {

// CMortarStrike (0x68 bytes). Setup 0x12fc48, Update 0x12fcb0, ShellStrike 0x12ffb0, CreateExplosion 0x1300b8,
// CreateHavokExplosion 0x130468.
class CMortarStrike {
public:
    enum State { Done = 0, Ranging = 1, Strike = 2, Barrage = 3, AfterRanging = 4, AfterStrike = 5 };
    scene::Vec3 pos;             // +0
    float scatter = 5.0f;        // +0x38 (CreateMortarAttack: 7.5; the ranging shots 15)
    uint32_t effect = 0;         // +0x3c (CreateMortarAttack: ChopperMissileExplosion)
    int fired = 0;               // +0x44 (barrage shells)
    int barrage = 8;             // +0x48
    float timer = 0;             // +0x4c
    float interval = 1.0f;       // +0x54 (barrage)
    float delay = 3.0f;          // +0x58 (ranging / strike)
    float pause = 0.5f;          // +0x5c
    int rangingShots = 3;        // +0x60
    int state = Done;            // +0x64
    // false when done (CSpecialAssetManager::Update deletes it)
    bool Update(float dt);

private:
    void ShellStrike();
    void CreateExplosion(float radius, const scene::Vec3& at) const;
    static void CreateHavokExplosion(float size, float force, const scene::Vec3& at);
};

class CSpecialAssetManager {
public:
    static CSpecialAssetManager* Get();
    // Setup 0x1a0d28 (per mission; the shared statics of CMortarStrike::Update live in the data the level reload
    // restores)
    void Reset();
    // CreateMortarAttack 0x1a13e8 (the target list is copied but nothing reads it)
    void CreateMortarAttack(const scene::Vec3& pos);
    // Update 0x1a0df8: a finished asset is deleted and CSpecialAssetTrigger::SetCalled(false)
    void Update(float dt);
    size_t Count() const { return m_assets.size(); }

    // CMortarStrike::Update's statics (gp-0x5774 / -0x5778, gp-0x7f2c starts 1, gp-0x7f30)
    bool strikeRadiusSet = false;
    float strikeRadius = 0;
    bool whistleArmed = true;
    int rangingFired = 0;

private:
    std::vector<std::unique_ptr<CMortarStrike>> m_assets;
};

}  // namespace fsw::game
