#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIRoomPosition {
public:
    CAIRoomPosition(const CAIRoomPosition &kCopyFrom);
    CAIRoomPosition();
    ~CAIRoomPosition();
    CAIRoomPosition &operator=(const CAIRoomPosition &) = default;

    CAICellEdge *_pEdge;
    ZeroList<ZeroVector3> _Pos;
};

class CAIRoom {
public:
    CAIRoom(const CAIRoom &kCopyFrom);
    CAIRoom();
    ~CAIRoom();
    void Setup();
    void Update(float dt);
    ZeroList<CAICell *> &GetCells();
    ZeroList<CAICellEdge *> &GetWalls();
    ZeroList<CAICellEdge *> &GetWindows();
    ZeroList<CAICellEdge *> &GetPortals();
    void GetWindowsAndPortals(ZeroList<CAICellEdge *> &outList);
    void AddCell(CAICell *pCell, unsigned int kDirtyCount);
    bool ContainsPoint(const ZeroVector3 &kPoint);
    CAIRoomPosition *FindPosition(const ZeroVector3 &vPos, int *pOutIndex);
    CAIRoomPosition *FindPosition(CAICellEdge *pEdge);
    CAIRoom &operator=(const CAIRoom &) = default;

    ZeroList<CAICell *> _Cells;
    ZeroList<CAICellEdge *> _Walls;
    ZeroList<CAICellEdge *> _Windows;
    ZeroList<CAICellEdge *> _Portals;
    ZeroList<CAIRoomPosition> _Positions;
};

class CAIRoomManager {
public:
    ~CAIRoomManager();
    CAIRoomManager(const CAIRoomManager &) = default;
    CAIRoomManager();
    void Setup();
    void Update(float dt);
    void Cleanup();
    static CAIRoomManager &Get();
    CAIRoom *FindRoom(const ZeroVector3 &kPoint);
    CAIRoom *FindRoom(CAICellEdge *pEdge);
    CAIRoom *FindRoom(CAICell *pCell);
    CAIRoom *FindOtherRoom(CAICellEdge *pEdge);
    CAICellEdge *FindPortal(CAIRoom *pSource, CAIRoom *pDest);
    CAIRoomManager &operator=(const CAIRoomManager &) = default;

    ZeroList<CAIRoom> _Rooms;
};

}  // namespace fswth
