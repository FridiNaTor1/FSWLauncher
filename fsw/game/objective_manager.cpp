#include "game/objective_manager.h"

#include <algorithm>

#include "game/hud_widgets.h"
#include "game/objects.h"
#include "game/zero_world.h"
#include "interface/crc.h"
#include "mmi/controller.h"
#include "mmi/system.h"

namespace fsw::game {

namespace {
void SetActive(CObjectiveManager::Entry& entry, bool active) {
    if (entry.active == active) return;
    entry.active = active;
    MMI::BootLog("objective: v=%u active=%u id=%08x desc=%08x short=%08x",
                 unsigned(MMI::BOLTVBlankCount), unsigned(active), entry.crc, entry.desc, entry.shortDesc);
}
}  // namespace

CObjectiveManager* CObjectiveManager::Get() {
    static CObjectiveManager s;
    return &s;
}

void CObjectiveManager::Initialise() {
    m_count = 0;
    for (Entry& e : m_list) SetActive(e, false);
    m_flash = 0;  // (malloc + ZeroMemory in Get: the time starts at 0)
    m_indicator = -1;
}

// CHUDObjectiveIndicator::Setup 0x202828 and Render 0x202888.
void CObjectiveManager::SetupIndicator(ZeroWorld& world) {
    m_indicator = world.LoadMesh(-1, CalcStrCRC("UI_objective_icon"), false);
}

void CObjectiveManager::SubmitIndicators(ZeroWorld& world, render::DisplayList& list, scene::RenderStats* stats) const {
    if (m_indicator < 0) return;
    for (unsigned i = 0; i < m_count; ++i) {
        if (!IsActive(i)) continue;
        const scene::Vec3 position = GetObjectivePosition(i);
        scene::Mat4 transform;
        transform.m[3][0] = position.x;
        transform.m[3][1] = position.y + 1.6f;
        transform.m[3][2] = position.z;
        world.SetLocal(m_indicator, transform);
        world.Scene().RenderNow(m_indicator, list, stats, 0xf, nullptr, 0xffffffffu, i + 1);
    }
}

int CObjectiveManager::FindObjective(uint32_t crc) const {
    for (unsigned i = 0; i < m_count; ++i)
        if (m_list[i].crc == crc) return int(i);
    return -1;
}

bool CObjectiveManager::AddObjective(uint32_t crc, const scene::Vec3* pos, uint32_t desc, uint32_t shortDesc) {
    if (FindObjective(crc) >= 0 || m_count == kMax) return false;
    Entry& e = m_list[m_count++];
    e.crc = crc;
    e.pos = pos;
    e.objectPos = nullptr;
    e.desc = desc;
    e.shortDesc = shortDesc;
    return true;
}

bool CObjectiveManager::AddObjectObjective(uint32_t crc, const scene::Vec3* objectPos, uint32_t desc,
                                           uint32_t shortDesc, uint32_t vehicle) {
    if (FindObjective(crc) >= 0 || m_count == kMax) return false;
    Entry& e = m_list[m_count++];
    e.crc = crc;
    e.pos = nullptr;
    e.objectPos = objectPos;
    e.vehicle = vehicle ? vehicle : crc;
    e.desc = desc;
    e.shortDesc = shortDesc;
    return true;
}

// every entry of the CRC (the list holds each CRC once) on; the HUD flash time restarts with each
void CObjectiveManager::ActivateObjective(uint32_t crc, bool exclusive) {
    for (unsigned i = 0; i < m_count; ++i) {
        if (m_list[i].crc != crc) continue;
        if (exclusive)
            for (unsigned j = 0; j < i; ++j) SetActive(m_list[j], false);
        SetActive(m_list[i], true);
        m_flash = kFlashTime;
        if (kFlashTime > 0.0f) HUDFlash(3, kFlashTime);
    }
}

void CObjectiveManager::DeActivateObjective(uint32_t crc) {
    for (unsigned i = 0; i < m_count; ++i)
        if (m_list[i].crc == crc) SetActive(m_list[i], false);
}

void CObjectiveManager::DeActivateAllObjectives() {
    for (unsigned i = 0; i < m_count; ++i) SetActive(m_list[i], false);
}

// LoadSave 0x1587e0 restores active bits without replaying ActivateObjective.
// The native snapshot identifies entries by CRC so it can survive reordered lists.
void CObjectiveManager::RestoreObjectives(std::span<const uint32_t> active, float flash) {
    for (unsigned i = 0; i < m_count; ++i)
        SetActive(m_list[i], std::find(active.begin(), active.end(), m_list[i].crc) != active.end());
    m_flash = flash;
    if (flash > 0) HUDFlash(3, flash);
}

scene::Vec3 CObjectiveManager::GetObjectivePosition(unsigned i) const {
    scene::Vec3 p{};
    if (i < m_count) {
        if (m_list[i].objectPos) p = *m_list[i].objectPos;
        if (m_list[i].pos) p = *m_list[i].pos;
        // A moving actor's translation lives in the scene graph. Resolve
        // by ID since the world can reallocate its node array.
        else if (!m_list[i].objectPos)
            for (const auto* vehicle : CAIManager::Get()->GetVehicleTargetList())
                if (vehicle->actorName == m_list[i].vehicle && vehicle->world && vehicle->node >= 0)
                    return vehicle->world->World(vehicle->node).Translation();
    }
    return p;
}

}  // namespace fsw::game
