#include "platform/frame_profile.h"
#include "game/late_camera.h"
#include "game/mission.h"
#include "game/partner_avatar.h"
#include "game/prop_occlusion.h"
#include "render/workers.h"
#include "main/motion_patch.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <unordered_map>

#include "assets/trace.h"
#include "effects/camera_gfx.h"
#include "effects/effects_level.h"
#include "effects/effects_manager.h"
#include "effects/fog_of_war.h"
#include "effects/particle_storm.h"
#include "game/ai_cellmap.h"
#include "game/ai_tuning.h"
#include "game/ai_voice.h"
#include "game/report.h"
#include "game/cinematic.h"
#include "game/hud_cmd.h"
#include "game/hud_compass.h"
#include "game/pc_options.h"
#include "import/pc/files.h"
#include "import/pc/handheld.h"
#include "game/hud_dpad.h"
#include "game/hud_gps.h"
#include "game/hud_widgets.h"
#include "game/input_map.h"
#include "game/inven.h"
#include "game/movement_cursor.h"
#include "game/objective_manager.h"
#include "game/orator.h"
#include "game/rules_manager.h"
#include "game/ui_config.h"
#include "game/weapon.h"
#include "interface/crc.h"
#include "mmi/system.h"
#include "script/script_manager.h"
#include "zero/zero_time.h"
#include "game/special_assets.h"
#include "sky/sky.h"
#include "utility/zero_file.h"
#include "ui/display_menu.h"
#include "platform/vita_parts.h"

namespace fsw::game {

MissionLevel::~MissionLevel() {
    poses.Finish();
    ForgetAnimationSets(&sets);
}

const CGameObject* MissionLevel::ObjectOf(int node) const {
    for (const auto& o : sim.objects)
        if (o->node == node) return o.get();
    return nullptr;
}

bool SetupMission(MissionLevel* out, StartMissionReplay startReplay) {
    ZeroCamera& camera = out->camera;
    // LoadLevel 0x16bbe0: CCinematicManager::CacheCinFiles(common), then the level's (CSettings' level name)
    CCinematicManager* cin = CCinematicManager::Get();
    cin->Reset();
    cin->CacheCinFiles(true, out->levelName.c_str());
    cin->CacheCinFiles(false, out->levelName.c_str());
    // Cinematic and aid clips enter the same queue as the level set. Patch
    // both before InitTables measures travel and actors take their first pose.
    const auto motion = MotionPatch();  // empty only in the collision generator
    for (auto& set : out->sets) {
        if (!motion.empty() && set.id == CalcStrCRC("soldier") && !ApplyMotion(motion, set, cin->SoldierClips())) {
            out->error = "Incompatible soldier motion data";
            return false;
        }
    }
    // PerMissionInit 0x16a660
    CSceneManager* sm = CSceneManager::Get();
    sm->Reset();
    sm->Setup(out->world);
    // CScriptManager::Setup (the script manager starts from its constructor's state for each mission)
    script::CScriptManager* scripts = script::CScriptManager::Get();
    scripts->Reset();
    scripts->Setup();
    CTrainingManager::Get()->Reset();
    CObjectiveManager::Get()->Initialise();  // (the constructor CScriptManager::CScriptManager reaches through Get)
    coop::ForEachView([&] {
        HUDInfoText().Reset();
        HUDCompassBox().Reset();
        CUICompass::Get()->Reset();
        HUDObjectiveBox().Reset();
    });
    for (float& f : g_HUDFlash) f = 0.0f;
    CInvenManager::Get()->Setup();  // (PerMissionInit's first call; once per run)
    MMI::BootLog("seam: PerMissionInit: CScreenBloom / CRealtimeTuner / "
                 "GameFeature::PreLoadAll / CAITuning / CAIResourceManager / CFlagManager: mission tasks");
    sky::Init_Sky();
    CSpecialAssetManager::Get()->Reset();  // (FreeLevel reloads CMortarStrike::Update's statics; Setup 0x1a0d28)
    CPropManager::Get()->Reset();  // (FreeLevel's redo_ctors: the weapon descriptors of the last level go)
    CPropManager::Get()->LoadHealthModifiers();
    CAIVOManager::Get()->Reset();
    CAIOratorManager::Get()->Reset();  // (the soldiers' orators of the last level go)
    CAIManager::Get()->Reset();  // (the level's AI registry; CAIManager::Setup itself comes later in PerMissionInit)
    CRagdoll::SetBodyLimit(Options().bodyLimit);  // (the body limit, like Faster AI awareness: for the whole mission)
    CAICellmap::Get()->Reset();  // (CBuilding::InitInstance loads level.cell)
    CAITuning::Get()->Setup();   // PerMissionInit after GameFeature::PreLoadAll: the level's ai.ini
    // LoadWLD 0x16c510: CAIDynamicCellPrototype::Setup (the pak's table), LoadGame -> LoadAll, then
    // CAICellmap::UpdateStaticProps (the pak's static props' dynamic cells)
    CAICellmap::Get()->SetPrototypes(&out->data.cellPrototypes);
    out->sim.LoadAll(out->world, out->data, &out->sets);
    SetSoldierSpawner([out](const LevelCharacter& r) { return out->sim.SpawnSoldier(out->world, out->data, r); });
    SetRagdollHumans(&out->sim.objects.Humans());
    // (each object's health / degradable fields reach the building's "|prp_" objects: CProp::SetupStaticProp; a
    // degradable one's cell is the one placed at its world matrix, from the pak or the navigation reference)
    std::vector<std::pair<scene::Vec3, CAIDynamicCell*>> staticCells;
    CAICellmap::Get()->UpdateStaticProps(
        out->data.staticProps, [out](int node) -> scene::Mat4 { return out->world.World(node); },
        [&](const LevelStaticProp& p, CAIDynamicCell* cell) {
            if (cell)
                staticCells.emplace_back(p.placement ? p.placement->Translation() : out->world.World(p.node).Translation(),
                                         cell);
        });
    std::unordered_map<int, CProp*> buildingParts;
    for (CProp* prop : CPropManager::Get()->Breakables())
        if (prop->world == &out->world) buildingParts.emplace(prop->node, prop);
    size_t staticParts = 0;
    for (const LevelStaticProp& p : out->data.staticPropObjects) {
        const auto it = buildingParts.find(p.node);
        if (it == buildingParts.end()) continue;
        CAIDynamicCell* cell = nullptr;
        if (p.prototype >= 0) {
            const scene::Vec3 at = out->world.World(p.node).Translation();
            for (const auto& [pos, c] : staticCells) {
                const scene::Vec3 d = pos - at;
                if (Dot(d, d) < 1e-4f) {
                    cell = c;
                    break;
                }
            }
        }
        it->second->SetupStaticProp(out->world, p, cell);
        ++staticParts;
    }
    MMI::BootLog("CAICellmap::UpdateStaticProps: %zu static props, %zu building parts", out->data.staticProps.size(),
                 staticParts);
    for (const std::string& s : out->sim.stats.seams) MMI::BootLog("seam: GameSimWorld::LoadAll %s", s.c_str());
    MMI::BootLog("seam: PerMissionInit after LoadWLD: CPhysicsManager / CEffectsManager / CBulletManager / "
                 "CProjectileManager / CPropManager / CSubtitleManager / CSpecialAssetManager / "
                 "LoadLightTree(level.ltr) / CAIManager / CRulesManager: mission tasks");
    // GameFeature::PostLoadAll (before LoadLightTree): 0x1094 the ui.ini reader (once per run)
    UIConfig::PostLoad();
    // CCameraManager::Get()->Setup() (ReadINI "camera.ini" from the level's memory files)
    coop::ForEachView([&] {
        CCameraManager* cm = CCameraManager::Get();
        cm->Reset();
        {
            ZeroFile ini("camera.ini", "rb");
            cm->Setup(&ini);
        }
    });
    camera.SetZoom(1.3962634f, 0.1f, 1500.0f, 1.0f);  // (far: DAT_0072f1e8 + 4 = 1500.0)
    out->secondCamera = camera;
    // CAIManager::Setup 0x2993a0 (after LoadLightTree / CInput::Reset): CAICellmap::Setup (the pathfinder, formations,
    // the teams' formation positions, the VO managers: with their parts)
    CAICellmap::Get()->Setup();
    CAIVOManager::Get()->Setup();
    CAIVOReportManager::Get()->Setup();
    // CRulesManager::Setup 0x198650 (after CAIManager::Setup): Load (rules.ini), BuildCoverZones 0x19f430 (the rest: its tasks)
    CRulesManager::Get()->Load();
    CAICellmap::Get()->BuildCoverZones();
    // CInvenManager::ApplyRules (after CRulesManager::Setup; CRulesManager +0x34: single player 0)
    CInvenManager::Get()->ApplyRules(LoadRulesAmmo(), false);
    // PerMissionInit: CInput::Reset, CHUDCmd::InitHandlerSetup (the HUD's widgets: HUD task), ..., then
    // CHUDCmd::SetupFinalize 0x1f5120: the default team (single player, no replay: 1), its leader viewed and selected,
    // CMainCamera::SwitchViewTo(the leader's object, 0)
    cin->Setup();  // CCinematicManager::Setup 0x17f000 (before CHUDCmd::InitHandlerSetup)
    CObjectiveManager::Get()->SetupIndicator(out->world);
    coop::ForEachView([&] {
        effects::CFogOfWar::Get()->Reset();
        CInputMapManager::Get()->Reset();
        CMovementCursor::Get()->SetWorld(&out->world);
        CMovementCursor::Get()->Reset();
        CMovementCursor::Get()->LoadVisuals();
        CHUDCmd* hud = CHUDCmd::Get();
        hud->Reset();
        CHUDGPSManager::SetLevelWorld(&out->world);  // (the GPS panel's object: LoadMesh into the level's tree)
        hud->InitHandlerSetup();
        // CActivateObjective::Setup 0x2d6060. InitHandlerSetup replaces the GPS manager.
        CHUDGPSManager::Get()->title = out->data.overallDescription;
        // CHUDDPad::Get's constructor (Initialise; its first caller is SetupFinalize's SetSelectedAISoldier)
        CHUDDPad::Get()->Reset(&out->world);
        CHUDDPad::Get()->Initialise();
    });
    // PerMissionInit starts the stream after InitHandlerSetup (0x16ab20)
    // and before SetupFinalize (0x16acd0) and Activate (0x16adf4).
    // A script can request its first movie during activation.
    if (startReplay && !startReplay(out->error)) return false;
    coop::ForEachView([&] { CHUDCmd::Get()->SetupFinalize(out->world); });
    // the end of PerMissionInit: CScriptManager::Activate (the level script's SetActive(true): the training script
    // loads its lesson)
    scripts->Activate();
    // CUIMenuManagerImplement::LaunchMenu(0) when the menus close (here: none open at the start): CInput::SetEnable,
    // CHUDCmd::EarlySetup, the primary captor (device 5) = CHUDCmd, the secondary (CInstructorController) only on
    // devices 1..4 when the primary is not 5
    coop::ForEachView([&] {
        CHUDCmd* hud = CHUDCmd::Get();
        hud->EarlySetup();
        for (int d = 1; d <= 6; ++d) CInput::SetCapture(d, nullptr);
        CInput::SetCapture(5, hud);
    });
    // the end of PerMissionInit: CSceneManager::PostLoad 0x1a8368: alpha 1 for every CHuman of the scene list whose
    // physics is active (CCFSoldierPhysics +0x120); the walk starts at the head's next, so the head (the last object
    // added) keeps the 0 of its Activate and fades in with its first updates
    {
        const auto& list = sm->Objects();
        for (size_t i = 1; i < list.size(); ++i)
            for (auto& o : out->sim.objects)
                if (auto* human = dynamic_cast<CHuman*>(o.get()); human && human->node == list[i].node &&
                                                                 human->physicsActive)
                    human->alpha = 1.0f;
    }
    // MissionHandler::Enter's caller: SetupLighting 0x16b780 (the pak's static lights: type 1, later)
    sm->SetupLighting(out->world, out->data.ambient, out->data.sunColour, out->data.sunDirection);
    sm->LightTree().Set(&out->data.lightTree);  // (PerMissionInit's LoadLightTree)
    sm->SyncScene(out->world);
    return true;
}

void SaveTickState(MissionLevel& m) {
    for (auto& o : m.sim.objects) {
        if (o->node >= 0) o->prevLocal = m.world.NodeAt(o->node).local;
        if (auto* a = dynamic_cast<CAnimObject*>(o.get())) a->prevPose = a->pose;
    }
}

void DrawMission(MissionLevel& m, render::DisplayList& list, const render::FrameLayout& layout, scene::RenderStats* st, bool draw) {
    scene::Scene& sc = m.world.Scene();
    // QoL options (game/pc_options.h): the far distance (PS2 g_PS2farPlane, PC the camera's own far distance: the
    // sky's VisibilityRange), the level fog, the stencil shadow pass (the PC's Shadows Off skips it), the bloom
    const PcOptions& opt = Options();
    const auto& camera = coop::Split() && coop::Index() ? m.secondCamera : m.camera;
    const float far = opt.drawDistance == DrawDistance::Pc ? camera.farZ : m.farPlane;
    sc.levelFog = opt.levelFog;
    sc.ps2Picture = ui::DisplayOptions().ps2Picture != 0;
    sc.bloomEnabled = opt.bloom && (sc.ps2Picture || sky::Info().bloom);
    sc.dynamicLights = opt.dynamicLights;
    sc.windowReflections = sc.pcProps = PcArtOn(opt, !pc::handheld::enabled && pc::installed());
    sc.shadows = opt.shadows != ShadowDetail::Off;
    // g_ParticleStorm (RenderViewport's denser fog, STENCIL::Draw's alpha) and ZeroVideo +0x5a60 (the faded
    // objects' Z write), both from CParticleStorm::enable
    auto* storm = effects::CParticleStorm::Get();
    sc.particleStorm = storm->Enabled();
    sc.tweakZWrite = storm->TweakZWrite();
    sc.farPlane = far;
    sc.cameraCuts = cameraCuts;
    sc.SetCamera(camera.View(far));
#ifndef __vita__
    late::Capture(sc, camera.local, draw);
#endif
    if (!draw) sky::RememberFlatView();
    // ProcessGame's drawing before CSceneManager::RenderAll: CParticleManager::Render, CEffectsManager::RenderBuffered
    // (the video camera)
    const scene::Mat4 cam = camera.local;
    PropOcclusion volumes;
    // An undrawn tick keeps only what the simulation reads. A blood drop still falls from the drawn pose.
    const bool upkeep = !draw && scene::undrawnUpkeep && !assettrace::Enabled();
    const bool readsPoses = effects::EffectsManager::Get()->ReadsPoses();
    const bool posed = !upkeep || readsPoses;
    const bool inView = draw && scene::poseInView && sc.cull && !readsPoses && !assettrace::Enabled();
    std::vector<CAnimObject*> restore;  // those whose bones hold a pose that is only for the picture
    const bool overlap = !upkeep && sc.cull && m.data.occluders.size() >= 32 && render::threadCount() > 1 &&
                         PropOcclusion::Needed(m.sim);
    // Only on presented frames and only when the level has no
    // authored boxes. The simulation always uses the WLD records.
    const bool hides = draw && scene::occludeRigidMeshes && scene::occlusionBuffer;
    const bool drawOnly = hides && sc.cull && m.data.occluders.empty() && !m.drawBoxes.empty() &&
                          render::threadCount() > 1;
    sc.preSubmit = [&] {
        // Render has now set the view width used by BoxVisible. Projection
        // needs no live transforms, so it can run alongside the ordered
        // bone writes. Join before particles or sky can change scene state.
        if (posed) {
            profile::Scope timer(profile::Poses);
            auto poses = [&] {
                FSW_VITA_TICK(PoseSetup, for (auto* a : m.sim.objects.Animated()) {
                    if (inView && a->OutOfView(sc)) continue;
                    a->inPicture = inView;
                    a->ApplyPose(m.world, true);
                    if (!a->visualPose.empty()) restore.push_back(a);
                });
                if (!upkeep) FSW_VITA_TICK(Fades, SetHumanRender(m));
            };
            if (overlap || drawOnly) {
                const bool borrow = render::threadCount() >= 3 && render::helpers()[0].outstanding();
                render::parallel(2, [&](unsigned lane) {
                    if (lane) volumes.Build(sc, drawOnly ? m.drawBoxes : m.data.occluders, cam.Translation(), false);
                    else poses();
                }, borrow);
            } else poses();
        }
        // Only reuse hulls already built alongside poses. Apply still
        // tests the restored simulation transforms after submission.
        if (hides && (overlap || drawOnly)) volumes.CollectDrawOccluders(sc);
        effects::SubmitParticles(sc, cam);
    };
    // RenderAll's step: the frame time of the ProcessGame that ran before this picture (0 for a picture drawn again
    // without one: the pause menu's)
    const float step = m.renderStep;
    m.renderStep = 0.0f;
    avatar::Partner partner;
    sc.updateLighting = [&] {
        auto* manager = CSceneManager::Get();
        if (upkeep) return manager->AgeLights(m.world, step);
        manager->UpdateDetail(m.world, camera.local, camera.zoom, opt.environmentHigh);
        manager->UpdateLighting(m.world, step);
        if (draw && coop::PartnerVR()) partner.install(m.world);
    };
    sc.Render(list, layout, st, draw);
    partner.restore(m.world);
    sc.drawOccluders.clear();
    sc.preSubmit = nullptr;
    sc.updateLighting = nullptr;
    // The next view and the next tick must both start from simulation locals.
    if (posed) {
        FSW_VITA_PART(Restore);
        for (auto* a : restore) a->ApplyPose(m.world);
    }
    { FSW_VITA_PART(Visibility); m.sim.flags.UpdateVisibility(sc, upkeep); }
    {
        FSW_VITA_PART(Occlusion);
        if (overlap) volumes.Apply(m.sim, m.world);
        else m.sim.UpdatePropOcclusion(m.world, m.data, cam.Translation());
    }
    // ProcessGame after GameFeature::SubmitAll: CFogOfWar::Render (before the HUD; not in a replay)
    if (draw) { FSW_VITA_PART(FogOfWar); effects::CFogOfWar::Get()->Render(m.world, sc, list, layout, st); }
    // then CParticleStorm::Update (ProcessGame's step) and Render with the main camera
    { FSW_VITA_PART(Storm); storm->Render(cam, ZeroTime::GetTimeMs(), step, draw ? &list : nullptr, layout, sc.fog.colour); }
    // then CCameraGFX::Render (the lens stains). ProcessGame runs both while CReplayManager::ShouldRender, which only a
    // replay's fast play turns off; the port's undrawn frames (headless, skipped presents) still drop the stains that
    // ended, so the count AddBlood reads stays the original's
    effects::CCameraGFX::Get()->Render(draw ? &list : nullptr);
}

void SetHumanRender(MissionLevel& m) {
    scene::Scene& sc = m.world.Scene();
    // CHuman::Render 0x10a410 (the scene objects' own Render): nothing at alpha 0, below 1 the colour 0x00ffffff
    // with alpha x 255 (truncated) in the alpha byte. (A ragdoll's +2 flag also skips it: the ragdoll task.)
    for (scene::SceneObject& so : sc.objects) {
        so.drawn = true;
        so.colour = 0xffffffffu;
    }
    // Index a block of humans by node without allocating a hash table
    // per view. Link backwards so repeated nodes are visited in order.
    // An opaque human restores visibility but leaves an earlier tint.
    const auto& humans = m.sim.objects.Humans();
    constexpr size_t count = 128;
    std::array<int, count> first, next;
    for (size_t start = 0; start < humans.size(); start += count) {
        first.fill(-1);
        const int size = int(std::min(count, humans.size() - start));
        for (int i = size - 1; i >= 0; --i) {
            int& head = first[size_t(humans[start + i]->node) % count];
            next[i] = head;
            head = i;
        }
        for (auto& so : sc.objects) {
            for (int i = first[size_t(so.node) % count]; i >= 0; i = next[i]) {
                const auto* h = humans[start + i];
                if (h->node != so.node) continue;
                so.drawn = 0.0f < h->alpha;
                if (h->alpha < 1.0f) so.colour = uint32_t(uint8_t(int(h->alpha * 255.0f))) << 24 | 0xffffffu;
            }
        }
    }
}

std::string DumpLitObjects(MissionLevel& m) {
    std::string s;
    char line[256];
    const auto& list = CSceneManager::Get()->Objects();
    for (size_t i = 0; i < list.size(); ++i) {
        const CSceneManager::LitObject& o = list[i];
        const CGameObject* g = m.ObjectOf(o.node);
        const char* kind = g ? g->Kind() : "CLODObject";
        const scene::Vec3 p = m.world.World(o.node).Translation();
        std::snprintf(line, sizeof line, "%u %s 0x%08x 0x%x %.4f %.4f %.4f\n", unsigned(i), kind, m.world.NodeAt(o.node).nameCrc,
                      o.flags, double(p.x), double(p.y), double(p.z));
        s += line;
    }
    return s;
}

}  // namespace fsw::game
