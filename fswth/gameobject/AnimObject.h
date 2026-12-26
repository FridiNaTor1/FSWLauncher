#pragma once
#include "fswth/fwd.h"
#include "fswth/gameobject/GameObject.h"

namespace fswth {

class CAnimObject : public CGameObject {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    CAnimObject(CAnimObject &) = default;
    CAnimObject();
    virtual ~CAnimObject();
    void InitInstance(CRC, CRC, CRC);
    void ReplaceMesh(CRC);
    void RebuildHierarchy(ZeroObject *pSrcObject, ZeroObject *pSrcRoot);
    void RebuildMesh(ZeroObject *pDestObject, ZeroObject *pSrcObject);
    void RemoveUnwantedMeshes(ZeroObject *pDestObject, ZeroObject *pSrcRoot);
    void RemapBones(ZeroObject *pDestObject, ZeroObject *pSrcObjectRoot, ZeroObject *pDestObjectRoot);
    void Update();
    void UpdateBeside();  // on another core, after MovedRecursive() (ZeroObject.h)
    void SetupBones();
    CAnimObject &operator=(const CAnimObject &) = default;

    ZeroVector3 *_Pos;
    ZeroQuaternion *_Rot;
    ZeroObject **_Objects;
    AnimationSet *_Animations;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
