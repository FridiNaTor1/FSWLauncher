#include "fswth/libraries/zero/ZeroObject.h"

#include <cfloat>
#include <cstring>

#include "engine/platform/log.h"
#include "engine/platform/prefetch.h"

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroPaletteMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/occlusion.h"
#include "fswth/runtime/unported.h"

namespace fswth {

uint32_t ZeroObject::s_nObjects;
uint32_t ZeroObject::s_nNumbers;
const ZeroRttiInfo ZeroObject::rtti("ZeroObject");

InternalMeshLoader::MeshLoader::MeshLoader() {
    SetDefaultFormats();
}

InternalMeshLoader::MeshLoader *InternalMeshLoader::GetResourceLoader() {
    static InternalMeshLoader::MeshLoader loader;
    return &loader;
}

void InternalMeshLoader::Startup() {
    GetResourceLoader();
}

// The original leaves what a file brought alone; here every object is made anew
ZeroObject::ZeroObject(CLoadData *) : ZeroObject() {}

ZeroObject::ZeroObject(const ZeroObject &clone)
    : ZeroNode<ZeroObject>(clone), _pMesh(nullptr), _Flags(clone._Flags & ~(FLAG_GPU_CULLED | FLAG_LOD_CULLED | FLAGS_KEPT | FLAG_SETTLED | FLAG_BODILESS)),
      _LocalMtx(clone._LocalMtx), _WorldMtx(clone._WorldMtx), _Padding1(clone._Padding1), _CullFlags(clone._CullFlags),
      _Padding2(clone._Padding2), _nNumber(s_nNumbers++) {
    _LocalMtx._dwLastCullPlane = clone._LocalMtx._dwLastCullPlane;
    if (clone._pMesh)
        _pMesh = clone._pMesh->CreateClone();
    s_nObjects++;
}

ZeroObject::~ZeroObject() {
    if (_pMesh)
        _pMesh->Release();
    s_nObjects--;
}

void ZeroObject::SetCullFlags(uint32_t CullFlags) {
    _CullFlags = CullFlags;
    if (_pMesh && _pMesh->IsTypeID(ZeroSkinMesh::rtti.typeId))
        CullFlags = 0;
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        obj->SetCullFlags(CullFlags);
}

void ZeroObject::Init(const ZeroObjectData *pData) {
    _CullFlags = ZERO_RENDERFLAG_CLIP;
    _Flags = 0;
    _pMesh = nullptr;
    _LocalMtx = GetIdentityMatrix();
    _WorldMtx = GetIdentityMatrix();
    if (pData)
        id = pData->nameCRC;
    s_nObjects++;
    _nNumber = s_nNumbers++;
}

void ZeroObject::DebugRender(ZeroCamera *pCamera, const ZeroColorValue &Color) {
    if (_pMesh)
        _pMesh->DebugRender(pCamera, Color);
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        if (!(obj->_Flags & FLAG_SKIPPED))
            obj->DebugRender(pCamera, Color);
}

const ZeroMatrix &ZeroObject::GetWorldMatrixSlow() {
    ZeroMatrix kWorld = _LocalMtx;
    for (const ZeroObject *obj = GetParent(); obj; obj = obj->GetParent())
        kWorld = kWorld * obj->_LocalMtx;
    SetWorldMatrix(kWorld);
    return _WorldMtx;
}

void Extend(const ZeroVector3 &kVertex, ZeroVector3 &kMin, ZeroVector3 &kMax) {
    for (int i = 0; i < 3; i++) {
        if (kMax[i] < kVertex[i])
            kMax[i] = kVertex[i];
        if (kVertex[i] < kMin[i])
            kMin[i] = kVertex[i];
    }
}

void ZeroObject::CalcSphere(bool bRecursive, bool bForce) {
    if (!(_Flags & FLAG_BOUND_DIRTY) && !bForce)
        return;
    ZeroVector3 kMin(FLT_MAX, FLT_MAX, FLT_MAX), kMax(-FLT_MAX, -FLT_MAX, -FLT_MAX);
    bool found = false;
    if (_pMesh) {
        kMin = _pMesh->_kExtentOffset - _pMesh->_kExtents;
        kMax = _pMesh->_kExtentOffset + _pMesh->_kExtents;
        found = true;
    } else if (_Flags & FLAG_PALETTE_EXTENTS) {
        const int extents = (_Padding2 >> 7 & 0x1ff) - 1;
        if (extents >= 0 && extents < ZeroPaletteMesh::s_aExtents.GetCount()) {
            const ZeroPaletteMeshExtents &e = ZeroPaletteMesh::s_aExtents[extents];
            kMin = e._kOffset - e._kSize;
            kMax = e._kOffset + e._kSize;
            found = true;
        }
    }
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling()) {
        const ZeroSphere &sphere = obj->_LocalMtx;
        if ((sphere.size.w == 0.0f && !bForce) || (obj->_Flags & (FLAG_HIDDEN | FLAG_OWN)))
            continue;
        if (bRecursive && ((obj->_Flags & FLAG_BOUND_DIRTY) || bForce))
            obj->CalcSphere(true, bForce);
        for (int i = 0; i < 8; i++) {
            const ZeroVector3 corner((i & 1 ? 0.0f - sphere.size.x : sphere.size.x) + sphere.offset.x,
                    (i & 2 ? 0.0f - sphere.size.y : sphere.size.y) + sphere.offset.y,
                    (i & 4 ? 0.0f - sphere.size.z : sphere.size.z) + sphere.offset.z);
            Extend(sphere.TransformVector(corner), kMin, kMax);
        }
        found = true;
    }
    _Flags &= ~FLAG_BOUND_DIRTY;
    if (found) {
        SetSphereExtents(kMin, kMax);
    } else {
        Moved();
        _LocalMtx.size.Set(0.0f, 0.0f, 0.0f, 0.0f);
        _LocalMtx.offset.Set(0.0f, 0.0f, 0.0f);
    }
}

bool ZeroObject::ContainsGeometry(bool bRecursive) {
    if (_pMesh)
        return true;
    if (bRecursive)
        for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
            if (obj->ContainsGeometry(true))
                return true;
    return false;
}

void ZeroObject::GetPrimitiveHierarchy(ZeroList<ZeroRenderDescriptor *> *outList) {
    if (_pMesh)
        for (short i = 0; i < _pMesh->_paPrimitives.GetCount(); i++)
            outList->Append(_pMesh->GetPrimitive(i));
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        obj->GetPrimitiveHierarchy(outList);
}

bool ZeroObject::Load(const char *sFilename, ZeroMeshContext *pContext) {
    const char *Ext = std::strrchr(sFilename, '.');
    if (!Ext)
        return false;
    ZEROMESH_DRIVER *driver = InternalMeshLoader::GetResourceLoader()->FindLoader(Ext);
    if (!driver || !driver->Load(sFilename, this, pContext))
        return false;
    SetCullFlags(ZERO_RENDERFLAG_CLIP);
    UpdateWorldMatrix(true);
    PostProcess(nullptr);
    if (pContext)
        pContext->OnFileLoaded(this);
    return true;
}

// The objects after this one are on their way from memory while it is worked out
static inline void FetchAhead(const ZeroObject *pObject) {
#if defined(__vita__)
    if (pObject)
        for (int i : {0, 32, 64, 128, 160})  // the links and flags, the matrices; not the sphere
            fsw::Prefetch(reinterpret_cast<const char *>(pObject) + i);
#else
    static_cast<void>(pObject);
#endif
}

// By the bits: a number may be none, and a 0 has a sign
static inline bool IsSame(const ZeroMatrix &a, const ZeroMatrix &b) {
    for (int i = 0; i < 4; i++) {
        uint32_t x[4], y[4];
        std::memcpy(x, &a[i], sizeof x);
        std::memcpy(y, &b[i], sizeof y);
        if ((x[0] ^ y[0]) | (x[1] ^ y[1]) | (x[2] ^ y[2]) | (x[3] ^ y[3]))
            return false;
    }
    return true;
}

void ZeroObject::MovedRecursive() {
    Moved();
    Unsettle();
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        obj->MovedRecursive();
}

void ZeroObject::UpdateWorldMatrixBeside() {
    FetchAhead(GetChild());
    if (parent)
        MatrixMultiply(_WorldMtx, _LocalMtx, GetParent()->_WorldMtx);
    else
        _WorldMtx = _LocalMtx;
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling()) {
        FetchAhead(obj->GetSibling());
        if (!(obj->_Flags & FLAG_HIDDEN))
            obj->UpdateWorldMatrixBeside();
    }
}

void ZeroObject::UpdateWorldMatrix(bool bRecursive) {
    if (bRecursive)
        Follow();
    else
        SetWorldMatrix(parent ? _LocalMtx * GetParent()->_WorldMtx : _LocalMtx);
}

// Puts this object and all that is visible below it where the matrices above say. True: they all stand where they stood
bool ZeroObject::Follow() {
    ZeroMatrix kWorld;
    if (parent)
        MatrixMultiply(kWorld, _LocalMtx, GetParent()->_WorldMtx);
    else
        kWorld = _LocalMtx;
    bool bSettled = IsSame(kWorld, _WorldMtx);
    if (bSettled && (_Flags & FLAG_SETTLED)) {
        if (s_bCheckSettled)
            CheckSettled();
        return true;
    }
    FetchAhead(GetChild());
    if (!bSettled)
        ChangeWorld() = kWorld;
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling()) {
        FetchAhead(obj->GetSibling());
        if (!(obj->_Flags & FLAG_HIDDEN))
            bSettled &= obj->Follow();
    }
    // (What moves at every step never gets the mark, and nobody has to take it away)
    if (bSettled)
        _Flags |= FLAG_SETTLED;
    return bSettled;
}

void ZeroObject::CheckSettled() const {
    for (const ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling()) {
        if (obj->_Flags & FLAG_HIDDEN)
            continue;
        s_nPassedOver++;
        if (!IsSame(obj->_LocalMtx * _WorldMtx, obj->_WorldMtx) && s_nWrong++ < 20)
            fsw::log::print("settled: %08x below %08x isn't where it should be", static_cast<unsigned>(obj->id.crc),
                    static_cast<unsigned>(id.crc));
        obj->CheckSettled();
    }
}

bool ZeroObject::ReportSettled() {
    if (s_bCheckSettled)
        fsw::log::print("settled: %u matrices and searches passed over, %u of them wrong", s_nPassedOver, s_nWrong);
    return !s_nWrong;
}

void ZeroObject::Attach(ZeroBaseNode *parentArg) {
    ZeroNode<ZeroObject>::Attach(parentArg);
    if (!parent)
        return;
    GetParent()->Unsettle();
    for (const ZeroObject *obj = this; obj; obj = obj->GetSibling())  // (LoadMesh hangs up a whole row by its first)
        if (!(obj->_Flags & FLAG_BODILESS))
            GetParent()->HasBody();
}

void ZeroObject::Render(uint32_t nFlags) {
    if (!parent && (_Flags & FLAG_HIDDEN_CHANGED))
        SetupHiddenParentFlags(0);
    if (nFlags & occlusion::RENDER_NOTHING)
        return;
    if (id == CRC(static_cast<int>(0xc571c529)) || (!(nFlags & 0x10) && (_Flags & FLAGS_INVISIBLE))) {
        if (_Flags & FLAG_PALETTE_MESH) {
            if (_pMesh && _pMesh->GetTypeID() == ZeroPaletteMesh::rtti.typeId)
                _pMesh->Render(*this, nFlags);
            for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
                obj->Render(nFlags);
        }
        return;
    }
    if (!(nFlags & 4) && ZeroVideo::GetVideo()->HaveTweakAlpha()) {
        // Seen through: as a whole, sorted with the others
        ZeroVideo::GetVideo()->SubmitCallback(*this, 1);
        return;
    }
    if (_pMesh && !(_pMesh->_Flags & 1))
        _pMesh->Render(*this, nFlags);
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        if (!(obj->_Flags & FLAG_SKIPPED))
            obj->Render(nFlags);
}

void ZeroObject::RenderDynamic(const ZeroMatrix &WorldMtx, uint32_t nFlags) {
    if (!parent && (_Flags & FLAG_HIDDEN_CHANGED))
        SetupHiddenParentFlags(0);
    if (!(nFlags & 0x10) && (_Flags & FLAGS_INVISIBLE)) {
        if (_Flags & FLAG_PALETTE_MESH) {
            if (_pMesh && _pMesh->GetTypeID() == ZeroPaletteMesh::rtti.typeId)
                _pMesh->Render(*this, nFlags);
            for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
                obj->Render(nFlags);
        }
        return;
    }
    if (_pMesh && !(_pMesh->_Flags & 1))
        _pMesh->RenderDynamic(WorldMtx, nFlags);
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        if (!(obj->_Flags & FLAG_SKIPPED))
            obj->RenderDynamic(obj->_LocalMtx * WorldMtx, nFlags);
}

void ZeroObject::PostProcess(ZeroBaseNode *pOriginal) {
    if (_pMesh)
        _pMesh->PostProcess(*this, static_cast<ZeroObject *>(pOriginal));
    ZeroBaseNode::PostProcess(pOriginal);
}

int ZeroObject::TrivialCulling(const ZeroCamera *pCamera, const ZeroMatrix &WorldMtx,
        const unsigned int flags) const {
    if (!(ZERO_RENDERFLAG_CLIP & flags) || _LocalMtx.size.w == 0.0f)
        return 0;
    const int test = _LocalMtx.VisibilityTest(pCamera, WorldMtx);
    if (test < 0)
        return test;
    return test ? static_cast<int>(ZERO_RENDERFLAG_CLIP) : 0;
}

void ZeroObject::ReplaceTexture(CRC OriginalCRC, ZeroSurface *pReplacement) {
    if (_pMesh && _pMesh->FindTexture(OriginalCRC)) {
        // Other objects with the same mesh keep the old one
        if (_pMesh->GetRefCount() != 1) {
            ZeroMesh *pCopy = _pMesh->CreateCopy();
            AttachMesh(pCopy);
            if (pCopy)
                pCopy->Release();
        }
        _pMesh->ReplaceTexture(OriginalCRC, pReplacement);
    }
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        obj->ReplaceTexture(OriginalCRC, pReplacement);
}

void ZeroObject::RenderSetup(ZeroRenderItem &item) {
    if (item._nPrim == -1)
        Render(4);
    else if (_pMesh)
        _pMesh->RenderSetup(item);
}

void ZeroObject::SetFlagsRecursive(const uint32_t lClear, const uint32_t lSet) {
    SetFlags(lClear, lSet);
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        obj->SetFlagsRecursive(lClear, lSet);
}

void ZeroObject::SetupHiddenParentFlags(uint32_t Value) {
    _Flags = (_Flags & ~(FLAG_HIDDEN_CHANGED | FLAG_PARENT_HIDDEN)) | Value;
    if (_Flags & FLAG_HIDDEN)
        Value |= FLAG_PARENT_HIDDEN;
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        obj->SetupHiddenParentFlags(Value);
}

void ZeroObject::SetHidden(bool isHidden) {
    const uint32_t flags = isHidden ? _Flags | FLAG_HIDDEN : _Flags & ~FLAG_HIDDEN;
    if (_Flags == flags)
        return;
    drawn_beside::Settle();
    _Flags = flags;
    if (!isHidden && parent)
        GetParent()->Unsettle();
    for (ZeroObject *obj = this; obj; obj = obj->GetParent())
        obj->_Flags |= FLAG_HIDDEN_CHANGED;
}

bool ZeroObject::IsHiddenByAncestor() const {
    for (const ZeroObject *obj = GetParent(); obj; obj = obj->GetParent())
        if (obj->_Flags & FLAG_HIDDEN)
            return true;
    return false;
}

ZeroObject *ZeroObject::FindObjectByCRC(CRC crc) {
    if (id == crc)
        return this;
    for (ZeroObject *obj = GetChild(); obj; obj = obj->GetSibling())
        if (ZeroObject *found = obj->FindObjectByCRC(crc))
            return found;
    return nullptr;
}

ZeroObject::ZeroObject(const ZeroObjectData &Data) : _Padding1(0), _Padding2(0) {
    Init(&Data);  // inlined
}

void ZeroObject::SetWorldMatrix(const ZeroMatrix &m) {
    if (!IsSame(m, _WorldMtx))
        ChangeWorld() = m;  // inlined
}

const ZeroMatrix &ZeroObject::GetWorldMatrixFast() const {
    return _WorldMtx;  // inlined
}

const ZeroVector3 &ZeroObject::GetWorldPositionFast() const {
    return _WorldMtx.posit___;  // inlined
}

const ZeroVector3 &ZeroObject::GetWorldDirectionFast() const {
    return _WorldMtx.front___;  // inlined
}

const ZeroVector3 &ZeroObject::GetWorldPositionSlow() {
    return GetWorldMatrixSlow().posit___;  // inlined
}

const ZeroVector3 &ZeroObject::GetWorldDirectionSlow() {
    return GetWorldMatrixSlow().front___;  // inlined
}

const ZeroSphere &ZeroObject::GetLocalSphere() const {
    return _LocalMtx;  // inlined
}

void ZeroObject::SetLocalSphere(const ZeroSphere &sphere) {
    Moved();
    _LocalMtx = sphere;  // inlined
}

const ZeroVector4 &ZeroObject::GetSphereSize() const {
    return _LocalMtx.size;  // inlined
}

void ZeroObject::SetSphereSize(const ZeroVector4 &size) {
    Moved();
    _LocalMtx.size = size;  // inlined
}

const ZeroVector3 &ZeroObject::GetSphereOffset() const {
    return _LocalMtx.offset;  // inlined
}

void ZeroObject::SetSphereOffset(const ZeroVector3 &offset) {
    Moved();
    _LocalMtx.offset = offset;  // inlined
}

const ZeroMatrix &ZeroObject::GetLocalMatrix() const {
    return _LocalMtx;  // inlined
}

void ZeroObject::SetLocalMatrix(const ZeroMatrix &m) {
    if (!IsSame(m, _LocalMtx))
        ChangeLocal() = m;  // inlined
}

void ZeroObject::SetLocalPosition(const ZeroVector3 &position) {
    ChangeLocal().posit___ = position;  // inlined
}

const ZeroVector3 &ZeroObject::GetLocalPosition() const {
    return _LocalMtx.posit___;  // inlined
}

const ZeroVector3 &ZeroObject::GetLocalDirection() const {
    return _LocalMtx.front___;  // inlined
}

void ZeroObject::AttachMesh(ZeroMesh *pMesh) {
    drawn_beside::Settle();
    if (pMesh)  // inlined
        pMesh->AddRef();
    if (_pMesh)
        _pMesh->Release();
    _pMesh = pMesh;
}

ZeroMesh *ZeroObject::GetMesh() {
    return _pMesh;  // inlined
}

ZeroUnknown *ZeroObject::CreateClone() {
    return new ZeroObject(*this);
}

uint32_t ZeroObject::SetDebugFlags(uint32_t) {
    UNPORTED_RETURN("ZeroObject::SetDebugFlags", uint32_t);  // inlined
}

uint32_t ZeroObject::ClearDebugFlags(uint32_t) {
    UNPORTED_RETURN("ZeroObject::ClearDebugFlags", uint32_t);  // inlined
}

uint32_t ZeroObject::CheckDebugFlags(uint32_t) {
    UNPORTED_RETURN("ZeroObject::CheckDebugFlags", uint32_t);  // inlined
}

void ZeroObject::SetFlags(const uint32_t lClear, const uint32_t lSet) {
    drawn_beside::Settle();
    _Flags = (_Flags & ~lClear) | lSet;  // inlined
    if ((lClear & FLAG_HIDDEN) && parent)
        GetParent()->Unsettle();
}

uint32_t ZeroObject::GetFlags(const uint32_t mask) const {
    return _Flags & mask;  // inlined
}

uint32_t ZeroObject::GetFlags() const {
    return _Flags;  // inlined
}

int ZeroObject::GetPadding1() const {
    return _Padding1;  // inlined
}

int ZeroObject::GetPadding2() const {
    return _Padding2;  // inlined
}

bool ZeroObject::IsDynamic() const {
    UNPORTED_RETURN("ZeroObject::IsDynamic", bool);  // inlined
}

bool ZeroObject::IsHidden() const {
    return (_Flags & FLAG_HIDDEN) != 0;  // inlined
}

bool ZeroObject::IsCulled() const {
    UNPORTED_RETURN("ZeroObject::IsCulled", bool);  // inlined
}

bool ZeroObject::IsLODCulled() const {
    return (_Flags & FLAG_LOD_CULLED) != 0;  // inlined
}

bool ZeroObject::IsGPUCulled() const {
    return (_Flags & FLAG_GPU_CULLED) != 0;  // inlined
}

bool ZeroObject::IsInvisible() const {
    return (_Flags & FLAGS_INVISIBLE) != 0;  // inlined
}

bool ZeroObject::IsBoundDirty() const {
    return (_Flags & FLAG_BOUND_DIRTY) != 0;  // inlined
}

bool ZeroObject::IsBreakpoint() const {
    return (_Flags & 0x600) != 0;  // inlined
}

bool ZeroObject::HasPaletteMesh() const {
    return (_Flags & FLAG_PALETTE_MESH) != 0;  // inlined
}

void ZeroObject::SetDynamic(bool) {
    UNPORTED("ZeroObject::SetDynamic");  // inlined
}

void ZeroObject::SetLODCulled(bool bCulled) {
    SetFlags(FLAG_LOD_CULLED, bCulled ? FLAG_LOD_CULLED : 0);  // inlined
}

void ZeroObject::SetBoundDirty(bool bDirty) {
    SetFlags(FLAG_BOUND_DIRTY, bDirty ? FLAG_BOUND_DIRTY : 0);  // inlined
}

uint32_t ZeroObject::GetGlobalCount() {
    return s_nObjects;  // inlined
}

void ZeroObject::CenterPivotImp(bool, const ZeroList<ZeroObject *> *) {
    UNPORTED("ZeroObject::CenterPivotImp");  // inlined
}

void ZeroObject::TransferFrom(ZeroObject &) {
    UNPORTED("ZeroObject::TransferFrom");  // inlined
}

CRC ZeroObject::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

ZeroMeshContext::ZeroMeshContext() {}

ZeroVideo *ZeroMeshContext::VideoManager() const {
    UNPORTED_RETURN("ZeroMeshContext::VideoManager", ZeroVideo *);  // inlined
}

ZeroCamera *ZeroMeshContext::MainCamera() const {
    UNPORTED_RETURN("ZeroMeshContext::MainCamera", ZeroCamera *);  // inlined
}

void ZeroMeshContext::OnFileLoaded(ZeroObject *) const {
    UNPORTED("ZeroMeshContext::OnFileLoaded");  // inlined
}

ZeroObject *ZeroMeshContext::CreateObject(const ZeroObjectData &data) const {
    return new ZeroObject(data);  // inlined
}

ZeroMesh *ZeroMeshContext::CreateMesh(const ZeroMeshData &) const {
    UNPORTED_RETURN("ZeroMeshContext::CreateMesh", ZeroMesh *);  // inlined
}

ZeroRenderDescriptor *ZeroMeshContext::CreatePrimitive(const ZeroVertexRecord &, const ZeroVertexInfo &, int,
        const ZeroRenderDescriptor **) const {
    UNPORTED_RETURN("ZeroMeshContext::CreatePrimitive", ZeroRenderDescriptor *);  // inlined
}

ZeroSurface *ZeroMeshContext::CreateSurface(const char *) const {
    UNPORTED_RETURN("ZeroMeshContext::CreateSurface", ZeroSurface *);  // inlined
}

ZeroMaterial *ZeroMeshContext::CreateMaterial(const char *, const char **, const unsigned int,
        const unsigned int) const {
    UNPORTED_RETURN("ZeroMeshContext::CreateMaterial", ZeroMaterial *);  // inlined
}

void ZeroMeshContext::CreateLight(const ZeroLightDescriptor &) const {
    UNPORTED("ZeroMeshContext::CreateLight");  // inlined
}

ZeroCamera *ZeroMeshContext::CreateCamera(float, float, float, float) const {
    UNPORTED_RETURN("ZeroMeshContext::CreateCamera", ZeroCamera *);  // inlined
}

void ZeroMeshContext::ParseUnknownBlock(ZeroFile &, unsigned int) {
    UNPORTED("ZeroMeshContext::ParseUnknownBlock");  // inlined
}

void ZeroMeshContext::ParseANM(ZeroFile &, unsigned int, ZeroObject *) const {
    UNPORTED("ZeroMeshContext::ParseANM");  // inlined
}

void ZeroMeshContext::CreateHKRB(ZeroHavokRBDescriptor *) const {
    UNPORTED("ZeroMeshContext::CreateHKRB");  // inlined
}

void ZeroMeshContext::CreateHKPR(ZeroHavokPRDescriptor *) const {
    UNPORTED("ZeroMeshContext::CreateHKPR");  // inlined
}

void ZeroMeshContext::CreateHKCS(ZeroHavokCSDescriptor *) const {
    UNPORTED("ZeroMeshContext::CreateHKCS");  // inlined
}

void ZeroMeshContext::ParseExtraBlocks(ZeroFile &, int &, ZeroObject *) {
    UNPORTED("ZeroMeshContext::ParseExtraBlocks");  // inlined
}

ZeroObjectData::ZeroObjectData() {}

void InternalMeshLoader::MeshLoader::SetDefaultFormats() {
    UNPORTED("InternalMeshLoader::MeshLoader::SetDefaultFormats");  // inlined
}

ZeroObject::ZeroObject() : _Padding1(0), _Padding2(0) {
    Init(nullptr);
}

ZeroObject::ZeroObject(const char *name) : ZeroObject(CRC(name)) {}

ZeroObject::ZeroObject(CRC name) : ZeroNode<ZeroObject>(name), _Padding1(0), _Padding2(0) {
    Init(nullptr);
}

ZeroVector3 ZeroObject::GetSpherePosition() const {
    return _WorldMtx.TransformVector(_LocalMtx.offset);
}

ZeroVector4 ZeroObject::FindCentre(bool &bRound) const {
    const ZeroVector3 centre = GetSpherePosition();
    const ZeroVector4 &size = _LocalMtx.size;
    // The way from there to the farthest corner
    const auto edge = [](const auto &axis, float half) { return ZeroVector3(axis.x * half, axis.y * half, axis.z * half); };
    const ZeroVector3 a = edge(_WorldMtx.front___, size.x), b = edge(_WorldMtx.up___, size.y), c = edge(_WorldMtx.right___, size.z);
    const float corner = a.Dot(a) + b.Dot(b) + c.Dot(c) + 2.0f * (Zero_abs(a.Dot(b)) + Zero_abs(b.Dot(c)) + Zero_abs(c.Dot(a)));
    bRound = corner <= size.w * size.w * 1.0001f;
    return ZeroVector4(centre.x, centre.y, centre.z, size.w);
}

void ZeroObject::KeepCentre() {
    bool bRound;
    _Centre = FindCentre(bRound);
    _Flags = (_Flags & ~FLAG_ROUND) | FLAG_CENTRED | (bRound ? FLAG_ROUND : 0u);
}

void ZeroObject::SetSphereExtents(const ZeroVector3 &kMin, const ZeroVector3 &kMax) {
    Moved();
    ZeroVector3 &offset = _LocalMtx.offset;
    offset.Set((kMax.x - kMin.x) * 0.5f, (kMax.y - kMin.y) * 0.5f, (kMax.z - kMin.z) * 0.5f);
    _LocalMtx.size.Set(offset.x, offset.y, offset.z,
            Zero_sqrt(offset.z * offset.z + offset.y * offset.y + offset.x * offset.x));
    offset.Set(offset.x + kMin.x, offset.y + kMin.y, offset.z + kMin.z);
}

bool ZeroObject::IsPointInsideSphere(const ZeroVector3 &kPosition, const float fThreshold) {
    const ZeroVector3 local = _WorldMtx.UntransformVector(kPosition);
    const float x = local.x - _LocalMtx.offset.x, y = local.y - _LocalMtx.offset.y, z = local.z - _LocalMtx.offset.z;
    if (y * y + z * z + x * x > _LocalMtx.size.w * _LocalMtx.size.w)
        return false;
    return Zero_abs(x) <= _LocalMtx.size.x + fThreshold && Zero_abs(z) <= _LocalMtx.size.z + fThreshold &&
        Zero_abs(y) <= _LocalMtx.size.y + fThreshold;
}

ZeroObject *ZeroObject::Duplicate() {
    auto *copy = static_cast<ZeroObject *>(CreateClone());
    copy->PostProcess(this);
    return copy;
}

void ZeroObject::SetGPUCulled(bool bCulled) {
    SetFlags(FLAG_GPU_CULLED, bCulled ? FLAG_GPU_CULLED : 0);
}

bool ZeroObject::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || ZeroBaseNode::IsTypeID(idcrc);
}

CRC ZeroObject::GetTypeID() const {
    return rtti.GetTypeID();
}

}  // namespace fswth
