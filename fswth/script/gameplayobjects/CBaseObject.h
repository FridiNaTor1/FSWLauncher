#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CBaseObject {
public:
    enum TObjectType : int {
        ANY, BASE, SHADOW_SOLDIER, SHADOW_DRONE, SHADOW_COMMANDER, CONTAINER, STORAGE, PHYSICAL, HILL, TIMER,
        SCORE_ZONE, CAP_SPAWN, MAN_TRIG_ACT, EMPLACED_WEAP, FLAG_STAND, FLAG, EXPLOSIVE_TARGET, EXPLOSIVE,
    };

    virtual ~CBaseObject();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    virtual void Update(float fElapsedTime);
    virtual void ClearData();
    virtual void Activate();
    virtual void Deactivate();
    bool IsActive();
    CRC GetName();
    void SetName(CRC);
    int GetID();
    CBaseObject::TObjectType GetType();
    virtual void UseObject(CCore *pUser);
    virtual bool CanUseObject(CCore *pUser);
    virtual CRC GetDescriptionKey();
    void SetCreatedDuringPakLoad(bool);
    bool GetCreatedDuringPakLoad();
    CBaseObject(const CBaseObject &) = default;
    CBaseObject(int iID);
    CBaseObject();
    CBaseObject &operator=(const CBaseObject &) = default;

    CRC _cName;
    int _iID;
    CBaseObject::TObjectType _objectType;
    bool _bActive;
    bool _bCreatedDuringPakLoad;
};

}  // namespace fswth
