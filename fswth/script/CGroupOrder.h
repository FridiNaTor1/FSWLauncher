#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroOBB.h"

namespace fswth {

class CGroupOrder {
public:
    enum OrderType : int {
        ORDER_HOLD, ORDER_FOLLOW, ORDER_HOLD_STEAL, ORDER_DESPAWN, ORDER_STRICT_HOLD, ORDER_MP_FORM_FOLLOW,
        ORDER_MP_CURRENT_HOLD, ORDER_MP_CURRENT_SOLO,
    };
    enum MovementSpeed : int {
        MOVEMENT_SLOWENGAGE, MOVEMENT_SLOWADVANCE, MOVEMENT_SPRINT,
    };

    CGroupOrder(const CGroupOrder &__that) = default;
    CGroupOrder();
    void ClearData();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CGroupOrder &operator=(const CGroupOrder &) = default;

    ZeroOBB _searchArea;
    CGroupOrder::OrderType _eOrderType;
    CGroupOrder::MovementSpeed _eMovementSpeed;
    CRC _cSelfPres;
    CRC _cFlee;
    CRC _cAdvance;
    CRC _cEngage;
    CRC _cSearch;
    CRC _cIdle;
    CRC _cOrderName;
    CRC _crcPath;
    CRC _hostileLocator;
    CRC _cTargetSoldier;
    CRC _cWeaponName;
    CRC _cManWeaponTriggerName;
    CRC _cStrategicEncounter;
    CRC _cIdlePath;
    bool _bUseSearchArea : 1;
    bool _bUseEmplacedWeapon : 1;
    bool _bCustomOrder : 1;
};

}  // namespace fswth
