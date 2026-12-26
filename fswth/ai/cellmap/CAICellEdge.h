#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

namespace AICellEdge {

enum TFlags : int {
    NONE, DOOR_WAY, CUBBYHOLE, DOOR_CLOSED = 4, HUMANBLOCKED = 8, DOOR_EXIT = 16, WINDOW = 32, COVER = 64,
    BREACHABLE = 128, STAIRS = 256, WORLDEDGE = 512, CORNER_HI = 1024, CORNER_LO = 2048, CORNER_NOT_HI = 16384,
    CORNER_NOT_LO = 32768, NOORDER = 4096, CORNERLINK = 8192, DOOR_MASK = 21,
};

}  // namespace AICellEdge

class CAICellEdge {
public:
    CAICellEdge(const CAICellEdge &__that);
    CAICellEdge(unsigned short typeBits = {}, float typeParm = {}, unsigned char indexInParent = {},
            CAICell *pParent = {});
    void Init(unsigned short typeBits, float typeParm, unsigned char indexInParent, CAICell *pParent);
    ZeroVector3 GetNormal();
    ZeroVector3 GetEdgeVector();
    unsigned short GetTypeBits();
    float GetTypeParm();
    bool IsCollidable(bool bOpaquePortalEdges);
    bool IsClosed();
    bool IsWindow();
    bool IsDoor();
    bool IsStairs();
    bool IsPortal();
    bool IsWorldEdge();
    bool IsCover();
    bool IsCornerLink();
    bool IsLowCover();
    bool IsMedCover();
    bool IsHighCover();
    bool IsLowerCover();
    bool IsLowerCoverOrWindow();
    bool IsBreachable();
    bool IsExit();
    bool IsHumanBlocked();
    void SetHumanBlocked(bool);
    bool IsCubbyHole();
    void SetCubbyHole(bool);
    virtual bool IsIndoor();
    bool IsForceCorner(bool);
    bool IsForceNotCorner(bool);
    bool IsNoOrder();
    bool AvoidHiOnly();
    bool AvoidLoOnly();
    bool HasAvoidHints();
    void Open();
    void Close();
    bool IsOpened();
    ZeroVector3 &GetV1();
    ZeroVector3 &GetV2();
    virtual CAICell *GetParentCell(ZeroVector3 *pPoint);
    unsigned char GetIndex();
    CAICell *GetOtherCell();
    float GetPlane();
    unsigned char GetOtherIndex();
    virtual bool IsDynamic();
    virtual bool IsParent(CAICell *c);
    float GetLength();
    CCoverZone *GetCoverZone();
    void SetOtherCell(CAICell *);
    void SetParentCell(CAICell *);
    void SetRating(float);
    void SetIndex(unsigned char);
    void SetOtherIndex(unsigned char);
    void SetV1(ZeroVector3);
    void SetV2(ZeroVector3);
    void SetCoverZone(CCoverZone *);
    void SetWorldEdge(bool);
    void SetWall(bool);
    CRC GetName();
    void SetName(CRC);
    void SetBlockedGroup(CRC);
    CRC GetBlockedGroup();
    bool LeftSide(ZeroVector3 &pos);
    bool Behind(ZeroVector3 &pos);
    float Dot(ZeroVector3 &pos);
    ZeroVector3 ClosestPoint(const ZeroVector3 &inPoint);
    ZeroVector3 MidPoint();
    float Distance(const ZeroVector3 &testP, ZeroVector3 *pPointOnEdge);
    bool IntersectHotDog(ZeroVector3 &a, ZeroVector3 &b, float radius);
    bool PointInFront(ZeroVector3 &inPoint);
    bool FacingInto(ZeroVector3 &ioV);
    void ComputeMovePoint(CAICellEdge *pNextEdge, bool hiV, float hugDistance, ZeroVector3 &outPoint);
    bool VerticalPlaneIntersectLineSegment(const ZeroVector3 &a, const ZeroVector3 &b, ZeroVector3 &outIP);
    bool operator>(const CAICellEdge &) const;
    CAICellEdge &operator=(const CAICellEdge &) = default;

    ZeroVector3 _v1;
    ZeroVector3 _v2;
    CAICell *_pParentCell;
    CAICell *_pOtherCell;
    unsigned char _Index;
    unsigned char _OtherEdgeIndex;
    CCoverZone *_pCoverZone;
    CRC _Name;
    float _Rating;
    unsigned short _typeBits;
    float _typeParm;
    CRC _BlockedGroup;
};

}  // namespace fswth
