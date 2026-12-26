#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CBillboardTree : public ZeroObject {
public:
    struct CLeaf;
    struct CLeafGroup;
    struct CLeaf {
        ZeroVector3 _kOrigo;
        ZeroVector3 _kNormal;
        float _fSize;
        uint32_t _lRotation : 12;
        uint32_t _iTexture : 8;
        uint32_t _bAnimated : 1;
        float _fDistance;
        ZeroColor _kColor;
    };
    struct CLeafGroup {
        CLeafGroup();

        int _iFirstLeaf;
        int _nLeaves;
    };

    static bool Create(StaticPropDescriptor *pPropDesc);
    CBillboardTree(const CBillboardTree &) = default;
    CBillboardTree();
    virtual ~CBillboardTree();
    static void UpdateAll(float fDelta);
    static void Shutdown();
    bool Build(ZeroObject *pObject, CRC, float, bool);
    void MakeUV(float *pUV, int iTexture);
    bool Update(float fDelta);
    virtual void Render(uint32_t nFlags) override;
    virtual void RenderSetup(ZeroRenderItem &kItem) override;
    static void InitTables();
    static int LeafSort(const void *pLeaf1, const void *pLeaf2);
    CBillboardTree &operator=(const CBillboardTree &) = default;

    float _fTime;
    float _fMaxDistance;
    ZeroObject *_pObject;
    CBillboardTree::CLeaf **_pLeafList;
    CBillboardTree::CLeaf *_pLeaves;
    int _nLeaves;
    ZeroSurface *_pSurface;
    int _nTextureLevels;
    ZeroMaterial *_pMaterial;
    ZeroRenderDescriptor *_pDesc;
    bool _bLitByPicture = false;  // it stands still, its light is that of the picture behind it
    CBillboardTree::CLeafGroup _akLeafGroups[3];
    static const float _fFadeRange;
    static const float _fDefaultFadeDistance;
    static ZeroList<CBillboardTree *> _kTrees;
};

}  // namespace fswth
