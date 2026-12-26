#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/behaviors/CCivBehavior.h"

namespace fswth {

class CCivIdle : public CCivBehavior {
public:
    enum IDLE_TYPE : int {
        IDLE_MOVE, IDLE_ANIM, IDLE_CELL, IDLE_CONV, IDLE_CINE,
    };
    struct Conversation;
    struct Respawn;
    struct Conversation {
        ZeroList<CCore *> _CoreList;
        ZeroVector3 _vCenter;
        CEventAnimSetPtr _EventAnimSet;
    };
    struct Respawn {
        CCore *_pCore;
        ZeroVector3 _vSpawn;
        bool _bHiding;
    };
    typedef ZeroList<CCivIdle::Conversation *> ConversationList;
    typedef ZeroList<CCivIdle::Respawn *> RespawnList;

    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCivIdle();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual bool Setup() override;
    virtual void OnActivate(bool bActivated) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool OnSpawningDone();
    bool OnWaitForCalm();
    bool OnWaitForRespawn();
    bool OnRespawn();
    bool OnEndRespawning();
    bool OnDespawn();
    virtual CCivIdle *GetCivIdle() override;
    virtual bool HasCustomThreatMask() override;
    virtual int GetCustomThreatMask() override;
    CGroupDefinition *GetGroup();
    CCivIdle::IDLE_TYPE GetRandomIdle();
    bool GetRandomDestination(ZeroVector3 &dest, ZeroVector3 &dir, bool &bRun);
    bool GetHidingPlace(ZeroVector3 &dest, ZeroVector3 &dir, CAISoldier *pSoldier, ZeroList<ZeroVector3> *pTakenList);
    bool GetDespawn(ZeroVector3 &dest, ZeroVector3 &dir);
    bool HaveConversations();
    void AddConversation(CCore *pCore);
    CCivIdle::Conversation *GetConversation(CCore *pCore);
    void RemoveFromConversation(CCore *pCore);
    void SetDespawned(CCore *pCore, ZeroVector3 &vDespawn, bool bHiding);
    CCivIdle::Respawn *FindRespawn(CCore *pCore);

    ZeroList<CCivIdle::Respawn *> _RespawnList;
    ZeroList<CCivIdle::Conversation *> _ConversationList;
    CLocator *_pPointIdle;
    CPath *_pPathIdle;
    CLocator *_pPointHide;
    CPath *_pPathHide;
    CRC _cIdleArea;
    float _fThreatDistance;
    CRC _cIdlePath;
    CRC _cHidePath;
    int _FriendlyTo;
    bool _bHaveConversations;
    bool _bUseCellphones;
    bool _bNoIdleSpeech;
    bool _bIdleCinematic;
    bool _bRespawn;
    CRC _cDeactivateTrigger;
    CRC _cDespawnTrigger;
    float _fRunWalkRatio;
};

}  // namespace fswth
