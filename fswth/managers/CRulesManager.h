#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TDifficulty : int {
    DIFFICULTY_EASY, DIFFICULTY_HARD, DIFFICULTY_IRON, NUM_DIFFICULTIES,
};
enum TRuleType : int {
    RT_US, RT_OPFOR, RT_CIVILIAN,
};

struct ShortRangeCacheStats {
    uint32_t dwSrcCellHits;
    uint32_t dwSrcEdgeHits;
    uint32_t dwSrcCellMisses;
    uint32_t dwSrcEdgeMisses;
    uint32_t dwDstCellHits;
    uint32_t dwDstEdgeHits;
    uint32_t dwDstCellMisses;
    uint32_t dwDstEdgeMisses;
    uint32_t dwTwinSrcCellHits;
    uint32_t dwTwinSrcEdgeHits;
    uint32_t dwTwinDstCellHits;
    uint32_t dwTwinDstEdgeHits;
};

struct ShortRangeCacheData {
    CAICell *lpCell;
    CAICellEdge *lpEdge;
    ZeroVector3 pos;
    bool bMatch;
};

class CCoverZone {
public:
    CCoverZone(const CCoverZone &) = default;
    CCoverZone(ZeroVector3 &v1, ZeroVector3 &v2, CGameObject *pDProp);
    void AddEdge(CAICellEdge *pEdge);
    void Render(ZeroCamera *, ZeroColor);
    bool ContainsPoint(ZeroVector3, float *, float);
    bool PointBehind(const ZeroVector3 &point);
    ZeroVector3 &GetV1();
    ZeroVector3 &GetV2();
    ZeroVector3 GetNormal();
    ZeroVector3 GetVector();
    float GetLength();
    ZeroVector3 GetCenter();
    CAICellEdge *GetEdge(const ZeroVector3 &point);
    bool IsDestroyed();
    void SetDebugDraw(bool);
    bool NeedDebugDraw();
    float GetHealth();
    ZeroList<CAICellEdge *> &GetEdgeList();
    CCoverZone &operator=(const CCoverZone &) = default;

    ZeroVector3 _v1;
    ZeroVector3 _v2;
    unsigned int _lastHitTime;
    CGameObject *_pProp;
    ZeroList<CAICellEdge *> _Edges;
    unsigned int _bDebugDraw : 1;
};

class CRulesManager {
public:
    enum RelationFlags : int {
        RF_FRIENDLY, RF_HOSTILE, RF_CURIOUS, RF_UNINITIALIZED,
    };

    ~CRulesManager();
    CRulesManager(const CRulesManager &) = default;
    CRulesManager();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void UpdateCoverZonesFromCell(CAICell *pCell);
    static CRulesManager &Get();
    void SetDifficulty(TDifficulty);
    TDifficulty GetDifficulty();
    void Pause(bool bPause);
    bool IsPaused();
    ZeroList<CCoverZone *> &GetCoverZoneList();
    TCoverage GetTotalCoverage(CAISoldier *pSoldier, CAITeam *pRelativeToTeam, CCoverZone **pCoverZone,
            const bool bDontChangeAnything);
    CCoverZone *GetOccupiedCover(CAISoldier *pSoldier, ZeroList<CCoverZone *> *pAllZones,
            const bool bDontChangeAnything);
    CCoverZone *GetCoverZoneFromPoint(const ZeroVector3 &point, float *pOutDistance, CAICellEdge **ppOutEdge);
    TDamageState ChooseWound(CAISoldier *pSoldier, CAIActor *pShooter);
    TBodyPart ChooseBodypart(CAISoldier *pVictim, TDamageState DmgState);
    bool ReadyToSave(CAIActor *pActor);
    float GetDuckTime(CAIActor *pActor);
    float GetAttackTime(CAIActor *pActor);
    float GetCoverThresholdDot(CAIActor *pA);
    bool WithinShortRange(const ZeroVector3 &p1, const ZeroVector3 &p2);
    bool PrecisionHit(CAISoldier *pAttacker, CAISoldier *pTarget, float fAccuracy);
    void ApplyFirepower(CAIActor *pAttacker, CAIActor *pActualTarget, float dt, bool bSuppression, bool bFireSector,
            const ZeroVector3 &vRefVec, float fDotArc, ZeroList<CCore *> &kVictims);
    void ApplyFirepower(CAIActor *pAttacker, float dt, float fFirepower, CAIActor *pVictim, bool bSuppression,
            bool bFireSector);
    CCoverZone *GetCoverList(const ZeroVector3 &point, CAISoldier *pRefSoldier, float *pDToE, CAICellEdge *pEdge,
            ZeroList<CCoverZone *> *pAllZones, float coverBonus, const bool bDontChangeAnything);
    TCoverage HaveCoverFrom(const ZeroVector3 &coverPoint, const ZeroVector3 &threatPoint, CCoverZone *pZone,
            CAISoldier *pRefSoldier, const bool bDontChangeAnything);
    TCoverage GetCoverage(CAISoldier *pSoldier, CAIActor *pAttacker, CCoverZone **ppOutZone, bool bCheckLOS,
            const bool bDontChangeAnything);
    TCoverage GetCoverageByPos(const ZeroVector3 &soldierPos, const ZeroVector3 &attackerPos,
            CAISoldier *pRefSoldier, CCoverZone **ppOutZone, bool bCheckLOS, const bool bDontChangeAnything);
    float GetSecureTime();
    int GetAmmoCount(WEAPON_TYPE) const;
    CAIActor *GetPortalOwner(CAICell *pCell);
    CAIActor *GetRoomOwner(CAIRoom *pRoom);
    bool Load();
    void BuildCoverZones();
    void BuildCoverZonesFromCell(CAICell *pCell);
    CCoverZone *BuildCoverZoneFromEdge(CAICellEdge *pStart, CGameObject *pDProp);
    bool LoadHostiltyGrid();
    int GetTeamMask(int iTeam);
    int GetThreatMask(int iTeam);
    int GetCuriousMask(int iTeam);
    TRuleType GetRuleType(int iTeam);
    void ClearHostilityGrid();
    CRulesManager &operator=(const CRulesManager &) = default;

    ZeroList<CCoverZone *> _CoverZones;
    TDifficulty _Difficulty;
    unsigned int _bPause : 1;
    float FIRING_SUPPRESSION_POTSHOTTIME;
    float FIRING_DEFENSIVESUPPRESSIONTIME;
    float FIRING_SECTORDOT;
    float FIRING_FRIENDLYRANGE;
    float BULLETDETECTIONRADIUS;
    float COVER_PROXIMITYTHRESHOLD;
    float COVER_ANGLETHRESHOLD_DOT;
    float COVER_PROTECTION_DEPTH;
    float COVER_PROTECTION_PARTIALDEPTH;
    float COVER_PROTECTION_VERTICALANGLELOW;
    float COVER_PROTECTION_VERTICALANGLEMED;
    float COVER_PROTECTION_PROPCHARRAD;
    float RANGE_LDR;
    float RANGE_CURIOSITY;
    float RANGE_HOTMOVE;
    float SECURETIMERLOW_EASY;
    float SECURETIMERHIGH_EASY;
    float SECURETIMERLOW_HARD;
    float SECURETIMERHIGH_HARD;
    float ENGAGED1_UPTIME;
    float ENGAGED1_DUCKTIME;
    float ENGAGED2_UPTIME;
    float ENGAGED2_DUCKTIME;
    float ENGAGED3_UPTIME;
    float ENGAGED3_DUCKTIME;
    float ENGAGED4_UPTIME;
    float ENGAGED4_DUCKTIME;
    float SUPPRESSED_RECOVERYTIME;
    float SHIELD_RANGE_SHORT;
    float SHIELD_RANGE_MEDIUM;
    float SHIELD_RANGE_LONG;
    float SHIELD_DAMAGE_SHORT;
    float SHIELD_DAMAGE_MEDIUM;
    float SHIELD_DAMAGE_LONG;
    float SHIELD_DAMAGE_SHORT_EASY;
    float SHIELD_DAMAGE_MEDIUM_EASY;
    float SHIELD_DAMAGE_LONG_EASY;
    float SHIELD_DAMAGE_PARTIALCOVER;
    float SHIELD_DAMAGE_PARTIALCOVER_EASY;
    float SHIELD_DAMAGE_MULT_NORMAL;
    float SHIELD_DAMAGE_MULT_ENGAGED1;
    float SHIELD_DAMAGE_MULT_ENGAGED2;
    float SHIELD_DAMAGE_MULT_ENGAGED3;
    float SHIELD_DAMAGE_MULT_ENGAGED4;
    float SHIELD_DAMAGE_MULT_SUPPRESSED;
    float SHIELD_DAMAGE_MULT_ENGAGED1_EASY;
    float SHIELD_DAMAGE_MULT_ENGAGED2_EASY;
    float SHIELD_DAMAGE_MULT_ENGAGED3_EASY;
    float SHIELD_DAMAGE_MULT_ENGAGED4_EASY;
    float SHIELD_DAMAGE_MULT_SUPPRESSED_EASY;
    float SHIELD_DAMAGE_MULT_POTSHOT;
    float SHIELD_REGENERATION;
    float SHIELD_REGENERATION_EASY;
    float GRENADE_MAX_RANGE;
    float GRENADE_MAX_ANGLE;
    float GRENADE_ENGAGED1_SCALE;
    float GRENADE_ENGAGED2_SCALE;
    float GRENADE_ENGAGED3_SCALE;
    float GRENADE_ENGAGED4_SCALE;
    float GRENADE_SUPPRESSED_SCALE;
    float FOW_MUZZLE_FADE_ANGLE_START;
    float FOW_MUZZLE_FADE_ANGLE_END;
    float WOUND_DURATION_MODERATE_BASE;
    float WOUND_DURATION_MODERATE_RAND;
    float WOUND_DURATION_SERIOUS_BASE;
    float WOUND_DURATION_SERIOUS_RAND;
    float WOUND_DURATION_SEVERE_BASE;
    float WOUND_DURATION_SEVERE_RAND;
    float WOUND_DURATION_UNCONSCIOUS_BASE;
    float WOUND_DURATION_UNCONSCIOUS_RAND;
    float ARMOR_WOUND_SHIELD_LEVEL;
    float ARMOR_WOUND_SPACING;
    float ARMOR_WOUND_MULTPLIER_MAX;
    float ARMOR_WOUND_MULTPLIER_STEP;
    char _hostilityMatrix[32][32];
    bool _bSlowDeath[32];
    char _RuleTypes[32];
    static const int MAX_TEAMS;
};

void ShortRangeEnableCaching(bool b);
void ShortRangeCleanCache();
uint32_t ShortRangeHashState();  // for tests

extern bool gRules_CER;
extern int gRules_Version;
extern bool gRules_HeightAdvantage;
extern bool gRules_UniversalPrecisionFire;

}  // namespace fswth
