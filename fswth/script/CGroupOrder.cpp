#include "fswth/script/CGroupOrder.h"

#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

CGroupOrder::CGroupOrder() {
    ClearData();
}

void CGroupOrder::ClearData() {
    _eMovementSpeed = MOVEMENT_SPRINT;
    _eOrderType = ORDER_HOLD;
    _crcPath = 0;
    _hostileLocator = 0;
    _cTargetSoldier = 0;
    _cWeaponName = 0;
    _cManWeaponTriggerName = 0;
    _cStrategicEncounter = 0;
    _bUseSearchArea = false;
    _bUseEmplacedWeapon = false;
    _cOrderName = 0;
    _cSelfPres = CRC("Normal");
    _cFlee = 0;
    _cAdvance = CRC("Normal");
    _cEngage = CRC("Normal");
    _cSearch = CRC("AimAtLast");
    _cIdle = 0;
    _cIdlePath = 0;
    _bCustomOrder = true;
}

void CGroupOrder::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteVector4(_searchArea.front___);
        pStream->WriteVector4(_searchArea.posit___);
        pStream->WriteVector4(_searchArea.right___);
        pStream->WriteVector4(_searchArea.up___);
        pStream->WriteF32(_searchArea.size.x);
        pStream->WriteF32(_searchArea.size.y);
        pStream->WriteF32(_searchArea.size.z);
        pStream->WriteI32(_eOrderType);
        pStream->WriteI32(_eMovementSpeed);
        pStream->WriteCRC(_cSelfPres);
        pStream->WriteCRC(_cFlee);
        pStream->WriteCRC(_cAdvance);
        pStream->WriteCRC(_cEngage);
        pStream->WriteCRC(_cSearch);
        pStream->WriteCRC(_cIdle);
        pStream->WriteCRC(_cOrderName);
        pStream->WriteCRC(_crcPath);
        pStream->WriteCRC(_hostileLocator);
        pStream->WriteCRC(_cTargetSoldier);
        pStream->WriteCRC(_cWeaponName);
        pStream->WriteCRC(_cManWeaponTriggerName);
        pStream->WriteCRC(_cStrategicEncounter);
        pStream->WriteCRC(_cIdlePath);
        pStream->WriteBit(_bUseSearchArea);
        pStream->WriteBit(_bUseEmplacedWeapon);
        pStream->WriteBit(_bCustomOrder);
    } else if (pass == LSP_TYPE_LOAD) {
        _searchArea.front___ = pStream->ReadVector4();
        _searchArea.posit___ = pStream->ReadVector4();
        _searchArea.right___ = pStream->ReadVector4();
        _searchArea.up___ = pStream->ReadVector4();
        _searchArea.size.x = pStream->ReadF32();
        _searchArea.size.y = pStream->ReadF32();
        _searchArea.size.z = pStream->ReadF32();
        _eOrderType = static_cast<OrderType>(pStream->ReadI32());
        _eMovementSpeed = static_cast<MovementSpeed>(pStream->ReadI32());
        _cSelfPres = pStream->ReadCRC();
        _cFlee = pStream->ReadCRC();
        _cAdvance = pStream->ReadCRC();
        _cEngage = pStream->ReadCRC();
        _cSearch = pStream->ReadCRC();
        _cIdle = pStream->ReadCRC();
        _cOrderName = pStream->ReadCRC();
        _crcPath = pStream->ReadCRC();
        _hostileLocator = pStream->ReadCRC();
        _cTargetSoldier = pStream->ReadCRC();
        _cWeaponName = pStream->ReadCRC();
        _cManWeaponTriggerName = pStream->ReadCRC();
        _cStrategicEncounter = pStream->ReadCRC();
        _cIdlePath = pStream->ReadCRC();
        _bUseSearchArea = pStream->ReadBit();
        _bUseEmplacedWeapon = pStream->ReadBit();
        _bCustomOrder = pStream->ReadBit();
    }
}

}  // namespace fswth
