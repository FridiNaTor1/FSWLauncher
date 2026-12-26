#pragma once
#include <memory>
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroBucket.h"
#include "fswth/libraries/zero/ZeroConvexHull.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroSphere.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

enum LightType : int {
    SpotLight, PointLight, DirectionalLight, DirectionalLight2, MovingSpotLight, AmbientLight,
};
enum TSceneDebug : int {
    SCENE_CHARACTERS, SCENE_HIDE_WORLD,
};

struct ZeroPointLight {
    float GetRange();
    ZeroVector3 &GetPos();
    ZeroColorValue &GetColor();

    ZeroVector4 _Pos;
    ZeroColorValue _Color;
};

struct CDelayedRelease {
    CDelayedRelease(ZeroUnknown *, int);
    CDelayedRelease();

    ZeroUnknown *_pObj;
    int _count;
};

struct toccluder {
    ZeroSphere Sphere;
    ZeroConvexHull Volume;
    float fArea;
    bool bInFrustum;
};

struct toccludersort {
    uint32_t Index;
    float fArea;
};

class ZeroLightDescriptor {
public:
    LightType type;
    float range;
    float innerCone;
    float outerCone;
    ZeroColorValue ambient;
    ZeroColorValue diffuse;
    ZeroColorValue specular;
    float dvAttenuation0;
    float dvAttenuation1;
    float dvAttenuation2;
    unsigned int flags;
    unsigned int shadowColor;
    bool bCastShadow;
    ZeroVector3 direction;
    const char *_parentName;
};

// What an object is known by while it stands still (StandingScene.h)
class StandingThing;
struct FreeStandingThing {
    void operator()(StandingThing *pThing) const;
};

// First what each picture asks of all of them: on the PS Vita that is one line of the cache
struct ZEROOBJECT_ALIGN LitObject {
    void Setup(ZeroObject *, uint32_t);

    ZeroObject *_pObject;
    uint32_t _Flags;
    ZeroDynArray<ZeroObject *,1> _Shadows;
    unsigned short _nLighting;
    // Split screen, a bit for each window: those that show it in this step and those of the step before
    uint8_t _Seen, _SeenBefore;
    unsigned short _nSun;
    bool _bSunDone;  // the sun on it is this step's
    bool _bWalls;    // what stands of it hides what is behind it (StandingScene)
    std::unique_ptr<StandingThing, FreeStandingThing> _Standing, _Mirrored;
    ZeroVector3 _SunDir;
    ZeroPointLight _SunLight;
    ZeroVector3 _OldPos;
};

class CSceneLight : public ZeroPointLight {
public:
    CSceneLight(const CSceneLight &) = default;
    CSceneLight(const ZeroColorValue &kColor, ZeroObject *pParent, const ZeroVector3 &kPos, float fRadius,
            float fDecayTime);
    ~CSceneLight();
    int AddRef();
    int Release();
    int GetRefCount() const;
    const ZeroColorValue &GetCurrentColor() const;
    const ZeroVector3 &GetCurrentPos() const;
    float GetCurrentRadius() const;
    void Reset(const ZeroVector3 &);
    bool Update(float fDelta);
    bool AffectsDynamic() const;
    bool AffectsStatic() const;
    void AffectDynamic(bool);
    void AffectStatic(bool);
    ZeroPointLight *GetPointLight();
    void SetPersistent(bool);
    void SetAnimType(int);
    void SetColors(const ZeroColorValue &, const ZeroColorValue &);
    void SetPosition(const ZeroVector3);
    void SetParent(ZeroObject *);
    void AnimFire();
    void AnimBroken();
    CSceneLight &operator=(const CSceneLight &) = default;

    ZeroVector3 _kPos;
    ZeroObject *_pParent;
    float _fAge;
    float _fTime;
    float _fRadius;
    int _lRefCount : 16;
    unsigned int _bDirtyPos : 1;
    unsigned int _bDirtyRadius : 1;
    unsigned int _bAffectDynamic : 1;
    unsigned int _bAffectStatic : 1;
    unsigned int _bPersistent : 1;
    int _eAnimType;
    ZeroColorValue _akColors[2];
};

class COccluderObject {
public:
    COccluderObject(ZeroObject *pObject);
    ~COccluderObject();

    ZeroObject *_pObject;
};

class CBoundObject {
public:
    ZeroObject *GetOwnerObject() const;
    CBoundObject *GetOwnerBound() const;
    ~CBoundObject();
    static void Cleanup();
    void Create(ZeroObject *pObject, const int ID, const bool bShadow, CBoundObject *pLink);
    static void CreateGeometry();

    ZeroObject *_pObject;
    CBoundObject *_pLinkedBound;
    unsigned short _lID;
    unsigned int _bSkip : 1;
    unsigned int _bDelete : 1;
    unsigned int _bNew : 1;
    unsigned int _bCameraInside : 1;
    unsigned int _bShadow : 1;
    unsigned int _bDirty : 1;
    unsigned int _bForceVisible : 1;
    unsigned int _bLazyCulling : 1;
    unsigned int _nRenderedFrames : 24;
    unsigned int _nPixels;
    static ZeroRenderDescriptor *s_pDesc;
    static ZeroRenderDescriptor *s_pShadowDesc;
    static ZeroMaterial *s_pMtl;
    static ZeroMaterial *s_pShadowMtl;
};

// Of the picture while one's own soldiers are watched, who may have a wall right before them
inline constexpr float s__nearPlane = 0.25f;

class CSceneManager {
public:
    CSceneManager(const CSceneManager &) = default;
    CSceneManager();
    ~CSceneManager();
    void ClearData();
    static CSceneManager &Get();
    void Setup();
    void Cleanup();
    void Update(float dt);
    void RenderSolids();
    void RenderAll(float dt);
    void PostLoad();
    void RemoveObjects();
    ZeroColor GetClearColor() const;
    void ResetObjectCounts();
    bool SetWorldRoot(ZeroObject *pRoot);
    static constexpr uint32_t POSED_LATE = 0x80000;  // for AddSceneObject: its bones wait until it is seen (ZeroObject::ShowPose)
    void AddSceneObject(ZeroObject *pObj, uint32_t Flags);
    bool RemoveObject(ZeroObject *pObj);
    bool RemoveChildObject(ZeroObject *pRoot, ZeroObject *pChild);
    void AddStaticObject(ZeroObject *, uint32_t);
    void AddDynamicObject(ZeroObject *, uint32_t);
    void RescanForShadowVolumes(ZeroObject *pObj);
    CSceneLight *CreateAnimLight(CRC, int, const ZeroColorValue &, const ZeroColorValue &, const ZeroVector3 &,
            float, float);
    CSceneLight *CreateDynamicLight(const ZeroColorValue &kColor, ZeroObject *pParent, const ZeroVector3 &kPosition,
            float fRadius, float fDecayTime);
    CSceneLight *CreateDynamicLight(const ZeroColorValue &kColor, const ZeroVector3 &kPosition, float fRadius,
            float fDecayTime);
    CSceneLight *CreateStaticLight(const ZeroColorValue &kColor, const ZeroVector3 &kPosition, float fRadius);
    bool CreateLight(const ZeroLightDescriptor &desc);
    CSceneLight *CreateLight(const ZeroColorValue &kColor, ZeroObject *pParent, const ZeroVector3 &kPosition,
            float fRadius, float fDecayTime);
    bool LoadLightTree(const char *pszFilename);
    bool LoadOccluders(const char *pszFilename, ZeroCamera *pCamera, ZeroVideo *pVideo);
    bool CreateDynamicOccluder(ZeroObject *pObject);
    bool RemoveBound(ZeroObject *pObject);
    bool RenderOccluders(ZeroCamera *pCamera, ZeroVideo *pVideo);
    void ResetBounds();
    bool RenderBounds();
    void SetPrevCamera(ZeroCamera &camera);
    const ZeroMatrix &GetConsoleCamera() const;
    void CullBounds();
    void CullRows();
    // Split screen: all windows of a step, and in each one's turn what it shows
    void BeginWindows();
    void CullWindow();
    void EndWindows();
    ZeroObject *FindByCRC(CRC, ZeroObject *);
    static ZeroObject *FindByFlags(uint32_t flags, ZeroObject *pCur);
    static ZeroObject *FindByPadding1(CRC, ZeroObject *);
    ZeroObject *FindInactiveObj(CRC);
    bool CollectByFlags(ZeroObject *pObject, uint32_t flags, ZeroList<ZeroObject *> &kList);
    bool IsShadowsVisible(LitObject &LitObj);
    void SetDebugRenderActive(TSceneDebug obj, bool flag);
    ZeroMaterial *GetBoundMaterial(ZeroVideo *);
    ZeroMaterial *GetOccluderMaterial(ZeroVideo *pVideo);
    void SetOccColor(ZeroColor);
    ZeroObject *GetWorldRoot();
    bool InitBlock(const char *, float);
    void ForceBoundVisible(ZeroObject *pObject);
    void AddSoftOccluder(toccluder &);
    void SetUIMatrices(int width, int height);
    void RegisterDelayedRelease(ZeroUnknown *pObject);
    void ProcessDelayedReleases();
    static void SetupConsole();
    static void Blur(ZeroSurface *pSource, ZeroSurface *pTarget, int nPasses);
    static void BlurPrePost(ZeroSurface *pSource, ZeroSurface *pTarget, int nPasses);
    // One thread goes through the passes of a picture, or two do (XBTwoLists): then each sets the states of all of them, and one draws
    // the things that were submitted, the other one what draws itself. What hangs on the picture as a whole is found out before
    struct Walk {
        bool items = true, rest = true;
        bool less, whole;         // of the original's passes on some levels; all in one pass (picture.h)
        bool shadows, blended;    // there are volumes; there is something in bucket 4
        bool solids;              // and some of that hides what it lies on (RenderSolidDecals)
        bool water, reflects, mirrors;  // there is some; its mirror is drawn; things as well as the sky are in it
        bool sparse;              // what only the bloom reads is worked out only where it does (MarkUnread)
        int sky;                  // skyInfo.skyFlags, which are others while some of the sky is drawn
    };
    void StandAll();
    void Render_Xbox();
    void RenderPasses(const Walk &walk);
    void RenderInPasses(bool less);
    void RenderWhole(const Walk &walk);
    void RenderCovered();
    void RenderSolidDecals(const Walk &walk);
    void RenderWholeSky(const Walk &walk);
    void RenderSorted(const Walk &walk);
    void EndPicture();
    void Render_PC_FP();
    void Render_PC_PP();
    void RenderTraceLines();
    CBoundObject *CreateBound(ZeroObject *pObject, const bool bShadow, CBoundObject *pLink);
    ZeroObject *FindByNameStrStrRec(const char *, ZeroObject *);
    ZeroObject *FindByNameRec(const char *, ZeroObject *);
    ZeroObject *FindByCRCRec(CRC, ZeroObject *);
    bool SetupSceneHouses(ZeroObject *);
    void PrepareBoundList(ZeroList<CBoundObject *> *pList);
    void RenderBoundList(ZeroList<CBoundObject *> *pList);
    int64_t CullBoundList(ZeroList<CBoundObject *> *pList);
    int64_t ForceBoundList(ZeroList<CBoundObject *> *pList, bool bCulled);
    CBoundObject *GetBoundByObject(ZeroObject *pObject);
    LitObject *FindLitObject(ZeroObject *pObject);
    bool ScanForShadowVolumes(LitObject &LitObj, ZeroObject *pObj, CBoundObject *pOwnerBound);
    void UpdateLights(float dt);
    void UpdateObjects(float dt);
    bool IsSoftwareOcclusionCulling() const;
    void SoftwareOcclusionCulling();
    void FindTurns(uint32_t nPiece, int nCore);
    void SubmitObjects();
    bool MirrorsScene();
    void SubmitReflectObjects();
    void RenderShadowQuad();
    void RenderFogQuad();
    void ClearAlpha();
    CSceneManager &operator=(const CSceneManager &) = default;

    bool _bShowCharacters;
    bool _bHideWorld;
    bool _bShowAllLods;
    bool _bShowTopLods;
    bool _bPostLoadState;
    ZeroObject *_pGraphRoot;
    ZeroList<CDelayedRelease> _delayedReleaseList;
    ZeroDynArray<toccluder,256> _kSoftOccArray;
    toccludersort *_pSoftOccSort;
    int _lBoundID;
    ZeroRenderDescriptor *_pStaticOccluders;
    ZeroList<COccluderObject *> _kDynamicOccluders;
    ZeroList<CBoundObject *> _kBounds;
    // Of the port: the same in a row, until one comes or goes. The way through the list waits for memory twice for each
    struct BoundRow {
        ZeroObject *judged;  // a shadow's is what throws it
        ZeroObject *marked;
        bool shadow;
    };
    std::vector<BoundRow> _BoundRows;
    bool _bBoundsChanged = true;
    int _nPixelThreshold;
    bool _bSoftwareCulling;
    bool _bHardwareCulling;
    bool _bFlashOccluders;
    bool _bShowSpheres;
    bool _bRenderOccluders;
    bool _bRenderBounds;
    bool _bCullObjects;
    bool _bUpdateCulling;
    ZeroList<CSceneLight *> _kLights;
    ZeroPointLight _BrightSunLight;
    ZeroPointLight _DarkSunLight;
    ZeroPointLight _BrightSun2Light;
    ZeroPointLight _DarkSun2Light;
    LitObject *_lpObjects;
    unsigned int _dwNumObjects;
    bool _bSomeRemoved = false;  // since the last Update
    LitObject **_lplpDynamicObjects;
    unsigned int _dwNumDynamicObjects;
    unsigned int _dwDynamicArraySize;
    LitObject **_lplpDisplayList;
    std::vector<LitObject *> _Leaving;  // of the port: seen in the last step, not in this one
    // Of the port: those of the display list who have something to do for the picture, in its order
    enum TTurn : uint8_t {
        TURN_NONE,
        TURN_SHADOWS,  // nothing but its shadows can be seen
        TURN_CHANGES,  // nor it itself, but drawing changes something in it
        TURN_SEEN,
    };
    struct Turn {
        LitObject *lit;
        ZeroObject *object;
        TTurn turn;
    };
    std::vector<Turn> _Turns;  // each piece has its own from its first object's number on
    // So many of the display list as are asked for at once (occlusion::MOST_ASKED)
    struct TurnPiece {
        int count;              // of its turns
        uint32_t fresh;         // whose centre isn't kept, a bit for each of the piece
        const LitObject *last;  // that the game doesn't hide
    };
    std::vector<TurnPiece> _TurnPieces;
    std::vector<LitObject *> _Walls;  // those in the picture that may hide something (LitObject::_bWalls)
    bool _bSettled = false;  // drawing none of them hides or shows another one (FLAG_HIDDEN_CHANGED)
    // The light on all that stands in the sun (LIT_BRIGHT)
    struct Bright {
        ZeroColorValue color;
        ZeroVector3 dir;
    };
    Bright _Bright{};
    unsigned int _dwNumDisplayListObjects;
    CLightTree *_pLightTree;
    unsigned short _iDefaultLighting;
    ZeroColor _OccColor;
    struct PrevCamera {
        ZeroMatrix _Mtx[2];
        float _View[2][4];
        int _Frame;
        bool _bNone = true;  // nothing in _Mtx yet
    };
    PrevCamera _PrevCamera[local_players::kMax];
    static int s_lWaitTime;
    static int s_nBoundsIgnored;
    static int s_nBoundsFrustrumCulled;
    static int s_nBoundsSoftwareCulled;
    static int s_nBoundsHardwareCulled;
    static int s_nBoundsRendered;
    static int s_nBoundsTotal;
    static uint32_t _DebugFlags;
    // The port's switches (runtime/settings). They only leave out drawing: what is culled stays the same
    struct Details {
        bool shadows = true, bloom = true, specular = true;
        bool operator==(const Details &) const = default;
    };
    static Details _Details;
    int _nFigureMask = -1;  // the bits of the stencil that aren't 0 where a figure is
    bool _bGlow = false;          // something in the picture shines into the bloom (RenderWholeSky)
    Walk _SecondWalk;             // of the second thread, while there is one
    bool _bAllStand = false;      // StandAll was there for this level
    uint32_t _nWithout = 0;       // pictures of this level before that
    std::vector<ZeroBucket::BucketKey> _DrawThemselves;  // what does so among what is sorted by its distance, for RenderSorted
};

int OccluderCompare(const void *pArg1, const void *pArg2);

extern bool g_bOcclusionFirstFrame;
extern float g_fZBias;
extern float g_fZSlope;
extern bool bRenderAnimLights;

}  // namespace fswth
