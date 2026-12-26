#include "fswth/managers/CPropManager.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/main/GameWorld.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/cellmap/CAIDynamicCellPrototype.h"
#include "fswth/objects/foliage/CBillboardTree.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/picture.h"
#include "fswth/spawning/CSpawnManager.h"

#include <cstdlib>
#include <cstring>

namespace fswth {

namespace {
// The trees hold a reference for each object
template <typename T>
void Hold(ZeroTree<T *,CRC> &kTree, T *pObject) {
    kTree.Insert(pObject, pObject->id);
    pObject->AddRef();
}

template <typename T>
void HoldOnce(ZeroTree<T *,CRC> &kTree, T *pObject) {
    if (!kTree.Find(pObject->id))
        Hold(kTree, pObject);
}

template <typename T>
T *Held(const ZeroTree<T *,CRC> &kTree, const CRC crcName) {
    auto *node = kTree.Find(crcName);
    return node ? node->info : nullptr;
}

template <typename T, typename F>
void ReleaseTree(ZeroTree<T *,CRC> &kTree, F leave) {
    for (auto *node = kTree.Minimum(); node; node = node->Next()) {
        leave(node->info);
        node->info->Release();
    }
    kTree.RemoveAll();
}
}  // namespace

CDegradable::CDegradable(const CDegradable &kDegradable)
    : _pObject(kDegradable._pObject), _kOffset(kDegradable._kOffset), _kSize(kDegradable._kSize) {
    _pObject->AddRef();
}

CDegradable::CDegradable(CGameObject *pObject)
    : _pObject(pObject), _kOffset(pObject->_LocalMtx.offset), _kSize(pObject->_LocalMtx.size) {
    _pObject->AddRef();
}

CDegradable::~CDegradable() {
    _pObject->Release();
}

CPropManager &CPropManager::Get() {
    static CPropManager Manager;
    return Manager;
}

CPropManager::CPropManager() : _pGrenadeMasterFrag(nullptr), _pGrenadeMasterSmoke(nullptr) {}

CPropManager::~CPropManager() {
    Cleanup();
}

void CPropManager::Setup() {
    LoadHealthModifiers();
    _pGrenadeMasterFrag = LoadMesh(nullptr, CRC("GB_wpn_HandGrenade_01"), false);
    _pGrenadeMasterSmoke = LoadMesh(nullptr, CRC("GB_wpn_HandGrenade_01"), false);
    ZeroVideo::GetVideo()->_scrollingOverride = 0.0001f;
}

void CPropManager::Cleanup() {
    const auto unpin = [](const CGameObject *pObject) {
        if (pObject->_pRigidBody)
            CHavokUtils::UnPin(pObject->_pRigidBody);
    };
    ReleaseTree(_kProps, [&](CProp *pProp) {
        CSceneManager::Get().RemoveObject(pProp);
        unpin(pProp);
    });
    ReleaseTree(_kStaticProps, [&](CGameObject *pProp) {
        if (!pProp->parent || !(pProp->GetParent()->_Flags & 0x200))
            CSceneManager::Get().RemoveObject(pProp);
        unpin(pProp);
    });
    ReleaseTree(_kAnimProps, [](CAnimProp *pProp) { CSceneManager::Get().RemoveObject(pProp->_pSceneRoot); });
    ReleaseTree(_kVehicles, [](CVehicle *pVehicle) { CSceneManager::Get().RemoveObject(pVehicle); });
    _kDegradables.RemoveAll();
    ReleaseTree(_kUpdateProps, [](CProp *) {});
    ReleaseTree(_kPreRenderProps, [](CProp *) {});
    ReleaseTree(_kPreRenderHumans, [](CHuman *) {});
    _kHealthTree.RemoveAll();
    _kPropDamage.RemoveAll();
    for (ZeroObject **master : {&_pGrenadeMasterFrag, &_pGrenadeMasterSmoke})
        if (*master) {
            (*master)->Release();
            *master = nullptr;
        }
}

void CPropManager::Update(float fDelta) {
    _Posed.clear();
    for (auto *node = _kAnimProps.Minimum(); node; node = node->Next()) {
        CAnimProp &prop = *node->info;
        if (prop._bAmbient && (prop._Flags & (ZeroObject::FLAG_HIDDEN | ZeroObject::FLAG_LOD_CULLED | ZeroObject::FLAG_GPU_CULLED)))
            continue;
        if (!picture::g_Options.beside || !prop.IsForTheEye())
            prop.Update(fDelta);
        else if (prop.Advance(fDelta)) {
            prop.SamplePose();
            _Posed.push_back(&prop);
        }
    }
    for (auto *node = _kUpdateProps.Minimum(); node; node = node->Next())
        node->info->Update(fDelta, false);
    CAirstrikeChopper::Get().Update(fDelta);
    for (auto *node = _kPropDamage.first; node; node = node->next) {
        const CPropDamage &damage = node->info;
        damage._pObject->ApplyDamage(damage._eDamage, damage._lDamage, damage._kPosition, damage._eDamageScoreType,
                damage._pSourceCore);
    }
    _kPropDamage.RemoveAll();
}

void CPropManager::StartPoses() {
    if (_Posed.empty())
        return;
    // The flags of an object belong to the thread of the game: what the poses would change in them is done before
    for (CAnimProp *prop : _Posed)
        prop->MovedRecursive();
    _PosesBeside.Start([](void *props) {
        for (CAnimProp *prop : *static_cast<std::vector<CAnimProp *> *>(props))
            prop->UpdateBeside();
    }, &_Posed);
}

void CPropManager::EndPoses() {
    _PosesBeside.Wait();
    _Posed.clear();
}

void CPropManager::PreRender() {
    for (auto *node = _kPreRenderProps.Minimum(); node; node = node->Next())
        node->info->PreRender();
    for (auto *node = _kPreRenderHumans.Minimum(); node; node = node->Next())
        node->info->PreRender();
}

void CPropManager::SetupStaticProps(StaticPropDescriptor *paDescriptors, int nDescriptors, CRC crcMesh) {
    for (int i = 0; i < nDescriptors; i++) {
        StaticPropDescriptor &desc = paDescriptors[i];
        ZeroObject *object = desc.prop;
        if (!object)
            continue;
        ZeroList<ZeroObject *> cubbies;
        CSceneManager::Get().CollectByFlags(object, 0x4000, cubbies);
        for (auto *node = cubbies.first; node; node = node->next)
            CSpawnManager::Get().AddCubbyRubbleLocator(node->info);
        if (!object->parent || !(object->GetParent()->_Flags & 0x200))
            CSceneManager::Get().AddSceneObject(object, 2);
        CHavokManager::Get().InitInstance(object, crcMesh, desc.ownGroup ? -1 : 0);
        if ((desc.gfxFlags & 4) && !CGameWorld::_bGoreOption)
            object->SetHidden(true);
        const uint32_t flags = static_cast<uint32_t>(desc.gfxFlags & 3) << 19;
        if (flags) {
            object->SetFlags(0x180000, flags);
            for (ZeroObject *part = object->GetChild(); part; part = part->GetSibling())
                part->SetFlagsRecursive(0x180000, flags);
        }
        if (!object->IsTypeID(CGameObject::rtti.typeId))
            continue;
        CGameObject *prop = static_cast<CGameObject *>(object);
        prop->id = desc.name;
        prop->_bWeakCell = desc.killCover;
        prop->_lCurrentHealth = prop->_lOriginalHealth = desc.degradable ? prop->_lMaxHealth : static_cast<short>(-1);
        if (prop->_lCurrentHealth >= 0) {
            const float scale = GetHealthModifier(desc.mesh);
            prop->SetupBreakable(static_cast<int>(desc.health * 0.01f * scale), static_cast<int>(scale),
                    static_cast<DAMAGE>(desc.dmgFlags & DAMAGE_MASK));
            AddDegradable(prop);
        }
        if (prop->_pRigidBody && desc.pinned && !prop->_pRigidBody->isFixedOrKeyframed())
            CHavokUtils::Pin(prop->_pRigidBody);
        if (desc.cell >= 0) {
            CAIDynamicCell *cell = CAICellmap::Get().CreateDynamicCell(
                    CAIDynamicCellPrototype::GetPrototypeByIndex(desc.cell), prop->_WorldMtx, prop->id, 0.0f);
            if (cell && prop->_lCurrentHealth >= 0)
                cell->_pObject = prop;
        }
        AddStaticProp(prop);
        if (!prop->IsTypeID(CLODObject::rtti.typeId))
            continue;
        CLODObject *lod = static_cast<CLODObject *>(prop);
        if (lod->_pLODObject && (flags & ZeroObject::FLAG_REFLECT)) {
            lod->SetFlagsRecursive(ZeroObject::FLAG_REFLECT, 0);
            lod->_pLODObject->SetFlagsRecursive(0x180000, flags);
        }
        lod->_lLODDistance = static_cast<short>(static_cast<int>(desc.lodDistance));
        if (desc.subtype == CRC("tree") || desc.subtype == CRC("rubble"))
            CBillboardTree::Create(&desc);
    }
}

bool CPropManager::LoadHealthModifiers() {
    ZeroFile file("health.ini", "rt");
    if (!file)
        return false;
    _kHealthTree.RemoveAll();
    char line[256];
    bool section = false;
    while (file.Gets(line, sizeof(line))) {
        if (!section) {
            section = CRC(line) == CRC("[Health]");
            continue;
        }
        char *equal = std::strchr(line, '=');
        if (!equal || equal == line)
            continue;
        for (char *end = equal; end != line && end[-1] == ' '; end--)
            end[-1] = 0;
        *equal = 0;
        _kHealthTree.Insert(static_cast<float>(std::atof(equal + 1)), CRC(line));
    }
    return true;
}

float CPropManager::GetHealthModifier(CRC crcMesh) const {
    auto *node = _kHealthTree.Find(crcMesh);
    return node ? node->info : 100.0f;
}

void CPropManager::AddProp(CProp *pProp, bool bUpdate, bool bPreRender) {
    Hold(_kProps, pProp);
    if (bUpdate)
        HoldOnce(_kUpdateProps, pProp);
    if (bPreRender)
        HoldOnce(_kPreRenderProps, pProp);
}

void CPropManager::AddStaticProp(CGameObject *pProp) {
    Hold(_kStaticProps, pProp);
}

void CPropManager::AddAnimProp(CAnimProp *pProp) {
    Hold(_kAnimProps, pProp);
}

void CPropManager::AddDegradable(CGameObject *pDegradable) {
    _kDegradables.Insert(CDegradable(pDegradable), pDegradable->id);
}

void CPropManager::AddVehicle(CVehicle *pVehicle) {
    Hold(_kVehicles, pVehicle);
    HoldOnce(_kUpdateProps, static_cast<CProp *>(pVehicle));
    HoldOnce(_kPreRenderProps, static_cast<CProp *>(pVehicle));
}

void CPropManager::AddHuman(CHuman *pHuman) {
    Hold(_kPreRenderHumans, pHuman);
}

void CPropManager::RemoveHuman(CHuman *pHuman) {
    if (auto *node = _kPreRenderHumans.Find(pHuman->id)) {
        _kPreRenderHumans.Remove(node);
        pHuman->Release();
    }
}

CProp *CPropManager::FindProp(CRC crcName) const {
    return Held(_kProps, crcName);
}

CGameObject *CPropManager::FindStaticProp(CRC crcName) const {
    return Held(_kStaticProps, crcName);
}

CAnimProp *CPropManager::FindAnimProp(CRC crcName) const {
    CAnimProp *prop = Held(_kAnimProps, crcName);
    if (prop)
        prop->Ask();
    return prop;
}

CVehicle *CPropManager::FindVehicle(CRC crcName) const {
    return Held(_kVehicles, crcName);
}

ZeroObject *CPropManager::GetGrenadeMaster(GRENADE_TYPE GrenadeType) {
    switch (GrenadeType) {
    case GRENADE_SMOKE:
        return _pGrenadeMasterSmoke;
    case GRENADE_FRAG:
        return _pGrenadeMasterFrag;
    default:
        return nullptr;
    }
}

void CPropManager::MakePropUpdate(CProp *pProp) {
    HoldOnce(_kUpdateProps, pProp);
}

bool CPropManager::QueuePropDamage(CGameObject *pObject, const DAMAGE eDamage, const int lDamage,
        const ZeroVector3 &kPosition, const DAMAGE_SCORE_TYPE eDamageScoreType, CCore *pSourceCore) {
    // No damage yet: asks whether the object would take it
    if (!pObject->ApplyDamage(eDamage, 0, kPosition, eDamageScoreType, pSourceCore))
        return false;
    _kPropDamage.Append(CPropDamage(pObject, eDamage, lDamage, kPosition, eDamageScoreType, pSourceCore));
    return true;
}

const ZeroTree<CProp *,CRC> &CPropManager::GetPropTree() const {
    return _kProps;  // inlined
}

const ZeroTree<CGameObject *,CRC> &CPropManager::GetStaticPropTree() const {
    return _kStaticProps;  // inlined
}

const ZeroTree<CAnimProp *,CRC> &CPropManager::GetAnimPropTree() const {
    return _kAnimProps;  // inlined
}

const ZeroTree<CDegradable,CRC> &CPropManager::GetDegradableTree() const {
    return _kDegradables;  // inlined
}

const ZeroTree<CVehicle *,CRC> &CPropManager::GetVehicleTree() const {
    return _kVehicles;  // inlined
}

CPropDamage::CPropDamage(CGameObject *pObject, const DAMAGE eDamage, const int lDamage, const ZeroVector3 &kPosition,
        const DAMAGE_SCORE_TYPE eDamageScoreType, CCore *pSourceCore)
    : _pObject(pObject), _eDamage(eDamage), _lDamage(lDamage), _kPosition(kPosition),
      _eDamageScoreType(eDamageScoreType), _pSourceCore(pSourceCore) {
    _pObject->AddRef();
}

CPropDamage::CPropDamage(const CPropDamage &o) : CPropDamage(o._pObject, o._eDamage, o._lDamage, o._kPosition,
        o._eDamageScoreType, o._pSourceCore) {}

CPropDamage::~CPropDamage() {
    _pObject->Release();
}

}  // namespace fswth
