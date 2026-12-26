#include "fswth/objects/props/CAnimProp.h"

#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/cellmap/CAIDynamicCellPrototype.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/GameWorld.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/CLODObject.h"
#include "fswth/objects/foliage/CAnimGrass.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/utility/CBitStream.h"

#include <cmath>

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CAnimProp,WLDAnimProp,CAnimProp> g_AnimProp("animprop");
[[maybe_unused]] static CObjectFactoryT<CAnimProp,WLDAnimProp,CAnimProp> g_AmbientAnimProp("ambientanimprop");
[[maybe_unused]] static CObjectFactoryT<CAnimProp,WLDAnimProp,CAnimProp> g_CinemaCamAnimProp("cinema_cam");
const ZeroRttiInfo CAnimProp::rtti("CAnimProp");

CAnimProp::CAnimProp()
    : _pCurAnim(nullptr), _pIdleAnim(nullptr), _pLoopAnim(nullptr),
      _fTime(CRandomManager::Get().GetPropRand().GetRandFloat()), _fSpeed(1.0f), _bActive(1), _bLoop(1), _bAmbient(0),
      _bHasHavok(0), _bAsked(0), _bShownInParts(0), _pDynamicCell(nullptr), _pSceneRoot(nullptr) {}

void CAnimProp::Render(uint32_t nFlags) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const ZeroColor paint = video._MtlPaintOverride;
    video._MtlPaintOverride = _kMaterialColor;
    ZeroObject::Render(nFlags);
    video._MtlPaintOverride = paint;
}

static bool HasFadingPart(const ZeroObject &kObject) {
    for (const ZeroObject *part = kObject.GetChild(); part; part = part->GetSibling())
        if (part->IsTypeID(CLODObject::rtti.typeId) || HasFadingPart(*part))
            return true;
    return false;
}

void CAnimProp::InitInstance(const WLDAnimProp *pDesc) {
    CAnimObject::InitInstance(pDesc->name, pDesc->mesh, CRC(0));
    _bShownInParts = HasFadingPart(*this);
    SetLocalMatrix(pDesc->matrix);
    UpdateWorldMatrix(true);
    if (pDesc->gfxFlags & 1)
        SetFlagsRecursive(FLAG_REFLECT, FLAG_REFLECT);
    if (pDesc->gfxFlags & 2)
        SetFlagsRecursive(0x100000, 0x100000);
    if (!(pDesc->gfxFlags & 4) || CGameWorld::_bGoreOption)
        CSceneManager::Get().AddSceneObject(FindSceneRoot(), 6 | CSceneManager::POSED_LATE);
    CPropManager::Get().AddAnimProp(this);
    if (_Animations) {
        _pIdleAnim = _Animations->Find(CRC("default"));
        if (!_pIdleAnim)
            _pIdleAnim = _Animations->Find(CRC("slow"));
        if (!_pIdleAnim)
            _pIdleAnim = _Animations->Find(CRC("main"));
        _pLoopAnim = _Animations->Find(CRC("loop"));
        _pCurAnim = _pIdleAnim;
        _bLoop = !_pLoopAnim;
    }
    _bAmbient = pDesc->factory == CRC("ambientanimprop");
    if (pDesc->factory == CRC("cinema_cam"))
        _bActive = 0;
    _pDynamicCell = pDesc->cell < 0 ? nullptr :
            CAICellmap::Get().CreateDynamicCell(CAIDynamicCellPrototype::GetPrototypeByIndex(pDesc->cell),
                    pDesc->matrix, pDesc->name, 0.0f);
    if (_pDynamicCell)
        _pDynamicCell->_pObject = this;
    _kMaterialColor = ZeroColor(static_cast<uint32_t>(pDesc->color));
    if (!_bAmbient)
        SetupHavok(pDesc);
}

CAnimProp *CAnimProp::CreateAnimProp(const WLDAnimProp *pDesc) {
    return CBaseFactoryT<CAnimProp,WLDAnimProp>::CreateObject(pDesc->factory, pDesc);
}

bool CAnimProp::StartAnimation(CRC crcName, bool bLoop, float fStart, float fSpeed) {
    _pCurAnim = _Animations->Find(crcName);
    if (!_pCurAnim)
        return false;
    _fTime = fStart;
    _bLoop = bLoop;
    _fSpeed = fSpeed;
    return true;
}

void CAnimProp::SetHidden(bool isHidden) {
    if (_pSceneRoot != this)
        _pSceneRoot->SetHidden(isHidden);
    ZeroObject::SetHidden(isHidden);
}

ZeroObject *CAnimProp::FindSceneRoot() {
    _pSceneRoot = this;
    if (_Objects && _Objects[0] && !FindParentMesh(_Objects[0]->GetParent()) && !FindParentSibling(_Objects[0]))
        _pSceneRoot = _Objects[0];
    return _pSceneRoot;
}

bool CAnimProp::FindParentMesh(ZeroObject *pObject) const {
    for (; pObject && pObject != this; pObject = pObject->GetParent())
        if (pObject->_pMesh)
            return true;
    return false;
}

bool CAnimProp::FindParentSibling(ZeroObject *pObject) const {
    for (; pObject && pObject != this; pObject = pObject->GetParent())
        if (pObject->sibling || (pObject->parent && pObject->parent->child != pObject))
            return true;
    return false;
}

float CAnimProp::GetAnimLength(const char *pszName) {
    const CAnimation *anim = _Animations->Find(CRC(pszName));
    return anim ? anim->_Duration : 0.0f;
}

bool CAnimProp::Update(float dt) {
    if (!Advance(dt))
        return !_bActive;
    if (IsPosedLate()) {
        g_AnimCache.UnpackAnim(_pPose);
        FollowBodies(*this, true, false);
        return true;
    }
    ShowPose();
    if (_bHasHavok)
        UpdateHavok(this);
    return true;
}

bool CAnimProp::Advance(float dt) {
    if (!_bActive || !_Animations || !_pCurAnim)
        return false;
    _fTime += _fSpeed * dt;
    float time;
    if (!_bLoop && _pCurAnim->_Duration <= _fTime && !_pLoopAnim) {
        time = _pCurAnim->_Duration;
    } else {
        if (!_bLoop && _pCurAnim->_Duration <= _fTime) {
            _fTime -= _pCurAnim->_Duration;
            _pCurAnim = _pLoopAnim;
            _bLoop = 1;
        }
        time = std::fmod(_fTime, _pCurAnim->_Duration);
    }
    _pPose = _pCurAnim;
    _fPose = time / _pCurAnim->_Duration;
    return true;
}

void CAnimProp::SampleBone(int nBone, const CAnimation &kAnim) {
    const CAnimTrack *track = kAnim.Get(nBone);
    _Rot[nBone] = track->GetRotation(_fPose, nullptr);
    _Pos[nBone] = track->GetPosition(_fPose, nullptr);
}

void CAnimProp::SamplePose() {
    g_AnimCache.UnpackAnim(_pPose);
    for (int i = 0; i < _Animations->_BoneCount; i++)
        SampleBone(i, *_pPose);
    _pPose = nullptr;
}

void CAnimProp::ShowPose() {
    if (!_pPose)
        return;
    SamplePose();
    CAnimObject::Update();
}

void CAnimProp::Ask() {
    _bAsked = 1;
    ShowPose();
}

// Down to every body, and with bToRoot to _pSceneRoot too, which is an only child of only children: the parts on the way get the
// places that CAnimObject::Update would give them, and the bodies go there. (What is below a hidden part stays where it was)
// True: neither the object nor anything below it has a body, and it is marked so
bool CAnimProp::FollowBodies(ZeroObject &kObject, bool bToRoot, bool bHidden) {
    if (!bToRoot && (kObject._Flags & FLAG_BODILESS))
        return true;
    for (int i = _Animations->_BoneCount - 1; i >= 0; i--)
        if (_Objects[i] == &kObject) {
            SampleBone(i, *_pPose);
            kObject.SetLocalMatrix(ZeroMatrix(_Rot[i], ZeroVector4(_Pos[i], 1.0f)));
            break;
        }
    if (!bHidden)
        kObject.UpdateWorldMatrix(false);
    bool bNone = true;
    if (kObject.IsTypeID(CGameObject::rtti.typeId))
        if (CHavokBody *body = static_cast<CGameObject &>(kObject)._pRigidBody) {
            body->SetWorldMatrix(kObject._WorldMtx);
            bNone = false;
        }
    for (ZeroObject *part = kObject.GetChild(); part; part = part->GetSibling())
        bNone &= FollowBodies(*part, bToRoot && &kObject != _pSceneRoot, bHidden || (part->_Flags & FLAG_HIDDEN));
    if (bNone)
        kObject._Flags |= FLAG_BODILESS;
    return bNone;
}

void CAnimProp::SetupHavok(const WLDAnimProp *pDesc) {
    CHavokManager::Get().InitInstance(this, _crcMesh, 0);
    _bHasHavok = HasHavok(this);
}

bool CAnimProp::HasHavok(ZeroObject *pObject) {
    if (!pObject)
        return false;
    if (pObject->IsTypeID(CGameObject::rtti.typeId) && static_cast<CGameObject *>(pObject)->_pRigidBody)
        return true;
    for (ZeroObject *part = pObject->GetChild(); part; part = part->GetSibling())
        if (HasHavok(part))
            return true;
    return false;
}

void CAnimProp::UpdateHavok(ZeroObject *pObject) {
    if (!pObject)
        return;
    if (pObject->IsTypeID(CGameObject::rtti.typeId))
        if (CHavokBody *body = static_cast<CGameObject *>(pObject)->_pRigidBody)
            body->SetWorldMatrix(pObject->_WorldMtx);
    for (ZeroObject *part = pObject->GetChild(); part; part = part->GetSibling())
        UpdateHavok(part);
}

void CAnimProp::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CGameObject::LoadSave(pStream, pass);
    if (pass == LSP_SAVE)
        pStream->WriteBit((_Flags & FLAG_HIDDEN) != 0);
    else if (pass == LSP_LOAD)
        SetHidden(pStream->ReadBit());
}

void CAnimProp::AnimLoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bActive);
        pStream->WriteBit(_pCurAnim != nullptr);
        if (_pCurAnim) {
            pStream->WriteBit(_bLoop);
            pStream->WriteF32(_fTime);
            pStream->WriteF32(_fSpeed);
            pStream->WriteCRC(_pCurAnim->_NameCRC);
        }
    } else if (pass == LSP_LOAD) {
        _bActive = pStream->ReadBit();
        if (pStream->ReadBit()) {
            _bLoop = pStream->ReadBit();
            _fTime = pStream->ReadF32();
            _fSpeed = pStream->ReadF32();
            _pCurAnim = _Animations->Find(pStream->ReadCRC());
        }
    }
}

CRC CAnimProp::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

bool CAnimProp::IsActive() const {
    return _bActive != 0;  // inlined
}

ZeroObject *CAnimProp::GetSceneRoot() const {
    return _pSceneRoot;  // inlined
}

bool CAnimProp::IsAmbient() const {
    return _bAmbient != 0;  // inlined
}

void CAnimProp::SetAmbient(bool value) {
    _bAmbient = value;  // inlined
}

float CAnimProp::GetTime() const {
    return _fTime;  // inlined
}

CAnimation *CAnimProp::GetCurAnim() const {
    return _pCurAnim;  // inlined
}

CAIDynamicCell *CAnimProp::GetDynamicCell() const {
    return _pDynamicCell;  // inlined
}

bool CAnimProp::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CAnimObject::IsTypeID(idcrc);
}

CRC CAnimProp::GetTypeID() const {
    return rtti.GetTypeID();
}

bool CAnimProp::Activate(bool bActivate) {
    if ((_bActive != 0) == bActivate)
        return false;
    _bActive = bActivate;
    return true;
}

const char *CAnimProp::GetDebugName() const {
    return "CAnimProp";
}

CAnimProp::~CAnimProp() {}

}  // namespace fswth
