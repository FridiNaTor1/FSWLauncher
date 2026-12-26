#include "fswth/script/triggers/CBulletSoundTrigger.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CBulletSoundTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(CBulletSoundTrigger::CreateInstance,
        "CBulletSoundTrigger");

CTrigger CBulletSoundTrigger::CreateTrigger(CCore *pCore, float fProximity, CCore *pTarget) {
    return CTrigger(new CBulletSoundTrigger(pCore, pTarget, fProximity));
}

CTrigger CBulletSoundTrigger::CreateTrigger(CCore *pCore, float fProximity, CGroupDefinition *pTargetGroupDef) {
    return CTrigger(new CBulletSoundTrigger(pCore, pTargetGroupDef, fProximity));
}

CTrigger CBulletSoundTrigger::CreateTrigger(CGroupDefinition *pGroupDef, float fProximity, CCore *pTarget) {
    return CTrigger(new CBulletSoundTrigger(pGroupDef, pTarget, fProximity));
}

CTrigger CBulletSoundTrigger::CreateTrigger(CGroupDefinition *pGroupDef, float fProximity,
        CGroupDefinition *pTargetGroupDef) {
    return CTrigger(new CBulletSoundTrigger(pGroupDef, pTargetGroupDef, fProximity));
}

CTrigger CBulletSoundTrigger::CreateTrigger(const ZeroVector3 &vPos, float fProximity, CCore *pTarget) {
    return CTrigger(new CBulletSoundTrigger(vPos, pTarget, fProximity));
}

CBulletSoundTrigger::CBulletSoundTrigger(CCore *pCore, CCore *pTarget, float fProximity)
    : CTriggerExpression(true), _vPos(), _pCore(pCore), _pGroupDef(), _pTarget(pTarget), _pTargetGroupDef(),
      _fProximitySq(fProximity * fProximity), _coreList() {}

CBulletSoundTrigger::CBulletSoundTrigger(CCore *pCore, CGroupDefinition *pTargetGroupDef, float fProximity)
    : CTriggerExpression(true), _vPos(), _pCore(pCore), _pGroupDef(), _pTarget(), _pTargetGroupDef(pTargetGroupDef),
      _fProximitySq(fProximity * fProximity), _coreList() {}

CBulletSoundTrigger::CBulletSoundTrigger(CGroupDefinition *pGroupDef, CCore *pTarget, float fProximity)
    : CTriggerExpression(true), _vPos(), _pCore(), _pGroupDef(pGroupDef), _pTarget(pTarget), _pTargetGroupDef(),
      _fProximitySq(fProximity * fProximity), _coreList() {}

CBulletSoundTrigger::CBulletSoundTrigger(CGroupDefinition *pGroupDef, CGroupDefinition *pTargetGroupDef,
        float fProximity)
    : CTriggerExpression(true), _vPos(), _pCore(), _pGroupDef(pGroupDef), _pTarget(), _pTargetGroupDef(pTargetGroupDef),
      _fProximitySq(fProximity * fProximity), _coreList() {}

CBulletSoundTrigger::CBulletSoundTrigger(const ZeroVector3 &vPos, CCore *pTarget, float fProximity)
    : CTriggerExpression(true), _vPos(vPos), _pCore(), _pGroupDef(), _pTarget(pTarget), _pTargetGroupDef(),
      _fProximitySq(fProximity * fProximity), _coreList() {}

void CBulletSoundTrigger::Clear() {
    _pCore = nullptr;
    _pGroupDef = nullptr;
    _pTarget = nullptr;
    _pTargetGroupDef = nullptr;
    _fProximitySq = 0.0f;
    _coreList.RemoveAll();
}

bool CBulletSoundTrigger::Update(float fDelta) {
    _coreList.RemoveAll();

    // Appends the target core if its soldier shoots near the position
    const auto check = [this](CCore *pTarget, const ZeroVector3 &pos) {
        CAISoldier *pSoldier = pTarget->GetAISoldier();
        if (!pSoldier || !pSoldier->IsFiring() || !(DistanceSq2D(pos, pSoldier->GetFeetPos()) < _fProximitySq))
            return false;
        _coreList.Append(pTarget);
        return true;
    };
    // False if there is only one target and it was heard
    const auto checkTargets = [&](const ZeroVector3 &pos) {
        if (_pTarget)
            return !check(_pTarget, pos);
        const ZeroList<CCore *> &targets = _pTargetGroupDef ? _pTargetGroupDef->_coreList
                                                            : CSpawnManager::Get()._CoreList;
        for (auto *node = targets.GetFirst(); node; node = node->GetNext())
            check(node->info, pos);
        return true;
    };

    if (_pCore) {
        if (_pCore->_pActor)
            checkTargets(_pCore->_pActor->GetFeetPos());
    } else if (_pGroupDef) {
        for (auto *node = _pGroupDef->_coreList.GetFirst(); node; node = node->GetNext()) {
            CCore *pCore = node->info;
            if (pCore && pCore->_coreState == CCore::CSTATE_ACTIVE && pCore->_pActor &&
                    !checkTargets(pCore->_pActor->GetFeetPos()))
                break;
        }
    } else {
        checkTargets(_vPos);
    }
    return _coreList.GetCount() > 0;
}

void CBulletSoundTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        SavePtr(pStream, _pCore);
        SaveGroup(pStream, _pGroupDef);
        SavePtr(pStream, _pTarget);
        SaveGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_LINK_LOAD:
        _pCore = static_cast<CCore *>(LoadPtr(pStream));
        LoadGroup(pStream, _pGroupDef);
        _pTarget = static_cast<CCore *>(LoadPtr(pStream));
        LoadGroup(pStream, _pTargetGroupDef);
        break;
    case LSP_SAVE:
        pStream->WriteF32(_fProximitySq);
        pStream->WriteVector3(_vPos);
        break;
    case LSP_LOAD:
        _fProximitySq = pStream->ReadF32();
        _vPos = pStream->ReadVector3();
        break;
    default: break;
    }
}

uint32_t CBulletSoundTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pCore) ^ FloatBits(_fProximitySq) ^ HashCores(_coreList);
}

CCore *CBulletSoundTrigger::GetCore() const {
    return FirstCore(_coreList);
}

const ZeroList<CCore *> &CBulletSoundTrigger::GetCoreList() const {
    return _coreList;
}

CBulletSoundTrigger::CBulletSoundTrigger()
    : CTriggerExpression(true), _vPos(), _pCore(), _pGroupDef(), _pTarget(), _pTargetGroupDef(), _fProximitySq(),
      _coreList() {}

CExpression *CBulletSoundTrigger::CreateInstance(CBitStream *pStream) {
    return new CBulletSoundTrigger();
}

CRC CBulletSoundTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CBulletSoundTrigger::GetDebugName() const {
    return "CBulletSoundTrigger";
}

}  // namespace fswth
