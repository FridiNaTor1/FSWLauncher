#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/spawning/cores/CHumanCore.h"

namespace fswth {

struct CInventoryData {
    CRC _cPriWeapon;
    int _iPriAmmo;
    CRC _cSecWeapon;
    int _iSecAmmo;
    int _iFragGrenades;
    int _iSmokeGrenades;
    int _iMaxGrenades;
};

class CSoldierCore : public CHumanCore {
public:
    CSoldierCore(const CSoldierCore &) = default;
    CSoldierCore();
    virtual ~CSoldierCore();
    virtual bool HasGroupAI() override;
    virtual void ClearData() override;
    virtual void UpdateData() override;
    virtual CAIActor *CreateEntity() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void GiveOrder(const CGroupOrder &order) override;
    void InitializeData(WLDSoldier *pWLDSoldier);
    int GetFireteamRole();
    CInventoryData GetInventoryData();
    void SetInventoryData(const CInventoryData &inventoryData);
    virtual void ReplacementCoreCopy(CCore *pCore) override;
    int GetFireTeam();
    const CRC &GetImageName();
    CSoldierCore &operator=(const CSoldierCore &) = default;

    int _iFlags;
    int _iRole;
    CRC _cPriWeapon;
    int _iPriAmmo;
    CRC _cSecWeapon;
    int _iSecAmmo;
    int _iFragGrenades;
    int _iSmokeGrenades;
    int _iMaxGrenades;
    CRC _cImageName;
    bool _bIsReplacement;
};

}  // namespace fswth
