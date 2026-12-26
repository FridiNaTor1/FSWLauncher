#include "game/players.h"
#include "game/spatial_hud.h"
#include "scene/det_math.h"

#include "mmi/system.h"
#include "game/movement_cursor.h"

#include <algorithm>
#include <climits>
#include <cmath>
#include <numbers>

#include "game/ai.h"
#include "game/ai_actions.h"
#include "game/ai_cellmap.h"
#include "game/camera.h"
#include "game/hud_cmd.h"
#include "game/kbm_input.h"
#include "game/objects.h"
#include "game/physics.h"
#include "game/point.h"
#include "game/rules_manager.h"
#include "game/ui_config.h"
#include "script/triggers.h"
#include "script/script.h"
#include "game/zero_world.h"
#include "interface/crc.h"
#include "platform/xr_pointer.h"
#include "render/frame_layout.h"
#include "scene/anim.h"
#include "script/script_manager.h"

namespace fsw::game {

using scene::Vec3;

namespace {
// CalcVel and HandleFormOrient share the same per-axis dead zone and
// horizontal camera-to-cursor direction, including the near-zero case.
float CursorAxis(float v) {
    if (!(0.5f < std::fabs(v))) return 0.0f;
    v -= std::copysign(0.5f, v);
    return v + v;
}

Vec3 CursorDirection(Vec3 delta) {
    delta.y = 0;
    const float length = std::sqrt(scene::Dot(delta, delta));
    return length > 0.0001f ? delta * (1.0f / length) : delta;
}

// FUN_002059c8: (x, 0, z) normalised; false (and zero) when shorter than 1e-6
bool FlattenNormalise(const Vec3& v, Vec3* out) {
    *out = {v.x, 0.0f, v.z};
    const float l = std::sqrt(out->x * out->x + out->z * out->z);
    if (l < 1e-06f) {
        *out = {};
        return false;
    }
    const float inv = 1.0f / l;
    *out = {out->x * inv, out->y * inv, out->z * inv};
    return true;
}
// FUN_00205748: target's xz at most r from centre's (the target's y kept)
bool ClampXZ(float r, const Vec3& centre, Vec3* target) {
    const float dx = target->x - centre.x, dz = target->z - centre.z;
    const float d2 = dx * dx + dz * dz;
    if (!(r * r < d2)) return false;
    const float inv = 1.0f / std::sqrt(d2);
    target->x = centre.x + dx * r * inv;
    target->z = centre.z + dz * r * inv;
    return true;
}
// FUN_00205888: target at least r from centre (3D)
bool PushOut(float r, const Vec3& centre, Vec3* target) {
    const float dx = target->x - centre.x, dy = target->y - centre.y, dz = target->z - centre.z;
    const float d2 = dx * dx + dy * dy + dz * dz;
    if (!(d2 < r * r)) return false;
    const float inv = 1.0f / std::sqrt(d2);
    *target = {centre.x + dx * r * inv, centre.y + dy * r * inv, centre.z + dz * r * inv};
    return true;
}
float Sq(float v) { return v * v; }

scene::Mat4 CursorTransform(const Vec3& pos, float angle) {
    scene::Mat4 transform;
    const float sine = scene::det::Sin(angle);
    transform.m[0][0] = transform.m[2][2] = scene::det::Cos(angle);
    transform.m[0][2] = -sine;
    transform.m[2][0] = sine;
    transform.m[3][0] = pos.x;
    transform.m[3][1] = pos.y;
    transform.m[3][2] = pos.z;
    return transform;
}

// CAISoldier::GetWorldPos (CHuman +0x43c, the cog) and GetEyePos 0x24ba08 (CHuman::GetHeadPos's x / z: the
// "sld1_ct_cervB" node, +0x23c; the feet's y + 1.9)
Vec3 SoldierWorldPos(const CAISoldier* s) { return s && s->human ? s->human->lodPos : Vec3{}; }
}  // namespace

CMovementCursor* CMovementCursor::Get() {
    static CMovementCursor s_cursor[2];
    return &s_cursor[coop::Index()];
}

// One set per machine (the PS2's single cursor): split screen keeps it in player one's cursor, an online game in the
// local player's, whichever player's scope the caller is in (a partner's order dispatched by the session, a script
// callback it starts), so both machines check an order against the same areas.
CMovementCursor* CMovementCursor::MissionAreas() {
    coop::PlayerScope owner(coop::machine);
    return Get();
}

void CMovementCursor::AddExitTrigger(std::function<bool(const scene::Vec3&)> pointInside, uint32_t name) {
    MissionAreas()->exits.push_back({name, std::move(pointInside)});
}

void CMovementCursor::RemoveExitTrigger(uint32_t name) {
    std::erase_if(MissionAreas()->exits, [name](const Exit& exit) { return exit.name == name; });
}

bool CMovementCursor::IsLevelExit(const scene::Vec3& p) const {
    for (const auto& exit : MissionAreas()->exits)
        if (exit.inside(p)) return true;
    return false;
}

void CMovementCursor::Reset() {
    ZeroWorld* w = m_world;
    // g_HACK_MAX_TARGET_DIST (gp-0x7224) is a global only the mission scripts write (Chapter2_2 20, Chapter6_2 45,
    // LessonBase 29): it keeps its value into the following levels
    const float target = targetRadius;
    *this = CMovementCursor();
    targetRadius = target;
    m_world = w;
    SyncCamera();
}

// 0x20ae38..0x20b010. Each list holds 100 entries. Removing a
// trigger moves the last entry and its cinematic into the gap.
void CMovementCursor::AddNoGo(NoGo zone) {
    auto& list = MissionAreas()->m_noGo[zone.permanent];
    if (list.size() < 100) list.push_back(zone);
}

void CMovementCursor::RemoveNoGo(uint32_t area, bool permanent) {
    auto& list = MissionAreas()->m_noGo[permanent];
    for (auto& zone : list) {
        if (zone.area != area) continue;
        zone = list.back();
        list.pop_back();
        return;
    }
}

// 0x20b2b8 / 0x20b390. CActivateCursor sets the Charlie-only flag
// to false (Chapter6_2's G_CharlieNoGo box sets it: only an order for
// team 3 sees that box). Temporary boxes take priority over permanent boxes.
const CMovementCursor::NoGo* CMovementCursor::NoGoAt(const scene::Vec3& position, bool charlie) const {
    for (const auto& list : MissionAreas()->m_noGo)
        for (const auto& zone : list)
            if ((charlie || !zone.charlieOnly) && script::CBoxTrigger(zone.area).PointInside(position)) return &zone;
    return nullptr;
}

void CMovementCursor::AddCinemaTrigger(uint32_t box, CinemaCallback callback) {
    RemoveCinemaTrigger(box);
    MissionAreas()->m_cinemas.emplace_back(box, std::move(callback));
}

void CMovementCursor::RemoveCinemaTrigger(uint32_t box) {
    std::erase_if(MissionAreas()->m_cinemas, [box](const auto& entry) { return entry.first == box; });
}

bool CMovementCursor::StartCinemaAt(const scene::Vec3& pos, int team) {
    if (auto* areas = MissionAreas(); areas != this) return areas->StartCinemaAt(pos, team);
    for (const auto& [box, callback] : m_cinemas) {
        if (!script::CBoxTrigger(box).PointInside(pos)) continue;
        auto invoke = callback;  // the callback can remove its own registration
        invoke(team);
        return true;
    }
    return false;
}

// CEffectsManager::SetupCylinder 0x183668, untextured alpha blend without depth writes.
void CMovementCursor::SetupCylinder() {
    if (!m_world || m_saveMaterial >= 0) return;
    scene::SceneMaterial material;
    material.fixedPipeline = true;
    material.m.desc.textured = false;
    material.m.states.v[scene::RS_ALPHABLEND] = 1;
    material.m.states.v[scene::RS_ZWRITE] = 0;
    material.m.states.v[scene::RS_SRCBLEND] = 5;
    material.m.states.v[scene::RS_DESTBLEND] = 6;
    m_saveMaterial = m_world->Scene().AddMaterial(material);
}

// CEffectsManager::RenderCylinder 0x183918 expands 21 pairs into a closed strip. The last pair
// repeats the first exactly despite the slightly oversized angular step.
void CMovementCursor::RenderCylinder(const Vec3& centre, uint32_t baseColour, float radius, uint32_t topColour,
                                     float rim, float height, uint32_t which, render::DisplayList& list,
                                     scene::RenderStats* stats) const {
    if (!m_world || m_saveMaterial < 0) return;
    constexpr size_t sides = 20;
    std::array<scene::ImmediateVertex, sides * 4> quads;
    for (size_t i = 0; i <= sides; ++i) {
        const float angle = 0.31425923f * float(i % sides);
        const Vec3 direction{scene::det::Cos(angle), 0, scene::det::Sin(angle)};
        const scene::ImmediateVertex base{centre + direction * radius, baseColour};
        const scene::ImmediateVertex top{centre + direction * rim + Vec3{0, height, 0}, topColour};
        if (i) {
            quads[i * 4 - 2] = base;
            quads[i * 4 - 1] = top;
        }
        if (i < sides) {
            quads[i * 4] = base;
            quads[i * 4 + 1] = top;
        }
    }
    const render::MovingScope moving(list, which, centre);
    m_world->Scene().RenderQuadList(m_saveMaterial, quads.data(), quads.size(), list, stats);
}

void CMovementCursor::LoadVisuals() {
    SetupCylinder();
    m_moveMesh = m_world->LoadMesh(-1, CalcStrCRC("cursor_amber"), false);
    m_casevacMesh = m_world->LoadMesh(-1, CalcStrCRC("UI_casevac"), false);
    m_targetMesh = m_world->LoadMesh(-1, CalcStrCRC("UI_indirectfire"), false);
    m_tempMesh = m_world->LoadMesh(-1, CalcStrCRC("UI_level_no_go"), false);
    m_permMesh = m_world->LoadMesh(-1, CalcStrCRC("UI_endLevel_no"), false);
    m_slotMesh = m_world->LoadMesh(-1, CalcStrCRC("cursor_yellow"), false);
    m_leaderMesh = m_world->LoadMesh(-1, CalcStrCRC("cursor_red"), false);
    static constexpr const char* iconMeshes[] = {
        nullptr, nullptr, "cornerAI_icon", nullptr, nullptr, "cover_icon", nullptr, nullptr, nullptr, nullptr,
        "secure_ai", "secure_ai", "aidAI_icon", "aidAI_icon", "UI_CinematicCursor_01", "UI_savepoint_icon_DPAD",
        "UI_level_no_go_icon", "UI_endLevel_no_icon",
    };
    for (size_t i = 0; i < m_typeIcons.size(); ++i)
        if (iconMeshes[i]) m_typeIcons[i].Load(*m_world, CalcStrCRC(iconMeshes[i]));

    // RollPitchYawQuat (0x1fee10) applies the X, Z and Y rotations in that order.
    const Vec3 half = UIConfig::Get()->meshIconAngles * 0.5f;
    const auto roll = scene::PoseMatrix({scene::det::Sin(half.x), 0, 0, scene::det::Cos(half.x)}, {});
    const auto pitch = scene::PoseMatrix({0, 0, scene::det::Sin(half.z), scene::det::Cos(half.z)}, {});
    const auto yaw = scene::PoseMatrix({0, scene::det::Sin(half.y), 0, scene::det::Cos(half.y)}, {});
    m_iconTransform = scene::Mul(scene::Mul(roll, pitch), yaw);
    const Vec3& pos = UIConfig::Get()->meshIconPos;
    m_iconTransform.m[3][0] = pos.x;
    m_iconTransform.m[3][1] = pos.y;
    m_iconTransform.m[3][2] = pos.z;
    SetFrameTarget(0.0f);
}

void CMovementCursor::SetFrameTarget(float time) {
    const CHUDConfig& config = HUDConfig();
    const bool show = state != kStateOff && mode == kModeMove;
    const float x = config.Float(kHcfCursorFrameX), y = config.Float(kHcfCursorFrameY);
    const float width = show ? config.Float(kHcfCursorFrameWidth) * 0.5f : 0.0f;
    const float height = show ? config.Float(kHcfCursorFrameHeight) * 0.5f : 0.0f;
    m_frame.SetArea({x - width, y - height, x + width, y + height}, time);
    HUDLinearSetup(m_frame.alpha, show ? 1.0f : 0.0f, m_frame.alphaTarget, m_frame.alphaSpeed, time);
}

void CMovementCursor::SubmitCameraRelative(render::DisplayList& list, bool frame) const {
    const HUDCanvas canvas{&list, HUDConfig().busy.anchor};
    if (frame) {
        const render::MarkerScope opening(list, m_marks, 0);
        m_frame.SubmitDefault(canvas);
    }
    const float flash = GetHUDAlpha(1);
    for (size_t i = 0; i < m_typeIcons.size(); ++i) {
        const TypeIcon& icon = m_typeIcons[i];
        if (icon.scale <= 0.0f) continue;
        const render::MarkerScope growing(list, m_marks, 1 + int(i));
        scene::Mat4 transform = m_iconTransform;
        for (int row = 0; row < 3; ++row)
            for (int column = 0; column < 3; ++column)
                transform.m[row][column] *= icon.scale;
        icon.Submit(canvas, transform, icon.opacity * flash);
    }
}

// The old type fades out while the new type fades in. Both update on the logic tick.
void CMovementCursor::UpdateTypeIcons(float dt) {
    const UIConfig& config = *UIConfig::Get();
    for (size_t i = 0; i < m_typeIcons.size(); ++i) {
        TypeIcon& icon = m_typeIcons[i];
        if (!icon.Loaded()) continue;
        const bool selected = i == size_t(type) && mode == kModeMove && state != kStateOff;
        const float opacity = state == kStateActive ? 1.0f : config.cursorInactiveAlpha;
        // Where a hand points it is gone at once: it would go along to a place that it says nothing of. (It comes in the
        // game's tenth of a second. Less would flash at all that the hand passes.)
        if (m_pointed && state == kStateActive && !selected) {
            icon.opacity = icon.scale = 0.0f;
            continue;
        }
        HUDLinearUpdate(icon.opacity, selected ? opacity : 0.0f, config.meshIconFadeSpeed, dt);
        HUDLinearUpdate(icon.scale, selected ? config.meshIconSize : 0.0f,
                        config.meshIconFadeSpeed * config.meshIconSize, dt);
    }
}

void CMovementCursor::UpdatePreview() {
    m_slots = {};
    if (!valid || mode != kModeMove) return;
    CAIManager& ai = *CAIManager::Get();
    CAITeam* selectedTeam = ai.GetTeamFromUI(CHUDCmd::Get()->GetCurrTeam());
    if (!selectedTeam) return;

    const auto formation = ai.PreviewFormation(selectedTeam, loc.pos, formOrientSet ? &facing : nullptr, false,
                                               type == kTypeDeadOrInjured ? deadOrInjured : nullptr);
    for (size_t i = 0; i < m_slots.size(); ++i) {
        if (!formation.occupied[i]) continue;
        Vec3 pos = formation.positions[i];
        Vec3 hit, normal;
        if (CPhysicsManager::TraceLineNoDyn({pos.x, pos.y + 0.5f, pos.z}, {pos.x, pos.y - 1.5f, pos.z},
                                           &hit, &normal, false))
            pos = hit;
        pos.y += UIConfig::Get()->liveMarkHoverDist;
        m_slots[i] = {pos, true};
    }
}

// CSavePointManager::AddSavePoint 0x2e8bb8. Keep this with the other
// cursor zones so Reset clears the registration and the level mesh together.
void CMovementCursor::SetSavePoint(uint32_t box) {
    const auto* region = script::CScriptManager::Get()->GetTriggerBox(box);
    m_saveBox = region ? box : 0;
    reportingTeam = 0;
    saveExpansion = 0;
    m_saveAngle = m_saveTime = 0;
    if (!region) return;
    m_saveCenter = region->transform.Translation();
    m_saveRadius = scene::det::Hypot(region->halfX, region->halfZ) * 0.707f;
    SetupCylinder();
    if (m_world && m_saveMesh < 0) m_saveMesh = m_world->LoadMesh(-1, CalcStrCRC("UI_savepoint_icon"), false);
}

// GetSavePoint 0x2e8e68 tests the small trigger first and then its expanded circle.
bool CMovementCursor::AtSavePoint(const Vec3& p) const {
    if (!m_saveBox) return false;
    if (script::CBoxTrigger(m_saveBox).PointInside(p)) return true;
    const auto d = p - m_saveCenter;
    return saveExpansion > 1 && scene::det::Hypot(d.x, d.z) < m_saveRadius + (15 - m_saveRadius) * (saveExpansion - 1);
}

// CSavePointManager::Render 0x2e85f8 and Submit 0x2e8928.
void CMovementCursor::SubmitSavePoint(render::DisplayList& list, scene::RenderStats* stats) const {
    if (script::CScript::BordersVisible() || m_saveTime <= 0) return;
    const float fade = std::min(m_saveTime, 1.0f);
    const float strength = fade * std::min(saveExpansion, 1.0f);
    const float expansion = saveExpansion > 1 ? saveExpansion - 1 : 1 - strength;
    const float radius = m_saveRadius + (15 - m_saveRadius) * expansion;
    const float pulse = scene::det::Cos(4 * m_saveTime);
    const float rim = radius + 0.07f * (1 + pulse);
    const float height = (0.4f + 0.08f * pulse) * strength;
    const uint32_t baseColour = (uint32_t((56 + 20 * pulse) * strength) << 24) | 0x00fff560;

    RenderCylinder(m_saveCenter, baseColour, radius, 0x00fffe60, rim, height, m_saveRing, list, stats);
    auto& scene = m_world->Scene();
    if (m_saveMesh < 0) return;
    Vec3 pos = m_saveCenter;
    // Submit writes absolute Y. The loaded s_BubbleOffset is 1.5 at 0x70e6c4.
    pos.y = 2.5f * scene::det::Sin(fade * std::numbers::pi_v<float> * 0.5f);
    m_world->SetLocal(m_saveMesh, CursorTransform(pos, m_saveAngle));
    const uint32_t colour = (uint32_t(255 * fade * fade) << 24) | 0x00ffffff;
    scene.RenderNow(m_saveMesh, list, stats, 0xf, nullptr, colour);
}

void CMovementCursor::Submit(render::DisplayList& list, scene::RenderStats* stats) const {
    // ProcessGame 0x173fd4 and CHUDCmd::Submit 0x1f1ad8 gate both
    // the ground rings and the floating icons on difficulty.
    const bool markers = m_world && CRulesManager::CurrentDifficulty() != CRulesManager::Difficulty::iron;
    if (markers && m_saveBox) SubmitSavePoint(list, stats);
    // CHUDCASEVACManager::Submit 0x20f658.
    // (The icons, the slots' marks and the cursor with its trail are the same objects drawn at several places: `which`.)
    auto stationIcon = [&](uint32_t id, float age, uint32_t which) {
        if (const auto* box = script::CScriptManager::Get()->GetTriggerBox(id)) {
            auto pos = box->transform.Translation();
            const float fade = std::min(age, 1.0f);
            pos.y += 2.5f * scene::det::Sin(fade * std::numbers::pi_v<float> * 0.5f);
            m_world->SetLocal(m_casevacMesh, CursorTransform(pos, 0.7f * age));
            const uint32_t color = uint32_t(255 * fade * fade) << 24 | 0x00ffffff;
            m_world->Scene().RenderNow(m_casevacMesh, list, stats, 0xf, nullptr, color, which);
        }
    };
    // CHUDCASEVACManager::Render 0x20f3b8 (MissionHandler::ProcessGame): a red cylinder around every
    // registered box, shrinking from 15 m to the box over the first second of the manager's clock.
    auto stationRing = [&](uint32_t id, uint32_t which) {
        const auto* box = script::CScriptManager::Get()->GetTriggerBox(id);
        if (!box) return;
        const float fade = std::clamp(m_casevacClock, 0.0f, 1.0f);
        const float pulse = scene::det::Cos(4 * m_casevacClock);
        float radius = scene::det::Hypot(box->halfX, box->halfZ) * 0.707f;
        radius += (15 - radius) * (1 - fade);
        const auto alpha = uint32_t(int((pulse * 16 + 64) * fade));
        RenderCylinder(box->transform.Translation(), alpha << 24 | 0x00ff0000u, radius, 0x00ff0000u,
                       radius + 0.07f + pulse * 0.07f, (pulse * 0.08f + 0.4f) * fade, which, list, stats);
    };
    if (markers && !script::CScript::BordersVisible()) {
        for (const auto& station : stations) stationRing(station.box, station.ring);
    }
    if (markers && m_casevacMesh >= 0) {
        for (const auto& station : stations) stationIcon(station.box, station.age, station.ring);
    }
    if (!m_world || m_alpha < 1.0f / 255.0f) return;
    // (the hand in the headset points at an enemy: the order goes to him, not to the ground beside)
    if (spatial::active() && mode == kModeMove && xr::pointer.mark == xr::Pointer::Mark::Enemy) return;
    const UIConfig& config = *UIConfig::Get();
    scene::Scene& worldScene = m_world->Scene();
    const auto fade = [](uint32_t colour, float factor) {
        const auto alpha = uint32_t(float(colour >> 24) * factor);
        return (colour & 0xffffffu) | (alpha << 24);
    };
    // (another thing than in the tick before is on its way from nowhere)
    const uint32_t fresh = m_pointed ? 16 + 16 * (m_drawn & 63) : 0;
    const auto draw = [&](int node, const scene::Mat4& transform, uint32_t colour, float alpha, uint32_t which) {
        if (node < 0) return;
        // The original cone and its trail can surround the observer on
        // activation. Keep the floor marks, omit cones within arm's reach.
        if (spatial::active()) {
            auto delta=transform.Translation()-spatial::head().Translation();
            if (delta.x*delta.x+delta.z*delta.z<.64f) return;
        }
        m_world->SetLocal(node, transform);
        worldScene.RenderNow(node, list, stats, 0xf, nullptr, fade(colour, alpha), which + fresh);
    };
    if (mode == kModeMove && valid) {
        constexpr size_t sides = 12;
        const float radius = config.liveMarkWidth * 0.5f;
        std::array<scene::ImmediateVertex, 2 * sides * std::tuple_size_v<decltype(m_slots)>> lines;
        size_t count = 0;
        for (size_t i = 0; i < m_slots.size(); ++i) {
            if (!m_slots[i].visible) continue;
            const Vec3& pos = m_slots[i].pos;
            const uint32_t colour = fade(i == 3 ? config.liveMarkTLColor : config.cursorFgColor, m_alpha);
            // The flat slot mesh has a translucent column that draws over
            // soldiers and cover. Lay a narrow annulus on the actual floor.
            if (spatial::active()) {
                render::Vertex ring[(sides+1)*2];
                int n=0;
                for (size_t k=0;k<=sides;++k) {
                    float angle=2*std::numbers::pi_v<float>*float(k)/sides;
                    for (float r:{radius*.89f,radius*1.11f}) {
                        auto v=pos+Vec3{r*std::cos(angle),.025f,r*std::sin(angle)};
                        ring[n++]={v.x,v.y,v.z,uint8_t(colour>>16),uint8_t(colour>>8),
                                   uint8_t(colour),uint8_t(colour>>25)};
                    }
                }
                render::DrawState state;
                state.depthTest=render::CompareOp::GreaterOrEqual;
                state.wide=true;
                state.blend=render::Material2D{}.blend;
                const render::MarkerScope moving(list, pos.x, pos.y, pos.z, m_pointed ? 0 : uint32_t(m_marks), 32 + int(i));
                auto camera=list.vertexCamera();
                list.setVertexCamera(stereo::worldCamera);
                list.add(state,render::PrimType::TriangleStrip,ring,n);
                list.setVertexCamera(camera);
                continue;
            }
            Vec3 previous{pos.x + radius, pos.y, pos.z};
            for (size_t side = 1; side <= sides; ++side) {
                const float angle = 2.0f * std::numbers::pi_v<float> * float(side) / float(sides);
                const Vec3 next{pos.x + radius * scene::det::Cos(angle), pos.y, pos.z + radius * scene::det::Sin(angle)};
                lines[count++] = {previous, colour};
                lines[count++] = {next, colour};
                previous = next;
            }
        }
        if (count) {
            const render::MovingScope moving(list, m_pointed ? 0 : uint32_t(m_rings), loc.pos);
            worldScene.RenderLineList(lines.data(), count, true, list, stats);
        }
        if (!spatial::active()) for (size_t i = 0; i < m_slots.size(); ++i) {
            if (!m_slots[i].visible) continue;
            scene::Mat4 transform;
            transform.m[0][0] = transform.m[2][2] = config.liveMarkWidth * 0.5f;
            transform.m[1][1] = config.liveMarkHeight;
            const Vec3& pos = m_slots[i].pos;
            transform.m[3][0] = pos.x;
            transform.m[3][1] = pos.y;
            transform.m[3][2] = pos.z;
            const bool leader = i == 3;
            draw(leader ? m_leaderMesh : m_slotMesh, transform, leader ? config.liveMarkTLColor : config.liveMarkColor,
                 m_alpha, uint32_t(i) + 1);
        }
    }

    int mesh = mode == kModeMove ? m_moveMesh : m_targetMesh;
    uint32_t colour = config.cursorMeshFgColor;
    if (mode == kModeTarget) colour = IsTargetPos() ? config.targetYesColor : config.targetNoColor;
    if (mode == kModeMove && type != kTypeDeadOrInjured && !IsLevelExit(loc.pos)) {
        if (const auto* zone = NoGoAt(loc.pos, team == 3)) {
            mesh = zone->permanent ? m_permMesh : m_tempMesh;
            colour = 0xffff0000;  // s_TempNoGoColor and s_PermNoGoColor
        }
    }
    {
        const render::PointedScope pointed(list, FollowsHand());
        draw(mesh, CursorTransform(loc.pos, m_angle), colour, m_alpha, 1);
    }
    if (!m_pointed) for (size_t i = m_trail.size(); --i > 0;) {
        const TrailSample& sample = m_trail[i];
        if (sample.alpha >= 1.0f / 255.0f)
            draw(mesh, CursorTransform(sample.pos, sample.angle), colour, sample.alpha, uint32_t(i) + 1);
    }
}

void CMovementCursor::SyncCamera() {
    CameraInputState& in = CameraInput();
    in.movementCursorState = state;
    in.movementCursorPos = loc.pos;
    // IsUIOpt(1) (ui.ini's option word; Train1 0x20a9): the main camera does not follow the cursor
    in.uiOpt1 = UIConfig::Get()->IsUIOpt(1);
}

Vec3 CMovementCursor::GetSoldierPos() const { return SoldierWorldPos(CHUDCmd::Get()->viewed); }

bool CMovementCursor::IsVisibleFrom(const CAISoldier* s, const Vec3& p) const {
    if (!s || !s->human) return false;
    Vec3 eye = s->human->curPos;
    if (m_world && s->human->node >= 0) {
        const int head = m_world->Find(s->human->node, CalcStrID("sld1_ct_cervB"));
        if (head >= 0) {
            const Vec3 h = m_world->World(head).Translation();
            eye.x = h.x, eye.z = h.z;
        }
    }
    eye.y = s->human->curPos.y + 1.9f;
    Vec3 hit, n;
    return !CPhysicsManager::TraceLineNoDyn(eye, p, &hit, &n, false);
}

bool CMovementCursor::IsVisibleFromAnySoldier(const Vec3& p, float y) const {
    const Vec3 q{p.x, y + 1.5f, p.z};
    Vec3 hit, n;
    if (!CPhysicsManager::TraceLineNoDyn(camWorld.Translation(), q, &hit, &n, false)) return true;
    const CAITeam* t = CAIManager::Get()->GetTeamFromUI(team);
    if (!t) return false;
    // (a team without soldiers of its own walks its two fire teams' lists: the squad's; not reached by UI teams 1..3)
    for (const CAISoldier* s : t->soldiers)
        if (IsVisibleFrom(s, q)) return true;
    return false;
}

void CMovementCursor::ApplyLimits(Vec3& target, float y) {
    Vec3 soldier = GetSoldierPos();
    soldier.y = 0.0f;
    ClampXZ(mode == kModeTarget ? targetRadius : UIConfig::Get()->maxCursorDist, soldier, &target);
    if (CCameraManager::Get()->Active() == kCamMain) {
        Vec3 cam = camWorld.Translation();
        cam.y = 0.0f;
        PushOut(UIConfig::Get()->minCamDist, cam, &target);
    }
    if (!IsVisibleFromAnySoldier(target, y)) {
        ClampXZ(UIConfig::Get()->outOfSightDist, lastVisible, &target);
    } else {
        lastVisible = target;
    }
    target.y = 0.0f;
}

bool CMovementCursor::IsAcceptable(const Vec3& p, float y) const {
    if (!IsWithinConstraints(p)) return false;
    Vec3 s = GetSoldierPos();
    s.y = 0.0f;
    const float lim = UIConfig::Get()->maxCursorDist + 0.049f;
    if (!(Sq(p.x - s.x) + Sq(p.y - 0.0f) + Sq(p.z - s.z) <= lim * lim)) return false;
    if (IsVisibleFromAnySoldier(p, y)) return true;
    const float o = UIConfig::Get()->outOfSightDist + 0.049f;
    return Sq(p.x - lastVisible.x) + Sq(p.y - lastVisible.y) + Sq(p.z - lastVisible.z) < o * o;
}

bool CMovementCursor::MoveTo(const Vec3& target, LocationData* out) const {
    Vec3 normal = loc.normal, pos = loc.pos, step = loc.pos;
    Vec3 d{target.x - loc.pos.x, 0.0f, target.z - loc.pos.z};
    CAICell* cell = loc.cell;
    if (2500.0f < d.x * d.x + 0.0f + d.z * d.z) {
        const float l = std::sqrt(d.x * d.x + d.z * d.z);
        const float inv = l != 0.0f ? 1.0f / l : 0.0f;
        d = {d.x * inv * 50.0f, inv * 0.0f * 50.0f, d.z * inv * 50.0f};
    }
    CAICellmap* cm = CAICellmap::Get();
    for (;;) {
        const bool last = d.x * d.x + d.y * d.y + d.z * d.z < 0.060025003f;
        Vec3 s;
        if (last) {
            s = d;
        } else {
            const float l = std::sqrt(d.x * d.x + d.z * d.z);
            const float inv = l != 0.0f ? 1.0f / l : 0.0f;
            s = {d.x * inv * 0.245f, 0.0f, d.z * inv * 0.245f};
        }
        d = {d.x - s.x, d.y - s.y, d.z - s.z};
        const Vec3 trial{step.x + s.x, pos.y, step.z + s.z};
        Vec3 freed;
        CAICellmap::Normals normals;
        if (!cm->FreeCircleFromClosedEdges(trial, 0.5f, &freed, cell, &normals, true, true)) freed = trial;
        const Vec3 at{freed.x, pos.y, freed.z};
        if (!CPhysicsManager::TraceLineNoDyn({at.x + 0.0f, at.y + 1.5f, at.z + 0.0f},
                                             {at.x - 0.0f, at.y - 1.5f, at.z - 0.0f}, &pos, &normal, false))
            return false;
        cell = cm->GetCell(pos);
        if (!cell) return false;
        step = pos;
        if (last) break;
    }
    out->pos = pos;
    out->normal = normal;
    out->cell = cell;
    return true;
}

void CMovementCursor::AttemptMoveTo(Vec3 target) {
    const float y = loc.pos.y;
    ApplyLimits(target, y);
    LocationData l;
    if (MoveTo(target, &l) && IsAcceptable(l.pos, y)) loc = l;
}

bool CMovementCursor::ChooseInitialPosition(const Vec3& p) {
    Vec3 pos, normal;
    if (!CPhysicsManager::TraceLineNoDyn({p.x + 0.0f, p.y + 0.5f, p.z + 0.0f}, {p.x - 0.0f, p.y - 3.0f, p.z - 0.0f},
                                         &pos, &normal, false))
        return false;
    loc.pos = pos;
    loc.normal = normal;
    loc.cell = CAICellmap::Get()->GetCell(loc.pos);
    if (!loc.cell) return false;
    lastVisible = loc.pos;
    if (const CAISoldier* s = CHUDCmd::Get()->selected; s && s->human) {
        // CAISoldier::GetCurrFacing: (sin, 0, cos) of CHuman +0xb0
        const float a = s->human->curAngle;
        const Vec3 f{scene::det::Sin(a), 0.0f, scene::det::Cos(a)};
        AttemptMoveTo({loc.pos.x + f.x * initialOffset, loc.pos.y + f.y * initialOffset, loc.pos.z + f.z * initialOffset});
    }
    return true;
}

void CMovementCursor::SetActiveState(int s, const Vec3& soldierPos) {
    if (s == state) return;
    if (state == kStateOff) {
        m_trail = {};
        ChooseInitialPosition(soldierPos);
    }
    state = s;
    if (s == kStateOff) formOrient = false;
    SetFrameTarget(HUDConfig().Float(kHcfCursorFrameTime));
    SyncCamera();
}

void CMovementCursor::SetMode(int m) {
    if (mode == m) return;
    mode = m;
    SetFrameTarget(HUDConfig().Float(kHcfCursorFrameTime));
}

void CMovementCursor::HandleAxes(float x, float y, float) {
    if (state == kStateResting) {
        if (!(std::fabs(x) <= 0.5f && std::fabs(y) <= 0.5f)) {
            if (UIConfig::Get()->IsUIOpt(0x20) && offscreen != 0) {
                if (formOrient) formOrient = false, formOrientSet = false;
                CHUDCmd::Get()->flags &= 0xfffffdffu;
                if (state != kStateOff) SetActiveState(kStateOff, GetSoldierPos());
            }
            if (state != kStateActive) SetActiveState(kStateActive, GetSoldierPos());
        }
    }
    if (state == kStateActive) {
        if (!formOrient) {
            stickY = y;
            stickX = x;
            return;
        }
        // HandleFormOrient 0x208818. Centre retains the last facing.
        const float h = CursorAxis(x), v = CursorAxis(y);
        if (h != 0 || v != 0) {
            const Vec3 dir = CursorDirection(loc.pos - camWorld.Translation());
            Vec3 desired = camRow2 * h + dir * v;
            desired.y = 0;
            facing = scene::Normalize(desired);
            formOrientSet = true;
        }
    }
    stickX = 0.0f;
    stickY = 0.0f;
}

bool CMovementCursor::UpdateCameraInfo() {
    CCameraManager* m = CCameraManager::Get();
    int id = m->Active();
    if (id != 2 && id != 8) id = id == 9 ? id : kCamMain;
    const CCamera* c = m->GetCamera(id);
    if (!c) return false;
    camWorld = c->GetWorldMatrix();
    zoom = c->GetZoom();
    return FlattenNormalise(camWorld.Row(0), &camRow0) && FlattenNormalise(camWorld.Row(2), &camRow2);
}

Vec3 CMovementCursor::CalcVel() const {
    const Vec3 full = loc.pos - camWorld.Translation();
    const float dist2 = scene::Dot(full, full);
    const Vec3 dir = CursorDirection(full);
    float h = CursorAxis(stickX), v = CursorAxis(stickY);
    const float f = 1u < unsigned(type) ? UIConfig::Get()->stickyCursorScale : 1.0f;
    const UIConfig& u = *UIConfig::Get();
    h = h * f * (u.horizSpeedFactor * std::sqrt(dist2) + u.minHorizSpeed);
    v = v * f * (u.vertSpeedFactor * std::sqrt(dist2) + u.minVertSpeed);
    return {camRow2.x * h + dir.x * v, 0.0f, camRow2.z * h + dir.z * v};
}

void CMovementCursor::PushCamera(float dt) {
    if (zoom < 1e-06f) zoom = 1e-06f;  // 0x358637bd
    Vec3 dir;
    if (!FlattenNormalise(loc.pos - camWorld.Translation(), &dir)) return;
    const float front = scene::Dot(camRow0, dir);
    const bool right = 0.0f < scene::Dot(camRow2, dir);
    float z = zoom;
    if (2.0f < z) z = z + z;
    const UIConfig& u = *UIConfig::Get();
    if ((1.0f - (1.0f - u.offscreenBoundary) / z) - front <= 0.0f)
        offscreen = 0;
    else
        offscreen = right ? 2 : 1;
    if (!u.IsUIOpt(8) || state != kStateActive) return;
    const float over = (1.0f - (1.0f - u.cursorBoundary) / z) - front;
    if (!(0.0f < over)) return;
    float push = (right ? u.cursorFactor : -u.cursorFactor) * over * z;
    if (push < -u.cursorMaxPush) push = -u.cursorMaxPush;
    else if (u.cursorMaxPush < push) push = u.cursorMaxPush;
    // DispatchMsg<MNudgeCamera>({push, 0, dt}) from the camera manager: CCameraManagerImp::HandleMsg 0x232f48 hands
    // it to the main camera's slot
    CCameraManager::Get()->Main()->HandleNudge(push, 0.0f, dt);
}

void CMovementCursor::DetermineEnviron() {
    type = kTypeNormal;
    edge = nullptr;
    if (const auto* zone = NoGoAt(loc.pos, team == 3)) {
        type = zone->permanent ? kTypePermNoGo : kTypeTempNoGo;
        return;
    }
    // DetermineCursorType applies aid and save zones after checking casualties.
    CAICellmap::EdgeData d;
    if (!CAICellmap::Get()->GetEdgeDataNearPoint(loc.pos, nullptr, loc.cell, &d)) return;
    edge = d.edge;
    if (edge) edgeBit7 = ((edge->typeBits >> 7) & 1) != 0;
    // 0x4fe640: {TPosCode, TCursorType} up to -1
    static const int kTable[][2] = {{0, 1}, {1, 2}, {2, 0}, {3, 1}, {4, 3}, {5, 6}, {-1, 0}};
    for (int i = 0; kTable[i][0] != -1; ++i)
        if (kTable[i][0] == d.code) {
            type = kTable[i][1];
            break;
        }
    if (type != kTypeWall) return;
    type = edge && edge->IsLowWall() ? kTypeLowWall : kTypeNormal;
}

// CHUDCASEVACManager::Find 0x20fc50 returns the first matching box.
const CMovementCursor::Station* CMovementCursor::FindStation(const scene::Vec3& point) const {
    for (const auto& station : stations)
        if (script::CBoxTrigger(station.box).PointInside(point)) return &station;
    return nullptr;
}

namespace {
int s_casevacIds = 0;  // gp-0x71cc

// The refill source and caps of CHUDCASEVACInfo 0x20edb8 .. 0x20f058: UI team 3 takes only the template's rounds.
const CInven* RefillCaps(int uiTeam, CInven& rounds) {
    auto* inventory = CInvenManager::Get();
    if (uiTeam != 3) return &inventory->Template();
    rounds = CInven{};
    rounds.SetQuantity(0, inventory->Template().GetQuantity(0));
    return &rounds;
}
}  // namespace

bool CMovementCursor::Station::CanRefillTeam(int uiTeam) const {
    CInven rounds;
    const auto* caps = RefillCaps(uiTeam, rounds);
    return CInvenManager::Get()->GetTeamInven(uiTeam)->CanRefillFrom(&inven, caps);
}

int CMovementCursor::Station::GetRefillQuantity(int uiTeam, int item) const {
    if (uiTeam == 3) return 0;  // 0x20eec0 builds the rounds-only caps and returns 0
    return CInvenManager::Get()->GetTeamInven(uiTeam)->GetRefillQuantity(&inven, item, &CInvenManager::Get()->Template());
}

void CMovementCursor::Station::RefillTeam(int uiTeam) {
    CInven rounds;
    const auto* caps = RefillCaps(uiTeam, rounds);
    CInvenManager::Get()->GetTeamInven(uiTeam)->RefillFrom(&inven, caps);
}

void CMovementCursor::Station::RefillTeam(int uiTeam, int item, int most) {
    CInven rounds;
    const auto* caps = RefillCaps(uiTeam, rounds);
    CInvenManager::Get()->GetTeamInven(uiTeam)->RefillFrom(&inven, caps, item, most);
}

int CMovementCursor::NextCasevacId() { return s_casevacIds; }

// LoadSave 0x20fe50 replaces the list in order. Unregister can leave gaps in the IDs.
void CMovementCursor::RestoreCasevacs(int next, const std::vector<Station>& saved) {
    MissionAreas()->stations = saved;
    s_casevacIds = next;
}

// Register 0x20f8d0: at most 8; the stock is the rounds only. (The supply crate GB_prp_casevacsupply_01 also gets a
// Havok prop box 0.5 x 1.9 x 0.72: the port's crate collision comes with its prop.)
void CMovementCursor::RegisterCasevac(uint32_t box, CAISoldier* medic, CProp* prop, bool autoHeal, bool autoRefill,
                                      int ammo) {
    auto& list = MissionAreas()->stations;
    if (list.size() >= kMaxStations || s_casevacIds == INT_MAX ||
        !box || !script::CScriptManager::Get()->GetTriggerBox(box)) return;
    Station station;
    station.box = box;
    station.medic = medic;
    station.autoHeal = autoHeal;
    station.prop = prop;
    station.autoRefill = autoRefill;
    station.inven.SetQuantity(0, ammo);
    station.id = s_casevacIds++;
    list.push_back(station);
    MMI::BootLog("CHUDCASEVACManager::Register: box %08x id %d medic %s prop %s", box, station.id,
                 medic ? "yes" : "no", prop ? "yes" : "no");
}

// Unregister 0x20fb10: the last entry takes the freed place.
void CMovementCursor::UnregisterCasevac(uint32_t box) {
    auto& list = MissionAreas()->stations;
    for (size_t i = 0; i < list.size(); ++i) {
        if (list[i].box != box) continue;
        list[i] = list.back();
        list.pop_back();
        return;
    }
}

CMovementCursor::Station* CMovementCursor::GetCasevac(int id) {
    for (auto& station : MissionAreas()->stations)
        if (station.id == id) return &station;
    return nullptr;
}

CMovementCursor::Station* CMovementCursor::FindCasevac(const scene::Vec3& point) {
    return const_cast<Station*>(MissionAreas()->FindStation(point));
}

// FindNearest 0x20fcd8: the horizontal distance to the box centres; a box without script data ends the search empty.
const CMovementCursor::Station* CMovementCursor::FindNearestCasevac(const scene::Vec3& point) {
    const Station* nearest = nullptr;
    float best = 100000.0f;
    for (const auto& station : MissionAreas()->stations) {
        const auto* box = script::CScriptManager::Get()->GetTriggerBox(station.box);
        if (!box) return nullptr;
        const auto centre = box->transform.Translation();
        const float d = scene::det::Hypot(point.x - centre.x, point.z - centre.z);
        if (d < best) {
            best = d;
            nearest = &station;
        }
    }
    return nearest;
}

void CMovementCursor::DetermineCursorType() {
    if (mode == kModeTarget) {
        type = kTypeNormal;
        edge = nullptr;
    } else {
        DetermineEnviron();
        // DetermineDeadOrInjured 0x209af8
        deadOrInjured = nullptr;
        auto* ai = CAIManager::Get();
        const auto* viewed = CHUDCmd::Get()->viewed;
        if (team != 3 && viewed && ai->GetTeamFromUI(team)) {
            const float radius = UIConfig::Get()->deadOrInjuredRadius;
            for (auto* s : ai->GetHumanTargetList()) {
                if (!(s->actorFlags & 2u) || (s->flags98 & 0x80) || !s->human || s->side != viewed->side ||
                    !s->IsDeadOrKnockedOut() || s->human->carrier || s->human->bodyState == 6) continue;
                // CHUDCmd::IsUserSoldier 0x1f6770 tests the root roster.
                if (s != scriptedCasualty && (s->side != 0 || !UIGetTeamID(s->team))) continue;
                const auto delta = s->GetWorldPos() - loc.pos;
                if (std::fabs(delta.y) >= 1.5f || delta.x * delta.x + delta.z * delta.z >= radius * radius) continue;
                deadOrInjured = s;
                type = kTypeDeadOrInjured;
                break;
            }
        }
        if (!deadOrInjured && FindStation(loc.pos)) type = kTypeCasevac;
        if (!deadOrInjured && type != kTypeCasevac && AtSavePoint(loc.pos)) type = kTypeSavePoint;
        // DetermineInteraction 0x209d88: only below type 2, over the scripts' interactions (AddInteraction: none
        // registered in the port yet)
        interaction = nullptr;
    }
    const bool indoorOrNone = !loc.cell || loc.cell->IsIndoor();
    if (indoorOrNone && loc.cell) {
        if (type == kTypeDoor || type == kTypeStairs || (8 <= type && type <= 12)) {
            valid = true;
            return;
        }
        type = kTypeNormal;
        valid = false;
        return;
    }
    valid = loc.cell != nullptr;
}

// 0x20b4e0: the target trigger is independent of navigation cell validity.
bool CMovementCursor::IsTargetPos(scene::Vec3 pos) {
    const auto* areas = MissionAreas();
    if (areas->supportArea && script::CBoxTrigger(areas->supportArea).PointInside(pos)) return true;
    for (auto box : areas->targetTriggers)
        if (script::CBoxTrigger(box).PointInside(pos)) return true;
    return false;
}

bool CMovementCursor::IsAtValidPos() const {
    return valid && script::CScriptManager::Get()->GetMovementIsValid(loc.pos, type);
}

// Touch only (notes/TOUCH.md). A finger crosses all that lies between, where a mouse pointer jumps over it: the roof of a
// car, say, pulls the cursor along to the wrong side of the car, and it stays there. When the place under the finger can't
// be reached from there, but straight from the last place that the finger did reach, the cursor goes from that one.
void CMovementCursor::DragTo(const Vec3& target) {
    if (!m_dragFrom.cell || loc.pos.x != m_dragEnd.x || loc.pos.z != m_dragEnd.z) m_dragFrom = loc;  // (moved otherwise)
    m_dragTarget = target;
    AttemptMoveTo(target);
    if (!At(target, 0.3f)) {
        const LocationData stopped = loc;
        loc = m_dragFrom;
        AttemptMoveTo(target);
        if (!At(target, 0.3f)) loc = stopped;
    }
    if (At(target, 0.3f)) m_dragFrom = loc;
    m_dragRest = At(target, 0.8f) ? -1.0f : 0.0f;  // (0.5 m is the cursor's distance from a wall)
    m_dragEnd = loc.pos;
}

bool CMovementCursor::At(const Vec3& place, float near) const {
    return std::hypot(loc.pos.x - place.x, loc.pos.z - place.z) < near && std::fabs(loc.pos.y - place.y) < 0.8f;
}

// A place where the hand points is mostly nearer to a wall than the cursor gets. It has got there if it stands where the wall lets it, and not at the
// corner before it or on the wall's other side: the team would take other places there.
bool CMovementCursor::Reaches(const Vec3& place) const {
    if (At(place, 0.3f)) return true;
    if (!At(place, 0.8f)) return false;
    auto* cells = CAICellmap::Get();
    Vec3 freed;
    CAICellmap::Normals normals;
    return cells->FreeCircleFromClosedEdges(place, 0.5f, &freed, cells->GetCell(place), &normals, true, true) && At({freed.x, place.y, freed.z}, 0.3f);
}

// The finger rests behind something: the cursor goes round it, over the one place beside the straight line that makes the
// shortest way, by the same steps as if the finger had been drawn round there.
bool CMovementCursor::DragRound() {
    const LocationData stopped = loc;
    const Vec3 way{m_dragTarget.x - loc.pos.x, 0.0f, m_dragTarget.z - loc.pos.z};
    const float length = std::hypot(way.x, way.z);
    if (length < 0.5f) return false;
    struct Way { float total; Vec3 over; };
    std::array<Way, 30> ways;
    size_t count = 0;
    for (const float along : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f})
        for (const float side : {2.0f, -2.0f, 3.5f, -3.5f, 5.0f, -5.0f})
            ways[count++] = {std::hypot(length * along, side) + std::hypot(length * (1.0f - along), side),
                             {stopped.pos.x + way.x * along - way.z / length * side, stopped.pos.y,
                              stopped.pos.z + way.z * along + way.x / length * side}};
    // (the shortest first, so the first that gets there is it)
    std::ranges::stable_sort(ways, {}, &Way::total);
    for (const Way& w : ways) {
        loc = stopped;
        AttemptMoveTo(w.over);
        if (!At(w.over, 0.6f)) continue;
        AttemptMoveTo(m_dragTarget);
        if (!At(m_dragTarget, 0.6f)) continue;
        m_dragOver = w.over;
        m_dragFrom = loc;
        m_dragEnd = loc.pos;
        return true;
    }
    loc = stopped;
    m_dragEnd = loc.pos;
    return false;
}

void CMovementCursor::UpdatePointer(float dt, const ZeroCamera& camera, int outputWidth, int outputHeight) {
    const kbm::PlayerInput& pointer = kbm::Player();
    if (!pointer.pointerMoved || (CHUDCmd::Get()->flags & 0x400) || (formOrient && kbm::Touch())) return;
    if (pointer.pointerX == m_lastPointerX && pointer.pointerY == m_lastPointerY &&
        outputWidth == m_lastPointerWidth && outputHeight == m_lastPointerHeight) {
        if (m_dragRest < 0 || !kbm::Touch()) return;
        if (loc.pos.x != m_dragEnd.x || loc.pos.z != m_dragEnd.z) m_dragRest = -1.0f;  // (moved otherwise)
        else if ((m_dragRest += dt) > 0.1f) m_dragRest = -1.0f, DragRound();
        return;
    }
    if (script::CScriptManager::Get()->GetAnalogIsLocked(1, true)) return;

    ZeroCamera view = camera;
    CCameraManager::Get()->VisUpdate(&view);
    const auto direction = kbm::PointerDirection(pointer, view, render::ComputeFrameLayout(outputWidth, outputHeight));
    if (!direction) return;
    const Vec3 eye = view.local.Translation();
    const float radius = mode == kModeTarget ? targetRadius : UIConfig::Get()->maxCursorDist;
    Vec3 hit, ground;
    if (!CPhysicsManager::TraceLine(eye, eye + *direction * (radius + 5.0f), &hit, nullptr, false, false)) return;
    // The view can hit a vertical surface. Start the ground trace just in front of it.
    const Vec3 above = hit - *direction * 0.5f;
    if (!CPhysicsManager::TraceLine(above, above - Vec3{0.0f, 5.0f, 0.0f}, &ground, nullptr, false, false)) return;
    if (formOrient) {
        // the pointer in place of HandleFormOrient's stick; on the cursor itself it says nothing yet
        const Vec3 to{ground.x - loc.pos.x, 0.0f, ground.z - loc.pos.z};
        if (scene::Dot(to, to) > 0.25f) facing = scene::Normalize(to), formOrientSet = true;
    } else if (kbm::Touch()) DragTo(ground);
    else AttemptMoveTo(ground);
    m_lastPointerX = pointer.pointerX;
    m_lastPointerY = pointer.pointerY;
    m_lastPointerWidth = outputWidth;
    m_lastPointerHeight = outputHeight;
}

// A headset (game/point.h, notes/VR.md): the place that the hand points at, by the finger's way (DragTo, DragRound), with
// the limits that every movement of the cursor has. The camera keeps to the cursor as it does with the stick.
void CMovementCursor::UpdatePlace(const Vec3& place) {
    if (CHUDCmd::Get()->flags & 0x400) return;  // (Action is down)
    if (formOrient) {
        const Vec3 to{place.x - loc.pos.x, 0.0f, place.z - loc.pos.z};
        if (scene::Dot(to, to) > 0.25f) facing = scene::Normalize(to), formOrientSet = true;
        return;
    }
    if (m_dragFrom.cell && place.x == m_dragTarget.x && place.y == m_dragTarget.y && place.z == m_dragTarget.z &&
        loc.pos.x == m_dragEnd.x && loc.pos.z == m_dragEnd.z) {
        if (m_dragPause > 0) --m_dragPause;
        else if (m_dragRest >= 0) {
            DragTo(place);
            if (!Reaches(place)) m_dragRest = 0;
            TryRound(place);
        }
        return;
    }
    if (state == kStateResting) SetActiveState(kStateActive, GetSoldierPos());
    DragTo(place);
    if (m_dragRest < 0 && !Reaches(place)) m_dragRest = 0;
    TryRound(place);
}

void CMovementCursor::TryRound(const Vec3& place) {
    // A mouse pointer jumps over what lies between, and so does the hand: the way round is looked for in the same tick. While
    // the hand goes on behind the same thing, over the same place first. A new search waits for a tick, for three if there
    // was no way.
    if (m_dragPause > 0) --m_dragPause;
    if (m_dragRest < 0) return;
    if (m_dragWent) {
        const LocationData stopped = loc;
        AttemptMoveTo(m_dragOver);
        if (At(m_dragOver, 0.6f)) AttemptMoveTo(place);
        if (Reaches(place)) {
            m_dragFrom = loc, m_dragEnd = loc.pos, m_dragRest = -1.0f;
            return;
        }
        loc = stopped;
    }
    m_dragWent = false;
    // (a roof, a place out of bounds: no way leads there)
    if (!CAICellmap::Get()->GetCell(place) || !IsAcceptable(place, place.y)) {
        m_dragRest = -1.0f;
        return;
    }
    // What the team sees it mostly gets to straight from where it stands, as the cursor does that has just been opened.
    {
        const LocationData stopped = loc;
        const Vec3 seen = lastVisible, p = GetSoldierPos();
        LocationData team;
        if (CPhysicsManager::TraceLineNoDyn({p.x, p.y + 0.5f, p.z}, {p.x, p.y - 3.0f, p.z}, &team.pos, &team.normal, false) &&
            (team.cell = CAICellmap::Get()->GetCell(team.pos))) {
            loc = team;
            AttemptMoveTo(place);
            if (Reaches(place)) {
                m_dragFrom = loc, m_dragEnd = loc.pos, m_dragRest = -1.0f;
                return;
            }
            loc = stopped, lastVisible = seen;
        }
    }
    if (m_dragPause) return;
    m_dragRest = -1.0f;
    if (DragAlong(place)) {
        m_dragPause = 2;
        return;
    }
    m_dragWent = DragRound();
    m_dragPause = m_dragWent ? 2 : 4;
}

// The way that the team would walk there, in steps from where it stands, as a stick leads the cursor round the corners: the
// place that was reached once is reached again when the cursor is opened anew.
bool CMovementCursor::DragAlong(const Vec3& place) {
    const CAITeam* t = CAIManager::Get()->GetTeamFromUI(team);
    if (!t || !t->leader) return false;
    const LocationData stopped = loc;
    const Vec3 seen = lastVisible, p = GetSoldierPos();
    LocationData at;
    std::vector<Vec3> way;
    if (CPhysicsManager::TraceLineNoDyn({p.x, p.y + 0.5f, p.z}, {p.x, p.y - 3.0f, p.z}, &at.pos, &at.normal, false) &&
        (at.cell = CAICellmap::Get()->GetCell(at.pos)) && Pathfind(at.pos, place, t->leader, true, &way, true)) {
        loc = at, lastVisible = at.pos;
        bool goes = true;
        for (size_t i = 1; goes && i < way.size(); ++i) {
            const Vec3 corner = way[i];
            for (float left = 1e9f; goes;) {
                const Vec3 to{corner.x - loc.pos.x, 0.0f, corner.z - loc.pos.z};
                const float far = std::hypot(to.x, to.z);
                if (far < 0.3f) break;
                // (the cursor keeps farther from the walls than a man does: what is left at a corner is not made up for)
                if (far > left - 0.1f) { goes = far < 0.9f; break; }
                left = far;
                AttemptMoveTo(far > 1.0f ? loc.pos + to * (1.0f / far) : corner);
            }
        }
        if (goes && Reaches(place)) {
            m_dragFrom = loc, m_dragEnd = loc.pos;
            m_dragWent = false;
            return true;
        }
    }
    loc = stopped, lastVisible = seen;
    return false;
}

void CMovementCursor::Update(float dt, const ZeroCamera& camera, int outputWidth, int outputHeight) {
    const UIConfig& config = *UIConfig::Get();
    if (coop::Split() && coop::Index()) {
        const auto* areas = MissionAreas();
        scriptedCasualty = areas->scriptedCasualty;
        targetRadius = areas->targetRadius;
        stations = areas->stations;
        levelComplete = areas->levelComplete;
        if (m_saveBox != areas->m_saveBox) SetSavePoint(areas->m_saveBox);
    } else {
        for (auto& station : stations) station.age += dt;
    }
    // CHUDCASEVACManager::Update 0x20f368 runs the clock; Render 0x20f3b8 zeroes it under the borders.
    m_casevacClock = script::CScript::BordersVisible() ? 0.0f : m_casevacClock + dt;
    // CSavePointManager::Update 0x2e8358. One second for the marker
    // and another to expand to 15 metres while the first team stays inside.
    if (m_saveBox) {
        // Update advances rotation independently of the border fade. Submit
        // also steps CUIAnimMesh::Update by 0.0001 before drawing the mesh.
        if (m_saveTime > 0 || m_saveAngle != 0) {
            const float step = dt + (script::CScript::BordersVisible() ? 0.0f : 0.0001f);
            m_saveAngle = std::remainder(m_saveAngle + 0.7f * step, 2.0f * std::numbers::pi_v<float>);
        }
        m_saveTime = script::CScript::BordersVisible() ? 0.0f : m_saveTime + dt;
        script::CBoxTrigger box(m_saveBox);
        reportingTeam = box.Update(dt) ? box.enteredTeam : 0;
        const float target = reportingTeam ? 2.0f : 1.0f;
        saveExpansion += std::clamp(target - saveExpansion, -dt, dt);
    }
    m_frame.Update(dt);
    m_angle = std::remainder(m_angle + config.cursorRotSpeed * dt, 2.0f * std::numbers::pi_v<float>);
    float targetAlpha = config.cursorInactiveAlpha;
    if (state == kStateOff) targetAlpha = 0.0f;
    if (state == kStateActive) targetAlpha = 1.0f;
    if (m_pointed && targetAlpha == 1.0f) m_alpha = 1.0f;
    if (m_alpha < targetAlpha)
        m_alpha = std::min(targetAlpha, m_alpha + config.cursorFadeInSpeed * dt);
    else
        m_alpha = std::max(targetAlpha, m_alpha - config.cursorFadeOutSpeed * dt);
    m_alpha = std::clamp(m_alpha, 0.0f, 1.0f);
    if (!UpdateCameraInfo()) return;
#ifndef __vita__
    DevJumps();
#endif
    const bool usingPointer = kbm::UsingPointer() && state != kStateOff && kbm::PointerState();
    const auto place = state == kStateOff ? std::nullopt : point::place();
    m_pointed = place.has_value();
    ++m_drawn;
    if (place) UpdatePlace(*place);
    else if (usingPointer) UpdatePointer(dt, camera, outputWidth, outputHeight);
    else m_lastPointerX = m_lastPointerY = -1, m_dragFrom = {}, m_dragRest = -1.0f, m_dragWent = false, m_dragPause = 0;
    Step(dt, usingPointer || place);
    if (place) PushCamera(dt);
    UpdateTypeIcons(dt);
    if (state != kStateOff) UpdatePreview();
    const float decay = std::clamp(1.0f - config.cursorTrailDecay * dt, 0.0f, 1.0f);
    for (TrailSample& sample : m_trail) sample.alpha *= decay;
    std::move_backward(m_trail.begin(), m_trail.end() - 1, m_trail.end());
    m_trail.front() = {loc.pos, m_angle, m_alpha};
}
void CMovementCursor::Step(float dt, bool usingPointer) {
    if (state != kStateOff) {
        if (!usingPointer) {
            const Vec3 v = CalcVel();
            AttemptMoveTo({loc.pos.x + v.x * dt, loc.pos.y + v.y * dt, loc.pos.z + v.z * dt});
            PushCamera(dt);
        }
        DetermineCursorType();
        stickX = 0.0f;
        stickY = 0.0f;
    }
    SyncCamera();
}

}  // namespace fsw::game
