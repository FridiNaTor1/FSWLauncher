#include "fswth/ai/actions/CAISoldierEnterExitVehicleAction.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAISoldierAnimAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAITeamFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/cinematics/CCinematic.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/runtime/local_players.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CVehicleScript.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// Places at a vehicle that need more than an animation: the four moves between the driver's seat and the gun
static const CRC kGunnerToDriverHMMV("hmmv_gunner_to_driver");
static const CRC kGunnerToDriverPSRV("psrv_gunner_to_driver");
static const CRC kDriverToGunnerPSRV("psrv_driver_to_gunner");
static const CRC kDriverToGunnerHMMV("hmmv_driver_to_gunner");

// The animation of every place, and the one a civilian plays there where it is another
struct SPositionAnimation {
    CRC cPosition;
    const char *pSoldier;
    const char *pCivilian;
};
static const SPositionAnimation kPositionAnimations[] = {
        {CRC(0x8d914a4cu), "3_2_Alafad_custom_get_in", nullptr},
        {CRC("rb_enter2"), "alafad_get_in", nullptr},
        {CRC("rb_enter1"), "body_guard01_get_in", nullptr},
        {CRC(0xa90942e0u), "body_guard02_get_in", nullptr},
        {CRC(0x934a3cddu), "civ_bus_enter1", nullptr},
        {CRC(0x818adfc0u), "civ_bus_enter2", nullptr},
        {CRC(0x98deef9au), "civ_bus_exit1", nullptr},
        {CRC(0x8a1e0c87u), "civ_bus_exit2", nullptr},
        {CRC(0x9ffe14e7u), "civ_driver_Peugeot_getin", nullptr},
        {CRC(0x4d2026d3u), "civ_driver_Peugeot_getout", nullptr},
        {CRC("civ_driver_bus_in"), "civ_driver_bus_in", nullptr},
        {CRC("civ_driver_bus_out"), "civ_driver_bus_out", nullptr},
        {CRC("med_passenger_getout_locator"), "civ_m923_Passenger_GetOut", nullptr},
        {CRC(0x5a360aadu), "civ_m923_getin_01", nullptr},
        {CRC(0x48f6e9b0u), "civ_m923_getin_02", nullptr},
        {CRC(0xbaf643d6u), "civ_m923_getin_03", nullptr},
        {CRC(0x6d772f8au), "civ_m923_getin_04", nullptr},
        {CRC(0x996be76eu), "civ_m923_getout_01", nullptr},
        {CRC(0x8bab0473u), "civ_m923_getout_02", nullptr},
        {CRC(0x79abae15u), "civ_m923_getout_03", nullptr},
        {CRC(0xae2ac249u), "civ_m923_getout_04", nullptr},
        {CRC(0xae2cc6e9u), "civ_passenger_Peugeot_getin", nullptr},
        {CRC(0x4f0158f4u), "civ_passenger_Peugeot_getout", nullptr},
        {CRC(0x9aaeaeb8u), "sld1_BMP_getIn_LF_1", nullptr},
        {CRC(0x886e4da5u), "sld1_BMP_getIn_LF_2", nullptr},
        {CRC(0x9f5e1dcau), "sld1_BMP_getIn_RT_1", nullptr},
        {CRC(0x8d9efed7u), "sld1_BMP_getIn_RT_2", nullptr},
        {CRC(0xf29ef30au), "sld1_BMP_getOut_LF_1", nullptr},
        {CRC(0xe05e1017u), "sld1_BMP_getOut_LF_2", nullptr},
        {CRC(0xf76e4078u), "sld1_BMP_getOut_RT_1", nullptr},
        {CRC(0xe5aea365u), "sld1_BMP_getOut_RT_2", nullptr},
        {CRC("hmmv_gunner_to_driver"), "sld1_HMMV_gunnerToDriver_trans", nullptr},
        {CRC("psrv_driver_to_gunner"), "sld1_PSRV_driverToGunner_trans", nullptr},
        {CRC("psrv_gunner_to_driver"), "sld1_PSRV_gunnerToDriver_trans", nullptr},
        {CRC(0xb268309eu), "sld1_bus_enter1", nullptr},
        {CRC(0xa0a8d383u), "sld1_bus_enter2", nullptr},
        {CRC(0x6057ce67u), "sld1_bus_exit_1", nullptr},
        {CRC(0x72972d7au), "sld1_bus_exit_2", nullptr},
        {CRC(0xe2e49b5du), "sld1_driver_Peugeot_getin", nullptr},
        {CRC(0x86d607e7u), "sld1_driver_Peugeot_getout", nullptr},
        {CRC("lb_enter"), "sld1_enter_soldier_LB", nullptr},
        {CRC("lb2_enter"), "sld1_enter_soldier_LB2", nullptr},
        {CRC("rb_enter"), "sld1_enter_soldier_RB", nullptr},
        {CRC("rf_enter"), "sld1_enter_soldier_RF", nullptr},
        {CRC("lb_exit"), "sld1_exit_soldier_LB", nullptr},
        {CRC("lb2_exit"), "sld1_exit_soldier_LB2", nullptr},
        {CRC("rb_exit"), "sld1_exit_soldier_RB", nullptr},
        {CRC("rf_exit"), "sld1_exit_soldier_RF", nullptr},
        {CRC("ground_gunner_locator"), "sld1_gnr_jump_toStdSight", nullptr},
        {CRC("hmmv_driver_to_gunner"), "sld1_hmmv_drivertogunner_trans", nullptr},
        {CRC("lb_enter_gun"), "sld1_humGun_get_in_LB", nullptr},
        {CRC(0xdef25183u), "sld1_humGun_get_in_LB", nullptr},
        {CRC("lb_exit_gun"), "sld1_humGun_get_out_LB", nullptr},
        {CRC(0x36a8c1b6u), "sld1_humGun_get_out_LB", nullptr},
        {CRC("med_driver_getin_locator"), "sld1_m923_Driver_getIn", "civ_m923_Driver_GetIn"},
        {CRC("med_driver_getout_locator"), "sld1_m923_Driver_getOut", "civ_m923_Driver_GetOut"},
        {CRC("med_passenger_getin_locator"), "sld1_m923_pass_getIn", "civ_m923_Passenger_GetIn"},
        {CRC(0x68905178u), "sld1_m923_pass_getOut", nullptr},
        {CRC("rear_getin_01_locator"), "sld1_mp923_getInB_01", nullptr},
        {CRC("rear_getin_02_locator"), "sld1_mp923_getInB_02", nullptr},
        {CRC("rear_getin_03_locator"), "sld1_mp923_getInB_03", nullptr},
        {CRC("rear_getin_04_locator"), "sld1_mp923_getInB_04", nullptr},
        {CRC("rear_getout_01_locator"), "sld1_mp923_getOutB_01", nullptr},
        {CRC("rear_getout_02_locator"), "sld1_mp923_getOutB_02", nullptr},
        {CRC("rear_getout_03_locator"), "sld1_mp923_getOutB_03", nullptr},
        {CRC("rear_getout_04_locator"), "sld1_mp923_getOutB_04", nullptr},
        {CRC(0x274fde07u), "sld1_passenger_Peugeot_getin", nullptr},
        {CRC(0x67dca615u), "sld1_passenger_Peugeot_getout", nullptr},
        {CRC("locator_getin_gunner"), "sld1_tech_Std_toGnr", nullptr},
        {CRC("locator_getin_driver"), "sld1_tech_getin_driver", nullptr},
        {CRC("locator_getin_driver_panic"), "sld1_tech_getin_driver_panic", nullptr},
        {CRC("locator_getin_passenger"), "sld1_tech_getin_passenger", nullptr},
        {CRC("locator_getin_passenger_panic"), "sld1_tech_getin_passenger_panic", nullptr},
        {CRC("locator_getout_driver"), "sld1_tech_getout_driver", nullptr},
        {CRC("locator_getout_driver_panic"), "sld1_tech_getout_driver_panic", nullptr},
        {CRC("locator_getout_passenger"), "sld1_tech_getout_passenger", nullptr},
        {CRC(0xf224bb7au), "sld1_tech_getout_passenger_panic", nullptr},
};

static bool HasMountedWeapon(CAISoldier *pSoldier) {
    return pSoldier->_pVehicle && pSoldier->_pSoldier->_pCurrentWeapon &&
            pSoldier->_pSoldier->_pCurrentWeapon->IsMounted();
}

// The script of the soldier's man, where he has one
static CHumanScript *ScriptOf(CAIAction &kAction) {
    CAISoldier *const pSoldier = kAction.GetSoldier();
    CCore *const pCore = pSoldier ? pSoldier->_pCore : nullptr;
    if (!pCore || (pCore->_eType != CCore::CT_SOLDIER && pCore->_eType != CCore::CT_CIVILIAN) || !pCore->_pScript)
        return nullptr;
    return pCore->GetHumanScript();
}

// Puts the man at the locator; the gunner of the left rear door leaves backwards
static void PlaceAtLocator(CHuman *pHuman, ZeroObject *pLocator, const CRC &cPosition) {
    pHuman->SetInitialPosition(pLocator->GetWorldMatrixSlow().posit___);
    const float fSign = cPosition == CRC("lb_exit_gun") ? -1.0f : 1.0f;
    pHuman->SetInitialOrientation(pLocator->GetWorldMatrixSlow().right___ * fSign);
}

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierEnterExitVehicleAction::CreateNewInstance, "CAISoldierEnterExitVehicleAction");
CRC CAISoldierEnterExitVehicleAction::_TypeName;

CAISoldierEnterExitVehicleActionSetup::CAISoldierEnterExitVehicleActionSetup(const
        CAISoldierEnterExitVehicleActionSetup &original)
    : CAIActionSetup(original) {
    // Neither the soldier nor his team is taken over
    _pCore = nullptr;
    _TeamHandle = CAITeamHandle();
    _bVirtual = false;
    _pType = original._pType;
    _movePosture = original._movePosture;
    _pCinData = original._pCinData;
    _vehicleCRC = original._vehicleCRC;
    _cPosition = original._cPosition;
    _bEnter = original._bEnter;
    _cFinishedTrigger = original._cFinishedTrigger;
    _cGroup = original._cGroup;
    _bEnterInstant = original._bEnterInstant;
}

CAISoldierEnterExitVehicleActionSetup::CAISoldierEnterExitVehicleActionSetup(CAISoldier *pSoldier, CRC vehicleCRC, CRC
        cPosition, CCinematicData *pCinData, TMovePosture movePosture, bool bEnter, CRC cFinishedTrigger, CRC cGroup,
        bool bEnterInstant)
    : CAIActionSetup(pSoldier) {
    _vehicleCRC = vehicleCRC;
    _cPosition = cPosition;
    _pCinData = pCinData;
    _movePosture = movePosture;
    _bEnter = bEnter;
    _cFinishedTrigger = cFinishedTrigger;
    _cGroup = cGroup;
    _bEnterInstant = bEnterInstant;
}

bool CAISoldierEnterExitVehicleAction::Init(CAISoldierEnterExitVehicleActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = CAISoldierEnterExitVehicleActionSetup(*pSetup);
    _State = STATE_LOADING;
    CSoldier *const pHuman = static_cast<CSoldier *>(GetSoldier()->_pSoldier);
    pHuman->Activate();
    _bAtomic = true;
    if (_Data._bEnter)
        pHuman->SetEnteringVehicle(true);
    else
        pHuman->SetExitingVehicle(true);
    _ControllerType = -1;
    if (CHumanScript *const pScript = ScriptOf(*this)) {
        _ControllerType = pScript->_eController;
        pScript->SetController(CEntityScript::CONTROLLER_SCRIPT);
    }
    return true;
}

bool CAISoldierEnterExitVehicleAction::Begin() {
    return CAIAction::Begin();
}

TIdlePosture CAISoldierEnterExitVehicleAction::GetStartIdle() {
    return _Data._cPosition == kGunnerToDriverHMMV || _Data._cPosition == kGunnerToDriverPSRV ? IDLE_GNR_HUMVEE
                                                                                             : IDLE_STD;
}

TIdlePosture CAISoldierEnterExitVehicleAction::GetEndIdle() {
    return _Data._cPosition == kDriverToGunnerPSRV || _Data._cPosition == kDriverToGunnerHMMV ? IDLE_GNR_HUMVEE
                                                                                             : IDLE_STD;
}

bool CAISoldierEnterExitVehicleAction::GetInFinished() {
    CAISoldier *const pSoldier = GetSoldier();
    if (_Data._cPosition == kGunnerToDriverHMMV || _Data._cPosition == kGunnerToDriverPSRV)
        return pSoldier->_pSoldier->IsRidingInVehicle();
    if (_Data._cPosition == kDriverToGunnerPSRV || _Data._cPosition == kDriverToGunnerHMMV)
        return HasMountedWeapon(pSoldier);
    return pSoldier->_pSoldier->IsRidingInVehicle() || pSoldier->IsVehicleGunner();
}

AnimationSet *CAISoldierEnterExitVehicleAction::GetAnimSet() {
    CCinematicData *const pData = _Data._pCinData;
    return GetSoldier()->_pSoldier->GetCivilian() ? &pData->_CivilianAnims : &pData->_SoldierAnims;
}

bool CAISoldierEnterExitVehicleAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *const pSoldier = GetSoldier();
    CSoldier *const pHuman = static_cast<CSoldier *>(pSoldier->_pSoldier);
    switch (_State) {
        case STATE_LOADING:
            if (!_Data._pCinData || _Data._pCinData->_bDone)
                _State = STATE_INIT;
            break;
        case STATE_INIT: {
            pHuman->_crcProp = _Data._vehicleCRC;
            if (pSoldier->GetTeam())
                pSoldier->GetTeam()->_bIgnoreVehicles = true;
            if (!_Data._bEnter) {
                if (_Data._cPosition == CRC("lb_exit") || _Data._cPosition == CRC("lb_exit_gun") ||
                        _Data._cPosition == CRC("lb2_exit"))
                    _fWaitTimer = 0.5f;
                else
                    _fWaitTimer = CRandomManager::Get()._missionRand.GetRandFloat();
                _State = STATE_GETOUT_WAIT;
                break;
            }
            CVehicle *const pVehicle = CPropManager::Get().FindVehicle(_Data._vehicleCRC);
            const CRC cPosition = GetPositionName(_Data._cPosition);
            ZeroObject *const pLocator = pVehicle->Find(cPosition);
            if (!pLocator) {
                if (cPosition.NotEmpty()) {
                    End(AER_COMPLETED);
                    return false;
                }
                pSoldier->_pVehicle->AimFront();
                _State = STATE_GETIN;
                break;
            }
            const ZeroVector3 posVec = pLocator->GetWorldMatrixSlow().posit___;
            ZeroVector3 frontVec = pLocator->GetWorldMatrixSlow().right___;
            frontVec.y = 0.0f;
            if (_Data._bEnterInstant) {
                pHuman->SetInitialPosition(posVec);
                pHuman->SetInitialOrientation(frontVec);
            } else {
                CAISoldierPathActionSetup setup(*pSoldier, posVec, frontVec, _Data._movePosture, IDLE_STD, false,
                        nullptr, nullptr, false, false, false, false, false, false, nullptr, 0.0f);
                _moveActionHandle =
                        CAIResourceManager::Get().AllocAction(static_cast<CAISoldierPathAction *>(nullptr), &setup);
                pSoldier->QueueAction(_moveActionHandle, AQT_DEFAULT, nullptr, false);
            }
            _State = STATE_GETIN;
            break;
        }
        case STATE_GETOUT_WAIT:
            _fWaitTimer -= dt;
            if (_fWaitTimer < 0.0f)
                _State = STATE_GETOUT;
            break;
        case STATE_GETOUT: {
            CVehicle *const pVehicle = CPropManager::Get().FindVehicle(_Data._vehicleCRC);
            DetachFromVehicle();
            if (ZeroObject *const pLocator = pVehicle->Find(GetPositionName(_Data._cPosition)))
                PlaceAtLocator(pHuman, pLocator, _Data._cPosition);
            const char *const pAnimation = GetAnimationName(_Data._cPosition, pHuman->GetCivilian() != nullptr);
            if ((pHuman->_pAnim->_Mode == CHuman::MODE_IDLE || pHuman->_pAnim->_Mode == CHuman::MODE_TRANSITION) &&
                    pSoldier->_pVehicle)
                pHuman->ClearQueue();
            pHuman->QueueCustomAnim(CRC(pAnimation), GetAnimSet(), IDLE_NONE, IDLE_STD, false, false, nullptr);
            _State = STATE_WAIT_FOR_GETOUT_ANIMATION_TO_FINISH;
            break;
        }
        case STATE_GETIN: {
            if (_moveActionHandle.GetPtr())
                break;
            if (pSoldier->_pVehicle && !pSoldier->_pVehicle->_bLockedFront) {
                pSoldier->_pVehicle->AimFront();
                break;
            }
            pHuman->Activate();
            const char *const pAnimation = GetAnimationName(_Data._cPosition, pHuman->GetCivilian() != nullptr);
            if (_Data._bEnterInstant) {
                pHuman->EnterVehicleInstant(pAnimation, GetAnimSet());
            } else {
                CAISoldierAnimActionSetup setup(pSoldier, TRIGGER_NONE, nullptr, 1.0f, false, GetStartIdle(),
                        GetEndIdle(), false, false, pAnimation, GetAnimSet());
                CAIActionHandle actionH =
                        CAIResourceManager::Get().AllocAction(static_cast<CAISoldierAnimAction *>(nullptr), &setup);
                pSoldier->QueueAction(actionH, AQT_DEFAULT, this, false);
                pHuman->SetDummyVisible(false, GetPositionName(_Data._cPosition));
            }
            _State = STATE_WAIT_FOR_GETIN_ANIMATION_TO_FINISH;
            break;
        }
        case STATE_WAIT_FOR_GETIN_ANIMATION_TO_FINISH:
            if (GetInFinished())
                End(AER_COMPLETED);
            break;
        case STATE_WAIT_FOR_GETOUT_ANIMATION_TO_FINISH:
            if (pHuman->IsPlayingTrigger() && pSoldier->_pVehicle) {
                CVehicle *const pVehicle = CPropManager::Get().FindVehicle(_Data._vehicleCRC);
                if (ZeroObject *const pLocator = pVehicle->Find(GetPositionName(_Data._cPosition)))
                    PlaceAtLocator(pHuman, pLocator, _Data._cPosition);
                pHuman->Activate();
                pHuman->SetRidingInVehicle(false);
                pVehicle->RemovePassenger(pSoldier->_pCore);
            }
            if (pHuman->_pAnim->_Mode == CHuman::MODE_IDLE &&
                    (!pHuman->IsExitingVehicle() || !pHuman->IsRidingInVehicle()))
                End(AER_COMPLETED);
            break;
    }
    return true;
}

void CAISoldierEnterExitVehicleAction::DetachFromVehicle() {
    CEntityScript *const pScript =
            CEntityScript::FindEntityScriptByID(CVehicleScript::FindEntityIDByCRC(_Data._vehicleCRC));
    CVehicle *const pVehicle = static_cast<CAIVehicle *>(pScript->_pActor)->GetVehicle();
    if (!pVehicle)
        return;
    const CCore *const pGunner = pVehicle->_pMountedWeapon ? pVehicle->_pMountedWeapon->_pUser : nullptr;
    if (pGunner == GetSoldier()->_pCore)
        pVehicle->DetachCharacter();
}

bool CAISoldierEnterExitVehicleAction::End(TActionEndReason reason) {
    CAISoldier *const pSoldier = GetSoldier();
    CAIResourceManager &kResources = CAIResourceManager::Get();
    if (_Data._bEnter)
        pSoldier->_pSoldier->SetEnteringVehicle(false);
    else
        pSoldier->_pSoldier->SetExitingVehicle(false);
    if (pSoldier->GetTeam())
        pSoldier->GetTeam()->_bIgnoreVehicles = false;

    // Others of his group still at it?
    bool bOthersBusy = false;
    if (_Data._cGroup.NotEmpty()) {
        ZeroList<CCore *> kCores;
        if (_Data._cGroup == CRC("FIRETEAM")) {
            if (pSoldier->GetTeam())
                pSoldier->GetTeam()->GetRoot()->GetSoldiersDeep(kCores, false);
        } else if (CGroupDefinition *const pGroup = CGroupManager::Get().GetGroupDefinition(_Data._cGroup)) {
            for (auto *pNode = pGroup->_coreList.GetFirst(); pNode; pNode = pNode->next)
                kCores.Append(pNode->info);
        }
        for (auto *pNode = kCores.GetFirst(); pNode; pNode = pNode->next) {
            CAISoldier *const pOther = pNode->info->GetAISoldier();
            if (pOther && (pOther->_pSoldier->IsExitingVehicle() || pOther->_pSoldier->IsEnteringVehicle())) {
                bOthersBusy = true;
                break;
            }
        }
    }

    CVehicle *const pVehicle = CPropManager::Get().FindVehicle(_Data._vehicleCRC);
    if (_Data._bEnter && reason == AER_COMPLETED)
        pVehicle->AddPassenger(pSoldier->_pCore);
    local_players::ForEach([&] {
        if (CHUDCmd::Get()._pViewedCore == pSoldier->_pCore)
            CHUDCmd::Get().SetViewedCore(CHUDCmd::Get()._pViewedCore, false, true, true, false);
    });
    if (CHumanScript *const pScript = ScriptOf(*this); pScript && _ControllerType >= 0)
        pScript->SetController(static_cast<CEntityScript::ControllerType>(_ControllerType));
    CAIAction::End(reason);

    if (!bOthersBusy) {
        const CRC cProp = pSoldier->_pSoldier->_crcProp;
        if (cProp.NotEmpty()) {
            if (CProp *const pProp = CPropManager::Get().FindProp(cProp))
                pProp->AddDoorSwingClose(CRC(), false, 0.0f);
        }
        CManualTrigger::SetManualTrigger(_Data._cFinishedTrigger, reason == AER_COMPLETED, CRC());
    }
    if (_Data._bEnter && reason != AER_ABORTED && !HasMountedWeapon(pSoldier)) {
        pSoldier->_pSoldier->DeActivate();
        pSoldier->_bActive = true;
    }
    if (HasMountedWeapon(pSoldier)) {
        // The new gunner covers the front of his vehicle
        pSoldier->_bScanPermission = true;
        const ZeroVector3 vFront = static_cast<const ZeroVector3 &>(pVehicle->_WorldMtx.front___) * 3.0f;
        const ZeroVector3 vAhead = vFront + pVehicle->_pAIVehicle->GetEyePos(false, false);
        const ZeroVector3 vDir = Normalize(vAhead - pSoldier->GetEyePos(false, false));
        const ZeroVector3 vTarget = CAITeamFireAction::GenerateTargetPointFromRay(pSoldier->GetEyePos(false, false),
                vDir, nullptr, true, false, 100.0f);
        CAISoldierFireActionSetup kSetup(pSoldier, vTarget, MODE_POINT, pSoldier->GetFeetPos(), false, nullptr, 0.0f,
                nullptr, false, false, false, false, nullptr, 0.9f, nullptr, BT_ANY, false, false, false, false,
                false, false, WEAPON_NONE, false, -1, FIRE_NORMAL, false, false, true, false, false, false, false,
                1.0f, true, false, 0.0f, nullptr, true, nullptr, nullptr, nullptr);
        CAIActionHandle fireH = kResources.AllocAction(static_cast<CAISoldierFireAction *>(nullptr), &kSetup);
        pSoldier->QueueAction(fireH, AQT_DEFAULT, nullptr, false);
    }
    return true;
}

TAIActionQueueType CAISoldierEnterExitVehicleAction::GetDefaultQueue() {
    return AQT_ANYMISC;
}

const char *CAISoldierEnterExitVehicleAction::GetAnimationName(CRC positionCRC, bool bCivilian) {
    for (const SPositionAnimation &kAnimation : kPositionAnimations) {
        if (kAnimation.cPosition == positionCRC)
            return bCivilian && kAnimation.pCivilian ? kAnimation.pCivilian : kAnimation.pSoldier;
    }
    return nullptr;
}

CRC CAISoldierEnterExitVehicleAction::GetPositionName(CRC positionCRC) {
    // The gunner climbs in and out at the left rear door; the changes of seat have no place outside
    if (positionCRC == CRC("lb_exit_gun"))
        return CRC("lb_exit");
    if (positionCRC == CRC("lb_enter_gun") || positionCRC == CRC(0xdef25183u))
        return CRC("lb_enter");
    if (positionCRC == kGunnerToDriverHMMV || positionCRC == kGunnerToDriverPSRV ||
            positionCRC == kDriverToGunnerPSRV || positionCRC == kDriverToGunnerHMMV)
        return CRC();
    return positionCRC;
}

void CAISoldierEnterExitVehicleActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        LoadSave_Values(pStream, pass, _vehicleCRC, _cPosition, _movePosture);
        pStream->WriteCRC(_pCinData ? _pCinData->_Name : CRC());
        LoadSave_Values(pStream, pass, _bEnter, _cFinishedTrigger, _cGroup, _bEnterInstant);
    } else if (pass == LSP_LOAD) {
        LoadSave_Values(pStream, pass, _vehicleCRC, _cPosition, _movePosture);
        const CRC cCinematic = pStream->ReadCRC();
        // The original reads through the null pointer where the cinematic is gone
        CCinematic *const pCinematic = CCinematicManager::Get().FindPlayingOrQueuedCinematic(cCinematic, nullptr);
        _pCinData = pCinematic ? pCinematic->_pCinData : nullptr;
        LoadSave_Values(pStream, pass, _bEnter, _cFinishedTrigger, _cGroup, _bEnterInstant);
    }
}

void CAISoldierEnterExitVehicleAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _moveActionHandle, _State, _fWaitTimer, _ControllerType);
}

CAISoldierEnterExitVehicleActionSetup::CAISoldierEnterExitVehicleActionSetup() {}

CAISoldierEnterExitVehicleActionSetup::~CAISoldierEnterExitVehicleActionSetup() {

}

CRC CAISoldierEnterExitVehicleAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierEnterExitVehicleAction::GetDebugName() const {
    return "CAISoldierEnterExitVehicleAction";
}

CAIAction *CAISoldierEnterExitVehicleAction::CreateNewInstance() {
    return new CAISoldierEnterExitVehicleAction;
}

}  // namespace fswth
