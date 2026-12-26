#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroUnknown.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Messages.h"

namespace fswth {

class ScriptID {
public:
    ScriptID();
    ZeroID GetZeroID() const;
    operator ZeroID() const;
    operator bool() const;
    bool IsValid() const;
    bool operator==(const ScriptID &) const;
    static void Setup();
    static void Cleanup();
    void Init(CRC, ScriptID);

    int _n;
    static ZeroTree<int,CRC> _NameIdTree;
    static ZeroID _Array[2000];
    static int _nArray;
};

class CScript : public ZeroUnknown, public CLoadSave {
public:
    virtual CLoadSave::TSaveLoadError IsReadyToSave() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CScript();
    virtual ~CScript();
    ScriptID GetID();
    ScriptID GetMe();
    unsigned int GetTime();
    virtual bool IsNPCScript();
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) = 0;
    int GetRandomInteger(int Min, int Max);
    float GetRandomFloat(float Min, float Max);
    static bool IsActive(ScriptID);
    virtual bool IsActive();
    static void SetActive(ScriptID, bool);
    virtual void SetActive(bool Activate);
    virtual void Reset();
    bool WantActivation();
    virtual void SetInitialPosition(ZeroVector3);
    static void SetInitialPosition(ScriptID, ZeroVector3);
    virtual void SetInitialOrientation(ZeroVector3);
    static void SetInitialOrientation(ScriptID, ZeroVector3);
    virtual ZeroVector3 GetPosition();
    static ZeroVector3 GetPosition(ScriptID);
    void EndGame();
    void PlaySound(CRC);
    void PlaySound3D(CRC, const ZeroVector3 &);
    static CSoundController *PlaySoundControlled(CRC);
    void PlayAnimation(const char *pszName);
    void HideAnimation(const char *pszName);
    void HideObject(const char *pszName);
    static void TeamMove(CAITeamHandle, ZeroVector3, bool);
    static void TeamMove(CRC, ZeroVector3, bool);
    static void TeamTeleport(const ZeroVector3 &pos, const ZeroVector3 &dir);
    void CreateExplosion(const ZeroVector3 &kPos, float fRadius);
    void CreateSmoke(const ZeroVector3 &kPos);
    static bool GetRandomPosition(const ZeroVector3 &kCenter, float fMinRadius, float fMaxRadius,
            ZeroVector3 &kOutPos);
    static bool GetClosestSoldier(ZeroVector3, EntityID &, ZeroVector3 &);
    static bool IsWithinRadius(EntityID, ZeroVector3, float);
    static bool IsSquadWithinRadius(ZeroVector3, float, bool);
    static bool FindClosestUS(ZeroVector3, EntityID &, float &);
    static CScript *FindScript(ScriptID);
    static ScriptID FindScript(const CAIActor *pActor);
    static ScriptID FindScript(const char *);
    static bool IsWildcard(CRC);
    static CCore *FindWildcard(CRC);
    virtual CBehavior *GetBehavior();
    virtual CNPCBehavior *GetNPCBehavior();
    virtual CBehaviorVehicle *GetVehicleBehavior();
    virtual void OnCreate();
    virtual void OnActivate(bool Activated);
    virtual void OnPreActivate(bool Activated);
    virtual void OnRender(ZeroCamera *pCamera);
    static ZeroObject *GetSoldierNode(EntityID);
    static CScript *CreateScript(CRC, CRC, CAIActor *, bool);
    virtual void InitInstance(const CScriptDescriptor *pDesc);
    ZeroMsgHandlerResult HandleMsg(MGetScript &, const ZeroMsgInfo &);
    static char *GetString(char *&buf);
    static int GetInt(char *&buf);
    static float GetFloat(char *&buf);
    static CRC GetCRC(char *&buf);
    static void SkipBlanks(char *&buf);
    static void ParseTriggerItem(char *&buf, ZeroList<CRC> &triggerList, ZeroList<char> &boolList);
    static void ParseListItem(char *&buf, ZeroList<CRC> &triggerList);
    virtual void PostParse();
    void ParseString(char *buf);
    virtual void ParseLine(const char *token, char *buf);
    virtual void InitBehavior(CRC, bool);
    CTrigger SetupTriggerFromParsed(const ZeroList<CRC> &triggerList, const ZeroList<char> &boolList,
            bool *bHasTriggers);
    void InitData();

    ZeroMsgHandler<CScript,MGetScript> _MGetScript;
    ScriptID _ID;
    bool _ActivateOnStartup;
    bool _IsActive;
};

class CBehaviorFactory {
public:
    CBehaviorFactory(const CBehaviorFactory &) = default;
    CBehaviorFactory(const char *name);
    virtual CScript *CreateObject(CRC, bool) = 0;
    static CScript *CreateScript(char *buf, int len);
    CBehaviorFactory &operator=(const CBehaviorFactory &) = default;

    CRC _FactoryID;
    CBehaviorFactory *_Next;
    static CBehaviorFactory *_List;
};

template <typename C>
class CBehaviorFactoryT : public CBehaviorFactory {
public:
    using CBehaviorFactory::CBehaviorFactory;
    CScript *CreateObject(CRC name, bool active) override {
        C *pScript = new C;
        pScript->InitBehavior(name, active);
        return pScript;
    }
};

}  // namespace fswth
