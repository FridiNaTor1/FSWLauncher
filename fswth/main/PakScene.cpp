#include "fswth/main/PakScene.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <unordered_set>

#include "fswth/gameobject/GameObject.h"
#include "fswth/gameobject/WindowObject.h"
#include "fswth/import/mesh.h"
#include "fswth/import/wld.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBPakGeometry.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroPaletteMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/objects/CLODObject.h"
#include "fswth/objects/voxel/CVoxelObject.h"
#include "fswth/prepared/level.h"
#include "fswth/runtime/picture.h"
#include "fswth/sky/SkyDome.h"

namespace fswth {

using fsw::import::xbox::U16;
using fsw::import::xbox::U32;

static_assert(sizeof(ZeroMatrix) == 64);

template <typename T>
static void ReleaseAll(std::vector<T *> &list) {
    for (T *item : list)
        if (item)
            item->Release();
    list.clear();
}

ZeroSurface *PakScene::GetSurface(int nSurface) const {
    return nSurface >= 0 && nSurface < static_cast<int>(_Surfaces.size()) ? _Surfaces[static_cast<size_t>(nSurface)]
                                                                          : nullptr;
}

bool PakScene::Build(const import::WldPak &Pak, std::string *pError, prepared::Level *pReady) {
    Free();
    std::vector<import::MaterialDesc> materials;
    if (!import::ReadMaterials(Pak, materials, pError) || !_Tree.read(Pak, pError))
        return false;
    import::GpuTexture texture;
    for (uint32_t i = 0; i < Pak.count(import::SURFACE); i++) {
        if (pReady)
            pReady->texture(i, texture);
        _Surfaces.push_back(XBSurface::FromPAK(Pak, i, pReady ? &texture : nullptr));
        const bool flat = pReady && pReady->textures[i].mean[0] > 0.0f;
        _FlatNormals.push_back(flat ? XBSurface::CreateFlatNormal(pReady->textures[i].mean) : nullptr);
    }
    for (const import::MaterialDesc &m : materials) {
        ZeroSurface *textures[8];
        for (size_t i = 0; i < 8; i++)
            textures[i] = GetSurface(m.textures[i]);
        if (const int normal = m.normalMap(); normal >= 0)
            if (const int surface = m.textures[static_cast<size_t>(normal)]; GetSurface(surface) && _FlatNormals[static_cast<size_t>(surface)])
                textures[normal] = _FlatNormals[static_cast<size_t>(surface)];
        AttribData attrib(0u);
        attrib.flags = m.flags;
        attrib.type = m.type;
        attrib.data = m.data;
        attrib.arg = m.arg;
        const ZeroMaterialDesc desc(CRC(static_cast<int>(m.nameCrc)), attrib, m.attribFlags, textures, m.textureCount);
        const uint32_t scroll[3] = {m.scrollFlags, m.scrollDiffuseDetail, m.scrollSpecBump};
        _Materials.push_back(XBVideo::GetVideo()->ConstructMaterial(desc, ZeroColor(m.diffuse),
                m.scrolling ? scroll : nullptr));
    }
    if (!BuildMeshes(Pak, pReady, pError)) {
        Free();
        return false;
    }
    BuildObjects(Pak);
    _Common = Pak.commonObjects();
    MarkPaletteMeshes();
    return true;
}

bool PakScene::BuildMeshes(const import::WldPak &Pak, prepared::Level *pReady, std::string *pError) {
    import::GpuMeshes meshes;
    if (pReady)
        meshes = std::move(pReady->meshes);
    else if (!import::BuildMeshes(Pak, meshes, {}, pError))
        return false;
    XBPakGeometry geometry(std::move(meshes));
    for (uint32_t i = 0; i < Pak.count(import::ZERO_RENDER_DESCRIPTOR); i++) {
        const import::Bytes record = Pak.record(import::ZERO_RENDER_DESCRIPTOR, i);
        auto *desc = new ZeroRenderDescriptor;
        _Descriptors.push_back(desc);
        desc->id = CRC(static_cast<int>(U32(record, 0xc)));
        desc->format = U32(record, 0x10);
        desc->lightIndex = U32(record, 0x18) >> 17 & 0x3fff;
        desc->tag = U32(record, 0x18) >> 31;
        desc->_Codec = U32(record, 0x20);
        geometry.Create(i, *desc);
    }
    for (import::TObjType type : {import::ZERO_MESH, import::ZERO_SKIN_MESH, import::ZERO_PALETTE_MESH})
        for (uint32_t i = 0; i < Pak.count(type); i++) {
            import::Mesh from;
            if (!import::ReadMesh(Pak, type, i, from, pError))
                return false;
            ZeroMesh *mesh = type == import::ZERO_SKIN_MESH ? new ZeroSkinMesh
                    : type == import::ZERO_PALETTE_MESH     ? new ZeroPaletteMesh
                                                            : new ZeroMesh;
            _Meshes.push_back(mesh);
            mesh->id = CRC(static_cast<int>(U32(Pak.record(type, i), 0xc)));
            const auto count = static_cast<int>(from.primitives.size());
            mesh->_paMaterials.SetCount(count, true);
            mesh->_paPrimitives.SetCount(count, true);
            for (int k = 0; k < count; k++) {
                const import::Mesh::Primitive &p = from.primitives[static_cast<size_t>(k)];
                mesh->_paMaterials[k] = p.material < 0 ? nullptr : _Materials[static_cast<size_t>(p.material)];
                if (mesh->_paMaterials[k])
                    mesh->_paMaterials[k]->AddRef();
                mesh->_paPrimitives[k] = _Descriptors[static_cast<size_t>(p.descriptor)];
                mesh->_paPrimitives[k]->AddRef();
                if (type == import::ZERO_SKIN_MESH)
                    static_cast<XBRenderCookie *>(mesh->_paPrimitives[k]->cookie)->MeasureBones(*mesh->_paPrimitives[k]);
            }
            mesh->_kExtents.Set(from.extents[0], from.extents[1], from.extents[2], from.extents[3]);
            mesh->_kExtentOffset.Set(from.extentOffset[0], from.extentOffset[1], from.extentOffset[2]);
            mesh->_Flags = from.flags;
            // (Whoever leaves this to the first picture with such a volume holds that picture up)
            if ((from.flags & 1) && picture::g_Options.bothSides)
                for (int k = 0; k < count; k++)
                    static_cast<XBRenderCookie *>(mesh->_paPrimitives[k]->cookie)->IsClosed(*mesh->_paPrimitives[k]);
        }
    return true;
}

static ZeroObject *NewObject(import::TObjType type) {
    switch (type) {
    case import::CGAME_OBJECT: return new CGameObject;
    case import::CLOD_OBJECT: return new CLODObject;
    case import::CVOXEL_OBJECT: return new CVoxelObject(nullptr);
    case import::CWINDOWS: return new CWindows(static_cast<CLoadData *>(nullptr));
    default: return new ZeroObject;
    }
}

void PakScene::BuildObjects(const import::WldPak &Pak) {
    for (const import::Object &from : _Tree.objects)
        _Objects.push_back(NewObject(from.type));
    const auto object = [this](int n) { return n < 0 ? nullptr : _Objects[static_cast<size_t>(n)]; };
    for (size_t i = 0; i < _Objects.size(); i++) {
        const import::Object &from = _Tree.objects[i];
        const import::Bytes record = Pak.at(from.offset, 0xd0);
        ZeroObject *obj = _Objects[i];
        obj->id = CRC(static_cast<int>(from.nameCrc));
        obj->_Padding1 = static_cast<int>(U32(record, 0x1c));
        ZeroMatrix matrix;
        std::memcpy(static_cast<void *>(&matrix), &from.local, sizeof matrix);
        obj->SetLocalMatrix(matrix);
        obj->SetSphereSize(ZeroVector4(from.size.x, from.size.y, from.size.z, from.size.w));
        obj->SetSphereOffset(ZeroVector3(from.centre.x, from.centre.y, from.centre.z));
        std::memcpy(static_cast<void *>(&matrix), &record[0x80], sizeof matrix);
        bool number = true;
        for (int e = 0; e < 16; e++)
            number = number && std::isfinite(matrix.Element(e));
        if (number)
            obj->SetWorldMatrix(matrix);
        if (from.mesh >= 0) {
            obj->_pMesh = _Meshes[static_cast<size_t>(from.mesh)];
            obj->_pMesh->AddRef();
        }
        obj->_CullFlags = from.cullFlags;
        obj->_Flags = from.flags & ~(ZeroObject::FLAGS_KEPT | ZeroObject::FLAG_SETTLED | ZeroObject::FLAG_BODILESS);  // (no level has these)
        obj->_Padding2 = static_cast<int>(U32(record, 0xcc));
        obj->parent = object(from.parent);
        obj->child = object(from.child);
        obj->sibling = object(from.sibling);
        // A node holds its first child and the next one of its row
        for (ZeroBaseNode *held : {obj->child, obj->sibling})
            if (held)
                held->AddRef();
        if (from.type == import::ZERO_OBJECT)
            continue;
        auto *game = static_cast<CGameObject *>(obj);
        game->_bKilled = from.damage >> 3 & 1;
        game->_bWeakCell = from.damage >> 4 & 1;
        game->_eDamage = 1;
        game->_crcMesh = CRC(static_cast<int>(from.meshCrc));
        if (from.type == import::CLOD_OBJECT) {
            auto *lod = static_cast<CLODObject *>(game);
            lod->_lLODDistance = from.lodDistance;
            lod->_pLODObject = object(from.lodObject);
            if (lod->_pLODObject)
                lod->_pLODObject->AddRef();
            if (lod->_Flags & ZeroObject::FLAG_SCATTER)
                CSkyDomeEnvironment::Get().addScatterObject(lod);
        }
    }
    // The bones of a skin and of a palette mesh are objects of the pak, too
    size_t n = Pak.count(import::ZERO_MESH);
    for (import::TObjType type : {import::ZERO_SKIN_MESH, import::ZERO_PALETTE_MESH})
        for (uint32_t i = 0; i < Pak.count(type); i++, n++) {
            import::Mesh from;
            import::ReadMesh(Pak, type, i, from);
            const auto count = static_cast<int>(from.bones.size());
            auto &bones = type == import::ZERO_SKIN_MESH ? static_cast<ZeroSkinMesh *>(_Meshes[n])->_paBones
                                                         : static_cast<ZeroPaletteMesh *>(_Meshes[n])->_paBones;
            bones.SetCount(count, true);
            for (int k = 0; k < count; k++)
                bones[k] = object(_Tree.find(from.bones[static_cast<size_t>(k)]));
            if (type != import::ZERO_SKIN_MESH)
                continue;
            auto *skin = static_cast<ZeroSkinMesh *>(_Meshes[n]);
            skin->_pBasePoses = new ZeroMatrix[static_cast<size_t>(count)];
            skin->_MatrixPalette = new ZeroMatrix[static_cast<size_t>(count)];
            _BasePoses.push_back(skin->_pBasePoses);
            for (int k = 0; k < count; k++)
                std::memcpy(static_cast<void *>(&skin->_pBasePoses[k]), &from.basePose[static_cast<size_t>(k)],
                        sizeof(ZeroMatrix));
        }
    std::vector<ZeroPaletteMeshExtents> extents(Pak.count(import::ZERO_PALETTE_MESH_EXTENTS));
    for (uint32_t i = 0; i < extents.size(); i++) {
        import::ZeroPaletteMeshExtents from;
        import::ReadRecord(Pak.record(import::ZERO_PALETTE_MESH_EXTENTS, i), from);
        extents[i]._kSize.Set(from._kSize.x, from._kSize.y, from._kSize.z, from._kSize.w);
        extents[i]._kOffset.Set(from._kOffset.x, from._kOffset.y, from._kOffset.z);
    }
    ZeroPaletteMesh::SetOriginalExtentsList(extents.data(), static_cast<int>(extents.size()));
}

// Every object of a hierarchy that is drawn as one mesh knows it
void PakScene::MarkPaletteMeshes() {
    for (uint32_t i = 0; i < _Objects.size(); i++) {
        ZeroObject *obj = _Objects[i];
        if (_Tree.objects[i].type != import::ZERO_OBJECT || !obj->_pMesh ||
                (obj->_Flags & ZeroObject::FLAG_PALETTE_MESH) || obj->_pMesh->GetTypeID() != ZeroPaletteMesh::rtti.typeId)
            continue;
        ZeroObject *root = obj->GetRoot();
        root->_Flags |= ZeroObject::FLAG_PALETTE_MESH;
        for (ZeroObject *child = root->GetChild(); child; child = child->GetSibling())
            child->SetFlagsRecursive(ZeroObject::FLAG_PALETTE_MESH, ZeroObject::FLAG_PALETTE_MESH);
    }
}

void PakScene::DetachForeign() {
    const std::unordered_set<const ZeroBaseNode *> own(_Objects.begin(), _Objects.end());
    for (ZeroObject *obj : _Objects)
        for (ZeroObject *child = obj->GetChild(); child;) {
            ZeroObject *next = child->GetSibling();
            if (!own.contains(child))
                child->Detach();
            child = next;
        }
}

// The links between the objects are cut first: none of them takes another one with it
void PakScene::Free() {
    DetachForeign();
    for (ZeroObject *obj : _Objects) {
        ZeroBaseNode *held[] = {obj->child, obj->sibling};
        obj->child = obj->sibling = obj->parent = nullptr;
        for (ZeroBaseNode *node : held)
            if (node)
                node->Release();
    }
    ReleaseAll(_Objects);
    ReleaseAll(_Meshes);
    ReleaseAll(_Descriptors);
    ReleaseAll(_Materials);
    ReleaseAll(_Surfaces);
    ReleaseAll(_FlatNormals);
    for (ZeroMatrix *poses : _BasePoses)
        delete[] poses;
    _BasePoses.clear();
    ZeroPaletteMesh::SetOriginalExtentsList(nullptr, 0);
    _Common.clear();
    _Tree = {};
}

}  // namespace fswth
