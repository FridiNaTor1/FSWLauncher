#include "fswth/runtime/debug_overlays.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/AIDebug.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/particles/CParticleDesc.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleEmitter.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/particles/CParticleMaterial.h"
#include "fswth/effects/particles/CParticleWind.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/network/CNetSyncHash.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleController.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CPhysWorld.h"
#include "fswth/runtime/debug_names.h"
#include "fswth/runtime/frame.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth::debug_overlays {

static bool s_bWinds, s_bParticles;

static void DrawVehicles(ZeroCamera *pCamera) {
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next) {
        CCore *pCore = pNode->info;
        CVehicle *pVehicle = pCore->_eType == CCore::CT_VEHICLE && pCore->_pActor ? pCore->GetVehicle() : nullptr;
        CPhysicalVehicle *pPhysical = pVehicle ? pVehicle->_pPhysicalVehicle : nullptr;
        if (!pPhysical || !pPhysical->_pData || !pPhysical->_pBody || !pPhysical->_pVehicleInstance)
            continue;
        if (s_bDebugDisplay)
            pPhysical->DebugRender(pCamera);
        if (s_bDebugController && pPhysical->GetController())
            pPhysical->GetController()->DebugRender(pCamera);
    }
}

static void DrawDecals(ZeroCamera *pCamera) {
    CDecalManager::Get().DebugRender(pCamera);
}

static void DrawWinds(ZeroCamera *pCamera) {
    for (auto *pNode = CParticleManager::Get().GetWindList().GetFirst(); pNode; pNode = pNode->next)
        pNode->info->DebugRender(pCamera);
}

static void DrawParticles(ZeroCamera *pCamera) {
    for (auto *pNode = CParticleManager::Get()._kEffects.GetFirst(); pNode; pNode = pNode->next)
        for (auto *pEmitter = pNode->info->_kEmitters.GetFirst(); pEmitter; pEmitter = pEmitter->next)
            if (CParticleRenderer *pRenderer = pEmitter->info->GetDesc()->GetRenderer())
                pRenderer->DebugRender(pEmitter->info, pNode->info->_WorldMtx, pCamera->_WorldMtx);
}

// ---- not in the original: what its people, its script and its map know ----

static bool s_bNames, s_bThreats, s_bPaths, s_bCells, s_bTriggers, s_bScriptPaths, s_bMasses, s_bStep;

static constexpr float NEAR_CELLS = 40.0f, NEAR_NAMES = 120.0f;
static const ZeroColor WHITE(0xffffffff), GREEN(0xff40ff40), RED(0xffff4040), YELLOW(0xffffff40), ORANGE(0xffff9020),
        BLUE(0xff4080ff), CYAN(0xff40ffff), GREY(0xff909090);

static float Far(ZeroCamera *pCamera, const ZeroVector3 &pos) {
    const ZeroVector3 way = pos - ZeroVector3(pCamera->_WorldMtx.posit___);
    return std::sqrt(way.Dot(way));
}

// Text with its middle over the place
static void TextAt(ZeroCamera *pCamera, const ZeroVector3 &pos, const ZeroColor &colour, const std::string &text) {
    CUIFont *pFont = CUIFont::GetFont(CRC("CONSOLE"));
    if (!pFont)
        pFont = CUIFont::GetFont(CRC("BookAntiguaBold12"));
    ZeroPoint<float> at;
    if (!pFont || !ProjectToScreen(pCamera, pos, at, 1.0f, 0.5f))
        return;
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const int x = static_cast<int>((at.x + 1.0f) * 0.5f * static_cast<float>(pVideo->_Width));
    const int y = static_cast<int>((1.0f - at.y) * 0.5f * static_cast<float>(pVideo->_Height));
    pFont->Draw(text.c_str(), x - pFont->GetWidth(text.c_str(), true, -1) / 2, y - pFont->GetHeight(true), colour,
            CUIFont::FONT_SHADOW, ZeroColor(0xff000000), -1);
}

template <typename F> static void EachActor(F f) {
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->_pActor)
            f(pNode->info, pNode->info->_pActor);
}

static void DrawNames(ZeroCamera *pCamera) {
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAIActor *pViewer = pViewed ? pViewed->_pActor : nullptr;
    EachActor([&](CCore *pCore, CAIActor *pActor) {
        const ZeroVector3 feet = pActor->GetFeetPos();
        if (Far(pCamera, feet) > NEAR_NAMES)
            return;
        const ZeroColor &colour = pActor->IsDead() ? GREY : pViewer && pActor->IsHostileTo(*pViewer) ? RED : pActor == pViewer ? WHITE : GREEN;
        TextAt(pCamera, feet + ZeroVector3(0.0f, pCore->_eType == CCore::CT_VEHICLE ? 3.0f : 2.0f, 0.0f), colour,
                debug_names::Text(pCore));
    });
}

static void DrawThreats(ZeroCamera *pCamera) {
    const ZeroVector3 chest(0.0f, 1.2f, 0.0f), belt(0.0f, 1.0f, 0.0f);
    EachActor([&](CCore *, CAIActor *pActor) {
        for (auto *pNode = pActor->_ThreatTracker._Threats.GetFirst(); pNode; pNode = pNode->next) {
            CAIThreat &threat = pNode->info;
            if (!threat.GetCore() || !threat.GetActor() || threat.IsGone())
                continue;
            const ZeroColor &colour = threat._bVisibleFromPosCache ? RED : threat.IsKnown() ? ORANGE : GREY;
            Debug::Line(pActor->GetFeetPos() + chest, threat.GetActor()->GetFeetPos() + belt, colour, true);
            if (!threat._bVisibleFromPosCache && threat.IsKnown())
                AIDebugDrawSphere(pCamera, colour, threat._LastKnownPos + belt, 0.4f);
        }
    });
}

static void DrawPaths(ZeroCamera *pCamera) {
    const ZeroVector3 up(0.0f, 0.15f, 0.0f);
    EachActor([&](CCore *pCore, CAIActor *pActor) {
        CAISoldier *pMan = pActor->GetSoldierPtr();
        CAISoldierPathAction *pAction = pMan && !pMan->IsDead() ? pMan->GetPathActionPtr() : nullptr;
        if (!pAction)
            return;
        ZeroVector3 from = pActor->GetFeetPos() + up;
        for (auto *pNode = pAction->_Path._Path.GetFirst(); pNode; pNode = pNode->next) {
            const ZeroVector3 to = pNode->info._Point + up;
            Debug::Line(from, to, CYAN, true);
            AIDebugDrawCircle(pCamera, pNode->info.IsSacred() ? ORANGE : CYAN, to, 0.15f, 0.0f);
            from = to;
        }
    });
}

static void DrawEdge(ZeroCamera *pCamera, CAICellEdge *pEdge) {
    const ZeroVector3 up(0.0f, 0.08f, 0.0f);
    const ZeroVector3 a = pEdge->GetV1() + up, b = pEdge->GetV2() + up;
    float height = 0.0f;
    ZeroColor colour(0xff206020);
    if (pEdge->IsWindow())
        colour = CYAN, height = 1.2f;
    else if (pEdge->IsDoor())
        colour = BLUE, height = 2.0f;
    else if (pEdge->IsHighCover())
        colour = RED, height = 1.8f;
    else if (pEdge->IsLowCover())
        colour = YELLOW, height = 0.5f;
    else if (pEdge->IsMedCover())
        colour = ORANGE, height = 1.0f;
    else if (pEdge->IsClosed())
        colour = GREY;
    if (height == 0.0f) {
        Debug::Line(a, b, colour, false);
        return;
    }
    const ZeroVector3 top(0.0f, height, 0.0f);
    ZeroVector3 points[4] = {a, b, b + top, a + top};
    AIDebugDrawPolygon(pCamera, colour, points, 4, true);
}

static void DrawCell(ZeroCamera *pCamera, CAICell *pCell) {
    const int count = pCell->GetEdgeCount();
    if (!count)
        return;
    const ZeroVector3 middle = pCell->GetPos();
    if (Far(pCamera, middle) > NEAR_CELLS)
        return;
    for (int i = 0; i < count; i++)
        DrawEdge(pCamera, pCell->GetEdge(static_cast<unsigned char>(i)));
    if (pCell->IsBlocked() || pCell->IsWeak())
        AIDebugDrawCircle(pCamera, pCell->IsBlocked() ? RED : ORANGE, middle, 0.3f, 0.08f);
}

static void DrawCells(ZeroCamera *pCamera) {
    CAICellmap &map = CAICellmap::Get();
    if (const ZeroList<CAICell *> *pCells = map.GetCellList())
        for (auto *pNode = pCells->GetFirst(); pNode; pNode = pNode->next)
            DrawCell(pCamera, pNode->info);
    for (auto *pNode = map.GetDynamicCellList().GetFirst(); pNode; pNode = pNode->next)
        if (pNode->info->IsActive())
            DrawCell(pCamera, pNode->info);
}

// The outline is the original's
static void DrawTriggers(ZeroCamera *pCamera) {
    for (auto *pNode = CScriptManager::Get()._ScriptTriggerList.GetFirst(); pNode; pNode = pNode->next) {
        pNode->info->Render(pCamera);
        if (auto *pBox = dynamic_cast<CBoxTriggerParser *>(pNode->info)) {
            const ZeroVector3 centre(pBox->GetMatrix().posit___);
            if (Far(pCamera, centre) < NEAR_NAMES)
                TextAt(pCamera, centre, RED, debug_names::Text(pBox->GetNameCRC()));
        }
    }
}

// The original's lines
static void DrawScriptPaths(ZeroCamera *pCamera) {
    for (auto *pNode = CScriptManager::Get()._PathList.GetFirst(); pNode; pNode = pNode->next) {
        pNode->info->Render(pCamera, nullptr);
        if (pNode->info->_kLocatorList.GetCount()) {
            const ZeroVector3 start = pNode->info->GetLocator(0)->_position;
            if (Far(pCamera, start) < NEAR_NAMES)
                TextAt(pCamera, start + ZeroVector3(0.0f, 0.5f, 0.0f), GREEN, debug_names::Text(pNode->info->_crcName));
        }
    }
}

// The original's crosses
static void DrawMasses(ZeroCamera *pCamera) {
    if (CPhysicalWorld *pWorld = CPhysicsManager::Get()._pPhysWorld)
        pWorld->DebugRenderParticles(pCamera);
}

static void DrawStep(ZeroCamera *) {
    const uint32_t ragdoll = CNetSyncHash::GetHavokHash()._hash, script = CNetSyncHash::GetScriptHash()._hash,
                   projectile = CNetSyncHash::GetProjectileHash()._hash, ai = CNetSyncHash::GetSoldierHash()._hash,
                   random = CNetSyncHash::GetRandomHash()._hash;
    Debug::Printf(WHITE, "step %u", frame::Count());
    Debug::Printf(WHITE, "state %08x", random ^ ragdoll ^ script ^ projectile ^ ai);
    Debug::Printf(GREY, "random %08x  ragdolls %08x  script %08x", random, ragdoll, script);
    Debug::Printf(GREY, "projectiles %08x  people %08x", projectile, ai);
}

std::vector<Overlay> &All() {
    static std::vector<Overlay> s_All = {
        {"vehicle.physdisplay", &s_bDebugDisplay, "the bodies, springs and wheels of the vehicles", DrawVehicles, true},
        {"vehicle.debugcontroller", &s_bDebugController, "where a vehicle on rails should be, its speed and its push", DrawVehicles, true},
        {"decal.debugdisplay", &CDecalManager::s_bDebugDisplay, "how full the decals' buffers are", DrawDecals, true},
        {"decal.moppdisplay", &CDecalManager::s_bDebugMoppDisplay, "the triangles bullets hit on the prop in the middle of the picture", DrawDecals, true},
        {"decal.spray", &CDecalManager::s_bDebugSprayEnable, "puts bullet holes where the camera looks", DrawDecals, true},
        {"wind.display", &s_bWinds, "the wind's direction and strength, and the tubes of rotors and passing vehicles", DrawWinds, true},
        {"particle.display", &s_bParticles, "the outlines of all particles", DrawParticles, true},
        {"script.triggers", &s_bTriggers, "the areas of the mission's triggers with their names", DrawTriggers, true},
        {"script.paths", &s_bScriptPaths, "the paths of the mission's script with their names", DrawScriptPaths, true},
        {"physics.masses", &s_bMasses, "the points cloth and ropes are made of", DrawMasses, true},
        {"people.names", &s_bNames, "names over people and vehicles: white the viewed man, green friends and civilians, red enemies, grey the dead", DrawNames, false},
        {"people.threats", &s_bThreats, "a line from everyone to each enemy he knows of: red seen, orange known (a ball where he was last known), grey only suspected", DrawThreats, false},
        {"people.paths", &s_bPaths, "the way each man walks now; orange points are never cut", DrawPaths, false},
        {"map.cells", &s_bCells, "the cells people walk in, 40 m around: yellow, orange and red low, middle and high cover, cyan windows, blue doors, grey closed", DrawCells, false},
        {"game.step", &s_bStep, "the step's number and the state's hash with its parts", DrawStep, false},
    };
    return s_All;
}

void Render(ZeroCamera *pCamera) {
    std::vector<Overlay> &all = All();
    if (std::ranges::none_of(all, [](const Overlay &o) { return *o.value; })) {
        Debug::Discard();
        return;
    }
    // Decals take their random numbers from the game's
    ZeroRandom &random = CRandomManager::Get().GetEffectsRand();
    const ZeroRandom before = random;
    std::vector<void (*)(ZeroCamera *)> done;
    for (const Overlay &overlay : all) {
        if (!*overlay.value || std::ranges::find(done, overlay.draw) != done.end())
            continue;
        done.push_back(overlay.draw);
        overlay.draw(pCamera);
    }
    random = before;
    Debug::Render(pCamera);
}

}  // namespace fswth::debug_overlays
