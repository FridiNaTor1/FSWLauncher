#include "fswth/script/triggers/CExplosionTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CExplosionTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CExplosionTrigger::CreateInstance,
        "CExplosionTrigger");
ZeroList<CExplosionTrigger::ListenerItem *> CExplosionTrigger::_Explosions;

CTrigger CExplosionTrigger::CreateTrigger(ZeroVector3 vPos, float fRadius, CExplosion::TYPE nType) {
    return CTrigger(new CExplosionTrigger(vPos, fRadius, nType));
}

CTrigger CExplosionTrigger::CreateTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType, CCore *pTarget) {
    return CTrigger(new CExplosionTrigger(pCore, fRadius, nType, pTarget));
}

CTrigger CExplosionTrigger::CreateTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType,
        CGroupDefinition *pTargetGroupDef) {
    return CTrigger(new CExplosionTrigger(pCore, fRadius, nType, pTargetGroupDef));
}

CTrigger CExplosionTrigger::CreateTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType,
        CCore *pTarget) {
    return CTrigger(new CExplosionTrigger(pGroupDef, fRadius, nType, pTarget));
}

CTrigger CExplosionTrigger::CreateTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType,
        CGroupDefinition *pTargetGroupDef) {
    return CTrigger(new CExplosionTrigger(pGroupDef, fRadius, nType, pTargetGroupDef));
}

void CExplosionTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pCore);
        SavePtr(pStream, _pTarget);
        SaveGroup(pStream, _pGroupDef);
        SaveGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(LoadPtr(pStream));
        _pTarget = static_cast<CCore *>(LoadPtr(pStream));
        LoadGroup(pStream, _pGroupDef);
        LoadGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_SAVE:
        if (!_pCore)
            pStream->WriteVector3(_vPos);
        pStream->WriteF32(_fRadiusSq);
        pStream->WriteBits(_nType, CBitStream::CalcBitSize(CExplosion::NUM_TYPES));
        break;
    case LSP_LOAD:
        if (!_pCore)
            _vPos = pStream->ReadVector3();
        _fRadiusSq = pStream->ReadF32();
        _nType = static_cast<CExplosion::TYPE>(pStream->ReadBits(CBitStream::CalcBitSize(CExplosion::NUM_TYPES)));
        break;
    default: break;
    }
}

void CExplosionTrigger::AddExplosion(CExplosionTrigger::ListenerItem *item) {
    _Explosions.Append(item);
}

bool CExplosionTrigger::HaveAnyExplosions() {
    return _Explosions.GetCount() > 0;
}

void CExplosionTrigger::UpdateExplosions(float dt) {
    for (auto *node = _Explosions.GetFirst(); node;) {
        auto *next = node->GetNext();
        if (node->info->_fTime > 0.0f) {
            node->info->_fTime -= dt;
        } else {
            delete node->info;
            _Explosions.Remove(node);
        }
        node = next;
    }
}

CExplosionTrigger::CExplosionTrigger(ZeroVector3 vPos, float fRadius, CExplosion::TYPE nType) : CExplosionTrigger() {
    _vPos = vPos;
    _fRadiusSq = fRadius * fRadius;
    _nType = nType;
}

CExplosionTrigger::CExplosionTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType,
        CCore *pTarget) : CExplosionTrigger(ZeroVector3(), fRadius, nType) {
    _pCore = pCore;
    _pTarget = pTarget;
}

CExplosionTrigger::CExplosionTrigger(CCore *pCore, float fRadius, CExplosion::TYPE nType,
        CGroupDefinition *pTargetGroupDef) : CExplosionTrigger(ZeroVector3(), fRadius, nType) {
    _pCore = pCore;
    _pTargetGroupDef = pTargetGroupDef;
}

CExplosionTrigger::CExplosionTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType,
        CCore *pTarget) : CExplosionTrigger(ZeroVector3(), fRadius, nType) {
    _pGroupDef = pGroupDef;
    _pTarget = pTarget;
}

CExplosionTrigger::CExplosionTrigger(CGroupDefinition *pGroupDef, float fRadius, CExplosion::TYPE nType,
        CGroupDefinition *pTargetGroupDef) : CExplosionTrigger(ZeroVector3(), fRadius, nType) {
    _pGroupDef = pGroupDef;
    _pTargetGroupDef = pTargetGroupDef;
}

void CExplosionTrigger::Clear() {
    _vPos.Set(0.0f, 0.0f, 0.0f);
    _pCore = nullptr;
    _pGroupDef = nullptr;
    _fRadiusSq = 0.0f;
    _nType = CExplosion::NUM_TYPES;
    _pTarget = nullptr;
    _pTargetGroupDef = nullptr;
}

bool CExplosionTrigger::Update(float dt) {
    // The explosion if it is one of those waited for and near enough
    const auto matches = [this](ListenerItem &item) {
        if (_nType == CExplosion::TYPE_RPGGRENADE_GROUND && item._nType == CExplosion::TYPE_RPGGRENADE)
            item._nType = CExplosion::TYPE_RPGGRENADE_GROUND;
        if (_nType != CExplosion::NUM_TYPES && item._nType != _nType)
            return false;
        if (_pTarget && _pTarget != item._pOwner)
            return false;
        if (_pTargetGroupDef && !_pTargetGroupDef->_coreList.Find(item._pOwner))
            return false;
        const float dx = _vPos.x - item._vPos.x, dy = _vPos.y - item._vPos.y, dz = _vPos.z - item._vPos.z;
        return dz * dz + dy * dy + dx * dx < item._fRadiusSq + _fRadiusSq;
    };

    // A line from an explosion on the ground starts a bit above it
    const auto start = [](const ListenerItem &item) {
        ZeroVector3 from = item._vPos;
        if (item._nType == CExplosion::TYPE_M67GRENADE || item._nType == CExplosion::TYPE_M67GRENADE_AIR ||
                item._nType == CExplosion::TYPE_AIRSTRIKE)
            from.y += 0.5f;
        return from;
    };

    if (_pGroupDef) {
        for (auto *core = _pGroupDef->_coreList.GetFirst(); core; core = core->GetNext()) {
            if (!core->info || !core->info->_pActor)
                continue;
            _vPos = core->info->_pActor->GetFeetPos();
            for (auto *node = _Explosions.GetFirst(); node; node = node->GetNext()) {
                if (!matches(*node->info))
                    continue;
                const CAISoldier *pSoldier = core->info->GetAISoldier();
                const ZeroVector3 to = pSoldier && pSoldier->_pSoldier ? pSoldier->_pSoldier->GetHeadPos() : _vPos;
                if (!CHavokUtils::CastRay(start(*node->info), to, HK_LAYER_RAYCAST_DEFAULT, 0))
                    return true;
            }
        }
        return false;
    }

    if (_pCore) {
        if (!_pCore->_pActor)
            return false;
        _vPos = _pCore->_pActor->GetFeetPos();
    }
    for (auto *node = _Explosions.GetFirst(); node; node = node->GetNext()) {
        if (!matches(*node->info))
            continue;
        const CAISoldier *pSoldier = _pCore ? _pCore->GetAISoldier() : nullptr;
        if (!pSoldier || !pSoldier->_pSoldier)
            return true;
        if (!CHavokUtils::CastRay(start(*node->info), pSoldier->_pSoldier->GetHeadPos(), HK_LAYER_RAYCAST_DEFAULT, 0))
            return true;
    }
    return false;
}

void CExplosionTrigger::Cleanup() {
    _Explosions.DeleteAll();
}

CExplosionTrigger::CExplosionTrigger()
    : CTriggerExpression(true), _pCore(), _pGroupDef(), _fRadiusSq(), _nType(CExplosion::NUM_TYPES), _pTarget(),
      _pTargetGroupDef() {}  // inlined

CExpression *CExplosionTrigger::CreateInstance(CBitStream *pStream) {
    return new CExplosionTrigger();
}

CRC CExplosionTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
