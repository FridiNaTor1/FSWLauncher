#include "fswth/objects/havok/CPhysicalVehicleInput.h"

#include <algorithm>
#include "fswth/managers/CScoreManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CPhysicalVehicleInput::CPhysicalVehicleInput() : _steer(0), _UNUSED_(0), _throttle(0), _bTurbo(0), _bHandbrake(0) {}  // inlined

void CPhysicalVehicleInput::Reset() {
    *this = CPhysicalVehicleInput();  // inlined
}

// Both take -1 .. 1
void CPhysicalVehicleInput::SetSteer(float fSteer) {
    _steer = static_cast<signed char>(std::clamp(fSteer, -1.0f, 1.0f) * 60.0f);  // inlined
}

float CPhysicalVehicleInput::GetSteer() const {
    return _steer * 0.016666668f;  // inlined
}

void CPhysicalVehicleInput::SetThrottle(float fThrottle) {
    _throttle = static_cast<signed char>(std::clamp(fThrottle, -1.0f, 1.0f) * 30.0f);  // inlined
}

float CPhysicalVehicleInput::GetThrottle() const {
    return _throttle * 0.033333335f;  // inlined
}

void CPhysicalVehicleInput::SetTurbo(bool bTurbo) {
    _bTurbo = bTurbo;  // inlined
}

bool CPhysicalVehicleInput::GetTurbo() const {
    return _bTurbo;  // inlined
}

void CPhysicalVehicleInput::SetHandbrake(float fHandbrake) {
    _bHandbrake = fHandbrake != 0.0f;  // inlined
}

bool CPhysicalVehicleInput::GetHandbrake() const {
    return _bHandbrake;  // inlined
}

bool CPhysicalVehicleInput::operator==(const CPhysicalVehicleInput &o) const {
    return _steer == o._steer && _throttle == o._throttle && _bTurbo == o._bTurbo && _bHandbrake == o._bHandbrake;  // inlined
}

bool CPhysicalVehicleInput::operator!=(const CPhysicalVehicleInput &o) const {
    return !(*this == o);  // inlined
}

void CPhysicalVehicleInput::Write(CBitStream *pStream) const {
    pStream->WriteBits(static_cast<uint32_t>(_steer), 7);
    pStream->WriteBits(0, 1);
    pStream->WriteBits(static_cast<uint32_t>(_throttle), 6);
    pStream->WriteBits(_bTurbo, 1);
    pStream->WriteBits(_bHandbrake, 1);
}

void CPhysicalVehicleInput::Read(CBitStream *pStream) {
    _steer = static_cast<signed char>(pStream->ReadBits(7));
    pStream->ReadBits(1);
    _throttle = static_cast<signed char>(pStream->ReadBits(6));
    _bTurbo = pStream->ReadBit();
    _bHandbrake = pStream->ReadBit();
}

void CPhysicalVehicleInput::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBits(static_cast<uint32_t>(_steer), 8);
        pStream->WriteBits(static_cast<uint32_t>(_throttle), 8);
        pStream->WriteBit(_bTurbo);
        pStream->WriteBit(_bHandbrake);
    } else if (pass == LSP_LOAD) {
        _steer = static_cast<signed char>(pStream->ReadBits(8));
        _throttle = static_cast<signed char>(pStream->ReadBits(8));
        _bTurbo = pStream->ReadBit();
        _bHandbrake = pStream->ReadBit();
    }
}

}  // namespace fswth
