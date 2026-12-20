#pragma once
// CObjectiveManager (fsw/objects/cobjectivemanager.cpp, SLES_531.14 0x158268..0x158938; 0x318 bytes, created by
// CScriptManager::CScriptManager through Get 0x158268):
//   +0x10 32 entries of 0x18: +0 the objective's CRC, +4 a ZeroObject (its +0x50 position) or +8 a ZeroVector3*,
//     +0xc active, +0x10 the description's LNG key CRC, +0x14 the short description's
//   +0x310 the count, +0x314 the flash time ActivateObjective sets (5.0, gp-0x7dec) and Update counts down.
//   AddObjective 0x1582f0 (a position) / 0x1583c0 (an object): a CRC already listed or a full list adds nothing.
//   ActivateObjective 0x1584a8 (`exclusive`: every entry before it off), DeActivateObjective 0x158588,
//   DeActivateAllObjectives 0x1585d0, GetCount 0x158610, GetObjectivePosition 0x158618 (the object's position, then the
//   vector's when set; out of range: 0), GetObjectiveDescription 0x1586b0 / GetObjectiveShortDescription 0x1586d8 /
//   IsActive 0x158700 (out of range: 0), LoadSave 0x1587e0, Update 0x1588f0, FindObjective 0x158900.
// The readers: CUICompass::RenderObjective (the compass marker, the compass box's distance, the objective box's
// text), CHUDObjectiveIndicator, CHUDGPS.
#include <array>
#include <cstdint>
#include <span>

#include "scene/scene_math.h"

namespace fsw::render { class DisplayList; }
namespace fsw::scene { struct RenderStats; }

namespace fsw::game {

class ZeroWorld;

class CObjectiveManager {
public:
    static constexpr int kMax = 32;
    static constexpr float kFlashTime = 5.0f;  // gp-0x7dec (ActivateObjective's HUDFlash(3) time)
    struct Entry {
        uint32_t crc = 0;
        const scene::Vec3* objectPos = nullptr;  // +4: a ZeroObject's position (+0x50)
        const scene::Vec3* pos = nullptr;        // +8
        bool active = false;                     // +0xc
        uint32_t desc = 0, shortDesc = 0;        // +0x10 / +0x14 (LNG key CRCs)
        uint32_t vehicle = 0;  // actor name when distinct from the objective CRC
    };

    static CObjectiveManager* Get();
    void Initialise();  // 0x1582b8 (the constructor's; here also the new mission's state)
    void SetupIndicator(ZeroWorld& world);
    void SubmitIndicators(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const;
    bool AddObjective(uint32_t crc, const scene::Vec3* pos, uint32_t desc, uint32_t shortDesc);
    bool AddObjectObjective(uint32_t crc, const scene::Vec3* objectPos, uint32_t desc, uint32_t shortDesc,
                            uint32_t vehicle = 0);
    void ActivateObjective(uint32_t crc, bool exclusive);
    void DeActivateObjective(uint32_t crc);
    void DeActivateAllObjectives();
    void RestoreObjectives(std::span<const uint32_t> active, float flash);
    unsigned GetCount() const { return m_count; }
    scene::Vec3 GetObjectivePosition(unsigned i) const;
    uint32_t GetObjectiveDescription(unsigned i) const { return i < m_count ? m_list[i].desc : 0; }
    uint32_t GetObjectiveShortDescription(unsigned i) const { return i < m_count ? m_list[i].shortDesc : 0; }
    bool IsActive(unsigned i) const { return i < m_count && m_list[i].active; }
    void Update(float dt) { m_flash -= dt; }
    int FindObjective(uint32_t crc) const;
    float FlashTime() const { return m_flash; }
    const Entry& At(unsigned i) const { return m_list[i]; }

private:
    std::array<Entry, kMax> m_list{};
    unsigned m_count = 0;  // +0x310
    float m_flash = 0;     // +0x314
    int m_indicator = -1;
};

}  // namespace fsw::game
