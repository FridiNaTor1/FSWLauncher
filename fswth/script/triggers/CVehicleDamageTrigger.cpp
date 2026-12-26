#include "fswth/script/triggers/CVehicleDamageTrigger.h"

#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const CRC CVehicleDamageTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CVehicleDamageTrigger::CreateInstance, "CVehicleDamageTrigger");

CTrigger CVehicleDamageTrigger::CreateTrigger(CCore *pCore, int lArtilleryDamage, int lGrenadeDamage,
        int lBulletDamage) {
    return CTrigger(new CVehicleDamageTrigger(pCore, lArtilleryDamage, lGrenadeDamage, lBulletDamage));
}

CVehicleDamageTrigger::CVehicleDamageTrigger(CCore *pCore, int lArtilleryDamage, int lGrenadeDamage, int lBulletDamage)
    : CTriggerExpression(true), _pCore(pCore), _lArtilleryDamage(lArtilleryDamage), _lGrenadeDamage(lGrenadeDamage),
      _lBulletDamage(lBulletDamage) {}

void CVehicleDamageTrigger::Clear() {
    _lArtilleryDamage = 0;
    _lGrenadeDamage = 0;
    _lBulletDamage = 0;
}

bool CVehicleDamageTrigger::Update(float fDelta) {
    CAIVehicle *pAIVehicle = _pCore ? _pCore->GetAIVehicle() : nullptr;
    const CVehicle *pVehicle = pAIVehicle ? pAIVehicle->GetVehicle() : nullptr;
    if (!pVehicle)
        return false;
    // One sum of all the hits that count, compared with each of the limits
    int hits = 0;
    if (_lArtilleryDamage >= 0)
        hits = pVehicle->_numArtilleryExplosions;
    if (_lGrenadeDamage >= 0)
        hits += pVehicle->_numGrenadeExplosions;
    if (_lBulletDamage >= 0)
        hits += pVehicle->_numBulletHits;
    return (_lArtilleryDamage >= 0 && hits >= _lArtilleryDamage) || (_lGrenadeDamage >= 0 && hits >= _lGrenadeDamage) ||
           (_lBulletDamage >= 0 && hits >= _lBulletDamage);
}

void CVehicleDamageTrigger::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CExpression::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE: SavePtr(pStream, _pCore); break;
    case LSP_LINK_LOAD: _pCore = static_cast<CCore *>(LoadPtr(pStream)); break;
    case LSP_SAVE:
        pStream->WriteI16(_lArtilleryDamage);
        pStream->WriteI16(_lGrenadeDamage);
        pStream->WriteI16(_lBulletDamage);
        break;
    case LSP_LOAD:
        _lArtilleryDamage = pStream->ReadI16();
        _lGrenadeDamage = pStream->ReadI16();
        _lBulletDamage = pStream->ReadI16();
        break;
    default: break;
    }
}

uint32_t CVehicleDamageTrigger::HashState() const {
    return CExpression::HashState() ^ HashCore(_pCore) ^ static_cast<uint32_t>(_lBulletDamage) ^
           static_cast<uint32_t>(_lArtilleryDamage) ^ static_cast<uint32_t>(_lGrenadeDamage);
}

CVehicleDamageTrigger::CVehicleDamageTrigger()
    : CTriggerExpression(true), _pCore(), _lArtilleryDamage(), _lGrenadeDamage(), _lBulletDamage() {}  // inlined

CExpression *CVehicleDamageTrigger::CreateInstance(CBitStream *pStream) {
    return new CVehicleDamageTrigger();
}

CRC CVehicleDamageTrigger::GetTypeID() const {
    return _crcTrigger;
}

const char *CVehicleDamageTrigger::GetDebugName() const {
    return "CVehicleDamageTrigger";
}

}  // namespace fswth
