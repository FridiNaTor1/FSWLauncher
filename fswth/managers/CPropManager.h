#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/runtime/beside.h"

namespace fswth {

enum DAMAGE : int {
    DAMAGE_DEFAULT, DAMAGE_NORMAL, DAMAGE_ARMORED, DAMAGE_SCRIPT = 4, DAMAGE_MASK = 7,
};

struct StaticPropDescriptor {
    ZeroObject *prop;
    CRC name;
    CRC mesh;
    CRC subtype;
    CRC parameter;
    int cell;
    float health;
    float maxHealth;
    float lodDistance;
    bool degradable;
    bool ownGroup;
    bool pinned;
    bool killCover;
    unsigned char dmgFlags;
    unsigned char gfxFlags;
};

class CPropDamage {
public:
    CPropDamage(const CPropDamage &);
    CPropDamage(CGameObject *, const DAMAGE, const int, const ZeroVector3 &, const DAMAGE_SCORE_TYPE, CCore *);
    ~CPropDamage();
    CPropDamage &operator=(const CPropDamage &) = delete;

    CGameObject *_pObject;
    DAMAGE _eDamage;
    int _lDamage;
    ZeroVector3 _kPosition;
    DAMAGE_SCORE_TYPE _eDamageScoreType;
    CCore *_pSourceCore;
};

class CDegradable {
public:
    CDegradable(CGameObject *pObject);
    CDegradable(const CDegradable &kDegradable);
    ~CDegradable();
    CDegradable &operator=(const CDegradable &) = delete;

    CGameObject *_pObject;
    ZeroVector3 _kOffset;
    ZeroVector4 _kSize;
};

class CPropManager {
public:
    CPropManager(const CPropManager &) = delete;
    CPropManager();
    ~CPropManager();
    static CPropManager &Get();
    void Update(float fDelta);
    // Hundreds of parts of props move for the eye alone. With picture::Options::beside Update leaves their matrices to another
    // core, which works on them between these two
    void StartPoses();
    void EndPoses();
    void Setup();
    void SetupStaticProps(StaticPropDescriptor *paDescriptors, int nDescriptors, CRC);
    void Cleanup();
    void PreRender();
    CProp *FindProp(CRC) const;
    CGameObject *FindStaticProp(CRC) const;
    CAnimProp *FindAnimProp(CRC) const;
    CVehicle *FindVehicle(CRC) const;
    const ZeroTree<CProp *,CRC> &GetPropTree() const;
    const ZeroTree<CGameObject *,CRC> &GetStaticPropTree() const;
    const ZeroTree<CAnimProp *,CRC> &GetAnimPropTree() const;
    const ZeroTree<CDegradable,CRC> &GetDegradableTree() const;
    const ZeroTree<CVehicle *,CRC> &GetVehicleTree() const;
    void AddProp(CProp *pProp, bool bUpdate, bool bPreRender);
    void AddStaticProp(CGameObject *pProp);
    void AddAnimProp(CAnimProp *pProp);
    void AddDegradable(CGameObject *pDegradable);
    void AddVehicle(CVehicle *pVehicle);
    void AddHuman(CHuman *pHuman);
    void RemoveHuman(CHuman *pHuman);
    void MakePropUpdate(CProp *pProp);
    bool QueuePropDamage(CGameObject *pObject, const DAMAGE, const int, const ZeroVector3 &,
            const DAMAGE_SCORE_TYPE, CCore *);
    float GetHealthModifier(CRC) const;
    ZeroObject *GetGrenadeMaster(GRENADE_TYPE GrenadeType);
    bool LoadHealthModifiers();
    CPropManager &operator=(const CPropManager &) = delete;

    ZeroTree<CProp *,CRC> _kProps;
    ZeroTree<CGameObject *,CRC> _kStaticProps;
    ZeroTree<CAnimProp *,CRC> _kAnimProps;
    ZeroTree<CDegradable,CRC> _kDegradables;
    ZeroTree<CVehicle *,CRC> _kVehicles;
    ZeroTree<CProp *,CRC> _kUpdateProps;
    ZeroTree<CProp *,CRC> _kPreRenderProps;
    ZeroTree<CHuman *,CRC> _kPreRenderHumans;
    ZeroTree<float,CRC> _kHealthTree;
    ZeroObject *_pGrenadeMasterFrag;
    ZeroObject *_pGrenadeMasterSmoke;
    ZeroList<CPropDamage> _kPropDamage;
    std::vector<CAnimProp *> _Posed;
    Beside _PosesBeside;
};

}  // namespace fswth
