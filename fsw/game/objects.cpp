#include "game/objects.h"
#include "dev_switch.h"
#include "game/prop_occlusion.h"
#include "platform/vita_parts.h"
#include "render/workers.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>

#include "managers/cheat_code_manager.h"
#include "main/settings.h"
#include "zero/zero_time.h"
#include "game/ai_cellmap.h"
#include "game/cinematic.h"
#include "game/physics.h"
#include "game/ragdoll.h"
#include "game/soldier_tables.h"
#include "interface/crc.h"
#include "mmi/system.h"
#include "mmi/controller.h"
#include "utility/zero_file.h"
#include "mmi/trig.h"
#include "scene/det_math.h"
#include "sky/sky.h"
#include "game/camera.h"
#include "game/idle_turn.h"
#include "game/players.h"
#include "network/session.h"
#include "network/team_order.h"
#include "game/weapon.h"
#include "sound/sound_engine.h"
#include "effects/ambient.h"
#include "effects/camera_gfx.h"
#include "effects/effects_level.h"
#include "effects/effects_manager.h"
#include "effects/particles.h"
#include "managers/random_manager.h"
#include "script/script.h"
#include "script/script_manager.h"

namespace fsw::game {

namespace {
const std::vector<scene::AnimationSet>* gSets = nullptr;
constexpr uint32_t kWorldHiddenName = 0x31bb6fafu;  // CBuilding::InitInstance skips this child (&UNK_31bb6faf)

scene::Mat4 Identity() { return scene::Mat4(); }
}  // namespace

void SetAnimationSets(const std::vector<scene::AnimationSet>* sets) {
    gSets = sets;
    SetSoldierTablesDirty();
    SetHeadTablesDirty();
}

void ForgetAnimationSets(const std::vector<scene::AnimationSet>* sets) {
    if (gSets == sets) SetAnimationSets(nullptr);
}

const scene::AnimationSet* GetAnimationSet(uint32_t id) {
    if (!gSets) return nullptr;
    for (const scene::AnimationSet& s : *gSets)
        if (s.id == id) return &s;
    return nullptr;
}

// ---- CBuilding (C:/FSW/FSW/Objects/Buildings/Building.cpp)
void CBuilding::InitInstance(ZeroWorld& w, const LevelWorld& r, const std::vector<uint8_t>& cells) {
    if (node < 0) node = w.NewObject();
    w.LoadMesh(node, r.meshCrc, false);
    if (!cells.empty()) CAICellmap::Get()->Load(cells.data(), cells.size());
    else if (const MemFileEntry* f = ZeroFile::FindMemFile("level.cell")) CAICellmap::Get()->Load(f->data, f->size);
    // (CSoundMap::Load("level.smp"): sound task)
    CSceneManager* sm = CSceneManager::Get();
    for (int c = w.NodeAt(node).child; c >= 0; c = w.NodeAt(c).sibling) {
        if (w.NodeAt(c).nameCrc == kWorldHiddenName) continue;
        sm->MarkLOD(c);  // the world's chain: CLODObjects (WldHeader+0xb4 table)
        sm->AddSceneObject(w, c, 2);
    }
    sm->CollectDetail(w, node);
    w.NodeAt(node).nameCrc = r.meshCrc;
    sm->SetWorldRoot(node);
    CHavokManager::Get()->CreateHKFromObject(w, node, r.meshCrc);  // (this, +4, true, -1, 0, true)
    // every CGameObject below (GetFirst / GetNext: depth first) whose name's last part starts with "prp_": its
    // SetupBreakable(the mesh, -1, -1), then the scene manager's breakable list (+0 count, +4 / +8; DestroyObjects 0x1a3900
    // and GetHitObject's objects: CHavokManager::AddShapeObjectToLut maps a shape to the topmost such object or CProp)
    parts.clear();
    std::vector<int> stack{w.NodeAt(node).child};
    while (!stack.empty()) {
        const int c = stack.back();
        stack.pop_back();
        if (c < 0) continue;
        stack.push_back(w.NodeAt(c).sibling);
        stack.push_back(w.NodeAt(c).child);
        if (!w.NodeAt(c).objectTable) continue;
        const char* name = InvertCRC(w.NodeAt(c).nameCrc);
        const char* leaf = name ? std::strrchr(name, '|') : nullptr;
        if (!leaf || std::strlen(leaf) <= 4) continue;
        bool prp = true;
        for (int k = 0; k < 4 && prp; ++k) prp = std::tolower(static_cast<unsigned char>(leaf[1 + k])) == "prp_"[k];
        if (!prp) continue;
        auto part = std::make_unique<CProp>();
        part->InitBuildingPart(w, c);
        // dev only: FSW_DEV_WINDOWS=1 logs each part (health, the world position)
        static const bool trace = [] { const char* e = fsw::DevSwitch("FSW_DEV_WINDOWS"); return e && *e == '1'; }();
        if (trace) {
            const scene::Vec3 at = w.World(c).Translation();
            MMI::BootLog("CBuilding part %d %s health %d / %d at %.3f %.3f %.3f", c, name, part->health,
                         part->maxHealth, double(at.x), double(at.y), double(at.z));
        }
        CPropManager::Get()->AddBreakable(*part);
        parts.push_back(std::move(part));
    }
    MMI::BootLog("CBuilding: %zu \"|prp_\" objects", parts.size());
}

// ---- CProp (C:/FSW/FSW/Objects/Props/CProp.cpp)
void CProp::InitInstance(ZeroWorld& w, const LevelProp& r, bool clone) {
    world = &w;
    if (node < 0) node = w.NewObject();
    w.LoadMesh(node, r.meshCrc, clone);
    char name[160];
    const char* base = InvertCRC(r.nameCrc);
    std::snprintf(name, sizeof name, "%s_inst", base ? base : "");
    w.NodeAt(node).nameCrc = CalcStrCRC(name);
    const int first = w.NodeAt(node).child;
    if (first >= 0) w.SetLocal(first, Identity());
    w.SetLocal(node, r.matrix);
    CSceneManager::Get()->AddSceneObject(w, node, 6);
    value = r.value;
    // the AI's dynamic cell (CAICellmap::CreateDynamicCell from the prototype at WLDProp+0x48, at the record's
    // matrix); CProp::Setup 0x134ef0 then keeps it (+0xcc; the cell's +0x7c = the prop when it has a Havok body)
    if (r.cellPrototype >= 0) {
        CAICellmap* cm = CAICellmap::Get();
        aiCell = cm->CreateDynamicCell(InvertCRC(r.nameCrc), cm->Prototype(r.cellPrototype), r.matrix);
    }
    // CHavokManager::CreateHKFromObject(this, +0x44, true, the Havok group (WLDProp +0x59: a new one, else -1), 0, true)
    auto* physics = CHavokManager::Get();
    const size_t bodiesBefore = physics->Bodies().size();
    physics->CreateHKFromObject(w, node, r.meshCrc, r.ownGroup ? int(physics->NewCollisionGroup()) : -1);
    if (physics->Bodies().size() > bodiesBefore) firstBody = int(bodiesBefore);
    CPropManager::Get()->AddGenericProp(*this);
    if (r.hasActor) CAIManager::Get()->RegisterPropActor();
    // SetDegradable 0x306cb8 and SetupBreakable 0x3068d0. Preserve the
    // single-precision percentage factor through integer truncation.
    const float maximum = CPropManager::Get()->GetHealthModifier(r.meshCrc);
    maxHealth = r.degradable ? int(maximum) : 100;
    health = r.degradable && std::isfinite(r.healthPercent)
        ? int(double(std::clamp(r.healthPercent, 0.0f, 100.0f)) * 0.01f * maximum) : -1;
    initialHealth = health;
    initialPose = w.NodeAt(node).local;
    initiallyHidden = (w.NodeAt(node).flags & 2) != 0;
    removeCellOnBreak = r.removeCellOnBreak;
    if (aiCell && health >= 0) aiCell->prop = this;
    // Setup 0x134ef0: the cell's last placement and the previous position start at the prop's matrix
    const auto& placed = w.World(node);
    cellPos = lastPos = placed.Translation();
    cellAxis = {placed.m[0][0], 0, placed.m[0][2]};
    UpdateDamage(node, health < 0 ? maxHealth : health, maxHealth, 0, {});
    SetupWindows(w);
    CPropManager::Get()->AddBreakable(*this);  // (the scene manager's list, after SetupBreakable)
}

// SetupBreakable's CallSetupBreakable reaches every CWindows below the prop (CGameObject or not in between); each
// keeps the pak's health (CWindows::SetupBreakable does not take the prop's)
void CProp::SetupWindows(ZeroWorld& w) {
    windows.clear();
    std::vector<int> stack{w.NodeAt(node).child};
    while (!stack.empty()) {
        const int c = stack.back();
        stack.pop_back();
        if (c < 0) continue;
        stack.push_back(w.NodeAt(c).sibling);
        if (w.NodeAt(c).objectTable == 3) {
            auto win = std::make_unique<CWindows>();
            win->health = w.NodeAt(c).health;
            win->maxHealth = w.NodeAt(c).maxHealth;
            win->SetupBreakable(w, c);
            windows.push_back(std::move(win));
        } else {
            stack.push_back(w.NodeAt(c).child);
        }
    }
}

// CBuilding::InitInstance 0x13b4a0's SetupBreakable(the world's mesh, -1, -1) (vtable 0xbc, CGameObject::SetupBreakable
// 0x3068d0) of a "|prp_" CGameObject below the world object: the pak's health (+0x90 / +0x92) stays, no
// CallSetupBreakable below it (its sections keep their own health; its CWindows keep no panes: PCSX2 Chapter1_2
// ch2intro / east2, the five RepairYard CWindows have none), only its own "_lod" / "p_exploded" visibility
void CProp::InitBuildingPart(ZeroWorld& w, int n) {
    world = &w;
    node = n;
    const scene::Node& nd = w.NodeAt(n);
    health = initialHealth = nd.health;
    maxHealth = nd.maxHealth;
    initialPose = prevLocal = nd.local;
    initiallyHidden = (nd.flags & 2) != 0;
    pakSections = true;
    UpdateDamage(node, health, maxHealth, 0, {});
}

// CAICellmap::UpdateStaticProps 0x282198 on a building part named by a StaticPropDescriptor: SetDegradable(+0x14)
// (the pak's maximum, or -1), then SetupBreakable(0, +8 * 0.01 * the health modifier, the modifier) (vtable 0xbc,
// 0x3068d0: halved for a "p_left" / "p_right" / "p_front" / "p_back" name; an indestructible -1 stays -1), whose
// CallSetupBreakable now reaches the sections and the CWindows below (as for CProp::InitInstance); a degradable
// part's dynamic cell keeps it (+0x7c: its cover zones' object)
void CProp::SetupStaticProp(ZeroWorld& w, const LevelStaticProp& s, CAIDynamicCell* cell) {
    const char* full = InvertCRC(w.NodeAt(node).nameCrc);
    const std::string name = full ? full : "";
    // the health modifier's mesh: the text after "|prp_" (not at the start), else after the first '|'
    std::string mesh = name;
    if (const size_t p = name.find("|prp_"); p != std::string::npos && p > 0) mesh = name.substr(p + 5);
    else if (const size_t b = name.find('|'); b != std::string::npos) mesh = name.substr(b + 1);
    const float modifier = CPropManager::Get()->GetHealthModifier(CalcLowerCRC(mesh.c_str()));
    health = s.degradable ? int(w.NodeAt(node).maxHealth) : -1;  // SetDegradable 0x306cb8
    int hp = int(double(s.healthPercent) * 0.01f * modifier), maximum = int(modifier);
    auto endsOn = [&](const char* tail) {
        const size_t n = std::strlen(tail);
        return name.size() >= n && name.compare(name.size() - n, n, tail) == 0;
    };
    if (endsOn("p_left") || endsOn("p_right") || endsOn("p_front") || endsOn("p_back")) {
        hp /= 2;
        maximum /= 2;
    }
    if (hp >= 0 && health >= 0) {
        health = hp;
        maxHealth = maximum;
    }
    initialHealth = health;
    // (+0x17 sets +0xa0 bit 4, but TakeHitInternal 0x305e10 removes the cell (+0xcc) only for a CProp: a building
    // part's cell stays when it breaks)
    removeCellOnBreak = false;
    if (cell && s.degradable) {
        aiCell = cell;
        cell->prop = this;
    }
    // dev only: FSW_DEV_WINDOWS=1 logs each static prop's part
    static const bool trace = [] { const char* e = fsw::DevSwitch("FSW_DEV_WINDOWS"); return e && *e == '1'; }();
    if (trace)
        MMI::BootLog("static prop %d %s %.1f%% degradable %d: health %d / %d", node, name.c_str(),
                     double(s.healthPercent), int(s.degradable), health, maxHealth);
    pakSections = false;
    sectionHealth.clear();
    UpdateDamage(node, health < 0 ? maxHealth : health, maxHealth, 0, {});
    SetupWindows(w);
}

void CBuilding::Update(float dt) {
    for (auto& p : parts) p->Update(dt);  // (the released pieces: the original's Havok world steps them)
}

// CProp::LoadSave 0x134f90. Restore cover and the damage tree without
// emitting a hit, releasing debris or playing a destruction effect.
void CProp::RestoreProp(const scene::Mat4& pose, bool hidden, int hp) {
    world->SetLocal(node, pose);
    prevLocal = pose;
    auto& flags = world->NodeAt(node).flags;
    flags = hidden ? flags | 2u : flags & ~2u;
    if (aiCell) {
        aiCell->ClearFootprint();
        aiCell->SetMatrix(world->World(node));  // (a building part's pose is relative to its parent)
        aiCell->CalcFootprint();
    }
    if (hp == health) return;
    health = hp;
    UpdateCoverHealth();
    UpdateDamage(node, health, maxHealth, 0, {});
}

// TakeHitInternal 0x305e10. Negative health denotes indestructible cover.
void CProp::TakeHit(int damage, scene::Vec3 point) {
    if (health <= 0 || (world->NodeAt(node).flags & 2)) return;
    // a hit of 0 (a round fired at someone: FireBulletFX) changes no health but still reaches the windows
    if (damage <= 0) {
        UpdateDamage(node, health, maxHealth, damage, point, true);
        return;
    }
    health = std::max(0, health - damage);
    UpdateCoverHealth();
    const size_t before = pieces.size();
    UpdateDamage(node, health, maxHealth, damage, point, true);
    if (pieces.size() != before) {
        if (chassis) chassis->Wake();
        CSceneManager::Get()->SyncScene(*world);
    }
}

void CProp::UpdateCoverHealth() {
    if (aiCell) {
        for (auto* edge : aiCell->edges)
            if (edge->coverZone) edge->coverZone->health = GetHealth();
        if (!health && removeCellOnBreak) {
            // TakeHitInternal 0x305e10: CAIDynamicCell::SetActive(false), which marks the cell dirty: the next
            // CAICellmap::UpdateDirtyCells drops its cover zones and builds none (inactive)
            aiCell->ClearFootprint();
            aiCell->SetActive(false);
            aiCell->prop = nullptr;
            aiCell = nullptr;
            // and the prop's first body takes the destroyed props' filter (+0xcc << 16 | 7): no longer touched by
            // the ragdolls, characters and plain props
            const uint32_t destroyed = CHavokManager::Filter(CHavokManager::kDestroyedGroup, 7);
            if (chassis) chassis->parts.front().filter = destroyed;
            else CHavokManager::Get()->SetBodyFilter(firstBody, destroyed);
        }
    }
}

static const char* PartName(ZeroWorld& world, int node) {
    const char* name = InvertCRC(world.NodeAt(node).nameCrc);
    if (!name) return "";
    const char* leaf = std::strrchr(name, '|');
    return leaf ? leaf + 1 : name;
}

static long PartThreshold(const char* part) {
    const char* suffix = std::strrchr(part, '_');
    return suffix ? std::strtol(suffix + 1, nullptr, 10) : 0;
}

// SetupBreakable 0x3068d0 and TakeHitInternal share the same damage tree.
// The four directional sections take half the parent's initial and maximum
// health. A nonfatal hit leaves at least one point on its selected section.
// `hit`: TakeHitInternal's pass (else SetupBreakable's or a restore's). The windows (CWindows children named
// "p_windows") take only hits: the last of a CGameObject's whose health is gone all of its panes (TakeHitInternal with
// its own GetAbsHealth at its origin), any other the hit as it is.
void CProp::UpdateDamage(int parent, int hp, int maximum, int damage, scene::Vec3 point, bool hit) {
    const int first = world->NodeAt(parent).child;
    if (first < 0 || maximum <= 0) return;
    const char* name = PartName(*world, parent);
    const size_t length = std::strlen(name);
    const bool lod = length >= 4 && CalcLowerCRC(name + length - 4) == CalcLowerCRC("_lod");
    int wreck = -1, visible = first;
    long best = 200;
    for (int c = first; c >= 0; c = world->NodeAt(c).sibling) {
        const char* part = PartName(*world, c);
        if (CalcLowerCRC(part) == CalcLowerCRC("p_exploded")) wreck = c;
        if (lod && std::strrchr(part, '_')) {
            const long value = PartThreshold(part);
            if (value >= (hp * 100 + maximum - 1) / maximum && value < best) {
                best = value;
                visible = c;
            }
        }
    }
    const auto& pose = world->World(parent);
    const auto delta = point - pose.Translation();
    const float x = Dot(delta, pose.Row(0)), z = Dot(delta, pose.Row(2));
    const uint32_t side = CalcLowerCRC(z >= std::fabs(x) ? "p_right" : z <= -std::fabs(x) ? "p_left"
                                        : x > 0 ? "p_front" : "p_back");
    int lastWindows = -1;
    for (int c = first; c >= 0; c = world->NodeAt(c).sibling)
        if (CalcLowerCRC(PartName(*world, c)) == CalcLowerCRC("p_windows")) lastWindows = c;
    const bool gameObject = parent == node || world->NodeAt(parent).objectTable != 0;
    for (int c = first; c >= 0; c = world->NodeAt(c).sibling) {
        const char* part = PartName(*world, c);
        const auto key = CalcLowerCRC(part);
        auto& flags = world->NodeAt(c).flags;
        if (lod) flags = c == visible ? flags & ~2u : flags | 2u;
        if (CWindows* win = WindowsAt(c)) {
            if (!hit) continue;
            if (gameObject && !hp && c == lastWindows)
                win->TakeHitInternal(win->GetAbsHealth(), world->World(c).Translation());
            else
                win->TakeHitInternal(damage, point);
            continue;
        }
        if (!hit && pakSections) {
            // (a building part's SetupBreakable(-1, -1): this level only, the children keep the pak's health)
        } else if (key == CalcLowerCRC("p_havok_inactive")) {
            if (damage) ReleasePieces(c, float(hp) / float(maximum));
        } else if (key == CalcLowerCRC("p_left") || key == CalcLowerCRC("p_right") ||
                   key == CalcLowerCRC("p_front") || key == CalcLowerCRC("p_back")) {
            // a building part's sections start from their own pak health (+0x90 / +0x92)
            const bool fresh = pakSections && !sectionHealth.count(c);
            auto& section = sectionHealth[c];
            if (fresh) section = world->NodeAt(c).health;
            const int sectionMax = pakSections ? int(world->NodeAt(c).maxHealth) : maximum / 2;
            if (!hit) section = hp / 2;
            else if (!hp) section = 0;
            else if (side == key) section = damage ? std::max(1, section - damage) : section;
            else continue;
            UpdateDamage(c, section, sectionMax, damage, point, hit);
        } else if (c != wreck && !(flags & 2)) {
            UpdateDamage(c, hp, maximum, damage, point, hit);
        }
        if (wreck < 0) continue;
        if (c == wreck) flags = hp ? flags | 2u : flags & ~2u;
        else if (!hp && !std::strstr(part, "_shadow") && key != CalcLowerCRC("p_windows")) flags |= 2;
    }
}

// ActivateHKObj 0x305950. An inactive group holds the visible, still
// attached parts. Only a released part gets its own scene entry and body.
void CProp::ReleasePieces(int group, float remaining) {
    auto& physics = *CHavokManager::Get();
    for (int child = world->NodeAt(group).child, next; child >= 0; child = next) {
        next = world->NodeAt(child).sibling;
        if (remaining * 100 > float(PartThreshold(PartName(*world, child)))) continue;
        const int slot = physics.ActivateHKObject(*world, child);
        if (slot < 0) continue;
        Piece piece;
        piece.slot = slot;
        if (!physics.ReleaseBody(slot, piece.solver)) {
            physics.DisableBody(slot);
            continue;
        }
        const auto pose = world->World(child);
        const auto centre = pose.Translation();
        const auto direction = scene::Normalize(centre - world->World(node).Translation());
        piece.point = centre + scene::Vec3{.4f, .2f, -.6f};
        piece.impulse = scene::Vec3{direction.x * 3, direction.y * 8, direction.z * 3} *
                        piece.solver.parts.front().mass;
        world->Detach(child);
        world->SetLocal(child, pose);
        CSceneManager::Get()->AddSceneObject(*world, child, 4);
        piece.solver.Wake();
        pieces.push_back(std::move(piece));
    }
}

void CProp::SetupChassis(const LevelData& data, size_t first, bool pinned) {
    const auto& bodies = CHavokManager::Get()->Bodies();
    if (first == bodies.size()) return;
    // Fixed posts use the same local pivot and reference planes as the
    // chassis hinges, but the moving panel is endpoint A.
    for (size_t i = first; i < bodies.size(); ++i) {
        const auto& body = bodies[i];
        const char* name = InvertCRC(world->NodeAt(body.node).nameCrc);
        if (!name || !std::strstr(name, "spring_") || body.shapes.empty()) continue;
        for (const auto& j : data.hinges) {
            if (j.a.body != size_t(body.descriptor) || data.havokBodies[j.b.body].mass != 0) continue;
            const auto post = std::find_if(bodies.begin() + first, bodies.end(),
                [&](const auto& b) { return size_t(b.descriptor) == j.b.body; });
            if (post == bodies.end()) continue;
            const float mass = data.havokBodies[j.a.body].mass + .133f;
            scene::Vec3 centre, inv;
            if (body.shapes.size() == 1) {
                inv = BodyInverseInertia(data.havokShapes[size_t(body.shapes.front())], mass, &centre);
            } else {
                CRagdoll panel;
                if (!panel.LoadCompound(body, mass, data.havokShapes)) continue;
                centre = panel.parts.front().localCentre;
                inv = panel.parts.front().inverseInertia;
            }
            if (!(inv.x > 0 && inv.y > 0 && inv.z > 0)) continue;
            const auto a = Normalize(j.a.axis);
            const auto radius = Cross(a, centre - j.a.pivot);
            DoorSpring spring;
            spring.inertia = a.x*a.x/inv.x + a.y*a.y/inv.y + a.z*a.z/inv.z + mass * Dot(radius, radius);
            spring.slot = int(i);
            spring.rest = body.matrix;
            spring.pivot = TransformPoint(j.a.pivot, body.matrix);
            spring.axis = Normalize(TransformVector(a, body.matrix));
            const auto p = TransformVector(j.a.plane, body.matrix);
            const auto q = TransformVector(j.b.plane, post->matrix);
            const float angle = scene::det::Atan2(Dot(Cross(q, p), spring.axis),
                Dot(p, q) - Dot(p, spring.axis) * Dot(q, spring.axis));
            spring.minTurn = j.hingeAngle.min - angle;
            spring.maxTurn = j.hingeAngle.max - angle;
            doors.push_back(spring);
            break;
        }
    }
    auto solver = std::make_unique<CRagdoll>();
    if (!solver->LoadChassis(data, bodies, first, chassisSlots)) return;
    if (pinned) solver->SetPinned();
    chassis = std::move(solver);
}

// ForceActivateHierarchy 0x18c578. Existing bodies wake together.
// Only a hierarchy with no registered bodies creates deferred bodies.
void CProp::ForceActivateHierarchy(const LevelData* data) {
    if (!world || node < 0) return;
    auto& physics = *CHavokManager::Get();
    if (chassis) chassis->Wake();
    const auto& bodies = physics.Bodies();
    std::vector<int> slots;
    for (size_t i = 0; i < bodies.size(); ++i) {
        if (!bodies[i].enabled || bodies[i].keyframed) continue;
        for (int part = bodies[i].node; part >= 0; part = world->NodeAt(part).parent) {
            if (part != node) continue;
            slots.push_back(int(i));
            break;
        }
    }
    if (slots.empty()) {
        const auto activate = [&](auto&& self, int part) -> void {
            const int slot = physics.ActivateHKObject(*world, part);
            if (slot >= 0) slots.push_back(slot);
            for (int child = world->NodeAt(part).child; child >= 0; child = world->NodeAt(child).sibling)
                self(self, child);
        };
        activate(activate, node);
        if (data && !slots.empty()) SetupChassis(*data, size_t(slots.front()), false);
    }
    for (int slot : slots) {
        // AddForceDeactivateDoorProp 0x18d120 holds both leaves fixed
        // until ActivateDoorSprings. Their hinge solver owns their poses.
        if (std::any_of(doors.begin(), doors.end(), [slot](const auto& d) { return d.slot == slot; }) ||
            std::find(chassisSlots.begin(), chassisSlots.end(), slot) != chassisSlots.end()) continue;
        const auto found = std::find_if(pieces.begin(), pieces.end(), [slot](const auto& p) { return p.slot == slot; });
        if (found != pieces.end()) {
            found->solver.Wake();
            continue;
        }
        Piece piece;
        piece.slot = slot;
        piece.delay = 0;
        physics.SyncBodyPose(*world, slot);
        if (!physics.ReleaseBody(slot, piece.solver)) continue;
        piece.solver.Wake();
        pieces.push_back(std::move(piece));
    }
}

// ActivateDoorSprings 0x18cc60 requires both leaves and all four markers.
void CProp::ActivateDoorSprings(float strength) {
    const auto& bodies = CHavokManager::Get()->Bodies();
    DoorSpring* pair[2]{};
    for (int i = 0; i < 2; ++i) {
        const int attach = world->Find(node, CalcStrCRC(i ? "spring_02_attach" : "spring_01_attach"));
        const int target = world->Find(node, CalcStrCRC(i ? "spring_02_attachto" : "spring_01_attachto"));
        if (attach < 0 || target < 0) return;
        for (auto& door : doors) {
            if (bodies[size_t(door.slot)].node != world->NodeAt(attach).parent) continue;
            pair[i] = &door;
            door.attachment = world->World(attach).Translation();
            door.target = world->World(target).Translation();
            break;
        }
        if (!pair[i]) return;
    }
    for (auto* door : pair) door->strength = strength;
}

void CVehicle::BindVehicleParts(const char* type) {
    if (!type || node < 0) return;
    std::string name(type);
    std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    wheels.Bind(*world, node, name);
    if (name.find("technical") != std::string::npos) {
        crewBody = world->Find(node, CalcStrCRC("Gun_body"));
        crewLocator = world->Find(node, CalcStrCRC("truck_gunner_locator"));
    }
    // CreateVehicle 0x18b178's classes and their constructors' SetupSounds
    const auto has = [&](const char* part) { return name.find(part) != std::string::npos; };
    if (has("technical")) {  // CFSWTechnicalVehicle 0x143498
        SetupSounds(CalcLowerCRC("vehicles::hummer_accel"), CalcLowerCRC("vehicles::hummer_drives"), "hummer_speed",
                    true);
    } else if (has("tank")) {  // CFSWHavokTank 0x1414d4
        SetupSounds(CalcLowerCRC("vehicles::tank_accel"), CalcLowerCRC("vehicles::tank_drives"), "tank_speed", true);
    } else if (has("truck")) {
        if (has("flatbed") || has("m923")) {  // CFSWHavokTruck 0x1476f4: every other truck the second engine,
            // starting from the system clock's parity (gp-0x5720 / gp-0x571c)
            static bool seeded = false;
            static uint32_t second = 0;
            if (!seeded) second = ZeroTime::GetSysClock() & 1u;
            seeded = true;
            second ^= 1u;
            if (second == 0)
                SetupSounds(CalcLowerCRC("vehicles::truck_accel"), CalcLowerCRC("vehicles::truck2_drives"),
                            "truck2_speed", true);
            else
                SetupSounds(CalcLowerCRC("vehicles::truck_accel"), CalcLowerCRC("vehicles::truck_drives"),
                            "truck_speed", true);
        }
    } else if (has("train")) {  // CFSWHavokTrain 0x145540
        SetupSounds(CalcLowerCRC("vehicles::train_accel"), CalcLowerCRC("vehicles::train_rolls"), "train_speed", false);
    }
}

// CFSWTechnicalVehicle::Update 0x143868. The actor can enter the scene
// after the vehicle. Only the variant with both attachments claims it.
void CVehicle::UpdateCrew() {
    if (crewLocator < 0 || crewBody < 0) return;
    if (!crew) {
        for (auto* actor : CAIManager::Get()->AllSoldiers()) {
            if (actor->name != CalcStrCRC("truck_dude") || !actor->human) continue;
            crew = actor;
            crew->flags98 |= 1u << 19;  // CVehicle::SetGunner 0x125348
            crew->human->groundSnap = false;
            crew->human->SetIdlePosture(IDLE_GNR);
            world->NodeAt(crewBody).flags |= 2;
            break;
        }
        if (!crew) return;
    }
    auto& human = *crew->human;
    if (human.bodyState < 4) {
        const auto locator = world->World(crewLocator);
        human.SetInitialPosition(*world, locator.Translation());
        human.curAngle = Zero_atan2(locator.m[2][0], locator.m[2][2]);
    } else {
        const int mesh = world->Find(human.node, CalcStrCRC("crewserve"));
        if (mesh >= 0) world->NodeAt(mesh).flags |= 2;
    }
}

void CVehicle::SetupSuspension(float chassisMass) {
    suspension = wheels.SuspensionWheels();
    if (!vehicleBody || suspension.size() != 4) return;
    float x = 0, z = 0;
    for (const auto& wheel : suspension) {
        x += wheel.rest.x * .25f;
        z += wheel.rest.z * .25f;
    }
    // RaycastVehicle::reinitializeInternal 0x3bcfc0 with every class's hkRaycastVehicleBP (setupBlueprint, e.g.
    // CFSWHavokTruckSetup 0x148ed8): the friction inertia +0x150 = (+0x34 0.25 / +0x48 0.4, +0x3c 0.35 / +0x44 1,
    // +0x38 0.5 / +0x4c 1) / mass about the chassis' forward, up and side axes; the friction description from the
    // axles' last wheels (hardpoint + direction (0, -1, 0) x length), the body's centre of mass at that time (its
    // origin: the class constructor moves it to the wheels' mean afterwards), the world inverse friction inertia at
    // the creation pose, the wheels' radius x mass per axle and the friction equalizer +0x30 0.5. PAL RAM (MOUT1's
    // truck, RaycastVehicle +0x3c): wheel distance 4.62272, side mass ratios 1.86183 / 0.979899.
    frictionInertia = scene::Vec3{.25f / .4f, .35f, .5f} * (1 / chassisMass);
    vehiclekit::FrictionCinfo cinfo;
    cinfo.side = {0, 0, 1};
    cinfo.forward = {1, 0, 0};
    cinfo.up = {0, 1, 0};
    cinfo.inverseInertia = vehiclekit::Mat3::Rotated(vehicleBody->motion.front().world, frictionInertia);
    cinfo.chassisMassInv = 1 / chassisMass;
    cinfo.frictionEqualizer = .5f;
    for (const auto& wheel : suspension) {
        cinfo.wheelPosition[wheel.axle] = wheel.hardpoint - scene::Vec3{0, wheel.length, 0};
        cinfo.wheelRadius[wheel.axle] = wheel.radius;
        cinfo.wheelInertia[wheel.axle] += wheel.radius * wheel.mass;
    }
    vehiclekit::InitValues(cinfo, friction);
    if (fsw::DevSwitch("FSW_DEV_SUSPENSION"))
        MMI::BootLog("vehicle friction %08x distance %.5f ratio %.6g %.6g start %.6g %.6g step %.6g %.6g sum %.6g %.6g",
                     world->NodeAt(node).nameCrc, friction.wheelDistance, friction.axle[0].wheelChassisMassRatio,
                     friction.axle[1].wheelChassisMassRatio, friction.axle[0].xStart, friction.axle[1].xStart,
                     friction.axle[0].xStep, friction.axle[1].xStep, friction.axle[0].wheelDownForceSumFactor,
                     friction.axle[1].wheelDownForceSumFactor);
    // every class's hkRaycastVehicleBP: unit inertia roll 0.4 (the chassis' forward axis x, hkDefaultChassisBP
    // type 1), yaw and pitch 1
    vehicleBody->SetChassis(chassisMass, {.4f, 1, 1}, x, z);
}

// PerMissionInit calls CHavokManager::InitLoaded 0x18a210, a single 1/60 s world step before
// gameplay. The suspension runs and the island clocks advance, but this is not a driver update.
// UpdateVisual will copy the chassis to the scene on the next update.
void CVehicle::InitLoaded() {
    if (!world || node < 0 || !vehicleBody || vehicleBody->motion.empty() || keyframeWhenPinned ||
        StreamPlaying() || world->NodeAt(node).parent >= 0) return;
    auto& physics = *CHavokManager::Get();
    bodyPose = world->World(node);
    vehicleBody->Repin(bodyPose);
    repin = false;
    physics.SetSolverOwned(physicsBody, true);
    constexpr float step = 1.f / 60;
    const float input = brakeInput;
    brakeInput = 0;  // the driver's first pedal input comes from CVehicle::Update
    SuspensionStep(step);
    brakeInput = input;
    vehicleBody->Step(physics, step);
    physics.MoveKeyframedBody(physicsBody, vehicleBody->motion.front().world, step, !(world->NodeAt(node).flags & 2));
}

void CVehicle::SuspensionStep(float dt) {
    if (!vehicleBody || vehicleBody->motion.empty() || suspension.size() != 4 || !(dt > 0)) return;
    if (vehicleBody->Sleeping()) return;  // a deactivated island runs no action
    const auto& physics = *CHavokManager::Get();
    auto& m = vehicleBody->motion.front();
    const auto& part = vehicleBody->parts.front();
    const float invDt = 1 / dt;
    // doSimulationStep's external controller first: AngularVelocityDamper::applyExternalController 0x3bce08 with
    // every class's hkAngularVelocityDamperBP (normal spin damping 1, collision spin damping 0 over a spin of 4
    // rad/s): the factors the constructor 0x3bced0 takes as exp(-damping x 0.016)
    if (scene::Dot(m.angular, m.angular) <= 4.f * 4.f) m.angular = m.angular * 0.984127343f /* exp(-0.016) */;
    const scene::Mat4 pose = m.world;
    const scene::Vec3 centre = scene::TransformPoint(part.localCentre, pose);
    const scene::Vec3 down = scene::TransformVector({0, -1, 0}, pose);  // hkDefaultSuspensionBP's directions
    const scene::Vec3 forward = scene::TransformVector({1, 0, 0}, pose);  // the chassis BP's axes
    const scene::Vec3 up = scene::TransformVector({0, 1, 0}, pose);
    const scene::Vec3 spinAxis = scene::TransformVector({0, 0, 1}, pose);  // the wheels' axis (no steering here)
    // RaycastVehicle::updateBodiesInfo 0x3bd738: each wheel's ray from the hardpoint along the suspension, its length
    // plus the wheel's radius, through the phantom (the world but the chassis itself); without a hit the contact is
    // the ray's end, its normal against the suspension, no surface friction
    struct WheelInfo { scene::Vec3 hardpoint, contact, normal; float surface = 0, force = 0; };
    WheelInfo info[4];
    // All four queries see the same chassis pose and collision world.
    // Publish contacts in wheel order before accumulating the forces. If
    // the previous view still owns lane 1, split evenly with lane 2.
    struct Contact { CHavokManager::RayHit hit; bool found; };
    Contact contacts[4];
    const unsigned lanes = std::min(3u, render::threadCount());
    render::parallel(lanes, [&](unsigned lane) {
        const unsigned first = 4 * lane / lanes, endWheel = 4 * (lane + 1) / lanes;
        for (unsigned i = first; i < endWheel; ++i) {
            const auto& wheel = suspension[i];
            const auto start = scene::TransformPoint(wheel.hardpoint, pose);
            info[i].hardpoint = start;
            const auto end = start + down * (wheel.length + wheel.radius);
            contacts[i].found = physics.CastWorld(start, end, &contacts[i].hit, physicsBody);
        }
    });
    for (size_t i = 0; i < 4; ++i) {
        const auto& wheel = suspension[i];
        auto& w = info[i];
        const float reach = wheel.length + wheel.radius;
        const auto& hit = contacts[i].hit;
        if (!contacts[i].found) {
            w.contact = w.hardpoint + down * reach;
            w.normal = down * -1;
            continue;
        }
        w.normal = scene::Normalize(hit.normal);
        w.contact = w.hardpoint + down * (hit.fraction * reach);
        w.surface = physics.Friction(hit);  // +0x88: the collidable's material friction
        const float current = hit.fraction * reach - wheel.radius;
        const float along = scene::Dot(w.normal, down);
        float clippedInverse = 10, closing = 0;
        if (along < -.1f) {
            clippedInverse = -1 / along;
            closing = scene::Dot(w.normal, m.linear + scene::Cross(m.angular, w.contact - centre)) * clippedInverse;
        }
        // DefaultSuspension::updateComponent 0x3bed90 (strength 10, compression and relaxation damping 1 for every
        // class, buildVehicle's override of the blueprints): (strength (length - current) clipped - damping
        // closing) x the chassis mass
        w.force = (10 * (wheel.length - current) * clippedInverse - 1 * closing) * part.mass;
        if (fsw::DevSwitch("FSW_DEV_SUSPENSION"))
            MMI::BootLog("suspension %08x hp %.4f %.4f %.4f r %.4f len %.3f cur %.4f n %.4f %.4f %.4f inv %.4f vel %.4f"
                         " f %.1f",
                         world->NodeAt(node).nameCrc, w.hardpoint.x, w.hardpoint.y, w.hardpoint.z, wheel.radius,
                         wheel.length, current, w.normal.x, w.normal.y, w.normal.z, clippedInverse, closing, w.force);
    }
    // updateBodiesInfo's end: a wheel the brake does not block spins at (the chassis' forward speed + its axle's skid
    // velocity) / radius
    const float speed = scene::Dot(m.linear, forward);
    for (size_t i = 0; i < 4; ++i)
        wheelSpin[i] = wheelBlocked[i] ? 0.f : (speed + wheelSkid[i]) / suspension[i].radius;
    // HavokVehicle::applyVehicle 0x3bfef8 runs all the components through +0x2c before
    // RaycastVehicle::doSimulationStep 0x3bde98 consumes the resulting forces.
    // the components: DefaultBrake::updateComponent 0x3bc2a0 (the torque that stops the wheel's spin in one step,
    // within the maximum torque x the brake input; no hand brake; a brake over the blocking pedal blocks the wheels
    // only after the minimum time), DefaultAerodynamics::updateComponent 0x4daf18 (hkDefaultAerodynamicsBP: air density
    // 1.3, frontal area 1, drag 0.7, lift -0.3 on the forward speed, extra gravity (0, -5, 0) x the mass). The
    // engine and transmission are not ported (no vehicle drives on its own physics in the port: streams key-frame
    // them, a parked one has no accelerator; PAL's idle transmission torque on the parked truck is 4.5e-7 N m).
    constexpr float kMinPedalForBlock = .9f, kMinTimeToBlock = 2.4e7f;
    bool block = false;
    for (size_t i = 0; i < 4; ++i) {
        const auto& wheel = suspension[i];
        wheelBlocked[i] = false;
        if (kMinPedalForBlock < brakeInput) block = true;
        const float stop = -(wheelSpin[i] * wheel.radius) * wheel.mass * invDt * wheel.radius;
        const float most = wheel.maxBrakeTorque * brakeInput;
        brakeTorque[i] = most < std::fabs(stop) ? (stop <= 0 ? -most : most) : stop;
    }
    if (!block) {
        blockTimer = kMinTimeToBlock;
    } else if (blockTimer <= 0) {
        for (auto& b : wheelBlocked) b = true;
    } else {
        blockTimer -= dt;
    }
    {
        const float v = speed;
        const float lift = 1.3f * .5f * -.3f * 1 * v * v;
        const float drag = 1.3f * -.5f * .7f * 1 * std::fabs(v) * v;
        const auto aeroForce = forward * drag + up * lift + scene::Vec3{0, -5, 0} * part.mass;
        m.linear = m.linear + aeroForce * (dt / part.mass);
    }
    // each wheel's suspension impulse at its hardpoint along the contact normal, then the axles' friction inputs
    vehiclekit::AxleParams axles[2];
    for (size_t i = 0; i < 4; ++i) {
        const auto& wheel = suspension[i];
        const auto& w = info[i];
        vehicleBody->ApplyActionImpulse(0, w.hardpoint, w.normal * (w.force * dt));
        auto& a = axles[wheel.axle];
        const scene::Vec3 rolling = scene::Normalize(scene::Cross(w.normal, spinAxis));
        a.contactPoint = a.contactPoint + w.contact * .5f;
        a.constraintNormal = a.constraintNormal + scene::Cross(rolling, w.normal);
        a.forwardDir = a.forwardDir + rolling;
        a.frictionCoefficient += .5f * wheel.friction * w.surface;
        a.viscosityFrictionCoefficient += .5f * wheel.viscosity;
        a.wheelDownForce += w.force;
        a.forwardForce += brakeTorque[i] / wheel.radius;
        a.wheelFixed = a.wheelFixed || wheelBlocked[i];
    }
    for (auto& a : axles) {
        a.constraintNormal = scene::Normalize(a.constraintNormal);
        a.forwardDir = scene::Normalize(a.forwardDir);
    }
    // hkVehicleFrictionApplyVehicleFriction 0x3c1f30 on the chassis' velocities (its inverse inertia the friction
    // inertia +0x150 in world space), then setLinearVelocity / setAngularVelocity
    vehiclekit::Chassis chassis;
    chassis.linear = m.linear;
    chassis.angular = m.angular;
    chassis.massCentre = scene::TransformPoint(part.localCentre, m.world);
    chassis.inverseMass = 1 / part.mass;
    chassis.inverseInertia = vehiclekit::Mat3::Rotated(m.world, frictionInertia);
    vehiclekit::ApplyVehicleFriction(dt, invDt, friction, axles, chassis, axleStatus);
    m.linear = chassis.linear;
    m.angular = chassis.angular;
    // VehicleAction::applyAction 0x140200, +0x2c. With no throttle and a full brake,
    // stop horizontal drift below the parked threshold (1 km/h). The pin solves after this.
    if (brakeInput == 1 && 3.6f * std::sqrt(m.linear.x * m.linear.x + m.linear.z * m.linear.z) <= 1)
        m.linear.x = m.linear.z = 0;
    for (size_t i = 0; i < 4; ++i) wheelSkid[i] = axleStatus[suspension[i].axle].skidVelocity;
}

// UnPin 0x187600 with the keyframe flag restores dynamic motion. A linear impulse acts at the mass centre.
void CVehicle::ReleaseBrakes(scene::Vec3 impulse) {
    if (!vehicleBody || !world || node < 0) return;
    auto& body = *vehicleBody;
    if (body.motion.empty()) body.motion.push_back({world->World(node), {}, {}});
    if (repin) body.Repin(world->World(node));
    bodyPose = body.motion.front().world;
    repin = false;
    body.UnPin();
    body.Wake();
    body.motion.front().linear = body.motion.front().linear + impulse * (1.f / body.parts.front().mass);
    brakesReleased = true;
    brakeInput = 0;
}

void CVehicle::RestoreChassis(bool released) {
    if (!world || node < 0) return;
    auto& physics = *CHavokManager::Get();
    if (bodyDescriptor >= 0) {
        const int slot = physics.RecreateHKFromDescIndex(*world, node, bodyDescriptor);
        if (slot < 0) return;
        physicsBody = slot;
        physics.MakeKeyframed(slot, CHavokManager::Filter(CHavokManager::kVehicleGroup, 5));
    }
    if (physicsBody < 0) return;
    const auto& pose = world->World(node);
    physics.MoveKeyframedBody(physicsBody, pose, 0, !(world->NodeAt(node).flags & 2));
    if (!vehicleBody) return;
    auto& body = *vehicleBody;
    if (body.motion.empty()) body.motion.push_back({pose, {}, {}});
    body.Repin(pose);
    bodyPose = pose;
    repin = false;
    if (released) ReleaseBrakes({});
    else ReturnBrakes();
    if (StreamPlaying() || world->NodeAt(node).parent >= 0) {
        body.Deactivate();
        repin = true;
    }
    physics.SetSolverOwned(physicsBody, !body.motion.empty());
    if (fsw::DevSwitch("FSW_DEV_SUSPENSION"))
        MMI::BootLog("restore chassis %08x descriptor %d shapes %zu mass %.1f friction %.2f restitution %.2f",
                     world->NodeAt(node).nameCrc, bodyDescriptor, physics.Bodies()[size_t(physicsBody)].shapes.size(),
                     body.parts.front().mass, body.parts.front().friction, body.parts.front().restitution);
}

void CVehicle::ReturnBrakes() {
    brakesReleased = false;
    brakeInput = 1;
    if (!vehicleBody || vehicleBody->motion.empty()) return;
    vehicleBody->SetPinned();
    // SetPinned 0x187068 leaves the world collision proxy at this pose. Keep the chassis properties for UnPin.
    if (keyframeWhenPinned) vehicleBody->Deactivate();
}

void CVehicle::Update(float dt) {
    FSW_VITA_PART(Vehicles);
    const auto previous = world && node >= 0 ? world->World(node) : scene::Mat4{};
    // Update 0x13d1e8 sets the last steering sample before advancing playback.
    const float angle = steering;
    UpdatePlayback(dt);
    if (world && node >= 0 && physicsBody >= 0) {
        // the chassis body follows the stream (applyHardKeyFrame's velocities: the frame's displacement); without a
        // stream the pinned dynamic body (vehicleBody) moves the vehicle, hidden or not (the training lessons only
        // hide L5_Armor_00: its body keeps settling on its suspension); a hidden vehicle's body takes no contacts
        auto& physics = *CHavokManager::Get();
        const bool hidden = world->NodeAt(node).flags & 2;
        const bool pinnedDynamic = vehicleBody && (!keyframeWhenPinned || brakesReleased) &&
                                   !StreamPlaying() && world->NodeAt(node).parent < 0;
        if (pinnedDynamic) {
            // something else placed the vehicle (a script, a checkpoint): the body is pinned again there
            const auto& now = world->World(node);
            if (!repin) {
                const auto moved = now.Translation() - bodyPose.Translation();
                const auto turned = now.Row(0) - bodyPose.Row(0);
                if (scene::Dot(moved, moved) > 1e-8f || scene::Dot(turned, turned) > 1e-8f)
                    repin = true;
            }
            if (repin) {
                if (vehicleBody->motion.empty()) vehicleBody->motion.push_back({now, {}, {}});
                vehicleBody->Repin(now);
            }
            repin = false;
            // CFSWRaycastVehicle::Update 0x13d1e8: forceActivate while the brake is off or the wheels steer, and
            // for the first 60 updates; CVehicle::Update 0x1273c0's states 0 and 1 hold the brake at 1 (the port's
            // parked vehicles)
            if (brakeInput < .01f || std::fabs(steeringInput) > .01f || vehicleUpdates <= 0x3b) vehicleBody->Wake();
            ++vehicleUpdates;
            for (int i = 0, n = CRagdoll::Steps(); i < n; ++i) {
                const float step = CRagdoll::StepTime(dt);
                FSW_VITA_TICK(Suspension, SuspensionStep(step));
                FSW_VITA_TICK(Chassis, vehicleBody->Step(physics, step));
                // dev only: FSW_DEV_SUSPENSION=1 logs each step's wheels and the body's height and tilt
                if (fsw::DevSwitch("FSW_DEV_SUSPENSION"))
                    MMI::BootLog("vehicle body %08x y %.6f r0y %.6f r1y %.6f%s axles %.4g %.4g %.4g %.4g | %.4g %.4g"
                                 " %.4g %.4g spin %.4g brake %.4g",
                                 world->NodeAt(node).nameCrc, vehicleBody->motion.front().world.m[3][1],
                                 vehicleBody->motion.front().world.m[0][1], vehicleBody->motion.front().world.m[1][1],
                                 vehicleBody->Sleeping() ? " asleep" : "", axleStatus[0].skidVelocity,
                                 axleStatus[0].slip, axleStatus[0].sideForce, axleStatus[0].delayedForwardImpulse,
                                 axleStatus[1].skidVelocity, axleStatus[1].slip, axleStatus[1].sideForce,
                                 axleStatus[1].delayedForwardImpulse, wheelSpin[0], brakeTorque[0]);
            }
            bodyPose = vehicleBody->motion.front().world;
            world->SetLocal(node, bodyPose);
        } else {
            // Playback leaves just the keyframed proxy. A solver no longer stepped must leave its island.
            if (vehicleBody && !vehicleBody->motion.empty()) vehicleBody->Deactivate();
            repin = true;
        }
        physics.SetSolverOwned(physicsBody, pinnedDynamic);
        physics.MoveKeyframedBody(physicsBody, world->World(node), StreamPlaying() || pinnedDynamic ? dt : 0.f,
                                  !hidden);
        CRagdoll::WakeNearKeyframed(physics, physicsBody, dt);
    }
    if (world && node >= 0 && dt > 0) {
        wheels.Update(*world, node, previous, angle, dt);
        // CFSWRaycastVehicle::Update 0x13d1e8: UpdateSound after the stream, with the body's linear velocity (the
        // port's stream moves the vehicle directly: its displacement over the frame)
        UpdateSound((world->World(node).Translation() - previous.Translation()) * (1.0f / dt), dt);
    }
    UpdateCrew();
    // CVehicle::Update 0x1273c0 runs CProp::Update 0x135240 only while the vehicle's AI actor is active (+0x128's
    // +0x64 bit 1: cleared by DeActivate 0x126ff0 and CVehicleBlowUp). Its cell part sees the vehicle's Havok object
    // (+0xf4, set by InitInstance 0x124e68): a vehicle the stream moves (key-framed, not pinned) faster than 0.2 m/s
    // turns its cell off and hands it to the AI manager's moving cells; once the stream stops (Stop 0x13f118 pins
    // the body) the cell goes active again at the new matrix. Then UpdateDoors swings the doors the clips open.
    if (world && node >= 0 && dt > 0 && (actorFlags & 2)) {
        if (aiCell) {
            if (world->NodeAt(node).flags & 2) aiCell->SetActive(false);  // ZeroObject +0x18 bit 33 (hidden)
            else if (physicsBody >= 0) PlaceAICell(dt, !StreamPlaying() && !brakesReleased, false);
        }
        UpdateDoors(dt);
        lastPos = world->World(node).Translation();
    }
}

void CProp::AddDoorSwing(const scene::Vec3& axis, float speed, float angle, uint32_t nodeCrc) {
    if (!world || node < 0) return;
    const int door = world->Find(node, nodeCrc);
    if (door < 0) return;
    // the time divides by the whole part of the speed
    const int whole = std::abs(int(speed));
    swings.push_back({door, angle / float(whole), axis, speed});
}

void CProp::UpdateDoors(float dt) {
    std::erase_if(swings, [&](DoorSwing& d) {
        const bool more = dt < d.time;
        float sine, cosine;
        MMI::Vu0SinCos((more ? dt : d.time) * d.rate * 0.5f, &sine, &cosine);
        const scene::Quat q{d.axis.x * sine, d.axis.y * sine, d.axis.z * sine, cosine};
        world->SetLocal(d.node, scene::Mul(scene::PoseMatrix(q, {}), world->NodeAt(d.node).local));
        if (more) d.time -= dt;
        return !more;
    });
}

void CProp::Update(float dt) {
    if (dt <= 0) return;
    UpdateDoors(dt);
    auto& physics = *CHavokManager::Get();
    for (auto& door : doors) {
        if (door.strength <= 0) continue;
        const int panel = physics.Bodies()[size_t(door.slot)].node;
        const int parent = world->NodeAt(panel).parent;
        scene::Mat4 inverse;
        if (parent < 0 || !scene::Inverse(world->World(parent), &inverse)) continue;
        world->SetLocal(panel, scene::Mul(door.Step(dt), inverse));
        physics.SyncBodyPose(*world, door.slot);
    }
    if (chassis && !chassis->Sleeping()) {
        chassis->Step(physics);
        // The master moves the entire prop. Door frames are relative to
        // their damage groups, which have just moved with the master.
        world->SetLocal(node, chassis->motion.front().world);
        for (size_t i = 0; i < chassisSlots.size(); ++i) {
            const int slot = chassisSlots[i];
            if (i) {
                const int door = physics.Bodies()[size_t(slot)].node;
                const int parent = world->NodeAt(door).parent;
                scene::Mat4 inverse;
                if (parent >= 0 && scene::Inverse(world->World(parent), &inverse))
                    world->SetLocal(door, scene::Mul(chassis->motion[i].world, inverse));
            }
            physics.SyncBodyPose(*world, slot);
        }
    }
    for (auto& piece : pieces) {
        // CreateDelayedImpulse 0x183e08, three physics updates after release.
        if (piece.delay && --piece.delay == 0)
            piece.solver.ApplyPointImpulse(0, piece.point, piece.impulse);
        if (piece.solver.Sleeping()) continue;
        piece.solver.Step(physics);
        const int part = physics.Bodies()[size_t(piece.slot)].node;
        const int parent = world->NodeAt(part).parent;
        auto pose = piece.solver.motion.front().world;
        if (parent >= 0) {
            scene::Mat4 inverse;
            if (!scene::Inverse(world->World(parent), &inverse)) continue;
            pose = scene::Mul(pose, inverse);
        }
        world->SetLocal(part, pose);
        physics.SyncBodyPose(*world, piece.slot);
    }
    // (0x135240 runs the cell part first, then UpdateDoors; the Havok step has already moved the body: here the
    // port's own body steps come first)
    UpdateAICell(dt);
    lastPos = world->World(node).Translation();
}

// The byte gp-0x65cd (0x70f523): set by CProp::Update 0x135240 when it places a pinned prop's cell again and by
// CPhysicalCharacter::Evolve 0x30dab0 while the AI manager has moving dynamic cells; nothing clears it (no other
// store in the image). Once set, every character step evolves (the ground ray and the edge push run each frame).
static bool sEvolveEveryStep = false;

// CProp::Update 0x135240's dynamic-cell part. A hidden prop's cell goes inactive. With a Havok body: a pinned prop
// (+0xa0 bit 7) that moved more than 0.2 on an axis or turned its x axis more than 0.05 (or a forced update) puts
// its cell active at the new matrix; otherwise a body that moves faster than 0.2 m/s across the ground (and is
// neither pinned nor +0xa0 bit 5) turns the cell off and hands it to the AI manager's moving cells, which carry it
// along (inactive) until something turns it on again.
void CProp::UpdateAICell(float dt, bool force) {
    if (!aiCell || !world || node < 0) return;
    if (world->NodeAt(node).flags & 2) {  // ZeroObject +0x18 bit 33 (hidden)
        aiCell->SetActive(false);
        return;
    }
    if (!chassis) return;  // +0xf4 / +0xfc: the prop's Havok object (the port's chassis body)
    PlaceAICell(dt, chassis->Pinned(), force);
}

// The part of UpdateAICell after the Havok object test; `pinned`: +0xa0 bit 7.
void CProp::PlaceAICell(float dt, bool pinned, bool force) {
    const auto& m = world->World(node);
    const auto pos = m.Translation();
    const float speed = std::sqrt((pos.x - lastPos.x) * (pos.x - lastPos.x) +
                                  (pos.z - lastPos.z) * (pos.z - lastPos.z)) / dt;
    const auto within = [](float a, float b, float e) { return std::fabs(a - b) <= e; };
    const bool moved = !(within(pos.x, cellPos.x, .2f) && within(pos.y, cellPos.y, .2f) &&
                         within(pos.z, cellPos.z, .2f) && within(m.m[0][0], cellAxis.x, .05f) &&
                         within(0, cellAxis.y, .05f) && within(m.m[0][2], cellAxis.z, .05f));
    if ((pinned && moved) || force) {
        aiCell->SetActive(true);
        // SetMatrix, then the cell's Dirty (slot 17): CAICellmap::Update recomputes a dirty cell's footprint (the
        // port's cellmap has no dirty pass: done here)
        aiCell->ClearFootprint();
        aiCell->SetMatrix(m);
        aiCell->CalcFootprint();
        cellPos = pos;
        cellAxis = {m.m[0][0], 0, m.m[0][2]};
        if (!sEvolveEveryStep) MMI::BootLog("AI cell: pinned prop %08x placed again: every character step evolves",
                                            world->NodeAt(node).nameCrc);
        sEvolveEveryStep = true;
    } else if (pinned || speed <= .2f || cellStaysWhileMoving) {
        if (pinned && !aiCell->IsActive()) {
            aiCell->SetActive(true);
            aiCell->CalcFootprint();
        }
    } else {
        if (aiCell->IsActive())
            MMI::BootLog("AI cell: prop %08x moving at %.2f m/s: its cell off, moving", world->NodeAt(node).nameCrc, speed);
        aiCell->SetActive(false);
        CAIManager::Get()->AddMovingDynamicCell(aiCell, this);
    }
}

// ---- CAnimObject (C:/FSW/FSW/GameObject)
bool CAnimObject::InitInstance(ZeroWorld& w, uint32_t name, uint32_t mesh, uint32_t setId) {
    world = &w;
    if (node < 0) node = w.NewObject();
    if (w.LoadMesh(node, mesh, true) < 0) return false;
    set = GetAnimationSet(setId ? setId : mesh);
    w.NodeAt(node).nameCrc = name;
    SetupBones(w);
    return true;
}

// 0x3053d8: per bone of the set, ZeroBaseNode::Find(this, bone CRC); the pose starts at zero positions and identity
// rotations
void CAnimObject::SetupBones(ZeroWorld& w) {
    bones.clear();
    pose.clear();
    if (!set) return;
    for (const scene::AnimBone& b : set->bones) bones.push_back(w.Find(node, b.nameCrc));
    pose.resize(set->bones.size());
    for (scene::BonePose& p : pose) p.rot = {0, 0, 0, 1}, p.pos = {0, 0, 0};
}

// CAnimObject::Update 0x3055b0: bone i (1..n-1) local = PoseMatrix(rotation, position)
void CAnimObject::ApplyPose(ZeroWorld& w, bool drawing) {
    if (drawing) PrepareDrawing();
    w.Scene().ApplyPose(bones, drawing && !visualPose.empty() ? visualPose : pose);
}

// InitInstance 0x131e40 sets bit 35 for these ambient mesh types.
// Other animated props continue ticking outside the camera frustum.
static bool PauseOffscreen(uint32_t mesh) {
    static const uint32_t types[] = {
        CalcStrCRC("GB_prp_clothesline_00"), CalcStrCRC("GB_prp_clothesline_01"), CalcStrCRC("GB_prp_clothesline_02"),
        CalcStrCRC("GB_prp_cypress_01"), CalcStrCRC("GB_prp_deadpalm_01"), CalcStrCRC("GB_prp_dectree_01"),
        CalcStrCRC("GB_prp_dectree_02"), CalcStrCRC("GB_prp_drytree_01"), CalcStrCRC("GB_prp_nipapalm_01"),
        CalcStrCRC("GB_prp_oaktree_01"), CalcStrCRC("GB_prp_palmtree_01_anim"), CalcStrCRC("GB_prp_powerlines_01"),
        CalcStrCRC("GB_prp_wirepole"), CalcStrCRC("M3_prp_topiary_01_anim"), CalcStrCRC("GB_prp_trafficlight_01"),
        CalcStrCRC("M6_prp_crane_01_anim"), CalcStrCRC("M4_prp_clothesline_00"), CalcStrCRC("M4_prp_clothesline_01"),
        CalcStrCRC("M4_prp_clothesline_02"), CalcStrCRC("M4_prp_cypress_01"), CalcStrCRC("M4_prp_deadpalm_01"),
        CalcStrCRC("M4_prp_dectree_01_anim"), CalcStrCRC("M4_prp_dectree_02_anim"), CalcStrCRC("M4_prp_drytree_01_anim"),
        CalcStrCRC("M4_prp_palmtree_01_anim"), CalcStrCRC("M4_prp_powerlines_01"), CalcStrCRC("M4_prp_wirepole_01")
    };
    return std::find(std::begin(types), std::end(types), mesh) != std::end(types);
}

// ZeroObject::CalcSphere(true, false) 0x428eb0, called by both flight
// classes after placement. The mirrored child points all have the same
// absolute components and length, so one point suffices for the maxima.
static bool FlightBounds(ZeroWorld& world, int part) {
    auto& n = world.NodeAt(part);
    scene::Vec3 dims{};
    float radiusSq = 0;
    const auto include = [&](scene::Vec3 p) {
        dims.x = std::max(dims.x, std::fabs(p.x));
        dims.y = std::max(dims.y, std::fabs(p.y));
        dims.z = std::max(dims.z, std::fabs(p.z));
        radiusSq = std::max(radiusSq, Dot(p, p));
    };
    bool geometry = n.mesh >= 0;
    for (int i = n.child; i >= 0; i = world.NodeAt(i).sibling) {
        if (!FlightBounds(world, i)) continue;
        const auto& child = world.NodeAt(i);
        include(TransformPoint({child.dims[0], child.dims[1], child.dims[2]}, child.local));
        geometry = true;
    }
    if (n.mesh >= 0) {
        for (const auto& prim : world.Scene().meshes[size_t(n.mesh)].prims) {
            if (!prim.geometry) continue;
            for (const auto& v : prim.geometry->vertices) include({v.pos[0], v.pos[1], v.pos[2]});
        }
    }
    n.dims[0] = dims.x;
    n.dims[1] = dims.y;
    n.dims[2] = dims.z;
    n.radius = std::sqrt(radiusSq);
    return geometry;
}

// CAnimProp 0x131d78, InitInstance 0x131e40. Every instance takes
// a phase from the prop stream, including meshes with no animation set.
bool CAnimProp::InitInstance(ZeroWorld& w, const LevelProp& record) {
    helicopter = record.helicopter;
    playing = !record.planeCrash;
    elapsed = (helicopter || record.planeCrash) ? 0 : CRandomManager::Get()->GetPropRand()->GetRandFloat();
    if (!CAnimObject::InitInstance(w, record.nameCrc, record.meshCrc, 0)) return false;
    w.SetLocal(node, record.matrix);
    CSceneManager::Get()->AddSceneObject(w, node, 6);
    if (FlightClip()) FlightBounds(w, node);
    if (helicopter) w.NodeAt(node).flags |= 2;  // CHelicopter::InitInstance 0x1330d8
    shortProp = w.NodeAt(node).dims[1] * 0.5f < 1.0f;  // GetHeight 0x132ed8
    if (record.hasActor) CAIManager::Get()->RegisterPropActor();
    pauseOffscreen = PauseOffscreen(record.meshCrc);
    SetupClips();
    return true;
}

// CAnimProp::Activate 0x489bc0 and CHelicopter::Activate 0x133490.
void CAnimProp::ActivateAnimation(bool on) {
    if (playing == on) return;
    playing = on;
    if (!helicopter || !world || node < 0) return;
    auto& flags = world->NodeAt(node).flags;
    if (!on) {
        flags |= 2u;
        if (rotorSound) rotorSound->Stop(true);
        rotorSound.reset();
        rotorSource.reset();
        if (dust) dust->Kill();
        dust.reset();
        return;
    }
    flags &= ~2u;
    const auto start = world->World(node).Translation();
    auto* particles = effects::ParticleManager::Get();
    dust = particles->CreateEffect(CalcStrCRC("chopperdust"), start);
    if (dust) {
        dust->EnableEnvironmentCollisions(1);
        dust->EnableWinds(1);
    }
    auto* sound = CSoundEngine::Get();
    const auto cue = CalcLowerCRC("Vehicles::heli_loop_attack");
    if (!rotorSource && sound->IsSetUp() && sound->CheckCueExistance(cue)) {
        // 0x133490: Get3DSource, parented to the helicopter, PlayControlled
        rotorSource = sound->Get3DSource();
        rotorSource->position = start;
        rotorSound = sound->PlayControlledOn(rotorSource, cue, -1, true);
    }
}

void CAnimProp::SetupClips() {
    const auto find = [&](const char* name) -> const scene::Animation* {
        const int index = set ? set->Find(CalcStrCRC(name)) : -1;
        return index >= 0 ? &set->anims[size_t(index)] : nullptr;
    };
    slow = find("slow");
    if (!slow) slow = find("default");
    fast = find("fast");
}

// BuildOccluderVolume 0x424b40. A box seen from outside has at most
// three facing planes and six silhouette edges. Classify faces relative to
// the eye and store the resulting planes in world space.
struct PropOcclusion::Hull {
    struct Plane {
        scene::Vec3 normal;
        float distance;
    };
    Plane planes[9]{};
    int count = 0;

    float area = 0;
    const LevelOccluder* source;

    // Project the camera-facing faces, clipping each against a plane
    // one metre beyond the near plane. BuildOccluderVolume divides by
    // projected Z, so the camera's depth bias matters at close range.
    static float FaceArea(const scene::Vec3& centre, const scene::Vec3& u, const scene::Vec3& v,
                          const scene::ZeroCameraView& camera) {
        const scene::Vec3 corners[] = {centre - u - v, centre + u - v, centre + u + v, centre - u + v};
        const float clip = camera.nearZ + 1.0f;
        scene::Vec3 polygon[6];
        int n = 0;
        auto previous = TransformPoint(corners[3], camera.view);
        for (const auto& corner : corners) {
            const auto current = TransformPoint(corner, camera.view);
            if ((previous.x >= clip) != (current.x >= clip))
                polygon[n++] = previous + (current - previous) * ((clip - previous.x) / (current.x - previous.x));
            if (current.x >= clip) polygon[n++] = current;
            previous = current;
        }
        if (n < 3) return 0;
        for (int i = 0; i < n; ++i) {
            const auto p = TransformPoint(polygon[i], camera.proj);
            if (p.z <= 0) return 0;
            polygon[i] = p * (1.0f / p.z);
        }
        float twiceArea = 0;
        for (int i = 2; i < n; ++i)
            twiceArea += Cross(polygon[i - 1] - polygon[0], polygon[i] - polygon[0]).z;
        return std::fabs(twiceArea) * 0.5f;
    }

    Hull(const LevelOccluder& box, const scene::Vec3& eye, const scene::ZeroCameraView& camera)
        : source(&box) {
        auto centre = box.transform.Translation();
        // SoftwareOcclusionCulling 0x1a51f8 tests the authored box
        // first, then extends its top down by the same amount below Y=0.
        const float half[] = {box.halfExtent.x, box.halfExtent.y * 2, box.halfExtent.z};
        centre.y = 0;
        Plane faces[6];
        for (int i = 0; i < 6; ++i) {
            const auto n = box.transform.Row(i / 2) * (i % 2 ? -1.0f : 1.0f);
            faces[i] = {n, Dot(n, centre - eye) + half[i / 2]};
            if (!std::isfinite(faces[i].distance)) return;
        }
        for (int i = 0; i < 6; ++i) {
            const auto& a = faces[i];
            if (a.distance >= 0) continue;
            const int u = (i / 2 + 1) % 3, v = (i / 2 + 2) % 3;
            const auto face = centre + a.normal * half[i / 2];
            const auto du = box.transform.Row(u) * half[u], dv = box.transform.Row(v) * half[v];
            area += FaceArea(face, du, dv, camera);
            const auto origin = face - du - dv;
            auto n = Normalize(Cross((face + du - dv) - origin, (face - du + dv) - origin));
            if (Dot(n, a.normal) < 0) n = n * -1;
            planes[count++] = {n, Dot(n, origin)};
            for (int j = 0; j < 6; ++j) {
                const auto& b = faces[j];
                if (i / 2 == j / 2 || b.distance < 0) continue;
                // The two adjacent face equations cancel at the eye
                // and along their common edge with these weights.
                const auto normal = Normalize(a.normal * b.distance - b.normal * a.distance);
                planes[count++] = {normal, Dot(normal, eye)};
            }
        }
    }

    // IsBoxInside 0x424790 and 0x4248d8 require all corners strictly
    // inside. Check the centre before expanding the oriented box.
    bool Contains(const scene::Mat4& m, const scene::Vec3& h) const {
        const auto inside = [&](const scene::Vec3& point) {
            for (int i = 0; i < count; ++i)
                if (Dot(point, planes[i].normal) >= planes[i].distance) return false;
            return true;
        };
        if (!count || !inside(m.Translation())) return false;
        for (int i = 0; i < 8; ++i) {
            const scene::Vec3 corner{i & 1 ? h.x : -h.x, i & 2 ? h.y : -h.y, i & 4 ? h.z : -h.z};
            if (!inside(TransformPoint(corner, m))) return false;
        }
        return true;
    }
};

PropOcclusion::PropOcclusion() = default;
PropOcclusion::~PropOcclusion() = default;

void GameSimWorld::ObjectList::push_back(std::unique_ptr<CGameObject> object) {
    auto* anim = dynamic_cast<CAnimObject*>(object.get());
    owned.push_back(std::move(object));
    if (!anim) return;
    animated.push_back(anim);
    if (auto* human = dynamic_cast<CHuman*>(anim)) humans.push_back(human);
    if (auto* prop = dynamic_cast<CAnimProp*>(anim)) props.push_back(prop);
}

void GameSimWorld::ObjectList::clear() {
    animated.clear();
    humans.clear();
    props.clear();
    owned.clear();
}

bool PropOcclusion::Needed(const GameSimWorld& sim) {
    const auto& props = sim.objects.AnimatedProps();
    return std::any_of(props.begin(), props.end(), [](const CAnimProp* p) {
        return p->pauseOffscreen && p->node >= 0;
    });
}

void PropOcclusion::Build(const scene::Scene& sc, const LevelData& data, const scene::Vec3& eye, bool parallel) {
    Build(sc, data.occluders, eye, parallel);
}

void PropOcclusion::Build(const scene::Scene& sc, std::span<const LevelOccluder> boxes,
                          const scene::Vec3& eye, bool parallel) {
    hulls.clear();
    volumes.clear();
    // BuildOccluderVolume depends only on the current view and its source
    // box. Give each source an independent slot. Collect in authored order
    // because OccluderCompare can tie even when projected areas differ.
    if (sc.cull && !boxes.empty()) {
        const size_t n = boxes.size();
        volumes.resize(n);
        const unsigned lanes = parallel && n >= 32 ? render::threadCount() : 1;
        auto project = [&](unsigned lane) {
            for (size_t i = lane; i < n; i += lanes) {
                const auto& box = boxes[i];
                if (!(box.halfExtent.x > 0 && box.halfExtent.y > 0 && box.halfExtent.z > 0)) continue;
                if (sc.BoxVisible(box.transform, box.halfExtent)) volumes[i].emplace(box, eye, sc.Camera());
            }
        };
        if (lanes == 1) project(0);
        else render::parallel(lanes, project);
        hulls.reserve(n);
        for (const auto& hull : volumes)
            if (hull && hull->area > 0.001f) hulls.push_back(&*hull);
        // Test smaller occluders with their authored dimensions before
        // extending them. A hidden box contributes no separate volume.
        // OccluderCompare 0x1a51d8 truncates the difference to an
        // integer. Use insertion here since ties are not transitive.
        for (size_t i = 1; i < hulls.size(); ++i) {
            size_t j = i;
            while (j && hulls[i]->area - hulls[j - 1]->area >= 1.0f) --j;
            if (j != i) std::rotate(hulls.begin() + j, hulls.begin() + i, hulls.begin() + i + 1);
        }
        for (auto it = hulls.begin(); it != hulls.end(); ++it) {
            hulls.erase(std::remove_if(it + 1, hulls.end(), [&](const Hull* other) {
                return (*it)->Contains(other->source->transform, other->source->halfExtent);
            }), hulls.end());
        }
    }
}

// SoftwareOcclusionCulling (0x1a51f8) also covers the interior of
// its boxes. OcclusionBuffer::block keeps the walls and fixtures that
// overlap one: it hides only what lies past the box's far end.
void PropOcclusion::CollectDrawOccluders(scene::Scene& sc) const {
    auto& out = sc.drawOccluders;
    out.clear();
    out.reserve(hulls.size());
    for (const auto* hull : hulls) {
        const auto& box = *hull->source;
        auto& block = out.emplace_back(scene::Vec3{}, scene::Vec3{box.halfExtent.x, box.halfExtent.y * 2, box.halfExtent.z},
                                       box.transform);
        block.centre.y = 0;  // same vertical extension as BuildOccluderVolume
    }
}

void PropOcclusion::Apply(GameSimWorld& sim, ZeroWorld& w) const {
    for (auto* prop : sim.objects.AnimatedProps()) {
        if (!prop->pauseOffscreen || prop->node < 0) continue;
        const auto& root = w.NodeAt(prop->node);
        const auto& transform = w.World(prop->node);
        prop->occluded = std::any_of(hulls.begin(), hulls.end(), [&](const Hull* hull) {
            return hull->Contains(transform, {root.dims[0], root.dims[1], root.dims[2]});
        });
    }
}

void GameSimWorld::UpdatePropOcclusion(ZeroWorld& w, const LevelData& data, const scene::Vec3& eye) {
    if (!PropOcclusion::Needed(*this)) return;
    PropOcclusion volumes;
    volumes.Build(w.Scene(), data, eye, true);
    volumes.Apply(*this, w);
}

// Interact 0x132488. A fresh interaction renews the hold without
// resetting the current blend or restarting either clip.
void CAnimProp::Interact(float seconds) {
    if (!fast) return;
    motion = Motion::Rising;
    hold = seconds;
    if (shortProp && world && node >= 0) {
        auto* sound = CSoundEngine::Get();
        constexpr uint32_t rustle = 0x08041039;
        if (sound->IsSetUp() && sound->CheckCueExistance(rustle))
            sound->PlayControlledAt(rustle, -1.0f, world->World(node).Translation());
    }
}

// Update 0x132678. Both tracks use the slow track's phase.
// These roots use the ordinary bound list (object radius, zero offset).
void CAnimProp::UpdateAnimation(float dt) {
    if (!playing || !slow || slow->duration <= 0) return;
    // CPropManager::Update 0x1964d0 skips hidden or culled scenery.
    // Before the first cull all the loaded clips get an initial pose.
    if (pauseOffscreen && world && node >= 0) {
        const auto& root = world->NodeAt(node);
        const auto& scene = world->Scene();
        if ((root.flags & 11) || (started && scene.cull &&
            (occluded || !scene.BoundVisible(world->World(node).Translation(), root.radius)))) return;
    }
    started = true;
    // The ramps step per visible update. Only the hold uses seconds.
    switch (motion) {
    case Motion::Rising:
        cycle = 3;
        // The tenth step still belongs to the ramp on PS2. Test
        // before adding so float rounding cannot end it a tick early.
        if (blend > 0.9f + std::numeric_limits<float>::epsilon()) motion = Motion::Fast;
        blend = std::min(1.0f, blend + 0.1f);
        break;
    case Motion::Falling:
        cycle = 3;
        blend -= 0.1f;
        if (blend < 0) {
            blend = 0;
            motion = Motion::Slow;
        }
        break;
    case Motion::Fast:
        hold -= dt;
        if (hold <= 0) motion = Motion::Falling;
        if (shortProp) {
            blend = 1;
        } else {
            cycle -= dt;
            if (cycle < 0) cycle = 3;
            float sine, cosine;
            MMI::Vu0SinCos(cycle / 3 * 6.2831855f, &sine, &cosine);
            blend = 1 - sine * 0.25f;
        }
        break;
    case Motion::Slow: break;
    }
    elapsed += dt * CPhysicsManager::TimeScale();
    const float phase = FlightClip() ? std::min(elapsed / slow->duration, 1.0f)
                                   : scene::det::Fmod(elapsed, slow->duration) / slow->duration;
    // CHelicopter::Update 0x133638. Track zero moves the aircraft relative
    // to its parent. Keep the mesh hierarchy intact and move its first
    // bone, so scripts see the animated locators even between draws.
    if (FlightClip() && !bones.empty() && bones.front() >= 0 && !slow->tracks.empty()) {
        const auto& root = slow->tracks.front();
        world->SetLocal(bones.front(), scene::PoseMatrix(scene::TrackRotation(root, phase),
                                                       scene::TrackPosition(root, phase)));
    }
    if (helicopter && (dust || rotorSound)) {
        const auto& matrix = world->World(bones.empty() || bones.front() < 0 ? node : bones.front());
        const auto pos = matrix.Translation();
        if (rotorSource) CSoundEngine::Get()->MoveSource(*rotorSource, pos);
        if (dust) {
            const auto axis = matrix.Row(1);
            const auto ground = axis.y != 0 ? pos - axis * (pos.y / axis.y) : pos;
            dust->SetMatrix(scene::PoseMatrix({0, 0, 0, 1}, {ground.x, 0, ground.z}));
            dust->birthFactor = std::max(0.f, 1 - pos.y / 10);
        }
    }
    if (helicopter) ThrowDirt(dt);
    scene::EvaluatePose(*set, *slow, fast, phase, blend, nullptr, 1, &pose);
}

// CHelicopter::Update 0x133638, its end: half the way from the camera to the aircraft, the camera's front . that
// direction (above 0) grows +0x140 by half of it per second, faded from 10 to 20 m (the height counted ten times);
// each whole unit is a dirt stain on the lens (CCameraGFX::AddBlood STAIN 1) at the camera's position + front +
// (r - 0.5) front + (r - 0.5) up (two effects-stream draws) and takes another draw off the count. In split screen each
// view's camera throws its own dirt at its own lens (player One first, so solo draws the randoms it always did).
void CAnimProp::ThrowDirt(float dt) {
    coop::ForEachView([&] { ThrowDirtAtView(dt); });
}

void CAnimProp::ThrowDirtAtView(float dt) {
    const scene::Mat4 camera = CCameraManager::Get()->CurrentMatrix();
    const auto& matrix = world->World(MotionNode());
    const scene::Vec3 half = (matrix.Translation() - camera.Translation()) * 0.5f;
    const float len = std::sqrt(scene::Dot(half, half));
    const scene::Vec3 dir = len != 0.0f ? half * (1.0f / len) : scene::Vec3{};
    float amount = scene::Dot(camera.Row(0), dir);
    if (!(0.0f < amount)) return;
    const float d = std::sqrt(half.x * half.x + (half.y * 10.0f) * (half.y * 10.0f) + half.z * half.z);
    if (10.0f <= d) amount = d < 20.0f ? amount * ((10.0f - (d - 10.0f)) / 10.0f) : 0.0f;
    auto& random = *CRandomManager::Get()->GetEffectsRand();
    float& left = dirt[coop::Index()];
    for (left += amount * 0.5f * dt; 0.0f < left; left -= random.GetRandFloat()) {
        const float a = random.GetRandFloat() - 0.5f;
        const float b = random.GetRandFloat() - 0.5f;
        const scene::Vec3 pos = camera.Translation() + camera.Row(0) + camera.Row(0) * a + camera.Row(1) * b;
        effects::CCameraGFX::Get()->AddBlood(camera, pos, effects::CCameraGFX::Dirt);
    }
}

// CPlanecrash::InitInstance 0x1341a0 uses a non-looping clip. The
// engine becomes an independent scene object while its emitters follow it.
std::shared_ptr<effects::ParticleEffect> CPlanecrash::AttachEffect(const char* name, int part) {
    if (part < 0) return {};
    return effects::ParticleManager::Get()->CreateEffect(CalcStrCRC(name),
        [w = world, part] { return w->World(part); }, scene::Mat4{});
}

void CPlanecrash::ActivateAnimation(bool on) {  // 0x1343e0, MakeParticles 0x1345c0
    if (playing == on) return;
    playing = on;
    auto& flags = world->NodeAt(node).flags;
    if (!on) {
        flags |= 2u;
        return;
    }
    flags &= ~2u;
    const char* markers[] = {"Falling_engine01", "engine02_shadow", "engine03_shadow", "engine04_shadow"};
    const char* effects[] = {"propeller1", "propeller2", "propeller3", "propeller4"};
    for (int i = 0; i < 4; ++i) {
        const int part = world->Find(node, CalcStrCRC(markers[i]));
        propellers[i] = AttachEffect(effects[i], part);
        if (!i) engine = part;
    }
}

void CPlanecrash::UpdateAnimation(float dt) {  // 0x1344b8
    if (!playing) return;
    if (!slow || !set) {
        ActivateAnimation(false);
        return;
    }
    CAnimProp::UpdateAnimation(dt);
    ApplyPose(*world);
}

void CPlanecrash::MakeFlame() {  // 0x134758
    if (engine < 0) return;
    const auto cue = CalcStrCRC("CinemaFX::engineBreaksOffJetch3_2");
    auto* sound = CSoundEngine::Get();
    if (sound->IsSetUp() && sound->CheckCueExistance(cue))
        sound->PlayOnReleased3DSource(cue, -1, world->World(engine).Translation());
    AttachEffect("airstrike_cine_11-2_air_fuel", engine);
}

void CPlanecrash::DropEngine(scene::Vec3 target) {  // 0x134840, 0x1349a0
    if (engine < 0 || !falling.motion.empty()) return;
    const auto matrix = world->World(engine);
    const auto delta = target - matrix.Translation();
    const float t = (std::sqrt(2500.f - 19.6f * delta.y) - 50.f) / 9.8f;
    if (!(t > 0)) return;
    LevelHavokShape box;
    box.halfExtents = {1, 1, 2.5f};
    if (!falling.LoadBody(box, 10000, matrix)) return;
    falling.worldCast = true;
    world->Detach(engine);
    world->SetLocal(engine, matrix);
    CSceneManager::Get()->AddSceneObject(*world, engine, 4);
    CSceneManager::Get()->SyncScene(*world);
    for (int& bone : bones)
        if (bone == engine) bone = -1;
    auto& motion = falling.motion.front();
    motion.linear = {delta.x / t, -50, delta.z / t};
    const auto inv = falling.parts.front().inverseInertia;
    const scene::Vec3 impulse{10000, 10000, 10000};
    for (int i = 0; i < 3; ++i) {
        const auto axis = matrix.Row(i);
        const float scale = i == 0 ? inv.x : i == 1 ? inv.y : inv.z;
        motion.angular = motion.angular + axis * (Dot(axis, impulse) * scale);
    }
    falling.Wake();
}

void CPlanecrash::Update(float dt) {
    if (engine < 0 || falling.motion.empty() || falling.Sleeping() || dt <= 0) return;
    for (int i = 0, n = CRagdoll::Steps(); i < n; ++i) falling.Step(*CHavokManager::Get(), CRagdoll::StepTime(dt));
    world->SetLocal(engine, falling.motion.front().world);
}

void CPlanecrash::KillParticles() {  // 0x134510, Chapter3_2::OnCrashPropStuff 0x1e3fdf8
    for (auto& effect : propellers) {
        if (effect) effect->Kill();
        effect.reset();
    }
    if (engine >= 0) world->NodeAt(engine).flags |= 2u;
    world->NodeAt(node).flags |= 2u;
}

// ---- CHuman (C:/FSW/FSW/Objects/Soldiers/CHuman.cpp)
bool CHuman::InitInstance(ZeroWorld& w, uint32_t name, uint32_t mesh, uint32_t setId) {
    if (!CAnimObject::InitInstance(w, name, mesh, setId)) return false;
    const int first = w.NodeAt(node).child;
    if (first >= 0) w.SetLocal(first, Identity());
    Init();
    // The body LODs, shadows and effectors. LoadAll binds the ragdoll from the level descriptors.
    bodyLods[0] = w.Find(node, CalcStrID("us01_body_lod1"));
    bodyLods[1] = w.Find(node, CalcStrID("us01_body_lod2"));
    bodyLods[2] = w.Find(node, CalcStrID("us01_body_lod3"));
#ifndef __vita__
    // Keep the original uniform ID when the head setup clones this skin.
    for (int lod:bodyLods) if (lod>=0) {
        auto it=w.fingers.find(w.NodeAt(lod).mesh);
        if (it!=w.fingers.end()) it->second.uniform=mesh;
    }
#endif
    hasBodyLods = bodyLods[0] >= 0 || bodyLods[1] >= 0 || bodyLods[2] >= 0;
    shadowLods[0] = w.Find(node, CalcStrID("lod1_shadow"));
    shadowLods[1] = w.Find(node, CalcStrID("lod2_shadow"));
    if (shadowLods[0] < 0) shadowLods[0] = w.Find(node, CalcStrID("body_shadow"));
    if (shadowLods[0] >= 0 && shadowLods[1] >= 0) hasShadowLods = true;
    effectors[0] = w.Find(node, CalcStrID("sld1_ct_cervB"));
    effectors[1] = w.Find(node, CalcStrID("sld1_ct_lf_wrist_eff"));
    effectors[2] = w.Find(node, CalcStrID("sld1_ct_rt_wrist_eff"));
    effectors[3] = w.Find(node, CalcStrID("sld1_ct_ground"));
    cogNode = w.Find(node, CalcStrID("sld1_ct_cog"));
    rtToesNode = w.Find(node, CalcStrID("sld1_ct_rt_toes_eff_root"));
    lfToesNode = w.Find(node, CalcStrID("sld1_ct_lf_toes_eff_root"));
    return true;
}

// CAnimHead::Setup 0x105230: the head object's bounding values (+0x60..+0x6c) 0.3; its mesh (the "us01_lod1_head"
// object's, else the "head" object's): the first material whose first surface's name contains "head" (stristr of
// InvertStrID; none: the first material); that surface replaces every "skin" surface of the body's tree
// (ZeroObject::ReplaceTexture): the hands and other bare skin take the head's skin colour
int HeadSkinSurface(const scene::Scene& sc, int mesh, bool firstAsDefault) {
    if (mesh < 0 || size_t(mesh) >= sc.meshes.size()) return -1;
    auto firstSurface = [&](const scene::Primitive& p) {
        if (p.material < 0 || size_t(p.material) >= sc.materials.size()) return -1;
        const scene::SceneMaterial& sm = sc.materials[size_t(p.material)];
        return sm.surfaceCount > 0 ? sm.surfaces[0] : -1;
    };
    const auto& prims = sc.meshes[size_t(mesh)].prims;
    if (prims.empty()) return -1;
    for (const scene::Primitive& p : prims) {
        const int s = firstSurface(p);
        if (s < 0 || size_t(s) >= sc.surfaceNames.size()) continue;
        const char* name = InvertCRC(sc.surfaceNames[size_t(s)]);
        std::string lower = name ? name : "";
        for (char& c : lower) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (lower.find("head") != std::string::npos) return s;
    }
    return firstAsDefault ? firstSurface(prims[0]) : -1;
}

static void SetupHeadSkin(ZeroWorld& w, int head, int body) {
    scene::Node& hn = w.NodeAt(head);
    hn.dims[0] = hn.dims[1] = hn.dims[2] = hn.radius = 0.3f;
    int o = w.Find(head, CalcStrID("us01_lod1_head"));
    if (o < 0 || w.NodeAt(o).mesh < 0) o = w.Find(head, CalcStrID("head"));
    if (o < 0) return;
    scene::Scene& sc = w.Scene();
    const int surface = HeadSkinSurface(sc, w.NodeAt(o).mesh, true);
    if (surface >= 0) sc.ReplaceTexture(body, CalcStrCRC("skin"), surface);
}

// 0x106160: a CAnimHead (CAnimObject::InitInstance(CRC("animhead"), head, CRC("head")), local identity) attached to
// "sld1_ct_cervB", then CAnimHead::Setup(this)
void CHuman::SetAnimHead(ZeroWorld& w, uint32_t headCrc) {
    if (!headCrc) return;
    auto h = std::make_unique<CAnimHead>();
    if (!h->InitInstance(w, CalcStrCRC("animhead"), headCrc, CalcStrCRC("head"))) return;
    auto local = Identity();
    if (CCheatCodeManager::Get()->IsCheatSet(CCheatCodeManager::BigHeads))
        local.m[0][0] = local.m[1][1] = local.m[2][2] = 2.0f;
    w.SetLocal(h->node, local);
    head = h->node;
    animHead = std::move(h);
    w.Attach(head, w.Find(node, CalcStrID("sld1_ct_cervB")));
    int original[3];
    for (int i=0;i<3;++i) original[i]=bodyLods[i]<0 ? -1 : w.NodeAt(bodyLods[i]).mesh;
    SetupHeadSkin(w, head, node);
    // ReplaceTexture clones shared body meshes for the head's skin tone.
    // Keep the clone's materials and share the imported weighted streams.
    for (int i=0;i<3;++i) {
        auto src=w.fingers.find(original[i]);
        if (src==w.fingers.end()) continue;
        auto& meshes=w.Scene().meshes;
        int clone=w.NodeAt(bodyLods[i]).mesh;
        auto rig=src->second;
        if (clone==original[i]) {
            auto& dst=meshes[rig.mesh];
            for (size_t j=0;j<dst.prims.size();++j) dst.prims[j].material=meshes[clone].prims[j].material;
            w.Scene().TablesChanged();
        } else {
            auto variant=meshes[clone];
            for (size_t j=0;j<variant.prims.size();++j)
                variant.prims[j].geometry=meshes[rig.mesh].prims[j].geometry;
            rig.mesh=int(meshes.size());
            meshes.push_back(std::move(variant));
            w.fingers.emplace(clone,rig);
        }
    }
    // 0x106160 then names the voice set by the head model.
    if (headCrc == CalcStrCRC("OP_ch_Militia_02_Head") || headCrc == CalcStrCRC("OP_ch_OF_02_Head"))
        voiceName = "opfor2";
    else if (headCrc == CalcStrCRC("OP_ch_Militia_03_head") || headCrc == CalcStrCRC("OP_ch_MilitiaGuard_Head"))
        voiceName = "opfor3";
    else
        voiceName = "opfor1";
}

// the collision bones (the camera proximity's and CPhysicalCharacter::TraceLine's segments; entry 0 the physics
// capsule, its radius the CCFSoldierPhysics constructor's 0.3 (0x3e99999a, +0x110))
void CHuman::SetupCollBones(ZeroWorld& w) {
    struct Bone {
        const char *a, *b, *name;
        uint32_t radius;
    };
    static const Bone kBones[11] = {
        {"sld1_ct_cervB", "sld1_ct_ground", "Bound", 0x3e99999au},
        {"sld1_ct_lf_knee", "sld1_ct_lf_ankle_eff_root", "leftCalf", 0x3dcccccdu},
        {"sld1_ct_rt_knee", "sld1_ct_rt_ankle_eff_root", "rightCalf", 0x3dcccccdu},
        {"sld1_ct_lf_femur_root", "sld1_ct_lf_knee", "leftThigh", 0x3e19999au},
        {"sld1_ct_rt_femur_root", "sld1_ct_rt_knee", "rightThigh", 0x3e19999au},
        {"sld1_ct_cervA", "sld1_ct_cog", "torso", 0x3eb33333u},
        {"sld1_ct_lf_ulna", "sld1_ct_lf_wrist_eff", "lwLeftArm", 0x3dcccccdu},
        {"sld1_ct_rt_ulna", "sld1_ct_rt_wrist_eff", "lwRightArm", 0x3dcccccdu},
        {"sld1_ct_lf_clav", "sld1_ct_lf_ulna", "upLeftArm", 0x3dcccccdu},
        {"sld1_ct_rt_clav", "sld1_ct_rt_ulna", "upRightArm", 0x3dcccccdu},
        {"sld1_ct_cervB", "sld1_ct_cervA", "head", 0x3e4ccccdu},
    };
    for (int i = 0; i < 11; ++i) {
        collBones[i].a = w.Find(node, CalcStrID(kBones[i].a));
        collBones[i].b = w.Find(node, CalcStrID(kBones[i].b));
        std::memcpy(&collBones[i].radius, &kBones[i].radius, 4);
        collBones[i].name = CalcStrID(kBones[i].name);
    }
}

// ---- CSoldier (C:/FSW/FSW/Objects/Soldiers/CSoldier.cpp)
void CSoldier::InitInstance(ZeroWorld& w, const LevelCharacter& r) {
    CHuman::InitInstance(w, r.nameCrc, r.meshCrc, CalcStrCRC("soldier"));
    name = r.humanName;  // (CHuman::InitInstance 0x1068f0: strcpy(+0xdc, the name))
    Init();  // the queue starts with s_Transitions[0][0][0] = FindAnim("sld1_std_idle0")
    // the heading: the record matrix's rotation turns the z axis (ZeroQuaternion(matrix), q (0 0 1 0) conj(q)), its
    // atan2 -> +0xb0 and the requested direction; the tweak direction (sin, 0, cos) of it; the record's matrix, then
    // SetInitialPosition (vtable 0x114) of its translation
    curAngle = Zero_atan2(r.matrix.m[2][0], r.matrix.m[2][2]);
    requestedDir = curAngle;
    {
        float s, c;
        MMI::Vu0SinCos(curAngle, &s, &c);
        targetDir = {s, 0.0f, c};
    }
    w.SetLocal(node, r.matrix);
    SetInitialPosition(w, r.matrix.Translation());
    flags = r.flags, side = r.side, role = r.role;
    baseHitProbability = r.baseHitProbability;
    baseDamageProbability = r.baseDamageProbability;
    attackScoreModifier = r.attackScoreModifier;
    coverModifiers = r.coverModifiers;
    // new CAISoldier + CAISoldier::Setup(role, side & 7); the US fire teams: "team<flags & 7>"
    CAIManager* ai = CAIManager::Get();
    aiSoldier = ai->NewSoldier(r.nameCrc, this, int(r.role), int(r.side & 7), this);
    aiSoldier->flags98 |= r.soldierAIFlags;
    if (r.side == 0 && (r.flags & 7) < 3) {
        char team[16];
        std::snprintf(team, sizeof team, "team%u", unsigned(r.flags & 7));
        ai->AddUSSoldier(aiSoldier, CalcStrID(team));
    } else {
        ai->AddSoldier(aiSoldier, 0);
    }
    const int uiTeam = UIGetTeamID(aiSoldier->team);
    ownedInventory = {};
    inventory = uiTeam ? CInvenManager::Get()->GetTeamInven(uiTeam) : &ownedInventory;
    SetupWeapon(w, InvertCRC(r.weaponCrc), 0);
    if (r.side == 0 && (r.flags & 7) < 3) SetupWeapon(w, InvertCRC(r.grenadeCrc), 1);
    if (!uiTeam) {
        if (const CWeapon* w0 = weapons[0]) {
            const int64_t rounds = int64_t(r.clips) * w0->clipSize;
            if (rounds >= 0 && rounds <= std::numeric_limits<int>::max())
                ownedInventory.SetQuantity(w0->ammoKind, int(rounds));
        }
        switch (r.grenadeCrc) {
        case 0x13346d8fu: ownedInventory.SetQuantity(1, r.grenades); break;
        case 0xadbd6e0cu: ownedInventory.SetQuantity(2, r.grenades); break;
        case 0x34aa3671u: ownedInventory.SetQuantity(4, r.grenades); break;
        }
    }
    // CSoldier::InitInstance 0x119810 registers the script before
    // applying the same initial state to the human itself.
    if (r.scriptCrc) script::AttachHumanScript(aiSoldier, r.active, r.scriptCrc);
    // +0x98: Activate (vtable 0x20c), else DeActivate (0x214). Both run before AddSceneObject below, so the scene
    // manager's SetActive / SetInactive find no LitObject yet (mout1_start: every soldier's LitObject flags are 0xe):
    // what stays is the physics flag, which decides whether the soldier is stepped at all
    if (r.active)
        Activate();
    else
        DeActivate();
    // the collision bones, then the bound cleared (+0x60 / +0x68: UpdateBound sets it from the first update on)
    SetupCollBones(w);
    {
        scene::Node& n = w.NodeAt(node);
        n.dims[0] = n.dims[1] = n.dims[2] = n.radius = 0.0f;
    }
    SetAnimHead(w, r.headCrc);
    if (role == 4) {
        radio = w.LoadMesh(-1, CalcStrCRC("GB_prp_Sldradio_01"), false);
        if (radio >= 0) {
            w.SetLocal(radio, Identity());
            w.Attach(radio, w.Find(node, CalcStrCRC("sld1_ct_thorA")));
        }
    }
    CSceneManager::Get()->AddSceneObject(w, node, 0xe);
    SetupHeadsAndWeaponLods(w);
    // (the original's first pose comes from the first Update; the port evaluates it here too so that a level drawn
    // before its first tick shows the soldiers in their idle)
    Tick(0.0f);
}

// 0x11b0a8: with ground snapping on (+0x45c, set by CHuman's constructor) and the body state (+0x20c) at most 3, a
// world ray from 1 above the position to 100 below; the hit (or the position when nothing is hit) + 0.0001 up
// becomes the current position (CHuman::SetCurrPosition: the matrix from the heading, UpdateWorldMatrix,
// CPhysics::SetPosition), then the head cache (+0x454) is invalidated so the eye follows the new position
void CSoldier::SetInitialPosition(ZeroWorld&, const scene::Vec3& p) {
    scene::Vec3 pos = p;
    if (groundSnap && bodyState <= 3) {
        if (!CHavokUtils::CastRay({p.x, p.y + 1.0f, p.z}, {p.x, p.y - 100.0f, p.z}, nullptr, &pos, nullptr, nullptr, 3))
            pos = p;
        pos.y += 0.0001f;
    }
    SetCurrPosition(pos);
    headCacheIdle = -1;
}

// CSoldier::LoadAnimations 0x10b668. Aid clips live in COMMON.CIN and
// the regular carry loops in the soldier set.
static const scene::Animation* AidClip(uint32_t name) {
    for (const auto& entry : CCinematicManager::Get()->Table(true).entries) {
        if (entry.crc != CalcStrCRC("E_SoldierAid")) continue;
        for (const auto& anim : entry.animations)
            if (anim.nameCrc == name) return &anim;
        break;
    }
    return nullptr;
}

// Keep the locals used by DrawMission in sync even on the activation frame.
static void ReadBodyPose(const CHuman& soldier, std::vector<scene::BonePose>& dst) {
    dst.resize(soldier.pose.size());
    for (size_t i = 1; i < soldier.bones.size() && i < dst.size(); ++i) {
        if (soldier.bones[i] < 0) continue;
        const auto& local = soldier.world->NodeAt(soldier.bones[i]).local;
        dst[i] = {local.Translation(), scene::QuatFromMatrix(local)};
    }
}

// ActivateRagdoll 0x11b4d8
void CSoldier::ActivateRagdoll() {
    ReleaseSoundSource();
    // 0x11b4f0: the hand weapon's world matrix before the ragdoll takes the bones
    CWeapon* weapon = weapons[0];
    scene::Mat4 weaponBefore;
    if (weapon && world && weapon->node >= 0) weaponBefore = world->World(weapon->node);
    // ResetRagdoll 0x11b600 samples the bones on either side of a 30 ms tick.
    if (world && !ragdoll.parts.empty()) {
        ragdoll.SetRBToBones(*world);
        ragdoll.Track(this);  // (CRagdoll::Setup's _ragdollList: the body limit)
        if (tables && !queue.empty()) {
            Tick(.03f);
            ApplyPose(*world);
        }
        // (CalcDelta -1 while +0x650 is set: a released body starts at rest)
        ragdoll.CalcDelta(*world, carrier || bodyReleased ? -1.f : .03f);
        if (ragdoll.SetBonesToRB(*world, &lodPos)) {
            lastPos = curPos;
            curPos = world->World(node).Translation();
            ReadBodyPose(*this, pose);
        }
        CaptureRagdollState();  // (the bodies have not moved yet: the synced place it went down)
        ragdoll.ApplyInitialImpulse(*world);
    }
    if (weapon) DropWeapon(&weaponBefore, .03f);
    // A carrier who goes down drops his casualty (0x11b588): SetIsBody(false) (+0x650 on the body) and
    // ActivateRagdoll on the body (vtable +0x1f4: it starts at rest from the carried pose and clears +0x650 again),
    // CAISoldier::Unsecure 0x24bf88 (+0x98 bit 7 off: he can be picked up again), SetCarriedBody(null).
    if (carried) {
        CSoldier* body = carried;
        carried = nullptr;
        if (body->carrier == this) {
            body->carrier = nullptr;
            body->bodyBlendTime = -1;
            body->bodyReleased = true;
            body->ActivateRagdoll();
            body->DropVisualPose();
        }
        if (body->aiSoldier) body->aiSoldier->flags98 &= ~uint64_t(0x80);
    }
    bodyReleased = false;
}

void CSoldier::Down() {
    if (aiSoldier) aiSoldier->outTime = 0;
    lodPos = curPos;
    // SetDamageState 0x119568 queues the kneeling idle (0079d6b0) before
    // ActivateRagdoll ticks the body. KillActions can still finish a live
    // move afterwards, and StopMoving reads the head posture for its transition.
    ClearQueue();
    QueueAnim(HumanAnim::IDLE, IDLE_KNL, 0, 0, tables ? tables->transitions[IDLE_KNL][IDLE_KNL][0] : AnimRef{},
              {}, 0, 1, 1);
    ActivateRagdoll();
    DropVisualPose();
    bodyState = 4;
}

// CFSWHavokObj::CalcVelocities 0x13c870: the linear velocity from the translations; the rotation from -> to as the
// quaternion to * conj(from), returned as its unit axis (w: 2 acos |w| / dt), (0, 0, 0, 1) when |w| > 0.995
static void CalcVelocities(const scene::Mat4& from, const scene::Mat4& to, float dt, scene::Vec3* linear,
                           scene::Vec3* axis) {
    const float inv = dt == 0 ? 0 : 1 / dt;
    *linear = (to.Translation() - from.Translation()) * inv;
    const auto a = scene::QuatFromMatrix(to);
    const auto f = scene::QuatFromMatrix(from);
    const scene::Quat c{-f.x, -f.y, -f.z, f.w};
    const scene::Vec3 r{a.w * c.x + a.x * c.w + a.y * c.z - a.z * c.y,
                        a.w * c.y + a.y * c.w + a.z * c.x - a.x * c.z,
                        a.w * c.z + a.z * c.w + a.x * c.y - a.y * c.x};
    const float w = a.w * c.w - a.x * c.x - a.y * c.y - a.z * c.z;
    *axis = {};
    if (std::fabs(w) <= .995f) {
        const float length = std::sqrt(scene::Dot(r, r));
        if (length > 0) *axis = r * ((w < 0 ? -1.f : 1.f) / length);
    }
}

void CSoldier::DropWeapon(const scene::Mat4* previous, float dt) {
    CWeapon* weapon = weapons[0];
    // (a weapon already on the ground keeps its body: the port's Down also runs for 4 -> 6)
    if (!weapon || !world || weapon->node < 0 || weapon->dropped) return;
    const scene::Mat4 matrix = world->World(weapon->node);  // GetWorldMatrixSlow
    weapon->StopFireSound(false);
    // vtables 0xe4 / 0x4c: off the gun joint, the world matrix as its local one
    world->Detach(weapon->node);
    world->SetLocal(weapon->node, matrix);
    weapon->dropped = true;
    // CreateBox(weapon, 15, null, 0.5, 0.4) 0x184c20: half extents 0.8 / 0.6 / 0.8 of the object's bounding values
    // (+0x60..+0x68), the box at the object's matrix, sphere inertia (motion type 2: the largest diagonal value),
    // friction 0.5, restitution 0.4, angular damping 0.05; in the ragdoll's collision group (it never touches its owner)
    const auto& dims = world->NodeAt(weapon->node).dims;
    LevelHavokShape box;
    box.halfExtents = {dims[0] * .8f, dims[1] * .6f, dims[2] * .8f};
    if (weapon->droppedBody.LoadBody(box, 15, matrix)) {
        weapon->droppedBody.worldCast = true;
        auto& part = weapon->droppedBody.parts.front();
        const float inverse = std::min({part.inverseInertia.x, part.inverseInertia.y, part.inverseInertia.z});
        part.inverseInertia = {inverse, inverse, inverse};
        part.friction = .5f;
        part.restitution = .4f;
        part.filter = CHavokManager::Filter(CHavokManager::kRagdollGroup, 0);
        part.angularDamping = .05f;  // the construction info's 0.05 (Havok's default angular damping; linear 0)
        part.material = -1;          // the box shape's user data (+8) is 0: no impact sound (CFSWCollisionListener)
        auto& motion = weapon->droppedBody.motion.front();
        if (previous) {
            // the axis goes to SetAngularVelocity as it is (its xyz; the rate in w is not used), plus 1 about y
            scene::Vec3 axis;
            CalcVelocities(*previous, matrix, dt, &motion.linear, &axis);
            motion.angular = axis + scene::Vec3{0, 1, 0};
        }
        weapon->droppedBody.Wake();
        MMI::BootLog("DropWeapon: %08x box %.3f %.3f %.3f at %.2f %.2f %.2f v %.2f %.2f %.2f", aiSoldier ? aiSoldier->name : 0u,
                     box.halfExtents.x, box.halfExtents.y, box.halfExtents.z, matrix.m[3][0], matrix.m[3][1],
                     matrix.m[3][2], motion.linear.x, motion.linear.y, motion.linear.z);
    }
    // CSceneManager::AddSceneObject(weapon, 4)
    CSceneManager::Get()->AddSceneObject(*world, weapon->node, 4);
    CSceneManager::Get()->SyncScene(*world);
}

void CSoldier::GrabWeapon(CWeapon* weapon) {
    if (!world) return;
    CWeapon* hand = weapons[0];
    const auto pickUp = [&](CWeapon* w) {
        if (!w || !w->dropped) return;
        CSceneManager::Get()->RemoveObject(*world, w->node);
        w->droppedBody = CRagdoll{};
        w->dropped = false;
    };
    pickUp(weapon);
    if (!weapon) {
        pickUp(hand);
        weapon = hand;
    } else if (hand != weapon) {
        EquipWeapon(weapon);
    }
    if (!weapon || weapon->node < 0) return;
    MMI::BootLog("GrabWeapon: %08x", aiSoldier ? aiSoldier->name : 0u);
    // identity local, ChangeOwner (the gun joint), +0x18 bits 32 and 35 cleared
    if (world->NodeAt(weapon->node).parent >= 0) world->Detach(weapon->node);
    world->SetLocal(weapon->node, scene::Mat4{});
    weapon->ChangeOwner(*world, this);
}

bool CSoldier::PickUp(CSoldier& other, Approach approach) {
    if (carried || other.carrier || !set || !other.set || &other == this ||
        (other.bodyState != 4 && other.bodyState != 6)) return false;
    // CAITeamPickupAction::Update 0x277ba0 and CCinematic::MoveAid 0x17d280.
    static constexpr const char* clips[] = {"sld1_stdN_toCarrySecure", "sld1_stdE_toCarrySecure",
                                            "sld1_stdS_toCarrySecure", "sld1_stdW_toCarrySecure"};
    const bool flip = other.world && other.effectors[0] >= 0 && other.world->World(other.effectors[0]).m[0][1] > 0;
    return QueuePickup(other, clips[size_t(approach)], flip);
}

bool CSoldier::PickUpForCinema(CSoldier& other) {
    return PickUp(other, Approach::South);
}

bool CSoldier::QueuePickup(CSoldier& other, const char* approach, bool flip) {
    const char* const names[] = {approach, flip ? "sld1_carrySecure_flip" : "sld1_carrySecure_toAid",
                                 other.bodyState == 6 ? "sld1_aid_death_toSecure" : "sld1_aid_lives_toSecure",
                                 "sld1_aid_toCarryKnl", "sld1_carryKnl_idle"};
    std::vector<AnimRef> clips;
    for (auto* name : names) {
        const int i = set->Find(CalcStrCRC(name));
        const auto* clip = i >= 0 ? &set->anims[size_t(i)] : AidClip(CalcStrCRC(name));
        if (!clip) return false;
        clips.push_back({clip, 0});
    }
    MMI::BootLog("PickUp: %08x", aiSoldier ? aiSoldier->name : 0u);
    carried = &other;
    other.carrier = this;
    other.bodyBlendTime = -1;
    ClearQueue();
    // Both sequences walk in from the fitted point using the clip's root motion.
    for (size_t i = 0; i + 1 < clips.size(); ++i)
        QueueAnim(HumanAnim::CUSTOM, IDLE_NONE, 0, 0, clips[i], {}, 0, 1, 1);
    idleReq = IDLE_KNL_CARRY;
    QueueAnim(HumanAnim::IDLE, idleReq, 0, 0, clips.back(), {}, 0, 1, 1);
    return true;
}

bool CSoldier::Deliver() {
    return IsIdle(IDLE_KNL_CARRY) && LowerBody("sld1_carrySecure_toStd_S");
}

// TreatAction 0x267d78. Down retired the normal animation queue.
void CSoldier::Revive() {
    ragdoll.Deactivate();
    bodyBlendTime = -1;
    bodyReleased = false;
    bodyState = 0;
    ClearQueue();
    idleReq = IDLE_STD;
    if (!tables || !set) return;
    const auto name = CalcStrCRC("sld1_aided_toStd");
    const int index = set->Find(name);
    const auto* clip = index >= 0 ? &set->anims[size_t(index)] : AidClip(name);
    if (clip) QueueAnim(HumanAnim::CUSTOM, IDLE_NONE, 0, 0, {clip, 0}, {}, 0, 1, 1);
    QueueAnim(HumanAnim::IDLE, IDLE_STD, 0, 0, tables->transitions[IDLE_STD][IDLE_STD][0], {}, 0, 1, 1);
}

bool CSoldier::LowerBody(const char* riseName) {
    if (!set || !tables || !carried) return false;
    const int lower = set->Find(CalcStrCRC("sld1_carryKnl_toCarrySecure"));
    const int rise = set->Find(CalcStrCRC(riseName));
    if (lower < 0 || rise < 0) return false;
    ClearQueue();
    for (int i : {lower, rise})
        QueueAnim(HumanAnim::CUSTOM, IDLE_NONE, 0, 0, {&set->anims[size_t(i)], 0}, {}, 0, 1, 1);
    idleReq = IDLE_STD;
    QueueAnim(HumanAnim::IDLE, idleReq, 0, 0, tables->transitions[IDLE_STD][IDLE_STD][0], {}, 0, 1, 1);
    return true;
}

// CSoldier::Tick 0x1135d0 calls UpdateBody 0x112ea0 on the patient.
// This keeps the relative update order of the helper and the ragdoll.
void CSoldier::UpdateBody(float dt) {
    if (carrier && !carrier->queue.empty() && carrier->tables) {
        const auto& h = carrier->queue.front();
        auto bodyClip = [&](AnimRef clip) -> const scene::Animation* {
            if (!clip) return nullptr;
            if (auto* entry = carrier->tables->FindBody(clip.anim->nameCrc); entry && entry->body)
                return entry->body;
            for (auto* name : {"sld1_aid_lives_toSecure", "sld1_aid_death_toSecure", "sld1_carrySecure_flip", "sld1_aid_toCarryKnl"}) {
                if (CalcStrCRC(name) != clip.anim->nameCrc) continue;
                return AidClip(CalcStrCRC((std::string(name) + "_body").c_str()));
            }
            return nullptr;
        };
        if (auto* clip = bodyClip(h.anim)) {
            // SetIsBody 0x112458. Preserve the world pose when the patient
            // changes origin. Only bone 1 is relative to the actor root.
            const bool entering = bodyBlendTime < 0;
            // (the port: a carry starts from the synced pose, not from where the local bodies have drifted since)
            if (entering && RagdollDrivesBones() && ragdoll.HasSyncedPose()) {
                ragdoll.SnapToSyncedPose();
                ragdoll.SetBonesToRB(*world, nullptr, &curPos);
            }
            scene::Mat4 first;
            if (entering && bones.size() > 1 && bones[1] >= 0)
                first = world->World(bones[1]);
            curAngle = carrier->curAngle;
            SetCurrPosition(carrier->curPos);
            const auto root = world->World(node);
            if (entering) {
                ReadBodyPose(*this, oldPose);
                scene::Mat4 inverse;
                if (oldPose.size() > 1 && bones.size() > 1 && bones[1] >= 0 && scene::Inverse(root, &inverse)) {
                    const auto local = scene::Mul(first, inverse);
                    oldPose[1] = {local.Translation(), scene::QuatFromMatrix(local)};
                }
                bodyBlendTime = 0;
            }
            const float phase = h.duration > 0 ? h.time / h.duration : 0;
            scene::EvaluatePose(*set, *clip, bodyClip(h.anim2), phase, h.blend, &oldPose, bodyBlendTime * 4, &pose);
            EvaluateVisualPose();
            if (!set->visualClips.empty())
                scene::EvaluatePose(*set, *set->Visual(clip), set->Visual(bodyClip(h.anim2)), phase, h.blend,
                                    &oldPose, bodyBlendTime * 4, &visualPose);
            if (bodyBlendTime < .25f) bodyBlendTime += dt;
            if (clip->tracks.size() > 1) {
                const auto& track = clip->tracks[1];
                lodPos = scene::TransformPoint(scene::TrackPosition(track, 0) * (1 - phase) +
                                               scene::TrackPosition(track, 1) * phase, root);
            }
            ApplyPose(*world);
            UpdateBound();
            return;
        }
    }
    // SetIsBody 0x112458 leaves +0x650 set on release: Update 0x11b680's ragdoll branch then skips SetBonesToRB, so
    // the released body keeps the paired clip's last pose and place (no fall, no bounce) until a new ActivateRagdoll.
    // The carrier link can outlive the paired track while the helper stands up.
    if (bodyBlendTime >= 0) {
        bodyBlendTime = -1;
        bodyReleased = true;
        MMI::BootLog("SetIsBody(false): %08x released at %.2f %.2f %.2f", aiSoldier ? aiSoldier->name : 0u, curPos.x,
                     curPos.y, curPos.z);
    }
}

void CSoldier::UpdateCasualty(float dt) {
    // SetIsBody 0x112458 leaves +0x214 alone. The solver keeps its bodies even
    // while UpdateBody supplies the visible pose. SetBonesToRB 0x14f0a8
    // skips inactive parts and Update 0x11b680 skips the call after release.
    if (!carrier && bodyBlendTime >= 0) UpdateBody(dt);
    if (!ragdoll.motion.empty()) {
        // The step, the death shapes, the first impulse and SetBonesToRB are the cosmetic step's
        // (UpdateCosmeticRagdolls, after the objects). While the bodies drive the bones the synced position stays
        // (the original took curPos, lodPos and the pose from the bodies here; it also let an awake body drive the
        // bones of a body being carried, which here the carry clip always does).
        ragdollStepDue = true;
        if (ragdollSeen != ragdoll.Activation()) CaptureRagdollState();  // (activated outside ActivateRagdoll)
        if (RagdollDrivesBones()) {
            DropVisualPose();
            UpdateHuman(dt, false);
            return;
        }
    }
    if (!bodyReleased && bodyBlendTime < 0) lodPos = curPos;
    UpdateHuman(dt, true);
    UpdateBound();
}

void CHuman::CaptureRagdollState() {
    ragdollSeen = ragdoll.Activation();
    ragdollHead = world && effectors[0] >= 0 ? world->World(effectors[0]).Translation() : curPos;
}

static bool longRagdollSteps = false;  // (this tick's, UpdateCosmeticRagdolls)
static void StepRagdoll(CRagdoll& ragdoll, float dt) {
    const auto& level = *CHavokManager::Get();
    if (longRagdollSteps) return ragdoll.Step(level, dt);
    for (int i = 0, n = CRagdoll::Steps(); i < n; ++i) ragdoll.Step(level, CRagdoll::StepTime(dt));
}

// The cosmetic step of a civilian's ragdoll (CCivilian::Update 0x102f10's ragdoll branch without its synced half)
void CHuman::UpdateRagdoll(float dt) {
    if (!std::exchange(ragdollStepDue, false) || !world || ragdoll.motion.empty()) return;
    StepRagdoll(ragdoll, dt);
    ragdoll.UpdateDeathShapes(*CHavokManager::Get(), dt);
    if (!RagdollDrivesBones() || ragdoll.BonesInPlace(*world, curPos) || !ragdoll.SetBonesToRB(*world, nullptr, &curPos))
        return;
    ReadBodyPose(*this, pose);
    if (ragdoll.Sleeping()) ragdoll.NoteBones(*world, curPos);
}

// CSoldier::Update 0x11b680's ragdoll step, death shapes, first impulse and SetBonesToRB 0x14f0a8 (the bones the
// camera sees; the origin stays at the synced position)
void CSoldier::UpdateRagdoll(float dt) {
    if (!std::exchange(ragdollStepDue, false) || !world || ragdoll.motion.empty()) return;
    StepRagdoll(ragdoll, dt);
    ragdoll.UpdateDeathShapes(*CHavokManager::Get(), dt);
    if (!bodyReleased) ragdoll.ApplyInitialImpulse(*world);
    // A body at rest keeps its bones, which also lets the view keep what it has prepared of them.
    if (!RagdollDrivesBones() || ragdoll.BonesInPlace(*world, curPos) || !ragdoll.SetBonesToRB(*world, nullptr, &curPos))
        return;
    ReadBodyPose(*this, pose);  // (the locals the draw applies)
    UpdateBound();
    if (ragdoll.Sleeping()) ragdoll.NoteBones(*world, curPos);
}

bool CHuman::ApplyRagdollPose(const std::vector<scene::Mat4>& bodies, uint32_t activation, bool carryReady) {
    // (the log tells whether this machine's own bodies were elsewhere: the host's pose on a guest)
    const bool local = ragdoll.motion.size() == bodies.size() &&
                       std::equal(ragdoll.motion.begin(), ragdoll.motion.end(), bodies.begin(),
                                  [](const CRagdoll::Motion& m, const scene::Mat4& w) {
                                      return std::memcmp(&m.world, &w, sizeof w) == 0;
                                  });
    if (!world || !ragdoll.ApplySyncedPose(bodies, activation, carryReady)) return false;
    // SetBonesToRB 0x14f0a8 from the synced pose, as CSoldier::Update took the place from a body at rest
    if (RagdollDrivesBones() && ragdoll.SetBonesToRB(*world, &lodPos)) {
        lastPos = curPos;
        curPos = world->World(node).Translation();
        ReadBodyPose(*this, pose);
        CaptureRagdollState();
    }
    MMI::BootLog("ragdoll pose: %08x act %u %s at %.3f %.3f %.3f%s", node >= 0 ? world->NodeAt(node).nameCrc : 0u,
                 activation, carryReady ? "carry" : "rest", curPos.x, curPos.y, curPos.z, local ? "" : " (snapped)");
    return true;
}

namespace {
const std::vector<CHuman*>* sRagdollHumans = nullptr;
}

void SetRagdollHumans(const std::vector<CHuman*>* humans) { sRagdollHumans = humans; }

bool ApplyRagdollPoseOrder(uint32_t human, uint32_t activation, bool carryReady, const std::vector<scene::Mat4>& pose) {
    if (!sRagdollHumans || human >= sRagdollHumans->size()) return false;
    (*sRagdollHumans)[human]->ApplyRagdollPose(pose, activation, carryReady);
    return true;  // (a stale pose is no error: both machines drop it on the same turn)
}

void UpdateCosmeticRagdolls(const std::vector<CHuman*>& humans, float dt, bool longSteps) {
    longRagdollSteps = longSteps;
    for (CHuman* human : humans) human->UpdateRagdoll(dt);
    // Online the host publishes for both machines (the guest's own bodies only show); a replay of an online
    // mission is the host's stream, so the replaying machine publishes as the host did.
    const bool ordered = coop::Lockstep() || coop::mode == coop::Mode::Replay;
    if (coop::Lockstep() && !coop::Hosting()) return;
    for (size_t i = 0; i < humans.size(); ++i) {
        CHuman& human = *humans[i];
        const auto kind = human.ragdoll.TakePublication();
        if (kind == CRagdoll::Publish::None) continue;
        const bool carry = kind == CRagdoll::Publish::Carry;
        const auto pose = human.ragdoll.PoseWorlds();
        if (!ordered) {
            human.ApplyRagdollPose(pose, human.ragdoll.Activation(), carry);
            continue;
        }
        auto order = coop::EncodeRagdollPose(uint32_t(i), human.ragdoll.Activation(), carry, pose);
        if (!order.empty()) coop::Queue(std::move(order));
    }
}

// CPhysicalCharacter::Evolve 0x30dab0. Use the cell cached before the
// animation step. The new root may already be inside a prop's footprint.
// The neck shares the first pass's contact normals and shifts the root.
void CSoldier::UpdateCharacterBox() {
    auto* havok = CHavokManager::Get();
    // +0x214 (the ragdoll active) or no US AI soldier or another time scale: RemoveEntity
    if (RagdollActive() || !aiSoldier || aiSoldier->side != 0 || CPhysicsManager::TimeScale() != 0.1f) {
        if (characterBox >= 0) havok->RemoveCharacterBox(characterBox);
        characterBox = -1;
        return;
    }
    const auto head = GetHeadPos();
    if (characterBox < 0) {
        characterBox = havok->CreateKeyFramedCharacterBox(.15f, head, curPos);
        MMI::BootLog("character box: %08x at %.2f %.2f %.2f", aiSoldier->name, curPos.x, curPos.y, curPos.z);
        return;
    }
    havok->SetCharacterBoxPosition(characterBox, (head + curPos) * .5f);
}

bool CSoldier::ResolveClosedEdges() {
    if (!aiSoldier || !groundSnap) return false;
    constexpr float radius = 0.3f;
    auto* map = CAICellmap::Get();
    CAICellmap::Normals normals;
    auto pos = curPos;
    const auto resolve = [&](const scene::Vec3& centre, float r) {
        scene::Vec3 freed;
        if (map->FreeCircleFromClosedEdges(centre, r, &freed, aiSoldier->cacheCell,
                                           &normals, false, aiSoldier->team != nullptr)) {
            pos.x += freed.x - centre.x;
            pos.z += freed.z - centre.z;
        }
    };
    resolve(curPos, radius);
    if (world && effectors[0] >= 0) {
        const auto neck = world->World(effectors[0]).Translation();
        const auto delta = neck - pos;
        if (delta.x * delta.x + delta.z * delta.z > radius * radius) resolve(neck, radius * 0.5f);
    }
    if (pos.x == curPos.x && pos.z == curPos.z) return false;
    SetCurrPosition(pos);
    return true;
}

// The path search leaves gaps open that are narrower than the circle (0.3 between two crates of Chapter 11). A frame of
// the original is two to four fields (1/50 s): the man goes to and fro at such a gap until one of these long steps ends
// far enough in for the edges to push him out on the other side. Steps at 60 a second never do. So for a man whom the
// edges have held for half a second they count as rarely as in the original, every 1/15 s.
void CSoldier::StepPastEdges(float dt) {
    constexpr float step = 1 / 15.f;
    const float x = curPos.x - heldAt.x, z = curPos.z - heldAt.z;
    const bool moved = x * x + z * z > 0.3f * 0.3f;
    if (moved) heldAt = curPos;
    if (longSteps) {
        edgeTime += dt;
        if (edgeTime < step - 0.0001f) return;
        edgeTime = 0;
        const bool pushed = ResolveClosedEdges();
        if ((moved && !pushed) || curWaypoint < 0) longSteps = false, heldFor = 0;
        return;
    }
    const bool pushed = ResolveClosedEdges();
    heldFor = moved || !pushed || curWaypoint < 0 ? 0 : heldFor + dt;
    if (heldFor > 0.5f && dt < step - 0.0001f) longSteps = true, edgeTime = 0;
}

void CSoldier::EvolveCharacter(float dt) {
    scene::Vec3 pos = curPos;
    const bool prone = aiSoldier && aiSoldier->IsProne();
    if (!grounded) {
        fallMomentum += -10.0f * dt;  // mass * -10 * dt, divided by the mass again for the speed
        pos.y += fallMomentum * dt;
    } else {
        fallMomentum = 0;
    }
    // CPhysicalCharacter::Evolve 0x30dab0: moving dynamic cells in the AI manager (+0xb8) set the sticky
    // sEvolveEveryStep (above), which skips both early outs. (not ported: the first 301 frames of a level, which
    // always evolve: the port's soldiers are placed on the ground by SetInitialPosition; the push out of the moving
    // cells' edges (FreeCircleFromDynamicCellList over +0xb4))
    if (!CAIManager::Get()->MovingDynamicCells().empty()) sEvolveEveryStep = true;
    const auto moved = physicsPosition - curPos;
    if (!sEvolveEveryStep && prone == evolvedProne && scene::Dot(moved, moved) < 0.001f * 0.001f) {
        physicsPosition = curPos;
        return;
    }
    if (!IsTransition()) evolvedProne = prone;
    scene::Vec3 from{pos.x, pos.y + 0.6f, pos.z}, to{pos.x, pos.y - 0.5f, pos.z};
    if (prone && world) {
        if (const int cog = world->Find(node, CalcStrID("sld1_ct_cog")); cog >= 0) {
            const auto c = world->World(cog).Translation();
            from.x = to.x = c.x;
            from.z = to.z = c.z;
        }
    }
    scene::Vec3 hit;
    const bool ground = CPhysicsManager::TraceLineNoDyn(from, to, &hit, nullptr, false) ||
                        CPhysicsManager::TraceLine(from, to, &hit, nullptr, false, false);
    bool clamped = false;
    if (ground) {
        float dy = hit.y - pos.y;
        if (0.02f < std::fabs(dy)) {
            dy = dy < 0 ? -0.02f : 0.02f;
            clamped = true;
        }
        grounded = true;
        pos.y += dy;
    }
    const auto step = physicsPosition - pos;
    if (!sEvolveEveryStep && scene::Dot(step, step) < 0.001f * 0.001f) return;
    SetCurrPosition(pos);
    StepPastEdges(dt);
    if (!ground && groundMisses++ > 2) {
        grounded = false;
        groundMisses = 0;
    }
    if (!clamped) physicsPosition = curPos;
}

// The port's object loop stands for GameSimWorld::PhysicsUpdate 0x16a5a0 (only for a step above 0.0001) ->
// CPhysicalWorld::Evolve 0x30fa70, which steps a character only with CCFSoldierPhysics +0x120 set (Activate) ->
// CCFSoldierPhysics::Evolve 0x120710 -> the soldier's update 0x11b680 (vtable 0x21c): Tick,
// CHuman::UpdateHuman(dt, true), CHuman::UpdateBound, then UpdateFiring before character collision.
// Update 0x11b680 with the ragdoll active (+0x210 / +0x214), before its step: a US soldier on a team whose body
// (+0x43c) lies inside one of the AI manager's moving dynamic cells (ContainsPointIncInactive) adds the time; a
// second in all sets the script manager's manual trigger DEATHHACK (the mission's lose condition); none: back to 0.
void CSoldier::UpdateDeathHack(float dt) {
    bool inside = false;
    const auto& moving = CAIManager::Get()->MovingDynamicCells();
    if (!moving.empty() && aiSoldier && aiSoldier->side == 0 && aiSoldier->team) {
        for (const auto& m : moving) {
            if (!m.cell->ContainsPointIncInactive(lodPos)) continue;
            inside = true;
            deathHackTime += dt;
            if (1.0f <= deathHackTime) {
                MMI::BootLog("DEATHHACK: %08x under a moving prop for %.2f s", aiSoldier->name, deathHackTime);
                script::CScriptManager::Get()->SetManualTrigger(true, CalcStrCRC("DEATHHACK"));
            }
        }
    }
    if (!inside) deathHackTime = 0;
}

void CSoldier::Update(float dt) {
    if (!(dt > 0.0001f) || !physicsActive) return;
    if (RagdollActive()) UpdateDeathHack(dt);
    // Update 0x11b680. A released body stays on the ragdoll branch (+0x214) even if
    // the patient still has an animation queued when the helper leaves.
    const bool activeBody = carrier || bodyBlendTime >= 0 || RagdollActive();
    if ((bodyState == 4 && (activeBody || queue.empty())) || (bodyState == 6 && activeBody)) {
        UpdateCasualty(dt);
        // (0x11b9d4: a dead soldier's update ends after UpdateBound, before the box)
        if (bodyState != 6) UpdateCharacterBox();
        return;
    }
    Tick(dt);
    FSW_VITA_TICK(Human, UpdateHuman(dt, true));
    FSW_VITA_TICK(Bounds, UpdateBound());
    if (bodyState != 6) {
        UpdateFiring(dt);
        UpdateCharacterBox();
    }
    if (groundSnap) FSW_VITA_TICK(Evolve, EvolveCharacter(dt));
    if (IsMoving()) CPropManager::Get()->InteractWithSoldier(curPos);
}

int CHuman::AISide() const { return aiSoldier ? aiSoldier->side : 0; }

std::shared_ptr<CSoundSource> CHuman::GetSoundSource() {
    auto* engine = CSoundEngine::Get();
    if (dynamic_cast<CSoldier*>(this) && bodyState < 3 && AISide() != 1) {
        if (!soundSource) soundSource = engine->Get3DSource();
        soundSource->position = world && effectors[0] >= 0 ? world->World(effectors[0]).Translation() : GetHeadPos();
        return soundSource;
    }
    ReleaseSoundSource();
    return engine->GetTemp3DSource(GetHeadPos());
}

// ---- CCivilian (C:/FSW/FSW/Objects/Soldiers/CCivilian.cpp)
// (CCivilian::SetInitialPosition 0x102de0 casts the same ray down but then sets the position it was given: the
// record's height stays)
void CCivilian::InitInstance(ZeroWorld& w, const LevelCharacter& r) {
    CHuman::InitInstance(w, r.nameCrc, r.meshCrc, CalcStrCRC("civilian"));
    // InitInstance 0x102580 uses a case-insensitive substring of the mesh name.
    if (const char* mesh = InvertCRC(r.meshCrc)) {
        std::string name(mesh);
        for (char& c : name) c = char(std::tolower(static_cast<unsigned char>(c)));
        female = name.find("fm") != std::string::npos;
    }
    w.SetLocal(node, r.matrix);
    curPos = lastPos = lodPos = r.matrix.Translation();
    curAngle = Zero_atan2(r.matrix.m[2][0], r.matrix.m[2][2]);
    Posture(Stand);
    // InitInstance 0x102580 clears the mesh bound before attaching the head.
    auto& root = w.NodeAt(node);
    root.dims[0] = root.dims[1] = root.dims[2] = root.radius = 0;
    SetAnimHead(w, r.headCrc);
    // new CAISoldier(+0x40, this) + Setup(role 0, side +0x4c); AddSoldier(.., team 0: the actor list)
    CAIManager* ai = CAIManager::Get();
    aiSoldier = ai->NewSoldier(r.nameCrc, nullptr, 0, int(r.side), this);
    ai->AddSoldier(aiSoldier, 0);
    // CScript::CreateScript(+0x50 class, +0x40 name, the actor, +0x54 active) as the soldier's InitInstance does
    if (r.scriptCrc) script::AttachHumanScript(aiSoldier, r.active, r.scriptCrc);
    if (r.active) Activate();
    else DeActivate();
    SetupCollBones(w);  // (0x102580: the same table as the soldier's, after Activate / DeActivate)
    CSceneManager::Get()->AddSceneObject(w, node, 0xe);
    SetupHeadsAndWeaponLods(w);
}

// CCivilian::InitTables 0x100178 and Tick 0x100c08. The three civilian
// postures have their own indices independent of the soldier table.
const scene::Animation* CCivilian::Clip(const char* key) const {
    const int i = set ? set->Find(CalcStrCRC(key)) : -1;
    if (i < 0) return nullptr;
    const auto& a = set->anims[size_t(i)];
    return a.tracks.size() >= 2 && a.duration > 0 ? &a : nullptr;
}

void CCivilian::Play(int mode, const char* key, int idle) {
    if (const auto* a = Clip(key)) {
        ClearQueue();
        QueueAnim(mode, idle, 0.5f, 0, {a, 0}, {}, 0, 1, 1);
    }
}

// CreateTransition 0x100748. Both non-standing postures have Stand as their parent.
// The stand-to-kneel branch queues the idle directly, unlike stand-to-cower.
void CCivilian::QueuePosture(int from, int to, float blend, float angle) {
    if (to < Stand || to > Kneel) return;
    auto append = [&](int mode, int posture, const char* key) {
        if (const auto* a = Clip(key)) {
            QueueAnim(mode, posture, blend, 0, {a, 0}, {}, 0, 1, 1);
            blend = 0;
        }
    };
    const auto turn = SelectIdleTurn(angle);
    if (from == Stand && to == Stand && turn.first) {
        // InitTables 0x100178, s_Transitions[Stand][Stand].
        static constexpr const char* names[] = {nullptr, "civ_std_turn", "civ_std_toStd_W", "civ_std_toStd_E",
                                                "civ_std_toStd_S_CCW", "civ_std_toStd_S_CW"};
        const auto* first = Clip(names[turn.first]);
        const auto* second = Clip(names[turn.second]);
        if (first && second) {
            QueueAnim(HumanAnim::TURN, Stand, blend, 0, {first, 0}, {second, 0}, turn.weight, 1, 1);
            blend = 0;
        }
    } else if (from != to || turn.first) {
        if (from == Cower || from == Kneel) {
            append(HumanAnim::TRANSITION, Stand, from == Cower ? "civ_cwr_toStd_N" : "civ_knl_toStd");
            QueuePosture(Stand, to, 0, angle);
            return;
        }
        if (to == Cower) {
            QueuePosture(Stand, Stand, blend, angle);
            blend = 0;
            append(HumanAnim::TRANSITION, Cower, "civ_std_toCwr_N");
        }
    }
    if (!queue.empty() && queue.back().mode == HumanAnim::IDLE && queue.back().idle == to && !blend) return;
    append(HumanAnim::IDLE, to, to == Stand ? "civ_std_idle0" : to == Cower ? "civ_cwr_idle0" : "civ_knl_idle");
}

bool CCivilian::QueueCustomAnim(const char* name, int from, int to, bool blendIn, bool blendOut, float* duration) {
    if (IsMoving()) return false;
    const auto* clip = Clip(name);
    if (!clip) {
        const auto* bank = CCinematicManager::Get()->CustomAnims(true);
        if (!bank) return false;
        const auto crc = CalcStrCRC(name);
        for (const auto& a : *bank)
            if (a.nameCrc == crc && a.duration > 0 && a.tracks.size() >= 2) {
                clip = &a;
                break;
            }
    }
    if (!clip) return false;
    if (duration) *duration = clip->duration;
    if (!queue.empty()) QueuePosture(queue.back().idle, from, 0);
    QueueAnim(HumanAnim::CUSTOM, from, blendIn ? 1.0f : 0.0f, blendOut ? 1.0f : 0.0f, {clip, 0}, {}, 0, 1, 1);
    QueuePosture(to, to, 0);
    return true;
}

void CCivilian::Posture(int idle) {
    idleReq = idle;
    if (idle == Cower && IsIdle(Cower)) return;
    if (idle == Cower) Play(HumanAnim::TRANSITION, "civ_std_toCwr_N", idle);
    else Play(HumanAnim::IDLE, idle == Kneel ? "civ_knl_idle" : "civ_std_idle0", idle);
}

namespace {
// InitTables 0x100178. Backwards counterclockwise starts are absent (double the west turn).
struct CivilianGait {
    const char* start[4];
    const char* travel[2];
    const char* stop[2];
};
constexpr CivilianGait kCivilianGaits[] = {
    {{"civ_std_toWlkRt_N_turn5", "civ_std_toWlkRt_W", "civ_std_toWlkRt_E", "civ_std_toWlkRt_S_CW"},
     {"civ_wlkRt_trav", "civ_wlkFemRt_trav"}, {"civ_wlkRt_toStd_N", "civ_wlkRt_toCwr_N"}},
    {{"civ_std_toRunRt_N_turn5", "civ_std_toRunRt_W", "civ_std_toRunRt_E", "civ_std_toRunRt_S_CW"},
     {"civ_runRt_trav", "civ_runFemRt_trav"}, {"civ_runRt_toStd_N", "civ_runRt_toCwr_N"}},
    {{"civ_std_toRunCovRt_N_turn5", "civ_std_toRunCovRt_W", "civ_std_toRunCovRt_E", "civ_std_toRunCovRt_S_CW"},
     {"civ_runCovRt_trav", "civ_runCovFemRt_trav"}, {"civ_runCovRt_toStd_N", "civ_runCovRt_toCwr_N"}}
};

int CivilianStart(const CCivilian& body, const CivilianGait& gait, float angle) {
    if (std::fabs(angle) < .7853982f) return 0;
    if (angle < 0) return 1;
    return angle > 2.3561945f && body.Clip(gait.start[3]) ? 3 : 2;
}

float CivilianTravel(const scene::Animation& a) {
    const auto& root = a.tracks.front();
    const auto d = scene::TrackPosition(root, 1) - scene::TrackPosition(root, 0);
    return std::sqrt(scene::Dot(d, d));
}
}  // namespace

// CalcETA 0x104628 uses the base stride even for the alternate travel cycle.
float CCivilian::CalcETA(const scene::Vec3& to, int move) const {
    if (unsigned(move) > CoverRun) return 0;
    const auto& gait = kCivilianGaits[move];
    const auto delta = to - curPos;
    const float angle = SubtractAngles(curAngle, Zero_atan2(delta.x, delta.z));
    const auto* start = Clip(gait.start[CivilianStart(*this, gait, angle)]);
    const auto* stride = Clip(gait.travel[0]);
    if (!start || !stride) return 0;
    const float speed = CivilianTravel(*stride) / stride->duration;
    const float distance = std::sqrt(delta.x * delta.x + delta.z * delta.z);
    return speed > 0 ? start->duration + (distance - CivilianTravel(*start)) / speed : 0;
}

// CCivilian::SetPath 0x101658. Paths include the current position.
bool CCivilian::SetPath(const std::vector<scene::Vec3>& points, int move, int idle, const scene::Vec3& dir, bool) {
    if (bodyState >= 4 || IsMoving()) return false;
    path.clear();
    curWaypoint = -1;
    auto prev = curPos;
    float total = 0;
    for (const auto& point : points) {
        auto d = point - prev;
        d.y = 0;
        const float length = std::sqrt(scene::Dot(d, d));
        total += length;
        path.push_back({point, d * (length == 0 ? 0.0f : 1.0f / length), total});
        prev = point;
    }
    // The short path still requests an idle and facing (virtuals 0x100bb0, 0x108970).
    if (total < 0.05f) {
        if (idle != IDLE_NONE) idleReq = idle;
        SetOrientation(dir);
        return false;
    }
    if (unsigned(move) > CoverRun || queue.empty() || !Clip(kCivilianGaits[move].travel[female])) return false;
    for (auto& point : path) point.dist = total - point.dist;
    moveReq = move;
    moveDir = Zero_atan2(dir.x, dir.z);
    stopIdleReq = idle;
    curWaypoint = 0;
    const int from = queue.back().idle;
    if (from == Cower || from == Kneel) {
        idleReq = Stand;
        QueuePosture(from, Stand, 1);
    }
    return true;
}

// StopMoving 0x1022e0. An interrupted start or stride plays its own stop.
// Leave an already queued stop alone when the last waypoint is passed.
void CCivilian::StopMoving() {
    curWaypoint = -1;
    if (!path.empty() && !stopping && !queue.empty()) {
        if (stopIdleReq != IDLE_NONE) idleReq = stopIdleReq;
        const int from = queue.front().idle;
        if (IsIdle()) {
            ClearQueue();
            QueuePosture(from, idleReq, 0);
        } else if (queue.front().mode == HumanAnim::START || queue.front().mode == HumanAnim::MOVE ||
                   queue.back().mode == HumanAnim::START || queue.back().mode == HumanAnim::MOVE) {
            const int end = idleReq == Cower ? Cower : Stand;
            ClearQueue();
            if (const auto* a = Clip(kCivilianGaits[moveReq].stop[end]))
                QueueAnim(HumanAnim::STOP, idleReq, 1, 0, {a, 0}, {}, 0, 1, 1);
            QueuePosture(end, idleReq, 0);
        }
    }
    stopping = false;
    stopIdleReq = IDLE_NONE;
    path.clear();
}

// UpdateMove 0x101990 runs after root motion and pose evaluation. Queue one
// successor each tick, scaling the current and next clips to the remaining path.
void CCivilian::UpdateMove(float dt) {
    AdvanceWaypoints();
    if (curWaypoint < 0) {
        StopMoving();
        return;
    }
    auto& h = queue.front();
    const auto& gait = kCivilianGaits[moveReq];
    const auto& wp = path[size_t(curWaypoint)];
    const auto delta = wp.pos - curPos;
    const float d2 = delta.x * delta.x + delta.z * delta.z;
    if (h.mode == HumanAnim::IDLE) {
        if (stopping) {
            StopMoving();
            return;
        }
        const float angle = SubtractAngles(curAngle, Zero_atan2(delta.x, delta.z));
        // s_TurnAngles 0x4f4b80. West and east also cover absent half-turn clips.
        static constexpr float angles[] = {-.08726647f, 1.5707964f, -1.5707964f, -3.1415927f};
        const int index = CivilianStart(*this, gait, angle);
        const auto* start = Clip(gait.start[index]);
        if (!start) {
            StopMoving();
            return;
        }
        ClearTail();
        QueueAnim(HumanAnim::START, Stand, 1, 0, {start, 0}, {}, 0, -angle / angles[index], 1);
        queue.back().startAngle = angles[index];
        return;
    }
    if (h.mode != HumanAnim::START && h.mode != HumanAnim::MOVE && h.mode != HumanAnim::STOP) return;
    if (d2 > .01f) {
        float step = dt;
        if (h.mode == HumanAnim::START) {
            if (const auto* stride = Clip(gait.travel[0])) {
                const float distance = CivilianTravel(*stride);
                if (distance > 0) step = lastSpeed * dt / (distance / stride->duration);
            }
        }
        const float limit = (moveReq == MOVE_WLK ? 2 : 6) * step;
        Turn(std::clamp(SubtractAngles(Zero_atan2(delta.x, delta.z), h.moveAngle), -limit, limit));
    }
    const float remaining = wp.dist + std::sqrt(d2);
    float travel = std::sqrt(h.transLeft.x * h.transLeft.x + h.transLeft.z * h.transLeft.z);
    if (h.mode != HumanAnim::STOP) {
        const int idle = stopIdleReq == IDLE_NONE ? idleReq : stopIdleReq;
        const int end = idle == Cower ? Cower : Stand;
        const auto* stop = Clip(gait.stop[end]);
        const auto* stride = Clip(gait.travel[female]);
        if (!stop || !stride) {
            StopMoving();
            return;
        }
        SetOrientation(moveDir);
        const float stopDist = CivilianTravel(*stop);
        const float strideDist = CivilianTravel(*stride);
        if (stopDist <= 0 || strideDist <= 0) {
            StopMoving();
            return;
        }
        float span = travel;
        stopping = true;
        for (;;) {
            travel = span + stopDist;
            const float extra = travel - remaining;
            if (extra + stopDist >= 0 && std::fabs(extra) < std::fabs(extra + stopDist)) break;
            if (!(span + strideDist > span)) {
                StopMoving();
                return;
            }
            span += strideDist;
            stopping = false;
        }
        if (stopping) {
            const float out = end != idle ? 1 : 0;
            if (!CheckNextAnim(HumanAnim::STOP, idle, 1, out, {stop, 0}, {})) {
                ClearTail();
                QueueAnim(HumanAnim::STOP, idle, 1, out, {stop, 0}, {}, 0, 1, 1);
                QueuePosture(idle, idle, 0);
            }
        } else if (!CheckNextAnim(HumanAnim::MOVE, IDLE_NONE, 0, 0, {stride, 0}, {})) {
            ClearTail();
            QueueAnim(HumanAnim::MOVE, IDLE_NONE, 0, 0, {stride, 0}, {}, 0, 1, 1);
        }
        idleReq = idle;
        stopIdleReq = IDLE_NONE;
    }
    if (travel > 0 && queue.size() > 1)
        h.moveScale = std::next(queue.begin())->moveScale = remaining / travel;
}

// CCivilian::SetDamageState 0x102470 promotes the down state to
// state 6 and calls ActivateRagdoll 0x104c60 on the transition.
void CCivilian::Down() {
    if (bodyState == 6) return;
    if (world && !ragdoll.parts.empty()) {
        ragdoll.SetRBToBones(*world);
        ragdoll.Track(this);
        // CCivilian::ResetRagdoll 0x104cb0 samples the pose 30 ms ahead.
        if (set && !queue.empty()) Update(.03f);
        ragdoll.CalcDelta(*world, .03f);
        CaptureRagdollState();
        groundSnap = false;
    }
    bodyState = 6;
    ClearQueue();
}

void CCivilian::Update(float dt) {
    if (dt <= 0.0001f || !physicsActive) return;
    FSW_VITA_PART(Civilian);
    if (bodyState == 6 && world && !ragdoll.motion.empty()) {
        // (the step and SetBonesToRB: the cosmetic step, CHuman::UpdateRagdoll; the synced position stays)
        ragdollStepDue = true;
        if (ragdollSeen != ragdoll.Activation()) CaptureRagdollState();
        UpdateHuman(dt, false);
        return;
    }
    if (queue.empty()) {
        UpdateHuman(dt, false);
        if (bodyState != 6) UpdateBound();
        return;
    }
    // SkipIdles 0x100648 runs before the time step and again after removing a clip.
    auto skipIdles = [&] {
        SkipQueuedIdles();
        // ProcessIdle 0x100a00 consumes even a request within the dead zone.
        if (bodyState >= 4 || !IsIdle()) return;
        const float angle = hasRequestedDir ? SubtractAngles(curAngle, requestedDir) : 0;
        hasRequestedDir = false;
        if (queue.front().idle != idleReq || std::fabs(angle) > .01f) {
            QueuePosture(queue.front().idle, idleReq, 1, angle);
            if (queue.size() > 1) RemoveAnim();
        }
    };
    skipIdles();
    auto& h = queue.front();
    const int mode = h.mode;
    const float next = h.time + dt;
    ApplyAnimation(std::min(next, h.duration));
    const bool end = next >= h.duration;
    const float carry = next - h.duration;
    if (end && queue.front().mode == mode) {
        if (queue.size() > 1) {
            RemoveAnim();
            skipIdles();
        } else if (mode == HumanAnim::TRANSITION) {
            Play(HumanAnim::IDLE, "civ_cwr_idle0", Cower);
        } else if (mode == HumanAnim::CUSTOM) {
            Posture(idleReq);
        } else {
            queue.front().time = 0;
            queue.front().inBlend = queue.front().outBlend = 0;
        }
        if (carry > 0 && carry < queue.front().duration) ApplyAnimation(carry);
    }
    EvaluateBody(dt);
    UpdateMove(dt);
    UpdateHuman(dt, true);
    // Update 0x1030e8 refreshes the four effector extents after the pose, until death.
    if (bodyState != 6) UpdateBound();
}

// ---- GameSimWorld::LoadAll 0x1698b0
namespace {
// what LoadAll does with a record type this port does not handle yet
const char* NotPorted(uint32_t tag) {
    switch (tag) {
    case LevelTag("APRP"): return "CAnimProp::CreateAnimProp";
    case LevelTag("BEHV"): return "CBehaviorFactory::CreateScript";
    case LevelTag("BTRG"): return "RenderBounds occlusion";
    case LevelTag("TRIG"): return "trigger parsers";
    case LevelTag("SND2"): return "CAmbientSound";
    default: return nullptr;  // (no case in LoadAll: DCEL, SPRP)
    }
}
}  // namespace

static std::function<CSoldier*(const LevelCharacter&)> sSoldierSpawner;
void SetSoldierSpawner(std::function<CSoldier*(const LevelCharacter&)> spawner) { sSoldierSpawner = std::move(spawner); }
CSoldier* SpawnSoldier(const LevelCharacter& r) { return sSoldierSpawner ? sSoldierSpawner(r) : nullptr; }

CSoldier* GameSimWorld::SpawnSoldier(ZeroWorld& w, const LevelData& d, const LevelCharacter& r) {
    auto s = std::make_unique<CSoldier>();
    s->InitInstance(w, r);
    s->ragdoll.LoadSetup(*s, d);
    CSoldier* made = s.get();
    objects.push_back(std::move(s));
    CSceneManager::Get()->SyncScene(w);
    return made;
}

void GameSimWorld::LoadAll(ZeroWorld& w, const LevelData& d, const std::vector<scene::AnimationSet>* sets) {
    flags = {};
    ambient.clear();
    musicStarted = false;
    SetAnimationSets(sets);
    CHavokManager::Get()->Setup(d.collision);  // (LoadAll's first step: CHavokManager::Setup 0x184110)
    CHavokManager::Get()->SetDescriptors(&d.havokBodies, &d.havokShapes);
    // (PerMissionInit's CEffectsManager::Setup: its world objects, the shell mesh and the scorch decals)
    effects::EffectsManager::Get()->SetupObjects(&w.Scene(), [&w](uint32_t crc) { return w.LoadMesh(-1, crc, false); });
    for (const std::string& n : d.names) CalcStrCRC(n.c_str());
    for (const auto& move : d.actorMoves) script::CScriptManager::Get()->AddActorMove(move);
    std::set<uint32_t> seen;
    auto seam = [&](uint32_t tag, const char* what) {
        ++stats.notPorted;
        if (!seen.insert(tag).second) return;
        char t[5] = {char(tag >> 24), char(tag >> 16), char(tag >> 8), char(tag), 0};
        stats.seams.push_back(std::string(t) + ": " + what);
    };
    for (const LevelEntry& e : d.entries) {
        ++stats.records;
        switch (e.kind) {
        case LevelEntry::World: {
            auto b = std::make_unique<CBuilding>();
            b->InitInstance(w, d.worlds[size_t(e.index)], d.cellMap);
            objects.push_back(std::move(b));
            ++stats.created;
            // CScript::CreateScript(+8, +8, 0, true): the level's script (null when no module registered the name)
            if (const uint32_t sc = d.worlds[size_t(e.index)].scriptCrc) script::CreateScript(sc, true);
            sky::Load_Sky("level.sky");
            sky::Build_Sky();
            break;
        }
        case LevelEntry::Block: {
            const LevelBlock& b = d.blocks[size_t(e.index)];
            const char* name = InvertCRC(b.nameCrc);
            if (name) CSceneManager::Get()->InitBlock(w, name, b.value);
            break;
        }
        case LevelEntry::AnimatedProp: {
            const auto& record = d.animatedProps[size_t(e.index)];
            CPropManager::Get()->AddAnimProp(record);
            std::unique_ptr<CAnimProp> prop;
            if (record.planeCrash) prop = std::make_unique<CPlanecrash>();
            else prop = std::make_unique<CAnimProp>();
            if (prop->InitInstance(w, record)) {
                CPropManager::Get()->RegisterAnimation(*prop);
                objects.push_back(std::move(prop));
                ++stats.created;
            } else {
                seam(e.tag, "CAnimProp mesh unavailable");
            }
            break;
        }
        case LevelEntry::Prop: {
            auto p = std::make_unique<CProp>();
            const size_t first = CHavokManager::Get()->Bodies().size();
            p->InitInstance(w, d.props[size_t(e.index)]);
            p->SetupChassis(d, first, d.props[size_t(e.index)].pinned);
            objects.push_back(std::move(p));
            ++stats.created;
            break;
        }
        case LevelEntry::Soldier: {
            auto s = std::make_unique<CSoldier>();
            s->InitInstance(w, d.soldiers[size_t(e.index)]);
            s->ragdoll.LoadSetup(*s, d);
            objects.push_back(std::move(s));
            ++stats.created;
            break;
        }
        case LevelEntry::NoBehavior:
            break;
        case LevelEntry::OcclusionColour:
            CSceneManager::Get()->occlusionColour = d.occlusionColour;
            break;
        case LevelEntry::StationaryWeapon:
            if (CPropManager::Get()->AddStationaryWeapon(w, d.stationaryWeapons[size_t(e.index)])) ++stats.created;
            else seam(e.tag, "CStationaryWeapon mesh unavailable");
            break;
        case LevelEntry::Flag:
            flags.CreateFlag(w, d.flags[size_t(e.index)]);
            ++stats.created;
            break;
        case LevelEntry::Weapon:
            CPropManager::Get()->AddWeaponDescriptor(w, d.weapons[size_t(e.index)]);
            break;
        case LevelEntry::Civilian: {
            auto c = std::make_unique<CCivilian>();
            c->InitInstance(w, d.civilians[size_t(e.index)]);
            c->ragdoll.LoadSetup(*c, d);
            objects.push_back(std::move(c));
            ++stats.created;
            break;
        }
        case LevelEntry::Spawn: {
            const LevelSpawn& sp = d.spawns[size_t(e.index)];
            script::CScriptManager::Get()->AddSpawnLocator(sp.matrix, sp.nameCrc);
            break;
        }
        case LevelEntry::ManualTrigger:
            script::CScriptManager::Get()->AddManualTrigger(d.manualTriggers[size_t(e.index)]);
            break;
        case LevelEntry::TriggerBox: {
            script::CScriptManager::Get()->AddTriggerBox(d.triggerBoxes[size_t(e.index)]);
            break;
        }
        case LevelEntry::Path: {
            // CMultiPath::ParseAndCreate: the waypoints become locators "waypoint1".. in order
            const LevelPath& lp = d.paths[size_t(e.index)];
            script::CPath p;
            p.crc = lp.nameCrc;
            for (size_t i = 0; i < lp.waypoints.size(); ++i) {
                const scene::Mat4& m = lp.waypoints[i];
                script::CSpawnLocator l;
                l.pos = {m.m[3][0], m.m[3][1], m.m[3][2]};
                l.dir = {m.m[0][0], m.m[0][1], m.m[0][2]};
                l.crc = CalcStrID(("waypoint" + std::to_string(i + 1)).c_str());
                p.locators.push_back(l);
            }
            p.links = lp.links;
            script::CScriptManager::Get()->AddPath(std::move(p));
            break;
        }
        case LevelEntry::Music:
            CInteractiveMusic::Get()->Init(d.musicCue);
            break;
        case LevelEntry::AmbientSound:
            ambient.emplace_back(d.ambientSounds[size_t(e.index)]);
            break;
        case LevelEntry::Wind: {
            // CParticleManager::CreateAmbientWind((degrees + degrees) pi / 360, 0.1)
            const float deg = float(d.winds[size_t(e.index)]);
            effects::ParticleManager::Get()->CreateAmbientWind(((deg + deg) * 3.1415927f) / 360.0f, 0.1f);
            break;
        }
        case LevelEntry::Light: {
            // LGHT: CreateStaticLight (animation 0) or CreateAnimLight(animation, ..., life -1), and LoadAll keeps a
            // reference (the light stays)
            const LevelLight& l = d.lights[size_t(e.index)];
            CSceneManager* sm = CSceneManager::Get();
            CSceneLight* sl = l.anim == 0 ? sm->CreateStaticLight(l.colour, l.pos, l.radius)
                                          : sm->CreateAnimLight(l.anim, l.colour, l.colour2, l.pos, l.radius, -1.0f);
            CSceneManager::AddRef(sl);
            break;
        }
        case LevelEntry::Particle: {
            // CParticleManager::ParseAndCreate 0x2a8118. Start persistent effects
            // ten seconds into their lifetime, in world record order.
            const auto& record = d.particles[size_t(e.index)];
            auto effect = effects::ParticleManager::Get()->CreateEffect(record.descriptor, record.transform);
            if (!effect) break;
            effect->EnableEnvironmentCollisions(record.collisions);
            effect->EnableParticleCollisions(record.particleCollisions);
            effect->EnableWindsEx(record.windType, record.wind);
            scene::Mat4 camera;
            const auto p = record.transform.Translation();
            camera.m[3][0] = p.x;
            camera.m[3][1] = p.y - 1;
            camera.m[3][2] = p.z;
            constexpr float step = 1.0f / 30.0f;
            for (float left = 10; left > 0; left -= step) effect->Update(camera, step, false, left <= step);
            MMI::BootLog("PRTC: %08x %s at %.2f %.2f %.2f, %d particles", record.descriptor,
                         InvertCRC(record.descriptor) ? InvertCRC(record.descriptor) : "", double(p.x), double(p.y),
                         double(p.z), effect->TotalRenderParticles());
            levelParticles.push_back(std::move(effect));
            break;
        }
        case LevelEntry::Emitter: {
            // CEmitter::ParseAndCreate 0x2b61b0; bird emitters and active flies
            // update ahead of the second effect list (paper and leaves).
            const LevelEmitter& le = d.emitters[size_t(e.index)];
            auto& manager = *effects::EffectsManager::Get();
            if (le.type == effects::kEmitterBirds) {
                manager.AddBirdEmitter(w, le);
            } else if (le.type == effects::kEmitterFlies) {
                manager.AddFlyEmitter(le.transform.Translation(), le.count);
            } else if (le.type == effects::kEmitterPaper || le.type == effects::kEmitterLeaves) {
                effects::EmitterRecord r;
                r.pos = le.transform.Translation();
                r.nameCrc = le.nameCrc, r.type = le.type, r.scale = le.scale, r.meshes = le.meshes;
                r.count = le.count, r.interval = le.interval;
                for (int i = 0; i < 3; ++i) r.dims[i] = le.dims[i];
                for (int i = 0; i < 4; ++i) r.rgba[i] = le.rgba[i];
                auto em = effects::CreateMeshEmitter(r, [&w](uint32_t crc) { return w.LoadMesh(-1, crc, false); });
                if (em) manager.AddEmitter(std::move(em));
            }
            break;
        }
        case LevelEntry::Other:
            if (e.tag == LevelTag("APRP") && e.index >= 0 && size_t(e.index) < d.recon.size()) {
                auto obj = std::make_unique<CReconChopper>();
                if (!obj->InitInstance(w, d.recon[size_t(e.index)])) {
                    seam(e.tag, "CReconChopper mesh unavailable");
                    break;
                }
                CPropManager::Get()->RegisterAnimation(*obj);
                objects.push_back(std::move(obj));
                ++stats.created;
                break;
            }
            if (const char* what = NotPorted(e.tag)) seam(e.tag, what);
            if (e.tag == LevelTag("VHCL") && e.index >= 0 && size_t(e.index) < d.vehicles.size()) {
                const LevelVehicle& vehicle = d.vehicles[size_t(e.index)];
                const LevelProp& v = vehicle.prop;
                // CVehicle::InitInstance 0x124e68 starts from CProp. Keep the
                // mesh registered for lighting and the cinematic follow targets.
                // Civilian cars use PROP above.
                auto obj = std::make_unique<CVehicle>();
                obj->actorName = v.nameCrc;
                obj->side = vehicle.side;
                auto& physics = *CHavokManager::Get();
                const int first = int(physics.Bodies().size());
                obj->InitInstance(w, v, true);
                const int master = physics.BindVehicleMaster(w, obj->node, first);
                const auto& bodies = physics.Bodies();
                const auto body = master < 0 ? bodies.end() : bodies.begin() + master;
                const char* type = InvertCRC(vehicle.physicsTypeCrc);
                obj->BindVehicleParts(type);
                obj->radius = body == bodies.end() ? CVehicle::ShapeRadius(type)
                                                   : CVehicle::ShapeRadius(type, body->shapes, d.havokShapes);
                // the chassis rigid body (CreateVehicle 0x18b178's class constructors): the vehicles' group on
                // layer 5, key-framed while the stream plays it (the port moves it with the stream every frame)
                {
                    const uint32_t filter = CHavokManager::Filter(CHavokManager::kVehicleGroup, 5);
                    std::string lower = type ? type : "";
                    std::transform(lower.begin(), lower.end(), lower.begin(),
                                   [](unsigned char c) { return char(std::tolower(c)); });
                    const bool train = lower.find("train") != std::string::npos;
                    auto solver = std::make_unique<CRagdoll>();
                    bool dynamic = false;
                    if (body != bodies.end() && CVehicle::ReusesDescriptorBody(type)) {
                        obj->physicsBody = int(body - bodies.begin());
                        obj->bodyDescriptor = body->descriptor;
                        physics.MakeKeyframed(obj->physicsBody, filter);
                        // the descriptor body's shapes (SetupSuspension then sets the chassis' mass properties); a
                        // fixed one (mass 0) is not pinned
                        const auto& made = physics.Bodies()[size_t(obj->physicsBody)];
                        const float mass = made.descriptor >= 0 ? d.havokBodies[size_t(made.descriptor)].mass : 0.f;
                        dynamic = mass > 0 && solver->LoadCompound(made, mass, d.havokShapes);
                        if (dynamic) solver->parts.front().filter = filter;
                    } else if (auto boxes = CVehicle::ConstructorBoxes(type); !boxes.empty()) {
                        // CFSWTechnicalVehicle / CFSWHavokTruck: 750 kg
                        dynamic = solver->LoadVehicle(boxes, 750, w.World(obj->node), filter);
                        obj->physicsBody = physics.AddKeyframedBody(obj->node, w.World(obj->node), std::move(boxes),
                                                                    filter);
                    }
                    if (dynamic && obj->physicsBody >= 0) {
                        obj->vehicleBody = std::move(solver);
                        // the setups' hkDefaultChassisBP mass: 750 kg (technical, truck), 5750 kg (tank, train)
                        obj->SetupSuspension(train || lower.find("tank") != std::string::npos ? 5750.f : 750.f);
                        obj->keyframeWhenPinned = train;
                        if (train) obj->ReturnBrakes();
                    }
                }
                CAIManager::Get()->AddVehicle(obj.get());
                effects::RegisterParkedVehicleParticles(w, obj->node, vehicle);
                obj->BindBehaviors(d, vehicle);
                objects.push_back(std::move(obj));
                ++stats.created;
            }
            break;
        }
    }
    CHavokManager::Get()->ResolveObjectTable(d.collision, w, CSceneManager::Get()->WorldRoot());
    script::CScriptManager::Get()->BindVehicleTriggers(d);
    script::CScriptManager::Get()->BindCursorTriggers(d);
    // a level without a WIND record: an ambient wind in a random direction (the projectile stream)
    if (effects::ParticleManager::Get()->Winds().empty()) {
        const float r = CRandomManager::Get()->GetProjectileRand()->GetRandFloat();
        effects::ParticleManager::Get()->CreateAmbientWind((r + r) * 3.1415927f, 0.1f);
    }
    MMI::BootLog("CEmitter::ParseAndCreate: %zu paper / leaf emitters", effects::EffectsManager::Get()->Emitters().size());
    // (the occluder list: a later task)
    MMI::BootLog("GameSimWorld::LoadAll: %d records, %d objects, %d records not ported yet", stats.records,
                 stats.created, stats.notPorted);
}

}  // namespace fsw::game
