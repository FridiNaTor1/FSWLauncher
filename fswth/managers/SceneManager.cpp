#include "fswth/managers/SceneManager.h"

#include <algorithm>
#include <bit>
#include <cfloat>
#include <chrono>
#include <cmath>
#include <cstring>
#include <initializer_list>
#include <iterator>
#include <optional>
#include <typeinfo>
#include <utility>
#include <vector>

#include "engine/once.h"
#include "engine/platform/heap_use.h"
#include "engine/platform/log.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/effects/CDeadGuy.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/CScreenBloom.h"
#include "fswth/effects/CVoxel.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/graphic/graphicxb/XBKnownDraws.h"
#include "fswth/libraries/graphic/graphicxb/XBMaterials.h"
#include "fswth/libraries/graphic/graphicxb/XBShaderFactory.h"
#include "fswth/libraries/graphic/graphicxb/XBSurface.h"
#include "fswth/libraries/graphic/graphicxb/XBTwoLists.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/graphic/graphicxb/XBVoxelManager.h"
#include "fswth/libraries/graphic/graphicxb/XBWaterManager.h"
#include "fswth/libraries/graphic/graphicxb/shaders/zero_modes.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMesh.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroPaletteMesh.h"
#include "fswth/libraries/zero/ZeroSkinMesh.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CVoxelManager.h"
#include "fswth/managers/Sides.h"
#include "fswth/managers/StandingScene.h"
#include "fswth/managers/occlusion.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/CLODObject.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/objects/voxel/CVoxelObject.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/renderer/DrawInterfaces.h"
#include "fswth/renderer/LightTree.h"
#include "fswth/runtime/ahead.h"
#include "fswth/runtime/picture.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/unported.h"
#include "fswth/sky/SkyDome.h"
#include "fswth/sky/SkyFlat.h"
#include "fswth/sky/SkyHorizon.h"
#include "fswth/sky/SkyInfo.h"
#include "fswth/ui/video/VideoManager.h"

namespace fswth {

bool g_bOcclusionFirstFrame = true;
float g_fZBias = -1e-05f;
uint32_t CSceneManager::_DebugFlags = 65535;
CSceneManager::Details CSceneManager::_Details;
static XBCustomMaterial *s_pFogQuadMtl;
static XBCustomMaterial *s_pShadowQuadMtl;
static XBCustomMaterial *s_pClearAlphaMtl;
float g_fZSlope;
bool bRenderAnimLights;
ZeroRenderDescriptor *CBoundObject::s_pDesc;
ZeroRenderDescriptor *CBoundObject::s_pShadowDesc;
ZeroMaterial *CBoundObject::s_pMtl;
ZeroMaterial *CBoundObject::s_pShadowMtl;
int CSceneManager::s_lWaitTime;
int CSceneManager::s_nBoundsIgnored;
int CSceneManager::s_nBoundsFrustrumCulled;
int CSceneManager::s_nBoundsSoftwareCulled;
int CSceneManager::s_nBoundsHardwareCulled;
int CSceneManager::s_nBoundsRendered;
int CSceneManager::s_nBoundsTotal;

// LitObject::_Flags; the names are the port's
enum LitFlags : uint32_t {
    LIT_BOUND = 2,          // has a CBoundObject that culls it
    LIT_DYNAMIC = 4,        // moves, so its light is found again each frame
    LIT_NO_CULLING = 0x10,  // somebody else does that
    LIT_ALWAYS_BRIGHT = 0x20,
    LIT_NOT_LAZY = 0x40,  // the bound is tested in each frame
    LIT_VISIBLE = 0x100,
    LIT_IN_SHADOW = 0x200,
    LIT_REMOVED = 0x400,
    LIT_ONLY_SHADOW = 0x800,
    LIT_HIDDEN = 0x1000,    // behind walls in this picture, or beside it
    LIT_BRIGHT = 0x2000,    // _SunLight and _SunDir are those of CSceneManager::_Bright
    // What kind of object it is, once somebody has asked
    LIT_KIND = 0x4000,
    LIT_PLAIN = 0x8000,     // it changes nothing in itself when it is drawn
    LIT_BONES = 0x10000,    // they move it: its limbs, and what it holds, reach out of its box
    LIT_FADES = 0x20000,    // a CLODObject
    LIT_BEYOND = 0x40000,   // a part of it lies beyond its box
    LIT_POSED_LATE = CSceneManager::POSED_LATE,
};

static constexpr uint32_t MAX_OBJECTS = 0x2000, MAX_DYNAMIC = 0x1000;
static constexpr float s__boundThresh = 50.0f;
static constexpr uint32_t CULLED = ZeroObject::FLAG_GPU_CULLED | ZeroObject::FLAG_LOD_CULLED;

// Hundreds of objects lie far apart: what culling reads of those to come is on its way from memory while one is worked out
static void FetchPlace(const ZeroObject &object) {
    __builtin_prefetch(&object._Flags);
    __builtin_prefetch(&object._Centre);
}

// The parts of a table and of a crate that can break do in some levels: the box of the whole stands half a metre over and beside
// them. What the original asks for, the ball around it, is large enough for that
static bool LiesBeyond(const ZeroObject &Root, const ZeroObject &Part) {
    static constexpr float ROOM = 0.1f;
    const ZeroVector4 &half = Part._LocalMtx.size, &room = Root._LocalMtx.size;
    if (&Part != &Root && half.w > 0.0f) {
        const ZeroMatrix &from = Part._WorldMtx, &to = Root._WorldMtx;
        const ZeroVector3 way = to.UntransformVector(Part.GetSpherePosition()) - Root._LocalMtx.offset;
        const auto reach = [&](const ZeroVector3 &axis, float at, float size) {
            return Zero_abs(at) + Zero_abs(axis.Dot(from.front___)) * half.x + Zero_abs(axis.Dot(from.up___)) * half.y +
                    Zero_abs(axis.Dot(from.right___)) * half.z > size + ROOM;
        };
        if (reach(to.front___, way.x, room.x) || reach(to.up___, way.y, room.y) || reach(to.right___, way.z, room.z))
            return true;
    }
    for (const ZeroObject *child = Part.GetChild(); child; child = child->GetSibling())
        if (!(child->_Flags & ZeroObject::FLAG_SKIPPED) && LiesBeyond(Root, *child))
            return true;
    return false;
}

static bool HasBones(const ZeroObject &object) {
    const CRC mesh = object._pMesh ? object._pMesh->GetTypeID() : CRC();
    if (mesh == ZeroPaletteMesh::rtti.typeId || mesh == ZeroSkinMesh::rtti.typeId)
        return true;
    for (const ZeroObject *child = object.GetChild(); child; child = child->GetSibling())
        if (HasBones(*child))
            return true;
    return false;
}

static uint32_t GetKind(LitObject &lit) {
    if (!(lit._Flags & LIT_KIND)) {
        if (lit._Flags & LIT_POSED_LATE)
            lit._pObject->ShowPose();  // for LiesBeyond, and it may not be in the picture
        const std::type_info &type = typeid(*lit._pObject);
        const bool bPlain = type == typeid(ZeroObject) || type == typeid(CGameObject) || type == typeid(CLODObject) || type == typeid(CProp) ||
                type == typeid(CAnimProp) || type == typeid(CVehicle) || type == typeid(CVoxelObject);
        lit._Flags |= LIT_KIND | (bPlain ? LIT_PLAIN : 0u) | (lit._pObject->IsTypeID(CHuman::rtti.typeId) || HasBones(*lit._pObject) ? LIT_BONES : 0u) |
                (lit._pObject->IsTypeID(CLODObject::rtti.typeId) ? LIT_FADES : 0u) | (LiesBeyond(*lit._pObject, *lit._pObject) ? LIT_BEYOND : 0u);
    }
    return lit._Flags;
}
static constexpr uint32_t AHEAD = 4;

CSceneLight::CSceneLight(const ZeroColorValue &kColor, ZeroObject *pParent, const ZeroVector3 &kPos, float fRadius,
        float fDecayTime)
    : _kPos(kPos), _pParent(pParent), _fAge(fDecayTime), _fTime(0.0f), _fRadius(fRadius), _lRefCount(1), _bDirtyPos(1),
      _bDirtyRadius(1), _bAffectDynamic(1), _bAffectStatic(1), _bPersistent(0), _eAnimType(0),
      _akColors{kColor, ZeroColorValue(0.0f, 0.0f, 0.0f, 1.0f)} {
    if (pParent)
        pParent->AddRef();
    _Color = kColor;
    _Pos.Set(0.0f, 0.0f, 0.0f, 0.0f);
    Update(0.0f);
}

CSceneLight::~CSceneLight() {
    if (_pParent)
        _pParent->Release();
}

void CSceneLight::AnimBroken() {
    _Color = _akColors[CRandomManager::Get().GetEffectsRand().GetRandFloat() > 0.97f ? 1 : 0];
}

void CSceneLight::AnimFire() {
    const float random = CRandomManager::Get().GetEffectsRand().GetRandFloat();
    const float slow = (random * (std::sin(_fTime * 4.712394f) + 1.0f) * 0.2f + 0.5f) * _fTime;
    const float f = std::sin(_fTime * 23.56197f) * 0.07f + std::cos(slow + slow) * 0.4f + 0.53f;
    _Color = _akColors[0] * (1.0f - f) + _akColors[1] * f;
}

void CSceneLight::SetPosition(const ZeroVector3 pos) {
    _kPos.x = pos.x;
    _kPos.y = pos.y;
    _kPos.z = pos.z;
}

// False: it has burnt out and only the scene still knows it
bool CSceneLight::Update(float fDelta) {
    if (_pParent) {
        const ZeroVector3 pos = _pParent->_WorldMtx.TransformVector(_kPos);
        _Pos.Set(pos.x, pos.y, pos.z, _Pos.w);
    } else if (_bDirtyPos) {
        _Pos.Set(_kPos.x, _kPos.y, _kPos.z, _Pos.w);
        _bDirtyPos = 0;
    }
    if (_fAge > 0.0f) {
        const float age = _fTime / _fAge;
        _Pos.w = std::max((1.0f - age * age) * _fRadius, 0.01f);
    } else if (_bDirtyRadius) {
        _Pos.w = _fRadius;
        _bDirtyRadius = 0;
    }
    _fTime += fDelta;
    if (_eAnimType == 2)
        AnimFire();
    else if (_eAnimType == 3)
        AnimBroken();
    if (_fAge > 0.0f ? _fTime < _fAge : _bPersistent != 0)
        return true;
    return _lRefCount > 1;
}

COccluderObject::COccluderObject(ZeroObject *pObject) : _pObject(pObject) {
    pObject->SetHidden(true);
    pObject->AddRef();
}

COccluderObject::~COccluderObject() {
    _pObject->Release();
    _pObject = nullptr;
}

// Releases the materials and vertex formats of the occlusion boxes, which are never made: see CSceneManager's constructor
void CBoundObject::Cleanup() {}

CBoundObject::~CBoundObject() {
    if (_pLinkedBound)
        _pLinkedBound->_pLinkedBound = nullptr;
    if (_pObject)
        _pObject->Release();
    _pObject = nullptr;
}

void CBoundObject::Create(ZeroObject *pObject, const int ID, const bool bShadow, CBoundObject *pLink) {
    _bSkip = _bDelete = _bCameraInside = _bForceVisible = 0;
    _bNew = _bDirty = _bLazyCulling = 1;
    _bShadow = bShadow;
    _nRenderedFrames = 0;
    _nPixels = 0;
    _lID = static_cast<unsigned short>(ID);
    _pObject = pObject;
    if (pObject)
        pObject->AddRef();
    _pLinkedBound = pLink;
    if (pLink)
        pLink->_pLinkedBound = this;
}

// The original draws the box of every object with an occlusion query, in the scene's depth, and uses the answer in the
// next frame, whose picture it therefore draws from the camera of the frame before. This draws from the present camera
// and culls by the view volume alone (_bHardwareCulling is off, a state the original has too): nothing is late, and no
// box is missing when the camera turns. Occluders and boxes are not needed then.
CSceneManager::CSceneManager()
    : _bShowCharacters(false), _bHideWorld(false), _bShowAllLods(false), _bShowTopLods(false), _bPostLoadState(false),
      _pGraphRoot(nullptr), _pSoftOccSort(nullptr), _lBoundID(1), _pStaticOccluders(nullptr), _nPixelThreshold(10),
      _bSoftwareCulling(false), _bHardwareCulling(false), _bFlashOccluders(false), _bShowSpheres(false),
      _bRenderOccluders(true), _bRenderBounds(true), _bCullObjects(true), _bUpdateCulling(true), _lpObjects(nullptr),
      _dwNumObjects(0), _lplpDynamicObjects(nullptr), _dwNumDynamicObjects(0), _dwDynamicArraySize(MAX_DYNAMIC),
      _lplpDisplayList(nullptr), _dwNumDisplayListObjects(0), _pLightTree(nullptr), _iDefaultLighting(0),
      _OccColor(0xff000000u) {
    for (PrevCamera &prev : _PrevCamera) {
        prev._Frame = 0;
        for (int i = 0; i < 2; i++) {
            prev._Mtx[i] = GetIdentityMatrix();
            for (float &f : prev._View[i])
                f = 1.0f;
        }
    }
}

CSceneManager &CSceneManager::Get() {
    return fsw::Once([]() -> auto & {
        static CSceneManager Manager;
        return Manager;
    });
}

bool CSceneManager::SetWorldRoot(ZeroObject *pRoot) {
    _pGraphRoot = pRoot;
    pRoot->AddRef();
    return true;
}

// 1 lamp, 2 fire, 3 broken lamp. A light of a prop hangs on its "light" node and moves with it.
CSceneLight *CSceneManager::CreateAnimLight(CRC crcProp, int nAnimType, const ZeroColorValue &kColor0,
        const ZeroColorValue &kColor1, const ZeroVector3 &kPosition, float fRadius, float fDecayTime) {
    CAnimProp *prop = crcProp.crc ? CPropManager::Get().FindAnimProp(crcProp) : nullptr;
    CSceneLight *light = CreateLight(kColor0, nullptr, kPosition, fRadius, fDecayTime);
    light->_bAffectDynamic = light->_bAffectStatic = 1;
    light->SetColors(kColor0, kColor1);
    light->_eAnimType = nAnimType;
    if (prop)
        if (ZeroObject *node = prop->FindObjectByCRC(CRC(0xe2cf402au))) {
            light->SetParent(node);
            light->SetPosition(node->_WorldMtx.UntransformVector(kPosition));
            prop->_bAmbient = 0;
        }
    light->_bPersistent = 1;
    return light;
}

CSceneLight *CSceneManager::CreateDynamicLight(const ZeroColorValue &kColor, const ZeroVector3 &kPosition,
        float fRadius, float fDecayTime) {
    return CreateDynamicLight(kColor, nullptr, kPosition, fRadius, fDecayTime);
}

CSceneLight *CSceneManager::CreateDynamicLight(const ZeroColorValue &kColor, ZeroObject *pParent,
        const ZeroVector3 &kPosition, float fRadius, float fDecayTime) {
    CSceneLight *light = CreateLight(kColor, pParent, kPosition, fRadius, fDecayTime);
    light->_bAffectDynamic = light->_bAffectStatic = 1;
    return light;
}

// The light of the level's own lamps is in its lightmaps: only what moves gets it
CSceneLight *CSceneManager::CreateStaticLight(const ZeroColorValue &kColor, const ZeroVector3 &kPosition,
        float fRadius) {
    CSceneLight *light = CreateLight(kColor, nullptr, kPosition, fRadius, -1.0f);
    light->_bAffectDynamic = light->_bPersistent = 1;
    light->_bAffectStatic = 0;
    return light;
}

CSceneLight *CSceneManager::CreateLight(const ZeroColorValue &kColor, ZeroObject *pParent,
        const ZeroVector3 &kPosition, float fRadius, float fDecayTime) {
    auto *light = new CSceneLight(kColor, pParent, kPosition, fRadius, fDecayTime);
    _kLights.Append(light);
    return light;
}

static void SetSunLight(ZeroPointLight &light, const ZeroVector3 &dir, const ZeroColorValue &color) {
    light._Pos.Set(dir.x * -500.0f, dir.y * -500.0f, dir.z * -500.0f, 1e6f);
    light._Color = color;
}

bool CSceneManager::CreateLight(const ZeroLightDescriptor &desc) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const ZeroColorValue &c = desc.diffuse;
    switch (desc.type) {
    case PointLight: CreateStaticLight(c, desc.direction, desc.range)->AddRef(); break;
    case DirectionalLight: {
        ZeroVector3 dir = desc.direction;
        dir.Normalize();
        SetSunLight(_BrightSunLight, dir, ZeroColorValue(c.r * 0.7f, c.g * 0.7f, c.b * 0.7f, 1.0f));
        SetSunLight(_DarkSunLight, dir, ZeroColorValue(0.0f, 0.0f, 0.0f, video._shadowScale));
        video.SetSun(_BrightSunLight._Color, dir);
        ZeroPointLight *lights[4] = {&_BrightSunLight, nullptr, nullptr, nullptr};
        video.SetDefaultLighting(lights);
        break;
    }
    case DirectionalLight2: {
        const auto black = [](float f) { return static_cast<int>(f * 255.0f) == 0; };
        if (black(c.r) && black(c.g) && black(c.b) && black(c.a))
            break;
        ZeroVector3 dir = desc.direction;
        dir.Normalize();
        const ZeroColorValue color(c.r, c.g, c.b, 0.05f);
        _BrightSun2Light._Color = _DarkSun2Light._Color = color;
        video.SetSun2(color, dir);
        video._EnableGfx[GFX_ENABLE_SUN2] = true;
        break;
    }
    case AmbientLight: video.SetAmbient(ZeroColorValue(desc.ambient.r, desc.ambient.g, desc.ambient.b, 0.0f)); break;
    default: break;
    }
    return true;
}

ZeroObject *CSceneManager::FindByFlags(uint32_t flags, ZeroObject *pCur) {
    if ((pCur->_Flags & flags) == flags)
        return pCur;
    for (ZeroObject *obj = pCur->GetChild(); obj; obj = obj->GetSibling())
        if (ZeroObject *found = FindByFlags(flags, obj))
            return found;
    return nullptr;
}

ZeroObject *CSceneManager::FindByPadding1(CRC crc, ZeroObject *pCur) {
    if (static_cast<uint32_t>(pCur->_Padding1) == crc.crc)
        return pCur;
    for (ZeroObject *obj = pCur->GetChild(); obj; obj = obj->GetSibling())
        if (ZeroObject *found = FindByPadding1(crc, obj))
            return found;
    return nullptr;
}

ZeroObject *CSceneManager::FindByCRC(CRC crc, ZeroObject *pCur) {
    if (pCur)
        return FindByCRCRec(crc, pCur);
    for (uint32_t i = 0; i < _dwNumObjects; i++)
        if (ZeroObject *found = FindByCRCRec(crc, _lpObjects[i]._pObject))
            return found;
    return nullptr;
}

ZeroObject *CSceneManager::FindByCRCRec(CRC crc, ZeroObject *pCur) {
    if (pCur->id == crc)
        return pCur;
    for (ZeroObject *obj = pCur->GetChild(); obj; obj = obj->GetSibling())
        if (ZeroObject *found = FindByCRCRec(crc, obj))
            return found;
    return nullptr;
}

static ZeroRenderState s_ShadowQuadStates[] = {ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILENABLE, 1), ZeroRenderState(ZERO_RENDERSTATE_STENCILFUNC, 0x205),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILREF, 0), ZeroRenderState(ZERO_RENDERSTATE_STENCILPASS, 0),
        ZeroRenderState(ZERO_RENDERSTATE_STENCILFAIL, 0), ZeroRenderState(ZERO_RENDERSTATE_STENCILZFAIL, 0),
        ZeroRenderState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0x10101),
        ZeroRenderState(ZERO_RENDERSTATE_MULTISAMPLEMODE, 2), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroRenderState s_FogQuadStates[] = {ZeroRenderState(ZERO_RENDERSTATE_CULLMODE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_ZWRITEENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_ZENABLE, 0),
        ZeroRenderState(ZERO_RENDERSTATE_FOGENABLE, 0), ZeroRenderState(ZERO_RENDERSTATE_END, 0)};
static ZeroTextureStage s_FogQuadTexStates[] = {ZeroTextureStage(ZERO_TEXTURESTAGE_ALPHAKILL, 4),
        ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSU, 3), ZeroTextureStage(ZERO_TEXTURESTAGE_ADDRESSV, 3),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MINFILTER, 1), ZeroTextureStage(ZERO_TEXTURESTAGE_MAGFILTER, 1),
        ZeroTextureStage(ZERO_TEXTURESTAGE_MIPFILTER, 0), ZeroTextureStage(ZERO_TEXTURESTAGE_END, 0)};

void CSceneManager::Setup() {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    ZeroVector3 dir(353.59457f, -462.48938f, 336.75916f);
    dir.Normalize();
    SetSunLight(_BrightSunLight, dir, ZeroColorValue(0.447454f, 0.4506f, 0.403287f, 1.0f));
    SetSunLight(_DarkSunLight, dir, ZeroColorValue(0.0f, 0.0f, 0.0f, 1.0f));
    video.SetAmbient(ZeroColorValue(0.09864f, 0.09864f, 0.09864f, 0.0f));
    video.SetSun(_BrightSunLight._Color, dir);
    _BrightSun2Light._Color.Set(0.0f, 0.0f, 0.0f, 1.0f);
    _BrightSun2Light._Pos.Set(0.0f, 0.0f, 0.0f, 1e6f);
    _DarkSun2Light = _BrightSun2Light;
    ZeroPointLight *lights[4] = {&_BrightSunLight, nullptr, nullptr, nullptr};
    video.SetDefaultLighting(lights);
    _DebugFlags = 0xffff;
    delete[] _lplpDynamicObjects;
    delete[] _lplpDisplayList;
    delete[] _lpObjects;
    _lplpDynamicObjects = new LitObject *[MAX_DYNAMIC];
    _lplpDisplayList = new LitObject *[MAX_OBJECTS];
    _lpObjects = new LitObject[MAX_OBJECTS]();
    _dwNumDynamicObjects = _dwNumDisplayListObjects = _dwNumObjects = 0;
    if (!s_pShadowQuadMtl) {
        s_pShadowQuadMtl = static_cast<XBCustomMaterial *>(
                video.CreateCustomMaterial(s_ShadowQuadStates, nullptr, nullptr, nullptr, nullptr));
        s_pShadowQuadMtl->AttachShader(VSH_SHADOWQUAD_SUN2, PSH_SHADOWQUAD_SUN2);
        ZeroSurface *none[4] = {};
        s_pShadowQuadMtl->SetTexGroup(ZeroTexGroup::Create(none, 0));
    }
    if (!s_pFogQuadMtl) {
        s_pFogQuadMtl = static_cast<XBCustomMaterial *>(
                video.CreateCustomMaterial(s_FogQuadStates, s_FogQuadTexStates, nullptr, nullptr, nullptr));
        s_pFogQuadMtl->SetTexGroup(XBVideo::GetVideo()->GetTexGroup(XBVIDEO_TEX_BACKBUFFER));
        s_pFogQuadMtl->AttachShader(VSH2D_T1, &PSH_FogQuad, 0);
    }
}

// What the picture begins with: the fog, and in the alpha nothing. In one pass the alpha 1 means that nothing is there yet
// (RenderWholeSky).
ZeroColor CSceneManager::GetClearColor() const {
    return ZeroColor((skyInfo.fogColor & 0xffffff) | (picture::g_Options.onePass ? 0xff000000 : 0));
}

void CSceneManager::ResetObjectCounts() {
    _dwNumDisplayListObjects = 0;
    _dwNumDynamicObjects = 0;
    _bSettled = true;
    _Walls.clear();
}

void CSceneManager::Update(float dt) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    video.SubmitLighting(video._pDefaultLights);
    // What was removed: the last one takes its place
    const bool bSomeRemoved = std::exchange(_bSomeRemoved, false);
    for (uint32_t i = 0; bSomeRemoved && i < _dwNumObjects;) {
        LitObject &lit = _lpObjects[i];
        if (!(lit._Flags & LIT_REMOVED)) {
            i++;
            continue;
        }
        ZeroObject *object = lit._pObject;
        LitObject &last = _lpObjects[--_dwNumObjects];
        lit._Standing.reset();
        lit._Mirrored.reset();
        if (&lit != &last)
            lit = std::move(last);
        last._pObject = nullptr;
        last._Shadows.Reset();
        object->Release();
    }
    CDeadGuy::UpdateAll(dt);
}

// Which point lights reach what: each lit part of the level (by the light tree) and each moving object gets a group of
// at most four besides the sun
void CSceneManager::UpdateLights(float dt) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    ZeroPointLight *none[4] = {};
    video.SetDefaultLighting(none);
    video._CurrLighting = 0x201;
    video._nLighting = 2;
    video.SubmitLighting(video._pDefaultLights);
    CLightTree::ClearSegments();
    // A new group with the sun of its own
    const auto open = [&](const ZeroColorValue &sun) {
        video.SubmitLighting(none);
        ZeroLighting &lighting = video._Lighting[video._nLighting];
        lighting._SunColor = sun;
        lighting._nLights = 0;
        return video._nLighting;
    };
    const auto add = [&](unsigned short group, ZeroPointLight *light) {
        ZeroLighting &lighting = video._Lighting[group];
        if (lighting._nLights != 4)
            lighting._pLights[lighting._nLights++] = light;
    };
    for (uint32_t i = 0; i < _dwNumDynamicObjects; i++) {
        LitObject &lit = *_lplpDynamicObjects[i];
        if (lit._nLighting == 3)
            lit._nLighting = open(lit._SunLight._Color);
    }
    struct Place {
        ZeroVector4 centre;
        LitObject *lit;
    };
    static std::vector<Place> s_Places;
    bool bPlaces = false;
    for (auto *node = _kLights.first; node;) {
        CSceneLight *light = node->info;
        auto *next = node->next;
        if (!local_players::Current() && !light->Update(dt)) {
            _kLights.Remove(node);
            light->Release();
            node = next;
            continue;
        }
        node = next;
        const float radius = light->_Pos.w;
        if (radius <= 0.1f)
            continue;
        const ZeroVector3 pos(light->_Pos.x, light->_Pos.y, light->_Pos.z);
        ZeroMatrix world = GetIdentityMatrix(), view;
        world.posit___.Set(pos.x, pos.y, pos.z, 1.0f);
        const ZeroSphere sphere(world, ZeroVector4(radius, radius, radius, std::sqrt(radius * radius * 3.0f)));
        MatrixMultiply(view, world, video._mViewMatrix);
        const bool culled = sphere.VisibilityTestLow(video._pCamera, view) == -1;
        if (light->_bAffectStatic && !culled && _pLightTree) {
            CLightSegment *segments[0x200];
            int count = 0;
            _pLightTree->CollectSphere(segments, static_cast<int>(std::size(segments)), &count, pos, radius);
            for (int i = 0; i < count; i++) {
                ZeroRenderDescriptor &desc = *segments[i]->_pPrimitive;
                if (desc.lightIndex < 2) {
                    if (video._nLighting >= 0x1ff)
                        continue;
                    desc.lightIndex = open(video._SunColor);
                    StandingScene::Get().SetLamp(desc);
                }
                add(static_cast<unsigned short>(desc.lightIndex), light);
            }
        }
        if (!light->_bAffectDynamic)
            continue;
        // There are twenty lights and more, and hundreds of these: their places in a row
        if (!bPlaces) {
            bPlaces = true;
            s_Places.clear();
            for (uint32_t i = 0; i < _dwNumDynamicObjects; i++) {
                if (i + AHEAD < _dwNumDynamicObjects)
                    FetchPlace(*_lplpDynamicObjects[i + AHEAD]->_pObject);
                ZeroObject &object = *_lplpDynamicObjects[i]->_pObject;
                if (!(object._Flags & (CULLED | ZeroObject::FLAG_HIDDEN)))
                    s_Places.push_back({object.GetCentre(), _lplpDynamicObjects[i]});
            }
        }
        for (const Place &place : s_Places) {
            const ZeroVector3 way(place.centre.x - pos.x, place.centre.y - pos.y, place.centre.z - pos.z);
            const float reach = place.centre.w + radius;
            if (way.Dot(way) > reach * reach || video._nLighting >= 0x1ff)
                continue;
            LitObject &lit = *place.lit;
            if (lit._nLighting < 2)
                lit._nLighting = open(lit._SunLight._Color);
            add(lit._nLighting, light);
        }
    }
    CSkyDomeEnvironment::Get().updateLights();
}

void CSceneManager::RemoveObjects() {
    for (uint32_t i = 0; i < _dwNumObjects; i++) {
        _lpObjects[i]._pObject->Release();
        _lpObjects[i]._pObject = nullptr;
        _lpObjects[i]._Shadows.Reset();
        _lpObjects[i]._Standing.reset();
        _lpObjects[i]._Mirrored.reset();
    }
    _dwNumObjects = _dwNumDisplayListObjects = _dwNumDynamicObjects = 0;
}

static ZeroColorValue Mix(const ZeroColorValue &from, const ZeroColorValue &to, float f) {
    return from * (1.0f - f) + to * f;
}

// The objects to draw, and the sun on each one that moves: a ray towards the sun tells whether a building's shadow is
// on it, and the change takes about a second
void CSceneManager::UpdateObjects(float dt) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const bool multiplayer = CNetState::Get().IsMultiplayer();
    const ZeroColorValue &sun = video._SunColor, &bright = _BrightSunLight._Color;
    const bool split = split_screen::IsActive();
    const auto window = static_cast<uint8_t>(1 << local_players::Current());
    if (const Bright now{bright, video._SunDir}; std::memcmp(&now, &_Bright, sizeof now) != 0) {
        _Bright = now;
        for (uint32_t i = 0; i < _dwNumObjects; i++)
            _lpObjects[i]._Flags &= ~LIT_BRIGHT;
    }
    for (uint32_t i = 0; i < _dwNumObjects; i++) {
        if (i + 2 * AHEAD < _dwNumObjects) {
            __builtin_prefetch(&_lpObjects[i + 2 * AHEAD]);
            __builtin_prefetch(&_lpObjects[i + AHEAD]._pObject->_Flags);
        }
        LitObject &lit = _lpObjects[i];
        ZeroObject &object = *lit._pObject;
        uint32_t before = lit._Flags;
        if (split)
            before = (before & ~LIT_VISIBLE) | (lit._SeenBefore & window ? uint32_t{LIT_VISIBLE} : 0u);
        lit._Flags &= ~(LIT_VISIBLE | LIT_ONLY_SHADOW | LIT_HIDDEN);
        if (object._Flags & ZeroObject::FLAG_HIDDEN)
            continue;
        if (!(before & (LIT_NO_CULLING | LIT_BOUND))) {
            ZeroMatrix world = object._WorldMtx;
            const ZeroVector3 center = object.GetSpherePosition();
            world.posit___.Set(center.x, center.y, center.z, world.posit___.w);
            object.SetGPUCulled(object._LocalMtx.VisibilityTest(video._pCamera, world) < 0);
        }
        if (!(object._Flags & CULLED)) {
            lit._Flags |= LIT_VISIBLE;
            lit._Seen |= window;
        } else if (IsShadowsVisible(lit)) {
            lit._Flags |= LIT_ONLY_SHADOW;
        }
        // Just gone from the picture, but not from those on the way to it
        if ((before & LIT_VISIBLE) && fsw::gpu::Get().Following() &&
                (object._Flags & ZeroObject::FLAGS_INVISIBLE) == ZeroObject::FLAG_GPU_CULLED) {
            if (lit._Flags & LIT_POSED_LATE)
                object.ShowPose();
            _Leaving.push_back(&lit);
        }
        if (!(lit._Flags & (LIT_VISIBLE | LIT_ONLY_SHADOW)))
            continue;
        if (lit._Flags & LIT_POSED_LATE)
            object.ShowPose();
        _lplpDisplayList[_dwNumDisplayListObjects++] = &lit;
        if (lit._bWalls && !(object._Flags & ZeroObject::FLAGS_INVISIBLE))
            _Walls.push_back(&lit);
        // (what isn't seen itself isn't drawn, so it keeps the mark: a man who is still to come)
        _bSettled &= (object._Flags & (ZeroObject::FLAG_HIDDEN_CHANGED | ZeroObject::FLAGS_INVISIBLE)) != ZeroObject::FLAG_HIDDEN_CHANGED ||
                     object.parent || !object.child;
        const bool dynamic = (lit._Flags & LIT_DYNAMIC) &&
                ((lit._Flags & LIT_VISIBLE) || (multiplayer && lit._Shadows.GetCount()));
        if (!dynamic || (lit._Flags & LIT_ALWAYS_BRIGHT)) {
            if (!(lit._Flags & LIT_BRIGHT)) {
                lit._SunLight._Color = bright;
                lit._SunDir = video._SunDir;
                lit._Flags |= LIT_BRIGHT;
            }
            lit._nLighting = 1;
            if (dynamic) {
                lit._SunLight._Color.a = 1.0f;
                lit._Flags &= ~LIT_BRIGHT;
                _lplpDynamicObjects[_dwNumDynamicObjects++] = &lit;
            }
            continue;
        }
        lit._Flags &= ~LIT_BRIGHT;
        // For the windows after the first one that shows it
        if (split && lit._bSunDone) {
            lit._nLighting = lit._nSun;
            _lplpDynamicObjects[_dwNumDynamicObjects++] = &lit;
            continue;
        }
        const ZeroVector3 pos = object._WorldMtx.posit___;
        const ZeroVector3 moved = lit._OldPos - pos;
        if (moved.Dot(moved) > 0.01f) {
            const ZeroVector3 from(pos.x, pos.y + 1.5f, pos.z);
            const ZeroVector3 to(video._SunDir.x * -40.0f + from.x, video._SunDir.y * -40.0f + from.y,
                    video._SunDir.z * -40.0f + from.z);
            if (CHavokUtils::CastRay(from, to, HK_LAYER_RAYCAST_STATICONLY, 0))
                lit._Flags |= LIT_IN_SHADOW;
            else
                lit._Flags &= ~LIT_IN_SHADOW;
            lit._OldPos = pos;
        }
        const bool shadow = (lit._Flags & LIT_IN_SHADOW) != 0;
        const float scale = shadow ? video._shadowScale : 1.0f;
        const ZeroColorValue color(sun.r * scale, sun.g * scale, sun.b * scale, scale);
        const ZeroVector3 dir = shadow && multiplayer ? ZeroVector3(0.0f, -1.0f, 0.0f) : video._SunDir;
        ZeroColorValue &now = lit._SunLight._Color;
        if (split ? !lit._SeenBefore : !(before & LIT_VISIBLE)) {
            now = color;
            lit._SunDir = dir;
            lit._nLighting = shadow ? 0 : 1;
        } else {
            now = Mix(now, color, dt * 0.8f);
            if (multiplayer) {
                const float f = dt * 0.9f;
                lit._SunDir.Set((dir.x - lit._SunDir.x) * f + lit._SunDir.x,
                        (dir.y - lit._SunDir.y) * f + lit._SunDir.y,
                        (dir.z - lit._SunDir.z) * f + lit._SunDir.z);
            }
            if (shadow && now.r - 0.001f < color.r && now.g - 0.001f < color.g && now.b - 0.001f < color.b) {
                now = color;
                lit._SunDir = dir;
                lit._nLighting = 0;
            } else if (!shadow && now.r + 0.001f > bright.r && now.g + 0.001f > bright.g && now.b + 0.001f > bright.b) {
                now = ZeroColorValue(bright.r, bright.g, bright.b, 1.0f);
                lit._SunDir = video._SunDir;
                lit._nLighting = 1;
            } else {
                lit._nLighting = 3;
            }
        }
        lit._bSunDone = true;
        lit._nSun = lit._nLighting;
        _lplpDynamicObjects[_dwNumDynamicObjects++] = &lit;
    }
}

int OccluderCompare(const void *pArg1, const void *pArg2) {
    return static_cast<int>(static_cast<const toccludersort *>(pArg2)->fArea -
                            static_cast<const toccludersort *>(pArg1)->fArea);
}

// No buildings as occluders: see the constructor
void CSceneManager::SoftwareOcclusionCulling() {}

// Lines from every moving object to the sun, for debugging; nothing calls it
void CSceneManager::RenderTraceLines() {}

bool CSceneManager::RenderOccluders(ZeroCamera *, ZeroVideo *) {
    return true;
}

void CSceneManager::ResetBounds() {
    if (!g_bOcclusionFirstFrame)
        return;
    for (auto *node = _kBounds.first; node; node = node->next)
        if (!node->info->_bDelete) {
            node->info->_bNew = 1;
            node->info->_pObject->_Flags &= ~ZeroObject::FLAG_GPU_CULLED;
        }
}

bool CSceneManager::RenderBounds() {
    if (!_bRenderBounds || !_bUpdateCulling)
        return true;
    s_nBoundsIgnored = s_nBoundsFrustrumCulled = s_nBoundsSoftwareCulled = 0;
    PrepareBoundList(&_kBounds);
    if (g_bOcclusionFirstFrame) {
        ResetBounds();
        g_bOcclusionFirstFrame = false;
    }
    return true;
}

// Was the end of RenderBounds. The console draws with the camera of the step before, the one the occluders' queries were
// made with, and leaves it there: the next step's input and script see that one too, until VisUpdate. Here the picture
// has the newest camera (there are no queries to wait for), and only then the older one takes its place.
void CSceneManager::SetPrevCamera(ZeroCamera &camera) {
    PrevCamera &prev = _PrevCamera[local_players::Current()];
    const auto Store = [&](int i) {
        prev._Mtx[i] = camera._LocalMtx;
        prev._View[i][0] = camera.viewport.fov;
        prev._View[i][1] = camera.viewport.nearPlane;
        prev._View[i][2] = camera.viewport.farPlane;
        prev._View[i][3] = camera.viewport.zoomFactor;
    };
    Store(prev._Frame);
    if (prev._bNone) {
        prev._bNone = false;
        Store(1 - prev._Frame);
    }
    if (!ZeroTime::GetSimTime()._bPaused || g_CameraManager->GetViewedCameraID() != CAMERA_ID_ANIMATED)
        prev._Frame = 1 - prev._Frame;
    const float *view = prev._View[prev._Frame];
    camera.SetLocalMatrix(prev._Mtx[prev._Frame]);
    camera.SetZoom(view[0], view[1], view[2], view[3]);
    camera.UpdatePosition(0.0f);
}

// While a picture is drawn: the camera the console draws it with, that of the step before. What a script gets to know from the
// picture has to come from this one.
const ZeroMatrix &CSceneManager::GetConsoleCamera() const {
    const PrevCamera &prev = _PrevCamera[local_players::Current()];
    return prev._bNone ? ZeroVideo::GetVideo()->_pCamera->_WorldMtx : prev._Mtx[1 - prev._Frame];
}

// Marks the bounds that are worth a test (all but _bSkip); the removed ones go
void CSceneManager::PrepareBoundList(ZeroList<CBoundObject *> *pList) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const ZeroCamera &camera = *video._pCamera;
    const ZeroMatrix &eye = camera._WorldMtx;
    const ZeroVector3 sides[2] = {eye.RotateVector(static_cast<const ZeroVector3 &>(camera.viewVolume[0])),
            eye.RotateVector(static_cast<const ZeroVector3 &>(camera.viewVolume[1]))};
    const float range = camera.viewport.zoomFactor * 50.0f;
    for (auto *node = pList->first; node;) {
        auto *next = node->next;
        CBoundObject &bound = *node->info;
        if (bound._bDelete) {
            pList->Remove(node);
            delete &bound;
            node = next;
            continue;
        }
        node = next;
        const uint32_t frames = bound._nRenderedFrames;
        bound._bSkip = 1;
        bound._bNew = bound._bForceVisible = 0;
        bound._nRenderedFrames = 0;
        s_nBoundsFrustrumCulled++;
        const ZeroObject &object = *bound.GetOwnerObject();
        const float radius = object._LocalMtx.size.w;
        if ((object._Flags & ZeroObject::FLAG_HIDDEN) || radius == 0.0f) {
            s_nBoundsIgnored++;
            continue;
        }
        const ZeroVector3 way = object.GetSpherePosition() - eye.posit___;
        if (!bound._bShadow) {
            if (eye.front___.Dot(way) < -radius || sides[0].Dot(way) < -radius || sides[1].Dot(way) < -radius)
                continue;
        } else {
            // A shadow can be seen when what throws it cannot, but only so far
            if (way.Dot(way) > range * range || !video._EnableGfx[GFX_ENABLE_SHADOWS])
                continue;
            if (!(object._Flags & CULLED) || radius > s__boundThresh)
                bound._bForceVisible = 1;
        }
        if (bound._bLazyCulling && frames > 0 && frames < 11) {
            bound._nRenderedFrames = frames;
            bound._bForceVisible = 1;
        }
        s_nBoundsFrustrumCulled--;
        bound._bSkip = 0;
    }
}

// Only for occlusion queries: see the constructor
void CSceneManager::RenderBoundList(ZeroList<CBoundObject *> *) {}

void CSceneManager::CullBounds() {
    if (g_bOcclusionFirstFrame || !_bUpdateCulling)
        return;
    if (_bCullObjects && _bRenderBounds)
        CullBoundList(&_kBounds);
    else
        ForceBoundList(&_kBounds, false);
}

// There are no queries to wait for: with several windows each one's bounds are looked at right before it is drawn
void CSceneManager::BeginWindows() {
    for (uint32_t i = 0; i < _dwNumObjects; i++) {
        LitObject &lit = _lpObjects[i];
        lit._SeenBefore = lit._Seen;
        lit._Seen = 0;
        lit._bSunDone = false;
    }
}

// Marks what the camera sees now. (The original marks what the queries of the picture before found, and draws from that
// picture's camera: with the present one the first picture after a film's cut would lack what was not to be seen before.)
void CSceneManager::CullWindow() {
    if (!g_bOcclusionFirstFrame && _bRenderBounds && _bCullObjects && _bUpdateCulling) {
        CullRows();
        return;
    }
    RenderBounds();
    CullBounds();
}

// What PrepareBoundList and CullBoundList come to after the first picture, without queries: what is in the view volume, and the
// shadows near enough. The marks in the bounds say nothing any more then
void CSceneManager::CullRows() {
    if (_bBoundsChanged) {
        _bBoundsChanged = false;
        _BoundRows.clear();
        for (auto *node = _kBounds.first; node;) {
            auto *next = node->next;
            CBoundObject *bound = node->info;
            if (bound->_bDelete) {
                _kBounds.Remove(node);
                delete bound;
            } else {
                bound->_bNew = 0;
                _BoundRows.push_back({bound->GetOwnerObject(), bound->_pObject, bound->_bShadow != 0});
            }
            node = next;
        }
    }
    const ZeroVideo &video = *ZeroVideo::GetVideo();
    const ZeroCamera &camera = *video._pCamera;
    const ZeroMatrix &eye = camera._WorldMtx;
    const ZeroVector3 front = eye.front___, sides[2] = {eye.RotateVector(static_cast<const ZeroVector3 &>(camera.viewVolume[0])),
            eye.RotateVector(static_cast<const ZeroVector3 &>(camera.viewVolume[1]))};
    const float range = video._EnableGfx[GFX_ENABLE_SHADOWS] ? camera.viewport.zoomFactor * 50.0f : -1.0f;
    const auto IsSeen = [&](ZeroObject &object, bool shadow) {
        if (object._Flags & ZeroObject::FLAG_HIDDEN)
            return false;
        const ZeroVector4 &centre = object.GetCentre();
        const float radius = centre.w;
        if (radius == 0.0f)
            return false;
        const ZeroVector3 way = ZeroVector3(centre.x, centre.y, centre.z) - eye.posit___;
        // A shadow can be seen when what throws it cannot, but only so far
        if (shadow)
            return range >= 0.0f && !(way.Dot(way) > range * range);
        return !(front.Dot(way) < -radius || sides[0].Dot(way) < -radius || sides[1].Dot(way) < -radius);
    };
    for (size_t i = 0; i < _BoundRows.size(); i++) {
        if (i + AHEAD < _BoundRows.size())
            FetchPlace(*_BoundRows[i + AHEAD].judged);
        const BoundRow &row = _BoundRows[i];
        const uint32_t culled = IsSeen(*row.judged, row.shadow) ? 0 : ZeroObject::FLAG_GPU_CULLED;
        if ((row.marked->_Flags & ZeroObject::FLAG_GPU_CULLED) != culled)
            row.marked->_Flags ^= ZeroObject::FLAG_GPU_CULLED;
    }
}

// The game asks what is in the picture: that is what any window shows
void CSceneManager::EndWindows() {
    for (uint32_t i = 0; i < _dwNumObjects; i++)
        if (_lpObjects[i]._Seen)
            _lpObjects[i]._pObject->_Flags &= ~CULLED;
}

int64_t CSceneManager::ForceBoundList(ZeroList<CBoundObject *> *pList, bool bCulled) {
    for (auto *node = pList->first; node; node = node->next)
        if (!node->info->_bSkip)
            node->info->_pObject->SetGPUCulled(bCulled);
    return 0;
}

int64_t CSceneManager::CullBoundList(ZeroList<CBoundObject *> *pList) {
    s_nBoundsHardwareCulled = s_nBoundsRendered = 0;
    for (auto *node = pList->first; node; node = node->next) {
        CBoundObject &bound = *node->info;
        if (bound._bDelete)
            continue;
        ZeroObject &object = *bound._pObject;
        if (!bound._bForceVisible && (bound._bSkip || bound._bNew)) {
            bound._nRenderedFrames = 0;
            object._Flags |= ZeroObject::FLAG_GPU_CULLED;
            continue;
        }
        if (!bound._bForceVisible) {
            bound._nPixels = static_cast<unsigned int>(_nPixelThreshold) + 1;
            bound._bCameraInside = 0;
        }
        object._Flags &= ~ZeroObject::FLAG_GPU_CULLED;
        s_nBoundsRendered++;
        bound._nRenderedFrames++;
    }
    return 0;
}

// Whether the mirror has anything of it (XBVideo::IsMirrored)
static bool IsMirrored(const ZeroObject &Object) {
    if (Object._Flags & ZeroObject::FLAG_REFLECT)
        return true;
    if (const ZeroMesh *mesh = Object._pMesh)
        for (short i = 0; i < mesh->_paMaterials.GetCount(); i++)
            if (mesh->_paMaterials[i]->_AttribFlags & 0x2000000)
                return true;
    for (const ZeroObject *child = Object.GetChild(); child; child = child->GetSibling())
        if (!(child->_Flags & ZeroObject::FLAG_SKIPPED) && IsMirrored(*child))
            return true;
    return false;
}

// The objects that only the water shows, in its mirror
void CSceneManager::SubmitReflectObjects() {
    if (!MirrorsScene())
        return;
    XBWaterManager &water = XBWaterManager::Get();
    const bool bWater = occlusion::HasWater();
    StandingScene &standing = StandingScene::GetMirrored();
    const bool stands = bWater && standing.Begin();
    ZeroVideo &video = *ZeroVideo::GetVideo();
    for (uint32_t i = 0; i < _dwNumObjects; i++) {
        if (i + 2 * AHEAD < _dwNumObjects) {
            __builtin_prefetch(&_lpObjects[i + 2 * AHEAD]);
            const ZeroObject &next = *_lpObjects[i + AHEAD]._pObject;
            if (bWater)
                FetchPlace(next);
            else
                __builtin_prefetch(&next._Flags);
        }
        ZeroObject *object = _lpObjects[i]._pObject;
        const uint32_t kind = GetKind(_lpObjects[i]);
        // Nothing is in the mirror when no water is seen: only what changes by its turn has one then (ZeroObject::Render)
        if (!bWater && !(object->_Flags & ZeroObject::FLAG_HIDDEN_CHANGED) && !(kind & LIT_FADES))
            continue;
        bool bHidden = (kind & LIT_HIDDEN) != 0;
        if (kind & LIT_FADES) {
            if (static_cast<const CLODObject *>(object)->IsSeenThrough())
                bHidden = false;  // it had its turn as a whole, and those are in no mirror
            if (ZeroObject *far = static_cast<CLODObject *>(object)->_pLODObject) {
                object = far;
                bHidden = false;  // the far one has its own turn
            }
        }
        // Those of the picture are in the mirror unasked, some of them by their materials alone (XBVideo::IsMirrored), and so is
        // one that only a wall hides. Of the others it has those that are marked
        if (object->_Flags & CULLED ? !(object->_Flags & ZeroObject::FLAG_REFLECT) : !bHidden)
            continue;
        object->GetCentre();  // (kept for the next pictures: most answers need nothing else)
        const bool bSeen = (kind & LIT_BEYOND || occlusion::IsInWater(*object, (kind & LIT_BONES) != 0)) && IsMirrored(*object);
        if (!bSeen && !(object->_Flags & ZeroObject::FLAG_HIDDEN_CHANGED))
            continue;
        if (object->_Flags & CULLED) {  // (the others would be in the mirror with those of the picture, unasked)
            ZeroMatrix world = object->_WorldMtx;
            world.posit___.y = water.getClipHeight() * 2.0f - world.posit___.y;
            if (object->_LocalMtx.VisibilityTest(video._pCamera, world) < 0)
                continue;
        }
        video._nLighting = 1;
        if (bSeen && stands)
            standing.Submit(_lpObjects[i], *object);
        else
            object->Render(bSeen ? 0x10 : 0x10 | occlusion::RENDER_NOTHING);
    }
    video._nLighting = _iDefaultLighting;
}

static std::optional<Sides> s_Sides;  // of the window that SubmitObjects works for

// Those of a piece of the display list that have something to do for the picture: most of it stands behind walls or beside the
// picture. The second core goes ahead with this (Ahead): it writes to nothing but the piece and its LitObjects, which the game's
// thread comes to only when it is through. The objects themselves it only reads: that one may be drawing something else that they
// are a part of. nCore: 0 the game's thread, 1 the other one
void CSceneManager::FindTurns(uint32_t nPiece, int nCore) {
    const uint32_t first = nPiece * occlusion::MOST_ASKED;
    const uint32_t end = std::min(first + occlusion::MOST_ASKED, _dwNumDisplayListObjects);
    TurnPiece &piece = _TurnPieces[nPiece];
    piece = {};
    Turn *const turns = &_Turns[first];
    ZeroObject *asked[occlusion::MOST_ASKED];
    int of[occlusion::MOST_ASKED];  // the numbers of their turns
    uint32_t at[occlusion::MOST_ASKED];  // and theirs in the piece
    int count = 0;
    uint32_t reaching = 0;
    for (uint32_t i = first; i < end; i++) {
        if (i + 2 * AHEAD < _dwNumDisplayListObjects) {
            __builtin_prefetch(_lplpDisplayList[i + 2 * AHEAD]);
            FetchPlace(*_lplpDisplayList[i + AHEAD]->_pObject);
        }
        LitObject &lit = *_lplpDisplayList[i];
        ZeroObject &object = *lit._pObject;
        const uint32_t flags = object.ReadFlags();
        if (flags & ZeroObject::FLAG_HIDDEN)
            continue;
        piece.last = &lit;
        if (flags & ZeroObject::FLAGS_INVISIBLE) {
            if (lit._Shadows.GetCount())
                turns[piece.count++] = {&lit, &object, TURN_SHADOWS};
            continue;
        }
        if (GetKind(lit) & LIT_BEYOND) {
            turns[piece.count++] = {&lit, &object, TURN_SEEN};
            continue;
        }
        if (GetKind(lit) & LIT_BONES)
            reaching |= 1u << count;
        of[count] = piece.count;
        at[count] = i - first;
        asked[count++] = &object;
        turns[piece.count++] = {&lit, &object, TURN_SEEN};
    }
    uint32_t fresh;
    uint32_t hidden = occlusion::FindHidden(asked, count, reaching, fresh, nCore);
    // The box that hides a man has much room for what he holds: whoever stands at the picture's edge is asked for in all his parts
    for (uint32_t rest = reaching & ~hidden; rest; rest &= rest - 1) {
        const ZeroObject &man = *asked[std::countr_zero(rest)];
        if (s_Sides->IsBeside(man.GetSpherePosition(), 0.0f) && s_Sides->IsBesideInParts(man))
            hidden |= rest & -rest;
    }
    for (; fresh; fresh &= fresh - 1)
        piece.fresh |= 1u << at[std::countr_zero(fresh)];
    for (uint32_t rest = hidden; rest; rest &= rest - 1) {
        Turn &turn = turns[of[std::countr_zero(rest)]];
        turn.lit->_Flags |= LIT_HIDDEN;
        const bool bChanges = !(turn.lit->_Flags & LIT_PLAIN) || turn.object->ReadFlags() & ZeroObject::FLAG_HIDDEN_CHANGED;
        turn.turn = bChanges ? TURN_CHANGES : turn.lit->_Shadows.GetCount() ? TURN_SHADOWS : TURN_NONE;
    }
    if (hidden)
        piece.count = static_cast<int>(std::remove_if(turns, turns + piece.count, [](const Turn &turn) { return turn.turn == TURN_NONE; }) - turns);
}

void CSceneManager::SubmitObjects() {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    for (LitObject *lit : _Leaving) {
        ZeroObject &object = *lit->_pObject;
        video._nLighting = lit->_nLighting;
        video.SetTweakSunDir(lit->_SunDir);
        object._Flags &= ~ZeroObject::FLAG_GPU_CULLED;
        object.Render(0);
        object._Flags |= ZeroObject::FLAG_GPU_CULLED;
    }
    _Leaving.clear();
    StandingScene &standing = StandingScene::Get();
    const bool stands = standing.Begin();
    const uint32_t nOpen = standing.FindOpen(occlusion::Begin(standing.FindWalls(_Walls)));
    const Sides &sides = s_Sides.emplace();
    const uint32_t pieces = (_dwNumDisplayListObjects + occlusion::MOST_ASKED - 1) / occlusion::MOST_ASKED;
    _Turns.resize(size_t{pieces} * occlusion::MOST_ASKED);
    _TurnPieces.resize(pieces);
    Ahead &ahead = Ahead::Get();
    if (picture::g_Options.ahead && _bSettled)
        ahead.Open(Ahead::TURNS, [](void *self, uint32_t n) { static_cast<CSceneManager *>(self)->FindTurns(n, 1); }, this, pieces);
    if (picture::g_Options.ahead && nOpen)
        ahead.Open(Ahead::PARTS, [](void *self, uint32_t n) { static_cast<StandingScene *>(self)->FindHidden(n, 1); }, &standing, nOpen);
    const LitObject *last = nullptr;
    const bool bCheck = XBKnownDraws::Get()._bCheck;
    const auto light = [&](const LitObject &lit) {
        video._nLighting = lit._nLighting;
        video.SetTweakSunDir(lit._Flags & LIT_BRIGHT ? _Bright.dir : lit._SunDir);
    };
    for (uint32_t n = 0; n < pieces; n++) {
        if (!ahead.Take(Ahead::TURNS, n))
            FindTurns(n, 0);
        const TurnPiece &piece = _TurnPieces[n];
        const uint32_t first = n * occlusion::MOST_ASKED;
        for (uint32_t rest = piece.fresh; rest; rest &= rest - 1)
            _lplpDisplayList[first + static_cast<uint32_t>(std::countr_zero(rest))]->_pObject->GetCentre();
        for (uint32_t i = first; bCheck && i < std::min(first + occlusion::MOST_ASKED, _dwNumDisplayListObjects); i++)
            standing.CheckCentre(*_lplpDisplayList[i]->_pObject);
        if (piece.last)
            last = piece.last;
        for (int i = 0; i < piece.count; i++) {
            const Turn &turn = _Turns[first + static_cast<uint32_t>(i)];
            LitObject &lit = *turn.lit;
            light(lit);
            if (turn.turn == TURN_CHANGES)
                turn.object->Render(occlusion::RENDER_NOTHING);
            else if (turn.turn == TURN_SEEN && stands)
                standing.Submit(lit, *turn.object);
            else if (turn.turn == TURN_SEEN)
                turn.object->Render(0);
            const bool dynamic = (lit._Flags & LIT_DYNAMIC) != 0;
            for (short n = 0; n < lit._Shadows.GetCount(); n++) {
                ZeroObject &shadow = *lit._Shadows[n];
                if (!(lit._Shadows[dynamic ? 0 : n]->_Flags & CULLED) && !(shadow._Flags & ZeroObject::FLAGS_INVISIBLE) &&
                        shadow._pMesh && !sides.IsShadowBeside(shadow, video._TweakSunDir, XBVideo::GetVideo()->GetShadowEnd(shadow, video._TweakSunDir)))
                    shadow._pMesh->Render(shadow, 0);
            }
        }
    }
    if (last)
        light(*last);  // what comes after the objects finds it like that
}

void CSceneManager::RenderAll(float dt) {
    picture::g_fStep = dt;
    XBVideo &video = *XBVideo::GetVideo();
    CLODObject::UpdateAll(true);
    // The device keeps no draws until five pictures after the last level's end. The loading bar shows more than that, unless a level
    // is there in a quarter of a second
    if (!_bAllStand && fsw::gpu::Get().CanKeep()) {
        _bAllStand = true;
        StandAll();
    } else if (!_bAllStand) {
        _nWithout++;
    }
    UpdateObjects(dt);
    UpdateLights(dt);
    SubmitObjects();
    XBWaterManager::Get().findWater();
    video.OverrideBucket(0xf);
    SubmitReflectObjects();
    video.ClearOverrideBucket();
    if (CVideoManager::Get().GetNumDecoders() == 0) {
        ZeroCamera &camera = *video._pCamera;
        const ZeroViewport viewport = camera.viewport;
        const CHUDCmd &command = CHUDCmd::Get();
        // The view of one's own soldiers may have a wall right before it
        const bool near = command._pGPSCore == command._pViewedCore && g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE;
        if (near)
            camera.SetZoom(viewport.fov, s__nearPlane, viewport.farPlane, viewport.zoomFactor);
        ZeroSurface *target = video.GetBackbuffer(), *depth = video.GetDepthBuffer();
        StandingScene &standing = StandingScene::Get();
        for (uint32_t n = 0; n < standing.GetNumOpen(); n++)
            if (!Ahead::Get().Take(Ahead::PARTS, n))
                standing.FindHidden(n, 0);
        Render_Xbox();
        video.SetRenderTarget(target, depth);
        if (near)
            camera.SetZoom(viewport.fov, viewport.nearPlane, viewport.farPlane, viewport.zoomFactor);
    }
    video.SetGfxMode(GFXMODE_NORMAL);
    video.SubmitLighting(video._pDefaultLights);
    g_DebugBufferingAllowed = false;
    if (!XBTwoLists::IsSplit())
        EndPicture();
}

// Nobody draws what was submitted any more
void CSceneManager::EndPicture() {
    StandingScene::Get().End();
    StandingScene::GetMirrored().End();
    if (!local_players::Current())
        ProcessDelayedReleases();
}

// Each mesh that is a shadow volume; false always: "found" was never wanted
bool CSceneManager::ScanForShadowVolumes(LitObject &LitObj, ZeroObject *pObj, CBoundObject *pOwnerBound) {
    if (pObj->_pMesh && (pObj->_pMesh->_Flags & 1)) {
        LitObj._Shadows.Add(pObj);
        if (!(LitObj._Flags & LIT_DYNAMIC))
            CreateBound(pObj, true, nullptr);
        else if (pOwnerBound && !pOwnerBound->_pLinkedBound)
            CreateBound(pObj, true, pOwnerBound);
    }
    for (ZeroObject *obj = pObj->GetChild(); obj; obj = obj->GetSibling())
        if (ScanForShadowVolumes(LitObj, obj, pOwnerBound))
            return true;
    return false;
}

void CSceneManager::RescanForShadowVolumes(ZeroObject *pObj) {
    if (LitObject *lit = FindLitObject(pObj)) {
        lit->_Shadows.Reset();
        ScanForShadowVolumes(*lit, pObj, GetBoundByObject(pObj));
    }
}

void CSceneManager::AddSceneObject(ZeroObject *pObj, uint32_t Flags) {
    // The original writes on behind the array
    if (!_lpObjects || _dwNumObjects >= MAX_OBJECTS)
        return;
    LitObject &lit = _lpObjects[_dwNumObjects++];
    lit.Setup(pObj, Flags);
    CBoundObject *bound = nullptr;
    if (Flags & LIT_BOUND) {
        bound = CreateBound(pObj, false, nullptr);
        if (Flags & LIT_NOT_LAZY)
            bound->_bLazyCulling = 0;
    }
    ScanForShadowVolumes(lit, pObj, bound);
    lit._SunDir = ZeroVideo::GetVideo()->_SunDir;
    if (pObj->_Flags & ZeroObject::FLAG_REFLECT)
        XBWaterManager::Get().addReflection();
}

bool CSceneManager::RemoveObject(ZeroObject *pObj) {
    LitObject *lit = FindLitObject(pObj);
    if (!lit)
        return false;
    if ((lit->_Flags & LIT_BOUND) || lit->_Shadows.GetCount())
        RemoveBound(pObj);
    lit->_Flags |= LIT_REMOVED;
    _bSomeRemoved = true;
    for (uint32_t i = 0; i < _dwNumDisplayListObjects; i++)
        if (_lplpDisplayList[i] == lit)
            _lplpDisplayList[i] = _lplpDisplayList[--_dwNumDisplayListObjects];
    return true;
}

// pChild leaves pRoot's hierarchy, with the shadow volumes in it
bool CSceneManager::RemoveChildObject(ZeroObject *pRoot, ZeroObject *pChild) {
    LitObject *lit = FindLitObject(pRoot);
    if (!lit)
        return false;
    for (short i = 0; i < lit->_Shadows.GetCount(); i++)
        for (ZeroObject *obj = lit->_Shadows[i]; obj && obj != pRoot; obj = obj->GetParent())
            if (obj == pChild) {
                lit->_Shadows[i] = lit->_Shadows[lit->_Shadows.GetCount() - 1];
                lit->_Shadows.SetCount(lit->_Shadows.GetCount() - 1);
                i--;
                break;
            }
    return true;
}

LitObject *CSceneManager::FindLitObject(ZeroObject *pObject) {
    for (uint32_t i = 0; i < _dwNumObjects; i++)
        if (!(_lpObjects[i]._Flags & LIT_REMOVED) && _lpObjects[i]._pObject == pObject)
            return &_lpObjects[i];
    return nullptr;
}

void CSceneManager::SetDebugRenderActive(TSceneDebug obj, bool flag) {
    (obj == SCENE_CHARACTERS ? _bShowCharacters : _bHideWorld) = flag;
}

void CSceneManager::Cleanup() {
    _kBounds.DeleteAll();
    _BoundRows.clear();
    _bBoundsChanged = true;
    _kLights.ReleaseAll();
    RemoveObjects();
    CBoundObject::Cleanup();
    delete _pLightTree;
    _pLightTree = nullptr;
    for (XBCustomMaterial **material : {&s_pShadowQuadMtl, &s_pFogQuadMtl, &s_pClearAlphaMtl}) {
        if (*material)
            (*material)->Release();
        *material = nullptr;
    }
    if (_pGraphRoot)
        _pGraphRoot->Release();
    _pGraphRoot = nullptr;
    g_bOcclusionFirstFrame = true;
    _bAllStand = false;
    _nWithout = 0;
    for (PrevCamera &prev : _PrevCamera)
        prev._bNone = true;
    XBKnownDraws::Get().Forget();
    StandingScene::Get().Clear();
    StandingScene::GetMirrored().Clear();
    _kSoftOccArray.Reset();
    delete[] _pSoftOccSort;
    _pSoftOccSort = nullptr;
    occlusion::Clear();
}

CSceneManager::~CSceneManager() {
    delete[] _lplpDynamicObjects;
    delete[] _lplpDisplayList;
    delete[] _lpObjects;
}

CBoundObject *CSceneManager::CreateBound(ZeroObject *pObject, const bool bShadow, CBoundObject *pLink) {
    auto *bound = new CBoundObject;
    bound->Create(pObject, _lBoundID++, bShadow, pLink);
    if (bShadow)
        _kBounds.Append(bound);
    else
        _kBounds.Prepend(bound);
    _bBoundsChanged = true;
    s_nBoundsTotal++;
    return bound;
}

// They leave the list in the next frame: all of this object, but only up to the first that has a linked one. The
// original says true only when there was one, and leaves the link in the removed bound.
bool CSceneManager::RemoveBound(ZeroObject *pObject) {
    for (auto *node = pObject ? _kBounds.first : nullptr; node; node = node->next) {
        CBoundObject *bound = node->info;
        if (bound->_pObject != pObject || bound->_bDelete)
            continue;
        bound->_bDelete = 1;
        _bBoundsChanged = true;
        bound->_pObject->Release();
        bound->_pObject = nullptr;
        CBoundObject *link = bound->_pLinkedBound;
        if (!link)
            continue;
        link->_pLinkedBound = nullptr;
        if (!bound->_bShadow) {
            link->_bDelete = 1;
            if (link->_pObject)
                link->_pObject->Release();
            link->_pObject = nullptr;
        }
        bound->_pLinkedBound = nullptr;
        return true;
    }
    return false;
}

CBoundObject *CSceneManager::GetBoundByObject(ZeroObject *pObject) {
    if (pObject)
        for (auto *node = _kBounds.first; node; node = node->next)
            if (!node->info->_bDelete && node->info->_pObject == pObject)
                return node->info;
    return nullptr;
}

// Drawn in the next ten frames, whatever a test says
void CSceneManager::ForceBoundVisible(ZeroObject *pObject) {
    CBoundObject *bound = GetBoundByObject(pObject);
    if (!bound || bound->_bShadow)
        return;
    bound->_bForceVisible = 1;
    bound->_nRenderedFrames = 10;
    if (CBoundObject *link = bound->_pLinkedBound) {
        link->_bForceVisible = 1;
        link->_nRenderedFrames = 10;
    }
}

bool CSceneManager::LoadLightTree(const char *pszFilename) {
    if (!_pLightTree)
        _pLightTree = new CLightTree;
    return _pLightTree->Load(pszFilename);
}

// The buildings' occluder meshes are never drawn as such, see the constructor, and the walls hide better: managers/occlusion.h
bool CSceneManager::LoadOccluders(const char *, ZeroCamera *, ZeroVideo *) {
    occlusion::Open();
    return true;
}

bool CSceneManager::CreateDynamicOccluder(ZeroObject *pObject) {
    _kDynamicOccluders.Append(new COccluderObject(pObject));
    return false;
}

bool CSceneManager::CollectByFlags(ZeroObject *pObject, uint32_t flags, ZeroList<ZeroObject *> &kList) {
    if ((pObject->_Flags & flags) == flags) {
        kList.Append(pObject);
        return true;
    }
    for (ZeroObject *obj = pObject->GetChild(); obj; obj = obj->GetSibling())
        CollectByFlags(obj, flags, kList);
    return kList.GetCount() > 0;
}

ZeroMaterial *CSceneManager::GetOccluderMaterial(ZeroVideo *) {
    return nullptr;
}

// Three frames later: the original's graphics chip may still read it
void CSceneManager::RegisterDelayedRelease(ZeroUnknown *pObject) {
    _delayedReleaseList.Prepend(CDelayedRelease(pObject, 3));
}

void CSceneManager::ProcessDelayedReleases() {
    for (auto *node = _delayedReleaseList.first; node;) {
        auto *next = node->next;
        if (--node->info._count < 1) {
            node->info._pObj->Release();
            _delayedReleaseList.Remove(node);
        }
        node = next;
    }
}

// A picture over the whole screen
static void DrawScreen(ZeroMaterial *pMtl, const ZeroColor *pColor, float u, float v) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const auto w = static_cast<float>(video._Width), h = static_cast<float>(video._Height);
    ZeroRenderDescriptor desc;
    desc.format = pColor ? 0x11 : 0x101;
    desc.primitive = ZERO_PRIMITIVE_TRIANGLESTRIP;
    desc.vertexCount = 4;
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(9, rec);
    for (int i = 0; i < 4; i++) {
        rec.AddVertexPos(i & 2 ? w : 0.0f, i & 1 ? h : 0.0f, 1.0f, 1.0f);
        if (pColor)
            rec.AddVertexColor(*pColor);
        else
            rec.AddVertexUV(0, i & 2 ? u : 0.0f, i & 1 ? v : 0.0f);
    }
    desc.Unlock();
    video.Render(desc, pMtl);
}

// Darkens what the shadow volumes left a count at
void CSceneManager::RenderShadowQuad() {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const auto byte = [](float f) { return static_cast<unsigned char>(static_cast<int>(f * 255.0f)); };
    const ZeroColorValue &sun = video._SunColor;
    const ZeroColor color(byte(sun.r), byte(sun.g), byte(sun.b), byte(sun.a));
    video.SetMatrices(&GetIdentityMatrix(), 1);
    DrawScreen(s_pShadowQuadMtl, &color, 0.0f, 0.0f);
    video.SetLightMask(0);
}

// The colour passes leave how clear the air is in the picture's alpha
void CSceneManager::RenderFogQuad() {
    XBVideo &video = *XBVideo::GetVideo();
    video.CopyScreen();
    const ZeroSurface *screen = video.GetScreenCopy();
    DrawScreen(s_pFogQuadMtl, nullptr, static_cast<float>(screen->GetWidth()), static_cast<float>(screen->GetHeight()));
}

bool CSceneManager::IsShadowsVisible(LitObject &LitObj) {
    const short count = LitObj._Shadows.GetCount();
    if (count && (LitObj._Flags & LIT_DYNAMIC))
        return !(LitObj._Shadows[0]->_Flags & CULLED);
    for (short i = 0; i < count; i++)
        if (!(LitObj._Shadows[i]->_Flags & CULLED))
            return true;
    return false;
}

// Those with a body of their own appear at once. (And the port gets to know the level's walls, from what CBuilding put here)
void CSceneManager::PostLoad() {
    for (ZeroObject *part = _pGraphRoot ? _pGraphRoot->GetChild() : nullptr; part; part = part->GetSibling())
        if (const LitObject *lit = FindLitObject(part); lit && lit->_pObject == part)
            occlusion::AddLevel(*part);
    occlusion::Finish();
    for (uint32_t i = 0; i < _dwNumObjects; i++)
        if (_lpObjects[i]._pObject->IsTypeID(CHuman::rtti.typeId))
            if (auto *human = static_cast<CHuman *>(_lpObjects[i]._pObject); human->_pPhysics->_bActive)
                human->_Alpha = 1.0f;
}

// The original switches some passes off by the name of the level, for speed
static bool IsLevel(std::initializer_list<const char *> names) {
    if (!CNetState::Get().IsMultiplayer() || !CSettings::_pSettings)
        return false;
    for (const char *name : names)
        if (CSettings::_pSettings->_currentLevel == CRC(name))
            return true;
    return false;
}

// Whether the water mirrors more than the sky
bool CSceneManager::MirrorsScene() {
    XBWaterManager &water = XBWaterManager::Get();
    return water.reflectionsEnabled() && water.getNumReflections() && water.getNumElements() && !picture::g_Options.skyMirror &&
           !IsLevel({"levels.mo_end", "campaigns.mo_mp", "levels.hb"});
}

// The shine is not drawn where an object has just given way to its simpler one, except by the object that comes
static bool HasShine(const ZeroObject &object) {
    if (!object.IsTypeID(CLODObject::rtti.typeId))
        return true;
    const ZeroObject *far = static_cast<const CLODObject &>(object)._pLODObject;
    return !far || !(object._Flags & ZeroObject::FLAGS_INVISIBLE) || (far->_Flags & ZeroObject::FLAGS_INVISIBLE);
}

static bool IsSkin(const ZeroRenderItem &item) {
    return item._nPrim >= 0 &&  // else an object's own call, without a material
            (item._pObject->_pMesh->_paMaterials[item._nPrim]->_AttribFlags & 0x2000000) != 0;
}

// The fonts of Asian languages were blurred with this; no version has them
void CSceneManager::BlurPrePost(ZeroSurface *, ZeroSurface *, int) {
    UNPORTED("CSceneManager::BlurPrePost");  // see above
}

// The stencil of RenderWhole: where a figure is; where there is nothing, or something else than a wall that is lit in passes; and what
// the shadow volumes count. A decal that hides the wall (RenderSolidDecals) leaves its layer in place of the count, above all of those
constexpr int FIGURE = 0x80, NO_WALL = 0x40, COUNT = 0x3f, SOLID = 0x30;
static_assert((SOLID | StandingScene::MOST_LAYERS) == COUNT);
constexpr int RGB = 0x10101, RGBA = 0x1010101, ALPHA = 0x1000000;  // of ZERO_RENDERSTATE_COLORWRITEENABLE

// Where the shadow volumes of this picture reach. Those that begin in the same 16 metres are a group with a box around it: most
// things are near none of them
struct ShadowGroup {
    ZeroVector3 low, high;
    size_t first, end;  // of its ways
};
static std::vector<std::pair<uint32_t, ShadowWay>> s_ShadowWays;  // by their place
static std::vector<ShadowGroup> s_ShadowGroups;
static ShadowGroup s_AllShadows;
static bool s_bShadowsEverywhere;  // nobody knows how large one of the things is

// The ball around what a thing draws in this picture. The one that a man's skin brought with it stays where he stands, and a scene
// of the story takes his bones far from there. w <= 0: nobody has measured it
static std::vector<std::pair<const ZeroMesh *, ZeroVector4>> s_SkinBalls;  // of this picture: each part of a man asks for his
static ZeroVector4 GetBall(const ZeroObject &object) {
    if (const ZeroMesh *mesh = object._pMesh; mesh && mesh->GetTypeID() == ZeroSkinMesh::rtti.typeId) {
        for (const auto &[known, ball] : s_SkinBalls)
            if (known == mesh)
                return ball;
        return s_SkinBalls.emplace_back(mesh, GetSkinBall(static_cast<const ZeroSkinMesh &>(*mesh))).second;
    }
    const ZeroVector3 centre = object.GetSpherePosition();
    return {centre.x, centre.y, centre.z, object._LocalMtx.size.w};
}

static void FindShadowWays(bool shadows) {
    XBVideo &video = *XBVideo::GetVideo();
    s_ShadowWays.clear();
    s_ShadowGroups.clear();
    s_SkinBalls.clear();
    s_bShadowsEverywhere = false;
    for (short i = 0; shadows && i < video._Buckets[2].GetCount(); i++) {
        const ZeroRenderItem &item = video._Buckets[2][i];
        const ZeroVector4 ball = GetBall(*item._pObject);
        // (a prop's own ball can lie beside it)
        const ShadowWay way(ball, ball.w > 0.0f ? ball.w + 0.5f : -1.0f, video.GetShadowEnd(*item._pObject, item._SunDir), item._SunDir);
        const auto cell = [](float f) { return static_cast<uint32_t>(static_cast<int>(std::floor(f / 16.0f))) & 0xffff; };
        s_ShadowWays.emplace_back(cell(way.middle.x - way.half.x) << 16 | cell(way.middle.z - way.half.z), way);
        s_bShadowsEverywhere |= way.radius < 0.0f;
    }
    std::ranges::stable_sort(s_ShadowWays, {}, &std::pair<uint32_t, ShadowWay>::first);
    for (size_t i = 0; i < s_ShadowWays.size(); i++) {
        const auto &[place, way] = s_ShadowWays[i];
        const ZeroVector3 reach(std::fabs(way.half.x) + way.radius, std::fabs(way.half.y) + way.radius, std::fabs(way.half.z) + way.radius);
        const ShadowGroup own{way.middle - reach, way.middle + reach, i, i + 1};
        if (!i)
            s_AllShadows = own;
        if (!i || place != s_ShadowWays[i - 1].first)
            s_ShadowGroups.push_back(own);
        for (ShadowGroup *group : {&s_ShadowGroups.back(), &s_AllShadows}) {
            group->low.Set(std::min(group->low.x, own.low.x), std::min(group->low.y, own.low.y), std::min(group->low.z, own.low.z));
            group->high.Set(std::max(group->high.x, own.high.x), std::max(group->high.y, own.high.y), std::max(group->high.z, own.high.z));
            group->end = own.end;
        }
    }
}

static bool IsApart(const ShadowGroup &group, const occlusion::Bounds &box) {
    const ZeroVector3 &c = box.centre, &h = box.half;
    return c.x + h.x < group.low.x || c.x - h.x > group.high.x || c.z + h.z < group.low.z || c.z - h.z > group.high.z ||
           c.y + h.y < group.low.y || c.y - h.y > group.high.y;
}

// meets: whether one way reaches what this is the box around
template <typename F> static bool IsShadowNear(const occlusion::Bounds &box, F &&meets) {
    if (IsApart(s_AllShadows, box))
        return false;
    for (const ShadowGroup &group : s_ShadowGroups)
        if (!IsApart(group, box) && std::any_of(&s_ShadowWays[group.first], &s_ShadowWays[group.first] + (group.end - group.first), meets))
            return true;
    return false;
}

static bool IsShadowNear(const ZeroVector4 &ball) {
    if (s_ShadowWays.empty() || s_bShadowsEverywhere || ball.w <= 0.0f)
        return !s_ShadowWays.empty();
    return IsShadowNear({ball, {ball.w, ball.w, ball.w}}, [&](const auto &placed) { return placed.second.Meets(ball, ball.w); });
}

// By its own box: the ball around a node with a whole block of houses is near some shadow nearly always
static bool IsShadowNear(uint16_t part) {
    if (XBKnownDraws::s_bUnseen)  // some day there may be one
        return true;
    const StandingScene &standing = StandingScene::Get();
    if (s_ShadowWays.empty() || s_bShadowsEverywhere)
        return !s_ShadowWays.empty();
    const occlusion::Bounds box = standing.GetBox(part);
    if (box.half.x < 0.0f)
        return IsShadowNear(standing.GetSphere(part));
    return IsShadowNear(box, [&](const auto &placed) { return placed.second.Meets(box); });
}
static bool IsShadowNear(const ZeroRenderItem &item) {
    if (item._nStanding != ZeroRenderItem::NOT_STANDING)  // with --check-draws
        return IsShadowNear(item._nStanding);
    return IsShadowNear(GetBall(*item._pObject));
}

// With what stands in it
static size_t CountOf(XBVideo &video, int bucket) {
    return static_cast<size_t>(video._Buckets[bucket].GetCount()) + (video.HasStanding() ? StandingScene::Get().Count(bucket) : 0);
}

// Another part of the picture: here what one of two threads has drawn comes between what the other one draws (XBTwoLists)
static void NextTurn() {
    if (XBTwoLists::IsSplit())
        XBTwoLists::NextTurn();
}

// What was submitted in a sorted bucket and `wanted` wants is drawn, with what stands among it (StandingScene) in between:
// both are asked for by a choice that takes either
template <typename W, typename F> static void ForChosen(int bucket, StandingScene::TPass pass, W &&wanted, F &&draw) {
    StandingScene &standing = StandingScene::Get();
    standing.Draw(XBVideo::GetVideo()->_Buckets[bucket], bucket, pass, [&](ZeroRenderItem &item) {
        const bool wants = wanted(static_cast<const ZeroRenderItem &>(item));
        if (item._nStanding != ZeroRenderItem::NOT_STANDING)
            standing.CheckChoice(item, wanted(item._nStanding) == wants);
        if (wants)
            draw(item);
    }, wanted);
}

// As XBVideo::RenderBucket, with a choice of one's own
template <typename W, typename F> static void ForItems(int bucket, StandingScene::TPass pass, W &&wanted, F &&draw) {
    XBVideo &video = *XBVideo::GetVideo();
    if (!CountOf(video, bucket))
        return;
    const ZeroColor tweak = video._TweakColor;
    video.PrepareItems();
    ForChosen(bucket, pass, wanted, draw);
    video._pKnown->Leave(video);
    video._TweakColor = tweak;
}

static bool Blends(const ZeroRenderItem &item) { return XBVideo::Blends(item); }
static bool Blends(uint16_t part) { return StandingScene::Get().Blends(part); }
static bool Glows(const ZeroRenderItem &item) { return XBVideo::Glows(item); }
static bool Glows(uint16_t part) { return StandingScene::Get().Glows(part); }
static bool IsSolid(uint16_t part) { return StandingScene::Get().IsSolid(part); }
static bool IsSolid(const ZeroRenderItem &item) { return item._nStanding != ZeroRenderItem::NOT_STANDING && IsSolid(item._nStanding); }
static occlusion::Bounds GetBox(uint16_t part) { return StandingScene::Get().GetBox(part); }
static occlusion::Bounds GetBox(const ZeroRenderItem &item) { return GetBox(item._nStanding); }
static int GetLayer(uint16_t part) { return std::min(StandingScene::Get().GetLayer(part), StandingScene::MOST_LAYERS); }
static int GetLayer(const ZeroRenderItem &item) { return item._nLayer; }
static bool HasShine(const ZeroRenderItem &item) { return HasShine(*item._pObject); }
static bool HasShine(uint16_t) { return true; }  // of what is seen

static ZeroVector4 GetSphere(const ZeroRenderItem &item) {
    const ZeroVector3 centre = item._pObject->GetSpherePosition();
    return {centre.x, centre.y, centre.z, item._pObject->_LocalMtx.size.w};
}
static ZeroVector4 GetSphere(uint16_t part) { return StandingScene::Get().GetSphere(part); }

// What has holes (bucket 5) and is higher than the clouds: the passes finish it after them. Not what is in a shadow
template <typename T> static bool IsAfterSky(const T &item, int skyFlags) {
    return skyFlags & 4 && !Blends(item) && SkyFlat::IsBefore(GetSphere(item), XBVideo::GetVideo()->GetEye().posit___, skyFlags) &&
           !IsShadowNear(item);
}

// What these bits of the stencil have to say about a pixel, compared with `reference`, and what becomes of them where that is right
static void SetStencil(int bits, int func, int reference, int pass = 0x1e00) {
    const std::pair<ZeroRenderStateType, int> states[] = {{ZERO_RENDERSTATE_STENCILENABLE, 1}, {ZERO_RENDERSTATE_STENCILMASK, bits},
            {ZERO_RENDERSTATE_STENCILFUNC, func}, {ZERO_RENDERSTATE_STENCILREF, reference}, {ZERO_RENDERSTATE_STENCILPASS, pass},
            {ZERO_RENDERSTATE_STENCILFAIL, 0x1e00}, {ZERO_RENDERSTATE_STENCILZFAIL, 0x1e00}};
    for (const auto &[state, value] : states)
        XBVideo::GetVideo()->OverrideState(state, value);
}
static void LeaveStencil() {
    for (ZeroRenderStateType state : {ZERO_RENDERSTATE_STENCILZFAIL, ZERO_RENDERSTATE_STENCILFAIL, ZERO_RENDERSTATE_STENCILPASS,
                 ZERO_RENDERSTATE_STENCILREF, ZERO_RENDERSTATE_STENCILFUNC, ZERO_RENDERSTATE_STENCILMASK, ZERO_RENDERSTATE_STENCILENABLE})
        XBVideo::GetVideo()->ClearOverride(state);
}

// The one-pass way, for a chip that draws tile by tile and would finish the whole screen in each of the passes below: what
// is lit is drawn once, with all of its light, its texture and the fog; then the volumes; then what they reach once more
// where they left a count, with the light that is left in a shadow. The same formulas, rounded and cut off once. In the
// alpha stays what a decal wants to know of the wall behind it (RenderWholeSky).
void CSceneManager::RenderWhole(const Walk &walk) {
    XBVideo &video = *XBVideo::GetVideo();
    const auto on = [&](ZeroRenderStateType state, int value) { video.OverrideState(state, value); };
    const auto off = [&](ZeroRenderStateType state) { video.ClearOverride(state); };
    const auto lights = [&](const ZeroRenderItem &item) { return video._Lighting[item._nLighting]._nLights; };
    XBDrawState &state = video.GetDrawState();
    video.SetGfxMode(GFXMODE_WHOLE);
    if (walk.items) {
        // Where figures are is wanted by the movement cursor, which doesn't shine through them, and where walls are by the decals:
        // a bit of the stencil for each, while the shadow volumes count in the others
        const auto mark = [&](int bits) { on(ZERO_RENDERSTATE_STENCILREF, XBVideo::NO_SHADOW | bits); };
        SetStencil(0xff, 0x207, XBVideo::NO_SHADOW | NO_WALL, 0x1e01);
        FindShadowWays(walk.shadows);
        state.SetAlphaZero(true);
        video._Buckets[1].Sort();
        bool figure = false;
        const auto marked = [&](bool skin) {
            if (skin != figure)
                mark((figure = skin) ? FIGURE | NO_WALL : NO_WALL);
            return true;
        };
        struct Mark {
            decltype(marked) &as;
            bool operator()(const ZeroRenderItem &item) const { return as(IsSkin(item)); }
            bool operator()(uint16_t) const { return as(false); }  // what stands is no figure
        };
        ForItems(1, StandingScene::FIRST, Mark{marked}, [&](ZeroRenderItem &item) { video.RenderItem(item, lights(item)); });
        mark(NO_WALL);
        if (CountOf(video, 0xd))
            CSkyDomeEnvironment::Get().commitScatterConstants();
        video.RenderBucket(0xd, 1);
        mark(0);
        video.RenderBucket(0, walk.less ? 9 : 1);
        if (CountOf(video, 0xb)) {
            mark(FIGURE | NO_WALL);
            video.RenderBucket(0xb, 1);
        }
        mark(NO_WALL);
        video._Buckets[5].Sort();
        ForItems(5, StandingScene::FIRST, [&](const auto &item) { return !Blends(item) && !IsAfterSky(item, walk.sky); },
                [&](ZeroRenderItem &item) { video.RenderItem(item, lights(item)); });
        state.SetAlphaZero(false);
        on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
        video.RenderBucket(5, 0x20);
        off(ZERO_RENDERSTATE_COLORWRITEENABLE);
        if (walk.solids && !walk.less && picture::g_Options.coveredWalls) {
            state.SetAlphaZero(true);
            RenderCovered();
            state.SetAlphaZero(false);
        }
        LeaveStencil();
    }

    if (walk.shadows) {
        on(ZERO_RENDERSTATE_STENCILMASK, COUNT);
        video.SetGfxMode(GFXMODE_SHADOWVOLUME);
        if (walk.items)
            video.RenderBucket(2, 1);
        off(ZERO_RENDERSTATE_STENCILMASK);
    }
    NextTurn();
    if (walk.items && walk.shadows) {
        video.SetGfxMode(GFXMODE_SHADE);
        on(ZERO_RENDERSTATE_STENCILMASK, COUNT);
        state.SetHolesDone(true);
        for (int bucket : {1, 0, 0xb, 5})
            ForItems(bucket, StandingScene::SHADE, [&](const auto &item) {
                if (!IsShadowNear(item))
                    return false;
                state.SetAlphaZero(!Blends(item));
                return true;
            }, [&](ZeroRenderItem &item) { video.RenderItem(item, bucket == 0 && walk.less ? 0 : lights(item)); });
        state.SetAlphaZero(false);
        state.SetHolesDone(false);
        off(ZERO_RENDERSTATE_STENCILMASK);
    }
    // As the pass of the lamps leaves them
    for (short i = 0; walk.items && !walk.less && i < video._Buckets[0].GetCount(); i++)
        if (lights(video._Buckets[0][i]))
            video._Buckets[0][i]._nLighting = 1;
}

// The walls that a decal in this picture hides something of. A few too many do no harm: a pixel shows what is nearest
static std::vector<occlusion::Bounds> s_Covers;
static bool IsCovered(uint16_t part) {
    const occlusion::Bounds box = StandingScene::Get().GetBox(part);
    return std::ranges::any_of(s_Covers, [&](const occlusion::Bounds &cover) {
        const ZeroVector3 way = box.centre - cover.centre, reach = box.half + cover.half;
        return std::fabs(way.x) <= reach.x + 0.1f && std::fabs(way.y) <= reach.y + 0.1f && std::fabs(way.z) <= reach.z + 0.1f;
    });
}
static bool IsCovered(const ZeroRenderItem &item) { return item._nStanding != ZeroRenderItem::NOT_STANDING && IsCovered(item._nStanding); }

// A decal that hides a wall wholly (RenderSolidDecals) wants nothing of it but how bright its light is. There the walls come once more,
// with that alone, and take the place of what was drawn first: a chip that draws tile by tile hasn't worked out any of it yet
void CSceneManager::RenderCovered() {
    XBVideo &video = *XBVideo::GetVideo();
    constexpr int MARK = XBVideo::NO_SHADOW + 1;
    s_Covers.clear();
    video.OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0);
    SetStencil(0xff, 0x202, XBVideo::NO_SHADOW, 0x1e02);
    ForItems(4, StandingScene::MARK, [](const auto &item) { return IsSolid(item) && (s_Covers.push_back(GetBox(item)), true); },
            [&](ZeroRenderItem &item) { video.RenderItem(item, 0); });
    video.ClearOverride(ZERO_RENDERSTATE_COLORWRITEENABLE);
    video.SetGfxMode(GFXMODE_COVERED);
    SetStencil(0xff, 0x202, MARK);
    ForItems(0, StandingScene::COVERED, [](const auto &item) { return IsCovered(item); },
            [&](ZeroRenderItem &item) { video.RenderItem(item, video._Lighting[item._nLighting]._nLights); });
    // The volumes begin to count at NO_SHADOW everywhere
    video.SetGfxMode(GFXMODE_WHOLE);
    video.OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0);
    SetStencil(0xff, 0x202, MARK, 0x1e03);
    ForItems(4, StandingScene::UNMARK, [](const auto &item) { return IsSolid(item); }, [&](ZeroRenderItem &item) { video.RenderItem(item, 0); });
    video.ClearOverride(ZERO_RENDERSTATE_COLORWRITEENABLE);
}

static bool FindSolidDecals(XBVideo &video) {
    if (!picture::g_Options.solidDecals)
        return false;
    video._Buckets[4].Sort();
    return StandingScene::Get().FindLayers(video._Buckets[4]);
}

// A decal takes nothing but the light from a wall, and has it from the alpha. So those that hide all of it (posters, painted ground,
// whole streets in some towns) come as soon as that light is there, with their layer in the stencil: the shine under them and the
// decals that they cover aren't worked out at all. The others have to know where one lies that may only be covered by what comes after
// it in the order of the level (StandingScene::FindLayers). From what is lit at once a decal has the light of the finished colour: there
// the solid ones come with the others, in their order.
void CSceneManager::RenderSolidDecals(const Walk &walk) {
    XBVideo &video = *XBVideo::GetVideo();
    XBDrawState &state = video.GetDrawState();
    video.SetGfxMode(GFXMODE_WHOLE);
    if (!fsw::gpu::Get().ReadsPicture()) {
        NextTurn();
        if (walk.rest)
            video.CopyScreen();
        NextTurn();
    }
    if (!walk.items)
        return;
    video.OverrideState(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0);
    SetStencil(0xff, 0x206, SOLID, 0x1e01);
    state.SetAlphaZero(true);
    state.SetHolesDone(true);
    int last = 0;
    ForItems(4, StandingScene::SOLID, [&](const auto &item) {
        if (!IsSolid(item))
            return false;
        if (const int layer = GetLayer(item); layer != last)
            video.OverrideState(ZERO_RENDERSTATE_STENCILREF, SOLID | (last = layer));
        return true;
    }, [&](ZeroRenderItem &item) { video.RenderItem(item, 0); });
    state.SetHolesDone(false);
    state.SetAlphaZero(false);
    LeaveStencil();
    video.ClearOverride(ZERO_RENDERSTATE_ALPHABLENDENABLE);
}

static bool IsLitByPicture(const ZeroRenderItem &item) { return item._nPrim < 0 && item._bLitByPicture; }
static bool IsLitByPicture(uint16_t) { return false; }  // nor does it stand among the rest (StandingScene)

static void MakeClearAlpha() {
    if (s_pClearAlphaMtl)
        return;
    static const PixelProgram black = {GPU_SHADER_ZERO, PIXEL_BLACK, 0};
    const OwnGroups beside;
    XBShaderFactory &factory = XBShaderFactory::Get();
    XBShader *shader = factory.FindShader(VSH2D_T1, &black);
    if (!shader)
        shader = factory.CreateShader(VSH2D_T1, PSH_CUSTOM, factory.GetVertexShader(VSH2D_T1), &black, PORT_SHADERS);
    s_pClearAlphaMtl = static_cast<XBCustomMaterial *>(
            XBVideo::GetVideo()->CreateCustomMaterial(s_FogQuadStates, nullptr, nullptr, nullptr, nullptr));
    s_pClearAlphaMtl->AttachShader(shader, 0);
}

static void EmptyAlpha() {
    XBVideo &video = *XBVideo::GetVideo();
    MakeClearAlpha();
    video.OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, ALPHA);
    video.SetGfxMode(GFXMODE_NORMAL);
    DrawScreen(s_pClearAlphaMtl, nullptr, 0.0f, 0.0f);
    video.ClearOverride(ZERO_RENDERSTATE_COLORWRITEENABLE);
}

// What shines into the bloom is read by nothing but its first step, and that reads an eighth of the pixels. NO_WALL is 0 at these from
// here on, and set at all others: the decals were the last to ask it for walls
static void MarkUnread() {
    XBVideo &video = *XBVideo::GetVideo();
    MakeClearAlpha();
    video.SetGfxMode(GFXMODE_NORMAL);
    video.OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, 0);
    SetStencil(NO_WALL, 0x207, 0, 0x1e01);
    DrawScreen(s_pClearAlphaMtl, nullptr, 0.0f, 0.0f);
    SetStencil(NO_WALL, 0x207, NO_WALL, 0x1e01);
    video.Render(CScreenBloom::Get().GetUnread(), s_pClearAlphaMtl);
    video.ClearOverride(ZERO_RENDERSTATE_COLORWRITEENABLE);
}

// The sky and what the passes finish after it: the decals, whose light is that of the wall, by the alpha of the picture;
// what is far away and what is higher than the clouds. After them the alpha is as the passes have it: nothing, but for what
// shines into the bloom.
void CSceneManager::RenderWholeSky(const Walk &walk) {
    XBVideo &video = *XBVideo::GetVideo();
    video.OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
    video.SetGfxMode(GFXMODE_NORMAL);
    if (walk.rest)
        Draw_Sky();
    video.SetGfxMode(GFXMODE_WHOLE);
    bool foliage = false;
    for (short i = 0; walk.rest && i < video._Buckets[6].GetCount(); i++)
        foliage |= IsLitByPicture(video._Buckets[6][i]);
    if (walk.rest && (foliage || walk.blended) && !fsw::gpu::Get().ReadsPicture())
        video.CopyScreen();
    NextTurn();
    if (walk.items && walk.blended && picture::g_Options.solidDecals) {
        // -1: a solid one, which is there already but on what is no wall
        int last = 0;
        SetStencil(COUNT, 0x206, SOLID);
        ForItems(4, StandingScene::FIRST, [&](const auto &item) {
            const int layer = IsSolid(item) ? -1 : GetLayer(item);
            if (layer != last && layer < 0)
                SetStencil(NO_WALL, 0x202, NO_WALL);
            else if (layer != last)
                SetStencil(COUNT, 0x206, SOLID | layer);
            last = layer;
            return true;
        }, [&](ZeroRenderItem &item) { video.RenderItem(item, video._Lighting[item._nLighting]._nLights); });
        LeaveStencil();
    } else if (walk.items && walk.blended) {
        video.RenderBucket(4, 1);
    }
    if (foliage)
        ForItems(6, StandingScene::FIRST, [](const auto &item) { return IsLitByPicture(item); },
                [&](ZeroRenderItem &item) { video.RenderItem(item, 0); });
    NextTurn();
    if (walk.items) {
        if (CountOf(video, 0xe))
            CSkyDomeEnvironment::Get().commitScatterConstants();
        video.RenderBucket(0xe, 1);
        ForItems(5, StandingScene::FIRST, [&](const auto &item) { return IsAfterSky(item, walk.sky); },
                [&](ZeroRenderItem &item) { video.RenderItem(item, video._Lighting[item._nLighting]._nLights); });
    }
    if (walk.sparse && walk.rest)
        MarkUnread();
    if (walk.sparse)
        SetStencil(NO_WALL, 0x202, 0);
    if (walk.rest)
        EmptyAlpha();
    else
        video.SetGfxMode(GFXMODE_NORMAL);
    NextTurn();
    video.OverrideState(ZERO_RENDERSTATE_COLORWRITEENABLE, ALPHA);
    if (walk.items && _bGlow) {
        video.SetGfxMode(GFXMODE_SPECULAR);
        for (int bucket : {0, 1})
            ForItems(bucket, StandingScene::GLOW, [](const auto &item) { return Glows(item) && HasShine(item); },
                    [&](ZeroRenderItem &item) { video.RenderItem(item, 0); });
        video.SetGfxMode(GFXMODE_NORMAL);
    }
    if (walk.rest) {
        skyInfo.skyFlags &= ~4;  // the clouds have no alpha
        Draw_Sky(true);
        skyInfo.skyFlags = walk.sky;
    }
    video.ClearOverride(ZERO_RENDERSTATE_COLORWRITEENABLE);
    if (walk.sparse)
        LeaveStencil();
}

// What is sorted by its distance and has a light of its own. Where two threads draw, there is a turn for each thing that draws itself:
// what lies behind it comes first
void CSceneManager::RenderSorted(const Walk &walk) {
    XBVideo &video = *XBVideo::GetVideo();
    ZeroBucket &bucket = video._Buckets[6];
    const ZeroColor tweak = video._TweakColor;
    bucket.Sort();
    video.PrepareItems();
    auto between = _DrawThemselves.begin();
    for (short i = 0; i < bucket.GetCount(); i++) {
        ZeroRenderItem &item = bucket[i];
        if (IsLitByPicture(item))
            continue;
        for (; !walk.rest && between != _DrawThemselves.end() && *between < bucket._Keys[i]; ++between)
            NextTurn();
        video.RenderItem(item, video._Lighting[item._nLighting]._nLights);
        if (!walk.items)
            NextTurn();
    }
    for (; !walk.rest && between != _DrawThemselves.end(); ++between)
        NextTurn();
    video._pKnown->Leave(video);
    video._TweakColor = tweak;
}

// The passes of the original for all that is lit, up to the fog over the screen
void CSceneManager::RenderInPasses(bool less) {
    XBVideo &video = *XBVideo::GetVideo();
    const auto on = [&](ZeroRenderStateType state, int value) { video.OverrideState(state, value); };
    const auto off = [&](ZeroRenderStateType state) { video.ClearOverride(state); };
    const auto shiny = [&](int bucket, uint32_t flags) {
        on(ZERO_RENDERSTATE_SPECULARENABLE, 1);
        video.RenderBucket(bucket, flags);
        off(ZERO_RENDERSTATE_SPECULARENABLE);
    };
    const auto count = [&](int bucket) { return video._Buckets[bucket].GetCount(); };

    // The original begins with what has holes and leaves the alpha alone there, so that a whole screen of light is worked
    // out behind the walls that come last. Here the holes are last and what is lit at once writes the alpha 0 it finds there
    // in the original: the fog over the screen goes by it. The picture is the same. Still first is what also fades at the
    // edges of its holes (a part of one figure), into the empty picture.
    video.SetGfxMode(GFXMODE_AMBIENT);
    on(ZERO_RENDERSTATE_FOGENABLE, 0);
    on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
    video.RenderBucket(5, 0x21);
    off(ZERO_RENDERSTATE_COLORWRITEENABLE);
    XBDrawState &state = video.GetDrawState();
    state.SetAlphaZero(true);
    video.RenderBucket(1, 1);
    state.SetAlphaZero(false);
    video.OverridePaint(255, 255, 255, 128);
    on(ZERO_RENDERSTATE_SPECULARENABLE, 1);
    video.RenderBucket(0, 1);
    video.RenderBucket(0xc, 1);
    off(ZERO_RENDERSTATE_SPECULARENABLE);
    video.OverridePaint(0xffff, 0xffff, 0xffff, 0xffff);
    state.SetAlphaZero(true);
    video.RenderBucket(0xb, 1);
    shiny(0xd, 1);
    video.RenderBucket(5, 0x40);
    shiny(0xe, 1);
    state.SetAlphaZero(false);
    off(ZERO_RENDERSTATE_FOGENABLE);

    if (_Details.shadows && !g_DebugShadows && video._EnableGfx[GFX_ENABLE_SHADOWS] && count(2)) {
        video.SetGfxMode(GFXMODE_SHADOWVOLUME);
        video.RenderBucket(2, 1);
        CParticleManager::Get().Render();
        video.SetGfxMode(GFXMODE_NORMAL);
        RenderShadowQuad();
    } else {
        CParticleManager::Get().Render();
    }

    video.SetGfxMode(GFXMODE_LIGHT);
    if ((_DebugFlags & 1) && !less) {
        on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
        video.RenderBucket(0, 0);
        off(ZERO_RENDERSTATE_COLORWRITEENABLE);
    }

    video.SetGfxMode(GFXMODE_COLOR_FB);
    on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
    on(ZERO_RENDERSTATE_ZWRITEENABLE, 0);
    if (_DebugFlags & 4) {
        if (count(0xd) || count(0xb) || count(1))
            video.CopyScreen();
        shiny(0xd, 0);
        // How many of these lie over each other, for the shine of skin
        on(ZERO_RENDERSTATE_STENCILFUNC, 0x207);
        on(ZERO_RENDERSTATE_STENCILPASS, 0x1e02);
        on(ZERO_RENDERSTATE_STENCILFAIL, 0x1e00);
        on(ZERO_RENDERSTATE_STENCILZFAIL, 0x1e00);
        const auto lit = [&](ZeroRenderItem &item) { video.RenderItem(item,
                video._Lighting[item._nLighting]._nLights); };
        on(ZERO_RENDERSTATE_STENCILENABLE, 1);
        for (short i = 0; i < count(0xb); i++)
            lit(video._Buckets[0xb][i]);
        off(ZERO_RENDERSTATE_STENCILENABLE);
        for (short i = 0; i < count(1); i++) {
            ZeroRenderItem &item = video._Buckets[1][i];
            const bool skin = IsSkin(item);
            if (skin)
                on(ZERO_RENDERSTATE_STENCILENABLE, 1);
            lit(item);
            if (skin)
                off(ZERO_RENDERSTATE_STENCILENABLE);
        }
        for (ZeroRenderStateType state : {ZERO_RENDERSTATE_STENCILZFAIL, ZERO_RENDERSTATE_STENCILFAIL,
                     ZERO_RENDERSTATE_STENCILPASS, ZERO_RENDERSTATE_STENCILFUNC})
            off(state);
    }
    off(ZERO_RENDERSTATE_ZWRITEENABLE);
    off(ZERO_RENDERSTATE_COLORWRITEENABLE);

    video.SetGfxMode(GFXMODE_NORMAL);
    video.CopyTexture(video.GetBackbuffer(), video.GetBlurTexture(), 1.0f, false);
    video.SetGfxMode(GFXMODE_COLOR);
    if (_DebugFlags & 2) {
        on(ZERO_RENDERSTATE_ZWRITEENABLE, 0);
        shiny(0xc, 0);
        video.RenderBucket(0, 0);
        off(ZERO_RENDERSTATE_ZWRITEENABLE);
    }
    video.SetGfxMode(GFXMODE_NORMAL);
    if (!(_DebugFlags & 0x10))
        on(ZERO_RENDERSTATE_COLORWRITEENABLE, ALPHA);
    RenderFogQuad();
    if (!(_DebugFlags & 0x10))
        off(ZERO_RENDERSTATE_COLORWRITEENABLE);
}

// The passes of a frame, by the materials' buckets: 0 lit in passes (opaque), 0xc the same with two lit sides, 1 lit at
// once, 0xb skin, 0xd and 0xe with the light of the first pass, 2 shadow volumes, 3 and 8 without light, 4 blended by
// the picture so far, 5 translucent, 6 objects that draw themselves, 7 last, 9 water, 10 fur and grass, 0xf the mirror
void CSceneManager::Render_Xbox() {
    XBVideo &video = *XBVideo::GetVideo();
    Walk walk;
    walk.less = IsLevel({"levels.mo_end", "campaigns.mo_mp"});
    walk.whole = picture::g_Options.onePass && (_DebugFlags & 7) == 7 && !CountOf(video, 0xc);
    if (!walk.whole) {
        StandingScene::Get().Dissolve();
        StandingScene::GetMirrored().Dissolve();
    }
    walk.shadows = _Details.shadows && !g_DebugShadows && video._EnableGfx[GFX_ENABLE_SHADOWS] && CountOf(video, 2);
    walk.blended = _DebugFlags & 0x40 && CountOf(video, 4);
    walk.solids = walk.whole && walk.blended && FindSolidDecals(video);
    if (walk.solids)
        video.ClearStencilBuffer(NO_WALL);
    walk.water = CountOf(video, 9) != 0;
    walk.reflects = walk.water && XBWaterManager::Get().reflectionsEnabled() && !walk.less;
    walk.mirrors = MirrorsScene();
    walk.sparse = walk.whole && _Details.bloom && _DebugFlags & 0x200;
    walk.sky = skyInfo.skyFlags;
    if (walk.reflects)
        video.GetReflectionBuffer(), video.GetReflectionDepthBuffer();
    _bGlow = false;
    _nFigureMask = walk.whole ? FIGURE : -1;
    if (picture::g_Options.onePass)
        MakeClearAlpha();
    if (picture::g_Options.onePass && !walk.whole)
        EmptyAlpha();
    if (walk.whole)
        CParticleManager::Get().Render();  // (the smoke is submitted: RenderSorted)
    if (XBTwoLists &lists = XBTwoLists::Get(); walk.whole && lists.CanSplit()) {
        _SecondWalk = walk;
        _SecondWalk.rest = walk.items = false;
        _DrawThemselves.clear();
        for (short i = 0; i < video._Buckets[6].GetCount(); i++)
            if (const ZeroRenderItem &item = video._Buckets[6][i]; item._nPrim < 0 && !item._bLitByPicture)
                _DrawThemselves.push_back(video._Buckets[6]._Keys[i]);
        std::sort(_DrawThemselves.begin(), _DrawThemselves.end());
        lists.Split(video, [](void *self) {
            auto &scene = *static_cast<CSceneManager *>(self);
            scene.RenderPasses(scene._SecondWalk);
        }, [](void *self) { static_cast<CSceneManager *>(self)->EndPicture(); }, this);
    }
    RenderPasses(walk);
}

// What can stand in the level does so before its first picture, wherever it is and wherever the camera looks: its draws are made once,
// in pictures that nobody sees, and are known from then on. Else they are made as things come into the view, some in each picture; and
// at a cut that is nearly all there is to see, for a second or two
void CSceneManager::StandAll() {
    static constexpr size_t PARTS = 512;  // in one such picture
    static constexpr size_t SPARE = size_t{16} << 20;  // with less memory left the rest of the level comes as it is seen
    XBVideo &video = *XBVideo::GetVideo();
    StandingScene &standing = StandingScene::Get();
    XBKnownDraws &known = XBKnownDraws::Get();
    const auto start = std::chrono::steady_clock::now();
    const uint64_t kept = known._nKept;
    const unsigned short lighting = video._nLighting;
    const ZeroVector3 sun = video._TweakSunDir;
    video._nLighting = 1;
    video.SetTweakSunDir(video._SunDir);
    _SecondWalk = {.items = true, .rest = false, .less = IsLevel({"levels.mo_end", "campaigns.mo_mp"}), .whole = true,
            .shadows = _Details.shadows && !g_DebugShadows && video._EnableGfx[GFX_ENABLE_SHADOWS], .blended = (_DebugFlags & 0x40) != 0,
            .solids = false, .water = false, .reflects = false, .mirrors = false,
            .sparse = _Details.bloom && _DebugFlags & 0x200, .sky = skyInfo.skyFlags};
    _nFigureMask = FIGURE;
    std::vector<LitObject *> things;
    const size_t heap = fsw::HeapInUse();
    size_t count = 0, all = 0;
    uint32_t i = 0;
    while (i < _dwNumObjects && fsw::HeapLeft() >= SPARE && standing.Begin()) {
        size_t parts = 0;
        for (things.clear(); i < _dwNumObjects && parts < PARTS; i++)
            if (LitObject &lit = _lpObjects[i]; !(lit._Flags & LIT_REMOVED) && GetKind(lit) & LIT_PLAIN)
                if (const size_t some = standing.TakeUnseen(lit)) {
                    parts += some;
                    things.push_back(&lit);
                }
        for (ZeroBucket &bucket : video._Buckets)
            bucket.Clear(true);
        ZeroBucket::ResetItems();
        known.NewPicture();
        if (!standing.Begin())
            break;
        standing.Show(things);
        _SecondWalk.solids = FindSolidDecals(video);
        XBTwoLists::Get().DrawUnseen(video, [](void *self) {
            auto &scene = *static_cast<CSceneManager *>(self);
            scene.RenderPasses(scene._SecondWalk);
        }, this);
        ZeroBucket::ResetItems();
        count += things.size(), all += parts;
    }
    standing.End();
    video._nLighting = lighting;
    video.SetTweakSunDir(sun);
    if (count)
        fsw::log::print("standing after %u pictures: %u things, %u parts, %u passes of them known, up to object %u of %u; %.0f ms, %d KiB of memory",
                static_cast<unsigned>(_nWithout), static_cast<unsigned>(count), static_cast<unsigned>(all), static_cast<unsigned>(known._nKept - kept), static_cast<unsigned>(i),
                static_cast<unsigned>(_dwNumObjects), std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count(),
                static_cast<int>(static_cast<std::ptrdiff_t>(fsw::HeapInUse() - heap) / 1024));
}

void CSceneManager::RenderPasses(const Walk &walk) {
    XBVideo &video = *XBVideo::GetVideo();
    ZeroCamera *camera = video._pCamera;
    const auto on = [&](ZeroRenderStateType state, int value) { video.OverrideState(state, value); };
    const auto off = [&](ZeroRenderStateType state) { video.ClearOverride(state); };
    const auto shiny = [&](int bucket, uint32_t flags) {
        on(ZERO_RENDERSTATE_SPECULARENABLE, 1);
        video.RenderBucket(bucket, flags);
        off(ZERO_RENDERSTATE_SPECULARENABLE);
    };
    const bool whole = walk.whole;
    if (whole)
        RenderWhole(walk);
    else
        RenderInPasses(walk.less);

    if (walk.solids)
        RenderSolidDecals(walk);
    if (walk.items && _Details.specular && (_DebugFlags & 0x400) && !walk.less) {
        video.SetGfxMode(GFXMODE_SPECULAR);
        const auto shines = [&](const auto &item) { return HasShine(item) && (_bGlow = _bGlow || Glows(item), true); };
        const bool covered = whole && picture::g_Options.solidDecals;  // (perhaps by nothing: the known draws stay the same)
        if (whole)
            on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
        if (covered)
            SetStencil(COUNT, 0x204, SOLID);
        for (int bucket : {0, 1})
            ForChosen(bucket, StandingScene::SHINE, shines, [&](ZeroRenderItem &item) {
                const bool glow = !whole && (item._pObject->_Flags >> 20 & 1) != 0;
                if (glow)
                    on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGBA);
                video.RenderItem(item, 0);
                if (glow)
                    off(ZERO_RENDERSTATE_COLORWRITEENABLE);
            });
        if (!whole)
            on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
        ForChosen(0xb, StandingScene::SHINE, [](const auto &item) { return HasShine(item); }, [&](ZeroRenderItem &item) { video.RenderItem(item, 0); });
        if (covered)
            LeaveStencil();
        off(ZERO_RENDERSTATE_COLORWRITEENABLE);
    }

    video.SetGfxMode(GFXMODE_NORMAL);
    if (whole)
        RenderWholeSky(walk);
    else
        Draw_Sky();
    video.SetGfxMode(GFXMODE_NORMAL);
    on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
    if (walk.rest)
        video.RenderBucket(8, 1);
    NextTurn();
    if (!walk.rest)  // the flags in it draw themselves and come first
        video.RenderBucket(8, 1);
    off(ZERO_RENDERSTATE_COLORWRITEENABLE);
    if (walk.items)
        video.RenderBucket(3, 1);

    if (walk.reflects) {
        video.SetGfxMode(GFXMODE_NORMAL);
        video.SaveRenderTarget();
        video.SetRenderTarget(video.GetReflectionBuffer(), video.GetReflectionDepthBuffer());
        if (walk.rest) {
            video.BlitFill(ZeroColor(0u));
            video.ClearZBuffer();
        }
    }
    NextTurn();
    if (walk.reflects) {
        if (walk.items && walk.mirrors) {
            video.SetGfxMode(GFXMODE_NORMAL);
            on(ZERO_RENDERSTATE_ALPHABLENDENABLE, 0);
            on(ZERO_RENDERSTATE_CULLMODE, 0x901);
            for (int bucket : {0, 0xf, 5, 1})
                video.RenderBucket(bucket, 0x18);
            off(ZERO_RENDERSTATE_CULLMODE);
            off(ZERO_RENDERSTATE_ALPHABLENDENABLE);
        }
        if (walk.rest) {
            skyInfo.skyFlags |= 0x1000;
            on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
            Draw_Sky();
            off(ZERO_RENDERSTATE_COLORWRITEENABLE);
            skyInfo.skyFlags &= ~0x1000;
        }
        video.RestoreRenderTarget();
    }
    if (walk.rest && walk.water) {
        XBWaterManager &water = XBWaterManager::Get();
        water.update();
        water.dirtyElements();
        video.SetGfxMode(GFXMODE_NORMAL);
        if (water.showsBehind())
            video.CopyTexture(video.GetBackbuffer(), video.GetTempbuffer2(), 1.0f, false);
        video.RenderBucket(9, 8);
    } else if (walk.rest && XBWaterManager::Get().isLeftOut() && walk.mirrors) {
        video.LeaveMirror();
    }

    video.SetGfxMode(GFXMODE_COLOR_FB);
    on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
    if (_DebugFlags & 0x40 && !whole)
        video.RenderBucket(4, 1);
    if (_DebugFlags & 8 && !whole) {
        if (CountOf(video, 0xe) || CountOf(video, 5))
            video.CopyScreen();
        CSkyDomeEnvironment::Get().commitScatterConstants();
        shiny(0xe, 0);
        video.RenderBucket(5, 0);
    }
    video.SetGfxMode(GFXMODE_NORMAL);
    if (walk.rest) {
        on(ZERO_RENDERSTATE_CULLMODE, 0);
        on(ZERO_RENDERSTATE_ZBIAS, 2);
        video.SetCustom(0, ZeroVector4(0.03125f, 0.5f, 0.0f, 0.0f));
        CDecalManager::Get().Render(camera);
        off(ZERO_RENDERSTATE_ZBIAS);
        off(ZERO_RENDERSTATE_CULLMODE);
        video.SetGfxMode(GFXMODE_COLOR_FB);
        CEffectsManager::Get().Render(camera);
    }
    off(ZERO_RENDERSTATE_COLORWRITEENABLE);

    video.SetGfxMode(GFXMODE_NORMAL);
    if (walk.rest) {
        video.SetLightMask(0);
        DrawGrenadeCursor(camera);
        video.SetLightMask(10);
    }
    on(ZERO_RENDERSTATE_COLORWRITEENABLE, RGB);
    NextTurn();
    if (whole && _DebugFlags & 0x80)
        RenderSorted(walk);
    else if (_DebugFlags & 0x80)
        video.RenderBucket(6, 1);
    NextTurn();
    if (walk.items && _DebugFlags & 0x100)
        video.RenderBucket(7, 1);
    off(ZERO_RENDERSTATE_COLORWRITEENABLE);
    if (!walk.rest)
        return;
    if (_Details.bloom && _DebugFlags & 0x200)
        CScreenBloom::Get().Render();
    if (video._Buckets[10].GetCount()) {
        // The original can also draw shadows into the smoke, from pictures of the objects before it. No level asks for
        // them
        XBVoxelManager::Get().update();
        XBVoxelManager::Get().dirtyVoxels();
        video.SetGfxMode(GFXMODE_NORMAL);
        CVoxelManager &voxels = CVoxelManager::Get();
        for (short i = 0; i < video._Buckets[10].GetCount(); i++) {
            ZeroRenderItem &item = video._Buckets[10][i];
            for (unsigned int n = 0; n < voxels._dwNumVoxels; n++) {
                if (static_cast<ZeroObject *>(voxels._voxels[n]._lpObject) == item._pObject) {
                    if (voxels._voxels[n]._lpVoxel)
                        video.RenderVoxelItem(item);
                    break;
                }
            }
        }
    }
    if (g_CameraManager->_CameraDeath._bDrops)
        video.CopyTexture(video.GetBackbuffer(), video.GetTempbuffer2(), 1.0f, false);
}

void CSceneManager::ClearData() {
    if (_pGraphRoot)
        _pGraphRoot->Release();
    _pGraphRoot = nullptr;
    _bShowCharacters = _bHideWorld = _bShowAllLods = _bShowTopLods = _bPostLoadState = false;
    _lBoundID = 1;
    _nPixelThreshold = 10;
    _bShowSpheres = false;
    _bRenderOccluders = _bRenderBounds = _bCullObjects = _bUpdateCulling = true;
    _pLightTree = nullptr;
    delete[] _lplpDynamicObjects;
    _lplpDynamicObjects = nullptr;
    delete[] _lplpDisplayList;
    _lplpDisplayList = nullptr;
    delete[] _lpObjects;
    _lpObjects = nullptr;
    _OccColor = ZeroColor(0xff000000u);
    _dwNumDynamicObjects = _dwNumDisplayListObjects = _dwNumObjects = 0;
}

// The menus' space: x and y in pixels of width x height, the origin in the upper left corner. In a window narrower than
// 4:3 it stands in the middle, in the shape of its texts
void CSceneManager::SetUIMatrices(int width, int height) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const auto w = static_cast<float>(width), h = static_cast<float>(height);
    const float near = w * 0.5f, far = near + 1.0f;
    ZeroMatrix proj, view = GetIdentityMatrix();
    proj.front___.Set(near * 2.0f / w, 0.0f, 0.0f, 0.0f);
    proj.up___.Set(0.0f, 0.0f - near * 2.0f / (h * XBVideo::GetVideo()->GetTall()), 0.0f, 0.0f);
    proj.right___.Set(0.0f, 0.0f, far / (far - near), 1.0f);
    proj.posit___.Set(0.0f, 0.0f, 0.0f - far * near / (far - near), 0.0f);
    view.posit___.Set(w * -0.5f, h * -0.5f, near, 1.0f);
    video.SetProjMatrix(proj);
    video.SetViewMatrix(view);
}

void CSceneManager::RenderSolids() {
    UNPORTED("CSceneManager::RenderSolids");  // inlined
}

void CSceneManager::AddStaticObject(ZeroObject *, uint32_t) {
    UNPORTED("CSceneManager::AddStaticObject");  // inlined
}

void CSceneManager::AddDynamicObject(ZeroObject *, uint32_t) {
    UNPORTED("CSceneManager::AddDynamicObject");  // inlined
}

ZeroObject *CSceneManager::FindInactiveObj(CRC) {
    UNPORTED_RETURN("CSceneManager::FindInactiveObj", ZeroObject *);  // inlined
}

ZeroMaterial *CSceneManager::GetBoundMaterial(ZeroVideo *) {
    UNPORTED_RETURN("CSceneManager::GetBoundMaterial", ZeroMaterial *);  // inlined
}

void CSceneManager::SetOccColor(ZeroColor value) {
    _OccColor = value;  // inlined
}

ZeroObject *CSceneManager::GetWorldRoot() {
    return _pGraphRoot;  // inlined
}

bool CSceneManager::InitBlock(const char *, float) {
    UNPORTED_RETURN("CSceneManager::InitBlock", bool);  // inlined
}

void CSceneManager::AddSoftOccluder(toccluder &) {
    UNPORTED("CSceneManager::AddSoftOccluder");  // inlined
}

void CSceneManager::SetupConsole() {
    UNPORTED("CSceneManager::SetupConsole");  // inlined
}

void CSceneManager::Render_PC_FP() {}

void CSceneManager::Render_PC_PP() {}

ZeroObject *CSceneManager::FindByNameStrStrRec(const char *, ZeroObject *) {
    UNPORTED_RETURN("CSceneManager::FindByNameStrStrRec", ZeroObject *);  // inlined
}

ZeroObject *CSceneManager::FindByNameRec(const char *, ZeroObject *) {
    UNPORTED_RETURN("CSceneManager::FindByNameRec", ZeroObject *);  // inlined
}

bool CSceneManager::SetupSceneHouses(ZeroObject *) {
    UNPORTED_RETURN("CSceneManager::SetupSceneHouses", bool);  // inlined
}

bool CSceneManager::IsSoftwareOcclusionCulling() const {
    return _bSoftwareCulling;  // inlined
}

void CSceneManager::ClearAlpha() {}

ZeroObject *CBoundObject::GetOwnerObject() const {
    return _bShadow && _pLinkedBound ? _pLinkedBound->_pObject : _pObject;  // inlined
}

CBoundObject *CBoundObject::GetOwnerBound() const {
    return _pLinkedBound;  // inlined
}

int CSceneLight::AddRef() {
    return ++_lRefCount;  // inlined
}

int CSceneLight::Release() {
    const int count = --_lRefCount;  // inlined
    if (count < 1)
        delete this;
    return count;
}

int CSceneLight::GetRefCount() const {
    return _lRefCount;  // inlined
}

const ZeroColorValue &CSceneLight::GetCurrentColor() const {
    return _Color;  // inlined
}

const ZeroVector3 &CSceneLight::GetCurrentPos() const {
    return _Pos;  // inlined
}

float CSceneLight::GetCurrentRadius() const {
    return _Pos.w;  // inlined
}

void CSceneLight::Reset(const ZeroVector3 &pos) {
    SetPosition(pos);  // inlined
    _bDirtyPos = 1;
    _fTime = 0.0f;
}

bool CSceneLight::AffectsDynamic() const {
    return _bAffectDynamic;  // inlined
}

bool CSceneLight::AffectsStatic() const {
    return _bAffectStatic;  // inlined
}

void CSceneLight::AffectDynamic(bool value) {
    _bAffectDynamic = value;  // inlined
}

void CSceneLight::AffectStatic(bool value) {
    _bAffectStatic = value;  // inlined
}

ZeroPointLight *CSceneLight::GetPointLight() {
    return this;  // inlined
}

void CSceneLight::SetPersistent(bool value) {
    _bPersistent = value;  // inlined
}

void CSceneLight::SetAnimType(int value) {
    _eAnimType = value;  // inlined
}

void CSceneLight::SetColors(const ZeroColorValue &first, const ZeroColorValue &second) {
    _akColors[0] = first;  // inlined
    _akColors[1] = second;
}

void CSceneLight::SetParent(ZeroObject *value) {
    if (value)
        value->AddRef();  // inlined
    if (_pParent)
        _pParent->Release();
    _pParent = value;
}

float ZeroPointLight::GetRange() {
    return _Pos.w;  // inlined
}

ZeroVector3 &ZeroPointLight::GetPos() {
    return _Pos;  // inlined
}

ZeroColorValue &ZeroPointLight::GetColor() {
    return _Color;  // inlined
}

CDelayedRelease::CDelayedRelease(ZeroUnknown *object, int count) : _pObj(object), _count(count) {}  // inlined

CDelayedRelease::CDelayedRelease() : _pObj(nullptr), _count(0) {}  // inlined

void LitObject::Setup(ZeroObject *pObj, uint32_t Flags) {
    pObj->AddRef();  // inlined
    _pObject = pObj;
    _nLighting = 0;
    _Seen = _SeenBefore = 0;
    _bSunDone = _bWalls = false;
    _nSun = 0;
    _Flags = Flags & ~(LIT_VISIBLE | LIT_IN_SHADOW | LIT_REMOVED);
    if (Flags & LIT_DYNAMIC)
        _OldPos.Set(FLT_MAX, FLT_MAX, FLT_MAX);
    else
        _OldPos = pObj->_WorldMtx.posit___;
}

}  // namespace fswth
