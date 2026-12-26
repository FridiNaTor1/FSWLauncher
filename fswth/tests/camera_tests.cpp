// The cameras. Without arguments: made-up scenes. With a recording of the original's camera (tools/th/cameratrace.py)
// as argument: the port's camera gets the same input in the same level and has to stand in the same places.
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraMisc.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/import/records.h"
#include "fswth/import/wld.h"
#include "fswth/import/world.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/PhysicsManager.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "fswth/tests/installed.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/utility/CBitStream.h"

using namespace fswth;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s:%d: %s\n", __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static bool Near(float a, float b, float room = 1e-4f) {
    return std::fabs(a - b) <= room;
}

static void Place(ZeroObject &object, const ZeroVector3 &position) {
    object.ChangeWorld() = GetIdentityMatrix();
    object.ChangeWorld().posit___ = ZeroVector4(position, 1.0f);
}

static bool Orthonormal(const ZeroMatrix &m) {
    const ZeroVector3 f = m.front___, u = m.up___, r = m.right___;
    return Near(f.GetLength(), 1.0f) && Near(u.GetLength(), 1.0f) && Near(r.GetLength(), 1.0f) && Near(f.Dot(u), 0.0f) &&
            Near(f.Dot(r), 0.0f) && Near(u.Dot(r), 0.0f);
}

static bool Same(const ZeroMatrix &a, const ZeroMatrix &b) {
    return ZeroVector3(a.front___).NearlyEquals(b.front___, 0.0f) && ZeroVector3(a.posit___).NearlyEquals(b.posit___, 0.0f);
}

static void TestMath() {
    for (float pan = -3.1f; pan < 3.1f; pan += 0.37f) {
        for (float tilt = -1.4f; tilt < 1.4f; tilt += 0.31f) {
            ZeroMatrix m = GetIdentityMatrix();
            CameraMisc::CalcOrient(pan, tilt, m);
            CHECK(Orthonormal(m));
            float pan2, tilt2;
            CameraMisc::CalcAnglesFromVector(m.front___, pan2, tilt2);
            CHECK(Near(pan, pan2, 1e-3f) && Near(tilt, tilt2, 1e-3f));
        }
    }
    CHECK(CameraMisc::OutsideDeadZone(0.5f) == 0.0f && CameraMisc::OutsideDeadZone(-1.0f) == -1.0f &&
            CameraMisc::OutsideDeadZone(0.75f) == 0.5f);
}

// Behind a man on an empty plain: the camera comes to rest at its distance and keeps it when he walks
static void TestMain() {
    CameraMain &camera = g_CameraManager->_CameraMain;
    camera.Clear();
    camera._ViewRadius = g_CameraTune._DefaultRadius;
    ZeroObject man;
    Place(man, ZeroVector3(5.0f, 0.0f, 5.0f));
    camera.SetReferenceObject(&man, false);
    camera.CutTo(1.0f);
    CHECK(Orthonormal(camera._WorldMat));
    for (int i = 0; i < 90; i++)
        camera.Update(0.033f);
    const ZeroMatrix rest = camera._WorldMat;
    for (int i = 0; i < 30; i++)
        camera.Update(0.033f);
    CHECK((ZeroVector3(rest.posit___) - ZeroVector3(camera._WorldMat.posit___)).GetLength() < 1e-2f);
    float pan, tilt;
    CameraMisc::CalcAnglesFromVector(camera._WorldMat.front___, pan, tilt);
    CHECK(Near(pan, 1.0f, 1e-2f));
    const ZeroVector3 distance = ZeroVector3(man._WorldMtx.posit___) - ZeroVector3(camera._WorldMat.posit___);
    CHECK(distance.GetLengthXZ() > 0.9f * camera._ViewRadius * std::cos(g_CameraTune._DefaultInclination) &&
            distance.GetLengthXZ() < 1.1f * camera._ViewRadius);
    for (int i = 0; i < 300; i++) {
        man.ChangeWorld().posit___.x += 1.5f * 0.033f;
        camera.Update(0.033f);
        CHECK(Orthonormal(camera._WorldMat));
        CHECK((ZeroVector3(man._WorldMtx.posit___) - ZeroVector3(camera._WorldMat.posit___)).GetLength() < 4.0f);
    }
    // saved and loaded it goes on as it was
    CBitStream stream(1024);
    camera.LoadSave(&stream, LSP_SAVE);
    CameraMain copy;
    stream.SeekBit(0);
    copy.LoadSave(&stream, LSP_LOAD);
    CHECK(Same(copy._WorldMat, camera._WorldMat) && copy._Azimuth == camera._Azimuth && copy._Radius == camera._Radius &&
            copy._bInertia == camera._bInertia);
    camera.SetReferenceObject(nullptr, false);
    camera.Clear();
}

static void TestStack() {
    CameraManager &manager = *g_CameraManager;
    manager.SetCamera(CAMERA_STACK_INDEX_GAMEPLAY, CAMERA_ID_MAIN);
    CHECK(manager.GetViewedCameraID() == CAMERA_ID_MAIN);
    manager.SetCamera(CAMERA_STACK_INDEX_DEBUG, CAMERA_ID_DEBUG_FREE);
    CHECK(manager.GetViewedCameraID() == CAMERA_ID_DEBUG_FREE);
    manager.SetCamera(CAMERA_STACK_INDEX_DEATH, CAMERA_ID_DEATH);
    CHECK(manager.GetViewedCameraID() == CAMERA_ID_DEBUG_FREE);
    manager.SetCamera(CAMERA_STACK_INDEX_DEBUG, CAMERA_ID_NONE);
    CHECK(manager.GetViewedCameraID() == CAMERA_ID_DEATH);
    manager.SetCamera(CAMERA_STACK_INDEX_DEATH, CAMERA_ID_NONE);
    CHECK(manager.GetViewedCameraID() == CAMERA_ID_MAIN);
}

// A level with its props and vehicles' places, but nobody in it
static bool LoadWorld(const std::filesystem::path &install, const std::string &name) {
    (new XBVideo)->Create(ZeroVideoDesc(nullptr), true, false);
    ZeroVideo::GetVideo()->_pCamera = ZeroVideo::GetVideo()->CreateCamera(1.0f, 1000.0f, 1.4f, 1.0f);
    CSoundEngineXACT::Get();
    CSettings::Init();
    CCampaignManager::_pCampaignManager = new CCampaignManager;
    import::MainTex shared;
    std::string error;
    auto pak = std::make_unique<import::WldPak>();
    const std::vector<uint8_t> file = test::ReadInstalledFile(install / "chapters" / (name + ".pak"));
    std::vector<uint8_t> textures;
    if (!test::LoadSharedTextures(install, textures, shared, error) || !pak->load(file, &error) || !test::TakeSharedTextures(*pak, shared, error)) {
        std::printf("%s: %s\n", name.c_str(), error.c_str());
        return false;
    }
    CRC world, mesh;
    for (const auto &temp : pak->tempFiles()) {
        import::World candidate;
        if (temp.data.size() <= 4 || temp.data[0] != import::World::kVersion || !candidate.read(temp.data))
            continue;
        world = CRC(static_cast<int>(temp.crc));
        for (const import::WorldChunk &chunk : candidate.chunks) {
            if (chunk.tag == import::WorldTag("WRLD") && chunk.data.size() >= sizeof(import::WLDWorld)) {
                import::WLDWorld record;
                std::memcpy(static_cast<void *>(&record), chunk.data.data(), sizeof record);
                mesh = CRC(static_cast<int>(record.mesh));
            }
        }
    }
    UsePAK(std::move(pak));
    InitLevel();
    CPropManager::Get().Setup();
    for (ZeroObject *part = FindMesh(mesh); part; part = part->GetSibling())
        part->UpdateWorldMatrix(true);
    CHavokManager::Get().Setup();
    CPhysicsManager::Get().Setup();
    return LoadWLD(world) == 1;
}

struct Worst {
    float value = 0.0f;
    int frame = 0;
    void Add(float difference, int at) {
        if (difference > value) {
            value = difference;
            frame = at;
        }
    }
};

static int Recording(const char *path) {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    std::ifstream in(path);
    if (!install || !in) {
        std::puts("needs FSW_TEST_TH_INSTALL and a recording");
        return 2;
    }
    CameraMain &camera = g_CameraManager->_CameraMain;
    camera.Clear();
    std::map<std::string, std::vector<float *>> start;
    const auto Number = [&](const char *name, float &f) { start[name] = {&f}; };
    const auto Vector = [&](const char *name, ZeroVector3 &v) { start[name] = {&v.x, &v.y, &v.z}; };
    CCameraPhysics &p = camera._Physics;
    Number("_Azimuth", camera._Azimuth);
    Number("_AzimuthVel", camera._AzimuthVel);
    Number("_Inclination", camera._Inclination);
    Number("_InclinationVel", camera._InclinationVel);
    Number("_Radius", camera._Radius);
    Number("_Zoom", camera._Zoom);
    Number("_VerticalOffset", camera._VerticalOffset);
    Number("_VerticalOffsetTarget", camera._VerticalOffsetTarget);
    Number("_VerticalOffsetSpeed", camera._VerticalOffsetSpeed);
    Number("_Rotation", camera._Rotation);
    Vector("_OldReferencePos", camera._OldReferencePos);
    Vector("_FilteredRef", camera._FilteredRef);
    Vector("_Physics._TargetPos", p._TargetPos);
    Vector("_Physics._LookatPos", p._LookatPos);
    Number("_Physics._PanOffset", p._PanOffset);
    Number("_Physics._PanAttenRadius", p._PanAttenRadius);
    Number("_Physics._TiltOffset", p._TiltOffset);
    Number("_Physics._TiltAttenRadius", p._TiltAttenRadius);
    for (auto &[name, control] : {std::pair<std::string, CCamAngControl *>{"_Physics._PanController.", &p._PanController},
                 {"_Physics._TiltController.", &p._TiltController}}) {
        Number((name + "_Target").c_str(), control->_Target);
        Number((name + "_Pos").c_str(), control->_Pos);
        Number((name + "_Vel").c_str(), control->_Vel);
        Number((name + "_OldTargetPos").c_str(), control->_OldTargetPos);
    }
    Vector("_Physics._OldTargetPos", p._OldTargetPos);
    Vector("_Physics._Vel", p._Vel);
    for (ZeroVector4 *row : {&p._Mat.front___, &p._Mat.up___, &p._Mat.right___, &p._Mat.posit___})
        for (float *f : {&row->x, &row->y, &row->z})
            start["_Physics._Mat"].push_back(f);

    ZeroObject man, head;
    camera._pReference = &man;
    camera._pPrevReference = &man;
    camera._pReferenceHelmet = &head;
    camera._bProcessUpdates = true;
    Worst position, direction, zoom, tilt;
    int frame = 0;
    float holdover = 0.0f;
    bool bAxes = false;
    for (std::string line; std::getline(in, line);) {
        std::istringstream words(line);
        std::string kind, name;
        words >> kind;
        if (kind == "level") {
            words >> name;
            if (!LoadWorld(install, name))
                return 2;
        } else if (kind == "holdover") {
            words >> holdover;
        } else if (kind == "start") {
            words >> name;
            for (float *f : start.at(name))
                CHECK(static_cast<bool>(words >> *f));
            p._Mat.posit___.w = 1.0f;
            camera._WorldMat = p._Mat;
        } else if (kind == "reference") {
            // another man: SetReferenceObject
            ZeroVector3 &from = camera._FilteredRef;
            words >> from.x >> from.y >> from.z;
            camera._OldReferencePos = from;
            camera._ReferenceVel.Set(0.0f, 0.0f, 0.0f);
        } else if (kind == "cut") {
            float pan;
            ZeroVector3 posit, helmet;
            words >> pan >> posit.x >> posit.y >> posit.z >> helmet.x >> helmet.y >> helmet.z;
            Place(man, posit);
            Place(head, helmet);
            camera.CutTo(pan);
        } else if (kind == "follow") {
            float azimuth, inclination, dt;
            words >> azimuth >> inclination >> dt;
            camera.Follow(azimuth, inclination, dt);
        } else if (kind == "cursors") {
            int moving = 0;
            bAxes = true;
            words >> moving >> CTargetCursor::Get()._bActive >> CGrenadeCursor::Get()._bActive;
            MovementCursor()._State = static_cast<CMovementCursor::TActiveState>(moving);
        } else if (kind == "frame") {
            float dt, x, y, inclination, bZoom, bInertia, want[15];
            ZeroVector3 posit, helmet;
            words >> dt >> x >> y >> inclination >> bZoom >> camera._ViewRadius >> camera._CinematicSpaceOffset >> bInertia >>
                    posit.x >> posit.y >> posit.z >> helmet.x >> helmet.y >> helmet.z;
            for (float &f : want)
                CHECK(static_cast<bool>(words >> f));
            camera._bZoom = bZoom != 0.0f;
            camera._bInertia = bInertia != 0.0f;
            Place(man, posit);
            Place(head, helmet);
            if (bAxes)
                camera.HandleAxes(x, y, dt);
            bAxes = false;
            tilt.Add(std::fabs(camera._Inclination - inclination), frame);
            camera.Update(frame == 0 ? dt + holdover : dt);
            const ZeroMatrix &m = camera._WorldMat;
            position.Add((ZeroVector3(m.posit___) - ZeroVector3(want[12], want[13], want[14])).GetLength(), frame);
            direction.Add((ZeroVector3(m.front___) - ZeroVector3(want[3], want[4], want[5])).GetLength(), frame);
            zoom.Add(std::fabs(camera._Zoom - want[2]), frame);
            if (std::getenv("TH_CAMERA_VERBOSE"))
                std::printf("%d: %g %g %g / %g %g %g  az %g / %g pan %g\n", frame, m.posit___.x, m.posit___.y, m.posit___.z,
                        want[12], want[13], want[14], camera._Azimuth, want[0], camera._StartFrameCamInfo._PanOffset);
            frame++;
        }
    }
    std::printf("%d frames, largest differences: position %g m (frame %d), direction %g (frame %d), zoom %g (frame %d), "
            "tilt of the stick %g (frame %d)\n", frame, position.value, position.frame, direction.value, direction.frame,
            zoom.value, zoom.frame, tilt.value, tilt.frame);
    CHECK(frame > 0 && position.value < 0.01f && direction.value < 0.01f && zoom.value < 0.001f);
    return failures ? 1 : 0;
}

// Which side of the picture the movement cursor is beyond: asked for the middle between its place on the map and the one
// in the picture, except close to the camera
static void TestCursorSide() {
    CMovementCursor &cursor = MovementCursor();
    cursor._State = CMovementCursor::INACTIVE_ACTST;
    cursor._CamMat = GetIdentityMatrix();
    cursor._Front2D = ZeroVector3(0.0f, 0.0f, 1.0f);
    cursor._Right2D = ZeroVector3(1.0f, 0.0f, 0.0f);
    cursor._CamZoom = 1.0f;
    cursor._PresentLocationData._WorldPos = ZeroVector3(4.0f, 0.0f, 2.0f);
    cursor._PresentLocationData._LogicalPos = ZeroVector3(0.0f, 0.0f, 5.0f);
    cursor.PushCamera(0.033f);
    CHECK(cursor._Offscreen == CMovementCursor::ONSCREEN);
    cursor._PresentLocationData._LogicalPos = ZeroVector3(0.0f, 0.0f, 1.0f);
    cursor.PushCamera(0.033f);
    CHECK(cursor._Offscreen == CMovementCursor::OFFSCREEN_RIGHT);
}

int main(int argc, char **argv) {
    if (argc > 1)
        return Recording(argv[1]);
    CHavokManager::Get().Setup();
    TestMath();
    TestMain();
    TestStack();
    TestCursorSide();
    std::printf("%d failures\n", failures);
    return failures ? 1 : 0;
}
