#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroNode.h"
#include "fswth/libraries/zero/ZeroResource.h"
#include "fswth/libraries/zero/ZeroSphere.h"
#include "fswth/runtime/drawn_beside.h"

namespace fswth {

namespace InternalMeshLoader {

class MeshLoader : public ResourceLoader<ZEROMESH_DRIVER> {
public:
    void SetDefaultFormats();
    MeshLoader(const InternalMeshLoader::MeshLoader &) = default;
    MeshLoader();
    MeshLoader &operator=(const MeshLoader &) = default;
};

InternalMeshLoader::MeshLoader *GetResourceLoader();
void Startup();

}  // namespace InternalMeshLoader

struct ZEROMESH_DRIVER {
    char *ext;
    ZeroObject *(*Load)(const char *, ZeroObject *, const ZeroMeshContext *);
    bool (*Save)(const char *, ZeroObject *);
};

class ZeroMeshContext {
public:
    ZeroMeshContext(const ZeroMeshContext &) = default;
    ZeroMeshContext();
    virtual ~ZeroMeshContext() = default;
    virtual ZeroVideo *VideoManager() const;
    virtual ZeroCamera *MainCamera() const;
    virtual void OnFileLoaded(ZeroObject *) const;
    virtual ZeroObject *CreateObject(const ZeroObjectData &) const;
    virtual ZeroMesh *CreateMesh(const ZeroMeshData &) const;
    virtual ZeroRenderDescriptor *CreatePrimitive(const ZeroVertexRecord &, const ZeroVertexInfo &, int,
            const ZeroRenderDescriptor **) const;
    virtual ZeroSurface *CreateSurface(const char *) const;
    virtual ZeroMaterial *CreateMaterial(const char *, const char **, const unsigned int, const unsigned int) const;
    virtual void CreateLight(const ZeroLightDescriptor &) const;
    virtual ZeroCamera *CreateCamera(float, float, float, float) const;
    virtual void ParseUnknownBlock(ZeroFile &, unsigned int);
    virtual void ParseANM(ZeroFile &, unsigned int, ZeroObject *) const;
    virtual void CreateHKRB(ZeroHavokRBDescriptor *) const;
    virtual void CreateHKPR(ZeroHavokPRDescriptor *) const;
    virtual void CreateHKCS(ZeroHavokCSDescriptor *) const;
    virtual void ParseExtraBlocks(ZeroFile &, int &, ZeroObject *);
    ZeroMeshContext &operator=(const ZeroMeshContext &) = default;
};

struct ZeroObjectData {
    ZeroObjectData(const ZeroObjectData &) = default;
    ZeroObjectData();
    ZeroObjectData &operator=(const ZeroObjectData &) = default;

    unsigned int modelType;
    CRC nameCRC;
    ZeroSphere sphere;
};

// The PS Vita reads 32 bytes at a time and waits long for them: there an object begins with such a line
#if defined(__vita__)
#define ZEROOBJECT_ALIGN alignas(32)
#else
#define ZEROOBJECT_ALIGN
#endif

class ZEROOBJECT_ALIGN ZeroObject : public ZeroNode<ZeroObject> {
public:
    // Bits of _Flags; the names are the port's
    static constexpr uint32_t FLAG_GPU_CULLED = 1, FLAG_HIDDEN = 2, FLAG_LOD_CULLED = 8, FLAG_PALETTE_MESH = 0x20,
                              FLAG_PALETTE_EXTENTS = 0x40, FLAG_PARENT_HIDDEN = 0x100,
                              FLAG_SCATTER = 0x40000, FLAG_REFLECT = 0x80000,
                              FLAGS_INVISIBLE = FLAG_GPU_CULLED | FLAG_HIDDEN | FLAG_LOD_CULLED | FLAG_PARENT_HIDDEN,
                              FLAG_BOUND_DIRTY = 0x200000, FLAG_HIDDEN_CHANGED = 0x1000000, FLAG_SKIPPED = 0x2000000,
                              FLAG_OWN = 0x80000000;  // only this copy has it (import::Object::kOwn): seen, and nothing else
    // For what the drawing keeps from picture to picture, so that it need not ask of thousands of objects whether they still are
    // where they were: _Centre is right, and the sphere around it holds the box; what StandingScene and its mirror noted of the
    // object's place and size is right
    static constexpr uint32_t FLAG_CENTRED = 0x40000000, FLAG_ROUND = 0x8000000, FLAG_STANDS = 0x20000000,
                              FLAG_STANDS_MIRRORED = 0x10000000,
                              FLAGS_KEPT = FLAG_CENTRED | FLAG_ROUND | FLAG_STANDS | FLAG_STANDS_MIRRORED;
    // Everything visible below this object stands where its _LocalMtx and the _WorldMtx above it put it, and stood there in the
    // update before: under a matrix that comes out the same there is nothing to work out (UpdateWorldMatrix). A parked car has 90
    // such parts, and each step asks for them. An object with this mark has no visible child without it. Whoever changes one of
    // these matrices, shows a part or attaches one does it by the functions below, which take the mark away.
    static constexpr uint32_t FLAG_SETTLED = 0x4000000;
    // Neither this object nor one below it has a body of the physics: CHavokManager::FindDependantChildEntities, which looks for them
    // at every step, passes over it. An object with this mark has no child without it
    static constexpr uint32_t FLAG_BODILESS = 0x800000;

    ZeroObject(CLoadData *data);
    ZeroObject(const ZeroObject &clone);
    ZeroObject(const ZeroObjectData &);
    ZeroObject(CRC);
    ZeroObject(const char *name);
    ZeroObject();
    virtual ~ZeroObject();
    virtual void DebugRender(ZeroCamera *pCamera, const ZeroColorValue &Color);
    bool ContainsGeometry(bool bRecursive);
    void GetPrimitiveHierarchy(ZeroList<ZeroRenderDescriptor *> *outList);
    void SetCullFlags(uint32_t CullFlags);
    virtual void Render(uint32_t nFlags);
    virtual void RenderDynamic(const ZeroMatrix &WorldMtx, uint32_t nFlags);
    virtual void RenderSetup(ZeroRenderItem &item);
    // For one whose bones are nothing but seen (CSceneManager::POSED_LATE): puts them where they are in this step. Asked only when
    // it comes into a picture, a flock of birds is mostly behind the player. The scene may know a part of it
    virtual void ShowPose() {
        if (parent)
            GetParent()->ShowPose();
    }
    void UpdateWorldMatrix(bool bRecursive);
    void SetWorldMatrix(const ZeroMatrix &);
    const ZeroMatrix &GetWorldMatrixFast() const;
    const ZeroVector3 &GetWorldPositionFast() const;
    const ZeroVector3 &GetWorldDirectionFast() const;
    const ZeroMatrix &GetWorldMatrixSlow();
    const ZeroVector3 &GetWorldPositionSlow();
    const ZeroVector3 &GetWorldDirectionSlow();
    const ZeroSphere &GetLocalSphere() const;
    void SetLocalSphere(const ZeroSphere &);
    ZeroVector3 GetSpherePosition() const;
    // The same and the sphere's radius, kept until the object moves. For the thread that draws
    const ZeroVector4 &GetCentre() {
        if (!(_Flags & FLAG_CENTRED))
            KeepCentre();
        return _Centre;
    }
    // The same for a thread beside it, which must not write here: where it is now, and whether FLAG_ROUND is right for it
    ZeroVector4 FindCentre(bool &bRound) const;
    // _Flags is one word for both of these threads: the one beside reads it while the one that draws adds a mark
    uint32_t ReadFlags() const { return __atomic_load_n(&_Flags, __ATOMIC_RELAXED); }
    void AddMark(uint32_t nFlag) { __atomic_store_n(&_Flags, _Flags | nFlag, __ATOMIC_RELAXED); }
    // Whoever writes _WorldMtx or the size or offset of _LocalMtx says so before
    void Moved() {
        drawn_beside::Settle();
        if (_Flags & FLAGS_KEPT)
            _Flags &= ~FLAGS_KEPT;
    }
    void MovedRecursive();
    // The only ways to write _LocalMtx and _WorldMtx (th_matrix_writers looks for others). ChangeLocal and ChangeWorld are for
    // whoever writes a part of one
    ZeroSphere &ChangeLocal() {
        if ((_Flags & FLAG_SETTLED) && parent)
            GetParent()->Unsettle();
        return _LocalMtx;
    }
    ZeroMatrix &ChangeWorld() {
        Moved();
        Unsettle();
        return _WorldMtx;
    }
    void Unsettle() {
        for (ZeroObject *obj = this; obj && (obj->_Flags & FLAG_SETTLED); obj = obj->GetParent())
            obj->_Flags &= ~FLAG_SETTLED;
    }
    void Attach(ZeroBaseNode *parentArg) override;
    void HasBody() {  // from now on: this object, or one below it
        for (ZeroObject *obj = this; obj && (obj->_Flags & FLAG_BODILESS); obj = obj->GetParent())
            obj->_Flags &= ~FLAG_BODILESS;
    }
    // The matrices of an object and of all below it worked out on another core, which must not write flags: MovedRecursive() on the
    // thread of the game goes before
    void SetLocalMatrixBeside(const ZeroMatrix &m) { _LocalMtx = m; }
    void UpdateWorldMatrixBeside();
    // For the tests: what is passed over is worked out all the same and compared
    static inline bool s_bCheckSettled = false;
    static inline uint32_t s_nPassedOver = 0, s_nWrong = 0;
    static bool ReportSettled();
    void SetSphereExtents(const ZeroVector3 &kMin, const ZeroVector3 &kMax);
    const ZeroVector4 &GetSphereSize() const;
    void SetSphereSize(const ZeroVector4 &);
    const ZeroVector3 &GetSphereOffset() const;
    void SetSphereOffset(const ZeroVector3 &);
    bool IsPointInsideSphere(const ZeroVector3 &kPosition, const float fThreshold);
    const ZeroMatrix &GetLocalMatrix() const;
    void SetLocalMatrix(const ZeroMatrix &);
    void SetLocalPosition(const ZeroVector3 &);
    const ZeroVector3 &GetLocalPosition() const;
    const ZeroVector3 &GetLocalDirection() const;
    void AttachMesh(ZeroMesh *);
    ZeroMesh *GetMesh();
    void ReplaceTexture(CRC, ZeroSurface *);
    ZeroObject *Duplicate();
    virtual bool Load(const char *sFilename, ZeroMeshContext *pContext);
    virtual void PostProcess(ZeroBaseNode *pOriginal) override;
    virtual ZeroUnknown *CreateClone() override;
    ZeroObject *FindObjectByCRC(CRC);
    static uint32_t SetDebugFlags(uint32_t);
    static uint32_t ClearDebugFlags(uint32_t);
    static uint32_t CheckDebugFlags(uint32_t);
    void SetFlags(const uint32_t, const uint32_t);
    void SetFlagsRecursive(const uint32_t, const uint32_t);
    uint32_t GetFlags(const uint32_t) const;
    uint32_t GetFlags() const;
    int GetPadding1() const;
    int GetPadding2() const;
    bool IsDynamic() const;
    bool IsHidden() const;
    bool IsCulled() const;
    bool IsLODCulled() const;
    bool IsGPUCulled() const;
    bool IsInvisible() const;
    bool IsBoundDirty() const;
    bool IsBreakpoint() const;
    bool HasPaletteMesh() const;
    virtual void SetHidden(bool isHidden);
    void SetDynamic(bool);
    void SetGPUCulled(bool bCulled);
    void SetLODCulled(bool);
    void SetBoundDirty(bool);
    void SetupHiddenParentFlags(uint32_t Value);
    bool IsHiddenByAncestor() const;
    void CalcSphere(bool bRecursive, bool bForce);
    static uint32_t GetGlobalCount();
    void Init(const ZeroObjectData *pData);
    int TrivialCulling(const ZeroCamera *pCamera, const ZeroMatrix &WorldMtx, const unsigned int flags) const;
    void CenterPivotImp(bool, const ZeroList<ZeroObject *> *);
    void TransferFrom(ZeroObject &);
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    ZeroObject &operator=(const ZeroObject &) = delete;

private:
    void KeepCentre();
    bool Follow();
    void CheckSettled() const;

public:
    // With the links of the node 32 bytes on the PS Vita: whoever goes through the objects reads these
    ZeroMesh *_pMesh;
    uint32_t _Flags;
    ZeroSphere _LocalMtx;
    ZeroMatrix _WorldMtx;
    int _Padding1;
    uint32_t _CullFlags;
    int _Padding2;
    uint32_t _nNumber;  // by the order in which they are made: the same in every run, as an address is not
    ZeroVector4 _Centre;  // GetCentre
    static uint32_t s_nObjects;
    static uint32_t s_nNumbers;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
