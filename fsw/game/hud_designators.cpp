#include "game/players.h"
#include "game/spatial_hud.h"
#include "game/dev_squad.h"
#include "game/hud_designators.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>
#include <vector>

#include "game/ai.h"
#include "game/cinematic.h"
#include "script/script.h"
#include "game/hud_cmd.h"
#include "game/target_cursor.h"
#include "game/ai_cellmap.h"
#include "game/objects.h"
#include "game/rules_manager.h"
#include "game/zero_world.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "main/location.h"
#include "render/draw2d.h"

namespace fsw::game {

// g_HACKGPSNoBravo 0x70ea13 (CHUDGPS, UpdateStatusTeam): set by training scripts
bool g_HACKGPSNoBravo = false;

namespace {
uint32_t WithAlphaByte(uint32_t c, uint8_t a) { return (c & 0x00ffffffu) | uint32_t(a) << 24; }
scene::Vec3 WorldPos(const CAISoldier* s) {  // CAISoldier::GetWorldPos 0x49a9e8: the human's +0x43c
    return s && s->human ? s->human->lodPos : scene::Vec3{};
}
const CAITeam* RootTeam(const CAISoldier* s) {  // GetTeam (vtable +0x120), then its GetRoot (+0x148)
    return s ? s->team : nullptr;
}
}  // namespace

bool HUDWeaponIsSAW(uint32_t t) { return t == 0xab99537cu || t == 0x3d5c0e39u || t == 0xe1ff9411u; }

int HUDGetUIRole(const CAISoldier* s) {
    if (!s || !s->human) return 4;
    const CSoldier* h = s->human;
    const CWeapon* w0 = h->weapons[0];
    if (!w0) return 4;
    if (HUDWeaponIsSAW(w0->typeCrc)) return 3;
    if (h->weapons[1]) return 2;
    if (h->radio >= 0) return 4;  // (+0x654: the radio mesh)
    if (s->role != 4) return 1;
    return 4;
}

// 0x211310
int DesignatorProject(const DesignatorView& v, const scene::Vec3& p, float* x, float* y) {
    const HUDDesignatorLook& k = HUDConfig().designators;
    const scene::Mat4& m = v.world;
    const float dx = p.x - m.m[3][0], dy = p.y - m.m[3][1], dz = p.z - m.m[3][2];
    float depth = dx * m.m[0][0] + dy * m.m[0][1] + dz * m.m[0][2];
    if (depth < k.minDepth) depth = k.minDepth;
    float up = (dx * m.m[1][0] + dy * m.m[1][1] + dz * m.m[1][2]) * v.projUp / depth;
    // (the port: the horizontal scale of the widened view, so that +-edge is the output's edge)
    const float ext = v.hExtend > 1.0f ? v.hExtend : 1.0f;
    float side = (dx * m.m[2][0] + dy * m.m[2][1] + dz * m.m[2][2]) * (v.projSide / ext) / depth;
    int r = 4;
    float e = 0;
    if (up < -k.edge) r = 2, e = -k.edge;
    else if (k.edge < up) r = 0, e = k.edge;
    if (r != 4) {
        side = side * (e / up);
        up = up * (e / up);
    }
    if (side < -k.edge || k.edge < side) {
        r = side < -k.edge ? 3 : 1;
        e = side < -k.edge ? -k.edge : k.edge;
        const float s = e / side;
        side = side * s;
        up = up * s;
    }
    const float w = float((v.vpX1 - v.vpX0) + 1), h = float((v.vpY1 - v.vpY0) + 1);
    *x = w * 0.5f * (side * ext + 1.0f);
    *y = h * 0.5f * (1.0f - up);
    return r;
}

// ---- CHUDDesignatorAnim
void CHUDDesignator::SetFlag(uint32_t f, bool on) {
    const bool wasHidden = f == kHidden && (anim & kHidden);
    anim = on ? anim | f : anim & ~f;
    if (wasHidden && !(anim & kHidden)) {
        const HUDDesignatorLook& k = HUDConfig().designators;
        fadeTime = k.fadeTime;
        fadeAlpha = 1.0f;
    }
}

void CHUDDesignator::EndFlash() {
    ClearFlag(kBlink);
    ClearFlag(kBlinkOn);
    ClearFlag(kFlash);
}

void CHUDDesignator::Update(float dt) {
    const HUDDesignatorLook& k = HUDConfig().designators;
    incomingTime -= dt;
    if (incomingTime < 0.0f) incoming = false, incomingTime = 0.0f;
    if (anim & kBlink) {
        blinkTime -= dt;
        if (blinkTime < 0.0f) {
            SetFlag(kBlinkOn, !IsFlag(kBlinkOn));
            blinkTime = k.blinkTime;
        }
    }
    if (anim & kFlash) {
        flashTime -= dt;
        if (flashTime < 0.0f) EndFlash();
    }
    const float target = (!(anim & kHidden) && (!(anim & kBlink) || (anim & kBlinkOn))) ? 1.0f : 0.0f;
    if (std::abs(target - blinkAlpha) < k.fadeSpeed * dt) blinkAlpha = target;
    else blinkAlpha += (target - blinkAlpha < 0.0f ? -1.0f : 1.0f) * k.fadeSpeed * dt;
    if (0.0f < fadeTime && !(anim & kHidden) && !(anim & kShown)) {
        fadeTime -= dt;
        const float a = fadeAlpha - k.fadeStep;
        fadeAlpha = a < 0.0f ? 0.0f : (1.0f < a ? 1.0f : a);
    } else {
        fadeAlpha = (anim & kShown) ? 1.0f : 0.0f;
    }
    const float a = (anim & kBlink) ? blinkAlpha : fadeAlpha;
    colour = WithAlphaByte(colour, uint8_t(int(a * 255.5f)));
}

// ---- CHUDDesignator
void CHUDDesignator::PerFrameUpdate(const DesignatorView& v, CAITeam* curTeam, CAISoldier* sel, bool soldierMode,
                                    bool zoomed) {
    UpdateText(sel, soldierMode);
    UpdatePos(v);
    UpdateStatus(v, curTeam, sel, zoomed, soldierMode);
}

void CHUDDesignator::UpdateText(CAISoldier* sel, bool soldierMode) {
    if (!(status & kActive) || !soldier) return;
    const HUDDesignatorLook& k = HUDConfig().designators;
    if (!team) {
        if (soldier->side != 0) return;
        arrowColour = 0;
        const unsigned r = unsigned(HUDGetUIRole(soldier) - 1);
        if (soldier == sel && soldierMode) {
            if (r < 4) text = k.selectedNames[r];
            ClearFlag(kHidden);
            SetFlag(kShown, true);
            arrowColour = colour;
        } else if (r < 4) {
            text = k.roleNames[r];
            ClearFlag(kShown);
        }
    } else if (teamPtr) {
        const unsigned id = unsigned(UIGetTeamID(teamPtr) - 1);
        if (id < 3) text = k.teamNames[id];
    }
}

void CHUDDesignator::UpdatePos(const DesignatorView& v) {
    if (!(status & kActive) || !soldier) return;
    scene::Vec3 p = WorldPos(soldier);
    p.y += HUDConfig().designators.nameOffset;
    float fx = 0, fy = 0;
    const int r = DesignatorProject(v, p, &fx, &fy);
    x = int(fx + 0.5f), y = int(fy + 0.5f);
    status = r == 4 ? status | kOnScreen : status & ~kOnScreen;
    dir = r == 0 ? 0 : r == 1 ? 1 : r == 3 ? 3 : 2;
}

void CHUDDesignator::UpdateStatus(const DesignatorView& v, CAITeam* curTeam, CAISoldier* sel, bool zoomed,
                                  bool soldierMode) {
    if (!team) UpdateStatusIndividual(v, curTeam, sel, zoomed, soldierMode);
    else UpdateStatusTeam(curTeam, zoomed, soldierMode);
    if (!(status & kActive)) {
        EndFlash();
        SetFlag(kHidden, true);
    }
}

void CHUDDesignator::UpdateStatusIndividual(const DesignatorView& v, CAITeam* curTeam, CAISoldier* sel, bool zoomed,
                                            bool soldierMode) {
    if (!soldier) return;
    if (RemovedFromRoster(soldier)) {
        status &= ~kActive;
        return;
    }
    const int body = soldier->human ? soldier->human->bodyState : 0;
    if (body < 4) {
        if (soldier->side == 0 || soldier->side == 1) status |= kActive;
    } else {
        status &= ~kActive;
    }
    if (!(status & kActive) || (anim & kFlash)) return;
    if (soldier->side == 1) {
        status &= ~kActive;
        return;
    }
    // show: in zoom, outside the current team or off screen, only the enemy (never here) or the selected soldier in
    // soldier mode; the current team's soldiers on screen
    bool show = false;
    const bool own = !zoomed && curTeam && RootTeam(soldier) && RootTeam(soldier) == curTeam;
    if (own && (status & kOnScreen)) show = true;
    else if (soldier->side == 1) show = true;
    else if (soldier == sel && soldierMode) show = true;
    if ((anim & kShown) && (status & kOnScreen)) show = true;
    if (show) {
        bool keep = true;
        if (soldier != sel || !soldierMode) {
            // within the centre band of the (widened) view
            const HUDDesignatorLook& k = HUDConfig().designators;
            const int w = (v.vpX1 - v.vpX0) + 1;
            const float ext = v.hExtend > 1.0f ? v.hExtend : 1.0f;
            const int d = std::abs(x - w / 2);
            if (int(float(w) * ext * k.centreBand * 0.5f) < d) keep = false;
        }
        if (keep) {
            ClearFlag(kHidden);
            return;
        }
    }
    EndFlash();
    SetFlag(kHidden, true);
    ClearFlag(kShown);
}

void CHUDDesignator::UpdateStatusTeam(CAITeam* curTeam, bool zoomed, bool soldierMode) {
    if (!teamPtr) return;
    const uint32_t crc = teamPtr->crc;
    const bool valid = crc == kTeam0 || crc == kTeam1 || crc == kTeam2;
    status = valid ? status | kActive : status & ~kActive;
    if (!(status & kActive)) return;
    soldier = teamPtr->leader;
    if (teamPtr == curTeam || zoomed || soldierMode || (g_HACKGPSNoBravo && crc == kTeam1)) {
        EndFlash();
        ClearFlag(kShown);
        SetFlag(kHidden, true);
    } else {
        ClearFlag(kHidden);
        SetFlag(kShown, true);
    }
    arrowColour = colour;
}

// ---- CHUDDesignatorVis
void CHUDDesignator::Submit(const HUDCanvas& c) const {
    if (!c.list) return;
    const HUDDesignatorLook& k = HUDConfig().designators;
    // SubmitArrow: the tip at (x, y), the base triHeight back along the direction, triHalfWidth to each side
    if (arrowColour >> 24) {
        const float dx = k.arrowDir[dir & 3][0], dy = k.arrowDir[dir & 3][1];
        const float tx = float(x), ty = float(y);
        const float bx = tx - dx * float(k.triHeight), by = ty - dy * float(k.triHeight);
        const float sx = -dy * float(k.triHalfWidth), sy = dx * float(k.triHalfWidth);
        const Font::Vertex t[3] = {
            {tx, ty, arrowColour, 0, 0}, {bx + sx, by + sy, arrowColour, 0, 0}, {bx - sx, by - sy, arrowColour, 0, 0}};
        render::Material2D m;
        m.texture = 0;
        m.blend.enable = true;
        m.space = render::Space2D::Ortho;
        m.anchor = c.anchor;
        m.wide = true;
        render::DrawTriangles2D(*c.list, m, t, 3);
    }
    // SubmitText
    const uint8_t a = Alpha();
    if (!text || !a) return;
    // (the original looks the font up once, gp-0x4ec8; the port's fonts live with the level: looked up each time)
    const FontRef f = FontSysGetFont(CalcStrCRC("CONSOLE"));
    if (!f.font) return;
    const char16_t* s = LocationGetString(text);
    if (!s) return;
    const size_t n = std::char_traits<char16_t>::length(s);
    if (!n) return;
    const int w = f.font->Width(reinterpret_cast<const uint16_t*>(s), int(n));
    const int* o = k.textOffset[dir & 3];
    const int px = x + o[0] * k.triHeight + o[1] * k.separation + (o[2] * w) / 2;
    const int py = y + o[3] * k.triHeight + o[4] * k.separation + (o[5] * int(f.font->headerByte(5))) / 2;
    const uint32_t col = WithAlphaByte(incoming ? incomingColour : colour, a);
    const uint32_t shadow = uint32_t(a) << 24;
    std::vector<Font::Vertex> v;
    f.font->DrawShadow(v, px, py, reinterpret_cast<const uint16_t*>(s), unsigned(n), col, shadow);
    render::Material2D m = f.surface ? f.surface->material : render::Material2D{};
    m.blend.enable = true;
    m.space = render::Space2D::Ortho;
    m.anchor = c.anchor;
    m.wide = true;
    render::DrawTriangles2D(*c.list, m, v.data(), v.size());
}

// ---- CHUDDesignatorManager
CHUDDesignatorManager* CHUDDesignatorManager::Get() {
    static CHUDDesignatorManager m[2];
    return &m[coop::Index()];
}

void CHUDDesignatorManager::Reset() {
    for (CHUDDesignator& d : m_d) d = CHUDDesignator{};
    Clear();
}

void CHUDDesignatorManager::Clear() {
    enemies.clear();
    recon.clear();
    blinkTime = 0;
    blink = false;
    third = nullptr;
    m_count = 0;
    uiTeam = 0;
    selected = nullptr;
    soldierMode = zoom = false;
}

CHUDDesignator* CHUDDesignatorManager::CreateDesignator() {
    if (m_count >= kMax) return nullptr;
    return &m_d[m_count++];
}

void CHUDDesignatorManager::Setup() {
    g_HACKGPSNoBravo = false;
    const uint32_t colour = HUDConfig().designators.colour;
    for (CAISoldier* s : CAIManager::Get()->GetHumanTargetList()) {
        if (s->side != 0) continue;
        if (CHUDDesignator* d = CreateDesignator()) {
            d->soldier = s;
            d->colour = colour;
        }
    }
    for (int i = 1; i < 4; ++i) {
        CAITeam* t = CAIManager::Get()->GetTeamFromUI(i);
        if (!t) continue;
        if (CHUDDesignator* d = CreateDesignator()) {
            d->teamPtr = t;
            d->team = true;
            d->colour = colour;
            if (i == 3) third = d;
        }
    }
}

// 0x212dc0 offsets along camera up (+0x20 = 1, +0x24 = 0) and
// tests the projected anchor before applying the bottom alignment.
bool ProjectEnemyIcon(const DesignatorView& v, scene::Vec3 position, float size, float& x, float& y) {
    const auto delta = position + v.world.Row(1) - v.world.Translation();
    const float depth = scene::Dot(delta, v.world.Row(0));
    if (depth <= 0) return false;
    const float inv = 1.0f / depth;
    x = scene::Dot(delta, v.world.Row(2)) * v.projSide * inv * 320 + 320;
    y = -scene::Dot(delta, v.world.Row(1)) * v.projUp * inv * 240 + 240;
    const float halfWidth = 320 * v.hExtend;
    return 320 - halfWidth - size <= x && x <= 320 + halfWidth + size && -size <= y && y <= 480 + size;
}

bool ProjectHUDIcon(const DesignatorView& v, scene::Vec3 p, float& x, float& y) {
    const auto delta = p - v.world.Translation();
    const float depth = scene::Dot(delta, v.world.Row(0));
    if (depth < 0.1f) return false;
    const float up = scene::Dot(delta, v.world.Row(1)) * v.projUp / depth;
    const float side = scene::Dot(delta, v.world.Row(2)) * v.projSide / depth;
    if (std::abs(up) > 1 || std::abs(side) > v.hExtend) return false;
    x = (side + 1) * 320;
    y = (1 - up) * 240;
    return true;
}

// 0x20da20. The human search ignores height. Only contacts inside
// this pass count towards the report, independent of previous sightings.
void CHUDDesignatorManager::ReconArea(const scene::Vec3& position) {
    recon.clear();
    const auto* ai = CAIManager::Get();
    constexpr size_t limit = 32;
    constexpr float radiusSquared = 100 * 100;
    for (const auto* actor : ai->GetHumanTargetList()) {
        if (recon.size() == limit) break;
        if (actor->side != 1 || actor->IsDeadOrKnockedOut() || (actor->flags98 & (1ull << 25))) continue;
        const auto pos = actor->GetWorldPos();
        const auto d = pos - position;
        if (d.x * d.x + d.z * d.z < radiusSquared) recon.push_back({actor, pos});
    }
    // CAIVehicle::GetVehicle 0x49b688 must resolve a live scene object.
    // Vehicle range includes the altitude of the pass.
    for (const auto* vehicle : ai->GetVehicleTargetList()) {
        if (recon.size() == limit) break;
        if (vehicle->side != 1 || vehicle->out || !vehicle->world || vehicle->node < 0) continue;
        const auto pos = vehicle->world->World(vehicle->node).Translation();
        const auto d = pos - position;
        if (scene::Dot(d, d) < radiusSquared) recon.push_back({nullptr, pos, vehicle});
    }
    const int count = int(recon.size());
    const char* cue = count >= HUDConfig().Int(kHciReconLotsEnemies) ? "I_ReconLotsEnemies" :
                      count ? "I_ReconEnemies" : "I_ReconClear";
    CCinematicManager::Get()->StartCinematic(script::FindCharacterByRole(4, 0x61404271u), CalcStrCRC(cue),
                                             false, false, nullptr, 1, false, true);
}

// 0x20e290. Direct sight and removal of a tracked enemy invalidate
// the saved position. The last record fills the vacated slot.
void CHUDDesignatorManager::RemoveReconInfo(const Enemy& enemy) {
    for (auto& contact : recon) {
        if (contact.soldier != enemy.actor || contact.vehicle != enemy.vehicle) continue;
        contact = recon.back();
        recon.pop_back();
        return;
    }
}

// SubmitEnemiesNormal 0x218430 takes the first visible team, otherwise
// the youngest report. Team zero is not a command team.
const CHUDDesignatorManager::Enemy::Contact& CHUDDesignatorManager::Enemy::GPSContact() const {
    const auto* best = &team[1];
    for (int i = 1; i <= 3; ++i) {
        if (team[i].visible) return team[i];
        if (team[i].age < best->age) best = &team[i];
    }
    return *best;
}

// CHUDEnemyDataManager 0x20d710, 0x20e020, 0x20d880. The shield gate
// counts retained enemies too, even after the last team loses sight.
void CHUDDesignatorManager::UpdateEnemies(float dt) {
    auto* ai = CAIManager::Get();
    for (auto& enemy : enemies) {
        if (enemy.deathRemaining == 0)
            for (auto& contact : enemy.team) contact.visible = false;
    }
    for (int i = 1; i <= 3; ++i) {
        const auto* team = ai->GetTeamFromUI(i);
        if (!team) continue;
        for (const auto* member : team->soldiers) {
            for (const auto* vehicle : member->threatTracker.VisibleVehicles()) {
                auto it = std::find_if(enemies.begin(), enemies.end(), [vehicle](const Enemy& e) {
                    return e.vehicle == vehicle;
                });
                if (vehicle->out) {
                    if (it != enemies.end()) it->team[i].visible = true;
                    continue;
                }
                if (it == enemies.end()) {
                    if (enemies.size() >= 32) continue;
                    enemies.emplace_back().actor = nullptr;
                    it = enemies.end() - 1;
                    it->vehicle = vehicle;
                }
                RemoveReconInfo(*it);
                it->team[i] = {vehicle->world->World(vehicle->node).Translation(), 0, true};
            }
            for (const auto& threat : member->threatTracker.Contacts()) {
                const auto* actor = threat.target;
                if (!actor) continue;
                auto it = std::find_if(enemies.begin(), enemies.end(), [actor](const Enemy& e) {
                    return e.actor == actor;
                });
                if (actor->IsDeadOrKnockedOut()) {
                    if (it != enemies.end()) it->team[i].visible = true;
                    continue;
                }
                if (!threat.Visible()) continue;
                if (it == enemies.end()) {
                    if (enemies.size() >= 32) continue;
                    enemies.emplace_back().actor = actor;
                    it = enemies.end() - 1;
                }
                RemoveReconInfo(*it);
                auto& contact = it->team[i];
                if (!contact.visible) {
                    // MarkEnemyDataVisible 0x20e020 snapshots status along with the position.
                    it->fireStatus = actor->threatTracker.FireStatus();
                    const CRulesCache::ForPicture picture;
                    contact = {actor->GetWorldPos(), 0, true,
                               CRulesManager::Get()->GetTotalCoverage(*actor, team, team->soldiers)};
                }
            }
        }
    }
    // UpdateTimers 0x20d880 counts down once death is latched, even if
    // the actor subsequently changes state. RemoveEnemyData 0x20df00
    // fills the slot from the tail and advances past the replacement.
    const auto& cfg = HUDConfig();
    for (size_t index = 0; index < enemies.size(); ++index) {
        auto& e = enemies[index];
        bool expired = false;
        if (e.deathRemaining > 0 || (e.vehicle ? e.vehicle->out : e.actor->IsDeadOrKnockedOut())) {
            if (e.deathRemaining == 0) {
                // Chapter 6 marks the contact visible for team 3 at death.
                if (g_bHACKShowRangerKills) e.team[3].visible = true;
                e.deathRemaining = cfg.Float(kHcfEnemyDeadTime);
            }
            e.deathRemaining -= dt;
            expired = e.deathRemaining < 0.0001f;
        }
        if (!expired) {
            expired = true;
            for (int i = 1; i <= 3; ++i) {
                auto& contact = e.team[i];
                if (contact.age <= cfg.Float(kHcfEnemyLostTime)) expired = false;
                if (!contact.visible) contact.age += dt;
            }
        }
        if (expired) {
            RemoveReconInfo(e);
            e = enemies.back();
            enemies.pop_back();
        }
    }
}

// CHUDCoverIndicator 0x2005e8..0x200b40. GetNeckPos uses cervA (torso start),
// not the head attachment. Static zones have full health (0x1a00a8).
void CHUDDesignatorManager::SubmitCover(const HUDCanvas& c) const {
    if (zoom || enemies.empty() || !c.list) return;
    const auto actors = CAIManager::Get()->GetHumanTargetList();
    const CRulesCache::ForPicture picture;
    const auto colour = WithAlphaByte(0xffffff, uint8_t(GetHUDAlpha(2) * 255));
    for (int i = 1; i <= 3; ++i) {
        const auto* team = CAIManager::Get()->GetTeamFromUI(i);
        if (!team) continue;
        for (const auto* member : team->soldiers) {
            const auto* body = member->body;
            if (!body || !body->world || body->collBones[5].a < 0) continue;
            auto pos = body->world->World(body->collBones[5].a).Translation();
            pos.y += 0.4f;
            float x, y;
            if (spatial::active()) x=320,y=240;
            else if (!ProjectHUDIcon(view, pos, x, y)) continue;
            CCoverZone* zone = nullptr;
            const int rating = CRulesManager::Get()->GetTotalCoverage(*member, nullptr, actors, &zone);
            if (rating < 1 || rating > 4) continue;
            render::DisplayList shield;
            const render::MarkerScope at(*c.list, pos.x, pos.y, pos.z, member->marks, 1);
            const auto draw = [&](const char* name, float fill = 1.0f) {
                const auto* surface = XBVideoUseSurface(name);
                if (!surface) return;
                auto material = surface->material;
                material.space = render::Space2D::Ortho;
                material.blend.enable = true;
                material.anchor = c.anchor;
                material.wide = true;
                render::DrawQuad2D(spatial::active() ? shield : *c.list, material, x - 12, y - 24 * fill, x + 12, y,
                                   0, 1 - fill, 1, 1, colour);
            };
            const float fill = zone ? std::clamp(zone->health, 0.0f, 1.0f) : 1.0f;
            if (rating == 4 && fill * 0.05f >= 0.0001f) {
                draw("HUD_ICON_SHIELD_BACK");
                draw("HUD_ICON_SHIELD_FRONT", fill);
            } else draw("HUD_ICON_SHIELD_NOCOVER");
            if (spatial::active()) spatial::marker(*c.list,shield,pos);
        }
    }
}

void CHUDDesignatorManager::Update(float dt) {
    UpdateEnemies(dt);
    if ((blinkTime -= dt) < 0) {
        blink = !blink;
        blinkTime = HUDConfig().Float(kHcfEnemyBlink);
    }
    for (int i = 0; i < m_count; ++i) m_d[i].Update(dt);
}

void CHUDDesignatorManager::PerFrameUpdate(const DesignatorView& v) {
    view = v;
    CAITeam* t = CAIManager::Get()->GetTeamFromUI(uiTeam);
    for (int i = 0; i < m_count; ++i) m_d[i].PerFrameUpdate(v, t, selected, soldierMode, zoom);
}

// CalcAlpha 0x213f80. The last sighting fades before its record expires.
float EnemyIconAlpha(float age, float deathRemaining, float distance) {
    const auto& cfg = HUDConfig();
    const float duration = cfg.Float(deathRemaining > 0 ? kHcfEnemyDeadTime : kHcfEnemyFade);
    if (duration <= 0) return 0;
    const float alpha = deathRemaining > 0 ? deathRemaining / duration : (duration - age) * (1.0f / duration);
    const float nearDistance = cfg.Float(kHcfEnemyNear);
    return std::clamp(distance < nearDistance ? alpha * distance / nearDistance : alpha, 0.0f, 1.0f);
}

// 0x2137a0 projects the two horizontal strokes independently. Their
// inward legs are in HUD pixels, independent of the zoom-dependent half-width.
void SubmitEnemyBracket(const HUDCanvas& c, const DesignatorView& view, const CTargetBoxInfo& box,
                        scene::Vec3 position, bool zoom) {
    if (!c.list || scene::Dot(scene::Normalize(position - box.pos), box.dir) <= box.cosine) return;
    const auto delta = position - view.world.Translation();
    const float distance = std::sqrt(scene::Dot(delta, delta));
    if (distance < 0.1f) return;
    const auto& cfg = HUDConfig();
    const float scale = cfg.Float(kHcfBracketScale) / distance;
    const float width = std::clamp(zoom ? scale : scale * 0.25f, 1.0f, cfg.Float(kHcfBracketWidth));  // 0x70e97c
    const uint32_t colour = cfg.Colour(kHccEnemyBracket);
    Font::Vertex lines[12];
    size_t n = 0;
    const auto stroke = [&](float offset, float leg) {
        float x, y;
        if (!ProjectHUDIcon(view, position + scene::Vec3{0, offset, 0}, x, y)) return;
        const Font::Vertex left{x - width, y, colour, 0, 0}, right{x + width, y, colour, 0, 0};
        lines[n++] = left;
        lines[n++] = right;
        lines[n++] = left;
        lines[n++] = {left.x, y + leg, colour, 0, 0};
        lines[n++] = right;
        lines[n++] = {right.x, y + leg, colour, 0, 0};
    };
    stroke(cfg.Float(kHcfBracketTop), cfg.Float(kHcfBracketLeg));
    stroke(-cfg.Float(kHcfBracketBottom), -cfg.Float(kHcfBracketLeg));
    if (!n) return;
    render::Material2D material;
    material.space = render::Space2D::Ortho;
    material.anchor = c.anchor;
    material.wide = true;
    render::DrawLines2D(*c.list, material, lines, n);
}

// IsInFireSector(false) 0x248220 samples the feet during Idle. The
// rendering path reads the saved bit even when the actor has moved.
// Split-screen needs one such bit for each local command team.
void CAISoldier::UpdateHUDSector() {
    const auto feet = GetFeetPos();
    coop::ForEachView([&] {
        bool& inside = hudInSector[coop::Index()];
        inside = false;
        const auto* teamView = CAIManager::Get()->GetTeamFromUI(CHUDCmd::Get()->GetCurrTeam());
        if (!teamView) return;
        for (const auto* member : teamView->soldiers) {
            if (member == this || !member->coneOn) continue;
            const auto delta = feet - member->coneOrigin;
            const float length = std::sqrt(scene::Dot(delta, delta));
            const auto dir = delta * (length == 0 ? 0.0f : 1.0f / length);
            if (member->coneCos <= scene::Dot(dir, member->coneDir)) {
                inside = true;
                break;
            }
        }
    });
}

// 0x212e78..0x212fb4. Only the status value is latched. The icon
// override still checks the current pose (slot +0x1d4) and flags.
int CHUDDesignatorManager::Enemy::WorldIcon(int current, bool showStatus) const {
    const auto& contact = team[current];
    if (!contact.visible) return 2;
    if (deathRemaining > 0) return 5;
    if (showStatus && actor && !(actor->human && actor->human->HasStationaryWeapon())) {
        const bool pinned = (actor->flags98 >> 20) & 1;
        if (fireStatus == 3 || (fireStatus == 1 && pinned)) return 4;
        if (fireStatus == 2) return pinned || ((actor->flags98 >> 24) & 1) ? 4 : 3;
    }
    return contact.coverage == 4 ? 0 : 1;
}

// CHUDEnemyDesignator::RenderCoverCursor2D 0x212dc0. These icons are
// projected in the camera's up direction, independently of the neck shields.
void CHUDDesignatorManager::SubmitEnemies(const HUDCanvas& c) const {
    const int current = uiTeam ? uiTeam : CHUDCmd::Get()->GetDefaultTeam();
    if (current < 1 || current > 3 || enemies.empty() || !c.list ||
        CHUDCmd::Get()->State() == &CHUDGPSState::s_Instance) return;
    static constexpr const char* icons[] = {
        "HUD_ENEMYOBS_HITNO_01", "HUD_ENEMYOBS_HITYES_01", "HUD_ENEMYOBS_LASTUNKOWN_01",
        "HUD_ENEMYOBS_ENGAGED_01", "HUD_ENEMYOBS_PINNED_01", "HUD_ENEMYOBS_DEAD_01", "HUD_ENEMYOBS_NOSEE_01"
    };
    const auto& cfg = HUDConfig();
    const auto* team = CAIManager::Get()->GetTeamFromUI(current);
    // HasFireSectorConeDeep 0x251868 also tests the root's split flag.
    // The native root roster includes the members of both buddy teams.
    const bool sector = team && ((team->flags200 & 4) || std::any_of(team->soldiers.begin(), team->soldiers.end(),
        [](const auto* member) { return member->coneOn; }));
    const auto* cursor = CTargetCursor::Get();
    const auto forward = view.world.Row(0);
    const auto eye = view.world.Translation();
    const auto depth = [&](const Enemy& e) { return scene::Dot(e.team[current].position - eye, forward); };
    const Enemy* order[32];
    size_t count = 0;
    for (const auto& enemy : enemies) {
        // 0x212a08 checks GetSoldierPtr (slot 23). Vehicles have GPS
        // markers but no soldier icon or bracket in the world view.
        if (!enemy.actor) continue;
        size_t index = count++;
        while (index && depth(*order[index - 1]) < depth(enemy)) {
            order[index] = order[index - 1];
            --index;
        }
        order[index] = &enemy;
    }
    for (size_t i = 0; i < count; ++i) {
        const auto& enemy = *order[i];
        const auto& contact = enemy.team[current];
        if (cursor->active && enemy.deathRemaining == 0 && contact.visible) {
            if (spatial::active()) {
                render::DisplayList bracket;
                SubmitEnemyBracket({&bracket},view,cursor->GetTargetBoxInfo(),contact.position,zoom);
                float x,y;
                if (ProjectHUDIcon(view,contact.position,x,y)) {
                    auto px=render::OrthoToFrame(x,y);
                    const auto& p=contact.position;
                    const render::MarkerScope at(*c.list, p.x, p.y, p.z, enemy.actor->marks, 2);
                    spatial::marker(*c.list,bracket,p,px.x,px.y);
                }
            } else {
                const render::MarkerScope at(*c.list, contact.position.x, contact.position.y, contact.position.z, enemy.actor->marks, 2);
                SubmitEnemyBracket(c, view, cursor->GetTargetBoxInfo(), contact.position, zoom);
            }
        }
        const auto delta = contact.position - eye;
        const float distance = std::sqrt(scene::Dot(delta, delta));
        const float alpha = EnemyIconAlpha(contact.age, contact.visible ? enemy.deathRemaining : 0, distance);
        if (alpha < 1.0f / 255) continue;
        // CalcSize(10) 0x214120, 256 square texture, bottom aligned.
        const float lo = cfg.Float(kHcfEnemyMinSize), hi = cfg.Float(kHcfEnemyMaxSize);
        const float scale = cfg.Float(kHcfEnemyDistance);
        const float size = 256 * std::clamp(lo + (hi - lo) * (scale - 10) / scale, lo, hi);
        float x, y;
        if (spatial::active()) x=320,y=240;
        else if (!ProjectEnemyIcon(view, contact.position, size, x, y)) continue;
        int icon = enemy.WorldIcon(current, zoom && blink);
        if (sector && icon < 2 && (enemy.actor->side != 1 || !enemy.actor->hudInSector[coop::Index()]))
            icon = 6;
        const auto* surface = XBVideoUseSurface(icons[icon]);
        if (!surface) continue;
        auto material = surface->material;
        material.space = render::Space2D::Ortho;
        material.blend.enable = true;
        material.anchor = c.anchor;
        material.wide = true;
        render::DisplayList tag;
        // A headset's stands where ProjectEnemyIcon puts the flat one, a metre above the contact and so over his head,
        // but upright, however the player's own head is held.
        const auto place = contact.position + scene::Vec3{0, spatial::active() ? 1.0f : 0.0f, 0};
        const render::MarkerScope at(*c.list, place.x, place.y, place.z, enemy.actor->marks, 3);
        render::DrawQuad2D(spatial::active() ? tag : *c.list, material, x - size * 0.5f, y - size, x + size * 0.5f, y,
                           0, 0, 1, 1, WithAlphaByte(0xffffff, uint8_t(alpha * 255)));
        if (spatial::active()) spatial::marker(*c.list,tag,place);
    }
}

void CHUDDesignatorManager::Submit(const HUDCanvas& c) const {
    // CHUDCmd::Submit 0x1f1ad8 gates these calls on CRulesManager +0x34.
    const bool markers = CRulesManager::CurrentDifficulty() != CRulesManager::Difficulty::iron;
    if (markers) {
        SubmitEnemies(c);
        for (int i=0;i<m_count;++i) {
            if (!spatial::active()) {
                const auto& d = m_d[i];
                if (!d.soldier || !c.list) { d.Submit(c); continue; }
                if (!(d.status & d.kOnScreen)) {  // at the picture's edge, which way he is
                    const render::MarkerScope at(*c.list, d.soldier->marks, 8 + (d.dir & 3));
                    d.Submit(c);
                    continue;
                }
                auto p = WorldPos(d.soldier);
                p.y += HUDConfig().designators.nameOffset;
                const render::MarkerScope at(*c.list, p.x, p.y, p.z, d.soldier->marks, 4);
                d.Submit(c);
                continue;
            }
            auto d=m_d[i];
            if (!d.soldier || !d.soldier->human || !(d.status & d.kActive) ||
                d.soldier->human->node==stereo::anchor.observer) continue;
            d.dir=2; d.x=320; d.y=240;
            render::DisplayList tag;
            d.Submit({&tag});
            auto p=d.soldier->human->PeekHeadPos();
            p.y+=.28f;
            const render::MarkerScope at(*c.list, p.x, p.y, p.z, d.soldier->marks, 4);
            spatial::marker(*c.list,tag,p);
        }
    }
    // CHUDRadioFlash::Submit 0x20e890. The phone node's local up
    // axis offsets a camera-facing quad with a 4 cm half extent.
    if (CHUDCmd::Get()->radioLit && c.list) {
        const auto* surface = XBVideoUseSurface("HUD_RADIO_FLASH.tga");
        for (int i = 1; surface && i <= 3; ++i) {
            const auto* team = CAIManager::Get()->GetTeamFromUI(i);
            const auto* s = team && team->leader ? team->leader->human : nullptr;
            if (!s || !s->world || s->radio < 0) continue;
            const int phone = s->world->Find(s->node, CalcStrID("phone"));
            if (phone < 0) continue;
            const auto& m = s->world->World(phone);
            const auto p = m.Translation() + m.Row(1) * .085f;
            float x, y;
            if (spatial::active()) x=320,y=240;
            else if (!ProjectHUDIcon(view, p, x, y)) continue;
            const float scale = spatial::active() ? .02f : .04f / scene::Dot(p - view.world.Translation(), view.world.Row(0));
            const float w = scale * view.projSide * 320, h = scale * view.projUp * 240;
            auto material = surface->material;
            material.space = render::Space2D::Ortho;
            material.blend.enable = true;
            material.anchor = c.anchor;
            material.wide = true;
            render::DisplayList flash;
            const render::MarkerScope at(*c.list, p.x, p.y, p.z, team->leader->marks, 5);
            render::DrawQuad2D(spatial::active() ? flash : *c.list, material, x - w, y - h, x + w, y + h, 0, 0, 1, 1, 0xffffffff);
            if (spatial::active()) spatial::marker(*c.list,flash,p);
        }
    }
    if (markers) SubmitCover(c);
}

void CHUDDesignatorManager::DynamicCreateDesignator(CAISoldier* s) {
    if (!s) return;
    if (CHUDDesignator* d = CreateDesignator()) {
        d->soldier = s;
        d->colour = HUDConfig().designators.colour;
    }
}

void CHUDDesignatorManager::SetupThirdAssetDesignator(CAITeam* t) {
    if (!t || third) return;
    third = CreateDesignator();
    if (!third) return;
    third->team = true;
    third->teamPtr = t;
    third->colour = HUDConfig().designators.colour;
}

void CHUDDesignatorManager::ClearThirdAssetDesignator() {
    if (third) {
        third->EndFlash();
        third->ClearFlag(CHUDDesignator::kShown);
        third->SetFlag(CHUDDesignator::kHidden, true);
        third->arrowColour = 0;
        third->colour = 0;
        third->teamPtr = nullptr;
    }
    third = nullptr;
}

CHUDIncomingFireIndMgr* CHUDIncomingFireIndMgr::Get() {
    static CHUDIncomingFireIndMgr m[2];
    return &m[coop::Index()];
}

// 0x200f88 with the shooter's GetWorldPos (slot 10)
void CHUDIncomingFireIndMgr::IncomingFire(const DesignatorView& v, const scene::Vec3& source) {
    const auto d = source - v.world.Translation();
    const float depth = scene::Dot(d, v.world.Row(0));
    const float side = scene::Dot(d, v.world.Row(2));
    if (depth < 0.1f || v.hExtend < std::abs(side * v.projSide / depth)) alpha[0.0f < side ? 1 : 0] = 1.0f;
}

// CHUDIncomingFireIndicator::Update 0x200bc8 for both
void CHUDIncomingFireIndMgr::Update(float dt) {
    const float fade = HUDConfig().Float(kHcfIncomingFade);
    const float rate = fade != 0.0f ? 1.0f / fade : 0.0f;
    for (float& a : alpha) {
        a -= dt * rate;
        if (a < 0.0001f) a = 0;
    }
}

// CHUDIncomingFireIndicator::Submit 0x200c30 for [0] left and [1] right
void CHUDIncomingFireIndMgr::Submit(const HUDCanvas& c) const {
    if (!c.list) return;
    const CHUDConfig& k = HUDConfig();
    const uint32_t colour = k.Colour(kHccIncomingMarker);
    const float wide = 320.0f * (CHUDDesignatorManager::Get()->View().hExtend - 1.0f);
    for (int dir = 0; dir < 2; ++dir) {
        const float a = alpha[dir];
        if (a <= 0.0001f) continue;
        const float s = dir == 1 ? 1.0f : -1.0f;
        const float x = 320.0f + s * (k.Float(kHcfIncomingX) + wide), y = k.Float(kHcfIncomingY);
        const float inner = x - s * k.Float(kHcfIncomingDepth), half = k.Float(kHcfIncomingHeight) / 2;
        const uint32_t clear = colour & 0x00ffffffu;
        const uint32_t lit = clear | uint32_t(uint8_t(int(float(colour >> 24) * a))) << 24;
        const Font::Vertex tri[3] = {{inner, y - half, clear, 0, 0}, {x, y, lit, 0, 0}, {inner, y + half, clear, 0, 0}};
        render::Material2D m;
        m.texture = 0;
        m.blend.enable = true;
        m.space = render::Space2D::Ortho;
        m.anchor = render::Anchor::Centre;
        m.wide = true;
        render::DrawTriangles2D(*c.list, m, tri, 3);
    }
}

void CHUDDesignatorManager::IncomingFire(int team) {
    const CAITeam* t = CAIManager::Get()->GetTeamFromUI(team);
    if (!t) return;
    const CHUDConfig& k = HUDConfig();
    for (int i = 0; i < m_count; ++i)
        if (m_d[i].teamPtr == t) {
            m_d[i].incomingColour = k.Colour(kHccIncomingFire);
            m_d[i].incoming = true;
            m_d[i].incomingTime = k.Float(kHcfIncomingFireTime);
        }
}

}  // namespace fsw::game
