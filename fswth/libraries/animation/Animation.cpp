#include "fswth/libraries/animation/Animation.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "fswth/import/records.h"
#include "fswth/import/wld.h"
#include "fswth/runtime/unported.h"

namespace fswth {

static const float INV_QUATERNION_SCALE = 3.051851e-05f;
static const float INV_VECTOR_SCALE = 3.051851e-05f;

void CAnimQuaternion::Set(const ZeroQuaternion &q) {
    x = static_cast<short>(q.x * 32767.0f);
    y = static_cast<short>(q.y * 32767.0f);
    z = static_cast<short>(q.z * 32767.0f);
    s = static_cast<short>(q.s * 32767.0f);
}

ZeroQuaternion CAnimQuaternion::Get() const {
    return ZeroQuaternion(static_cast<float>(s) * INV_QUATERNION_SCALE, static_cast<float>(x) * INV_QUATERNION_SCALE,
            static_cast<float>(y) * INV_QUATERNION_SCALE, static_cast<float>(z) * INV_QUATERNION_SCALE);
}

void CAnimVector::Set(const ZeroVector3 &v) {
    x = static_cast<short>(v.x * 32767.0f);
    y = static_cast<short>(v.y * 32767.0f);
    z = static_cast<short>(v.z * 32767.0f);
}

ZeroVector3 CAnimVector::Get() const {
    return ZeroVector3(static_cast<float>(x) * INV_VECTOR_SCALE, static_cast<float>(y) * INV_VECTOR_SCALE,
            static_cast<float>(z) * INV_VECTOR_SCALE);
}

// Behind the track: the rotations, then the positions
static const CAnimQuaternion *Rotations(const CAnimTrack *pTrack) {
    return reinterpret_cast<const CAnimQuaternion *>(pTrack + 1);
}

static const CAnimVector *Positions(const CAnimTrack *pTrack) {
    return reinterpret_cast<const CAnimVector *>(Rotations(pTrack) + pTrack->_RotCount);
}

// time: 0 ... 1 over the whole clip
ZeroQuaternion CAnimTrack::GetRotation(float time, const ZeroQuaternion *def) const {
    if (_RotCount == 0)
        return *def;
    const CAnimQuaternion *rots = Rotations(this);
    const int last = _RotCount - 1;
    const float at = static_cast<float>(last) * time;
    const int index = static_cast<int>(at);
    if (index >= last)
        return rots[last].Get();
    const float t = at - static_cast<float>(index);
    ZeroQuaternion q = rots[index].Get().Scale(1.0f - t);
    q += rots[index + 1].Get().Scale(t);
    return q.GetNormalize();
}

ZeroVector3 CAnimTrack::GetPosition(float time, const ZeroVector3 *def) const {
    if (_PosCount == 0)
        return *def;
    const CAnimVector *poss = Positions(this);
    const int last = _PosCount - 1;
    const float at = static_cast<float>(last) * time;
    const int index = static_cast<int>(at);
    if (index >= last)
        return poss[last].Get() * _Scale;
    const float t = at - static_cast<float>(index);
    return (poss[index].Get() * (1.0f - t) + poss[index + 1].Get() * t) * _Scale;
}

// Behind the header: where each track and, last, the events begin
static const char *Part(const CUnpackedHeader *pHeader, int index) {
    int offset;
    std::memcpy(&offset, reinterpret_cast<const char *>(pHeader + 1) + static_cast<size_t>(index) * sizeof(offset), sizeof(offset));
    return reinterpret_cast<const char *>(pHeader) + offset;
}

const CAnimTrack *CAnimation::Get(int index) const {
    return reinterpret_cast<const CAnimTrack *>(Part(_pUnpacked, index));
}

int CAnimation::GetEventCount() const {
    return _pUnpacked->_EventCount;
}

const CAnimEvent *CAnimation::GetEvents() const {
    return reinterpret_cast<const CAnimEvent *>(Part(_pUnpacked, _pUnpacked->_TrackCount));
}

float CAnimation::GetEventTime(CRC event) const {
    for (int i = 0; i < GetEventCount(); i++) {
        const CAnimEvent found = GetEvents()[i];
        if (found._Name == event)
            return found._Time;
    }
    return -1.0f;
}

void CAnimation::Unpack(void *buf) {
    const unsigned char *packed = static_cast<const unsigned char *>(_pPacked);
    const size_t size = static_cast<size_t>(_PackedSize);
    std::vector<unsigned char> joined;
    if (_bInterleaved) {  // eight bytes of every sixteen
        joined.resize(size);
        for (size_t i = 0; i < size; i += 8)
            std::memcpy(joined.data() + i, packed + i * 2, std::min<size_t>(8, size - i));
        packed = joined.data();
    }
    _pUnpacked = static_cast<CUnpackedHeader *>(buf);
    if (!_bCompressed) {
        std::memcpy(buf, packed, size);
        return;
    }
    if (!import::Inflate({packed, size}, {static_cast<unsigned char *>(buf), static_cast<size_t>(_UnpackedSize)})) {
        std::memset(buf, 0, static_cast<size_t>(_UnpackedSize));
        return;
    }
    // The keys are differences to the key before, without their last bits
    const auto Sum = [this](short *keys, int count, int parts) {
        for (int i = parts; i < count * parts; i++)
            keys[i] = static_cast<short>(keys[i] + keys[i - parts]);
        for (int i = 0; i < count * parts; i++)
            keys[i] = static_cast<short>(static_cast<unsigned short>(keys[i]) << _ShiftCount);
    };
    for (int i = 0; i < _pUnpacked->_TrackCount; i++) {
        const CAnimTrack *track = Get(i);
        Sum(const_cast<short *>(&Rotations(track)->x), track->_RotCount, 4);
        Sum(const_cast<short *>(&Positions(track)->x), track->_PosCount, 3);
    }
}

void CAnimation::Free() {
    _pUnpacked = nullptr;
}

void CAnimation::Pack(int shift) {
    UNPORTED("CAnimation::Pack");  // only the exporter packs
}

AnimationSet::AnimationSet() {
    _Data = nullptr;
    _BoneCount = 0;
    _pBones = nullptr;
    _AnimCount = 0;
    _pAnimations = nullptr;
}

CAnimation *AnimationSet::Find(CRC name) const {
    for (int i = 0; i < _AnimCount; i++)
        if (_pAnimations[i]._NameCRC == name)
            return &_pAnimations[i];
    return nullptr;
}

void AnimationSet::SetRecords(const char *bones, const char *anims) {
    static_assert(sizeof(CAnimBone) == sizeof(import::CAnimBone));
    delete[] _pBones;
    delete[] _pAnimations;
    _pBones = new CAnimBone[static_cast<size_t>(_BoneCount)];
    for (int i = 0; i < _BoneCount; i++) {
        import::CAnimBone from;
        std::memcpy(&from, bones + static_cast<size_t>(i) * sizeof(from), sizeof(from));
        CAnimBone &bone = _pBones[i];
        bone._Name = CRC(static_cast<int>(from._Name));
        bone._DefRot = ZeroQuaternion(from._DefRot.w, from._DefRot.x, from._DefRot.y, from._DefRot.z);
        bone._DefPos = ZeroVector3(from._DefPos.x, from._DefPos.y, from._DefPos.z);
    }
    _pAnimations = new CAnimation[static_cast<size_t>(_AnimCount)];
    for (int i = 0; i < _AnimCount; i++) {
        import::CAnimation from;
        std::memcpy(&from, anims + static_cast<size_t>(i) * sizeof(from), sizeof(from));
        CAnimation &anim = _pAnimations[i];
        anim._NameCRC = CRC(static_cast<int>(from._NameCRC));
        anim._Duration = from._Duration;
        anim._RootTravel = ZeroVector3(from._RootTravel.x, from._RootTravel.y, from._RootTravel.z);
        anim._RootTravelLen = from._RootTravelLen;
        anim._CacheIdx = CPageAnimCache::NOT_CACHED;
        anim._ShiftCount = from._Flags & 15;
        anim._bInterleaved = from._Flags >> 4 & 1;
        anim._bCompressed = from._Flags >> 5 & 1;
        anim._bPrimary = from._Flags >> 6 & 1;
        anim._PackedSize = from._PackedSize;
        anim._pPacked = nullptr;
        anim._UnpackedSize = from._UnpackedSize;
        anim._pUnpacked = nullptr;
    }
}

// Clips that are neither packed nor torn apart are used where they lie
static void SetData(CAnimation &anim, char *data) {
    anim._pPacked = data;
    if (!anim._bCompressed && !anim._bInterleaved)
        anim._pUnpacked = reinterpret_cast<CUnpackedHeader *>(data);
}

// A block: the name, the numbers of bones and clips, the bones, the clips, their data. What follows it is returned.
char *AnimationSet::Load(char *data) {
    uint32_t header[4];
    std::memcpy(header, data, sizeof(header));
    _Name = CRC(static_cast<int>(header[0]));
    _BoneCount = static_cast<int>(header[1]);
    _AnimCount = static_cast<int>(header[2]);
    char *bones = data + sizeof(header);
    char *anims = bones + static_cast<size_t>(_BoneCount) * sizeof(import::CAnimBone);
    SetRecords(bones, anims);
    char *at = anims + static_cast<size_t>(_AnimCount) * sizeof(import::CAnimation);
    for (int i = 0; i < _AnimCount; i++) {
        SetData(_pAnimations[i], at);
        at += _pAnimations[i]._PackedSize;
    }
    return at;
}

// A pak's set: a block, or records of its own with the clips anywhere in the pak
bool AnimationSet::Load(const import::WldPak &pak, uint32_t index) {
    import::AnimationSet set;
    const import::Bytes record = pak.record(import::ANIMATION_SET, index);
    if (record.size() < sizeof(set))
        return false;
    std::memcpy(&set, record.data(), sizeof(set));
    char *sys = reinterpret_cast<char *>(const_cast<unsigned char *>(pak.sys().data()));
    char *phys = reinterpret_cast<char *>(const_cast<unsigned char *>(pak.phys().data()));
    if (set._Data.offset) {
        Load(sys + set._Data.offset);
        return true;
    }
    _Name = CRC(static_cast<int>(set._Name));
    _BoneCount = set._BoneCount;
    _AnimCount = set._AnimCount;
    const char *anims = sys + set._pAnimations.offset;
    SetRecords(sys + set._pBones.offset, anims);
    for (int i = 0; i < _AnimCount; i++) {
        import::CAnimation from;
        std::memcpy(&from, anims + static_cast<size_t>(i) * sizeof(from), sizeof(from));
        SetData(_pAnimations[i], (_pAnimations[i]._bInterleaved ? phys : sys) + from._pPacked.offset);
    }
    return true;
}

// The original keeps 128 clips in 512 KB and throws the oldest away. Here they stay until the level goes: nothing that
// depends on what is in the cache can differ.
CPageAnimCache::CPageAnimCache() : _FirstFree(-1), _PagePool(nullptr), _PoolSize(0), _bLock(false), _LockPos(0) {}

CPageAnimCache::~CPageAnimCache() {
    Free();
}

void CPageAnimCache::Init() {
    Free();
    _PoolSize = 0x80000;
    _PagePool = new char[static_cast<size_t>(_PoolSize)];
}

void CPageAnimCache::Free() {
    Reset();
    delete[] static_cast<char *>(_PagePool);
    _PagePool = nullptr;
    _PoolSize = 0;
}

void CPageAnimCache::Reset() {
    for (int i = 0; i < static_cast<int>(_Items.size()); i++)
        if (_Items[i].anim)
            FreeItem(i);
    _Items.clear();
    _FirstFree = -1;
}

void CPageAnimCache::FreeItem(int idx) {
    CCacheItem &item = _Items[idx];
    item.anim->_CacheIdx = NOT_CACHED;
    item.anim->_pUnpacked = nullptr;
    item.anim = nullptr;
    delete[] static_cast<char *>(item.data);
    item.data = nullptr;
    item.size = 0;
    item.nextFree = _FirstFree;
    _FirstFree = idx;
}

void CPageAnimCache::UnpackAnim(CAnimation *anim) {
    if (!anim->_bInterleaved && !anim->_bCompressed)
        return;
    if (anim->_CacheIdx != NOT_CACHED) {
        _Items[anim->_CacheIdx].age = 0;
        return;
    }
    int idx = _FirstFree;
    if (idx < 0) {
        idx = static_cast<int>(_Items.size());
        _Items.push_back({nullptr, 0, -1, 0, nullptr});
    }
    CCacheItem &item = _Items[idx];
    _FirstFree = item.nextFree;
    item.size = std::max(anim->_UnpackedSize, anim->_PackedSize);
    item.data = new char[static_cast<size_t>(item.size)];
    item.age = 0;
    item.anim = anim;
    anim->_CacheIdx = idx;
    anim->Unpack(item.data);
}

void CPageAnimCache::FreeAnim(CAnimation *anim) {
    if (anim->_CacheIdx != NOT_CACHED)
        FreeItem(anim->_CacheIdx);
}

void CPageAnimCache::Tick() {
    for (CCacheItem &item : _Items)
        if (item.anim)
            item.age++;
}

// While it is locked the pool is somebody else's memory
void CPageAnimCache::Lock() {
    Reset();
    _bLock = true;
    _LockPos = 0;
}

void CPageAnimCache::Unlock() {
    _bLock = false;
}

void *CPageAnimCache::Alloc(int size) {
    if (!_bLock || _LockPos + size > _PoolSize)
        return nullptr;
    void *ptr = static_cast<char *>(_PagePool) + _LockPos;
    _LockPos += size;
    return ptr;
}

bool CPageAnimCache::InBounds(void *ptr) {
    const char *at = static_cast<char *>(ptr), *pool = static_cast<char *>(_PagePool);
    return pool && at >= pool && at < pool + _LockPos;
}

float CAnimation::GetDuration() const {
    return _Duration;  // inlined
}

const ZeroVector3 &CAnimation::GetRootTravel() const {
    return _RootTravel;  // inlined
}

float CAnimation::GetRootTravelLen() const {
    return _RootTravelLen;  // inlined
}

AnimationSet::~AnimationSet() {
    delete[] _pBones;
    delete[] _pAnimations;
}

}  // namespace fswth
