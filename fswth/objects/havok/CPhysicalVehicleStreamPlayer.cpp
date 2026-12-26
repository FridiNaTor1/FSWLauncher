#include "fswth/objects/havok/CPhysicalVehicleStreamPlayer.h"

#include <cmath>
#include <cstring>

#include "fswth/debug/DebugDraw.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/objects/vehicles/CVehicleEffects.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// "TSVF", "STR3" and "STR4" at the start of a recorded path; the oldest ones start with the first frame
static constexpr uint32_t STREAM_TAG_2 = 0x46565354, STREAM_TAG_3 = 0x33525453, STREAM_TAG_4 = 0x34525453;

CPhysicalVehicleStreamPlayer::CPhysicalVehicleStreamPlayer(CPhysicalVehicle *pPhysicalVehicle, const char *sStreamName,
        CBitStream *pFileStream, bool bEngineSound)
    : CPhysicalVehicleStreamController(pPhysicalVehicle), _pStream(pFileStream),
      _eStreamVersion(VEHICLE_STREAM_VERSION_1), _bOwnStream(true), _FutureMarkerCount(0), _szStreamName() {
    std::strncpy(_szStreamName, sStreamName ? sStreamName : "", sizeof(_szStreamName) - 1);
    if (!_pStream) {
        ZeroFile kFile(_szStreamName, "rb");
        const int lSize = kFile ? kFile.Size() : 0;
        // Without its file the path ends at once (the original leaves the object half made)
        _pStream = new CBitStream(static_cast<uint32_t>(lSize));
        if (lSize > 0)
            kFile.Read8(_pStream->GetBuffer(), 1, lSize);
    }
    if (!bEngineSound && _pPhysicalVehicle && _pPhysicalVehicle->_pVehicle && _pPhysicalVehicle->_pVehicle->_pEffects)
        _pPhysicalVehicle->_pVehicle->_pEffects->_bEnableEngineSound = false;

    if (_pStream->GetBitSize() >= 32) {
        switch (_pStream->ReadI32()) {
        case STREAM_TAG_2:
            _eStreamVersion = VEHICLE_STREAM_VERSION_2;
            _pStream->ReadBits(16);
            break;
        case STREAM_TAG_3:
            _eStreamVersion = VEHICLE_STREAM_VERSION_3;
            break;
        case STREAM_TAG_4:
            _eStreamVersion = VEHICLE_STREAM_VERSION_4;
            break;
        default:
            _pStream->SeekBit(0);
        }
    }
    if (_pPhysicalVehicle) {
        _pPhysicalVehicle->_pBody->setMotionType(hkMotion::MOTION_KEYFRAMED);
        _pPhysicalVehicle->SetController(this);
    }
    _LoadSaveType = LOADSAVE_STREAMPLAYER;
}

CPhysicalVehicleStreamPlayer::~CPhysicalVehicleStreamPlayer() {
    if (_pPhysicalVehicle) {
        _pPhysicalVehicle->_pBody->setMotionType(hkMotion::MOTION_DYNAMIC);
        if (CVehicle *pVehicle = _pPhysicalVehicle->_pVehicle) {
            if (pVehicle->_pEffects)
                pVehicle->_pEffects->_bEnableEngineSound = true;
            pVehicle->DespawnAnyoneUnderUs();
        }
    }
    // (The original only frees the streams it was given)
    if (_bOwnStream)
        delete _pStream;
}

void CPhysicalVehicleStreamPlayer::Update(float fDeltaTime) {
    _pPhysicalVehicle->_pVehicleInstance->resetForwardSlip();
    UpdateStream(fDeltaTime);
}

bool CPhysicalVehicleStreamPlayer::StreamHasMoreData() {
    return _pStream->TellBit() + 7 < _pStream->GetBitSize();
}

// What didn't change since the last frame is left out
bool CPhysicalVehicleStreamPlayer::ReadFrame(float &fSteer, ZeroVector3 &pos, ZeroQuaternion &rot, CRC &kSound) {
    if (!StreamHasMoreData())
        return false;
    if (_eStreamVersion == VEHICLE_STREAM_VERSION_1) {
        if (_pStream->TellBit() + 0x120 > _pStream->GetBitSize()) {
            _pStream->SeekBit(_pStream->GetBitSize() - 1);
            return false;
        }
        fSteer = _pStream->ReadF32();
        pos = _pStream->ReadVector4();
        rot = _pStream->ReadQuaternion();
        for (int i = 0; i < 8; i++)
            _pStream->ReadI32();
        return true;
    }
    if (_eStreamVersion == VEHICLE_STREAM_VERSION_2) {
        if (_pStream->ReadBit())
            fSteer = _pStream->ReadF32();
    } else {
        if (_pStream->ReadBit())
            _prevInput.Read(_pStream);
        fSteer = _prevInput.GetSteer();
    }
    if (_pStream->ReadBit())
        _prevPos = _pStream->ReadVector3();
    pos = _prevPos;
    if (_pStream->ReadBit())
        _prevRot = _pStream->ReadQuaternion();
    rot = _prevRot;
    if (_eStreamVersion != VEHICLE_STREAM_VERSION_2)
        kSound = _eStreamVersion == VEHICLE_STREAM_VERSION_4 && _pStream->ReadBit() ? _pStream->ReadCRC() : CRC();
    return true;
}

// Deletes itself at the end of the path
void CPhysicalVehicleStreamPlayer::UpdateStream(float fDeltaTime) {
    if (!StreamHasMoreData() || _pPhysicalVehicle->_pVehicle->_eVehicleState == VEHICLE_STATE_DEAD) {
        delete this;
        return;
    }
    _fStreamTime += fDeltaTime;
    while (_fStreamTime >= _fStreamStep) {
        _fStreamTime -= _fStreamStep;
        float fSteer = 0.0f;
        ZeroVector3 kPos;
        ZeroQuaternion kRot;
        CRC kSound;
        if (!ReadFrame(fSteer, kPos, kRot, kSound))
            continue;
        const uint32_t lNextFrame = _pStream->TellBit();
        if (kSound.crc) {
            if (CSoundSource *pSource = _pPhysicalVehicle->_pVehicle->_pEffects->GetSoundSource())
                pSource->Play(kSound);
        }
        // Between this frame and the next one
        ZeroVector3 kNextPos;
        ZeroQuaternion kNextRot;
        bool bNext = false;
        if (_fStreamTime > 0.0f) {
            float fNextSteer = 0.0f;
            CRC kNextSound;
            if (ReadFrame(fNextSteer, kNextPos, kNextRot, kNextSound)) {
                const float t = _fStreamTime / _fStreamStep;
                fSteer = t * fNextSteer + (1.0f - t) * fSteer;
                kPos = kPos.GetScale(1.0f - t) + kNextPos.GetScale(t);
                kRot = Interpolate(kRot, kNextRot, t);
                bNext = true;
                _pStream->SeekBit(lNextFrame);
            }
        }
        _vStreamPos = kPos;
        CPhysicalVehicleInput kInput;
        kInput.SetSteer(fSteer);
        _pPhysicalVehicle->SetInput(kInput);

        CHavokBody *pBody = _pPhysicalVehicle->_pBody;
        if ((pBody->getPosition().zero3() - kPos).GetLengthSq() > 25.0f) {
            _pPhysicalVehicle->SetBodyMatrix(ZeroMatrix(kRot, ZeroVector4(kPos, 1.0f)));
            _pPhysicalVehicle->SetLinearVelocity(ZeroVector3());
            _pPhysicalVehicle->SetAngularVelocity(ZeroVector4());
            continue;
        }
        if (bNext) {
            // Until the next call the physics carries it on. The turn goes by one radian per second, however far it is
            // to the next frame: the original loses the speed behind the axis
            ZeroVector4 kTurn(0.0f, 0.0f, 0.0f, 1.0f);
            const ZeroQuaternion kDelta = kNextRot * kRot.GetConjugate();
            if (std::fabs(kDelta.s) < 0.9999f)
                kTurn = ZeroVector4(kDelta.GetAxis(), 0.0f);
            const float fInvStep = _fStreamStep != 0.0f ? 1.0f / _fStreamStep : 0.0f;
            _pPhysicalVehicle->SetLinearVelocity((kNextPos - kPos).GetScale(fInvStep));
            _pPhysicalVehicle->SetAngularVelocity(kTurn);
        }
        pBody->setPositionAndRotation(hkVector4(kPos), hkQuaternion(kRot.x, kRot.y, kRot.z, kRot.s));
    }

    // Where it will be, for whoever has to get out of the way: every 20 frames
    const uint32_t lOffset = _pStream->TellBit();
    const CPhysicalVehicleInput kPrevInput = _prevInput;
    const ZeroVector3 kPrevPos = _prevPos;
    const ZeroQuaternion kPrevRot = _prevRot;
    _FuturePositionNodeList.SetCount(9, true);
    _FutureMarkerCount = 0;
    float fSteer;
    ZeroVector3 kPos;
    ZeroQuaternion kRot;
    CRC kSound;
    for (int iFrame = 20; _FutureMarkerCount < 9 && iFrame == 20;) {
        for (iFrame = 0; iFrame < 20 && ReadFrame(fSteer, kPos, kRot, kSound);)
            iFrame++;
        if (iFrame)
            _FuturePositionNodeList[_FutureMarkerCount++] = kPos;
    }
    _pStream->SeekBit(lOffset);
    _prevInput = kPrevInput;
    _prevPos = kPrevPos;
    _prevRot = kPrevRot;
}

int CPhysicalVehicleStreamPlayer::GetAvoidancePoints(ZeroVector3 *paPoints, int maxPoints) {
    int i = 0;
    for (; i < static_cast<int>(_FutureMarkerCount) && i < maxPoints; i++)
        paPoints[i] = _FuturePositionNodeList[i];
    return i;
}

void CPhysicalVehicleStreamPlayer::DebugRender(ZeroCamera *pCamera) {
    const CHavokBody *pBody = _pPhysicalVehicle->GetBody();
    const ZeroVector3 myPos = pBody->getPosition().zero3();
    Debug::Sphere(_vStreamPos, 1.0f, ZeroColor::WHITE, true);
    Debug::Line(myPos, myPos + pBody->getLinearVelocity().zero3(), ZeroColor::GREEN, true);
    Debug::Line(myPos, myPos + _vMyLinImpulse, ZeroColor::RED, true);
}

TVehicleStreamVersion CPhysicalVehicleStreamPlayer::GetVersion() const {
    return _eStreamVersion;  // inlined
}

void CPhysicalVehicleStreamPlayer::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CPhysicalVehicleStreamController::LoadSave(pStream, pass);
}

void CPhysicalVehicleStreamPlayer::SaveControllerInitData(CBitStream *pStream) {
    CPhysicalVehicleController::SaveControllerInitData(pStream);
    pStream->WriteString(_szStreamName);
}

void CPhysicalVehicleStreamPlayer::SetStreamName(char *pszName) {
    std::strncpy(_szStreamName, pszName, sizeof(_szStreamName) - 1);  // inlined
}

char *CPhysicalVehicleStreamPlayer::GetStreamName() {
    return _szStreamName;  // inlined
}

}  // namespace fswth
