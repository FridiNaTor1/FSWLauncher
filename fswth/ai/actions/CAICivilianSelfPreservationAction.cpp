#include "fswth/ai/actions/CAICivilianSelfPreservationAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAICivilianSelfPreservationAction::CreateNewInstance, "CAICivilianSelfPreservationAction");
CRC CAICivilianSelfPreservationAction::_TypeName;

bool CAICivilianSelfPreservationAction::Init(CAICivilianSelfPreservationActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _pShooter = nullptr;
    _bProjectile = false;
    _bAtomic = true;
    _State = STATE_INIT;
    _fEndTime = (CRandomManager::Get()._aiRand.GetRandFloat() + 1.0f) * 8.0f;
    return true;
}

bool CAICivilianSelfPreservationAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pSoldier = GetSoldier();
    const bool bSafe = CheckGunfire();
    bool bInit = _State == STATE_INIT;
    if (_State == STATE_MOVING) {
        if (pSoldier->IsFinished(this, AQT_DEFAULT))
            EnterDuck(true);
    } else if (_State == STATE_DUCKING) {
        _fDuckTime -= dt;
        if (_fDuckTime < 0.0f)
            _State = STATE_INIT;
    } else if (bInit) {
        if (CheckGrenade() && !_pShooter && !_Data._bInitialThreat) {
            EnterDuck(false);
            bInit = false;
        }
    }
    if (!bInit) {
        if (bSafe) {
            _fEndTime -= dt;
            if (_fEndTime < 0.0f) {
                pSoldier->_pSoldier->SetIdlePosture(IDLE_STD);
                End(AER_COMPLETED);
            }
            return true;
        }
    } else {
        if (_Data._bInitialThreat) {
            _vShooterPos = _Data._vInitialPos;
            _vShooterDir = _Data._vInitialDir;
            _Data._bInitialThreat = false;
        }
        const ZeroVector3 vPos = pSoldier->GetFeetPos();
        bool bMove;
        if (_bProjectile) {
            ZeroList<ZeroVector3> DestinationList;
            if (pSoldier->GetSquad())
                pSoldier->GetSquad()->GetDestinationList(DestinationList);
            const ZeroVector3 vDir = NormalizeXZ(ZeroVector3((_vProjectilePos.x + _vProjectileDir.x * 2.0f) - vPos.x,
                    0.0f - vPos.y, (_vProjectilePos.z + _vProjectileDir.z * 2.0f) - vPos.z));
            _vDest = ZeroVector3(vDir.x * -8.0f + vPos.x, vPos.y, vPos.z + vDir.z * -8.0f);
            bMove = pSoldier->FindReachablePoint(_vDest, 3.0f, 0.5f, false, &DestinationList);
            if (bMove) {
                _vDir = NormalizeXZ(_vDest - vPos);
                _vDir.y = 0.0f;
            }
        } else {
            bMove = CRandomManager::Get()._aiRand.GetRandFloat() < 0.5f &&
                    FindMoveFromLOF(_vShooterPos, _vShooterDir, _vDest, _vDir);
        }
        if (bMove) {
            CAISoldierPathActionSetup setup(*pSoldier, _vDest, _vDir, MOVE_RUN, IDLE_STD, false, nullptr, nullptr,
                    false, false, false, false, false, false, nullptr, 0.0f);
            CAIActionHandle actionH =
                    CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
            pSoldier->QueueAction(actionH, AQT_DEFAULT, nullptr, false);
            _State = STATE_MOVING;
        } else {
            EnterDuck(false);
        }
    }
    _fEndTime = (CRandomManager::Get()._aiRand.GetRandFloat() + 1.0f) * 8.0f;
    return true;
}

bool CAICivilianSelfPreservationAction::End(TActionEndReason reason) {
    return CAIAction::End(reason);
}

bool CAICivilianSelfPreservationAction::FindMoveFromLOF(const ZeroVector3 &vThreatPos,
        const ZeroVector3 &vThreatDir, ZeroVector3 &vFinalPos, ZeroVector3 &vFinalDir) {
    CAISoldier *const pSoldier = GetSoldier();
    ZeroVector3 vPos = pSoldier->GetFeetPos();
    const ZeroVector3 vThreatRight(0.0f - vThreatDir.z, vThreatDir.y, vThreatDir.x);
    const float dot = (vPos.z - vThreatPos.z) * vThreatRight.z + (vPos.y - vThreatPos.y) * vThreatRight.y +
            (vPos.x - vThreatPos.x) * vThreatRight.x;
    ZeroOBB obb;
    if (dot < -0.1f) {
        obb.front___ = ZeroVector4(vThreatRight, 1.0f);
        obb.right___ = ZeroVector4(-vThreatDir, 1.0f);
    } else if (dot > 0.1f) {
        obb.front___ = ZeroVector4(-vThreatRight, 1.0f);
        obb.right___ = ZeroVector4(vThreatDir, 1.0f);
    } else {
        obb.front___ = ZeroVector4(-vThreatDir, 1.0f);
        obb.right___ = ZeroVector4(-vThreatRight, 1.0f);
    }
    obb.posit___ = ZeroVector4(vPos, 1.0f);
    obb.size = ZeroVector3(20.0f, 20.0f, 20.0f);

    ZeroList<ZeroVector3> DestinationList;
    if (pSoldier->GetSquad())
        pSoldier->GetSquad()->GetDestinationList(DestinationList);
    ZeroVector3 vThreatPos2 = vThreatPos;
    CAISoldierTakeCoverActionSetup setupCover(pSoldier, CAITakeCoverSearchShape(obb), true, &vPos, &DestinationList,
            COVER_EITHER, false, true, false, nullptr, nullptr, false, false, &vThreatPos2, SEARCH_BACKWARD, false,
            0.0f, 0);
    CAIActionHandle coverActionH =
            CAIResourceManager::Get().AllocAction(static_cast<CAISoldierTakeCoverAction *>(nullptr), &setupCover);
    if (auto *pCover = static_cast<CAISoldierTakeCoverAction *>(coverActionH.GetPtr()); pCover && pCover->_bFoundCover) {
        vFinalPos = pCover->_CoverPos;
        vFinalDir = (vFinalPos - vPos).GetNormalizeXZ();
        return true;
    }
    ZeroList<CAICellEdge *> edgeList;
    if (!CAICellmap::Get().IntersectCircle(vPos, 20.0f, edgeList, nullptr))
        return false;
    for (auto *n = edgeList.GetFirst(); n; n = n->next) {
        ZeroVector3 vClosest;
        n->info->Distance(vPos, &vClosest);
        vClosest = n->info->GetNormal() * CAITuning::Get().FORMATION_EDGESELECTIONSNAPDISTANCE + vClosest;
        const ZeroVector3 vClosestDir = vClosest - vThreatPos;
        const float side = vClosestDir.z * vThreatRight.z + vClosestDir.y * vThreatRight.y +
                vClosestDir.x * vThreatRight.x;
        if ((dot < 0.1f && side < -0.1f && side < dot) || (dot > -0.1f && side > 0.1f && side > dot)) {
            vFinalPos = vClosest;
            vFinalDir = (vClosest - vPos).GetNormalizeXZ();
            return true;
        }
    }
    return false;
}

bool CAICivilianSelfPreservationAction::CheckGunfire() {
    bool bSafe = true;
    CAISoldier *const pSoldier = GetSoldier(), *pShooter = nullptr;
    const ZeroVector3 vPos = pSoldier->GetFeetPos();
    ZeroVector3 vFacing;
    pSoldier->GetCurrFacing(&vFacing);
    float fProxSq = 625.0f;
    CScriptManager &scripts = CScriptManager::Get();
    const unsigned int dwHumanCount = scripts._dwHumanCount;
    for (unsigned int i = 0; i < dwHumanCount; i++) {
        CAIActor *const pActor = scripts._lplpHumans[i]->_pActor;
        CAISoldier *const pOther = pActor ? pActor->GetSoldierPtr() : nullptr;
        if (!pOther || !pOther->IsFiring())
            continue;
        const ZeroVector3 vShooterPos = pOther->GetFeetPos();
        const float dx = vPos.x - vShooterPos.x, dz = vPos.z - vShooterPos.z, fDistSq = dz * dz + dx * dx;
        if (fDistSq > fProxSq)
            continue;
        bSafe = false;
        if (vFacing.z * (vShooterPos.z - vPos.z) + (vShooterPos.x - vPos.x) * vFacing.x > 0.0f) {
            fProxSq = fDistSq;
            pShooter = pOther;
        }
    }
    if (bSafe)
        return bSafe;
    _pShooter = pShooter;
    if (pShooter) {
        _vShooterPos = pShooter->GetFeetPos();
        _vShooterDir = NormalizeXZ(pShooter->_FireSectorCone._CenterV);
    }
    return bSafe;
}

bool CAICivilianSelfPreservationAction::CheckGrenade() {
    bool bSafe = true;
    CAISoldier *const pSoldier = GetSoldier();
    const ZeroVector3 vPos = pSoldier->GetWorldPos();
    ZeroVector3 vFacing;
    pSoldier->GetCurrFacing(&vFacing);
    float fProxSq = 81.0f;
    CProjectile *pClosest = nullptr;
    for (auto *n = CProjectileManager::Get()._kProjectiles.GetFirst(); n; n = n->next) {
        CProjectile *const p = n->info;
        CAISoldier *const pOwner = p->_pOwner && p->_pOwner->_pActor ? p->_pOwner->_pActor->GetSoldierPtr() : nullptr;
        if (!pOwner || !pOwner->_pSoldier || (p->_eType != CProjectile::PR_HANDGRENADE && p->_eType != CProjectile::PR_M4GRENADE))
            continue;
        const ZeroVector3 kPos = p->_kPos;
        if ((kPos.z - vPos.z) * vFacing.z + (kPos.x - vPos.x) * vFacing.x <= 0.0f || p->_kDir.y >= 0.0f)
            continue;
        const float dx = vPos.x - kPos.x, dy = vPos.y - kPos.y, dz = vPos.z - kPos.z;
        const float fDistSq = (dz * dz + dy * dy) + dx * dx;
        if (fDistSq > fProxSq)
            continue;
        fProxSq = fDistSq;
        pClosest = p;
        bSafe = false;
    }
    if (!bSafe) {
        _bProjectile = true;
        _vProjectilePos = pClosest->_kPos;
        _vProjectileDir = pClosest->_kDir;
    }
    return bSafe;
}

void CAICivilianSelfPreservationAction::EnterDuck(bool bSafeDuck) {
    _bProjectile = false;
    _pShooter = nullptr;
    const float fRand = CRandomManager::Get()._aiRand.GetRandFloat();
    _fDuckTime = bSafeDuck ? fRand * 3.5f + 1.5f : fRand * 0.5f + 0.2f;
    GetSoldier()->_pSoldier->SetIdlePosture(IDLE_KNL);
    _State = STATE_DUCKING;
}

void CAICivilianSelfPreservationActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _bInitialThreat, _vInitialPos, _vInitialDir);
}

void CAICivilianSelfPreservationAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pShooter);
    LoadSave_Values(pStream, pass, _State, _fDuckTime, _fEndTime, _vDest, _vDir, _vShooterPos, _vShooterDir, _bProjectile,
            _vProjectilePos, _vProjectileDir);
}

CAICivilianSelfPreservationActionSetup::CAICivilianSelfPreservationActionSetup() {}

TAIActionQueueType CAICivilianSelfPreservationAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

CAICivilianSelfPreservationActionSetup::CAICivilianSelfPreservationActionSetup(CAISoldier *pCivilian,
        const ZeroVector3 *pvInitialPos, const ZeroVector3 *pvInitialDir)
    : CAIActionSetup(pCivilian) {
    _bInitialThreat = pvInitialPos != nullptr;
    if (pvInitialPos) {
        _vInitialPos = *pvInitialPos;
        _vInitialDir = *pvInitialDir;
    }
}

CRC CAICivilianSelfPreservationAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAICivilianSelfPreservationAction::GetDebugName() const {
    return "CAICivilianSelfPreservationAction";
}

CAIAction *CAICivilianSelfPreservationAction::CreateNewInstance() {
    return new CAICivilianSelfPreservationAction;
}

}  // namespace fswth
