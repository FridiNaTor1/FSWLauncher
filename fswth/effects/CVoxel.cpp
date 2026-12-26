#include "fswth/effects/CVoxel.h"

#include <cfloat>
#include <cstdio>

#include "fswth/effects/FScope.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CVoxelManager.h"
#include "fswth/objects/voxel/CVoxelObject.h"

namespace fswth {

static constexpr uint32_t VOXEL_FORMAT = 0x2214;      // position, normal, colour, a UV set with two and one with three
static constexpr float VOXEL_LAYER_HEIGHT = 0.025f;  // from shell to shell in the third coordinate of the noise

[[maybe_unused]] static unsigned int g__dwNumShadowingVoxels;

CVoxel::CVoxel()
    : _lpObject(nullptr), _bInit(false), _lpOriginalDesc(nullptr), _lpNewDesc(nullptr), _mtx(GetIdentityMatrix()),
      _lpVoxel(nullptr), _lpMaterial(nullptr) {}

CVoxel::~CVoxel() {}

static void AddVertex(ZeroVertexRecord &rec, const ZeroVector3 &position, const ZeroVector3 &normal, int alpha,
        const ZeroUV &uv, float u, float v, float w) {
    rec.AddVertexPos(position);
    rec.AddVertexNormal(normal);
    rec.AddVertexColor(255, 255, 255, static_cast<unsigned char>(alpha));
    rec.AddVertexUV(0, uv.u, uv.v);
    rec.AddVertexUV(1, u, v, w);
}

// The UVs start at 0. A u that is smaller than all before hides the v of its corner: in the original an else
void MoveVoxelUVs(VoxelCorner (&corners)[4]) {
    float smallest = FLT_MAX;
    for (const VoxelCorner &corner : corners) {
        if (corner.uv.u < smallest)
            smallest = corner.uv.u;
        else if (corner.uv.v < smallest)
            smallest = corner.uv.v;
    }
    for (VoxelCorner &corner : corners)
        corner.uv.Set(corner.uv.u - smallest, corner.uv.v - smallest);
}

// The quad again and again, each a step further along the normals and fainter
void AddVoxelShells(ZeroVertexRecord &rec, const VoxelCorner (&corners)[4], const XBVoxelParms &parms) {
    const float step = parms.extrusionLen / static_cast<float>(parms.dwNumShells);
    const int base = static_cast<int>(parms.baseAlpha * 255.0f);
    for (uint32_t i = 0; i < parms.dwNumShells; i++) {
        const int alpha = base - static_cast<int>(static_cast<float>(i) * static_cast<float>(base & 0xff) /
                                         static_cast<float>(parms.dwNumShells));
        for (const VoxelCorner &corner : corners) {
            AddVertex(rec, corner.position + corner.normal * (static_cast<float>(i) * step), corner.normal, alpha,
                    corner.uv, corner.uv.u, corner.uv.v, static_cast<float>(i) * VOXEL_LAYER_HEIGHT);
        }
        for (uint32_t n : {0, 1, 2, 0, 2, 3})
            *rec.indexArray++ = static_cast<unsigned short>(4 * i + n);
    }
}

// Walls that stand on the quad, four to a fin: each side's wall wanders to the other side
void AddVoxelFins(ZeroVertexRecord &rec, const VoxelCorner (&corners)[4], const XBVoxelParms &parms,
        ZeroRandom &random) {
    ZeroVector3 top[4], normal[4];
    for (int k = 0; k < 4; k++)
        top[k] = corners[k].position + corners[k].normal * parms.extrusionLen;
    for (int k = 0; k < 4; k++) {
        const ZeroVector3 &from = corners[k].position;
        normal[k] = Normalize((top[k] - from) % (corners[(k + 1) & 3].position - from));
    }
    const int base = static_cast<int>(parms.baseAlpha * 255.0f), tip = static_cast<int>(parms.tipAlpha * 255.0f);
    const float height = static_cast<float>(parms.dwNumShells) * VOXEL_LAYER_HEIGHT;
    for (uint32_t i = 0; i < parms.dwNumFins; i++) {
        const float t = static_cast<float>(i) / (static_cast<float>(parms.dwNumFins) - 1.0f), s = 1.0f - t;
        // Where in the noise each corner is: no two walls alike
        const float a = random.GetRandFloat() * 0.03125f, b = random.GetRandFloat() * 0.25f;
        const float c = random.GetRandFloat() * 0.0625f + a, d = random.GetRandFloat() * 0.125f;
        const float e = random.GetRandFloat() * 0.03125f + c, f = random.GetRandFloat() * 0.0625f;
        const float g = random.GetRandFloat() * 0.0625f + e, h = random.GetRandFloat() * 0.03125f;
        const float w[4][4] = {{a + height, b + a + height, a + height, b + height},
                {d + height, height, c + height, height}, {height - f, height, height - e, height},
                {height, height - g - h, height - g - h, height}};
        for (uint32_t k = 0; k < 4; k++) {
            const VoxelCorner &from0 = corners[k], &from1 = corners[(k + 1) & 3];
            const VoxelCorner &to0 = corners[(k + 3) & 3], &to1 = corners[(k + 2) & 3];
            const ZeroVector3 &top0 = top[k], &top1 = top[(k + 1) & 3];
            const ZeroVector3 &end0 = top[(k + 3) & 3], &end1 = top[(k + 2) & 3];
            const ZeroUV uv0(from0.uv.u * s + to0.uv.u * t, from0.uv.v * s + to0.uv.v * t);
            const ZeroUV uv1(from1.uv.u * s + to1.uv.u * t, from1.uv.v * s + to1.uv.v * t);
            AddVertex(rec, from0.position * s + to0.position * t, normal[k], base, uv0, uv0.u, uv0.v, w[k][0]);
            AddVertex(rec, from1.position * s + to1.position * t, normal[k], base, uv1, uv1.u, uv1.v, w[k][1]);
            AddVertex(rec, top1 * s + end1 * t, normal[k], tip, uv1, uv1.u, uv1.v, w[k][2]);
            // The third wall's last corner has one of the numbers in u
            AddVertex(rec, top0 * s + end0 * t, normal[k], tip, uv0, k == 2 ? uv0.u + e : uv0.u, uv0.v, w[k][3]);
            const uint32_t first = 4 * (parms.dwNumShells + 4 * i + k);
            for (uint32_t n : {0, 3, 2, 0, 2, 1})
                *rec.indexArray++ = static_cast<unsigned short>(first + n);
        }
    }
}

// The original also makes a view along the quad's normal (_mtx), for shadows in the smoke. No level asks for them
void CVoxel::build() {
    ZeroMesh *mesh = _lpObject->_pMesh;
    if (!mesh || mesh->_paPrimitives.GetCount() != 1)
        return;
    ZeroMaterial *material = mesh->_paMaterials[0];
    ZeroRenderDescriptor *original = mesh->GetPrimitive(0);  // gone once the mesh has the new one
    _lpVoxel = XBVoxelManager::Get().findVoxel(material->id);
    if (!_lpVoxel || !_lpVoxel->bInit || original->vertexCount != 4)
        return;
    _lpMaterial = material;

    ZeroVertexRecord rec;
    VoxelCorner corners[4];
    original->Lock(0, rec);
    for (int i = 0; i < 4; i++) {
        corners[i].position = rec.GetPosition(i);
        if (original->format & ZERO_FORMAT_PACKED_NORMAL)
            rec.GetNormalCompressed(i, corners[i].normal);
        else
            rec.GetNormal(i, corners[i].normal);
        if (original->format & ZERO_FORMAT_PACKED_UV)
            rec.GetUVCompressed(0, i, corners[i].uv);
        else
            rec.GetUV(0, i, corners[i].uv);
    }
    original->Unlock();
    MoveVoxelUVs(corners);

    const XBVoxelParms &parms = _lpVoxel->parms;
    const int quads = static_cast<int>(parms.dwNumShells + 4 * parms.dwNumFins);
    auto *desc = new ZeroRenderDescriptor;
    desc->format = VOXEL_FORMAT;
    desc->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
    desc->vertexCount = static_cast<unsigned int>(4 * quads) & 0x1ffff;
    desc->indexCount = 6 * quads;
    desc->Lock(0, rec);
    AddVoxelShells(rec, corners, parms);
    AddVoxelFins(rec, corners, parms, CRandomManager::Get()._effectsRand);
    desc->Unlock();
    // The original leaves the one reference to the mesh, and CVoxelManager::Cleanup gives it back once more
    mesh->ReplacePrimitive(0, desc);
    _lpNewDesc = desc;
}

// Inside VoxelInfo() { voxel("material") { ... } }
void ProcessVoxelInfo(FScope *fScope) {
    if (fScope->nameCrc == CRC("voxel")) {
        const char *name = fScope->NextArgString();
        XBVoxel *voxel = XBVoxelManager::Get().findVoxel(CRC(name));
        if (voxel) {
            std::snprintf(voxel->lpszName, sizeof(voxel->lpszName), "%s", name ? name : "");
            XBVoxelParms &parms = voxel->parms;
            const auto setFlag = [&](uint32_t flag, bool on) {
                parms.dwFlags = on ? parms.dwFlags | flag : parms.dwFlags & ~flag;
            };
            while (FScope *function = fScope->NextFunction()) {
                switch (function->nameCrc.crc) {
                case CRC("numShells").crc:
                    parms.dwNumShells = static_cast<uint32_t>(function->NextArgInteger());
                    if (!parms.dwNumShells)
                        parms.dwNumShells = 1;
                    break;
                case CRC("numFins").crc:
                    parms.dwNumFins = static_cast<uint32_t>(function->NextArgInteger());
                    if (parms.dwNumFins == 1)
                        parms.dwNumFins = 2;
                    break;
                case CRC("extLen").crc: parms.extrusionLen = function->NextArgFloat(); break;
                case CRC("baseAlpha").crc: parms.baseAlpha = function->NextArgFloat() * 0.003921569f; break;
                case CRC("tipAlpha").crc: parms.tipAlpha = function->NextArgFloat() * 0.003921569f; break;
                case CRC("scroll").crc:
                    parms.scroll.x = function->NextArgFloat();
                    parms.scroll.y = function->NextArgFloat();
                    parms.scroll.z = function->NextArgFloat();
                    break;
                case CRC("blendMode").crc: {
                    const int mode = function->NextArgInteger();
                    if (mode == 0 || mode == 1) {
                        setFlag(1, mode == 0);
                        setFlag(2, mode == 1);
                    }
                    break;
                }
                case CRC("disableZWrites").crc:
                    setFlag(8, static_cast<int>(function->NextArgFloat()) != 0);
                    break;
                case 0xd3adcca0:  // shadows in the smoke; the name is in no file
                    if (function->NextArgInteger() != 0) {
                        g__dwNumShadowingVoxels++;
                        setFlag(4, true);
                    } else {
                        setFlag(4, false);
                    }
                    break;
                }
            }
            voxel->bInit = true;
        }
    }
    CVoxelManager &manager = CVoxelManager::Get();
    for (unsigned int i = 0; i < manager._dwNumVoxels; i++)
        manager._voxels[i].build();
}

}  // namespace fswth
