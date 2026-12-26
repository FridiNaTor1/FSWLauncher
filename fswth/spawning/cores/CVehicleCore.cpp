#include "fswth/spawning/cores/CVehicleCore.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CVehicleScript.h"

namespace fswth {

CVehicleCore::CVehicleCore() {
    _eType = CT_VEHICLE;
}

CVehicleCore::~CVehicleCore() {
    CAIManager::Get()._MiscActors.Remove(this);
    KillAllScriptActions(static_cast<CVehicleScript *>(_pScript));
    CScriptManager::Get().DeleteScript(_pScript);
    _pScript->Release();
}

void CVehicleCore::ClearData() {
    CCore::ClearData();
    _eType = CT_VEHICLE;
}

void CVehicleCore::InitializeData(WLDVehicle *pWLDVehicle) {
    _cCoreName = pWLDVehicle->name;
    CVehicle *const pVehicle = CVehicle::CreateVehicle(pWLDVehicle);
    CAIVehicle *const pAIVehicle = new CAIVehicle(_cCoreName);
    pAIVehicle->Setup(pVehicle, (unsigned short)pWLDVehicle->team);
    pVehicle->SetAIVehicle(pAIVehicle);
    pAIVehicle->_bActive = 1;
    _pActor = pAIVehicle;
    pAIVehicle->_pCore = this;
    CAIManager::Get()._MiscActors.Prepend(this);
    _pScript = CScript::CreateScript(CRC("CVehicleScript"), pVehicle->id, _pActor, true);
    _coreState = CSTATE_ACTIVE;
    pVehicle->Release();
}

CAIActor *CVehicleCore::CreateEntity() {
    return nullptr;
}

void CVehicleCore::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCore::LoadSave(pStream, pass);
}

unsigned short CVehicleCore::GetSide() {
    return _pActor ? _pActor->_Side : 0;
}

void CVehicleCore::SetSide(unsigned short side) {
    if (_pActor) {
        _pActor->_Side = side;
        _pActor->_ThreatTracker._ThreatMask = CRulesManager::Get().GetThreatMask(side);
        _pActor->_ThreatTracker._CuriousMask = CRulesManager::Get().GetCuriousMask(side);
    }
}

void CVehicleCore::UpdateData() {}

void CVehicleCore::DestroyEntity() {}

}  // namespace fswth
