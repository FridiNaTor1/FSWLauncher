#include "fswth/ai/actions/CAISoldierAnimAction.h"

#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/LoadSaveValue.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static int dummy42 = CAIResourceManager::Get().AddActionFactory(CAISoldierAnimAction::CreateNewInstance, "CAISoldierAnimAction");
CRC CAISoldierAnimAction::_TypeName;

bool CAISoldierAnimAction::Init(CAISoldierAnimActionSetup *pSetup) {
    CAIAction::Init(pSetup);
    _Data = *pSetup;
    _AnimTimeLeft = 0.0f;
    _Flags = 0;
    return true;
}

bool CAISoldierAnimAction::Begin() {
    CAIAction::Begin();
    CAISoldier *pSoldier = GetSoldier();
    CHuman *pHuman = pSoldier->_pSoldier;
    if (_Data._Name == CRC() && pHuman->IsMoving())
        return false;
    if ((pHuman->_pAnim->_Mode == CHuman::MODE_IDLE || pHuman->_pAnim->_Mode == CHuman::MODE_TRANSITION) &&
            pSoldier->_pVehicle)
        pHuman->ClearQueue();
    bool bStarted;
    if (_Data._Name == CRC())
        bStarted = pHuman->TriggerAnimation(_Data._Animation, _AnimTimeLeft);
    else
        bStarted = pHuman->QueueCustomAnim(_Data._Name, _Data._pCustomAnimSet, _Data._StartPosture, _Data._EndPosture,
                _Data.u._bInBlend, _Data.u._bOutBlend, &_AnimTimeLeft);
    _AnimTimeLeft = _Data._DurationScale * _AnimTimeLeft;
    if (!bStarted)
        End(AER_COMPLETED);
    return true;
}

bool CAISoldierAnimAction::Process(float dt) {
    if (!CAIAction::Process(dt))
        return false;
    CAISoldier *pSoldier = GetSoldier();
    if (!_Data.u._bHaveFacing) {
        if (!_bIsTurning) {
            _bIsTurning = 1;
            pSoldier->_Scanner.Scan(&_Data._PreFacing, false, true, true, false, true);
        }
        ZeroVector3 cf;
        pSoldier->GetCurrFacing(&cf);
        if (fabsf(cf.x - _Data._PreFacing.x) > 0.05f || fabsf(cf.y - _Data._PreFacing.y) > 0.05f ||
                fabsf(cf.z - _Data._PreFacing.z) > 0.05f)
            return true;
        _Data.u._bHaveFacing = 1;
    }
    CHuman *pHuman = pSoldier->_pSoldier;
    if (pHuman->_pAnim->_Mode != CHuman::MODE_IDLE || (pHuman->IsExitingVehicle() && pHuman->IsRidingInVehicle()))
        _AnimTimeLeft -= dt;
    else
        End(AER_COMPLETED);
    return true;
}

void CAISoldierAnimActionSetup::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIActionSetup::LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _Animation, _DurationScale, _PreFacing, _StartPosture, _EndPosture, _Name);
    if (pass == LSP_SAVE) {
        pStream->WriteCRC(_pCustomAnimSet ? _pCustomAnimSet->_Name : CRC());
    } else if (pass == LSP_LOAD) {
        CCinematicData *pData = CCinematicData::Find(pStream->ReadCRC());
        _pCustomAnimSet = !pData                  ? nullptr
                          : _pCore->GetCivilian() ? &pData->_CivilianAnims
                                                  : &pData->_SoldierAnims;
    }
    LoadSave_Values(pStream, pass, u._Flags);
}

void CAISoldierAnimAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAIAction::LoadSave(pStream, pass);
    _Data.LoadSave(pStream, pass);
    LoadSave_Values(pStream, pass, _AnimTimeLeft, _Flags);
}

CAISoldierAnimActionSetup::CAISoldierAnimActionSetup() {}

CAISoldierAnimActionSetup::CAISoldierAnimActionSetup(CAISoldier *pSoldier, TTriggerAnim animation,
        const ZeroVector3 *pFacing, float durationScale, bool bUseIdlePostures, TIdlePosture start,
        TIdlePosture end, bool inBlend, bool outBlend, const char *pName, AnimationSet *pCustomAnimSet)
    : CAIActionSetup(pSoldier) {
    _Animation = animation;
    _DurationScale = durationScale;
    _StartPosture = start;
    _EndPosture = end;
    u._bInBlend = inBlend;
    u._bOutBlend = outBlend;
    u._bUseStartEndPosture = bUseIdlePostures;
    if (pName)
        _Name = CRC(pName);
    _pCustomAnimSet = pCustomAnimSet;
    u._bHaveFacing = !pFacing;
    if (pFacing)
        _PreFacing = *pFacing;
}

CRC CAISoldierAnimAction::GetTypeName() {
    _TypeName = CRC(GetDebugName());
    return _TypeName;
}

const char *CAISoldierAnimAction::GetDebugName() const {
    return "CAISoldierAnimAction";
}

CAIAction *CAISoldierAnimAction::CreateNewInstance() {
    return new CAISoldierAnimAction;
}

}  // namespace fswth
