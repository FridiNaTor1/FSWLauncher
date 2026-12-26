#include "fswth/sound/CSoundMap.h"

#include <algorithm>
#include <cfloat>
#include <cstring>
#include <vector>

#include "engine/once.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "platform/prefetch.h"

namespace fswth {

enum { ROOM_OPEN = 1, ROOM_CLOSED = 2 };

CSoundMap &CSoundMap::Get() {
    return fsw::Once([]() -> auto & {
        static CSoundMap kInstance;
        return kInstance;
    });
}

CSoundMap::CSoundMap()
    : _nRooms(0), _pRooms(nullptr), _pOpenRooms(nullptr), _pRoomData(nullptr), _fGroundX(0.0f), _fGroundZ(0.0f), _fSquare(1.0f),
      _nSquaresX(0), _nSquaresZ(0) {}

CSoundMap::~CSoundMap() {
    Cleanup();
}

namespace {
class Reader {
public:
    Reader(const ZeroFile &file) : _pAt(file.GetBuffer()), _lLeft(file.Size()) {}
    template <typename T>
    T Get() {
        T value{};
        if (_lLeft < static_cast<int>(sizeof(T))) {
            _bGood = false;
            return value;
        }
        std::memcpy(&value, _pAt, sizeof(T));
        _pAt += sizeof(T);
        _lLeft -= static_cast<int>(sizeof(T));
        return value;
    }
    bool IsGood() const { return _bGood; }

private:
    const char *_pAt;
    int _lLeft;
    bool _bGood = true;
};
}  // namespace

// "SMP2": the corners on the ground, then the rooms: environment, walls (two corners, the room behind it or -1).
bool CSoundMap::Load(const char *pszFilename) {
    ZeroFile file(pszFilename, "rb");
    if (!file)
        return false;
    Reader reader(file);
    if (reader.Get<uint32_t>() != 0x32504d53)
        return false;
    Cleanup();
    std::vector<ZeroVector3> kNodes(static_cast<size_t>(std::max<int>(reader.Get<int16_t>(), 0)));
    for (ZeroVector3 &kNode : kNodes) {
        kNode.x = reader.Get<float>();
        kNode.z = reader.Get<float>();
    }
    _nRooms = std::max<int>(reader.Get<int16_t>(), 0);
    _pRooms = new CSoundRoom[static_cast<size_t>(_nRooms)];
    _pOpenRooms = new short[static_cast<size_t>(_nRooms)];
    _pRoomData = new CSoundSearchData[static_cast<size_t>(_nRooms)]();
    for (int i = 0; i < _nRooms && reader.IsGood(); i++) {
        CSoundRoom &kRoom = _pRooms[i];
        kRoom._iEnvironment = reader.Get<int8_t>();
        const int nWalls = std::max<int>(reader.Get<int16_t>(), 0);
        kRoom._pWalls = new CSoundWall[static_cast<size_t>(nWalls)];
        kRoom._nWalls = nWalls;
        for (int j = 0; j < nWalls; j++) {
            CSoundWall &kWall = kRoom._pWalls[j];
            for (ZeroVector3 &kNode : kWall._kNodes) {
                const size_t lNode = static_cast<uint16_t>(reader.Get<int16_t>());
                if (lNode < kNodes.size())
                    kNode = kNodes[lNode];
            }
            const ZeroVector3 kSide = kWall._kNodes[1] - kWall._kNodes[0];
            kWall._kNormal = ZeroVector3(kSide.y * 0.0f - kSide.z, kSide.z * 0.0f - kSide.x * 0.0f, kSide.x - kSide.y * 0.0f);
            const float fLength = Zero_sqrt(kWall._kNormal.z * kWall._kNormal.z + kWall._kNormal.x * kWall._kNormal.x +
                                            kWall._kNormal.y * kWall._kNormal.y);
            kWall._kNormal *= fLength != 0.0f ? 1.0f / fLength : 0.0f;
            const int lRoom = reader.Get<int16_t>();
            if (lRoom >= 0 && lRoom < _nRooms)
                kWall._pLinkedRoom = _pRooms + lRoom;
        }
    }
    if (!reader.IsGood()) {
        Cleanup();
        return false;
    }
    for (int i = 0; i < _nRooms; i++) {
        CSoundRoom &kRoom = _pRooms[i];
        for (int j = 0; j < kRoom._nWalls; j++)
            if (CSoundRoom *pLinkedRoom = kRoom._pWalls[j]._pLinkedRoom)
                kRoom._pWalls[j]._pLinkedWall = pLinkedRoom->GetWall(&kRoom);
        kRoom._center = kRoom.CalcCenter();
    }
    FindWays();
    return true;
}

// The square of the distance, added up in the original's order
static float GetCost(const ZeroVector3 &kFrom, const ZeroVector3 &kTo) {
    const ZeroVector3 kStep = kFrom - kTo;
    return kStep.z * kStep.z + kStep.y * kStep.y + kStep.x * kStep.x;
}

void CSoundMap::FindWays() {
    float fMin[2] = {FLT_MAX, FLT_MAX}, fMax[2] = {-FLT_MAX, -FLT_MAX};
    for (int i = 0; i < _nRooms; i++) {
        const CSoundRoom &kRoom = _pRooms[i];
        _kFirstWay.push_back(static_cast<int>(_kWays.size()));
        for (int j = 0; j < kRoom._nWalls; j++) {
            const CSoundWall &kWall = kRoom._pWalls[j];
            if (const CSoundRoom *pNext = kWall._pLinkedRoom)
                _kWays.push_back({static_cast<short>(pNext - _pRooms), GetCost(kRoom._center, pNext->_center)});
            for (const ZeroVector3 &kNode : kWall._kNodes) {
                fMin[0] = std::min(fMin[0], kNode.x), fMax[0] = std::max(fMax[0], kNode.x);
                fMin[1] = std::min(fMin[1], kNode.z), fMax[1] = std::max(fMax[1], kNode.z);
            }
        }
    }
    _kFirstWay.push_back(static_cast<int>(_kWays.size()));
    // Squares of 4 m, larger ones where the ground has more than 256 on a side
    const float fSide = std::max(fMax[0] - fMin[0], fMax[1] - fMin[1]);
    if (!(fSide >= 0.0f && fSide < 1e6f))
        return;
    _fGroundX = fMin[0], _fGroundZ = fMin[1];
    _fSquare = std::max(4.0f, fSide / 256.0f);
    _nSquaresX = static_cast<int>((fMax[0] - fMin[0]) / _fSquare) + 1;
    _nSquaresZ = static_cast<int>((fMax[1] - fMin[1]) / _fSquare) + 1;
    _kSquares.assign(static_cast<size_t>(_nSquaresX * _nSquaresZ), -1);
}

void CSoundMap::Cleanup() {
    delete[] _pRooms;
    delete[] _pOpenRooms;
    delete[] _pRoomData;
    _kWays = {};
    _kFirstWay = {};
    _kSquares = {};
    _kNear = {};
    _nSquaresX = _nSquaresZ = 0;
    _nRooms = 0;
    _pRooms = nullptr;
    _pOpenRooms = nullptr;
    _pRoomData = nullptr;
}

// The rooms that a place in its square can lie in, by number. null: it is outside all squares
const short *CSoundMap::GetRoomsNear(const ZeroVector3 &kPosition) const {
    const float x = (kPosition.x - _fGroundX) / _fSquare, z = (kPosition.z - _fGroundZ) / _fSquare;
    if (!(x >= 0.0f && z >= 0.0f && x < static_cast<float>(_nSquaresX) && z < static_cast<float>(_nSquaresZ)))
        return nullptr;
    const int lX = static_cast<int>(x), lZ = static_cast<int>(z);
    int &lFirst = _kSquares[static_cast<size_t>(lZ * _nSquaresX + lX)];
    if (lFirst < 0) {
        lFirst = static_cast<int>(_kNear.size());
        // A little larger than the square, more than what is lost in rounding
        constexpr float ROOM = 0.05f;
        const float fMinX = _fGroundX + static_cast<float>(lX) * _fSquare - ROOM, fMaxX = fMinX + _fSquare + 2.0f * ROOM;
        const float fMinZ = _fGroundZ + static_cast<float>(lZ) * _fSquare - ROOM, fMaxZ = fMinZ + _fSquare + 2.0f * ROOM;
        constexpr int AHEAD = 5;
        for (int i = 0; i < _nRooms; i++) {
            if (i + 2 * AHEAD < _nRooms) {
                fsw::Prefetch(_pRooms + i + 2 * AHEAD);
                fsw::PrefetchAll(_pRooms[i + AHEAD]._pWalls);
            }
            // Not if all of it lies outside one of the walls: its corner that lies farthest in
            const CSoundRoom &kRoom = _pRooms[i];
            const bool bOutside = std::any_of(kRoom._pWalls, kRoom._pWalls + kRoom._nWalls, [&](const CSoundWall &kWall) {
                const ZeroVector3 &n = kWall._kNormal, &a = kWall._kNodes[0];
                return ((n.x > 0.0f ? fMaxX : fMinX) - a.x) * n.x + ((n.z > 0.0f ? fMaxZ : fMinZ) - a.z) * n.z < 0.0f;
            });
            if (!bOutside)
                _kNear.push_back(static_cast<short>(i));
        }
        _kNear.push_back(-1);
    }
    return _kNear.data() + lFirst;
}

// The first one that it lies in
CSoundRoom *CSoundMap::FindRoomByPosition(const ZeroVector3 &kPosition) const {
    if (const short *pNear = GetRoomsNear(kPosition)) {
        for (; *pNear >= 0; pNear++)
            if (_pRooms[*pNear].IsPointInside(kPosition))
                return _pRooms + *pNear;
        return nullptr;
    }
    for (int i = 0; i < _nRooms; i++)
        if (_pRooms[i].IsPointInside(kPosition))
            return _pRooms + i;
    return nullptr;
}

bool CSoundMap::TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, CSoundHitPoint *pHitPoint) const {
    CSoundRoom *pStartRoom = FindRoomByPosition(kStart);
    CSoundRoom *pEndRoom = FindRoomByPosition(kEnd);
    return pStartRoom && pEndRoom && TraceLine(pStartRoom, kStart, pEndRoom, kEnd, pHitPoint);
}

bool CSoundMap::TraceLine(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, const ZeroVector3 &kEnd,
        CSoundHitPoint *pHitPoint) const {
    if (!pStartRoom)
        return TraceLine(kStart, kEnd, pHitPoint);
    CSoundRoom *pEndRoom = FindRoomByPosition(kEnd);
    return pEndRoom && TraceLine(pStartRoom, kStart, pEndRoom, kEnd, pHitPoint);
}

// From room to room along the line on the ground. True: something is in the way, a closed wall at pHitPoint if there is
// one on the line.
bool CSoundMap::TraceLine(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, CSoundRoom *pEndRoom,
        const ZeroVector3 &kEnd, CSoundHitPoint *pHitPoint) const {
    const float x0 = kStart.x, z0 = kStart.z, x1 = kEnd.x, z1 = kEnd.z;
    for (CSoundRoom *pRoom = pStartRoom; pRoom;) {
        if (pRoom == pEndRoom)
            return false;
        CSoundWall *pHit = nullptr;
        ZeroVector3 kHit;
        for (int i = 0; i < pRoom->_nWalls && !pHit; i++) {
            CSoundWall &kWall = pRoom->_pWalls[i];
            if (!kWall._pLinkedRoom && !pHitPoint)
                continue;
            const ZeroVector3 &n = kWall._kNormal, &a = kWall._kNodes[0], &b = kWall._kNodes[1];
            const float fStart = n.z * (z0 - a.z) + n.y * (0.0f - a.y) + (x0 - a.x) * n.x;
            const float fEnd = n.z * (z1 - a.z) + n.y * (0.0f - a.y) + (x1 - a.x) * n.x;
            if (!(fStart > 0.0f && fEnd <= 0.0f))
                continue;
            const float t = fStart / (n.z * (z0 - z1) + (x0 - x1) * n.x + n.y * 0.0f);
            const ZeroVector3 p(t * (x1 - x0) + x0, t * 0.0f, (z1 - z0) * t + z0);
            const ZeroVector3 kSide = b - a;
            if ((p.z - a.z) * kSide.z + (p.y - a.y) * kSide.y + (p.x - a.x) * kSide.x >= 0.0f &&
                (p.z - b.z) * kSide.z + (p.y - b.y) * kSide.y + (p.x - b.x) * kSide.x <= 0.0f) {
                pHit = &kWall;
                kHit = p;
            }
        }
        if (!pHit)
            return true;
        if (!pHit->_pLinkedRoom) {
            pHitPoint->_pRoom = pRoom;
            pHitPoint->_pWall = pHit;
            pHitPoint->_kPosition = kHit;
            return true;
        }
        pRoom = pHit->_pLinkedRoom;
    }
    return true;
}

bool CSoundMap::FindPath(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroList<CSoundPathNode> &kPath) const {
    CSoundRoom *pStartRoom = FindRoomByPosition(kStart);
    CSoundRoom *pEndRoom = FindRoomByPosition(kEnd);
    return pStartRoom && pEndRoom && FindPath(pStartRoom, kStart, pEndRoom, kEnd, kPath);
}

bool CSoundMap::FindPath(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, const ZeroVector3 &kEnd,
        ZeroList<CSoundPathNode> &kPath) const {
    if (!pStartRoom)
        return FindPath(kStart, kEnd, kPath);
    CSoundRoom *pEndRoom = FindRoomByPosition(kEnd);
    return pEndRoom && FindPath(pStartRoom, kStart, pEndRoom, kEnd, kPath);
}

// Always goes on from the open room that is cheapest to reach (the last of the list); a step costs the square of the
// distance between the rooms' centers.
bool CSoundMap::FindPath(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, CSoundRoom *pEndRoom,
        const ZeroVector3 &kEnd, ZeroList<CSoundPathNode> &kPath) const {
    std::fill(_pRoomData, _pRoomData + _nRooms, CSoundSearchData());
    int nOpen = 0;
    const auto start = static_cast<short>(pStartRoom - _pRooms), end = static_cast<short>(pEndRoom - _pRooms);
    _pOpenRooms[nOpen++] = start;
    _pRoomData[start]._iParentRoom = -1;
    _pRoomData[start]._fCost = 0.0f;
    _pRoomData[start]._eFlags |= ROOM_OPEN;
    while (nOpen > 0) {
        const short lRoom = _pOpenRooms[--nOpen];
        _pRoomData[lRoom]._eFlags &= ~ROOM_OPEN;
        if (lRoom == end)
            return BuildPath(pStartRoom, kStart, pEndRoom, kEnd, kPath);
        for (int i = _kFirstWay[lRoom]; i < _kFirstWay[lRoom + 1]; i++) {
            const short lNext = _kWays[i].lRoom;
            float fWay = _kWays[i].fCost;
            if (lRoom == start || lNext == end)  // from or to the place itself
                fWay = GetCost(lRoom == start ? ZeroVector3(kStart.x, 0.0f, kStart.z) : _pRooms[lRoom]._center,
                        lNext == end ? kEnd : _pRooms[lNext]._center);
            const float fCost = fWay + _pRoomData[lRoom]._fCost;
            CSoundSearchData &kNext = _pRoomData[lNext];
            if (kNext._eFlags && kNext._fCost < fCost)
                continue;
            kNext._iParentRoom = lRoom;
            kNext._fCost = fCost;
            kNext._eFlags &= ~ROOM_CLOSED;
            if (kNext._eFlags & ROOM_OPEN)
                continue;
            int lPlace = 0;
            while (lPlace < nOpen && !(_pRoomData[_pOpenRooms[lPlace]]._fCost < fCost))
                lPlace++;
            for (int j = nOpen; j > lPlace; j--)
                _pOpenRooms[j] = _pOpenRooms[j - 1];
            _pOpenRooms[lPlace] = lNext;
            kNext._eFlags |= ROOM_OPEN;
            nOpen++;
        }
        _pRoomData[lRoom]._eFlags |= ROOM_CLOSED;
    }
    return false;
}

// Back from the end to the start: of the last opening the corner nearer to the start, of each before it the one nearer
// to the corner that was taken just before.
bool CSoundMap::BuildPath(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, CSoundRoom *pEndRoom,
        const ZeroVector3 &kEnd, ZeroList<CSoundPathNode> &kPath) const {
    int lRoom = static_cast<int>(pEndRoom - _pRooms);
    ZeroVector3 kFrom = kStart;
    for (int lParent; (lParent = _pRoomData[lRoom]._iParentRoom) != -1; lRoom = lParent) {
        CSoundPathNode kNode;
        kNode._pRoom = _pRooms + lParent;
        kNode._pPortal = _pRooms[lRoom].GetWall(kNode._pRoom);
        if (kNode._pPortal) {
            const ZeroVector3 *pNodes = kNode._pPortal->_kNodes;
            const ZeroVector3 a = pNodes[0] - kFrom, b = pNodes[1] - kFrom;
            kNode._kPosition = kFrom = pNodes[b.GetLengthSq() <= a.GetLengthSq()];
        }
        kPath.Prepend(kNode);
    }
    return true;
}

CSoundRoom::CSoundRoom() : _iEnvironment(0), _nWalls(0), _pWalls(nullptr) {}

CSoundRoom::~CSoundRoom() {
    delete[] _pWalls;
}

CSoundWall *CSoundRoom::GetWall(CSoundRoom *pLinkedRoom) const {
    for (int i = 0; i < _nWalls; i++)
        if (_pWalls[i]._pLinkedRoom == pLinkedRoom)
            return _pWalls + i;
    return nullptr;
}

// The mean of the corners. Four walls at a time as in the original, for the same rounding.
ZeroVector3 CSoundRoom::CalcCenter() const {
    ZeroVector3 kSum;
    int i = 0;
    for (; i + 4 <= _nWalls; i += 4) {
        const ZeroVector3 &a = _pWalls[i]._kNodes[0], &b = _pWalls[i + 1]._kNodes[0], &c = _pWalls[i + 2]._kNodes[0],
                &d = _pWalls[i + 3]._kNodes[0];
        kSum = ZeroVector3(d.x + c.x + b.x + a.x + kSum.x, d.y + c.y + b.y + a.y + kSum.y, d.z + c.z + b.z + a.z + kSum.z);
    }
    for (; i < _nWalls; i++)
        kSum = _pWalls[i]._kNodes[0] + kSum;
    return kSum * (1.0f / static_cast<float>(_nWalls));
}

bool CSoundRoom::IsPointInside(const ZeroVector3 &kPosition) const {
    for (int i = 0; i < _nWalls; i++)
        if (!_pWalls[i].IsPointInside(kPosition))
            return false;
    return true;
}

CSoundWall::CSoundWall() : _pLinkedRoom(nullptr), _pLinkedWall(nullptr) {}

CSoundWall::~CSoundWall() = default;

ZeroVector3 CSoundWall::CalcCenter() const {
    return (_kNodes[0] + _kNodes[1]) * 0.5f;
}

bool CSoundWall::IsPointInside(const ZeroVector3 &kPosition) const {
    return _kNormal.Dot(kPosition - _kNodes[0]) >= 0.0f;
}

int CSoundRoom::GetEnvironment() const {
    return _iEnvironment;
}

const ZeroVector3 &CSoundRoom::GetCenter() {
    return _center;
}

void CSoundRoom::SetCenter(ZeroVector3 kCenter) {
    _center = kCenter;
}

const ZeroVector3 &CSoundWall::GetNode(int lNode) const {
    return _kNodes[lNode];
}

}  // namespace fswth
