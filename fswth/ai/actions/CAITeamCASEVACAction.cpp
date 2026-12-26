#include "fswth/ai/actions/CAITeamCASEVACAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actions/CAITeamMoveFormationAction.h"
#include "fswth/ai/actions/medic_carry.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/cinematics/CIdleCinematic.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/script/gameplayobjects/CExplosiveObject.h"
#include "fswth/script/gameplayobjects/CSoldierStorage.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAITeamCASEVACAction::CreateNewInstance, "CAITeamCASEVACAction");
CRC CAITeamCASEVACAction::_TypeName;

// A man at an event of the aid point: the player gives him no orders and he looks after nothing else.
static void SetBusy(CAISoldier *pSoldier, bool bBusy) {
    pSoldier->_bNoSighted = bBusy;
    pSoldier->_bSelfPreservationLockout = bBusy;
    pSoldier->_bCantEngage = bBusy;
}

static CAISoldier *SoldierOf(const CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
}

static bool HasCarriedBody(CAISoldier *pSoldier) {
    const CSoldier *const pMan = pSoldier->_pSoldier->GetSoldier();
    return pMan && pMan->_pCarriedBody;
}

// A locator's place, and the direction to its left
static void Locate(const ZeroObject *pLocator, ZeroVector3 &outPos, ZeroVector3 &outDir) {
    const ZeroMatrix &world = pLocator->_WorldMtx;
    outPos = ZeroVector3(world.posit___);
    outDir = ZeroVector3(0.0f - world.front___.z, 0.0f, world.front___.x);
}

static ZeroObject *FindDoor(CCASEVAC *pCASEVAC, bool bLeft) {
    switch (pCASEVAC->GetAmmoSourceType()) {
    case CCASEVAC::AST_HMMV:
        return pCASEVAC->_pAmmoProp->Find(CRC(bLeft ? "humvee_detailed_RL_door_sel3" : "humvee_detailed_RL_door_sel2"));
    case CCASEVAC::AST_M923:
    case CCASEVAC::AST_SUPPLY:
        return pCASEVAC->_pAmmoProp->Find(CRC("door_back"));
    default:
        return nullptr;
    }
}

static bool NeedsExplosives(const CCore *pCore) {
    return pCore->_bCanRearmExplosives && pCore->_pStorage->GetObjectCount(CBaseObject::EXPLOSIVE) == 0;
}

bool CAITeamCASEVACAction::Init(CAITeamCASEVACActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    for (int i = 0; i < 4; i++) {
        _DroppersState[i] = DSTATE_INIT;
        _pDropper[i] = nullptr;
        _pKOd[i] = nullptr;
        _pNPCKOd[i] = nullptr;
    }
    _bFinishedEarly = false;
    _Locked = 0;
    _bCASEVACRef = false;
    _bSetDropping = false;
    CAITeam *const pTeam = GetTeam();
    CCASEVAC *const pCASEVAC = pTeam ? CCASEVACManager::Get().GetCasevac(_Data._CasevacID) : nullptr;
    if (!pCASEVAC)
        return false;
    bool bTeamNeedsExplosives = false;
    for (auto it = pTeam->_Soldiers.GetHead(); it; ++it)
        if (NeedsExplosives(*it))
            bTeamNeedsExplosives = true;
    if (!pCASEVAC->CanRefillTeam(pTeam) && !pCASEVAC->CanHeal(pTeam) && !bTeamNeedsExplosives)
        return false;
    if (!SetupFormation())
        return false;
    if (_Data._ActionData.bLiveForm)
        End(AER_COMPLETED);
    _DropTimer = -1.0f;
    return true;
}

bool CAITeamCASEVACAction::CarryingWounded(CAITeam *pTeam) {
    for (auto it = pTeam->_Soldiers.GetHead(); it; ++it) {
        CAISoldier *const pSoldier = SoldierOf(*it);
        if (pSoldier && HasCarriedBody(pSoldier))
            return true;
    }
    return false;
}

CCore *CAITeamCASEVACAction::ChooseResupplier(CAITeam *pTeam, bool bCarrying) {
    // While men are carried the leader goes first, else the rifleman.
    for (int i = 1; i <= 4; i++) {
        CAISoldier *const pSoldier =
                pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(bCarrying ? 5 - i : i), false);
        if (pSoldier && !HasCarriedBody(pSoldier))
            return pSoldier->_pCore;
    }
    return nullptr;
}

bool CAITeamCASEVACAction::SetupFormation() {
    CAITeam *const pTeam = GetTeam();
    const ZeroVector3 feet = SoldierOf(pTeam->_pLeaderAI)->GetFeetPos();
    const ZeroVector3 &target = _Data._ActionData.Target;
    float z = target.z - feet.z, x = target.x - feet.x;
    const float length = Zero_sqrt(x * x + z * z), inv = length == 0.0f ? 0.0f : 1.0f / length;
    z *= inv;
    x *= inv;
    const ZeroVector3 dirA(x, 0.0f, z);
    ZeroVector3 side(z, 0.0f, 0.0f - x);
    _TargetFormation.Setup(_TeamHandle, CAIFormationManager::CUSTOM, dirA, dirA, _Data._ActionData.bLiveForm, false);
    // Side by side, a bit closer to each other with every man
    ZeroList<CCore *> &soldiers = pTeam->_Soldiers;
    const int count = soldiers.GetCount();
    const float half = (static_cast<float>(count) * 0.5f - 0.5f) * 1.2f;
    ZeroVector3 pos[5];
    pos[0] = ZeroVector3(target.x - half * side.x, target.y - half * 0.0f, target.z - half * side.z);
    for (int i = 1; i < count; i++) {
        side.x *= 0.9f;
        side.z *= 0.9f;
        pos[i] = ZeroVector3(side.x + pos[i - 1].x, pos[i - 1].y, pos[i - 1].z + side.z);
    }
    ZeroList<ZeroVector3> taken;
    int i = 0;
    for (auto it = soldiers.GetHead(); it; ++it, ++i) {
        CAISoldier *const pSoldier = SoldierOf(*it);
        if (!pSoldier)
            continue;
        const unsigned short iPos = pSoldier->_FormationPos;
        if (!HasCarriedBody(pSoldier)) {
            if (!pSoldier->FindReachablePoint(pos[i], 2.0f, 0.4f, false, &taken))
                return false;
            _TargetFormation._Offsets[iPos] = pos[i];
            _TargetFormation._Facings[iPos] = dirA;
            taken.Prepend(pos[i]);
            continue;
        }
        // One who carries a man stands before the others, with room for himself, the medic and the man.
        const ZeroVector3 medic = pos[i];
        pos[i] = dirA * 0.75f + medic;
        ZeroList<ZeroVector3> points;
        points.Append(pos[i]);
        points.Append(dirA * 1.1f + pos[i]);
        points.Append(medic);
        if (!pSoldier->FindReachablePoints(points, 2.0f, 0.4f, false, &taken))
            return false;
        auto pointIt = points.GetHead();
        pos[i] = *pointIt;
        _TargetFormation._Offsets[iPos] = pos[i];
        _TargetFormation._Facings[iPos] = dirA;
        for (int j = 0; j < 3; j++, ++pointIt)
            taken.Prepend(*pointIt);
    }
    return true;
}

ZeroMsgHandlerResult CAITeamCASEVACAction::HandleMsg(MAISoldierDied &Msg, const ZeroMsgInfo &Info) {
    CCASEVAC *const pCASEVAC = CCASEVACManager::Get().GetCasevac(_Data._CasevacID);
    if (Msg._pSoldier == _pResupplier) {
        if (pCASEVAC && pCASEVAC->_pAmmoProp)
            if (ZeroObject *const pDoor = FindDoor(pCASEVAC, _bAmmoSourceLeft))
                pDoor->SetLocalMatrix(_DoorMat);
        if (_ResuppliersState == RSTATE_LOADUPAMMO) {
            if (pCASEVAC)
                pCASEVAC->_bGettingAmmo = false;
        } else if (_ResuppliersState == RSTATE_MOVEBACK) {
            if (pCASEVAC) {
                CAISoldier *const pSupplier = SoldierOf(pCASEVAC->_pAmmoCharacter);
                if (pSupplier && !pSupplier->IsOut())
                    pSupplier->_pSoldier->ResetIdle();
                pCASEVAC->_bGettingAmmo = false;
            }
            if (CAISoldier *const pResupplier = SoldierOf(_pResupplier))
                SetBusy(pResupplier, false);
            Unlock();
        }
        _ResuppliersState = RSTATE_FINISHED;
    } else if (pCASEVAC && Msg._pSoldier == pCASEVAC->_pAmmoCharacter) {
        if (_ResuppliersState == RSTATE_MOVEBACK) {
            if (CAISoldier *const pResupplier = SoldierOf(_pResupplier)) {
                if (!pResupplier->IsOut())
                    pResupplier->_pSoldier->ResetIdle();
                SetBusy(pResupplier, false);
            }
            Unlock();
        }
        _ResuppliersState = RSTATE_FINISHED;
    }
    for (int i = 0; i < _DropperCount; i++) {
        if (Msg._pSoldier != _pDropper[i])
            continue;
        --_DropperCount;
        _pDropper[i] = _pDropper[_DropperCount];
        _DroppersState[i] = _DroppersState[_DropperCount];
        Unlock();
        break;
    }
    return PROCESSED_MSGRES;
}

bool CAITeamCASEVACAction::Begin() {
    CAIAction::Begin();
    if (_Data._ActionData.bLiveForm)
        return true;
    CAITeam *const pTeam = GetTeam();
    CCASEVAC *const pCASEVAC = CCASEVACManager::Get().GetCasevac(_Data._CasevacID);
    _bCASEVACRef = true;
    pCASEVAC->AddRef();
    _State = STATE_INIT;
    _bCarrying = CarryingWounded(pTeam);
    _DropperCount = 0;
    _KOdCount = 0;
    _NPCKOdCount = 0;
    _bCanRefill = pCASEVAC->CanRefillTeam(pTeam);
    _ResuppliersState = RSTATE_FINISHED;
    _pResupplier = nullptr;
    _ZID = ZeroID::Create();
    _MSoldierDie.Init(*this);
    CAIManager::Get()._MsgGroup.Attach(_ZID, false);
    pTeam->_MoveActionDepth++;
    return true;
}

bool CAITeamCASEVACAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAITeam *const pTeam = GetTeam();
    CCASEVAC *const pCASEVAC = CCASEVACManager::Get().GetCasevac(_Data._CasevacID);
    if (!pCASEVAC) {
        End(AER_COMPLETED);
        return true;
    }
    // The man who gets the ammunition
    CAISoldier *const pResupplier = SoldierOf(_pResupplier);
    if (pResupplier && pResupplier->GetTeam() != pTeam)
        _ResuppliersState = RSTATE_FINISHED;
    switch (_ResuppliersState) {
    case RSTATE_INIT: {
        if (!pResupplier || !pResupplier->IsFinished(nullptr, AQT_DEFAULT) || pCASEVAC->_bGettingAmmo ||
                (pCASEVAC->IsCasualtyDestM923() && pCASEVAC->_pAmmoProp == pCASEVAC->_pCasualtyDest && _DropperCount))
            break;
        const CCASEVAC::AmmoSourceType kSource = pCASEVAC->GetAmmoSourceType();
        if (kSource == CCASEVAC::AST_NONE) {
            if (pCASEVAC->_bAutoRefill)
                pCASEVAC->RefillTeam(pTeam);
            _ResuppliersState = RSTATE_FINISHED;
            break;
        }
        if (kSource == CCASEVAC::AST_CHARACTER) {
            CAISoldier *const pSupplier = pCASEVAC->GetAmmoCharacterAI();
            pSupplier->KillActions(true, nullptr, true, false, AER_ABORTED);
            ZeroVector3 supplierPos = pSupplier->GetFeetPos();
            _DestPos = pResupplier->FindTarget(supplierPos, 1.45f, false, nullptr);
            _DestDir = (supplierPos - _DestPos).GetNormalizeXZ();
        } else {
            ZeroNode<ZeroObject> *const pProp = pCASEVAC->_pAmmoProp;
            ZeroObject *pLocator = pProp->Find("Restocking_locator");
            if (!pLocator)
                pLocator = pProp->Find("loc_restock");
            if (!pLocator) {
                // The doors at both sides of a humvee: the nearer one, but the left one while somebody is laid in.
                _bAmmoSourceLeft = true;
                pLocator = pProp->Find("restockL_locator");
                ZeroObject *const pRight = pProp->Find("RB_exit");
                if (pLocator && pRight) {
                    _ReturnPos = pResupplier->GetFeetPos();
                    const ZeroVector3 l = ZeroVector3(pLocator->_WorldMtx.posit___) - _ReturnPos;
                    const ZeroVector3 r = ZeroVector3(pRight->_WorldMtx.posit___) - _ReturnPos;
                    if (l.x * l.x + l.y * l.y + l.z * l.z > r.x * r.x + r.y * r.y + r.z * r.z && _DropperCount < 1) {
                        pLocator = pRight;
                        _bAmmoSourceLeft = false;
                    }
                }
            }
            if (!pLocator) {
                pCASEVAC->RefillTeam(pTeam);
                _ResuppliersState = RSTATE_FINISHED;
                break;
            }
            Locate(pLocator, _DestPos, _DestDir);
        }
        _ReturnPos = pResupplier->GetFeetPos();
        pResupplier->GetCurrFacing(&_ReturnDir);
        pCASEVAC->_bGettingAmmo = true;
        Go(pResupplier, _DestPos, _DestDir, Distance(_ReturnPos, _DestPos), false);
        if (!pCASEVAC->_pAmmoProp)
            if (CAISoldier *const pSupplier = pCASEVAC->GetAmmoCharacterAI()) {
                pSupplier->SetStopFacing(ZeroVector3(0.0f - _DestDir.x, 0.0f - _DestDir.y, 0.0f - _DestDir.z));
                pSupplier->SetStopPosture(IDLE_STD, true, true);
            }
        const char *pEvent = nullptr;
        switch (pCASEVAC->GetAmmoSourceType()) {
        case CCASEVAC::AST_CHARACTER:
            pEvent = "EVENT_Restock2";
            break;
        case CCASEVAC::AST_HMMV:
            pEvent = _bAmmoSourceLeft ? "EVENT_RestockHMMVL" : "EVENT_RestockHMMVR";
            break;
        case CCASEVAC::AST_CACHE:
            pEvent = "EVENT_RestockCache";
            break;
        case CCASEVAC::AST_M923:
        case CCASEVAC::AST_SUPPLY:
            pEvent = "EVENT_Restock1";
            break;
        default:
            break;
        }
        if (pEvent)
            _AmmoEventAnimSet = CEventAnimSet::Create(CRC(pEvent));
        _ResuppliersState = RSTATE_LOADUPAMMO;
        break;
    }
    case RSTATE_LOADUPAMMO: {
        if (!pResupplier->IsFinished(this, AQT_DEFAULT) || !_AmmoEventAnimSet->_pCinData->_bDone)
            break;
        Lock();
        SetBusy(pResupplier, true);
        CHuman *const pHuman = pResupplier->_pSoldier;
        const auto Restock = [&](const char *pAnim, bool bProp) {
            AnimationSet *const pAnimSet = _AmmoEventAnimSet->GetCustomAnimSet(pHuman);
            if (bProp)
                pHuman->_crcProp = pCASEVAC->_pAmmoProp->id;
            pHuman->QueueCustomAnim(CRC(pAnim), pAnimSet, IDLE_STD, IDLE_STD, false, false, nullptr);
            pResupplier->SetStopPosture(IDLE_STD, true, true);
            if (ZeroObject *const pDoor = FindDoor(pCASEVAC, _bAmmoSourceLeft))
                _DoorMat = pDoor->_LocalMtx;
            return pAnimSet;
        };
        switch (pCASEVAC->GetAmmoSourceType()) {
        case CCASEVAC::AST_CHARACTER: {
            AnimationSet *const pAnimSet = Restock("sld1_ammoExchange_Recieving", false);
            CAISoldier *const pSupplier = pCASEVAC->GetAmmoCharacterAI();
            pSupplier->_pSoldier->QueueCustomAnim(CRC("sld1_ammoExchange_Giving"), pAnimSet, IDLE_STD, IDLE_STD, false,
                    false, nullptr);
            pSupplier->SetStopPosture(IDLE_STD, true, true);
            break;
        }
        case CCASEVAC::AST_HMMV:
            Restock(_bAmmoSourceLeft ? "sld1_humvee_restock_L" : "sld1_humvee_restock_R", true);
            break;
        case CCASEVAC::AST_CACHE:
            Restock("sld1_Peugeot_restock_TrunkOpen", false);
            break;
        case CCASEVAC::AST_M923:
        case CCASEVAC::AST_SUPPLY:
            Restock("sld1_casevac_restock", true);
            break;
        default:
            break;
        }
        _RefillTime = 0.0f;
        _RefillCurr = 0;
        CAISoldier *const pLeader = pTeam->GetLeader();
        _RefillMax = pCASEVAC->GetRefillQuantity(pTeam->_pInventory,
                pLeader ? pLeader->_pSoldier->_pPrimaryWeapon->_pParams->bulletType : AMMO_M4);
        _ResuppliersState = RSTATE_MOVEBACK;
        break;
    }
    case RSTATE_MOVEBACK: {
        // The magazines come one after the other while he takes them.
        _RefillTime += dt;
        if (_RefillTime > 2.2f) {
            const int count = -_RefillCurr -
                    static_cast<int>((_RefillTime - 2.2f) * static_cast<float>(_RefillMax) * -0.35714287f);
            CAISoldier *const pLeader = pTeam->GetLeader();
            pCASEVAC->RefillInventory(pTeam->_pInventory,
                    pLeader ? pLeader->_pSoldier->_pPrimaryWeapon->_pParams->bulletType : AMMO_M4, count);
            _RefillCurr += count;
        }
        if (pResupplier->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        pCASEVAC->RefillTeam(pTeam);
        for (auto it = pTeam->_Soldiers.GetHead(); it; ++it)
            if (NeedsExplosives(*it))
                CScriptManager::Get()._pMPGameManager->CreateExplosiveObject()->SetParentContainer((*it)->_pStorage);
        SetBusy(pResupplier, false);
        Unlock();
        pCASEVAC->_bGettingAmmo = false;
        if (_bFinishedEarly || pResupplier->GetPathActionPtr()) {
            _ResuppliersState = RSTATE_FINISHED;
            break;
        }
        Go(pResupplier, _ReturnPos, _ReturnDir, Distance(_ReturnPos, _DestPos), false);
        _ResuppliersState = RSTATE_MOVINGBACK;
        break;
    }
    case RSTATE_MOVINGBACK:
        if (pResupplier->IsFinished(this, AQT_DEFAULT))
            _ResuppliersState = RSTATE_FINISHED;
        break;
    default:
        break;
    }

    // The men who carry somebody, and those who come for the ones they brought
    for (int i = 0; i < _DropperCount; i++) {
        CAISoldier *const pDropper = SoldierOf(_pDropper[i]);
        if (!pDropper)
            continue;
        if (pDropper->GetTeam() != pTeam)
            _DroppersState[i] = DSTATE_FINISHED;
        ProcessDropper(pCASEVAC, pDropper, i, dt);
        ProcessReplacement(pCASEVAC, pDropper, i);
    }

    if (_bFinishedEarly) {
        End(AER_ABORTED);
        return true;
    }
    switch (_State) {
    case STATE_INIT: {
        _Data._ActionData.bHotMove = false;
        CAITeamMoveFormationActionSetup setup(*pTeam, &_Data._ActionData, CAIFormationManager::VEE, true, false, false,
                nullptr, true, false, true, false, &_TargetFormation, false, nullptr, false, true, false, 0.0f, true,
                false, IDLE_NONE, false, false);
        CAIActionHandle h = CAIResourceManager::Get().AllocAction(static_cast<CAITeamMoveFormationAction *>(nullptr), &setup);
        pTeam->QueueAction(h, AQT_DEFAULT, nullptr, false);
        AddLightweightChild(h);
        if (pCASEVAC->TakesCasualties()) {
            _DropperCount = 0;
            _KOdCount = 0;
            _NPCKOdCount = 0;
            for (auto it = pTeam->_Soldiers.GetHead(); it; ++it) {
                CAISoldier *const pSoldier = SoldierOf(*it);
                if (!pSoldier || !pSoldier->IsCarrying())
                    continue;
                if (_DropperCount >= 4)
                    break;
                _pDropper[_DropperCount] = *it;
                _DroppersState[_DropperCount] = DSTATE_INIT;
                _pReplacements[_DropperCount] = nullptr;
                _DropperCount++;
            }
        }
        _State = STATE_CASEVACCHECK;
        break;
    }
    case STATE_CASEVACCHECK: {
        if (!pTeam->IsFinished(this, AQT_DEFAULT))
            break;
        Refill(false);
        CAISoldier *const pMedic = pCASEVAC->GetMedicAI();
        const bool bMedic = pMedic && !pMedic->IsOut();
        if (bMedic || pCASEVAC->_bAutoHeal)
            for (auto it = pTeam->_Soldiers.GetHead(); it; ++it) {
                CAISoldier *const pSoldier = SoldierOf(*it);
                if (pSoldier && pSoldier->_pSoldier->_DmgState != DMG_NONE)
                    pSoldier->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
            }
        _State = bMedic || _DropperCount ? STATE_DROPPINGCARRIED : STATE_FINISHED;
        break;
    }
    case STATE_DROPPINGCARRIED:
        for (int i = 0; i < _DropperCount;) {
            if (_DroppersState[i] != DSTATE_FINISHED) {
                i++;
                continue;
            }
            Refill(true);
            // (the last one's replacement stays behind, as in the original)
            --_DropperCount;
            _pDropper[i] = _pDropper[_DropperCount];
            _DroppersState[i] = _DroppersState[_DropperCount];
        }
        if (_DropperCount <= 0)
            _State = STATE_TREATINGKOD;
        break;
    case STATE_TREATINGKOD:
        _KOdCount = 0;
        _State = STATE_FINISHED;
        break;
    default:
        break;
    }
    if (_ResuppliersState == RSTATE_FINISHED && _State == STATE_FINISHED)
        End(AER_COMPLETED);
    return true;
}

void CAITeamCASEVACAction::Lock() {
    _bAtomic = true;
    _Locked++;
}

void CAITeamCASEVACAction::Unlock() {
    if (--_Locked <= 0)
        _bAtomic = false;
}

void CAITeamCASEVACAction::Go(CAISoldier *pSoldier, const ZeroVector3 &kTo, const ZeroVector3 &kDir, float fDistance,
        bool bCarrying) {
    CAISoldierPathActionSetup setup(*pSoldier, kTo, kDir, fDistance > 2.5f ? MOVE_RUN : MOVE_WLK,
            bCarrying ? IDLE_STD_CARRY : IDLE_STD, false, nullptr, nullptr, false, false, false, false, false, false,
            nullptr, 0.0f);
    CAIActionHandle h = CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
    pSoldier->QueueAction(h, AQT_DEFAULT, nullptr, false);
    AddLightweightChild(h);
}

void CAITeamCASEVACAction::Refill(bool bIfNobodyDoes) {
    if (!_bCanRefill || (bIfNobodyDoes && _pResupplier))
        return;
    _pResupplier = ChooseResupplier(GetTeam(), _bCarrying);
    if (_pResupplier)
        _ResuppliersState = RSTATE_INIT;
}

void CAITeamCASEVACAction::ProcessDropper(CCASEVAC *pCASEVAC, CAISoldier *pDropper, int i, float dt) {
    CHuman *const pHuman = pDropper->_pSoldier;
    switch (_DroppersState[i]) {
    case DSTATE_INIT:
        if (!pDropper->IsBusy())
            break;
        if (!_DropEventAnimSet)
            _DropEventAnimSet = CEventAnimSet::Create(CRC(pCASEVAC->IsCasualtyDestHMMV() ? "EVENT_CarryDropHMMV" :
                                                          pCASEVAC->IsCasualtyDestBus()  ? "EVENT_CarryDropBus" :
                                                          pCASEVAC->IsCasualtyDestM923() ? "EVENT_CarryDropM923" :
                                                                                           "EVENT_CarryDrop"));
        _DroppersState[i] = pCASEVAC->_pCasualtyDest ? DSTATE_WAIT : DSTATE_MOVINGTODEST;
        break;
    case DSTATE_WAIT: {
        // One after the other
        if (!pDropper->IsFinished(nullptr, AQT_DEFAULT) || pCASEVAC->_bDroppingCasuality)
            break;
        for (int j = 0; j < _DropperCount; j++)
            if (_DroppersState[j] > DSTATE_WAIT && _DroppersState[j] != DSTATE_FINISHED)
                return;
        const char *const pName = pCASEVAC->IsCasualtyDestM923() ? "omc_locator" :
                                  pCASEVAC->IsCasualtyDestHMMV() ? "sld1_carry_into_humvee" :
                                  pCASEVAC->IsCasualtyDestBus()  ? "Civ_driver_bus_in" :
                                                                   nullptr;
        _DropReturnPos = pDropper->GetFeetPos();
        pDropper->GetCurrFacing(&_DropReturnDir);
        if (pName) {
            ZeroVector3 DropDestPos, DropDestDir;
            Locate(pCASEVAC->_pCasualtyDest->Find(pName), DropDestPos, DropDestDir);
            pCASEVAC->_bDroppingCasuality = true;
            _bSetDropping = true;
            Go(pDropper, DropDestPos, DropDestDir, Distance(_DropReturnPos, DropDestPos), true);
        }
        _DroppersState[i] = DSTATE_MOVINGTODEST;
        break;
    }
    case DSTATE_MOVINGTODEST: {
        if (!pDropper->IsFinished(nullptr, AQT_DEFAULT))
            break;
        if (_DropEventAnimSet && (!_DropEventAnimSet->_pCinData || !_DropEventAnimSet->_pCinData->_bDone))
            break;
        SetBusy(pDropper, true);
        if (!HasCarriedBody(pDropper)) {
            _DroppersState[i] = DSTATE_FINISHED;
            break;
        }
        pHuman->GetSoldier()->_bDropping = true;
        AnimationSet *const pAnim = _DropEventAnimSet->GetCustomAnimSet(pHuman);
        const char *const pInto = pCASEVAC->IsCasualtyDestHMMV() ? "sld1_carryStd_into_humvee" :
                                  pCASEVAC->IsCasualtyDestBus()  ? "sld1_carryStd_into_bus" :
                                  pCASEVAC->IsCasualtyDestM923() ? "sld1_carry_load_M923" :
                                                                   nullptr;
        if (pInto) {
            pHuman->QueueCustomAnim(CRC(pInto), pAnim, IDLE_STD_CARRY, IDLE_STD, false, false, nullptr);
        } else {
            pHuman->QueueCustomAnim(CRC("sld1_carryKnl_toCarrySecure"), pAnim, IDLE_KNL_CARRY, IDLE_NONE, false, false,
                    nullptr);
            pHuman->QueueCustomAnim(CRC("sld1_carrySecure_toStd_S"), pAnim, IDLE_NONE, IDLE_STD, false, false, nullptr);
        }
        ZeroVector3 dir;
        pDropper->GetCurrFacing(&dir);
        pDropper->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(IDLE_STD);
        pDropper->SetStopFacing(dir);
        if (pInto) {
            _DropTimer = 9.0f;
            pHuman->_crcProp = pCASEVAC->_pCasualtyDest->id;
            CAISoldier *const pMedic = pCASEVAC->IsCasualtyDestM923() ? pCASEVAC->GetMedicAI() : nullptr;
            if (pMedic) {
                // The medic takes him in the truck.
                CHuman *const pTaker = pMedic->_pSoldier;
                AnimationSet *const pMedicAnim = _DropEventAnimSet->GetCustomAnimSet(pTaker);
                ZeroVector3 pos;
                Locate(pCASEVAC->_pCasualtyDest->Find("omc_medic_locator"), pos, dir);
                pTaker->SetHidden(false);
                pTaker->SetRidingInVehicle(false);
                pTaker->SetExitingVehicle(true);
                pTaker->SetInitialPosition(pos);
                pTaker->SetInitialOrientation(dir);
                if (pTaker->_pAnim->_Mode == CHuman::MODE_IDLE || pTaker->_pAnim->_Mode == CHuman::MODE_TRANSITION)
                    pTaker->ClearQueue();
                pTaker->QueueCustomAnim(CRC("civ_carry_load_M923_medic"), pMedicAnim, IDLE_KNL_SIGHT, IDLE_KNL_SIGHT, false,
                        false, nullptr);
                pMedic->_PrePosture = pTaker->_IdleReq;
                pTaker->SetIdlePosture(IDLE_KNL_SIGHT);
                medic::Say(pMedic, VOMACROEVENT_MEDICCONCERNED);
            }
        }
        Lock();
        _DroppersState[i] = DSTATE_DROPPINGBODY;
        break;
    }
    case DSTATE_DROPPINGBODY: {
        if (_DropTimer > 0.0f) {
            _DropTimer -= dt;
            if (_DropTimer < 0.0f)
                _DropTimer = 0.0f;
        }
        const bool bIdle = pHuman->_pAnim->_Mode == CHuman::MODE_IDLE;
        if (!bIdle && _DropTimer != 0.0f)
            break;
        _DropTimer = -1.0f;
        CSoldier *const pCarrier = pHuman->GetSoldier();
        CCore *const pDrop = pCarrier->_pCarriedBody;
        CAISoldier *const pBody = SoldierOf(pDrop);
        if (!pBody) {
            if (bIdle)
                _DroppersState[i] = DSTATE_FINISHED;
            break;
        }
        pBody->_bSecure = false;
        if (pCASEVAC->_bAutoHeal)
            Heal(pBody);
        else if (!pCASEVAC->_pCasualtyDest)
            pCASEVAC->AddInjured(pDrop);
        else
            TakeAway(pCASEVAC, pBody, i);
        MAICASEVAC msg;
        msg._hAITeam = pBody->GetTeamHandle();
        msg._pDeadOrInjured = pDrop;
        const ZeroMsgInfo info(CAIManager::Get().GetID(), CAIManager::Get().GetID());
        CHUDCmd::Get().HandleMsg(msg, info);
        CScriptManager::Get().HandleMsg(msg, info);
        pCarrier->SetCarriedBody(nullptr);
        _DroppersState[i] = DSTATE_ENDINGDROP;
        break;
    }
    case DSTATE_ENDINGDROP: {
        if (pHuman->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        if (pCASEVAC->IsCasualtyDestM923())
            if (CAISoldier *const pMedic = pCASEVAC->GetMedicAI()) {
                medic::Say(pMedic, VOMACROEVENT_MEDICDONE);
                pMedic->_pSoldier->SetExitingVehicle(false);
                pMedic->_pSoldier->SetRidingInVehicle(true);
            }
        SetBusy(pDropper, false);
        Unlock();
        pCASEVAC->_bDroppingCasuality = false;
        _bSetDropping = false;
        if (pCASEVAC->_pCasualtyDest && !pDropper->GetPathActionPtr()) {
            Go(pDropper, _DropReturnPos, _DropReturnDir, Distance(pDropper->GetFeetPos(), _DropReturnPos), false);
            _DroppersState[i] = DSTATE_MOVINGBACK;
            break;
        }
        Refill(true);
        _DroppersState[i] = DSTATE_FINISHED;
        break;
    }
    case DSTATE_MOVINGBACK:
        if (pDropper->IsFinished(nullptr, AQT_DEFAULT) && !_pReplacements[i]) {
            Refill(true);
            _DroppersState[i] = DSTATE_FINISHED;
        }
        break;
    default:
        break;
    }
}

// He stands up again, and goes with his team if it is near.
void CAITeamCASEVACAction::Heal(CAISoldier *pBody) {
    if (pBody->_pSoldier->_DmgState == DMG_DEAD)
        return;
    pBody->SetDamageState(DMG_NONE, nullptr, true, DAMAGE_ST_UNKNOWN);
    pBody->_pSoldier->QueueCustomAnim(CRC("sld1_aided_toStd"), nullptr, IDLE_NONE, IDLE_STD, false, true, nullptr);
    pBody->SetStopPosture(IDLE_STD, true, true);
    CAITeam *const pTeam = pBody->GetTeam();
    if (!pTeam)
        return;
    const ZeroVector3 leaderfeetpos = pTeam->GetRoot()->GetLeader()->GetFeetPos();
    const ZeroVector3 feetpos = pBody->GetFeetPos();
    const float dx = feetpos.x - leaderfeetpos.x, dz = feetpos.z - leaderfeetpos.z;
    if (!GetTeam()->GetRoot()->_bSplit && Zero_sqrt(dx * dx + dz * dz) < 15.0f)
        CAIManager::Get().AddSoldier(pBody, pTeam->GetRoot()->_Label, false, false, true, false);
    else
        pBody->_bRejoinTeam = true;
}

// He leaves the mission; another man takes his place.
void CAITeamCASEVACAction::TakeAway(CCASEVAC *pCASEVAC, CAISoldier *pBody, int i) {
    CCore *const pCore = pBody->_pCore;
    CGroup *const pGroup = pCore->_pCurrentGroup;
    if (pCASEVAC->_bSpawnLocation && pGroup && medic::IsReplaceable(pGroup->_crcGroupName)) {
        if (pCASEVAC->IsSpawnLocationM923()) {
            _pReplacements[i] = CSpawnManager::Get().ReplaceSoldier(pCore, nullptr, nullptr);
        } else {
            CLocator Start(pCASEVAC->_SpawnLocation, ZeroVector3(0.0f, 0.0f, 1.0f), CRC());
            ZeroVector3 dest = pCASEVAC->_Position;
            pBody->FindReachablePoint(dest, 2.0f, 0.4f, false, nullptr);
            CLocator End(dest, ZeroVector3(0.0f, 0.0f, 1.0f), CRC());
            _pReplacements[i] = CSpawnManager::Get().ReplaceSoldier(pCore, &Start, &End);
        }
        Lock();
        _ReplacementsState[i] = RSSTATE_SPAWNING;
        if (!_ReplacmentEventAnimSet)
            _ReplacmentEventAnimSet = CEventAnimSet::Create(CRC("EVENT_m923SoldierExit"));
    }
    CSpawnManager::Get().KillCore(pCore, false);
}

void CAITeamCASEVACAction::ProcessReplacement(CCASEVAC *pCASEVAC, CAISoldier *pDropper, int i) {
    CCore *const pCore = _pReplacements[i];
    if (!pCore || !pCore->GetGroupMemberScript())
        return;
    CAISoldier *const pMan = SoldierOf(pCore);
    switch (_ReplacementsState[i]) {
    case RSSTATE_SPAWNING: {
        if (pCore->GetGroupMemberScript()->IsSpawning())
            break;
        if (!pCASEVAC->IsSpawnLocationM923()) {
            Unlock();
            _ReplacementsState[i] = RSSTATE_MOVING;
            break;
        }
        if (!_ReplacmentEventAnimSet->_pCinData->_bDone)
            break;
        // He gets out of the truck.
        CProp *const pTruck = pCASEVAC->_pSpawnLocation;
        CHuman *const pHuman = pMan->_pSoldier;
        AnimationSet *const pAnim = _ReplacmentEventAnimSet->GetCustomAnimSet(pHuman);
        ZeroVector3 pos, dir;
        Locate(pTruck->Find("med_passenger_getin_locator"), pos, dir);
        local_players::ForEach([] { CHuman::SetTransparencies(true); });
        pHuman->SetInitialPosition(pos);
        pHuman->SetInitialOrientation(dir);
        pHuman->_crcProp = pTruck->id;
        pHuman->QueueCustomAnim(CRC("sld1_m923_pass_getOut"), pAnim, IDLE_NONE, IDLE_STD, false, false, nullptr);
        pMan->_PrePosture = pHuman->_IdleReq;
        pHuman->SetIdlePosture(IDLE_STD);
        _ReplacementsState[i] = RSSTATE_EXITING;
        break;
    }
    case RSSTATE_EXITING: {
        if (pMan->_pSoldier->_pAnim->_Mode != CHuman::MODE_IDLE)
            break;
        const ZeroVector3 finalpos = pCASEVAC->_Position;
        // (from where the one stands who brought the wounded man, as in the original)
        const ZeroVector3 from = pDropper->GetFeetPos();
        Go(pMan, finalpos, (finalpos - from).GetNormalizeXZ(), Distance(from, finalpos), false);
        Unlock();
        _ReplacementsState[i] = RSSTATE_MOVING;
        break;
    }
    case RSSTATE_MOVING:
        if (!pMan->IsFinished(nullptr, AQT_DEFAULT))
            break;
        if (pCASEVAC->_AlphaCinema != CRC() && pCASEVAC->_AlphaCinema != CRC("none"))
            medic::StartCinema(pCore, pCASEVAC->_AlphaCinema);
        _pReplacements[i] = nullptr;
        _ReplacementsState[i] = RSSTATE_FINISHED;
        break;
    default:
        break;
    }
}

void CAITeamCASEVACAction::ChildDied(CAIAction *pAction, TActionEndReason kReason) {
    if (!_bAtomic && kReason == AER_ABORTED)
        End(AER_ABORTED);
}

bool CAITeamCASEVACAction::End(TActionEndReason reason) {
    CAITeam *const pTeam = GetTeam();
    if (!pTeam)
        return true;
    CAIAction::End(reason);
    if (_Data._ActionData.bLiveForm)
        return true;
    if (CCASEVAC *const pCASEVAC = CCASEVACManager::Get().GetCasevac(_Data._CasevacID)) {
        if (_bCASEVACRef) {
            pCASEVAC->RemRef();
            _bCASEVACRef = false;
        }
        if (_bSetDropping) {
            pCASEVAC->_bDroppingCasuality = false;
            _bSetDropping = false;
        }
        if (_ResuppliersState > RSTATE_INIT && _ResuppliersState <= RSTATE_MOVEBACK)
            pCASEVAC->_bGettingAmmo = false;
    }
    _AmmoEventAnimSet = nullptr;
    _DropEventAnimSet = nullptr;
    pTeam->_MoveActionDepth--;
    CAIManager::Get()._MsgGroup.Detach(_ZID);
    _ZID = 0;
    return true;
}

void CAITeamCASEVACActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    _ActionData.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _CasevacID);
}

void CAITeamCASEVACAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    _TargetFormation.LoadSave(pStream, pass);
    LoadSave_Pointers(pStream, pass, _pResupplier);
    const bool bLink = pass == LSP_LINK_SAVE || pass == LSP_LINK_LOAD;
    const auto Count = [&](int &kCount) {
        if (bLink)
            LoadSave_Value(*pStream, pass == LSP_LINK_SAVE, kCount);
    };
    Count(_DropperCount);
    for (int i = 0; i < _DropperCount; i++)
        LoadSave_Pointers(pStream, pass, _pDropper[i], _pReplacements[i]);
    Count(_KOdCount);
    for (int i = 0; i < _KOdCount; i++)
        LoadSave_Pointers(pStream, pass, _pKOd[i]);
    Count(_NPCKOdCount);
    for (int i = 0; i < _NPCKOdCount; i++)
        LoadSave_Pointers(pStream, pass, _pNPCKOd[i]);
    LoadSave_Values(pStream, pass, _State, _bCarrying, _DoorMat, _ResuppliersState, _bCanRefill, _DestPos, _DestDir,
            _ReturnPos, _ReturnDir, _RefillTime, _RefillCurr, _RefillMax);
    for (int i = 0; i < _DropperCount; i++)
        LoadSave_Values(pStream, pass, _DroppersState[i], _ReplacementsState[i]);
    LoadSave_Values(pStream, pass, _DropReturnPos, _DropReturnDir, _DropTimer, _Locked, _bFinishedEarly, _bCASEVACRef,
            _bSetDropping, _AmmoEventAnimSet, _bAmmoSourceLeft, _DropEventAnimSet, _ReplacmentEventAnimSet);
}

CAITeamCASEVACActionSetup::CAITeamCASEVACActionSetup() {}

CAITeamCASEVACActionSetup::CAITeamCASEVACActionSetup(CAITeam &Team, CAIManager::ActionData *pData, int casevacId)
    : CAIActionSetup(&Team) {
    _ActionData = *pData;
    _CasevacID = casevacId;
    if (_ActionData.bLiveForm)
        _bVirtual = true;
}

CRC CAITeamCASEVACAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAITeamCASEVACAction::GetDebugName() const {
    return "CAITeamCASEVACAction";
}

CAIAction *CAITeamCASEVACAction::CreateNewInstance() {
    return new CAITeamCASEVACAction;
}

CAIFormation *CAITeamCASEVACAction::GetTargetFormation() {
    return &_TargetFormation;
}

ZeroID CAITeamCASEVACAction::GetID() {
    return _ZID;
}

}  // namespace fswth
