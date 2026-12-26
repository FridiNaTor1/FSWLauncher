#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/loadsave/CLoadSave.h"

namespace fswth {

class CGameObject : public ZeroObject, public CLoadSave {
public:
    virtual bool IsTypeID(CRC) const override;
    virtual CRC GetTypeID() const override;
    static CRC GetRttiTypeID();
    CGameObject(CGameObject &Original);
    CGameObject(CLoadData *data);
    CGameObject(const ZeroObjectData &data);
    CGameObject();
    virtual bool ApplyDamage(const DAMAGE, const int, const ZeroVector3 &, const DAMAGE_SCORE_TYPE, CCore *);
    virtual bool ApplyDamage(const DAMAGE, const int, const DAMAGE_SCORE_TYPE, CCore *);
    virtual void RecordKillByDamage(CCore *pSourceCore, DAMAGE_SCORE_TYPE eDamageScoreType);
    virtual void SetupBreakable(int lCurrentHealth, int lMaxHealth, DAMAGE eDamage);
    bool IsPinned() const;
    CHavokBody *GetRigidBody() const;
    void SetRigidBody(CHavokBody *pBody);
    static void RemoveRigidBodies(ZeroObject *pObject, bool bRecursive);
    CRC GetMshID() const;
    bool IsDegradable() const;
    bool IsDamaged() const;
    bool IsDestroyed() const;
    int GetAbsoluteHealth() const;
    int GetRelativeHealth() const;
    int GetMaxHealth() const;
    bool HasWeakCell() const;
    void SetDegradable(bool bDegradable);
    void SetWeakCell(bool);
    void SetCurrentHealth(const int lCurrentHealth, bool bRecursive);
    virtual const char *GetDebugName() const override;
    void Load(CBitStream *pStream);
    void Save(CBitStream *pStream, bool bForce);
    bool NeedsToSave() const;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CLoadSave::TSaveLoadError IsReadyToSave() override;
    virtual ~CGameObject();
    virtual void RenderSetup(ZeroRenderItem &item) override;
    virtual ZeroUnknown *CreateClone() override;
    void SetMshID(CRC);
    virtual bool Kill();
    void Reset();
    void SetupExplodedNode();
    void UpdateExplodedNode();
    void UpdateDamageNodes();
    void UpdateHavokNode();
    void ShowExplodedNode(ZeroObject *pExploded);  // the port's: one part of Setup- and UpdateExplodedNode
    void SetDamageMask(int eDamage) { _eDamage = static_cast<short>(eDamage); }
    void ActivateHavok(ZeroObject *pObject);
    void ReparentHavok(ZeroObject *pOldParent, ZeroObject *pNewParent);
    CGameObject &operator=(const CGameObject &) = default;

    short _lCurrentHealth;
    short _lMaxHealth;
    short _lOriginalHealth;
    short _eDamage : 3;
    short _bKilled : 1;
    short _bWeakCell : 1;
    CRC _crcMesh;
    CHavokBody *_pRigidBody;
    static const ZeroRttiInfo rtti;
};

}  // namespace fswth
