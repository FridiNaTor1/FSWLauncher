#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/UIMesh.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/main/Messages.h"
#include "fswth/objects/props/CWeapon.h"

namespace fswth {

enum AMMO_TYPE : int {
    AMMO_NONE = -1, AMMO_M4, AMMO_AK47, AMMO_M24, AMMO_HKPSG1, AMMO_FRAGGRENADE, AMMO_SMOKEGRENADE, AMMO_M203,
    AMMO_RPG7, AMMO_RPG27, AMMO_M82, AMMO_M1014, AMMO_SMAW, AMMO_MINI50, AMMO_SA7, AMMO_MOUNTED_BULLETS,
    AMMO_MOUNTED_ROCKETS, AMMO_BRADLEY_SHELLS, AMMO_BMP_SHELLS, AMMO_COUNT,
};

class CCASEVAC {
public:
    enum AmmoSourceType : int {
        AST_NONE, AST_CHARACTER, AST_HMMV, AST_M923, AST_CACHE, AST_SUPPLY,
    };

    CCASEVAC(const CCASEVAC &) = delete;
    CCASEVAC();
    ~CCASEVAC();
    void Reset();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    int GetID();
    void SetFaction(const CRC &);
    const CRC &GetFaction();
    void SetPosition(CProp *pPositionProp);
    void SetPosition(CCore *pPositionCharacter);
    void SetPosition(const ZeroVector3 &pos);
    const ZeroVector3 &GetPosition();
    void SetRadius(float);
    float GetRadius();
    bool IsEnabled();
    void Enable(bool bEnable);
    bool TakesCasualties();
    void SetMedic(CCore *);
    bool HasMedic();
    CCore *GetMedic();
    CAISoldier *GetMedicAI();
    void SetCasaultyDest(CProp *);
    void SetCasaultyDest(const ZeroVector3 &);
    const ZeroVector3 &GetCasaultyDest();
    CProp *GetCasaultyDestProp();
    bool IsCasualtyDestHMMV();
    bool IsCasualtyDestM923();
    bool IsCasualtyDestBus();
    void SetDroppingCasuality(bool);
    bool IsDroppingCasuality();
    void SetSpawnLocation(CProp *);
    void SetSpawnLocation(const ZeroVector3 &);
    bool HasSpawnLocation();
    const ZeroVector3 &GetSpawnLocation();
    CProp *GetSpawnLocationProp();
    bool IsSpawnLocationM923();
    void SetAlphaCinema(CRC);
    void SetBravoCinema(CRC);
    CRC GetAlphaCinema();
    CRC GetBravoCinema();
    void AddInjured(CCore *injured);
    void RemInjured(CCore *injured);
    CCore *GetFirstInjured();
    CCore *GetNearestInjured(const ZeroVector3 &pos);
    bool FindInjured(CCore *injured);
    void SetAutoHeal(bool bAutoHeal);
    bool ShouldAutoHeal();
    bool IsMedicActive();
    void SetMedicActive(bool medicactive);
    void SetInUseTrigger(CRC);
    bool HasAmmoSource();
    void SetAmmoSource(CCore *pAmmoCharacter);
    void SetAmmoSource(CProp *pAmmoProp);
    CProp *GetAmmoProp();
    CCore *GetAmmoCharacter();
    CAISoldier *GetAmmoCharacterAI();
    CCASEVAC::AmmoSourceType GetAmmoSourceType();
    void SetAutoRefill(bool);
    bool ShouldAutoRefill();
    void SetInventory(const CInventory *pInventory);
    CInventory &GetInventory();
    bool IsGettingAmmo();
    void SetGettingAmmo(bool gettingammo);
    bool CanRefillInventory(CInventory *pInventory);
    bool CanRefillInventory(CInventory *pInventory, AMMO_TYPE type);
    bool CanRefillTeam(CAITeam *pTeam);
    int GetRefillQuantity(CInventory *pInventory, AMMO_TYPE type);
    void RefillInventory(CInventory *pInventory);
    void RefillInventory(CInventory *pInventory, AMMO_TYPE type);
    void RefillInventory(CInventory *pInventory, AMMO_TYPE type, int Quantity);
    void RefillTeam(CAITeam *pTeam);
    bool CanHeal(CAITeam *pTeam);
    void AddRef();
    int GetRef();
    void RemRef();
    bool IsInUse();
    void PutDecal();
    void PutAmmoBody();
    void RemoveAmmoBody();
    CCASEVAC &operator=(const CCASEVAC &other);

    unsigned int _RefCount;
    int _id;
    CRC _Faction;
    ZeroVector3 _Position;
    CCore *_pPositionCharacter;
    CProp *_pPositionProp;
    float _fRadius;
    bool _bEnabled;
    float _effectTime;
    uint32_t _DecalID;
    CCore *_pMedic;
    bool _bMedicActive;
    ZeroVector3 _CasualtyDest;
    CProp *_pCasualtyDest;
    bool _bDroppingCasuality;
    bool _bSpawnLocation;
    ZeroVector3 _SpawnLocation;
    CProp *_pSpawnLocation;
    CRC _AlphaCinema;
    CRC _BravoCinema;
    bool _bAutoHeal;
    ZeroList<CCore *> _InjuredList;
    CProp *_pAmmoProp;
    CHavokBody *_pAmmoPropRB;
    CCore *_pAmmoCharacter;
    CInventory _Inventory;
    bool _bAutoRefill;
    bool _bGettingAmmo;
    CRC _InUseTrigger;
};

class CCASEVACManager {
public:
    static CCASEVACManager &Get();
    void Initialize();
    void Reset();
    void Shutdown();
    void Update(float dt);
    void Render();
    void Submit(ZeroCamera *pCam);
    void SetActivateCASEVAC(bool bEnabled);
    bool IsActivateCASEVAC();
    bool IsCASEVACEnabled();
    void SetCASEVACHere(CCASEVACHere *pCASEVACHere);
    bool IsCASEVACHere();
    void CallForMedic(CCore *pDownedSoldier);
    int Register(CCASEVAC *casevac);
    void Unregister(CCASEVAC *casevac);
    void Unregister(int id);
    CCASEVAC *Find(CProp *prop);
    CCASEVAC *Find(EntityID);
    CCASEVAC *Find(CAISoldier *character);
    CCASEVAC *Find(CAITeam *pTeam, const ZeroVector3 &Pos);
    CCASEVAC *Find(const CRC &faction, const ZeroVector3 &Pos);
    CCASEVAC *FindNearest(CAITeam *pTeam, const ZeroVector3 &Pos);
    CCASEVAC *FindNearest(const CRC &faction, const ZeroVector3 &Pos);
    CCASEVAC *GetCasevac(int id);
    ZeroList<CCASEVAC *>::Iterator GetFirst();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    ZeroID GetID();
    ZeroMsgHandlerResult HandleMsg(MAISoldierDied &Msg, const ZeroMsgInfo &Info);
    void AttachCASEVAC(CCASEVAC *casevac);
    void DetachCASEVAC(CCASEVAC *casevac);
    CCASEVACManager();
    ~CCASEVACManager();

    ZeroMsgHandler<CCASEVACManager,MAISoldierDied> _MSoldierDie;
    ZeroList<CCASEVACHere *> _CASEVACHereList;
    bool _bInitialized;
    bool _bActivateCasevac;
    ZeroList<CCASEVAC *> _CASEVACList;
    ZeroObject *_pMeshCASEVAC;
    CUIAnimMesh _CasevacMesh;
    ZeroObject *_pMeshCASEVACAmmo;
    CUIAnimMesh _CasevacAmmoMesh;
    ZeroObject *_pMeshCASEVACHealth;
    CUIAnimMesh _CasevacHealthMesh;
    float _bounce;
    float _effectTime;
    ZeroID _ZID;
    static int _MaxCasevacID;
};

}  // namespace fswth
