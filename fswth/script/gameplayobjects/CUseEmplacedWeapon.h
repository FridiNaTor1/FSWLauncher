#pragma once
#include "fswth/fwd.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CUseEmplacedWeapon : public CPhysicalObject {
public:
    virtual ~CUseEmplacedWeapon();
    virtual CRC GetDescriptionKey() override;
    virtual void ClearData() override;
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void SetPosition(const ZeroVector3 &vPosition) override;
    virtual void UseObject(CCore *pUser) override;
    virtual bool CanUseObject(CCore *pUser) override;
    void SetEmplacedWeapon(CProp *pProp);
    CUseEmplacedWeapon(const CUseEmplacedWeapon &) = default;
    CUseEmplacedWeapon(int iID);
    CUseEmplacedWeapon();
    CUseEmplacedWeapon &operator=(const CUseEmplacedWeapon &) = default;

    CProp *_pEmplacedWeapon;
};

}  // namespace fswth
