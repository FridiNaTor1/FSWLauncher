#include "fswth/managers/CScoreManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CBaseObject.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CBaseObject::CBaseObject() {
    _bActive = true;
    _iID = 0;
    _objectType = BASE;
    _bCreatedDuringPakLoad = false;
}

CBaseObject::CBaseObject(int iID) {
    _bActive = true;
    _iID = iID;
    _objectType = BASE;
    _bCreatedDuringPakLoad = false;
}

void CBaseObject::ClearData() {
    _cName = 0;
    _bActive = true;
}

CRC CBaseObject::GetName() {
    return _cName;
}

int CBaseObject::GetID() {
    return _iID;
}

void CBaseObject::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteCRC(_cName);
        pStream->WriteBits(_iID, 32);
        pStream->WriteBits(_objectType, 32);
        pStream->WriteBit(_bActive);
        pStream->WriteBit(_bCreatedDuringPakLoad);
    } else if (pass == LSP_TYPE_LOAD) {
        _cName = pStream->ReadCRC();
        _iID = pStream->ReadBits(32);
        _objectType = static_cast<TObjectType>(pStream->ReadBits(32));
        _bActive = pStream->ReadBit();
        _bCreatedDuringPakLoad = pStream->ReadBit();
    }
}

CBaseObject::~CBaseObject() {}

void CBaseObject::Update(float fElapsedTime) {}

bool CBaseObject::IsActive() {
    return _bActive;  // inlined
}

void CBaseObject::SetName(CRC value) {
    _cName = value;  // inlined
}

CBaseObject::TObjectType CBaseObject::GetType() {
    return _objectType;  // inlined
}

void CBaseObject::UseObject(CCore *pUser) {}

bool CBaseObject::CanUseObject(CCore *pUser) {
    return true;
}

void CBaseObject::SetCreatedDuringPakLoad(bool value) {
    _bCreatedDuringPakLoad = value;  // inlined
}

bool CBaseObject::GetCreatedDuringPakLoad() {
    return _bCreatedDuringPakLoad;  // inlined
}

void CBaseObject::Activate() {
    _bActive = true;
}

void CBaseObject::Deactivate() {
    _bActive = false;
}

CRC CBaseObject::GetDescriptionKey() {
    return CRC("GameObject.Unknown");
}

}  // namespace fswth
