#include "fswth/script/gameplayobjects/CScoreZone.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/CObjectiveManager.h"

namespace fswth {

CScoreZone::CScoreZone() {
    _pZoneObjective = nullptr;
    _objectType = SCORE_ZONE;
    CScoreZone::ClearData();
}

CScoreZone::CScoreZone(int iID) : CPhysicalObject(iID) {
    _pZoneObjective = nullptr;
    _objectType = SCORE_ZONE;
    CScoreZone::ClearData();
}

void CScoreZone::ClearData() {
    CPhysicalObject::ClearData();
    if (_pZoneObjective) {
        CObjectiveManager::Get().RemoveObjective(_pZoneObjective);
        delete _pZoneObjective;
        _pZoneObjective = nullptr;
    }
    _fZoneRadius = 3.0f;
    _cScoreObjectiveMsg = CRC();
    _bShowScoreObjective = false;
    _bDespawnOnCapture = false;
}

void CScoreZone::Update(float fElapsedTime) {}

void CScoreZone::SetScoreTrigger(CRC value) {
    _cScoreTrigger = value;  // inlined
}

void CScoreZone::SetShowObjective(bool value) {
    _bShowScoreObjective = value;  // inlined
}

void CScoreZone::SetObjectiveMsg(CRC value) {
    _cScoreObjectiveMsg = value;  // inlined
}

void CScoreZone::SetDespawnOnCapture(bool value) {
    _bDespawnOnCapture = value;  // inlined
}

CScoreZone::~CScoreZone() {
    CScoreZone::ClearData();
}

}  // namespace fswth
