#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/script/CScript.h"

namespace fswth {

class CExpression : public CLoadSave {
public:
    CExpression(const CExpression &) = default;
    CExpression(bool bTriggerExpression);
    virtual ~CExpression();
    virtual bool Evaluate();
    virtual bool Update(float fDelta);
    virtual void Reset();
    int GetActiveRef() const;
    virtual int GetLowestActiveRef() const;
    virtual int GetHighestActiveRef() const;
    virtual int GetPassiveRef() const;
    virtual void AddActiveRef();
    virtual void RemActiveRef();
    virtual int AddPassiveRef();
    virtual int RemPassiveRef();
    virtual void Replace(CExpression *pOld, CExpression *pNew);
    virtual bool Find(CExpression *pExpression) const;
    void Set(bool bFlagged);
    virtual void Enable(bool bEnable);
    void SetSticky(bool);
    void SetUpdated(bool);
    virtual bool IsEnabled() const;
    virtual bool IsFlaged() const;
    bool IsUpdated() const;
    bool IsSticky() const;
    bool PendingRemove() const;
    void PendingRemove(bool);
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CRC GetTypeID() const = 0;
    virtual EntityID GetEntity() const;
    virtual const ZeroList<EntityID> &GetEntityList() const;
    virtual CCore *GetCore() const;
    virtual const ZeroList<CCore *> &GetCoreList() const;
    virtual int GetInteger() const;
    virtual float GetFloat() const;
    virtual ZeroVector3 GetVector() const;
    virtual ZeroVector3 GetPosition() const;
    virtual uint32_t HashState() const;
    virtual void Clear() = 0;
    CExpression &operator=(const CExpression &) = default;
    // What Evaluate() and IsEnabled() come to hangs on nothing but the flags of the triggers. When one of them changes, the actions
    // in whose conditions it stands look at them again (CScriptManager::ProcessActions); all others still know what theirs came
    // to. What a combined one writes into its own flag while it is evaluated is a result, no change
    void Changed();
    static uint32_t GetVersion() { return s_nVersion; }  // how many changes there were
    // False: messages alone change its flag, and its Update leaves everything as it is. A step passes over it then
    virtual bool HasUpdate() const { return true; }
    // For each place that it has in the action's condition, like AddActiveRef
    virtual void AddWaiting(CScriptAction *pAction);
    virtual void RemWaiting(CScriptAction *pAction);
    const std::vector<CScriptAction *> &GetWaiting() const { return _Waiting; }

    // The whole of the scripts is hashed at once, and most conditions stand in many others: as long as one of these lives nothing
    // changes, and each combined one is worked out only once
    class HashPass {
    public:
        HashPass() { s_nHashPass = ++s_nHashPasses; }
        ~HashPass() { s_nHashPass = 0; }
    };

    int _lPassiveRefCount : 12;
    int _lActiveRefCount : 14;
    unsigned int _bFlagged : 1;
    unsigned int _bSticky : 1;
    unsigned int _bEnabled : 1;
    unsigned int _bUpdated : 1;
    unsigned int _bTrigger : 1;
    unsigned int _bPendingRemove : 1;

protected:
    // The hash of a combined one, for the pass that it was worked out in
    class KeptHash {
    public:
        template <class Work>
        uint32_t Get(const Work &work) const {
            if (s_nHashPass && _nPass == s_nHashPass)
                return _nHash;
            _nHash = work();
            _nPass = s_nHashPass;
            return _nHash;
        }

    private:
        mutable uint32_t _nPass = 0, _nHash = 0;
    };

private:
    friend class CScriptManager;
    bool WantsVisit() const { return _lActiveRefCount && (!_bUpdated || HasUpdate()); }

    std::vector<CScriptAction *> _Waiting;
    short _nPlace = -1;  // in the manager's list of triggers; -1: not there
    static inline uint32_t s_nVersion = 1;
    static inline uint32_t s_nHashPasses = 0, s_nHashPass = 0;  // (0: none)
};

class CTriggerExpression : public CExpression {
public:
    CTriggerExpression(const CTriggerExpression &) = default;
    CTriggerExpression(bool bTriggerExpression);
    CTriggerExpression &operator=(const CTriggerExpression &) = default;
};

class EntityID : public ScriptID {
public:
    EntityID() = default;
    EntityID(const ScriptID &id) : ScriptID(id) {}
    uint32_t HashState() const;
    int n();
};

class CMsgExpression : public CTriggerExpression {
public:
    CMsgExpression(const CMsgExpression &) = default;
    CMsgExpression(bool bTriggerExpression);
    virtual ~CMsgExpression();
    virtual void Enable(bool bEnable) override;
    virtual void ClearMessage(MActionsKilled *) = 0;
    virtual void HandleMessage(MSetManualTrigger &kMsg);
    virtual void HandleMessage(MAISoldierInjured &kMsg);
    virtual void HandleMessage(MPickedUpMessage &kMsg);
    virtual void HandleMessage(MAICASEVAC &kMsg);
    virtual void HandleMessage(MAIGrenadeThrown &kMsg);
    virtual void HandleMessage(MAIFireSectorSet &kMsg);
    virtual void HandleMessage(MAIMoveActionDone &kMsg);
    CMsgExpression &operator=(const CMsgExpression &) = default;
};

class CExpAnd : public CExpression {
public:
    CExpAnd(const CExpAnd &) = default;
    CExpAnd(CExpression *pLeft, CExpression *pRight);
    CExpAnd();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    virtual ~CExpAnd();
    virtual bool Evaluate() override;
    virtual void AddActiveRef() override;
    virtual void RemActiveRef() override;
    virtual void AddWaiting(CScriptAction *pAction) override;
    virtual void RemWaiting(CScriptAction *pAction) override;
    virtual bool Find(CExpression *pExpression) const override;
    virtual void Replace(CExpression *pOld, CExpression *pNew) override;
    virtual int GetLowestActiveRef() const override;
    virtual int GetHighestActiveRef() const override;
    virtual void Enable(bool bEnable) override;
    virtual bool IsEnabled();
    virtual EntityID GetEntity() const override;
    virtual uint32_t HashState() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CExpAnd &operator=(const CExpAnd &) = default;

    CExpression *_pLeft;
    CExpression *_pRight;
    KeptHash _Hash;
    static const CRC _crcTrigger;
};

class CExpOr : public CExpression {
public:
    CExpOr(const CExpOr &) = default;
    CExpOr(CExpression *pLeft, CExpression *pRight);
    CExpOr();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    virtual ~CExpOr();
    virtual bool Evaluate() override;
    virtual void AddActiveRef() override;
    virtual void RemActiveRef() override;
    virtual void AddWaiting(CScriptAction *pAction) override;
    virtual void RemWaiting(CScriptAction *pAction) override;
    virtual bool Find(CExpression *pExpression) const override;
    virtual void Replace(CExpression *pOld, CExpression *pNew) override;
    virtual int GetLowestActiveRef() const override;
    virtual int GetHighestActiveRef() const override;
    virtual void Enable(bool bEnable) override;
    virtual bool IsEnabled();
    virtual EntityID GetEntity() const override;
    virtual uint32_t HashState() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CExpOr &operator=(const CExpOr &) = default;

    CExpression *_pLeft;
    CExpression *_pRight;
    KeptHash _Hash;
    static const CRC _crcTrigger;
};

class CExpNot : public CExpression {
public:
    CExpNot(const CExpNot &) = default;
    CExpNot(CExpression *pArg);
    CExpNot();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    virtual ~CExpNot();
    virtual bool Evaluate() override;
    virtual void AddActiveRef() override;
    virtual void RemActiveRef() override;
    virtual void AddWaiting(CScriptAction *pAction) override;
    virtual void RemWaiting(CScriptAction *pAction) override;
    virtual bool Find(CExpression *pExpression) const override;
    virtual void Replace(CExpression *pOld, CExpression *pNew) override;
    virtual int GetLowestActiveRef() const override;
    virtual int GetHighestActiveRef() const override;
    virtual void Enable(bool bEnable) override;
    virtual bool IsEnabled();
    virtual EntityID GetEntity() const override;
    virtual uint32_t HashState() const override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    CExpNot &operator=(const CExpNot &) = default;

    CExpression *_pArg;
    KeptHash _Hash;
    static const CRC _crcTrigger;
};

class CCondition {
public:
    CCondition(const CTrigger &);
    CCondition(const CCondition &);
    CCondition(CExpression *);
    CCondition();
    ~CCondition();
    bool IsEnabled() const;
    bool Evaluate();
    bool Find(CExpression *) const;
    CExpression *GetExpression() const;
    CCondition operator&&(const CTrigger &b);
    CCondition operator&&(const CCondition &b);
    CCondition operator||(const CTrigger &b);
    CCondition operator||(const CCondition &b);
    CCondition operator!();
    uint32_t HashState() const;
    CCondition &operator=(const CCondition &);

    CExpression *_pExp;
};

class CTrigger : public CLoadSave {
public:
    virtual const char *GetDebugName() const override;
    CTrigger(const CTrigger &kTrigger);
    CTrigger(CExpression *pExp);
    CTrigger();
    virtual ~CTrigger();
    bool Evaluate();
    CExpression *GetExpression() const;
    EntityID GetEntity() const;
    const ZeroList<EntityID> &GetEntityList() const;
    CCore *GetCore() const;
    const ZeroList<CCore *> &GetCoreList() const;
    int GetInteger() const;
    float GetFloat() const;
    ZeroVector3 GetVector() const;
    ZeroVector3 GetPosition() const;
    void Set(bool);
    void Enable(bool);
    void Reset();
    bool IsCreated() const;
    bool IsEnabled() const;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    operator bool();
    CCondition operator&&(const CTrigger &kCondition);
    CCondition operator&&(const CCondition &kCondition);
    CCondition operator||(const CTrigger &kCondition);
    CCondition operator||(const CCondition &kCondition);
    CCondition operator!();
    uint32_t HashState() const;
    CTrigger &operator=(const CTrigger &);

    CExpression *_pExp;
};

}  // namespace fswth
