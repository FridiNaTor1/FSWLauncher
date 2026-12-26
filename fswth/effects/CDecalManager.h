#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroVector2.h"

namespace fswth {

enum HK_MATERIAL : int {
    HK_MATERIAL_NONE, HK_MATERIAL_METAL, HK_MATERIAL_METAL_HOLLOW, HK_MATERIAL_GLASS, HK_MATERIAL_HARD_LIGHT,
    HK_MATERIAL_HARD_DARK, HK_MATERIAL_HARD_REDDISH, HK_MATERIAL_HARD_YELLOWISH, HK_MATERIAL_WOOD,
    HK_MATERIAL_WOOD_HOLLOW, HK_MATERIAL_MARBLE_TILE, HK_MATERIAL_GHOST, HK_MATERIAL_DIRT_SAND_LIGHT,
    HK_MATERIAL_DIRT_SAND_DARK, HK_MATERIAL_CAMERA_ONLY, HK_MATERIAL_FLESH, HK_MATERIAL_COUNT,
    HK_MATERIAL_EX_WATER = 16, HK_MATERIAL_EX_COUNT,
};
enum TDecalGroup : int {
    DECALGROUP_GLASS, DECALGROUP_MISC, DECALGROUP_CASEVAC, DECALGROUP_BULLETHOLE, DECALGROUP_BULLETDIRT,
    DECALGROUP_NUM_GROUPS,
};
enum TDecalMotif : int {
    DECALMOTIF_GET_FROM_MATERIAL = -2, DECALMOTIF_NONE, DECALMOTIF_CASEVAC, DECALMOTIF_SCORCHMARK,
    DECALMOTIF_SCORCHMARK_GLASS, DECALMOTIF_BLOODSPASH, DECALMOTIF_BULLETHOLE_MARBLE, DECALMOTIF_BULLETHOLE_METAL,
    DECALMOTIF_BULLETHOLE_STUCCO, DECALMOTIF_BULLETHOLE_WOOD, DECALMOTIF_BULLETHOLE_GLASS,
    DECALMOTIF_BULLETDIRT_METAL_WOOD, DECALMOTIF_BULLETDIRT_STUCCO, DECALMOTIF_NUM_MOTIFS,
};

class CDecalVariation {
public:
    ZeroVector2 _texCoordA;
    ZeroVector2 _texCoordB;
};

class CDecalMotifInfo {
public:
    CDecalMotifInfo();

    int _numVariations;
    CDecalVariation _variations[4];
    int _iLastVariation;
};

class CDecalManager {
public:
    CDecalManager();
    ~CDecalManager();
    static CDecalManager &Get();
    void InitShaders();
    void Setup();
    void Shutdown();
    void Reset();
    void Update(float fDeltaTime);
    void Render(ZeroCamera *pCamera);
    uint32_t PutDecal(const ZeroVector3 &p0, const ZeroVector3 p1, float fRadius, TDecalGroup eGroup,
            TDecalMotif eMotif, float fBoxDepthScale, bool bAlwaysGoodPos);
    void RemoveDecal(TDecalGroup eGroup, uint32_t id);
    void ConsoleSetup();
    void ConsoleProcess(CRC);
    void DebugRender(ZeroCamera *pCamera);
    void MoppDisplay(ZeroCamera *pCamera);
    void DebugSpray(ZeroCamera *pCamera);
    bool FindCollisionPoint(CProp *pProp, const ZeroVector3 &p0_ray2, const ZeroVector3 &p1_ray2,
            ZeroVector3 &collisionPoint);
    void PutDecalOnDynamicMopp(CProp *pProp, ZeroVector3 &boxHalfExtents, TDecalGroup eGroup, TDecalMotif eMotif,
            const ZeroVector3 &collisionNormal_, const ZeroVector3 &collisionPoint, float fRadius,
            bool bAlwaysGoodPos);
    void PutDecalOnDynamicHull(ZeroObject *pZeroObject, ZeroVector3 &boxHalfExtents, TDecalGroup eGroup,
            TDecalMotif eMotif, const ZeroVector3 &collisionNormal, const ZeroVector3 &collisionPoint,
            float fRadius, bool bAlwaysGoodPos, HK_MATERIAL eMaterial);
    uint32_t PutDecalOnStaticMopp(const CHavokBody *pBody, const hkShape *pShape, ZeroVector3 &boxHalfExtents,
            TDecalGroup eGroup, TDecalMotif eMotif, const ZeroVector3 &collisionNormal,
            const ZeroVector3 &collisionPoint, const HK_MATERIAL &collisionMaterial, float fRadius,
            bool bAlwaysGoodPos);
    void MakeIndexedArrays(const ZeroMatrix &boxOrientation, const ZeroVector3 *aSourceVertices,
            int nSourceVertices, ZeroVector3 *aIndexedVertices, int maxIndexedVertices, unsigned short *aIndices,
            int maxIndices, int &numIndices, int &numIndexedVertices);

    CDecalBuffer *_pBuffers[5];
    ZeroSurface *_pSurface;
    XBShader *_pShader;
    XBMaterial *_pMaterial;
    ZeroStateGroup *_pRenderStates;
    ZeroTexGroup *_pTextureGroup;
    ZeroRenderDescriptor *_pDesc;  // kept from picture to picture, unlike the original's
    static bool s_bDebugDisplay;
    static bool s_bDebugSprayEnable;
    static bool s_bDebugMoppDisplay;
    static ZeroStrT<64> s_debugSprayType;
    static unsigned int s_debugSprayDelayMs;
    static unsigned int s_debugSprayTimeOfLastDecal;
    static float s_fDebugSprayDecalRadiusMin;
    static float s_fDebugSprayDecalRadiusMax;
    static float s_fDebugSprayDecalSpread;
    static float s_fLastRenderTime;
    static float s_fDecalBufferRenderTime;
    static float s_fLastPutDecalTime;
    static float s_fTotalPutDecalTime;
    static int s_totalNumCallsToPutDecal;
    static CDecalManager s_singleton;
};

extern ZeroRenderState g_lpDecalRS[6];

}  // namespace fswth
