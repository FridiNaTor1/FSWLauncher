#pragma once
#include <vector>
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroQuaternion.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

namespace import {
class WldPak;
}

// Tracks and events lie behind keys of six bytes each, and clips behind each other: they can begin in the middle of a word,
// which not every processor reads as if it were one
#pragma pack(push, 2)
struct CUnpackedHeader {
    int _TotalSize;
    int _TrackCount;
    int _EventCount;
};

class CAnimEvent {
public:
    float _Time;
    CRC _Name;
    CRC _Params;
};
#pragma pack(pop)

class CAnimBone {
public:
    CRC _Name;
    ZeroQuaternion _DefRot;
    ZeroVector3 _DefPos;
};

class CAnimQuaternion {
public:
    void Set(const ZeroQuaternion &q);
    ZeroQuaternion Get() const;

    short x;
    short y;
    short z;
    short s;
};

class CAnimVector {
public:
    void Set(const ZeroVector3 &v);
    ZeroVector3 Get() const;

    short x;
    short y;
    short z;
};

#pragma pack(push, 2)
class CAnimTrack {
public:
    ZeroQuaternion GetRotation(float time, const ZeroQuaternion *def) const;
    ZeroVector3 GetPosition(float time, const ZeroVector3 *def) const;

    unsigned short _RotCount;
    unsigned short _PosCount;
    float _Scale;
};
#pragma pack(pop)

class CAnimation {
public:
    float GetDuration() const;
    const ZeroVector3 &GetRootTravel() const;
    float GetRootTravelLen() const;
    void Unpack(void *buf);
    void Free();
    void Pack(int shift);
    const CAnimTrack *Get(int index) const;
    int GetEventCount() const;
    const CAnimEvent *GetEvents() const;
    float GetEventTime(CRC) const;

    CRC _NameCRC;
    float _Duration;
    ZeroVector3 _RootTravel;
    float _RootTravelLen;
    int _CacheIdx;  // CPageAnimCache::NOT_CACHED: none
    unsigned char _ShiftCount : 4;
    unsigned char _bInterleaved : 1;
    unsigned char _bCompressed : 1;
    unsigned char _bPrimary : 1;
    int _PackedSize;
    void *_pPacked;
    int _UnpackedSize;
    CUnpackedHeader *_pUnpacked;
};

class AnimationSet {
public:
    AnimationSet(const AnimationSet &) = delete;
    AnimationSet &operator=(const AnimationSet &) = delete;
    AnimationSet();
    ~AnimationSet();
    CAnimation *Find(CRC) const;
    char *Load(char *data);
    bool Load(const import::WldPak &pak, uint32_t index);

    CRC _Name;
    int _BoneCount;
    CAnimBone *_pBones;
    int _AnimCount;
    CAnimation *_pAnimations;
    void *_Data;

private:
    void SetRecords(const char *bones, const char *anims);
};

class CPageAnimCache {
public:
    static constexpr int NOT_CACHED = -1;
    struct CCacheItem {
        void *data;
        int size;
        int nextFree;
        int age;
        CAnimation *anim;
    };

    void FreeItem(int idx);
    CPageAnimCache();
    ~CPageAnimCache();
    void Init();
    void Free();
    void Reset();
    void Tick();
    void UnpackAnim(CAnimation *anim);
    void FreeAnim(CAnimation *anim);
    void Lock();
    void Unlock();
    void *Alloc(int size);
    bool InBounds(void *ptr);

    std::vector<CPageAnimCache::CCacheItem> _Items;
    int _FirstFree;
    void *_PagePool;
    int _PoolSize;
    bool _bLock;
    int _LockPos;
};

}  // namespace fswth
