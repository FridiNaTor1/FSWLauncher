#include "fswth/managers/CRulesCache.h"

#include <bit>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/runtime/own_work.h"

namespace fswth {

namespace {

// The original knows a man by his address. A new one can have that of one who is gone, on one machine and not on another: there
// he got the dead man's answer, and the voice that goes with a new answer, and its random number, were left out.
ZeroID IdOf(CAISoldier *pSoldier) {
    return pSoldier ? pSoldier->GetID() : ZeroID(0);
}

// The oldest makes room.
template <typename T, int N>
T &Oldest(T (&cache)[N]) {
    T *pOldest = &cache[0];
    for (T &entry : cache) {
        if (!entry._bValid)
            return entry;
        if (entry._TouchTime < pOldest->_TouchTime)
            pOldest = &entry;
    }
    return *pOldest;
}

}  // namespace

[[maybe_unused]] static const float CACHESTATTIMEWINDOW = 3.0f;
bool gRulesCache_Cover = true;
bool gRulesCache_Occupancy = true;

CRulesCache::CRulesCache()
    : _CacheStatTimeLeft(0.0f), _CoverCacheChecks(0), _CoverCacheHits(0), _OccupancyCacheChecks(0),
      _OccupancyCacheHits(0) {
}

CRulesCache::~CRulesCache() {

}

bool CRulesCache::Setup() {
    _CoverCacheChecks = _CoverCacheHits = _OccupancyCacheChecks = _OccupancyCacheHits = 0;
    _CacheStatTimeLeft = CACHESTATTIMEWINDOW;
    return true;
}

void CRulesCache::Cleanup() {
    Flush();
}

void CRulesCache::Update(float dt) {
    _CacheStatTimeLeft -= dt;
    if (_CacheStatTimeLeft <= 0.0f)
        Setup();
}

static CRulesCache (&Both())[2] {
    static CRulesCache managers[2];
    return managers;
}

CRulesCache &CRulesCache::Get() {
    return Both()[own_work::IsActive()];
}

void CRulesCache::FlushAll() {
    for (CRulesCache &cache : Both())
        cache.Flush();
}

void CRulesCache::ForgetSoldier(CAISoldier *pSoldier) {
    for (CRulesCache &cache : Both())
        for (CCoverCacheEntry &entry : cache._CoverCache)
            if (entry._RefSoldier == IdOf(pSoldier))
                entry.Clear();
}

void CRulesCache::Flush() {
    for (CCoverCacheEntry &entry : _CoverCache)
        entry.Clear();
    for (COccupancyCacheEntry &entry : _OccupancyCache)
        entry.Clear();
}

uint32_t CRulesCache::HashState() const {
    uint32_t hash = 0;
    const auto put = [&](uint32_t value) { hash = std::rotl(hash, 5) * 0x01000193 ^ value; };
    const auto place = [&](const ZeroVector3 &v) {
        for (const float f : {v.x, v.y, v.z})
            put(std::bit_cast<uint32_t>(f));
    };
    for (const CCoverCacheEntry &entry : _CoverCache) {
        put(entry._bValid);
        if (!entry._bValid)
            continue;
        put(static_cast<uint32_t>(_nTouches - entry._TouchTime));
        place(entry._CoverPoint);
        place(entry._ThreatPoint);
        put(entry._CoverValue);
    }
    for (const COccupancyCacheEntry &entry : _OccupancyCache) {
        put(entry._bValid);
        if (!entry._bValid)
            continue;
        put(static_cast<uint32_t>(_nTouches - entry._TouchTime));
        place(entry._CoverPoint);
        put(std::bit_cast<uint32_t>(entry._CoverBonus));
        put(static_cast<uint32_t>(entry._CoverList.GetCount()));
    }
    return hash;
}

bool CRulesCache::CoverCacheQuery(const ZeroVector3 &coverPoint, const ZeroVector3 &threatPoint,
        CAISoldier *pRefSoldier, CCoverZone **ppOutZone, TCoverage &bOutCoverValue, const bool bDontChangeAnything) {
    if (!gRulesCache_Cover)
        return false;
    _CoverCacheChecks++;
    for (CCoverCacheEntry &entry : _CoverCache) {
        if (!entry._bValid || entry._CoverPoint != coverPoint || entry._ThreatPoint != threatPoint ||
                entry._RefSoldier != IdOf(pRefSoldier))
            continue;
        // (The original then compares the soldier's bonus with itself instead of the entry's.)
        bOutCoverValue = entry._CoverValue;
        *ppOutZone = entry._pCoverZone;
        if (!bDontChangeAnything) {
            entry.Touch(++_nTouches);
            _CoverCacheHits++;
        }
        return true;
    }
    return false;
}

void CRulesCache::CacheCoverCalculation(const ZeroVector3 &coverPoint, const ZeroVector3 &threatPoint,
        CAISoldier *pRefSoldier, CCoverZone *pZone, TCoverage coverValue) {
    if (gRulesCache_Cover)
        Oldest(_CoverCache).Set(++_nTouches, coverPoint, threatPoint, pRefSoldier, pZone, coverValue);
}

bool CRulesCache::OccupancyCacheQuery(const ZeroVector3 &coverPoint, float coverBonus,
        ZeroList<CCoverZone *> &outCoverList, const bool bDontChangeAnything) {
    if (!gRulesCache_Occupancy)
        return false;
    _OccupancyCacheChecks++;
    for (COccupancyCacheEntry &entry : _OccupancyCache) {
        if (!entry._bValid || entry._CoverBonus != coverBonus || !entry._CoverPoint.NearlyEquals(coverPoint, 0.01f))
            continue;
        for (auto it = entry._CoverList.GetHead(); it; it++)
            outCoverList.Prepend(*it);
        if (!bDontChangeAnything)
            entry.Touch(++_nTouches);
        _OccupancyCacheHits++;
        return true;
    }
    return false;
}

void CRulesCache::CacheOccupancyCalculation(const ZeroVector3 &coverPoint, float coverBonus,
        ZeroList<CCoverZone *> &coverList) {
    if (gRulesCache_Occupancy)
        Oldest(_OccupancyCache).Set(++_nTouches, coverPoint, coverBonus, coverList);
}

CCoverCacheEntry::CCoverCacheEntry()
    : _CoverPoint(0.0f, 0.0f, 0.0f), _ThreatPoint(0.0f, 0.0f, 0.0f), _RefSoldier(0), _CoverBonus(0.0f),
      _pCoverZone(nullptr), _CoverValue(COVERAGE_NONE), _TouchTime(0), _bValid(false) {
}

void CCoverCacheEntry::Clear() {
    _bValid = false;  // inlined
}

void COccupancyCacheEntry::Clear() {
    _bValid = false;  // inlined
    _CoverList.RemoveAll();
}

void COccupancyCacheEntry::Touch(int64_t time) {
    _TouchTime = time;  // inlined
}

void CCoverCacheEntry::Set(int64_t time, const ZeroVector3 &cP, const ZeroVector3 &tP, CAISoldier *pR, CCoverZone *pZ,
        TCoverage cV) {
    _CoverPoint = cP;
    _ThreatPoint = tP;
    _RefSoldier = IdOf(pR);
    _pCoverZone = pZ;
    _CoverValue = cV;
    _CoverBonus = pR ? pR->_CoverBonus : 0.0f;
    Touch(time);
    _bValid = true;
}

void CCoverCacheEntry::Touch(int64_t time) {
    _TouchTime = time;
}

COccupancyCacheEntry::COccupancyCacheEntry()
    : _CoverPoint(0.0f, 0.0f, 0.0f), _CoverBonus(0.0f), _TouchTime(0), _bValid(false) {
}

void COccupancyCacheEntry::Set(int64_t time, const ZeroVector3 &cP, float cB, ZeroList<CCoverZone *> &cL) {
    _CoverPoint = cP;
    _CoverBonus = cB;
    _CoverList.RemoveAll();
    for (auto it = cL.GetHead(); it; it++)
        _CoverList.Prepend(*it);
    Touch(time);
    _bValid = true;
}

}  // namespace fswth
