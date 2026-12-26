#include "fswth/objects/props/CProp.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/cellmap/CAIDynamicCellPrototype.h"
#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/utility/CBitStream.h"

#include <cmath>

namespace fswth {

const ZeroRttiInfo CProp::rtti("CProp");

static constexpr float SMOKE_FULL_TIME = 30.0f, SMOKE_LITE_TIME = 60.0f, SMOKE_FOREVER = 3.4028235e+38f;

// Turns the door on its hinge
static void TurnDoor(ZeroObject *pDoor, const ZeroVector3 &vAxis, float fAngle) {
    const float half = fAngle * 0.5f;
    const float s = Zero_sin(half);
    ZeroQuaternion turn;
    turn.x = s * vAxis.x;
    turn.y = s * vAxis.y;
    turn.z = s * vAxis.z;
    turn.s = Zero_cos(half);
    pDoor->SetLocalMatrix(ZeroMatrix(turn, ZeroVector4(0.0f, 0.0f, 0.0f, 1.0f)) * pDoor->GetLocalMatrix());
    pDoor->UpdateWorldMatrix(true);
}

bool CDoorSwing::Update(float dt) {
    if (_fDoorTimeRemaining > 0.0f) {
        if (_fDoorTimeRemaining < dt)
            dt = _fDoorTimeRemaining;
        TurnDoor(_pDoor, _vAxis, dt * _fDoorSpeed);
        _fDoorTimeRemaining -= dt;
        return true;
    }
    if (!_bFinished) {
        TurnDoor(_pDoor, _vAxis, _fDoorSpeed * _fDoorTimeRemaining);
        _bFinished = true;
    }
    return !_bClosing;
}

CPropMopp::CPropMopp(ZeroObject *pObject) {
    _pShape = nullptr;
    _nTriangles = 0;
    _pTriangleIndices = nullptr;
    _nVertices = 0;
    _pVertices = nullptr;
    _pReferences = nullptr;
    _nReferences = 0;
    _bReferencesResolved = true;
    _pReference = pObject;
}

CProp::CProp()
    : _pAIActor(nullptr), _pDynamicCell(nullptr), _pMountedWeapon(nullptr), _LastFramePos(0.0f, 0.0f, 0.0f),
      _LastKnownHavokPos(0.0f, 0.0f, 0.0f), _LastKnownHavokDir(0.0f, 0.0f, 0.0f), _bSmoke(false),
      _kSmokePosition(0.0f, 0.0f, 0.0f), _pSmokeEffect(nullptr), _pSmokeController(nullptr), _fSmokeTime(0.0f) {}

CProp::~CProp() {
    RemoveRigidBodies(this, true);
    _kMoppList.DeleteAll();
    if (_pSmokeEffect)
        _pSmokeEffect->Release();
    if (_pSmokeController) {
        _pSmokeController->Stop(true);
        _pSmokeController->Release();
    }
    if (_pMountedWeapon)
        _pMountedWeapon->Release();
    _kDoorList.DeleteAll();
}

void CProp::SetHidden(bool bHidden) {
    const bool was = (_Flags & FLAG_HIDDEN) != 0;
    if (_pDynamicCell)
        _pDynamicCell->SetActive(!bHidden);
    if (was && !bHidden)
        EnableHavok(false);
    else if (!was && bHidden)
        DisableHavok();
    ZeroObject::SetHidden(bHidden);
}

void CProp::SetupDynamicCell(CAIDynamicCell *pDynamicCell) {
    _pDynamicCell = pDynamicCell;
    _LastKnownHavokPos = GetWorldPositionSlow();
    _LastKnownHavokDir = GetWorldDirectionSlow();
    _LastKnownHavokDir.y = 0.0f;
    _LastFramePos = _LastKnownHavokPos;
    if (_pDynamicCell && _lCurrentHealth >= 0)
        _pDynamicCell->_pObject = this;
}

void CProp::SetupHavok(const WLDProp *pDesc) {
    CHavokManager::Get().InitInstance(this, _crcMesh, pDesc->ownGroup ? -1 : 0);
    CHavokManager::Get().InitPropInstance(this, _crcMesh);
    if (!_pRigidBody)
        return;
    if (CHavokUtils::GetEntityFilterLayer(_pRigidBody) != HK_LAYER_DYNAMIC_SPECIAL)
        CHavokUtils::SetEntityFilterLayer(_pRigidBody, HK_LAYER_DYNAMIC);
    if (pDesc->pinned && !_pRigidBody->isFixedOrKeyframed())
        CHavokUtils::Pin(_pRigidBody);
}

void CProp::Update(float dt, bool bForceUpdateCell) {
    if (_Flags & FLAG_HIDDEN) {
        if (_pDynamicCell)
            _pDynamicCell->SetActive(false);
    } else if (_pDynamicCell && _pRigidBody) {
        const ZeroVector3 position = GetWorldPositionFast();
        ZeroVector3 direction = GetWorldDirectionFast();
        direction.y = 0.0f;
        const float x = position.x - _LastFramePos.x, z = position.z - _LastFramePos.z;
        const float speed = Zero_sqrt(z * z + x * x) / dt;
        const bool moved = Zero_abs(position.x - _LastKnownHavokPos.x) > 0.2f ||
                Zero_abs(position.y - _LastKnownHavokPos.y) > 0.2f ||
                Zero_abs(position.z - _LastKnownHavokPos.z) > 0.2f ||
                !direction.NearlyEquals(_LastKnownHavokDir, 0.05f);
        const bool pinned = CHavokUtils::IsPinned(_pRigidBody);
        if ((pinned && moved) || bForceUpdateCell) {
            _pDynamicCell->SetActive(true);
            _pDynamicCell->SetMatrix(_WorldMtx, this);
            _pDynamicCell->Dirty();
            _LastKnownHavokPos = position;
            _LastKnownHavokDir = direction;
            g_bForceUpdateCharacters = true;
        } else if (pinned) {
            _pDynamicCell->SetActive(true);
        } else if (speed > 0.2f && _pDynamicCell->_pObject) {
            _pDynamicCell->SetActive(false);
            CAIManager::Get().AddMovingDynamicCell(_pDynamicCell);
        }
    }
    UpdateDoors(dt);
    UpdateSmoke(dt);
    _LastFramePos = GetWorldPositionFast();
}

void CProp::Render(uint32_t nFlags) {
    ZeroVideo &video = *ZeroVideo::GetVideo();
    const ZeroColor paint = video._MtlPaintOverride;
    video._MtlPaintOverride = _kMaterialPaint;
    CLODObject::Render(nFlags);
    video._MtlPaintOverride = paint;
}

void CProp::InitInstance(const WLDProp *pDesc) {
    InitInstance(pDesc, true);
}

void CProp::InitInstance(const WLDProp *pDesc, bool clone) {
    const bool save = CLoadSave::_bEnabled;
    CLoadSave::_bEnabled = false;
    LoadMesh(this, pDesc->mesh, clone);
    _crcMesh = pDesc->mesh;
    CLoadSave::_bEnabled = save;
    _bWeakCell = pDesc->killCover;
    if (pDesc->color) {
        _kMaterialPaint = ZeroColor(static_cast<uint32_t>(pDesc->color));
        _kMaterialPaint.a = 0xff;
    }
    id = pDesc->name;
    _lLODDistance = static_cast<short>(static_cast<int>(pDesc->lodDistance));
    _lCurrentHealth = _lOriginalHealth = pDesc->degradable ? _lMaxHealth : static_cast<short>(-1);
    if (child)
        GetChild()->SetLocalMatrix(GetIdentityMatrix());
    SetLocalMatrix(pDesc->matrix);
    UpdateWorldMatrix(true);
    CalcSphere(false, true);
    if (pDesc->gfxFlags & 1)
        SetFlagsRecursive(FLAG_REFLECT, FLAG_REFLECT);
    if (pDesc->gfxFlags & 2)
        SetFlagsRecursive(0x100000, 0x100000);
    if (ZeroObject *smoke = FindObjectByCRC(CRC("p_smoke_01"))) {
        const ZeroVector3 way = smoke->GetWorldPositionSlow() - GetWorldPositionFast();
        _kSmokePosition = ZeroVector3(_WorldMtx.front___.Dot(way), _WorldMtx.up___.Dot(way), _WorldMtx.right___.Dot(way));
        _bSmoke = true;
    }
    CPropManager::Get().AddProp(this, pDesc->cell >= 0, false);
    if (!(pDesc->gfxFlags & 4) || CGameWorld::_bGoreOption)
        CSceneManager::Get().AddSceneObject(this, 6);
    float shift = 0.0f;
    if (GetTypeID() == CRC("CVehicle"))
        shift = 0.0f - (_LocalMtx.size.y - _LocalMtx.offset.y);
    SetupDynamicCell(pDesc->cell < 0 ? nullptr :
            CAICellmap::Get().CreateDynamicCell(CAIDynamicCellPrototype::GetPrototypeByIndex(pDesc->cell),
                    pDesc->matrix, pDesc->name, shift));
    if (_bWeakCell && _pDynamicCell)
        _pDynamicCell->MakeWeak();
    SetupHavok(pDesc);
    if (_lCurrentHealth >= 0) {
        const float scale = CPropManager::Get().GetHealthModifier(pDesc->mesh);
        SetupBreakable(static_cast<int>(pDesc->health * 0.01f * scale), static_cast<int>(scale),
                static_cast<DAMAGE>(pDesc->dmgFlags & DAMAGE_MASK));
        CPropManager::Get().AddDegradable(this);
    }
}

void CProp::InitInstance(const WLDStationaryWeapon *pDesc) {
    InitInstance(pDesc, true);
    if (pDesc->weapon.NotEmpty())
        _pMountedWeapon = CMountedWeapon::CreateMountedWeapon(pDesc->weapon);
    if (_pMountedWeapon)
        if (ZeroObject *place = FindObjectByCRC(CRC("gun_position")))
            _pMountedWeapon->Attach(place);
    UpdateWorldMatrix(true);
}

void CProp::UpdateDoors(float dt) {
    for (auto *node = _kDoorList.first; node;) {
        auto *next = node->next;
        if (!node->info->Update(dt)) {
            delete node->info;
            _kDoorList.Remove(node);
        }
        node = next;
    }
}

bool CProp::AddDoorSwing(const ZeroVector3 &vAxis, float fVelocity, float fTotalRotation, CRC cDoorName,
        bool bSilent) {
    if (!AddDoorSwingOpen(vAxis, fVelocity, fTotalRotation, cDoorName, bSilent))
        return false;
    _kDoorList.last->info->_bClosing = true;  // forgotten when it has turned
    return true;
}

bool CProp::AddDoorSwingOpen(const ZeroVector3 &vAxis, float fVelocity, float fTotalRotation, CRC cDoorName,
        bool bSilent) {
    ZeroObject *door = FindObjectByCRC(cDoorName);
    if (!door)
        return false;
    for (auto *node = _kDoorList.first; node; node = node->next)
        if (node->info->_pDoor == door)
            return false;
    _kDoorList.Append(new CDoorSwing(door, fTotalRotation, vAxis, fVelocity));
    CPropManager::Get().MakePropUpdate(this);
    return true;
}

bool CProp::AddDoorSwingClose(CRC cDoorName, bool bSilent, float fVelocity) {
    ZeroObject *door = FindObjectByCRC(cDoorName);
    if (!door && cDoorName.NotEmpty())
        return false;
    bool found = false;
    for (auto *node = _kDoorList.first; node; node = node->next) {
        CDoorSwing &swing = *node->info;
        if ((swing._pDoor != door && door) || swing._bClosing)
            continue;
        found = true;
        swing._fDoorSpeed = fVelocity == 0.0f ? swing._fDoorSpeed * -1.0f : fVelocity;
        swing._bFinished = false;
        swing._bClosing = true;
        swing._fDoorTimeRemaining = swing._fTotalRotation / Zero_abs(swing._fDoorSpeed);
    }
    CPropManager::Get().MakePropUpdate(this);
    return found;
}

HK_MATERIAL CProp::GetMaterial() const {
    if (!_pRigidBody || !_pRigidBody->m_collidable.m_shape)
        return HK_MATERIAL_NONE;
    return CHavokUtils::GetShapeMaterial(_pRigidBody->m_collidable.m_shape, 0);
}

bool CProp::Kill() {
    if (_bKilled)
        return false;
    if (_pRigidBody)
        _pRigidBody->activate();
    _bKilled = -1;  // one bit with a sign
    KillDynamicCell();
    DisableHavok();
    if (_lCurrentHealth != _lOriginalHealth)
        CreateSmoke(false);
    return true;
}

void CProp::KillDynamicCell() {
    if (_pDynamicCell && _bWeakCell) {
        _pDynamicCell->SetActive(false);
        _pDynamicCell = nullptr;
    }
}

bool CProp::EnableHavok(bool bForce) {
    if (!_pRigidBody)
        return false;
    CHavokUtils::AttachBodyAndConstraints(_pRigidBody, bForce);
    return true;
}

bool CProp::DisableHavok() {
    if (!_pRigidBody || !_pRigidBody->getWorld())
        return false;
    CHavokUtils::UnPin(_pRigidBody);
    CHavokUtils::DetachBodyAndConstraints(_pRigidBody);
    return true;
}

void CProp::CreateSmoke(bool bLite) {
    if (!_bSmoke || _pSmokeEffect)
        return;
    CRC effect("e3_truckfire");
    if (bLite)
        effect.Append("_lite");
    ZeroMatrix place = YawMatrix(CRandomManager::Get().GetPropRand().GetRandFloat() * 3.1415927f);
    place[3] = ZeroVector4(_kSmokePosition, 1.0f);
    _pSmokeEffect = CParticleManager::Get().CreateEffect(effect, place);
    if (_pSmokeEffect) {
        _pSmokeEffect->Attach(this);
        _pSmokeEffect->AddRef();
        _pSmokeEffect->EnableWindsEx(static_cast<WIND>(~WIND_EXPLOSION), 0.5f);
    }
    if (bLite) {
        if (_pSmokeController) {
            _pSmokeController->Stop(false);
            _pSmokeController->Release();
            _pSmokeController = nullptr;
        }
    } else if (CSoundSource *source = CSoundEngine::Get().Get3DSource(SOUNDSOURCEPRIORITY_LOW)) {
        source->Attach(this);
        source->SetLocalMatrix(place);
        source->UpdateWorldMatrix(true);
        _pSmokeController = source->PlayControlled(CRC(static_cast<int>(0xe7049c99)));
        source->Release();
    }
    CPropManager::Get().MakePropUpdate(this);
}

void CProp::UpdateSmoke(float dt) {
    if (!_pSmokeEffect || _fSmokeTime == SMOKE_FOREVER)
        return;
    if (_fSmokeTime >= SMOKE_LITE_TIME) {
        _fSmokeTime = SMOKE_FOREVER;
        return;
    }
    const bool full = _fSmokeTime < SMOKE_FULL_TIME;
    _fSmokeTime += dt;
    if (full && _fSmokeTime >= SMOKE_FULL_TIME) {
        if (_pSmokeController) {
            _pSmokeController->Stop(false);
            _pSmokeController->Release();
            _pSmokeController = nullptr;
        }
        _pSmokeEffect->Kill();
        _pSmokeEffect->Release();
        _pSmokeEffect = nullptr;
        CreateSmoke(true);
    } else if (!full && _fSmokeTime >= SMOKE_LITE_TIME) {
        _pSmokeEffect->Kill();
        _pSmokeEffect->Release();
        _pSmokeEffect = nullptr;
    }
}

void CProp::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CGameObject::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_fSmokeTime != 0.0f);
        if (_fSmokeTime != 0.0f)
            pStream->WriteBits(static_cast<uint32_t>(_fSmokeTime < 63.0f ? _fSmokeTime : 0.0f), 6);
        pStream->WriteBits(static_cast<uint32_t>(_kDoorList.GetCount()) & 0xff, 8);
        for (auto *node = _kDoorList.first; node; node = node->next) {
            const CDoorSwing &swing = *node->info;
            pStream->WriteCRC(swing._pDoor->id);
            pStream->WriteMatrix(swing._pDoor->GetLocalMatrix());
            pStream->WriteF32(swing._fTotalRotation);
            pStream->WriteF32(swing._vAxis.x);
            pStream->WriteF32(swing._vAxis.y);
            pStream->WriteF32(swing._vAxis.z);
            pStream->WriteF32(swing._fDoorSpeed);
            pStream->WriteF32(swing._fDoorTimeRemaining);
            pStream->WriteBit(swing._bFinished);
            pStream->WriteBit(swing._bClosing);
        }
        pStream->WriteBit(_pDynamicCell != nullptr);
        if (_pDynamicCell) {
            pStream->WriteBit(_pDynamicCell->IsActive());
            pStream->WriteBit(_pDynamicCell->IsWeak());
        }
        pStream->WriteBits(_kMaterialPaint.r, 8);
        pStream->WriteBits(_kMaterialPaint.g, 8);
        pStream->WriteBits(_kMaterialPaint.b, 8);
        pStream->WriteBits(_kMaterialPaint.a, 8);
    } else if (pass == LSP_LOAD) {
        if (pStream->ReadBit()) {
            _fSmokeTime = static_cast<float>(pStream->ReadBits(6));
            CreateSmoke(_fSmokeTime >= SMOKE_FULL_TIME);
        }
        for (uint32_t left = pStream->ReadBits(8); left; left--) {
            ZeroObject *door = FindObjectByCRC(pStream->ReadCRC());
            door->SetLocalMatrix(pStream->ReadMatrix());
            const float total = pStream->ReadF32();
            ZeroVector3 axis;
            axis.x = pStream->ReadF32();
            axis.y = pStream->ReadF32();
            axis.z = pStream->ReadF32();
            const float speed = pStream->ReadF32();
            CDoorSwing *swing = new CDoorSwing(door, total, axis, speed);
            swing->_fDoorTimeRemaining = pStream->ReadF32();
            swing->_bFinished = pStream->ReadBit();
            swing->_bClosing = pStream->ReadBit();
            CPropManager::Get().MakePropUpdate(this);
            _kDoorList.Append(swing);
        }
        if (!pStream->ReadBit()) {
            KillDynamicCell();
        } else {
            const bool active = pStream->ReadBit(), weak = pStream->ReadBit();
            if (_pDynamicCell) {
                _pDynamicCell->SetActive(active);
                if (weak)
                    _pDynamicCell->MakeWeak();
                else
                    _pDynamicCell->MakeUnWeak();
            }
        }
        _kMaterialPaint.r = static_cast<unsigned char>(pStream->ReadBits(8));
        _kMaterialPaint.g = static_cast<unsigned char>(pStream->ReadBits(8));
        _kMaterialPaint.b = static_cast<unsigned char>(pStream->ReadBits(8));
        _kMaterialPaint.a = static_cast<unsigned char>(pStream->ReadBits(8));
    }
}

CRC CProp::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

void CProp::PreRender() {}

CAIActor *CProp::GetAIActor() const {
    return _pAIActor;  // inlined
}

void CProp::SetDynamicCell(CAIDynamicCell *value) {
    _pDynamicCell = value;  // inlined
}

CAIDynamicCell *CProp::GetDynamicCell() const {
    return _pDynamicCell;  // inlined
}

void CProp::SetTint(const ZeroColor &color) {
    _kMaterialPaint = color;  // inlined
}

void CProp::AddMopp(CPropMopp *pMopp) {
    _kMoppList.Append(pMopp);  // inlined
}

const ZeroList<CPropMopp *> &CProp::GetMoppList() const {
    return _kMoppList;  // inlined
}

ZeroObject *CPropMopp::GetReference() const {
    return _pReference;  // inlined
}

CDoorSwing::CDoorSwing(ZeroObject *pDoor, float fTotalRotation, const ZeroVector3 &vAxis, float fDoorSpeed)
    : _pDoor(pDoor), _fTotalRotation(fTotalRotation), _fDoorTimeRemaining(fTotalRotation / Zero_abs(fDoorSpeed)),
      _vAxis(vAxis), _fDoorSpeed(fDoorSpeed), _bFinished(false), _bClosing(false) {}  // inlined

bool CProp::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CLODObject::IsTypeID(idcrc);
}

CRC CProp::GetTypeID() const {
    return rtti.GetTypeID();
}

const char *CProp::GetDebugName() const {
    return "CProp";
}

CMountedWeapon *CProp::GetMountedWeapon() const {
    return _pMountedWeapon;
}

}  // namespace fswth
