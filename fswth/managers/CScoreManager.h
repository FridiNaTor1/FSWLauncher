#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

enum TLoadSavePass : int {
    LSP_TYPE_SAVE, LSP_TYPE_LOAD, LSP_LINK_SAVE, LSP_LINK_LOAD, LSP_SAVE, LSP_LOAD,
};
enum DAMAGE_SCORE_TYPE : int {
    DAMAGE_ST_BULLET, DAMAGE_ST_PRECISION, DAMAGE_ST_GRENADE, DAMAGE_ST_RPG, DAMAGE_ST_TANKSHELL, DAMAGE_ST_TANKCRUSH,
    DAMAGE_ST_AIRSTRIKE, DAMAGE_ST_UNKNOWN,
};

struct CFactionScore {
    int totalScore;
    int ScoreArray[26];
    CRC cFaction;
    ZeroWideStrT<64> sFactionName;
};

struct CObjective {
    int points;
    int displaypoints;
    bool bCompleted;
    CRC cName;
    CRC cFaction;
    ZeroWideStrT<64> sName;
};

class CFeatTable {
public:
    class CFeatData {
    public:
        enum TFeatClass : int {
            FC_A, FC_B, FC_C, FC_D, FC_Z,
        };

        CFeatData(const CFeatTable::CFeatData &) = default;
        CFeatData();
        void ClearData();
        CRC GetMedalIcon();
        CFeatData &operator=(const CFeatData &) = default;

        CRC _cDescKey;
        CRC _cIconName;
        CFeatTable::CFeatData::TFeatClass _featClass;
        ZeroColor _iconColor;
    };

    CFeatTable(const CFeatTable &) = default;
    CFeatTable();
    ~CFeatTable() = default;
    bool Initialize();
    CFeatTable::CFeatData &GetFeatData(unsigned char iFeatIndex);
    unsigned char GetFeatIndex(const char *pName);
    void ClearData();
    CFeatTable &operator=(const CFeatTable &) = default;

    CFeatTable::CFeatData _featDataList[32];
};

class CScoreTarget {
public:
    enum TScoreTargetType : int {
        UNKNOWN_TARGET_TYPE, FACTION, PLAYER,
    };
    enum TAmmoType : int {
        UNKNOWN_AMMO_TYPE, FRAG_GRENADE, M203_GRENADE, SMOKE_GRENADE, RPG, TANK_SHELL, BULLET, PRECISION_SHOT,
        NUM_AMMO_TYPES,
    };

    CScoreTarget(const CScoreTarget &) = default;
    CScoreTarget(CRC);
    CScoreTarget();
    virtual ~CScoreTarget() = default;
    int GetID() const;
    CRC GetFaction() const;
    CScoreTarget::TScoreTargetType GetType() const;
    virtual bool operator==(const CNetUserID &otherNetUserID) const;
    virtual bool operator==(const CScoreTarget &pOther) const;
    virtual void IncrementAmmoUsage(CScoreTarget::TAmmoType ammoType, int iAmmoUsed);
    virtual void GetDescriptionText(ZeroStrT<256> &kBufferOut);
    virtual CNetUserID GetNetUserID() const;
    virtual bool IsEquivalentTo(CCore *pCore) const;
    virtual bool IsEquivalentTo(const CScoreTarget *pTarget) const;
    void ClearFeatData();
    void RecordFeat(unsigned char iFeatIndex);
    int GetFeatCount(CFeatTable::CFeatData::TFeatClass featClass);
    int GetFeatCount(unsigned char iFeatIndex);
    int GetTotalFeatCount();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CScoreTarget &operator=(const CScoreTarget &) = default;

    int _iID;
    CScoreTarget::TScoreTargetType _type;
    CRC _cFaction;
    unsigned char _featList[32];
    static int _iObjectCounter;
};

class CScoreManager {
public:
    struct CParData {
        CParData(const CParData &) = default;
        CParData();
        CParData &operator=(const CParData &) = default;

        CRC _cFaction;
        float _fKillMin;
        float _fKillPar;
        float _fKillMax;
        float _fCommandMin;
        float _fCommandPar;
        float _fCommandMax;
        float _fCoverMin;
        float _fCoverPar;
        float _fCoverMax;
        float _fPrecisionMin;
        float _fPrecisionPar;
        float _fPrecisionMax;
        float _fGenevaMin;
        float _fGenevaPar;
        float _fGenevaMax;
        float _fAmmoMin;
        float _fAmmoPar;
        float _fAmmoMax;
    };
    typedef ZeroList<CScoreManager::CParData> CParDataList;

    static CScoreManager &Get();
    static bool Create();
    ZeroList<CScoreAction *> &GetScoreActionList();
    void Cleanup();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void RecordKill(CCore *pShooter, CCore *pKilled, DAMAGE_SCORE_TYPE eDamageScoreType);
    void RecordIncapacitation(CCore *pShooter, CCore *pIncapacitated, DAMAGE_SCORE_TYPE eDamageScoreType);
    void RecordAmmoUsed(CCore *pShooter, CScoreTarget::TAmmoType ammoType, int iAmmoUsed);
    void RecordCASEVAC(CCore *pInjuredSoldier);
    void RecordObjectCaptured(CCore *pCarrier);
    int GetDeaths(const CScoreTarget *pScoreTarget);
    int GetKills(const CScoreTarget *pScoreTarget);
    int GetKills(const CNetUserID &netUserID);
    int GetKills(CRC);
    int GetFriendlyFireByScoreTarget(const CScoreTarget *pScoreTarget);
    int GetCivilianKills(const CScoreTarget *pScoreTarget);
    int GetKillDeathRating(const CScoreTarget *pScoreTarget);
    int GetCaptures(const CScoreTarget *pScoreTarget);
    int GetSpawns(CRC);
    int GetSpawns(const CScoreTarget *pTargetFaction);
    int GetCASEVACs(CRC);
    int GetCASEVACs(const CScoreTarget *pTarget);
    int GetCoreKills(CRC);
    float GetTimeAlive(CRC);
    float GetTimeBusy(CRC);
    float GetAverageTimeWithThreats(CRC);
    float GetAverageTimeToFirstContact(CRC);
    int GetTotalPrecisionAttempts(CRC);
    int GetTotalPrecisionHits(CRC);
    float GetKillPerformance(const CScoreTarget *pTarget);
    float GetCommandPerformance(const CScoreTarget *pTarget);
    float GetCoverPerformance(const CScoreTarget *pTarget);
    float GetPrecisionPerformance(const CScoreTarget *pTarget);
    float GetGenevaPerformance(const CScoreTarget *pTarget);
    float GetAmmoPerformance(const CScoreTarget *pTarget);
    int GetFilteredKillPerformance(const CScoreTarget *pTarget);
    int GetFilteredCommandPerformance(const CScoreTarget *pTarget);
    int GetFilteredCoverPerformance(const CScoreTarget *pTarget);
    int GetFilteredPrecisionPerformance(const CScoreTarget *pTarget);
    int GetFilteredGenevaPerformance(const CScoreTarget *pTarget);
    int GetFilteredAmmoPerformance(const CScoreTarget *pTarget);
    int GetFilteredOverallPerformance(const CScoreTarget *pTarget);
    CScoreTarget *FindPlayerScoreTarget(const CNetUserID &netUserID);
    CRC GetWinningFaction();
    void SetWinningFaction(CRC);
    void AddParData(CScoreManager::CParData &par);
    void RemoveParData(CRC);
    CScoreManager::CParData *GetParData(CRC);
    int FilterScoreThroughPar(float fScore, float fPar, float fMin, float fMax);
    CFeatTable &GetFeatTable();
    const wchar *GetPlayerName(CCore *pCore);
    const wchar *GetFactionName(CRC);
    void AddRibbon(CRC, int);
    int GetRibbonCount();
    CRC GetRibbonDesc(int iIndex);
    CScoreTarget *FindScoreTarget(const CNetUserID &userID);
    CScoreTarget *FindScoreTarget(CCore *pCore);
    CScoreTarget *FindScoreTarget(int iID);
    CScoreAction *FindScoreAction(int iID);
    void UpdateFeatData();
    void InitializeFeats();
    void CleanupFeats();
    void ClearFeatData();
    float GetPercentLevelComplete();
    void Increment(int score_type, CAIActor *pFactionActor, int increment);
    void Increment(int score_type, CRC, int);
    void IncrementPlayer(int score_type, int increment);
    void SetScore(int score_type, CAIActor *pFactionActor, int newVal);
    void SetScore(int score_type, CRC, int);
    void SetPlayerScore(int score_type, int newVal);
    int GetScore(int score_type, CRC);
    void TryNewMax(int score_type, CRC, int);
    void SetObjective(CRC, bool);
    void AddObjective(CRC, int, CRC, bool);
    void AddFaction(CRC);
    void Update(float dt);
    bool ScoreVisible(unsigned int dt, CUIControl *pControl);
    bool WantDisplay();
    void SetWantDisplay(bool bWantDisplay);
    bool GameAborted();
    void SetGameAborted(bool);
    CScoreManager(const CScoreManager &) = default;
    CScoreManager();
    bool LoadWeights(CFactionScore &newFaction);
    void InitStrings();
    void CreateNameArray();
    void ComputeTotals();
    CScoreManager &operator=(const CScoreManager &) = default;

    ZeroList<CFeat *> _featList;
    ZeroList<CScoreTarget *> _scoreTargetList;
    ZeroList<CScoreAction *> _scoreActionList;
    ZeroList<CScoreManager::CParData> _parDataList;
    CFeatTable _featTable;
    CRC _cWinningFaction;
    CRC _cRibbonTable[8];
    float _fGameEndTime;
    CFactionScore _FactionScoreList[8];
    int _numFactions;
    int _PlayerScoreArray[2];
    CObjective _ObjectiveList[10];
    int _numObjectives;
    float _fMissionTime;
    ZeroWideStrT<64> _NameArray[26];
    ZeroWideStrT<64> _PlayerNameArray[2];
    int _DisplayScoreArray[26];
    int _WeightArray[26];
    wchar LetterX[2];
    int Number1;
    bool _bWantDisplay;
    bool _bGameAborted;
    bool _bDebugUsed;  // ours: a debug command has changed the game (runtime/debug_commands.h)
    static CScoreManager *s_pMe;
};

class CST_Player : public CScoreTarget {
public:
    CST_Player(const CST_Player &) = default;
    CST_Player(const CNetUserID &netUserID, CRC);
    CST_Player();
    virtual bool operator==(const CNetUserID &otherNetUserID) const override;
    virtual void IncrementAmmoUsage(CScoreTarget::TAmmoType ammoType, int iAmmoUsed) override;
    virtual void GetDescriptionText(ZeroStrT<256> &kBufferOut) override;
    virtual CNetUserID GetNetUserID() const override;
    virtual bool IsEquivalentTo(CCore *pCore) const override;
    virtual bool IsEquivalentTo(const CScoreTarget *pTarget) const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CST_Player &operator=(const CST_Player &) = default;

    CNetUserID _netUserID;
    int _ammoUsage[8];
};

class CScoreAction {
public:
    enum TScoreActionType : int {
        UNKNOWN_ACTION_TYPE, KILL, INCAPACITATION, AMMO_USED, OBJECT_CAPTURED, CASEVAC,
    };

    CScoreAction(const CScoreAction &) = default;
    CScoreAction(CScoreAction::TScoreActionType actionType, CScoreTarget *pSource, CScoreTarget *pDest);
    CScoreAction();
    virtual ~CScoreAction() = default;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    int GetID();
    CScoreAction::TScoreActionType GetType();
    float GetTime();
    float GetElapsedTime();
    CScoreTarget *GetSource();
    CScoreTarget *GetDestination();
    virtual ZeroVector3 GetStartPos();
    virtual ZeroVector3 GetEndPos();
    virtual CCore::CoreType GetSourceType();
    virtual CCore::CoreType GetDestType();
    virtual CCore *GetSourceCore();
    virtual CCore *GetDestCore();
    virtual int GetAmmoType();
    virtual int GetAmmoUsed();
    virtual DAMAGE_SCORE_TYPE GetDamageScoreType();
    virtual void GetDescriptionText(ZeroStrT<256> &kBufferOut);
    CScoreAction &operator=(const CScoreAction &) = default;

    int _iID;
    CScoreAction::TScoreActionType _type;
    float _fTime;
    CScoreTarget *_pSource;
    CScoreTarget *_pDestination;
    static int _iObjectCounter;
};

class CSA_Physical : public CScoreAction {
public:
    CSA_Physical(const CSA_Physical &) = default;
    CSA_Physical(CScoreAction::TScoreActionType actionType, CScoreTarget *pSource, CScoreTarget *pDest, ZeroVector3,
            ZeroVector3);
    CSA_Physical();
    virtual ZeroVector3 GetStartPos() override;
    virtual ZeroVector3 GetEndPos() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CSA_Physical &operator=(const CSA_Physical &) = default;

    ZeroVector3 _vStartPos;
    ZeroVector3 _vEndPos;
};

class CSA_EntityDamaged : public CSA_Physical {
public:
    CSA_EntityDamaged(const CSA_EntityDamaged &) = default;
    CSA_EntityDamaged(CScoreAction::TScoreActionType actionType, CScoreTarget *pSource, CScoreTarget *pDest,
            ZeroVector3, ZeroVector3, CCore *, CCore *, DAMAGE_SCORE_TYPE);
    CSA_EntityDamaged();
    virtual CCore::CoreType GetSourceType() override;
    virtual CCore::CoreType GetDestType() override;
    virtual CCore *GetSourceCore() override;
    virtual CCore *GetDestCore() override;
    virtual void GetDescriptionText(ZeroStrT<256> &kBufferOut) override;
    virtual DAMAGE_SCORE_TYPE GetDamageScoreType() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CSA_EntityDamaged &operator=(const CSA_EntityDamaged &) = default;

    CCore *_pSourceCore;
    CCore *_pDestCore;
    DAMAGE_SCORE_TYPE _eDamageScoreType;
};

class CLeaderboardFeats {
public:
    CLeaderboardFeats(CScoreTarget *pTarget);
    CLeaderboardFeats();
    ~CLeaderboardFeats();
    int GetLeaderboardEntityCount();
    uint64_t *GetLeaderboardData();
    void LoadLeaderboardData(uint64_t *pDataArray, int iArraySize);
    int GetFeatCount(unsigned char iFeatIndex);
    void ChangeFeatCount(unsigned char iFeatIndex, int iDelta);
    void LoadFeatData(CScoreTarget *pTarget);
    void UpdateLeaderboardData();
    void UpdateFeatData();

    uint64_t *_pLeaderboardDataArray;
    int _featList[32];
};

}  // namespace fswth
