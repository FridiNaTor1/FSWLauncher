// Small scenes drawn by the engine's own classes on a hidden display, for a look at one thing at a time and for the
// validation layers:  th_draw_scenes SCENE FILE [WxH [DATA]] writes FILE-2.png; DATA: the installed game
//   th_draw_scenes level FILE WxH DATA PAK VIEW...  a level without its people, seen from places of its own. A VIEW is
//   fifteen numbers with commas in between: the camera's front, up, right and place, field of view, near and far plane;
//   the last of 45 frames of each is written (FRAMES=n)
//   th_draw_scenes views FILE WxH DATA PAK COUNT SEED  the same level from COUNT places somebody could stand at or look
//   from, chosen by the seed; the first and the last of FRAMES frames of each are written, and what was hidden is listed
//   th_draw_scenes views ... COUNT SEED film,change  film: half of the cameras are those of films, right before a wall, in it
//   and behind it, over the water, leaning, with other fields of view; change: in each picture a script or a shot does
//   something to one thing near the camera
// PICTURE=NAME=0,...: the switches of fswth/runtime/picture.h
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

#include "fswth/import/leveldata.h"
#include "fswth/import/records.h"
#include "fswth/import/wld.h"
#include "fswth/import/world.h"
#include "fswth/effects/xbeffects/WarmEffect.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/main/CApplicationManager.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/InitHandler.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/effects/CFly.h"
#include "fswth/effects/CGnat.h"
#include "fswth/effects/CLaserAim.h"
#include "fswth/effects/CSimpleShadow.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/effects/xbeffects/HeatEffect.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/effects/CDecalBuffer.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CEmitter.h"
#include "fswth/effects/CLeaves.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/main/PakScene.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/managers/occlusion.h"
#include "fswth/objects/CLODObject.h"
#include "fswth/objects/buildings/Building.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/objects/flags/CFlagManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/display.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/picture.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/foliage/CBillboardTree.h"
#include "fswth/effects/CScreenBloom.h"
#include "fswth/sky/SkyHorizon.h"
#include "fswth/sky/SkyInfo.h"

using namespace fswth;

static ZeroCamera *g_Camera;

static XBSurface *Checker(int size, _D3DFORMAT format) {
    auto *surface = new XBSurface(CRC("checker"), size, size, 1, format);
    auto *texel = static_cast<unsigned char *>(surface->Lock(0));
    for (int y = 0; y < size; y++)
        for (int x = 0; x < size; x++, texel += 4) {
            const bool light = ((x ^ y) & 8) != 0;
            texel[0] = light ? 255 : 40;
            texel[1] = static_cast<unsigned char>(x * 255 / size);
            texel[2] = static_cast<unsigned char>(y * 255 / size);
            texel[3] = static_cast<unsigned char>(x < size / 2 ? 255 : 128);
        }
    surface->Unlock(0);
    return surface;
}

// A rectangle in pixels, with texels when the format is one of a texture
static void Quad(ZeroMaterial *mtl, uint32_t format, float x, float y, float w, float h, float u, float v,
    ZeroColor c) {
    ZeroRenderDescriptor desc;
    desc.format = format;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    rec.AddVertexPos(x, y, 0.0f, 1.0f);
    rec.AddVertexPos(x, y + h, 0.0f, 1.0f);
    rec.AddVertexPos(x + w, y, 0.0f, 1.0f);
    rec.AddVertexPos(x + w, y + h, 0.0f, 1.0f);
    for (int i = 0; i < 4; i++) {
        rec.AddVertexColor(c);
        if (format & 0x100)
            rec.AddVertexUV(0, i & 2 ? u : 0.0f, i & 1 ? v : 0.0f);
    }
    desc.Unlock();
    ZeroVideo::GetVideo()->Render(desc, mtl);
}

static ZeroRenderState g_Blend[] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};

static void Screen() {
    XBVideo *video = XBVideo::GetVideo();
    static auto *plain = video->CreateCustomMaterial(g_Blend, nullptr, nullptr, nullptr, nullptr);
    static auto *texture = video->CreateCustomMaterial(g_Blend, g_TexStatesClamp, nullptr, nullptr, nullptr);
    static XBSurface *linear = Checker(64, D3DFMT_LIN_A8R8G8B8);
    plain->AttachShader(VSH2D_T0, PSH_T0);
    texture->AttachShader(VSH2D_T1, PSH_T1);
    texture->SetTexGroup(ZeroTexGroup::Create(linear, nullptr, nullptr, nullptr));
    Quad(plain, 0x11, 0, 0, 640, 40, 0, 0, ZeroColor(0xff800000));      // red over the whole width
    Quad(plain, 0x11, 0, 440, 320, 40, 0, 0, ZeroColor(0xff008000));    // green, left half
    Quad(texture, 0x111, 64, 80, 128, 128, 64, 64, ZeroColor(0xffffffff));
    Quad(texture, 0x111, 224, 80, 64, 64, 64, 64, ZeroColor(0xffffffff));  // a texel is a pixel
    Quad(plain, 0x11, 320, 80, 128, 128, 0, 0, ZeroColor(0xff0000ff));
    Quad(plain, 0x11, 384, 144, 128, 128, 0, 0, ZeroColor(0x80ffff00));
    video->EasyScreenPoly(g_Camera, 480, 300, 100, 100, ZeroColor(0x80ffffff));
    video->CopyTexture(video->GetBackbuffer(), video->GetBlurTexture(), 1.0f, false);
    video->CopyTexturePosRect(video->GetBlurTexture(), video->GetBackbuffer(), 0.1f, 0.5f, 0.3f, 0.3f, 1.0f, false);
    video->ClearPosRect(video->GetBackbuffer(), ZeroColor(0xff00ffff), 0.5f, 0.7f, 0.1f, 0.1f, 0.5f, false);
}

// The menus' fonts, the text on the wide screen, a button's picture in it
static void Text() {
    static const bool loaded = LoadLevel("Chapters\\Shell.pak");
    if (!loaded)
        return;
    static const bool ready = (InitShell(), true);
    int y = 20;
    for (auto *node = CUIFont::_fontDatabase.Minimum(); ready && node; node = node->Next()) {
        CUIFont *font = node->info;
        font->Draw(u"Full Spectrum Warrior: Ten Hammers \"0123\" \u00e9\u00df", 20, y, ZeroColor(0xffffffff), 0,
                ZeroColor(0xff000000), -1);
        y += font->GetHeight(true) + 4;
        font->Draw(u"Shadow, half red", 20, y, ZeroColor(0x80ff0000), CUIFont::FONT_SHADOW, ZeroColor(0xff000000), -1);
        font->Draw(u"Outline", 320, y, ZeroColor(0xffffff00), CUIFont::FONT_OUTLINE, ZeroColor(0xff0000ff), -1);
        y += font->GetHeight(true) + 4;
    }
}

static std::vector<std::string> g_Args;
static int g_Frame;
static const bool g_List = std::getenv("LIST") != nullptr;  // List() of each view
static const int FRAMES_OF_A_VIEW = std::getenv("FRAMES") ? std::atoi(std::getenv("FRAMES")) : 45;  // LOD objects fade

static void AddMesh(const import::Matrix &matrix, uint32_t mesh, uint32_t flags) {
    ZeroObject *object = LoadMesh(nullptr, CRC(static_cast<int>(mesh)), true);
    if (!object)
        return;
    if (object->GetChild())
        object->GetChild()->SetLocalMatrix(GetIdentityMatrix());
    ZeroMatrix local;
    std::memcpy(static_cast<void *>(&local), &matrix, sizeof local);
    object->SetLocalMatrix(local);
    object->UpdateWorldMatrix(true);
    CSceneManager::Get().AddSceneObject(object, flags);
}

// What CPropManager::SetupStaticProps does for the renderer
static bool SetupStaticProps() {
    std::vector<import::StaticProp> props;
    if (!import::ReadStaticProps(*GetPAK(), props))
        return false;
    const PakScene &scene = GetPakScene();
    std::map<uint32_t, ZeroObject *> objects;
    for (size_t i = 0; i < scene.GetObjects().size(); i++)
        objects[scene.GetTree().objects[i].offset] = scene.GetObjects()[i];
    for (const import::StaticProp &prop : props) {
        ZeroObject *object = objects[prop.objectOffset];
        if (!object)
            continue;
        if (!object->parent || !(object->GetParent()->_Flags & 0x200))
            CSceneManager::Get().AddSceneObject(object, 2);
        if (const uint32_t flags = (prop.record.gfxFlags & 3u) << 19)
            object->SetFlagsRecursive(0x180000, flags);
        if (object->IsTypeID(CLODObject::rtti.typeId))
            static_cast<CLODObject *>(object)->SetFadeDistance(prop.record.lodDistance);
        if (prop.record.subtype == 0x965da23b || prop.record.subtype == 0xce5162ec) {
            StaticPropDescriptor desc{};
            desc.prop = object;
            desc.subtype = CRC(static_cast<int>(prop.record.subtype));
            desc.parameter = CRC(static_cast<int>(prop.record.parameter));
            CBillboardTree::Create(&desc);
        }
    }
    return true;
}

static const char *Name(CRC crc) {
    static char number[16];
    for (std::string_view name : GetPAK()->names())
        if (CRC(std::string(name).c_str()) == crc)
            return name.data();
    std::snprintf(number, sizeof number, "%08x", crc.crc);
    return number;
}

static int g_Views;  // so many places are still to be chosen
static int g_Seed;
static bool g_bFilm, g_bChange;

static float Between(std::mt19937 &random, float a, float b) {
    return a + (b - a) * static_cast<float>(random() >> 8) / 16777216.0f;
}

static void CollectNodes(ZeroObject &object, std::vector<ZeroObject *> &nodes) {
    if (object._pMesh)
        nodes.push_back(&object);
    for (ZeroObject *child = object.GetChild(); child; child = child->GetSibling())
        CollectNodes(*child, nodes);
}

// The boxes of what has water on it
static std::vector<occlusion::Bounds> FindWaters() {
    std::vector<occlusion::Bounds> waters;
    std::vector<ZeroObject *> nodes;
    const CSceneManager &scene = CSceneManager::Get();
    for (uint32_t i = 0; i < scene._dwNumObjects; i++)
        CollectNodes(*scene._lpObjects[i]._pObject, nodes);
    for (const ZeroObject *node : nodes)
        for (short i = 0; i < node->_pMesh->_paMaterials.GetCount(); i++)
            if (occlusion::Bounds box; node->_pMesh->_paMaterials[i]->_Attrib.type == MTL_TYPE_WATER && occlusion::GetBounds(*node, box)) {
                waters.push_back(box);
                break;
            }
    return waters;
}

// A man's eyes, the camera behind a team, now and then one of a film high above; over the cells people walk on
static void ChooseViews() {
    import::CellMap map;
    if (const import::WldPak::File *file = GetPAK()->findFile("level.cell"))
        map.read(file->data);
    std::mt19937 random(static_cast<unsigned>(g_Seed));
    const auto between = [&random](float a, float b) { return Between(random, a, b); };
    const std::vector<occlusion::Bounds> waters = g_bFilm ? FindWaters() : std::vector<occlusion::Bounds>();
    while (g_Views-- > 0 && !map.cells.empty()) {
        const import::CellMap::Cell &cell = map.cells[random() % map.cells.size()];
        float x = 0.0f, z = 0.0f, sum = 0.0f;
        for (const import::CellMap::Edge &edge : cell.edges) {
            const float weight = between(0.05f, 1.0f);
            x += edge.a.x * weight, z += edge.a.y * weight, sum += weight;
        }
        if (sum <= 0.0f)
            continue;
        const float kind = between(0.0f, 1.0f);
        float yaw = between(0.0f, 6.2831853f);
        const float height = kind < 0.4f ? between(0.7f, 1.8f) : kind < 0.8f ? between(1.8f, 4.0f) : between(4.0f, 14.0f);
        float pitch = kind < 0.8f ? between(-0.35f, 0.2f) : between(-0.8f, 0.0f);
        ZeroVector3 eye(x / sum, cell.plane + height, z / sum);
        float roll = 0.0f, fov = 1.3962634f;
        const char *what = "cell";
        if (const float film = g_bFilm ? between(0.0f, 1.0f) : 0.0f; film > 0.85f && !waters.empty()) {
            const occlusion::Bounds &water = waters[random() % waters.size()];
            eye.Set(water.centre.x + between(-1.0f, 1.0f) * water.half.x, water.centre.y + water.half.y + between(0.3f, 8.0f),
                    water.centre.z + between(-1.0f, 1.0f) * water.half.z);
            what = "water";
        } else if (film > 0.5f) {
            const ZeroVector3 way(std::sin(yaw), pitch, std::cos(yaw));
            const ZeroVector3 from = eye;
            CHavokUtils::CCastResult wall(1);
            if (CHavokUtils::CastRay(from, from + way * 60.0f, wall, HK_LAYER_RAYCAST_DEFAULT, 0)) {
                const float place = between(0.0f, 3.0f);
                eye = wall._kPoint + way * (place < 1.0f ? between(-0.7f, 0.0f) : place < 2.0f ? between(0.0f, 0.5f) : between(0.5f, 12.0f));
                yaw = between(0.0f, 6.2831853f);
                what = place < 1.0f ? "before a wall" : place < 2.0f ? "in a wall" : "behind a wall";
            }
        }
        if (g_bFilm && random() % 3 == 0) {
            roll = between(-0.5f, 0.5f), fov = between(0.3f, 1.8f);
            pitch = between(-0.9f, 0.4f);
        }
        const float s = std::sin(yaw), c = std::cos(yaw), p = std::sin(pitch), q = std::cos(pitch), rs = std::sin(roll), rc = std::cos(roll);
        const ZeroVector3 up(-s * p, q, -c * p), right(-c, 0.0f, s);
        const ZeroVector3 u = up * rc + right * rs, r = right * rc - up * rs;
        char text[400];
        std::snprintf(text, sizeof text, "%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,%g,0.1,%g", s * q, p, c * q, u.x, u.y,
                u.z, r.x, r.y, r.z, eye.x, eye.y, eye.z, fov, skyInfo.visibilityRange);
        g_Args.emplace_back(text);
        std::printf("view %zu of cell %s (%s): %s\n", g_Args.size() - 1, cell.name.c_str(), what, text);
    }
}

// What scripts, shots and explosions do to what stands: it goes and comes back, moves, turns as a door does, has another mesh
// or none, a lamp shines on it for a moment. After a while all is as it was
static void ChangeSomething() {
    struct Later {
        int frame;
        std::function<void()> undo;
    };
    static std::vector<Later> s_Later;
    static std::mt19937 s_Random(static_cast<unsigned>(g_Seed));
    for (size_t i = 0; i < s_Later.size();)
        if (s_Later[i].frame <= g_Frame) {
            s_Later[i].undo();
            s_Later.erase(s_Later.begin() + static_cast<std::ptrdiff_t>(i));
        } else {
            i++;
        }
    CSceneManager &scene = CSceneManager::Get();
    const ZeroVector3 eye(g_Camera->_WorldMtx.posit___);
    LitObject *lit = nullptr;
    for (int i = 0; i < 200 && !lit && scene._dwNumObjects; i++) {
        LitObject &some = scene._lpObjects[s_Random() % scene._dwNumObjects];
        const ZeroVector4 &ball = some._pObject->GetCentre();
        const ZeroVector3 way(ball.x - eye.x, ball.y - eye.y, ball.z - eye.z);
        if (std::sqrt(way.Dot(way)) - ball.w < 25.0f)
            lit = &some;
    }
    std::vector<ZeroObject *> nodes;
    if (lit)
        CollectNodes(*lit->_pObject, nodes);
    if (nodes.empty())
        return;
    ZeroObject *node = nodes[s_Random() % nodes.size()];
    const int until = g_Frame + 1 + static_cast<int>(s_Random() % 8);
    node->AddRef();
    const auto later = [&](std::function<void()> undo) {
        s_Later.push_back({until, [node, undo = std::move(undo)] {
            undo();
            node->Release();
        }});
    };
    switch (const unsigned kind = s_Random() % 6) {
    case 0:
        node->SetHidden(!node->IsHidden());
        later([node] { node->SetHidden(!node->IsHidden()); });
        break;
    case 1:
    case 2: {
        const ZeroMatrix was = node->GetLocalMatrix();
        ZeroMatrix now = was;
        if (kind == 1 || node != lit->_pObject) {
            // (what is known of a thing's size is its root's: a part of it stays in there)
            const float far = node == lit->_pObject ? 1.5f : 0.15f;
            const float x = Between(s_Random, -far, far), y = Between(s_Random, -far, far), z = Between(s_Random, -far, far);
            now.posit___.Set(was.posit___.x + x, was.posit___.y + y, was.posit___.z + z, was.posit___.w);
        } else {
            const float turn = Between(s_Random, -1.6f, 1.6f), s = std::sin(turn), c = std::cos(turn);
            const ZeroVector4 f = was.front___, r = was.right___;
            now.front___.Set(f.x * c + r.x * s, f.y * c + r.y * s, f.z * c + r.z * s, f.w);
            now.right___.Set(r.x * c - f.x * s, r.y * c - f.y * s, r.z * c - f.z * s, r.w);
        }
        node->SetLocalMatrix(now);
        node->UpdateWorldMatrix(true);
        later([node, was] {
            node->SetLocalMatrix(was);
            node->UpdateWorldMatrix(true);
        });
        break;
    }
    case 3: {
        ZeroMesh *mesh = node->_pMesh;
        mesh->AddRef();
        node->AttachMesh(nullptr);
        later([node, mesh] {
            node->AttachMesh(mesh);
            mesh->Release();
        });
        break;
    }
    case 4: {
        const ZeroVector4 &ball = node->GetCentre();
        scene.CreateDynamicLight(ZeroColorValue(1.0f, 0.8f, 0.5f, 1.0f), nullptr,
                ZeroVector3(ball.x, ball.y + 1.0f, ball.z), Between(s_Random, 3.0f, 12.0f), 0.3f);
        node->Release();
        break;
    }
    default: {
        ZeroObject *root = lit->_pObject;
        const uint32_t flags = lit->_Flags;
        if (lit->_Shadows.GetCount()) {
            node->Release();
            break;
        }
        root->AddRef();
        scene.RemoveObject(root);
        later([root, flags] {
            CSceneManager::Get().AddSceneObject(root, flags);
            root->Release();
        });
    }
    }
}

// What CGameWorld::LoadWLD makes that is to be seen and stands still
static bool PlaceLevel(const char *pak) {
    Init_Sky();
    CScreenBloom::Get().initAll();  // PerMissionInit does
    if (!LoadLevel((std::string("Chapters\\") + pak).c_str()))
        return false;
    InitLevel();
    SetupParticles();
    CHavokManager::Get().Setup();
    CDecalManager::Get().Setup();
    CFlagManager::Get().Setup();
    CSceneManager &scene = CSceneManager::Get();
    scene.Setup();
    SetupLighting();
    const import::WldPak::File *file = nullptr;
    import::World world;
    for (const import::WldPak::File &f : GetPAK()->tempFiles())
        if (world.read(f.data))
            file = &f;
    if (!file || !world.read(file->data))
        return false;
    for (const import::WorldChunk &chunk : world.chunks) {
        import::WLDProp prop;
        import::WLDAnimProp anim;
        if (chunk.tag == import::WorldTag("WRLD")) {
            CGameWorld::_pBuilding = new CBuilding;
            CGameWorld::_pBuilding->InitInstance(reinterpret_cast<const WLDWorld *>(chunk.data.data()));
            Load_Sky("level.sky");
            Build_Sky();
            CParticleManager::Get().CreateAmbientWind(skyInfo.windDirection, skyInfo.windDirectionChangeSpeed,
                    skyInfo.windMinSpeed, skyInfo.windMaxSpeed, skyInfo.windGustFrequency, 15.0f);
        } else if (chunk.tag == import::WorldTag("PROP") || chunk.tag == import::WorldTag("SWPN")) {
            if (import::ReadRecord(chunk.data, prop))
                AddMesh(prop.matrix, prop.mesh, 6);
        } else if (chunk.tag == import::WorldTag("APRP")) {
            if (import::ReadRecord(chunk.data, anim))
                AddMesh(anim.matrix, anim.mesh, 6);
        } else if (chunk.tag == import::WorldTag("PRTC")) {
            WLDParticleEffect effect;
            if (!import::ReadRecord(chunk.data, effect))
                continue;
            CParticleManager::Get().ParseAndCreate(&effect);
            if (g_List)
                std::printf("effect %s: %s at %.1f,%.1f,%.1f\n", Name(effect.name), Name(effect.desc),
                        effect.matrix.posit___.x,
                        effect.matrix.posit___.y, effect.matrix.posit___.z);
        } else if (chunk.tag == import::WorldTag("FLAG")) {
            WLDCloth cloth;
            if (chunk.data.size() != sizeof(cloth))
                continue;
            std::memcpy(static_cast<void *>(&cloth), chunk.data.data(), sizeof(cloth));
            CFlagManager::Get().CreateFlag(&cloth);
            if (g_List)
                std::printf("cloth %s: type %d of %s, %s at %.1f,%.1f,%.1f to %.2f,%.2f\n", Name(cloth.name),
                        cloth.type, Name(cloth.instanceOf), Name(cloth.texture), cloth.matrix.posit___.x,
                                cloth.matrix.posit___.y, cloth.matrix.posit___.z,
                        cloth.matrix.front___.x, cloth.matrix.front___.z);
        } else if (chunk.tag == import::WorldTag("EMT2")) {
            WLDEmitter emitter;
            if (import::ReadRecord(chunk.data, emitter))
                CEmitter::ParseAndCreate(&emitter);
        } else if (chunk.tag == import::WorldTag("LGHT")) {
            struct { float pos[3]; uint32_t color; float radius; int anim; uint32_t second, parent; } light;
            if (!import::ReadRecord(chunk.data, light))
                continue;
            const ZeroVector3 pos(light.pos[0], light.pos[1], light.pos[2]);
            const ZeroColorValue color{ZeroColor(light.color)}, second{ZeroColor(light.second)};
            if (light.anim)
                scene.CreateAnimLight(CRC(static_cast<int>(light.parent)), light.anim, color, second, pos,
                        light.radius, -1.0f);
            else
                scene.CreateStaticLight(color, pos, light.radius);
        }
    }
    if (!SetupStaticProps())
        return false;
    scene.LoadLightTree("level.ltr");
    scene.PostLoad();
    if (g_Views)
        ChooseViews();
    FreeTMP();
    return true;
}

// What the frame is made of: bucket, object, material, colours, for each mode the vertex and pixel program, textures
static void List() {
    XBVideo *video = XBVideo::GetVideo();
    for (int b = 0; b < 16; b++)
        for (short i = 0; i < video->_Buckets[b].GetCount(); i++) {
            const ZeroRenderItem &item = video->_Buckets[b][i];
            const ZeroVector4 &pos = item._pObject->_WorldMtx.posit___;
            std::printf("%x", b);
            for (const ZeroObject *o = item._pObject; o; o = static_cast<const ZeroObject *>(o->parent))
                std::printf(" %s", Name(o->id));
            std::printf(" [%d] at %.1f,%.1f,%.1f lit %d colour %08x paint %08x dmg %g", item._nPrim, pos.x, pos.y,
                    pos.z,
                    item._nLighting, static_cast<uint32_t>(item._Color), static_cast<uint32_t>(item._MtlPaint),
                    item._DmgValue);
            if (item._nPrim >= 0) {
                auto *mtl = static_cast<XBMaterial *>(item._pObject->_pMesh->_paMaterials[item._nPrim]);
                const auto *desc = item._pObject->_pMesh->GetPrimitive(item._nPrim);
                std::printf(" flags %x format %x", mtl->_AttribFlags, desc->format);
                for (int mode = 0; mode < GFXMODE_COUNT; mode++)
                    if (const XBShader *shader = mtl->_ShaderGroup.getShader(static_cast<TGfxMode>(mode), 0))
                        std::printf(" %d:v%d,p%d", mode, shader->_VSH, shader->_PSH);
                for (const ZeroTexGroup *group : mtl->_pTexGroups) {
                    std::printf(" |");
                    for (int t = 0; group && t < 4; t++)
                        if (group->_pTextures[t])
                            std::printf(" %s", Name(group->_pTextures[t]->id));
                }
            }
            std::printf("\n");
        }
}

// EFFECT=name,...: what the game starts, in front of the camera
static void Effects(bool start) {
    static const std::string names = std::string(",") + (std::getenv("EFFECT") ? std::getenv("EFFECT") : "") + ",";
    const auto wanted = [](const char *name) { return names.find(std::string(",") + name + ",") != std::string::npos; };
    CEffectsManager &effects = CEffectsManager::Get();
    if (g_Frame == 0)
        effects.Setup();
    const ZeroMatrix &eye = g_Camera->_WorldMtx;
    const ZeroVector3 front(eye.front___), up(0.0f, 1.0f, 0.0f), right(eye.right___), at(eye.posit___);
    const int frame = g_Frame % FRAMES_OF_A_VIEW;
    if (start && wanted("sepia"))
        XBMovieEffect::Get().Start(0.01f, XBMovieEffect::s_DefaultColor);
    if (wanted("streak"))
        effects.FireGun(at + right * 2.0f - up, at + front * 40.0f - right * 6.0f, true, CRC(0), false, false);
    if (wanted("shell") && frame % 3 == 0)
        effects.CreateShell(at + front * 1.5f, front, right + up, 1.0f);
    if (wanted("shot") && frame % 5 == 0)
        for (int i = -2; i <= 2; i++)
            effects.BulletHit(at, at + front * 6.0f + right * static_cast<float>(i), front * -1.0f,
                    static_cast<HK_MATERIAL>(HK_MATERIAL_METAL + (i + 2) * 3), 0.05f, false);
    if (start && wanted("fly")) {
        CFly::CreateTarget(at + front * 5.0f, 100, 0.0f, 100.0f);
        ZeroMatrix place = eye;
        place.posit___ = ZeroVector4(at + front * 3.0f, 1.0f);
        CGnat::CreateEmitter(place, ZeroVector3(1.0f, 1.0f, 1.0f), 50, 0.0f);
    }
    if (start && wanted("decal")) {
        // bullet holes on what the camera sees, and one each of the large ones
        CDecalManager &decals = CDecalManager::Get();
        const auto way = [&](float x, float y) { return at + (front + right * x + up * y) * 60.0f; };
        for (int y = -4; y <= 4; y++)
            for (int x = -6; x <= 6; x++)
                decals.PutDecal(at, way(static_cast<float>(x) * 0.12f, static_cast<float>(y) * 0.12f), 0.15f,
                        DECALGROUP_BULLETHOLE, DECALMOTIF_GET_FROM_MATERIAL, 0.3f, false);
        decals.PutDecal(at, way(0.0f, -0.35f), 1.5f, DECALGROUP_MISC, DECALMOTIF_SCORCHMARK, 0.5f, false);
        decals.PutDecal(at, way(0.4f, -0.45f), 0.8f, DECALGROUP_MISC, DECALMOTIF_BLOODSPASH, 1.5f, true);
        decals.PutDecal(at, way(-0.5f, 0.05f), 0.5f, DECALGROUP_BULLETDIRT, DECALMOTIF_GET_FROM_MATERIAL, 0.3f, false);
        decals.PutDecal(at, way(-0.4f, -0.45f), 1.0f, DECALGROUP_CASEVAC, DECALMOTIF_CASEVAC, 0.5f, true);
        for (int i = 0; i < DECALGROUP_NUM_GROUPS; i++)
            std::printf("group %d: %d decals, %d indices, %d vertices\n", i,
                    decals._pBuffers[i]->GetNumberOfUsedDecals(),
                    decals._pBuffers[i]->GetNumberOfUsedIndices(), decals._pBuffers[i]->GetNumberOfUsedVertices());
    }
    // explosion0 ... explosion12: CExplosion::TYPE, on the ground
    for (int type = 0; start && type < CExplosion::NUM_TYPES; type++) {
        CHavokUtils::CCastResult ground(1);
        const ZeroVector3 place = at + front * 12.0f + up * 2.0f;
        if (wanted(("explosion" + std::to_string(type)).c_str())
                && CHavokUtils::CastRay(place, place - up * 20.0f, ground, HK_LAYER_RAYCAST_DEFAULT, 0))
            std::printf("explosion at %.3f,%.3f,%.3f\n", ground._kPoint.x, ground._kPoint.y, ground._kPoint.z),
                                CExplosion::CreateExplosion(ground._kPoint, static_cast<CExplosion::TYPE>(type),
                                        CExplosion::FLAG_ALL,
                    nullptr, front * -1.0f, CRC(0), CRC(0));
    }
    if (start && wanted("laser")) {
        auto *gun = new ZeroObject;
        gun->ChangeLocal() = gun->ChangeWorld() = eye;
        gun->ChangeWorld().posit___ = gun->ChangeLocal().posit___ = ZeroVector4(at + right * 0.4f - up * 0.3f, 1.0f);
        auto *laser = new CLaserAim(nullptr, gun);
        laser->Enable(true);
        effects.AttachEffect(laser);
    }
    if (wanted("cold"))
        skyInfo.heatShimmer = false;
    effects.Update(0.033f);
    if (wanted("shadow"))
        CSimpleShadow::Get().AddShadow(at + front * 5.0f, 0.5f, 1.0f);
}

static void Level() {
    static const bool loaded = PlaceLevel(g_Args.at(0).c_str());
    const size_t view = 1 + static_cast<size_t>(g_Frame / FRAMES_OF_A_VIEW);
    if (!loaded || view >= g_Args.size())
        return;
    float m[15];
    const char *text = g_Args[view].c_str();
    for (float &value : m) {
        char *end;
        value = std::strtof(text, &end);
        text = *end ? end + 1 : end;
    }
    ZeroMatrix matrix;
    matrix.front___.Set(m[0], m[1], m[2], 0.0f);
    matrix.up___.Set(m[3], m[4], m[5], 0.0f);
    matrix.right___.Set(m[6], m[7], m[8], 0.0f);
    matrix.posit___.Set(m[9], m[10], m[11], 1.0f);
    g_Camera->SetZoom(m[12], m[13], m[14], 1.0f);
    g_Camera->SetLocalMatrix(matrix);
    g_Camera->UpdateWorldMatrix(true);
    g_Camera->UpdatePosition(0.0f);
    // As MissionHandler::ProcessGame does it: each view's first picture is what a film's cut shows
    CSceneManager &scene = CSceneManager::Get();
    scene.CullWindow();
    XBVideo::GetVideo()->EndScene();
    XBVideo::GetVideo()->BeginScene();
    if (const char *passes = std::getenv("PASSES"))  // CSceneManager::_DebugFlags: which passes are drawn
        CSceneManager::_DebugFlags = static_cast<uint32_t>(std::strtoul(passes, nullptr, 0));
    if (g_bChange)
        ChangeSomething();
    scene.ResetObjectCounts();
    CParticleManager::Get().Update(0.033f);  // CPhysicalWorld::Evolve does
    CFlagManager::Get().Update(1.0f / 30.0f);
    scene.Update(0.033f);
    Effects(g_Frame % FRAMES_OF_A_VIEW == 0);
    CParticleManager::Get().PreRender(g_Camera);
    CEffectsManager::Get().RenderBuffered(g_Camera);
    XBTwoLists::Get().Allow(true);
    scene.RenderAll(0.033f);
    XBTwoLists::Get().Allow(false);
    XBVideo *video = XBVideo::GetVideo();
    video->EndScene();
    video->BeginScene();
    video->CopyTexture(video->GetBackbuffer(), video->GetTempbuffer(), 1.0f, false);
    CParticleManager::Get().PostRender(g_Camera);
    XBHeatEffect::Get().Render(0.033f);
    XBMovieEffect::Get().Render(g_Camera, 0.033f);
    XBTwoLists::Get().Join();
    if (g_Seed)
        std::printf("frame %d: %u faces, %u of %u hidden\n", g_Frame + 1, occlusion::GetCount().faces,
                occlusion::GetCount().hidden, occlusion::GetCount().objects);
    if (g_List && g_Frame % FRAMES_OF_A_VIEW == FRAMES_OF_A_VIEW - 1) {
        scene.SubmitObjects();
        List();
    }
}

int main(int argc, char **argv) {
    static const std::map<std::string, std::function<void()>> scenes = {
        {"screen", Screen}, {"text", Text}, {"level", Level}, {"views", Level}};
    if (argc < 3 || !scenes.count(argv[1])) {
        std::puts("th_draw_scenes SCENE FILE [WxH [DATA]]\nscenes:");
        for (const auto &s : scenes)
            std::printf("  %s\n", s.first.c_str());
        return 2;
    }
    display::Options options;
    options.hidden = true;
    options.screenshot = argv[2];
    options.screenshotFrames = {2};
    for (int i = 5; i < argc; i++)
        g_Args.emplace_back(argv[i]);
    if (const char *list = std::getenv("PICTURE"); list && !picture::Set(list))
        return 2;
    int frames = 2;
    if (std::string_view(argv[1]) == "views" && (g_Args.size() == 3 || g_Args.size() == 4)) {
        if (g_Args.size() == 4) {
            g_bFilm = g_Args[3].find("film") != std::string::npos;
            g_bChange = g_Args[3].find("change") != std::string::npos;
        }
        g_Views = std::atoi(g_Args[1].c_str());
        g_Seed = std::atoi(g_Args[2].c_str());
        g_Args.resize(1);
        frames = g_Views * FRAMES_OF_A_VIEW;
        options.screenshotFrames.clear();
        for (int i = 0; i < frames; i += FRAMES_OF_A_VIEW) {
            options.screenshotFrames.push_back(static_cast<uint32_t>(i + 1));
            options.screenshotFrames.push_back(static_cast<uint32_t>(i + FRAMES_OF_A_VIEW));
        }
    } else if (g_Args.size() > 1) {
        frames = static_cast<int>(g_Args.size() - 1) * FRAMES_OF_A_VIEW;
        options.screenshotFrames.clear();
        for (int i = FRAMES_OF_A_VIEW; i <= frames; i += FRAMES_OF_A_VIEW)
            options.screenshotFrames.push_back(i);
    }
    if (argc > 3)
        std::sscanf(argv[3], "%dx%d", &options.width, &options.height);
    frame::Options clock;
    clock.hidden = true;
    if (!display::Init(options) || !frame::Init(clock))
        return 1;
    if (argc > 4) {
        files::SetDataFolder(argv[4]);
        ApplicationInit();
        CApplicationManager::Get().Init();
    } else {
        (new XBVideo)->Create(ZeroVideoDesc(nullptr), true, false);
    }
    auto *video = XBVideo::GetVideo();
    XBWarmEffect::SetFixedGammaRamp();
    g_Camera = video->CreateCamera(1.0f, 1000.0f, 1.0f, 1.0f);
    video->SetCamera(g_Camera);
    for (g_Frame = 0; g_Frame < frames; g_Frame++) {
        frame::Begin();
        video->BlitFill(skyInfo.fogColor ? skyInfo.fogColor : ZeroColor(0xff202020));
        video->ClearZBuffer();
        video->BeginScene();
        scenes.at(argv[1])();
        video->EndScene();
        video->Blit();
    }
    XBTwoLists::Get().Report();
    display::Shutdown();
    // as the game ends: there is no order its globals could be destroyed in
    std::fflush(nullptr);
    std::_Exit(0);
}
