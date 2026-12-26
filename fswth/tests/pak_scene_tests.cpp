// Every level's pak as the renderer's objects: each record becomes one, copies of meshes find their bones, and all of
// it goes again. Needs the installed game (FSW_TEST_TH_INSTALL), but no display.
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>
#include <vector>

#include "fswth/import/wld.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroPaletteMesh.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/main/PakScene.h"
#include "fswth/tests/installed.h"

using namespace fswth;

static int failures;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::printf("%s: %s:%d: %s\n", level.c_str(), __FILE__, __LINE__, #x); \
            failures++; \
        } \
    } while (0)

static bool Below(const ZeroObject *obj, const ZeroObject *root) {
    while (obj && obj != root)
        obj = obj->GetParent();
    return obj != nullptr;
}

int main() {
    const char *install = std::getenv("FSW_TEST_TH_INSTALL");
    if (!install) {
        std::puts("skipped: FSW_TEST_TH_INSTALL is not set");
        return 77;
    }
    (new XBVideo)->Create(ZeroVideoDesc(nullptr), true, false);
    const std::filesystem::path folder(install);
    std::vector<uint8_t> tex;
    import::MainTex shared;
    std::string error, level = "main.tex";
    CHECK(test::LoadSharedTextures(folder, tex, shared, error));
    for (const auto &path : test::InstalledLevels(folder, true)) {
        level = path.stem().string();
        const std::vector<uint8_t> file = test::ReadInstalledFile(path);
        import::WldPak pak;
        CHECK(pak.load(file, &error) && test::TakeSharedTextures(pak, shared, error));
        const uint32_t before = ZeroObject::GetGlobalCount();
        const auto start = std::chrono::steady_clock::now();
        PakScene scene;
        error.clear();
        const bool good = scene.Build(pak, &error);
        CHECK(good);
        if (!good) {
            std::printf("  %s\n", error.c_str());
            continue;
        }
        const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
        CHECK(scene.GetObjects().size() == ZeroObject::GetGlobalCount() - before);
        std::vector<ZeroObject *> roots;
        size_t noMaterial = 0, noShader = 0, bones = 0;
        std::map<std::pair<int, uint32_t>, int> without;
        for (ZeroMaterial *mtl : scene.GetMaterials())
            noMaterial += !mtl;
        for (ZeroMesh *mesh : scene.GetMeshes())
            for (short i = 0; i < mesh->GetNumPrimitives(); i++) {
                const auto *cookie = static_cast<XBRenderCookie *>(mesh->_paPrimitives[i]->cookie);
                CHECK(cookie && cookie->_nStreams && cookie->_pVB[0]);
                auto *mtl = static_cast<XBMaterial *>(mesh->_paMaterials[i]);
                if (mtl && (!mtl->_ShaderGroup.getShader(GFXMODE_COLOR, 0) && !mtl->_ShaderGroup.getShader(GFXMODE_NORMAL, 0))) {
                    noShader++;
                    without[{mtl->_Attrib.type, mesh->_paPrimitives[i]->format}]++;
                }
            }
        // What has no material is one object of the exporter's (master_smedis) that is never shown
        for (ZeroObject *obj : scene.GetObjects())
            if (obj->_pMesh)
                for (short i = 0; i < obj->_pMesh->GetNumPrimitives(); i++)
                    CHECK(obj->_pMesh->_paMaterials[i] || obj->IsHidden());
        // A copy of a mesh stands on its own bones, which may be in another object of the row (LoadMesh)
        for (const auto &named : scene.GetTree().meshes) {
            ZeroObject *first = scene.GetObjects()[static_cast<size_t>(named.object)];
            auto *root = new ZeroObject, *copy = new ZeroObject;
            if (!first->parent) {
                first->Attach(root);
                for (ZeroObject *obj = first->GetSibling(); obj; obj = obj->GetSibling())
                    obj->parent = root;
            }
            for (ZeroObject *obj = first; obj; obj = obj->GetSibling()) {
                auto *clone = static_cast<ZeroObject *>(obj->CreateClone());
                clone->Attach(copy);
                clone->Release();
            }
            ZeroObject *original = first;
            for (ZeroObject *obj = copy->GetChild(); obj; obj = obj->GetSibling(), original = original->GetSibling())
                obj->PostProcess(original);
            for (ZeroObject *obj = copy->GetFirst(); obj; obj = obj->GetNext()) {
                ZeroMesh *mesh = obj->_pMesh;
                if (!mesh || mesh->GetTypeID() == ZeroMesh::rtti.typeId)
                    continue;
                auto &list = mesh->GetTypeID() == ZeroSkinMesh::rtti.typeId ? static_cast<ZeroSkinMesh *>(mesh)->_paBones
                                                                           : static_cast<ZeroPaletteMesh *>(mesh)->_paBones;
                for (short i = 0; i < list.GetCount(); i++, bones++)
                    CHECK(list[i] && Below(list[i], copy));
            }
            copy->Release();
            roots.push_back(root);
        }
        const size_t objects = scene.GetObjects().size();
        std::printf("%-24s %5zu objects %5zu meshes %5zu primitives %4zu materials, not made %zu; primitives without a "
                    "program %zu; bones of copies %zu; %.0f ms\n", level.c_str(), objects, scene.GetMeshes().size(),
                scene.GetDescriptors().size(), scene.GetMaterials().size(), noMaterial, noShader, bones, ms);
        for (const auto &[type, count] : without)
            std::printf("    type %d format %x: %d\n", type.first, type.second, count);
        for (ZeroObject *root : roots)
            root->Release();
        scene.Free();
        CHECK(ZeroObject::GetGlobalCount() == before);
    }
    std::puts(failures ? "pak_scene_tests: FAILED" : "pak_scene_tests: ok");
    return failures != 0;
}
