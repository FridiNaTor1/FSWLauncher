#include "fswth/ai/cellmap/CAICellEdge.h"

#include "fswth/libraries/zero/ZeroPlane.h"
#include "fswth/libraries/zero/ZeroIntersections.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/cellmap/CAICell.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/unported.h"
#include "fswth/utility/Utility.h"

namespace fswth {

CAICellEdge::CAICellEdge(unsigned short typeBits, float typeParm, unsigned char indexInParent, CAICell *pParent) {
    _pOtherCell = nullptr;
    _pCoverZone = nullptr;
    _OtherEdgeIndex = 0xff;
    _Rating = 0.0f;
    Init(typeBits, typeParm, indexInParent, pParent);
    g_CellEdges++;
}

void CAICellEdge::Init(unsigned short typeBits, float typeParm, unsigned char indexInParent, CAICell *pParent) {
    _typeBits = typeBits;
    _typeParm = typeParm;
    _Index = indexInParent;
    _pParentCell = pParent;
    _BlockedGroup = CRC();
}

CAICell *CAICellEdge::GetParentCell(ZeroVector3 *pPoint) {
    return _pParentCell;
}

bool CAICellEdge::IsIndoor() {
    return _pParentCell->IsIndoor();
}

bool CAICellEdge::IsCollidable(bool bOpaquePortalEdges) {
    if (!IsClosed())
        return false;
    if (!bOpaquePortalEdges && IsDoor() && !(_typeBits & AICellEdge::DOOR_CLOSED))
        return false;
    return bOpaquePortalEdges || !IsStairs();
}

float CAICellEdge::Distance(const ZeroVector3 &testP, ZeroVector3 *pPointOnEdge) {
    const ZeroVector3 closestP = ClosestPoint(testP);
    const float d = closestP.DistanceXZ(testP);
    if (pPointOnEdge)
        *pPointOnEdge = closestP;
    return d;
}

bool CAICellEdge::LeftSide(ZeroVector3 &pos) {
    ZeroVector3 toEdge((_v1.x + _v2.x) * 0.5f - pos.x, 0.0f, (_v1.z + _v2.z) * 0.5f - pos.z);
    toEdge = fswth::Normalize(toEdge);
    return GetEdgeVector().Dot(toEdge) > 0.0f;
}

float CAICellEdge::Dot(ZeroVector3 &pos) {
    ZeroVector3 toEdge((_v1.x + _v2.x) * 0.5f - pos.x, 0.0f, (_v1.z + _v2.z) * 0.5f - pos.z);
    toEdge = fswth::Normalize(toEdge);
    return GetNormal().Dot(toEdge);
}

bool CAICellEdge::Behind(ZeroVector3 &pos) {
    return Dot(pos) > 0.0f;
}

ZeroVector3 CAICellEdge::ClosestPoint(const ZeroVector3 &inPoint) {
    ZeroVector3 result;
    ZeroPointRayDistance(ZeroVector3(inPoint.x, GetPlane(), inPoint.z), _v1, _v2, result);
    return result;
}

ZeroVector3 CAICellEdge::MidPoint() {
    return (_v1 + _v2) * 0.5f;
}

bool CAICellEdge::PointInFront(ZeroVector3 &inPoint) {
    const ZeroVector3 edgePoint = ClosestPoint(inPoint);
    if (edgePoint.NearlyEquals(_v1, 0.01f) || edgePoint.NearlyEquals(_v2, 0.01f))
        return false;
    return edgePoint.DistanceXZ(inPoint) < 2.0f;
}

bool CAICellEdge::FacingInto(ZeroVector3 &ioV) {
    const float y = ioV.y;
    const ZeroVector3 edge = GetEdgeVector();
    ZeroVector3 edgeCopy = edge;
    if (CCWVectorAngleDiff(ioV, edgeCopy) <= 3.1415927f)
        return false;
    // turned to run along the edge
    ioV = ioV.Dot(edge) > 0.0f ? edge : -edge;
    ioV.y = y;
    ioV.Normalize();
    return true;
}

bool CAICellEdge::IntersectHotDog(ZeroVector3 &a, ZeroVector3 &b, float radius) {
    ZeroVector3 onLine, onEdge;
    ZeroRayRayDistance(a, b, _v1, _v2, onLine, onEdge);
    return onEdge.DistanceSq(onLine) < radius * radius;
}

float CAICellEdge::GetPlane() {
    return _pParentCell->GetPlane();
}

void CAICellEdge::ComputeMovePoint(CAICellEdge *pNextEdge, bool hiV, float hugDistance, ZeroVector3 &outPoint) {
    const ZeroVector3 dir2 = fswth::Normalize(pNextEdge->_v2 - pNextEdge->_v1);
    const ZeroVector3 dir1 = fswth::Normalize(_v2 - _v1);
    if (dir1.NearlyEquals(dir2, 0.01f)) {
        outPoint = (hiV ? _v2 : _v1) + GetNormal() * hugDistance;
        return;
    }
    // Where the two edges, moved in by the distance and lengthened by it at both ends, are nearest to each other
    const ZeroVector3 offset1 = GetNormal() * hugDistance, offset2 = pNextEdge->GetNormal() * hugDistance;
    const ZeroVector3 o1A = _v1 + offset1 - dir1 * hugDistance, o1B = _v2 + offset1 + dir1 * hugDistance;
    const ZeroVector3 o2A = pNextEdge->_v1 + offset2 - dir2 * hugDistance;
    const ZeroVector3 o2B = pNextEdge->_v2 + offset2 + dir2 * hugDistance;
    ZeroVector3 ip1, ip2;
    ZeroRayRayDistance(o1A, o1B, o2A, o2B, ip1, ip2);
    outPoint = ip2;
}

bool CAICellEdge::VerticalPlaneIntersectLineSegment(const ZeroVector3 &a, const ZeroVector3 &b, ZeroVector3 &outIP) {
    const ZeroPlane kPlane(_v1, _v2, ZeroVector3(_v1.x, _v1.y + 2.0f, _v1.z));
    const ZeroVector3 d = b - a;
    const float along = (0.0f - d.z) * kPlane.z + (0.0f - d.y) * kPlane.y + (0.0f - d.x) * kPlane.x;
    if (Zero_abs(along) <= 0.001f)
        return false;
    const float t = kPlane.Evalue(a) / along;
    if (t < 0.0f || t > 1.0f)
        return false;
    outIP = a + d * t;
    return true;
}

CAICellEdge::CAICellEdge(const CAICellEdge &__that) {
    _v1 = __that._v1;
    _v2 = __that._v2;
    _pParentCell = __that._pParentCell;
    _pOtherCell = __that._pOtherCell;
    _Index = __that._Index;
    _OtherEdgeIndex = __that._OtherEdgeIndex;
    _pCoverZone = __that._pCoverZone;
    _Name = __that._Name;
    _Rating = __that._Rating;
    _typeBits = __that._typeBits;
    _typeParm = __that._typeParm;
    _BlockedGroup = __that._BlockedGroup;
}

unsigned short CAICellEdge::GetTypeBits() {
    return _typeBits;  // inlined
}

float CAICellEdge::GetTypeParm() {
    return _typeParm;  // inlined
}

bool CAICellEdge::IsClosed() {
    return !_pOtherCell || (!IsDoor() && _typeBits != 0);  // inlined
}

bool CAICellEdge::IsWindow() {
    return (_typeBits & AICellEdge::WINDOW) != 0;  // inlined
}

bool CAICellEdge::IsDoor() {
    return (_typeBits & AICellEdge::DOOR_MASK) != 0;  // inlined
}

bool CAICellEdge::IsStairs() {
    return (_typeBits & AICellEdge::STAIRS) != 0;  // inlined
}

bool CAICellEdge::IsWorldEdge() {
    return (_typeBits & AICellEdge::WORLDEDGE) != 0;  // inlined
}

bool CAICellEdge::IsCover() {
    return (_typeBits & AICellEdge::COVER) != 0;  // inlined
}

bool CAICellEdge::IsCornerLink() {
    return (_typeBits & AICellEdge::CORNERLINK) != 0;  // inlined
}

bool CAICellEdge::IsBreachable() {
    return (_typeBits & AICellEdge::BREACHABLE) != 0;  // inlined
}

bool CAICellEdge::IsExit() {
    return (_typeBits & AICellEdge::DOOR_EXIT) != 0;  // inlined
}

bool CAICellEdge::IsHumanBlocked() {
    return (_typeBits & AICellEdge::HUMANBLOCKED) != 0;  // inlined
}

void CAICellEdge::SetHumanBlocked(bool b) {
    _typeBits = b ? _typeBits | AICellEdge::HUMANBLOCKED : _typeBits & ~AICellEdge::HUMANBLOCKED;  // inlined
}

bool CAICellEdge::IsCubbyHole() {
    return (_typeBits & AICellEdge::CUBBYHOLE) != 0;  // inlined
}

void CAICellEdge::SetCubbyHole(bool b) {
    _typeBits = b ? _typeBits | AICellEdge::CUBBYHOLE : _typeBits & ~AICellEdge::CUBBYHOLE;  // inlined
}

bool CAICellEdge::IsForceCorner(bool hiV) {
    return (_typeBits & (hiV ? AICellEdge::CORNER_HI : AICellEdge::CORNER_LO)) != 0;  // inlined
}

bool CAICellEdge::IsForceNotCorner(bool hiV) {
    return (_typeBits & (hiV ? AICellEdge::CORNER_NOT_HI : AICellEdge::CORNER_NOT_LO)) != 0;  // inlined
}

bool CAICellEdge::IsNoOrder() {
    return (_typeBits & AICellEdge::NOORDER) != 0;  // inlined
}

bool CAICellEdge::AvoidHiOnly() {
    UNPORTED_RETURN("CAICellEdge::AvoidHiOnly", bool);  // inlined
}

bool CAICellEdge::AvoidLoOnly() {
    UNPORTED_RETURN("CAICellEdge::AvoidLoOnly", bool);  // inlined
}

bool CAICellEdge::HasAvoidHints() {
    UNPORTED_RETURN("CAICellEdge::HasAvoidHints", bool);  // inlined
}

void CAICellEdge::Open() {
    UNPORTED("CAICellEdge::Open");  // inlined
}

void CAICellEdge::Close() {
    UNPORTED("CAICellEdge::Close");  // inlined
}

bool CAICellEdge::IsOpened() {
    UNPORTED_RETURN("CAICellEdge::IsOpened", bool);  // inlined
}

ZeroVector3 &CAICellEdge::GetV1() {
    return _v1;  // inlined
}

ZeroVector3 &CAICellEdge::GetV2() {
    return _v2;  // inlined
}

unsigned char CAICellEdge::GetIndex() {
    return _Index;  // inlined
}

CAICell *CAICellEdge::GetOtherCell() {
    return _pOtherCell;  // inlined
}

unsigned char CAICellEdge::GetOtherIndex() {
    return _OtherEdgeIndex;  // inlined
}

bool CAICellEdge::IsDynamic() {
    return false;
}

CCoverZone *CAICellEdge::GetCoverZone() {
    return _pCoverZone;  // inlined
}

void CAICellEdge::SetOtherCell(CAICell *value) {
    _pOtherCell = value;  // inlined
}

void CAICellEdge::SetParentCell(CAICell *value) {
    _pParentCell = value;  // inlined
}

void CAICellEdge::SetRating(float value) {
    _Rating = value;  // inlined
}

void CAICellEdge::SetIndex(unsigned char value) {
    _Index = value;  // inlined
}

void CAICellEdge::SetOtherIndex(unsigned char value) {
    _OtherEdgeIndex = value;  // inlined
}

void CAICellEdge::SetV1(ZeroVector3 value) {
    _v1 = value;  // inlined
}

void CAICellEdge::SetV2(ZeroVector3 value) {
    _v2 = value;  // inlined
}

void CAICellEdge::SetCoverZone(CCoverZone *value) {
    _pCoverZone = value;  // inlined
}

void CAICellEdge::SetWorldEdge(bool b) {
    _typeBits = b ? _typeBits | AICellEdge::WORLDEDGE : _typeBits & ~AICellEdge::WORLDEDGE;  // inlined
}

void CAICellEdge::SetWall(bool) {
    UNPORTED("CAICellEdge::SetWall");  // inlined
}

CRC CAICellEdge::GetName() {
    return _Name;  // inlined
}

void CAICellEdge::SetName(CRC value) {
    _Name = value;  // inlined
}

void CAICellEdge::SetBlockedGroup(CRC value) {
    _BlockedGroup = value;  // inlined
}

CRC CAICellEdge::GetBlockedGroup() {
    return _BlockedGroup;  // inlined
}

bool CAICellEdge::operator>(const CAICellEdge &kOther) const {
    return _Rating > kOther._Rating;
}

bool CAICellEdge::IsPortal() {
    return IsStairs() || IsDoor();
}

bool CAICellEdge::IsLowCover() {
    return IsCover() && _typeParm < 1.1f;
}

bool CAICellEdge::IsMedCover() {
    return IsCover() && _typeParm < 9.9f && _typeParm > 1.0f;
}

bool CAICellEdge::IsHighCover() {
    return IsCover() && _typeParm >= 10.0f;
}

bool CAICellEdge::IsLowerCover() {
    return IsLowCover() || IsMedCover();
}

bool CAICellEdge::IsLowerCoverOrWindow() {
    return IsLowerCover() || IsWindow();
}

bool CAICellEdge::IsParent(CAICell *c) {
    return _pParentCell == c;
}

float CAICellEdge::GetLength() {
    return _v1.Distance(_v2);
}

ZeroVector3 CAICellEdge::GetEdgeVector() {
    return fswth::Normalize(_v2 - _v1);
}

ZeroVector3 CAICellEdge::GetNormal() {
    const ZeroVector3 v = GetEdgeVector();
    return ZeroVector3(0.0f - v.z, 0.0f, v.x);
}

}  // namespace fswth
