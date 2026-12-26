#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_misc/HUDSoldierIcons.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum THUDActorType : int {
    HUD_ENEMY_TYPE_UNKNOWN, HUD_ENEMY_TYPE_HUMAN_ARMED, HUD_ENEMY_TYPE_HUMAN_RPG, HUD_ENEMY_TYPE_WEAPON_STATIONARY,
    HUD_ENEMY_TYPE_WEAPON_MOBILE,
};

class CHUDActorData {
public:
    enum : int {
        ARRAY_SIZE = 14,
    };
    enum TUnderFireLevel : int {
        UNDER_FIRE_LEVEL_NONE, UNDER_FIRE_LEVEL_MINIMAL, UNDER_FIRE_LEVEL_HEAVY, UNDER_FIRE_LEVEL_SUPPRESS,
    };
    struct CTeamInfo {
        CTeamInfo();
        ~CTeamInfo();

        ZeroVector3 _LastKnownPos;
        bool _bKnown;
        float _TimeSinceLastVisible;
        TCoverage _Coverage;
    };

    CHUDActorData();
    ~CHUDActorData();
    void Setup();
    void Clear();
    void SetUnderFireLevel(CHUDActorData::TUnderFireLevel);
    CHUDActorData::TUnderFireLevel GetUnderFireLevel() const;
    bool IsDead() const;
    float GetDeadCDTimer() const;
    static int GetIndexFromCRC(CRC);
    void SetKnown(int, bool);
    void ClearKnown(int);
    void ClearKnownAllTeams();
    bool IsKnown(int) const;
    int GetBestKnownTeam() const;
    void SetLastKnownPos(int, const ZeroVector3 &);
    const ZeroVector3 &GetLastKnownPos(int) const;
    void SetTimeSinceLastVisible(int, float);
    float GetTimeSinceLastVisible(int) const;
    void SetCoverage(int, TCoverage);
    TCoverage GetCoverage(int) const;
    void GetGPSInfo(bool &, bool &, ZeroVector3 &, float &) const;
    THUDActorType GetType() const;
    CAIActor *GetAIActor() const;
    void SetNext(CHUDActorData *);
    void SetPrev(CHUDActorData *);
    CHUDActorData *GetNext();
    CHUDActorData *GetPrev();
    CHUDActorData *GetNextHostile();
    CHUDActorData *GetPrevHostile();
    CHUDActorData *GetNextFriendly();
    CHUDActorData *GetPrevFriendly();

    CHUDActorData::TUnderFireLevel _UnderFireLevel;
    bool _bDead;
    float _DeadCDTimer;
    CHUDActorData::CTeamInfo _TeamInfo[14];
    THUDActorType _Type;
    CCore *_pCore;
    HUDSoldierIcons _HUDIcons;
    CHUDActorData *_pNext;
    CHUDActorData *_pPrev;
};

struct CHUDActorReconInfo {
    CHUDActorReconInfo();
    ~CHUDActorReconInfo();

    ZeroVector3 _ReconPos;
    CCore *_pCore;
};

}  // namespace fswth
