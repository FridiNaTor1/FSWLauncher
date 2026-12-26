#include "fswth/effects/CDecalManager.h"

#include <algorithm>
#include <cmath>

#include "fswth/debug/DebugDraw.h"
#include "fswth/effects/CDecalBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/physics/Shapes.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroMaterial.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRandom.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"

namespace fswth {

#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"

static const uint32_t NO_DECAL = 0xffffffff;

unsigned int CDecalManager::s_debugSprayDelayMs = 200;
float CDecalManager::s_fDebugSprayDecalRadiusMin = 0.05f;
float CDecalManager::s_fDebugSprayDecalRadiusMax = 0.1f;
float CDecalManager::s_fDebugSprayDecalSpread = 0.1f;
ZeroRenderState g_lpDecalRS[6] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZBIAS, 2), ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE,
        65793), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
ZeroStrT<64> CDecalManager::s_debugSprayType("bullet");
bool CDecalManager::s_bDebugDisplay;
bool CDecalManager::s_bDebugSprayEnable;
bool CDecalManager::s_bDebugMoppDisplay;
unsigned int CDecalManager::s_debugSprayTimeOfLastDecal;
float CDecalManager::s_fLastRenderTime;
float CDecalManager::s_fDecalBufferRenderTime;
float CDecalManager::s_fLastPutDecalTime;
float CDecalManager::s_fTotalPutDecalTime;
int CDecalManager::s_totalNumCallsToPutDecal;

// Which picture a group's decals have on a material
static TDecalMotif s_aMaterialToMotif[DECALGROUP_NUM_GROUPS][HK_MATERIAL_COUNT];
static CDecalMotifInfo s_aMotifInfo[DECALMOTIF_NUM_MOTIFS];
CDecalManager CDecalManager::s_singleton;

// The alpha is the whole part of u / 32 + 0.5 (the scene manager's constant 0)
static const VertexProgram VSH_Decal = {GPU_SHADER_ZERO, POSITION_OBJECT, {COLOUR_NONE, COLOUR_NONE},
        {SLOT_UV + 0, SLOT_NONE, SLOT_NONE, SLOT_NONE}, 0};
static const PixelProgram PSH_Decal = {GPU_SHADER_ZERO, PIXEL_DECAL, 0};

static void AddVariation(TDecalMotif eMotif, const ZeroVector2 &texCoordA, const ZeroVector2 &texCoordB) {
    CDecalMotifInfo &info = s_aMotifInfo[eMotif];
    CDecalVariation &variation = info._variations[info._numVariations++];
    const auto inside = [](const ZeroVector2 &v) {
        return ZeroVector2(std::clamp(v.x, 0.001f, 0.999f), std::clamp(v.y, 0.001f, 0.999f));
    };
    variation._texCoordA = inside(texCoordA);
    variation._texCoordB = inside(texCoordB);
}

static void SetMaterialMap(TDecalGroup eGroup, HK_MATERIAL ePolyMaterial, TDecalMotif eMotif) {
    if (ePolyMaterial >= 0 && ePolyMaterial < HK_MATERIAL_COUNT && eGroup >= 0 && eGroup < DECALGROUP_NUM_GROUPS &&
            eMotif >= DECALMOTIF_NONE && eMotif < DECALMOTIF_NUM_MOTIFS)
        s_aMaterialToMotif[eGroup][ePolyMaterial] = eMotif;
}

// The motif's next variation in turn
static bool GetTexCoords(TDecalMotif eMotif, ZeroVector2 &texCoordA, ZeroVector2 &texCoordB) {
    if (eMotif < 0 || eMotif >= DECALMOTIF_NUM_MOTIFS)
        return false;
    CDecalMotifInfo &info = s_aMotifInfo[eMotif];
    if (!info._numVariations)
        return false;
    info._iLastVariation = (info._iLastVariation + 1) % info._numVariations;
    texCoordA = info._variations[info._iLastVariation]._texCoordA;
    texCoordB = info._variations[info._iLastVariation]._texCoordB;
    return true;
}

CDecalManager::CDecalManager()
    : _pBuffers(), _pSurface(nullptr), _pShader(nullptr), _pMaterial(nullptr), _pRenderStates(nullptr),
      _pTextureGroup(nullptr), _pDesc(nullptr) {
    for (auto &group : s_aMaterialToMotif)
        for (TDecalMotif &motif : group)
            motif = DECALMOTIF_NONE;
    for (HK_MATERIAL material : {HK_MATERIAL_METAL, HK_MATERIAL_METAL_HOLLOW}) {
        SetMaterialMap(DECALGROUP_BULLETHOLE, material, DECALMOTIF_BULLETHOLE_METAL);
        SetMaterialMap(DECALGROUP_BULLETDIRT, material, DECALMOTIF_BULLETDIRT_METAL_WOOD);
    }
    for (HK_MATERIAL material : {HK_MATERIAL_HARD_LIGHT, HK_MATERIAL_HARD_DARK, HK_MATERIAL_HARD_REDDISH,
                 HK_MATERIAL_HARD_YELLOWISH}) {
        SetMaterialMap(DECALGROUP_BULLETHOLE, material, DECALMOTIF_BULLETHOLE_STUCCO);
        SetMaterialMap(DECALGROUP_BULLETDIRT, material, DECALMOTIF_BULLETDIRT_STUCCO);
    }
    for (HK_MATERIAL material : {HK_MATERIAL_WOOD, HK_MATERIAL_WOOD_HOLLOW}) {
        SetMaterialMap(DECALGROUP_BULLETHOLE, material, DECALMOTIF_BULLETHOLE_WOOD);
        SetMaterialMap(DECALGROUP_BULLETDIRT, material, DECALMOTIF_BULLETDIRT_METAL_WOOD);
    }
    SetMaterialMap(DECALGROUP_BULLETHOLE, HK_MATERIAL_GLASS, DECALMOTIF_BULLETHOLE_GLASS);
    SetMaterialMap(DECALGROUP_BULLETHOLE, HK_MATERIAL_MARBLE_TILE, DECALMOTIF_BULLETHOLE_MARBLE);
    SetMaterialMap(DECALGROUP_BULLETDIRT, HK_MATERIAL_MARBLE_TILE, DECALMOTIF_BULLETDIRT_STUCCO);

    // The places in the picture "decals_02", in sixteenths of it
    const auto add = [](TDecalMotif motif, int x, int y, int size) {
        const float s = 1.0f / 16.0f;
        AddVariation(motif, ZeroVector2(static_cast<float>(x) * s, static_cast<float>(y) * s),
                ZeroVector2(static_cast<float>(x + size) * s, static_cast<float>(y + size) * s));
    };
    const TDecalMotif rows[4] = {DECALMOTIF_BULLETHOLE_MARBLE, DECALMOTIF_BULLETHOLE_METAL,
            DECALMOTIF_BULLETHOLE_STUCCO, DECALMOTIF_BULLETHOLE_WOOD};
    for (int row = 0; row < 4; row++)
        for (int x = 0; x < 4; x++)
            add(rows[row], x, row, 1);
    for (int i = 0; i < 4; i++)
        add(DECALMOTIF_BULLETHOLE_GLASS, 4 + 2 * (i & 1), 2 * (i >> 1), 2);
    AddVariation(DECALMOTIF_BULLETDIRT_METAL_WOOD, ZeroVector2(0.0f, 0.25f), ZeroVector2(0.125f, 0.5f));
    AddVariation(DECALMOTIF_BULLETDIRT_STUCCO, ZeroVector2(0.125f, 0.25f), ZeroVector2(0.25f, 0.5f));
    add(DECALMOTIF_SCORCHMARK, 0, 8, 8);
    add(DECALMOTIF_SCORCHMARK_GLASS, 8, 0, 8);
    for (int i = 0; i < 4; i++)
        add(DECALMOTIF_BLOODSPASH, 4 + 2 * (i & 1), 4 + 2 * (i >> 1), 2);
    add(DECALMOTIF_CASEVAC, 8, 8, 8);
}

void CDecalManager::InitShaders() {
    _pShader = XBShaderFactory::Get().CreateShader(VSH_CUSTOM, PSH_CUSTOM, new XBVertexShader(&VSH_Decal, 0x1000100),
            &PSH_Decal, 0x60000000);
}

void CDecalManager::Setup() {
    _pBuffers[DECALGROUP_GLASS] = new CDecalBuffer(20, 204, 240, 0.014f, 2);
    _pBuffers[DECALGROUP_MISC] = new CDecalBuffer(100, 1024, 1200, 0.065f, 10);
    _pBuffers[DECALGROUP_CASEVAC] = new CDecalBuffer(4, 180, 180, 0.015f, 1);
    _pBuffers[DECALGROUP_BULLETHOLE] = new CDecalBuffer(768, 4096, 5500, 0.015f, 30);
    _pBuffers[DECALGROUP_BULLETDIRT] = new CDecalBuffer(100, 1024, 1200, 0.015f, 10);
    XBVideo *video = XBVideo::GetVideo();
    _pSurface = video->UseSurface(CalcLowerCRC("decals_02"));
    auto *material = static_cast<XBCustomMaterial *>(
            video->CreateMaterial(ZeroMaterialDesc(CalcLowerCRC("DecalMtl"), AttribData(0x1208), 0, nullptr, 0)));
    _pMaterial = material;
    _pRenderStates = ZeroStateGroup::Create(8, g_lpDecalRS, g_TexStatesWrap, nullptr, nullptr, nullptr);
    _pTextureGroup = ZeroTexGroup::Create(&_pSurface, _pSurface ? 1 : 0);
    material->SetStateGroup(_pRenderStates);
    material->SetTexGroup(_pTextureGroup);
    material->SetShader(_pShader, GFXMODE_NORMAL, 0);
}

void CDecalManager::Shutdown() {
    for (CDecalBuffer *&buffer : _pBuffers) {
        delete buffer;
        buffer = nullptr;
    }
    if (_pMaterial)
        _pMaterial->Release();
    _pMaterial = nullptr;
    if (_pSurface)
        _pSurface->Release();
    _pSurface = nullptr;
    if (_pDesc)
        _pDesc->Release();
    _pDesc = nullptr;
}

void CDecalManager::Update(float fDeltaTime) {
    for (CDecalBuffer *buffer : _pBuffers)
        if (buffer)
            buffer->Update(fDeltaTime);
}

// All decals of all groups in one draw
void CDecalManager::Render(ZeroCamera *) {
    if (!_pMaterial || !_pSurface)
        return;
    int numUsedIndices = 0, maxIndices = 0, maxVertices = 0;
    bool changed = !_pDesc;
    for (CDecalBuffer *buffer : _pBuffers) {
        if (!buffer)
            continue;
        buffer->PreRender();
        numUsedIndices += buffer->GetNumberOfUsedIndices();
        maxIndices += buffer->GetIndexBufferSize();
        maxVertices += buffer->_vertexBufferSize;
        changed |= buffer->IsChanged();
    }
    if (!numUsedIndices)
        return;
    if (changed) {
        if (!_pDesc) {
            _pDesc = new ZeroRenderDescriptor;
            _pDesc->format = 0x1000100;
            _pDesc->_Codec = 0x50001;
            _pDesc->primitive = ZERO_PRIMITIVE_TRIANGLELIST;
        }
        _pDesc->vertexCount = static_cast<unsigned int>(maxVertices) & 0x1ffff;
        _pDesc->indexCount = maxIndices;
        ZeroVertexRecord rec;
        if (!_pDesc->Lock(1, rec))
            return;
        int iIndexWrite = 0, iVertexWrite = 0;
        for (CDecalBuffer *buffer : _pBuffers) {
            if (!buffer)
                continue;
            buffer->Render(rec, iIndexWrite, iVertexWrite);
            buffer->_bChanged = false;
        }
        _pDesc->Unlock();
        _pDesc->Resize(iVertexWrite, iIndexWrite);
        static_cast<XBRenderCookie *>(_pDesc->cookie)->_bStill = true;
    }
    ZeroVideo *video = ZeroVideo::GetVideo();
    video->SetMatrices(&GetIdentityMatrix(), 1);
    video->Render(*_pDesc, _pMaterial);
}

// The box a decal is cut with: it looks against the normal, its up has as much of the world's up as there is
static ZeroMatrix BoxOrientation(const ZeroVector3 &normal, const ZeroVector3 &point) {
    const ZeroVector3 front = -normal;
    ZeroVector3 right = ZeroVector3(0.001f, 1.0f, 0.0f) % front;
    right.Normalize();
    ZeroVector3 up = right % front;
    up.Normalize();
    right = front % up;
    right.Normalize();
    return ZeroMatrix(ZeroVector4(front, 1.0f), ZeroVector4(up, 1.0f), ZeroVector4(right, 1.0f),
            ZeroVector4(point, 1.0f));
}

uint32_t CDecalManager::PutDecal(const ZeroVector3 &p0, const ZeroVector3 p1, float fRadius, TDecalGroup eGroup,
        TDecalMotif eMotif, float fBoxDepthScale, bool bAlwaysGoodPos) {
    if ((p1 - p0).GetLengthSq() < 0.01f || eGroup < 0 || eGroup >= DECALGROUP_NUM_GROUPS || !_pBuffers[eGroup])
        return NO_DECAL;
    CHavokUtils::CCastResult kResult(0xfb);
    if (!CHavokUtils::CastRay(p0, p1, kResult, HK_LAYER_RAYCAST_DEFAULT, 0))
        return NO_DECAL;
    if (kResult._eMaterial == HK_MATERIAL_GLASS && eGroup == DECALGROUP_BULLETDIRT)
        fRadius = 3.0f;
    ZeroVector3 boxHalfExtents(fRadius * fBoxDepthScale, fRadius, fRadius);
    if (ZeroObject *pObject = kResult._pObject) {
        if (pObject->IsTypeID(CProp::GetRttiTypeID()) && static_cast<CProp *>(pObject)->_kMoppList.GetCount() > 0) {
            PutDecalOnDynamicMopp(static_cast<CProp *>(pObject), boxHalfExtents, eGroup, eMotif, kResult._kNormal,
                    kResult._kPoint, fRadius, bAlwaysGoodPos);
            return NO_DECAL;
        }
        if (kResult._eType == CHavokUtils::CCastResult::TYPE_DYNAMIC) {
            PutDecalOnDynamicHull(pObject, boxHalfExtents, eGroup, eMotif, kResult._kNormal, kResult._kPoint, fRadius,
                    bAlwaysGoodPos, kResult._eMaterial);
            return NO_DECAL;
        }
    }
    if (!kResult._pShape)
        return NO_DECAL;
    const uint32_t id = PutDecalOnStaticMopp(kResult._pBody, kResult._pShape, boxHalfExtents, eGroup, eMotif,
            kResult._kNormal, kResult._kPoint, kResult._eMaterial, fRadius, bAlwaysGoodPos);
    if (id != NO_DECAL && eMotif == DECALMOTIF_SCORCHMARK) {
        ZeroVector3 glassHalfExtents(fBoxDepthScale * 4.0f, 4.0f, 4.0f);
        PutDecalOnStaticMopp(kResult._pBody, kResult._pShape, glassHalfExtents, DECALGROUP_GLASS,
                DECALMOTIF_SCORCHMARK_GLASS, kResult._kNormal, kResult._kPoint, HK_MATERIAL_GLASS, 4.0f,
                        bAlwaysGoodPos);
    }
    return id;
}

void CDecalManager::RemoveDecal(TDecalGroup eGroup, uint32_t id) {
    _pBuffers[eGroup]->RemoveDecal(id);
}

// Where the ray meets the first of the prop's parts that can be seen
bool CDecalManager::FindCollisionPoint(CProp *pProp, const ZeroVector3 &p0_ray2, const ZeroVector3 &p1_ray2,
        ZeroVector3 &collisionPoint) {
    for (auto it = pProp->_kMoppList.GetHead(); it; ++it) {
        const ZeroObject *pReference = (*it)->_pReference;
        if (pReference->_Flags & ZeroObject::FLAG_HIDDEN || pReference->IsHiddenByAncestor())
            continue;
        const ZeroVector3 from = pReference->_WorldMtx.UntransformVector(p0_ray2);
        const ZeroVector3 to = pReference->_WorldMtx.UntransformVector(p1_ray2);
        hkShapeRayCastInput input;
        input.m_from = hkVector4(from.x, from.y, from.z);
        input.m_to = hkVector4(to.x, to.y, to.z);
        hkShapeRayCastOutput output;
        if ((*it)->_pShape->castRay(input, output)) {
            collisionPoint = pReference->_WorldMtx.TransformVector(from + (to - from) * output.m_hitFraction);
            return true;
        }
    }
    return false;
}

// A prop with the triangles of its picture: the decal is cut out of every part the box touches
void CDecalManager::PutDecalOnDynamicMopp(CProp *pProp, ZeroVector3 &boxHalfExtents, TDecalGroup eGroup,
        TDecalMotif eMotif, const ZeroVector3 &collisionNormal_, const ZeroVector3 &collisionPoint, float,
        bool bAlwaysGoodPos) {
    if (CHavokUtils::GetPropMaterial(pProp) == HK_MATERIAL_GHOST)
        return;
    ZeroVector3 normal = collisionNormal_;
    if ((normal ^ (collisionPoint - pProp->_WorldMtx.posit___)) < 0.0f)
        normal = -normal;
    ZeroVector3 point;
    if (!FindCollisionPoint(pProp, collisionPoint + normal * 0.5f, collisionPoint - normal * 0.5f, point))
        return;
    if (!bAlwaysGoodPos && !_pBuffers[eGroup]->IsGoodSpotForDecal(point, 0.0f))
        return;
    for (auto it = pProp->_kMoppList.GetHead(); it; ++it) {
        ZeroObject *pReference = (*it)->_pReference;
        if (pReference->_Flags & ZeroObject::FLAG_HIDDEN || pReference->IsHiddenByAncestor())
            continue;
        const ZeroVector3 localNormal = pReference->_WorldMtx.UnrotateVector(normal);
        const ZeroMatrix orientation = BoxOrientation(localNormal, pReference->_WorldMtx.UntransformVector(point));
        ZeroVector3 aVertices[0x180], aIndexedVertices[0x120];
        unsigned short aIndices[0x180];
        HK_MATERIAL eMaterial = HK_MATERIAL_NONE;
        const int nVertices = CHavokUtils::GetClippedPolysInProjector((*it)->_pShape, orientation, boxHalfExtents,
                aVertices, 0x180, &eMaterial, false, nullptr, nullptr);
        if (nVertices <= 2)
            continue;
        int numIndices = 0, numIndexedVertices = 0;
        MakeIndexedArrays(orientation, aVertices, nVertices, aIndexedVertices, 0x120, aIndices, 0x180, numIndices,
                numIndexedVertices);
        if (eMotif == DECALMOTIF_GET_FROM_MATERIAL)
            eMotif = s_aMaterialToMotif[eGroup][eMaterial];
        ZeroVector2 texCoordA, texCoordB;
        if (GetTexCoords(eMotif, texCoordA, texCoordB))
            _pBuffers[eGroup]->PutDecalTriangles(pReference, pReference->_WorldMtx, aIndexedVertices,
                    numIndexedVertices,
                    aIndices, numIndices, texCoordA, texCoordB, orientation, boxHalfExtents, localNormal);
    }
}

// Other moving things have only a hull: a flat square, if the hull lies behind all its corners
void CDecalManager::PutDecalOnDynamicHull(ZeroObject *pZeroObject, ZeroVector3 &boxHalfExtents, TDecalGroup eGroup,
        TDecalMotif eMotif, const ZeroVector3 &collisionNormal, const ZeroVector3 &collisionPoint, float fRadius,
        bool bAlwaysGoodPos, HK_MATERIAL eMaterial) {
    if (eMaterial == HK_MATERIAL_GHOST || eMaterial == HK_MATERIAL_CAMERA_ONLY)
        return;
    if (!bAlwaysGoodPos && !_pBuffers[eGroup]->IsGoodSpotForDecal(collisionPoint, fRadius))
        return;
    if (eMotif == DECALMOTIF_GET_FROM_MATERIAL)
        eMotif = s_aMaterialToMotif[eGroup][eMaterial];
    ZeroVector2 texCoordA, texCoordB;
    if (!GetTexCoords(eMotif, texCoordA, texCoordB))
        return;
    const ZeroMatrix &world = pZeroObject->_WorldMtx;
    const ZeroVector3 localPoint = world.UntransformVector(collisionPoint + collisionNormal * 0.005f);
    const ZeroVector3 localNormal = world.UnrotateVector(collisionNormal);
    const ZeroMatrix orientation = BoxOrientation(localNormal, localPoint);
    const ZeroVector3 up = ZeroVector3(orientation.up___) * fRadius,
            right = ZeroVector3(orientation.right___) * fRadius;
    const ZeroVector3 corners[4] = {localPoint - up + right, localPoint - up - right, localPoint + up - right,
            localPoint + up + right};
    unsigned short indices[6] = {0, 1, 2, 0, 2, 3};
    for (const ZeroVector3 &corner : corners) {
        const ZeroVector3 p = world.TransformVector(corner);
        if (!CHavokUtils::CastRay(p + collisionNormal * 0.02f, p - collisionNormal * 0.02f, HK_LAYER_RAYCAST_DEFAULT,
                0))
            return;
    }
    _pBuffers[eGroup]->PutDecalTriangles(pZeroObject, world, corners, 4, indices, 6, texCoordA, texCoordB, orientation,
            boxHalfExtents, localNormal);
}

uint32_t CDecalManager::PutDecalOnStaticMopp(const CHavokBody *pBody, const hkShape *pShape,
    ZeroVector3 &boxHalfExtents,
        TDecalGroup eGroup, TDecalMotif eMotif, const ZeroVector3 &collisionNormal, const ZeroVector3 &collisionPoint,
        const HK_MATERIAL &collisionMaterial, float fRadius, bool bAlwaysGoodPos) {
    if (!bAlwaysGoodPos && !_pBuffers[eGroup]->IsGoodSpotForDecal(collisionPoint, fRadius))
        return NO_DECAL;
    const ZeroMatrix shape = CHavokUtils::GetShapeMatrix(pBody, pShape);
    const ZeroVector3 localNormal = shape.UnrotateVector(collisionNormal);
    const ZeroMatrix orientation = BoxOrientation(localNormal, shape.UntransformVector(collisionPoint));
    HK_MATERIAL eMaterial = collisionMaterial;
    const bool filter = eMotif == DECALMOTIF_GET_FROM_MATERIAL || eMotif == DECALMOTIF_SCORCHMARK_GLASS;
    ZeroVector3 aVertices[0x300], aIndexedVertices[0x120];
    const int nVertices = CHavokUtils::GetClippedPolysInProjector(pShape, orientation, boxHalfExtents, aVertices, 0x300,
            &eMaterial, filter, nullptr, nullptr);
    if (nVertices <= 2)
        return 0;
    unsigned short aIndices[0x180];
    int numIndices = 0, numIndexedVertices = 0;
    MakeIndexedArrays(orientation, aVertices, nVertices, aIndexedVertices, 0x120, aIndices, 0x180, numIndices,
            numIndexedVertices);
    if (eMotif == DECALMOTIF_GET_FROM_MATERIAL)
        eMotif = s_aMaterialToMotif[eGroup][eMaterial];
    ZeroVector2 texCoordA, texCoordB;
    if (!GetTexCoords(eMotif, texCoordA, texCoordB))
        return NO_DECAL;
    return _pBuffers[eGroup]->PutDecalTriangles(nullptr, shape, aIndexedVertices, numIndexedVertices, aIndices,
            numIndices,
            texCoordA, texCoordB, orientation, boxHalfExtents, localNormal);
}

// Leaves out triangles seen from the side (a picture on them would be all stripes) and makes vertices that are the same
// one; only the last 20 are looked at
void CDecalManager::MakeIndexedArrays(const ZeroMatrix &boxOrientation, const ZeroVector3 *aSourceVertices,
        int nSourceVertices, ZeroVector3 *aIndexedVertices, int maxIndexedVertices, unsigned short *aIndices,
                int maxIndices,
        int &numIndices, int &numIndexedVertices) {
    numIndices = numIndexedVertices = 0;
    for (int i = 0; i < nSourceVertices; i++) {
        const ZeroVector3 &v = aSourceVertices[i];
        if (i % 3 == 0) {
            const ZeroVector3 normal = ((aSourceVertices[i + 1] - v) % (aSourceVertices[i + 2] - v)).GetNormalize();
            if (std::fabs(normal ^ boxOrientation.front___) < 0.2f) {
                i += 2;
                continue;
            }
        }
        const int first = std::max(numIndexedVertices - 20, 0);
        int index = numIndexedVertices - 1;
        while (index >= first && (aIndexedVertices[index] - v).GetLengthSq() >= 1e-5f)
            index--;
        if (index < first) {
            index = numIndexedVertices++;
            aIndexedVertices[index] = v;
        }
        aIndices[numIndices++] = static_cast<unsigned short>(index);
        if (numIndices == maxIndices || (numIndexedVertices >= maxIndexedVertices - 2 && numIndices % 3 == 0))
            return;
    }
}

void CDecalManager::ConsoleProcess(CRC crc) {
    if (crc == CalcLowerCRC("decal.removeall"))
        for (CDecalBuffer *buffer : _pBuffers)
            if (buffer)
                buffer->RemoveAll();
}

void CDecalManager::DebugRender(ZeroCamera *pCamera) {
    if (s_bDebugDisplay) {
        Debug::Printf(ZeroColor::WHITE, "-----------------------[Decals]-----------------------");
        // Nothing in the build measures these times
        Debug::Printf(ZeroColor::YELLOW, "CDecalManager::Render last call: %.3f ms (including CDecalBuffer::Render)",
                static_cast<double>(s_fLastRenderTime * 1000.0f));
        Debug::Printf(ZeroColor::YELLOW, "CDecalBuffer::Render last call: %.3f ms",
                static_cast<double>(s_fDecalBufferRenderTime * 1000.0f));
        if (s_totalNumCallsToPutDecal) {
            const ZeroColor colour(200, 255, 0, 255);
            Debug::Printf(colour, "CDecalManager::PutDecal average: %.3f ms",
                    static_cast<double>(s_fTotalPutDecalTime * 1000.0f / static_cast<float>(s_totalNumCallsToPutDecal)));
            Debug::Printf(colour, "CDecalManager::PutDecal last call: %.3f ms",
                    static_cast<double>(s_fLastPutDecalTime * 1000.0f));
        }
        // The names are from a time with two groups; the others have none
        static const char *const apGroupNames[DECALGROUP_NUM_GROUPS] = {"Misc", "Bullet"};
        for (int i = 0; i < DECALGROUP_NUM_GROUPS; i++)
            if (_pBuffers[i])
                _pBuffers[i]->DebugRender(pCamera, apGroupNames[i]);
    }
    if (s_bDebugMoppDisplay)
        MoppDisplay(pCamera);
    if (s_bDebugSprayEnable)
        DebugSpray(pCamera);
    if (s_bDebugDisplay)
        Debug::Printf(ZeroColor::WHITE, "-----------------------------------------------------");
}

// Decals where the camera looks, one after the other. Was a part of DebugRender.
void CDecalManager::DebugSpray(ZeroCamera *pCamera) {
    static ZeroRandom s_Random;  // the original takes the C library's, which the game does not use
    static int iGroupSelect, iMotifSelect;
    Debug::Printf(ZeroColor::WHITE, "Decal spraying enabled");
    const auto currentTime = static_cast<unsigned int>(ZeroTime::GetVisTime().GetTimeMs());
    const char *pType = s_debugSprayType.GetString();
    const bool bAll = str::Find(pType, "all"), bBullet = bAll || str::Find(pType, "bullet"),
            bScorch = bAll || str::Find(pType, "scorch"), bBlood = bAll || str::Find(pType, "blood");
    const ZeroMatrix &camera = pCamera->_WorldMtx;
    const ZeroVector3 p0(camera.posit___);
    while (s_debugSprayDelayMs < currentTime - s_debugSprayTimeOfLastDecal) {
        s_debugSprayTimeOfLastDecal += s_debugSprayDelayMs;
        if (currentTime - s_debugSprayTimeOfLastDecal > 1000)
            s_debugSprayTimeOfLastDecal = currentTime;
        const auto random = [] { return static_cast<int>(s_Random.GetRand() >> 8 & 0x3ff); };
        float fRadius = s_fDebugSprayDecalRadiusMin;
        if (s_fDebugSprayDecalRadiusMin < s_fDebugSprayDecalRadiusMax)
            fRadius += static_cast<float>(random()) * (s_fDebugSprayDecalRadiusMax - s_fDebugSprayDecalRadiusMin) *
                       0.0009775171f;
        const auto fSpread1 = static_cast<float>(0x200 - random()), fSpread2 = static_cast<float>(0x200 - random());
        const float fLength = std::sqrt(fSpread1 * fSpread1 + fSpread2 * fSpread2);
        const float fScale = fLength > 0.0f ? static_cast<float>(random()) * s_fDebugSprayDecalSpread / (fLength * 1023.0f) : 0.0f;
        const ZeroVector3 p1 = p0 + (ZeroVector3(camera.front___) + ZeroVector3(camera.right___) * (fSpread1 * fScale) +
                                     ZeroVector3(camera.up___) * (fSpread2 * fScale)) * 50.0f;
        iGroupSelect++;
        if (bBullet && iGroupSelect % 8) {
            PutDecal(p0, p1, fRadius, DECALGROUP_BULLETHOLE, DECALMOTIF_GET_FROM_MATERIAL, 0.3f, false);
            continue;
        }
        if (++iMotifSelect % 2 == 0) {
            if (bScorch)
                PutDecal(p0, p1, fRadius * 5.0f, DECALGROUP_MISC, DECALMOTIF_SCORCHMARK, 0.3f, false);
            else
                iMotifSelect++;
        }
        if (iMotifSelect % 2 == 1) {
            if (bBlood)
                PutDecal(p0, p1, fRadius * 5.0f, DECALGROUP_MISC, DECALMOTIF_BLOODSPASH, 0.3f, false);
            else
                iMotifSelect++;
        }
    }
}

// The triangles bullets and decals meet on the prop the camera looks at, denser where the ray hits its shape
void CDecalManager::MoppDisplay(ZeroCamera *pCamera) {
    const ZeroMatrix &camera = pCamera->_WorldMtx;
    const ZeroVector3 p0(camera.posit___), p1 = p0 + ZeroVector3(camera.front___) * 50.0f;
    Debug::Printf(ZeroColor::WHITE, "Prop mopp display enabled (decal.moppdisplay)");
    CHavokUtils::CCastResult kResult(0x1b);
    if (!CHavokUtils::CastRay(p0, p1, kResult, HK_LAYER_RAYCAST_DEFAULT, 0)) {
        Debug::Printf(ZeroColor::WHITE, " -- Hit nothing");
        return;
    }
    if (!kResult._pObject || !kResult._pObject->IsTypeID(CProp::GetRttiTypeID())) {
        if (kResult._eType != CHavokUtils::CCastResult::TYPE_DYNAMIC)
            Debug::Printf(ZeroColor::WHITE, " -- Hit world MOPP");
        return;
    }
    for (auto it = static_cast<CProp *>(kResult._pObject)->_kMoppList.GetHead(); it; ++it) {
        const CPropMopp *pMopp = *it;
        const ZeroObject *pReference = pMopp->_pReference;
        if (pReference->_Flags & ZeroObject::FLAG_HIDDEN || pReference->IsHiddenByAncestor())
            continue;
        const ZeroVector3 from = pReference->_WorldMtx.UntransformVector(p0);
        const ZeroVector3 to = pReference->_WorldMtx.UntransformVector(p1);
        hkShapeRayCastInput input;
        input.m_from = hkVector4(from.x, from.y, from.z);
        input.m_to = hkVector4(to.x, to.y, to.z);
        hkShapeRayCastOutput output;
        const bool bHit = pMopp->_pShape->castRay(input, output);
        for (uint32_t i = 0; i < pMopp->_nTriangles; i++) {
            const unsigned short *pIndices = pMopp->_pTriangleIndices + i * 4;
            const auto corner = [&](int c) {
                return pReference->_WorldMtx.TransformVector(pMopp->_pVertices[pIndices[c]]);
            };
            const auto byte = [](uint32_t value) { return static_cast<unsigned char>(value); };
            const ZeroColor kColor = bHit ? ZeroColor(byte((i & 7) * 8 + 0xc0), byte((i * 0xe0 & 0x3f) + 0xc0),
                                                    byte((i << 4 & 0x3f) + 0xc0), 0xe6)
                                          : ZeroColor(byte((i * 0xc0 & 0x7f) + 0x80), byte((i & 3) * 32 + 0x80),
                                                    byte((i << 4 & 0x7f) + 0x80), 0x78);
            Debug::Triangle(corner(0), corner(1), corner(2), kColor);
        }
    }
}

CDecalManager::~CDecalManager() = default;

CDecalManager &CDecalManager::Get() {
    return s_singleton;
}

void CDecalManager::Reset() {}

void CDecalManager::ConsoleSetup() {}

CDecalMotifInfo::CDecalMotifInfo() : _numVariations(0), _iLastVariation(0) {}  // inlined

}  // namespace fswth
