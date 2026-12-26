#include "script/triggers.h"

#include "scene/det_math.h"

#include <cmath>

#include "game/ai.h"
#include "game/ai_voice.h"
#include "game/ai_cellmap.h"
#include "game/camera.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_widgets.h"
#include "game/movement_cursor.h"
#include "game/objects.h"
#include "game/rules_manager.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/settings.h"
#include "script/script.h"
#include "script/script_manager.h"

namespace fsw::script {

bool CExplosionTrigger::Update(float dt) {
    std::optional<scene::Vec3> center;
    if (unit) {
        center = unit->GetWorldPos();
    } else if (point) {
        center = point;
    } else if (const auto* prop = game::CPropManager::Get()->FindGenericProp(event.origin);
               prop && prop->world && prop->node >= 0) {
        center = prop->world->World(prop->node).Translation();
    }
    return CScriptManager::Get()->TestExplosions(center ? &*center : nullptr, event.radius, event.type, dt);
}

// 0x2fa100 clears the target latch on the update after a true evaluation.
bool CDetectedTrigger::Update(float) {
    if (Evaluate()) detected = false;
    return detected;
}

// 0x2fa540 reads each source's latest detection point relative to the
// soldier's current position. The stored threshold is already squared.
bool CBulletTrigger::Update(float) {
    sources.clear();
    if (!soldier) return false;
    const auto position = soldier->GetWorldPos();
    for (const auto& event : soldier->threatTracker.Attackers()) {
        const auto offset = event.point - position;
        if (scene::Dot(offset, offset) > filter.distanceSquared) continue;
        if (filter.type && event.type != filter.type) continue;
        const int side = event.Side();
        if (side >= 0 && side <= 2 && !(filter.sideMask & (1 << side))) continue;
        sources.push_back(event);
    }
    return !sources.empty();
}

// CStressLevelTrigger::Update 0x2fdb70 includes equality.
bool CStressLevelTrigger::Update(float) {
    return soldier && soldier->stress <= threshold;
}

// CEngagedTrigger::Update 0x302820. The countdown includes Update(0)
// during activation. Repeated Evaluate calls only read the result.
bool CEngagedTrigger::Update(float) {
    if (!soldier) return false;
    if (remaining-- > 0) return sampled;
    remaining = 3;
    const auto pressure = soldier->threatTracker.GetPressure();
    if (mode == 0x4ddb9780) { // UnderSuppression 0x19d6c0
        sampled = pressure.suppressed || ((soldier->flags98 & (1ull << 21)) && pressure.hasAttacker);
    } else if (mode == 0x777caf31) { // UnderHeavyFire(false) 0x19d5f8
        sampled = soldier->side != 0 && pressure.score >= 3;
    }
    return sampled;
}

// CCoverTrigger::Update 0x2fe4c0 follows the current cached edge on every tick.
bool CCoverTrigger::Update(float) {
    const auto* edge = soldier ? soldier->cacheEdge : nullptr;
    return edge && edge->coverZone && edge->coverZone->health * 100.0f < threshold;
}

int ScriptTargetSide(uint32_t selector) {
    if (selector == CalcStrCRC("TF_SOLDIERS")) return 0;
    if (selector == CalcStrCRC("TF_OPFORS")) return 1;
    if (selector == CalcStrCRC("TF_CIVILIANS")) return 2;
    return -1;
}

CSeeTrigger::CSeeTrigger(const game::CAISoldier* actor, uint32_t selector)
    : observer(actor), target(selector), group(ScriptTargetSide(selector)) {}

// 0x2f9428. Check the actor's contacts in script target list order.
// A remembered contact can still qualify until +0x60 bit 1 is set.
bool CSeeTrigger::Update(float) {
    seen = nullptr;
    if (!observer || !target) return false;
    const auto& contacts = observer->threatTracker.Contacts();
    if (contacts.empty()) return false;
    const auto matches = [&](const game::CAIThreat& contact) {
        if (!contact.lost) return true;
        return contact.VisibleFromPos(game::SoldierEyePos(observer)) &&
               game::CRulesManager::Get()->GetCoverage(*contact.target, *observer) != 1;
    };
    if (group < 0) {
        for (const auto& contact : contacts)
            if (contact.target && contact.target->name == target && matches(contact)) {
                seen = contact.target;
                return true;
            }
    } else {
        for (const auto* actor : CScriptManager::Get()->GetHumanTargetList()) {
            // (every human of the target list whose side is in the group: unteamed ones too, the observer himself
            // when his hostile mask holds his own side, as SoldiersUnderFire's NPCSoldier4)
            if (actor->side != group) continue;
            for (const auto& contact : contacts)
                if (contact.target == actor && matches(contact)) {
                    seen = actor;
                    return true;
                }
        }
    }
    return false;
}

// CProxTriggerParser::Parse 0x2f5618. Map the three group selectors
// to actor sides. All other names are individual script entities.
CProximityTrigger::CProximityTrigger(uint32_t actor, uint32_t selector, float distance)
    : origin(actor), target(selector), group(ScriptTargetSide(selector)), radius(distance) {}

// CProximityTrigger::Update 0x2f8700. Only group queries exclude the
// source. The named human branch also requires nonzero CHuman +0x20c.
bool CProximityTrigger::Update(float) {
    auto* ai = game::CAIManager::Get();
    const auto actors = ai->AllSoldiers();
    std::optional<scene::Vec3> center;
    for (const auto* actor : actors)
        if (actor->name == origin && actor->body) {
            center = actor->GetWorldPos();
            break;
        }
    if (!center)
        for (const auto* vehicle : ai->GetVehicleTargetList())
            if (vehicle->actorName == origin && vehicle->world && vehicle->node >= 0) {
                center = vehicle->world->World(vehicle->node).Translation();
                break;
            }
    if (!center) {
        const auto* prop = game::CPropManager::Get()->FindGenericProp(origin);
        if (prop && prop->world && prop->node >= 0) center = prop->world->World(prop->node).Translation();
    }
    if (!center) return false;
    const auto inside = [&](const scene::Vec3& p) {
        const auto d = p - *center;
        return d.x * d.x + d.z * d.z < radius * radius;
    };
    if (group < 0) {
        for (const auto* actor : actors)
            if (actor->name == target)
                return actor->body && actor->body->bodyState != 0 && !actor->IsDeadOrKnockedOut() &&
                       inside(actor->GetWorldPos());
    } else {
        for (const auto* actor : ai->GetHumanTargetList())
            if (actor->name != origin && actor->side == group &&
                (group != 0 || (actor->team && actor->body && actor->body->inflictsDamage)) &&
                actor->body && !actor->IsDeadOrKnockedOut() && inside(actor->GetWorldPos())) return true;
    }
    for (const auto* vehicle : ai->GetVehicleTargetList()) {
        if (group < 0 ? vehicle->actorName != target : vehicle->actorName == origin || vehicle->side != group)
            continue;
        if (!vehicle->out && vehicle->world && vehicle->node >= 0 &&
            inside(vehicle->world->World(vehicle->node).Translation())) return true;
    }
    return false;
}

bool CPickUpTrigger::Update(float) { return casualty && casualty->carrier; }

bool CCasevacTrigger::Update(float) {
    if (!latched) return false;
    if (soldier && last == soldier) return true;
    latched = false;
    return false;
}


CAIMoveActionDoneTrigger::CAIMoveActionDoneTrigger(uint32_t team, int formation, scene::Vec3 goal, float radius,
                                                  scene::Vec3 direction, float cosine, bool formationSufficient)
    : m_team(team), m_formation(formation), m_goal(goal), m_radius(radius),
      m_direction(scene::Normalize(direction)), m_cosine(cosine), m_formationSufficient(formationSufficient) {}

// 0x2ff648: retain the latest completion from the selected team.
void CAIMoveActionDoneTrigger::OnMoveDone(uint32_t team, const Move& move) {
    if (m_team == 0 || m_team == team) m_move = move;
}

// 0x2ff6b0: cancel the completion held for this actor.
void CAIMoveActionDoneTrigger::OnActionsKilled(uint32_t actor) {
    if (m_team == actor) m_move.reset();
}

// 0x2ff6d8: the goal tolerance is horizontal. The direction test uses the full facing.
bool CAIMoveActionDoneTrigger::Update(float) {
    if (!m_move || (m_formation != 0 && m_formation != m_move->formation)) return false;
    // +0x60 only short-circuits a matching, nonzero formation.
    if (m_formationSufficient && m_formation != 0) return true;
    const scene::Vec3 delta = m_move->position - m_goal;
    if (m_radius != -1.0f && delta.x * delta.x + delta.z * delta.z > m_radius * m_radius) return false;
    return m_cosine == -1.0f || scene::Dot(m_direction, m_move->facing) >= m_cosine;
}

CAIMoveFormationDoneTrigger::CAIMoveFormationDoneTrigger(uint32_t team, const scene::Vec3& pos, float radius)
    : m_radius(radius) {
    auto* ai = game::CAIManager::Get();
    auto* found = ai->GetTeamByCRC(team);
    if (!found) return;
    for (const auto* man : found->soldiers)
        if (man->role >= 1 && man->role <= 4) m_men[size_t(man->role - 1)] = man;
    // (GetLinearArray 0x2979d0 packs the places that are taken)
    const auto formation = ai->PreviewFormation(found, pos, nullptr, true);
    size_t count = 0;
    for (size_t i = 0; i < formation.positions.size() && count < m_places.size(); ++i)
        if (formation.occupied[i]) m_places[count++] = formation.positions[i];
}

// 0x301558: any man further off ends the test. MAIMoveActionDone is kept but never looked at.
bool CAIMoveFormationDoneTrigger::Update(float) {
    for (size_t i = 0; i < m_men.size(); ++i) {
        const scene::Vec3 delta = (m_men[i] ? m_men[i]->GetWorldPos() : scene::Vec3{}) - m_places[i];
        if (delta.x * delta.x + delta.z * delta.z > m_radius) return false;
    }
    return true;
}

// 0x2f65c0. The VO flag raises Projectile on every evaluation, even while counting is suspended.
bool CTimerTrigger::Update(float dt) {
    const float before = elapsed;
    if (alwaysCount || !game::CCinematicManager::Get()->cineractive) elapsed += dt;
    if (aiVO) game::CAIVOManager::Get()->MicroEvent(0xfea41b2cu, nullptr, nullptr);
    if (time <= before) {
        if (repeat) elapsed -= time;
        return true;
    }
    return false;
}

// 0x2fe270
bool CSpecialAssetTrigger::Update(float) {
    return game::CMovementCursor::Get()->supportRequested;
}

// 0x2f68d8
bool CCinematicPausedTrigger::Update(float) {
    return game::CCinematicManager::Get()->IsPaused(crc);
}

// 0x2f6a68
bool CCinematicTrigger::Update(float) {
    const game::CCinematicManager* m = game::CCinematicManager::Get();
    return crc == 0 ? m->done : m->IsDone(crc);
}

// 0x303040
bool CCurrentTeamTrigger::Update(float) {
    if (team == 0) return true;
    return game::CHUDCmd::Get()->GetCurrTeam() == team;
}

// 0x2ff120
CIssueCommandTrigger::CIssueCommandTrigger(int a, int t, bool l) : action(a), team(t), locked(l) {
    CScriptManager::Get()->LockInput(0, false);
}

// 0x2ff1b0
bool CIssueCommandTrigger::Update(float) {
    const CScriptManager* sm = CScriptManager::Get();
    if (!locked) {
        if (action != sm->lastDigital && action != sm->lastAnalog) return false;
    } else if (action != sm->lockedTried) {
        return false;
    }
    return team == 0 || game::CHUDCmd::Get()->GetCurrTeam() == team;
}

// 0x2f62f8
CTrigger CreateManualTrigger(bool value, bool enable, uint32_t crc) {
    auto p = std::make_shared<CManualTrigger>(crc);
    p->value = value;
    if (enable) p->Enable();
    return CTrigger(p);
}

// 0x302a88
bool CSoldierModeTrigger::Update(float) {
    const game::CHUDCmdStateBase* s = game::CHUDCmd::Get()->State();
    return s && s->GetSuperstate() == 2;
}

bool CM203CursorTrigger::Update(float) {
    const auto* cursor = game::CTargetCursor::Get();
    return cursor->active && cursor->kind == 7;
}

// 0x2fffe8
bool CGrenadeCursorTrigger::Update(float) {
    return game::CameraInput().grenadeCursorActive;
}

// 0x3032f8. The training script checks the grenade preview first.
// For the target cursor the original reads the box's second vector.
bool CUnsafeGrenadeTrigger::Update(float) {
    scene::Vec3 point;
    if (game::CameraInput().grenadeCursorActive) {
        const auto& cursor = game::CHUDCmd::Get()->grenade;
        if (!cursor.count) return false;
        point = cursor.points[cursor.count - 1];
    } else {
        const auto* cursor = game::CTargetCursor::Get();
        if (!cursor->active) return false;
        point = cursor->GetTargetBoxInfo().dir;
    }
    for (const auto team : {game::kTeam0, game::kTeam1, game::kTeam2}) {
        const auto* leader = FindCharacterByRole(4, team);
        if (!leader || !leader->body) continue;
        const auto offset = leader->GetFeetPos() - point;
        if (offset.x * offset.x + offset.z * offset.z < 40.0f) return true;
    }
    return false;
}

bool CGPSTrigger::Update(float) {
    const game::CHUDCmdStateBase* s = game::CHUDCmd::Get()->State();
    return s && s->GetSuperstate() == 4;
}

// 0x3038a0: MovementCursor()+0xd8
bool CMovementCursorActiveTrigger::Update(float) {
    return game::CMovementCursor::Get()->state != game::CMovementCursor::kStateOff;
}

// 0x2fd3e8: the actor's IsBusy (vtable 0xec)
// CIdleTrigger::Update 0x2fb198, soldier branch
bool CIdleTrigger::Update(float) {
    return actor && actor->human && actor->human->IsIdle();
}

bool CGrenadeDetectTrigger::Update(float) {
    if (!unit || !unit->body) return false;
    const auto center = unit->GetWorldPos();
    for (const auto& p : game::CAIManager::Get()->Released()) {
        if (!p.owner || (p.item != 1 && p.item != 3) || !p.owner->IsHostileTo(*unit)) continue;
        const auto d = center - p.position;
        if (scene::Dot(d, d) < range * range) return true;
    }
    return false;
}

bool COutOfAmmoTrigger::Update(float) {
    const auto* human = unit ? unit->human : nullptr;
    return human && human->weapons[0] && human->weapons[0]->OutOfAmmo();
}

bool CBusyTrigger::Update(float) {
    return actor && actor->IsBusy();
}

// 0x2f79d0: the trigger holds the locator's position at creation.
CLocatorTrigger::CLocatorTrigger(const CSpawnLocator* locator, const game::CAISoldier* entity, float radius)
    : m_goal(locator ? std::make_optional(locator->pos) : std::nullopt), m_entity(entity),
      m_radiusSquared(radius * radius) {}

// 0x2f7b18: a named human is tested by world position in the horizontal plane.
bool CLocatorTrigger::Update(float) {
    if (!m_goal || !m_entity || !m_entity->body) return false;
    if (m_entity->IsDeadOrKnockedOut() && CSettings::Get()->levelCRC != CSettings::s_TrainingCRC) return false;
    const scene::Vec3 delta = m_entity->GetWorldPos() - *m_goal;
    return delta.x * delta.x + delta.z * delta.z <= m_radiusSquared;
}

CBoxTrigger::CBoxTrigger(uint32_t name) {
    if (const auto* box = CScriptManager::Get()->GetTriggerBox(name)) m_box = *box;
}

bool CBoxTrigger::PointInside(const scene::Vec3& p) const {
    return CircleInside(p, 0.0f);
}

bool CBoxTrigger::CircleInside(const scene::Vec3& p, float radius) const {
    if (!m_box) return false;
    scene::Vec3 delta = p - m_box->transform.Translation();
    delta.y = 0.0f;
    const float x = std::fabs(scene::Dot(delta, m_box->transform.Row(0)));
    const float z = std::fabs(scene::Dot(delta, m_box->transform.Row(2)));
    if (!(x <= m_box->halfX + radius && z <= m_box->halfZ + radius)) return false;
    if (radius == 0.0f) return true;
    // CircleInside (0x2f4f70) also checks the box extent along this bearing.
    const float range = std::sqrt(scene::Dot(delta, delta));
    return range == 0.0f || range <= (m_box->halfX * x + m_box->halfZ * z) / range + radius;
}

bool CBoxTrigger::Update(float) {
    enteredTeam = 0;
    entity = nullptr;
    if (!m_box) return false;
    static const uint32_t soldiers = CalcStrCRC("TF_SOLDIERS");
    static const uint32_t opponents = CalcStrCRC("TF_OPFORS");
    static const uint32_t civilians = CalcStrCRC("TF_CIVILIANS");
    static const uint32_t alpha = CalcStrCRC("TF_ALPHA");
    static const uint32_t bravo = CalcStrCRC("TF_BRAVO");
    static const uint32_t either = CalcStrCRC("ALPHA_OR_BRAVO");
    static const uint32_t both = CalcStrCRC("BOTH_FIRE_TEAMS");
    const uint32_t selector = m_box->selectorCrc;

    bool alphaInside = false, bravoInside = false;
    // CBoxTrigger::Update 0x2f6d80. The named and group branches
    // test opposite values of actor bit 1. Eye height drops out in XZ.
    for (const auto* vehicle : game::CAIManager::Get()->GetVehicleTargetList()) {
        if (vehicle->out) continue;
        const bool named = selector == vehicle->actorName;
        if (named != bool(vehicle->actorFlags & 2u)) continue;
        if (!named && !((selector == soldiers && vehicle->side == 0) ||
                        (selector == opponents && vehicle->side == 1) ||
                        (selector == civilians && vehicle->side == 2))) continue;
        if (vehicle->world && vehicle->node >= 0 &&
            CircleInside(vehicle->world->World(vehicle->node).Translation(), vehicle->radius)) return true;
    }
    using Target = CScriptManager::BoxTarget;
    const auto inside = [&](const Target& candidate) {
        const auto& [actor, team, isAlpha, isBravo] = candidate;
        // The civilian proxy uses the same initial radius as the soldier capsule.
        const float radius = actor->human ? actor->body->collBones[0].radius : 0.3f;
        if (!CircleInside(actor->GetWorldPos(), radius)) return false;
        enteredTeam = team;
        if (!entity) entity = actor;
        if (selector != both) return true;
        alphaInside |= isAlpha;
        bravoInside |= isBravo;
        return alphaInside && bravoInside;
    };
    const auto select = [&](auto&& visit) {
        return game::CAIManager::Get()->AnyHumanTarget([&](const game::CAISoldier* actor) {
            if (!actor->body || !(actor->actorFlags & 2u)) return false;
            const int state = actor->body->bodyState;
            if (4 <= state && state <= 6) return false;
            const int team = game::UIGetTeamID(actor->team);
            const bool isAlpha = actor->side == 0 && team == 1;
            const bool isBravo = actor->side == 0 && team == 2;
            const bool matched =
                (selector == soldiers && actor->side == 0 && actor->team) ||
                (selector == opponents && actor->side == 1) ||
                (selector == civilians && actor->side == 2) ||
                (selector == alpha && isAlpha) ||
                (selector == bravo && isBravo) ||
                ((selector == either || selector == both) && (isAlpha || isBravo)) ||
                selector == actor->name;
            return matched && visit(Target{actor, team, isAlpha, isBravo});
        });
    };

    // The roster, body states and team membership stay fixed until the
    // action pass. Enable, AddUpdateRef and explicit queries outside this
    // loop still see live targets. Keep the first entity and last team
    // in the original traversal order even for a partial BOTH match.
    auto& scripts = *CScriptManager::Get();
    if (!scripts.m_updatingExpressions) return select(inside);
    auto& groups = scripts.m_boxGroups;
    size_t index = 0;
    while (index < scripts.m_usedBoxGroups && groups[index].selector != selector) ++index;
    if (index == scripts.m_usedBoxGroups) {
        if (index == groups.size()) groups.emplace_back();
        auto& group = groups[index];
        group.selector = selector;
        group.targets.clear();
        select([&](const Target& target) {
            group.targets.push_back(target);
            return false;
        });
        ++scripts.m_usedBoxGroups;
    }
    for (const auto& target : groups[index].targets)
        if (inside(target)) return true;
    return false;
}

namespace {
bool ReadFormationSlots(const scene::Vec3& pos, CCursorLocatorTrigger::Slots& slots) {
    auto& ai = *game::CAIManager::Get();
    const auto preview = ai.PreviewFormation(ai.GetTeamFromUI(game::CHUDCmd::Get()->GetCurrTeam()), pos, nullptr, true);
    for (size_t i = 0; i < slots.size(); ++i) {
        if (!preview.occupied[i]) return false;
        slots[i] = preview.positions[i];
    }
    return true;
}
}  // namespace

CCursorLocatorTrigger::CCursorLocatorTrigger(const CSpawnLocator* locator, float radius,
                                             std::optional<int> positionCode)
    : m_radiusSquared(radius * radius), m_positionCode(positionCode) {
    m_hasGoal = locator && ReadFormationSlots(locator->pos, m_goal);
    if (locator) m_place = locator->pos;
}

bool CCursorLocatorTrigger::Matches(const Slots& expected, const Slots& current, float radiusSquared) {
    for (size_t i = 0; i < expected.size(); ++i) {
        const scene::Vec3 delta = current[i] - expected[i];
        if (!(delta.x * delta.x + delta.z * delta.z <= radiusSquared)) return false;
    }
    return true;
}

bool CCursorLocatorTrigger::Update(float dt) {
    if (!m_hasGoal) return false;
    m_elapsed += dt;
    if (m_elapsed < 0.3f) return m_match;
    m_elapsed -= 0.3f;

    if (CScriptManager::Get()->lastDigital == kActMoveCursorHold) return m_match;
    auto& ai = *game::CAIManager::Get();
    for (int team : {1, 2}) {
        const game::CAITeam* fireteam = ai.GetTeamFromUI(team);
        if (!fireteam) continue;
        for (const game::CAISoldier* soldier : fireteam->soldiers)
            if ((soldier->role == 1 || soldier->role == 4) && (soldier->flags98 & (1u << 9))) return m_match;
    }

    return m_match = Fits(game::CMovementCursor::Get()->loc.pos);
}

bool CCursorLocatorTrigger::Fits(const scene::Vec3& pos) const {
    Slots current{};
    if (!ReadFormationSlots(pos, current) || !Matches(m_goal, current, m_radiusSquared)) return false;
    if (!m_positionCode) return true;
    game::CAICellmap::EdgeData edge;
    return game::CAICellmap::Get()->GetEdgeDataNearPoint(pos, nullptr, nullptr, &edge) && edge.code == *m_positionCode;
}

bool CCursorLocatorTrigger::CursorPlace(int n, scene::Vec3* at) const {
    auto& cells = *game::CAICellmap::Get();
    // (rings of twelve, a quarter of a metre apart)
    const float angle = float(n % 12) * 0.5235988f, r = n ? float((n + 11) / 12) * 0.25f : 0.0f;
    *at = m_place + scene::Vec3{r * scene::det::Cos(angle), 0, r * scene::det::Sin(angle)};
    scene::Vec3 freed;
    game::CAICellmap::Normals normals;
    // (CMovementCursor::MoveTo)
    if (cells.FreeCircleFromClosedEdges(*at, 0.5f, &freed, cells.GetCell(*at), &normals, true, true)) at->x = freed.x, at->z = freed.z;
    return Fits(*at);
}

// 0x300b58 (each length 0 normalises to 0)
bool CameraFaces(const scene::Vec3& view, const scene::Vec3& eye, const scene::Vec3& point, float cosine) {
    const scene::Vec3 d = point - eye;
    const float ld = std::sqrt(scene::Dot(d, d)), lv = std::sqrt(scene::Dot(view, view));
    const float id = ld != 0.0f ? 1.0f / ld : 0.0f, iv = lv != 0.0f ? 1.0f / lv : 0.0f;
    return cosine <= view.x * iv * d.x * id + view.y * iv * d.y * id + view.z * iv * d.z * id;
}

bool CCameraDirectionTrigger::Update(float) {
    const game::ZeroCamera* cam = game::GetVideoCamera();
    if (!cam) return false;
    return CameraFaces(cam->local.Row(0), cam->local.Row(3), point, cosine);
}

scene::Vec3 GetStopFacing(const game::CAISoldier* s) {
    // (no soldier is virtual in the port: SetVirtual belongs to the AI's off-screen soldiers)
    const float a = s && s->human ? s->human->curAngle : 0.0f;
    return {scene::det::Sin(a), 0.0f, scene::det::Cos(a)};
}

// 0x3001d8
bool CFacingDirectionTrigger::Update(float) {
    if (!entity || !entity->human) return false;
    // IsOut precedes CAIActor +0x64 bit 1, even for an unrestricted angle.
    if (entity->IsDeadOrKnockedOut() || !(entity->actorFlags & 2)) return false;
    if (threshold == -1.0f) return true;
    return threshold <= scene::Dot(dir, GetStopFacing(entity));
}

bool CTrainingExitTrigger::Update(float) {
    const game::CMovementCursor* cursor = game::CMovementCursor::Get();
    return cursor && cursor->IsCurrentlyOverExitBox() && CScriptManager::Get()->lastDigital == kActMoveCursorHold;
}

// CDownTrigger 0x2fb558, actor virtual slot 34 (IsOut)
bool CEquippedTrigger::Update(float) {
    if (!soldier || !soldier->human) return false;
    for (const game::CWeapon* w : {soldier->human->weapons[0], soldier->human->weapons[1]})
        if (w && (w->stationary ? w->instanceName : w->typeCrc) == name) return true;
    return false;
}

bool CDownTrigger::Update(float) {
    if (soldier) return soldier->IsDeadOrKnockedOut();
    if (!instanceName) return false;
    const auto* prop = game::CPropManager::Get()->FindGenericProp(instanceName);
    if (!prop) return false;
    if (const auto* vehicle = dynamic_cast<const game::CVehicle*>(prop)) return vehicle->out;
    return game::CTrainingManager::Get()->TrainingPropDown(instanceName);
}

bool CFadingTrigger::Update(float) { return CScript::FadeDelta() != 0.0f; }

}  // namespace fsw::script
