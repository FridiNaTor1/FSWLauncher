#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TCoverage : int {
    COVERAGE_UNKNOWN, COVERAGE_NONE, COVERAGE_PRONE, COVERAGE_PARTIAL, COVERAGE_FULL,
};

class CCoverCacheEntry {
public:
    CCoverCacheEntry();
    void Set(int64_t time, const ZeroVector3 &cP, const ZeroVector3 &tP, CAISoldier *pR, CCoverZone *pZ, TCoverage cV);
    void Clear();
    void Touch(int64_t time);

    ZeroVector3 _CoverPoint;
    ZeroVector3 _ThreatPoint;
    ZeroID _RefSoldier;  // 0: nobody
    float _CoverBonus;
    CCoverZone *_pCoverZone;
    TCoverage _CoverValue;
    int64_t _TouchTime;
    bool _bValid;
};

class COccupancyCacheEntry {
public:
    COccupancyCacheEntry(const COccupancyCacheEntry &) = default;
    COccupancyCacheEntry();
    void Set(int64_t time, const ZeroVector3 &cP, float cB, ZeroList<CCoverZone *> &cL);
    void Clear();
    void Touch(int64_t time);
    COccupancyCacheEntry &operator=(const COccupancyCacheEntry &) = default;

    ZeroVector3 _CoverPoint;
    ZeroList<CCoverZone *> _CoverList;
    float _CoverBonus;
    int64_t _TouchTime;
    bool _bValid;
};

class CRulesCache {
public:
    ~CRulesCache();
    CRulesCache(const CRulesCache &) = default;
    CRulesCache();
    bool Setup();
    void Cleanup();
    void Update(float dt);
    void Flush();
    uint32_t HashState() const;  // for tests
    static CRulesCache &Get();  // the game's, or the one of the own work (own_work.h)
    // Both of them
    static void FlushAll();
    static void ForgetSoldier(CAISoldier *pSoldier);  // he is deleted
    bool CoverCacheQuery(const ZeroVector3 &coverPoint, const ZeroVector3 &threatPoint, CAISoldier *pRefSoldier,
            CCoverZone **ppOutZone, TCoverage &bOutCoverValue, const bool bDontChangeAnything);
    void CacheCoverCalculation(const ZeroVector3 &coverPoint, const ZeroVector3 &threatPoint,
            CAISoldier *pRefSoldier, CCoverZone *pZone, TCoverage coverValue);
    bool OccupancyCacheQuery(const ZeroVector3 &coverPoint, float coverBonus, ZeroList<CCoverZone *> &outCoverList,
            const bool bDontChangeAnything);
    void CacheOccupancyCalculation(const ZeroVector3 &coverPoint, float coverBonus,
            ZeroList<CCoverZone *> &coverList);
    CRulesCache &operator=(const CRulesCache &) = default;

    float _CacheStatTimeLeft;
    int64_t _nTouches = 0;  // the original goes by the time of day; only the order counts
    CCoverCacheEntry _CoverCache[100];
    int _CoverCacheChecks;
    int _CoverCacheHits;
    COccupancyCacheEntry _OccupancyCache[15];
    int _OccupancyCacheChecks;
    int _OccupancyCacheHits;
};

extern bool gRulesCache_Cover;
extern bool gRulesCache_Occupancy;

}  // namespace fswth
