#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CSoundHitPoint {
public:
    CSoundRoom *_pRoom;
    CSoundWall *_pWall;
    ZeroVector3 _kPosition;
};

class CSoundPathNode {
public:
    CSoundRoom *_pRoom;
    CSoundWall *_pPortal;
    ZeroVector3 _kPosition;
};

class CSoundSearchData {
public:
    char _eFlags;
    short _iParentRoom;
    float _fCost;
};

class CSoundMap {
public:
    static CSoundMap &Get();
    bool Load(const char *pszFilename);
    void Cleanup();
    CSoundRoom *FindRoomByPosition(const ZeroVector3 &kPosition) const;
    bool TraceLine(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, CSoundRoom *pEndRoom, const ZeroVector3 &kEnd,
            CSoundHitPoint *pHitPoint) const;
    bool TraceLine(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, const ZeroVector3 &kEnd,
            CSoundHitPoint *pHitPoint) const;
    bool TraceLine(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, CSoundHitPoint *pHitPoint) const;
    bool FindPath(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, CSoundRoom *pEndRoom, const ZeroVector3 &kEnd,
            ZeroList<CSoundPathNode> &kPath) const;
    bool FindPath(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, const ZeroVector3 &kEnd,
            ZeroList<CSoundPathNode> &kPath) const;
    bool FindPath(const ZeroVector3 &kStart, const ZeroVector3 &kEnd, ZeroList<CSoundPathNode> &kPath) const;
    CSoundMap();
    ~CSoundMap();
    bool BuildPath(CSoundRoom *pStartRoom, const ZeroVector3 &kStart, CSoundRoom *pEndRoom, const ZeroVector3 &kEnd,
            ZeroList<CSoundPathNode> &kPath) const;

    int _nRooms;
    CSoundRoom *_pRooms;
    short *_pOpenRooms;
    CSoundSearchData *_pRoomData;

private:
    void FindWays();
    const short *GetRoomsNear(const ZeroVector3 &kPosition) const;

    // Each room's openings in the order of its walls, side by side for the search
    struct Way {
        short lRoom;  // behind it
        float fCost;  // from centre to centre
    };
    std::vector<Way> _kWays;
    std::vector<int> _kFirstWay;  // by room, and the end

    // The rooms that reach into each square of the ground, found when somebody first asks about a place in it: many sounds lie in
    // no room at all, which took a look at every one of them at every step
    float _fGroundX, _fGroundZ, _fSquare;
    int _nSquaresX, _nSquaresZ;
    mutable std::vector<int> _kSquares;  // where its rooms begin, -1: nobody has asked yet
    mutable std::vector<short> _kNear;   // -1 behind the last one of each
};

class CSoundRoom {
public:
    int GetEnvironment() const;
    CSoundWall *GetWall(CSoundRoom *pLinkedRoom) const;
    ZeroVector3 CalcCenter() const;
    const ZeroVector3 &GetCenter();
    void SetCenter(ZeroVector3);
    bool IsPointInside(const ZeroVector3 &kPosition) const;
    CSoundRoom();
    ~CSoundRoom();

    int _iEnvironment : 8;
    int _nWalls : 24;
    CSoundWall *_pWalls;
    ZeroVector3 _center;
};

class CSoundWall {
public:
    const ZeroVector3 &GetNode(int) const;
    ZeroVector3 CalcCenter() const;
    bool IsPointInside(const ZeroVector3 &kPosition) const;
    CSoundWall();
    ~CSoundWall();

    ZeroVector3 _kNormal;
    ZeroVector3 _kNodes[2];
    CSoundRoom *_pLinkedRoom;
    CSoundWall *_pLinkedWall;
};

}  // namespace fswth
