#include "fswth/hud/cursors/CursorUtil.h"

#include <algorithm>
#include <cmath>

#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/UIMesh.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/physics/CHavokManager.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

namespace CursorUtil {

bool GetUnitXZ(const ZeroVector3 &Src, ZeroVector3 &Dest) {
    const float length = Src.GetLengthXZ();
    if (length < 1e-06f) {
        Dest = ZeroVector3(0.0f, 0.0f, 0.0f);
        return false;
    }
    Dest = ZeroVector3(Src.x / length, 0.0f, Src.z / length);
    return true;
}

bool LimitDist(const ZeroVector3 &Reference, ZeroVector3 &LimitMe, float MaxDist) {
    const float dx = LimitMe.x - Reference.x, dz = LimitMe.z - Reference.z;
    const float square = dx * dx + dz * dz;
    if (square <= MaxDist * MaxDist)
        return false;
    const float scale = MaxDist * Zero_invsqrt(square);
    LimitMe.x = Reference.x + dx * scale;
    LimitMe.z = Reference.z + dz * scale;
    return true;
}

bool LimitMinDist(const ZeroVector3 &Reference, ZeroVector3 &LimitMe, float MinDist) {
    const ZeroVector3 way = LimitMe - Reference;
    const float square = way.Dot(way);
    if (square >= MinDist * MinDist || square == 0.0f)
        return false;
    LimitMe = Reference + way * (MinDist * Zero_invsqrt(square));
    return true;
}

ZeroVector3 StickVelocity(const ZeroVector3 &Pos, const ZeroVector3 &CamPos, const ZeroVector3 &Right2D, float x,
        float y,
        float Scale) {
    const ZeroVector3 way = Pos - CamPos;
    const float distance = way.GetLength(), across = way.GetLengthXZ();
    const float unit = across > 0.0001f ? 1.0f / across : 1.0f;
    HUDCutDeadZone(x);
    HUDCutDeadZone(y);
    y *= (s_VertSpeedFactor * distance + s_MinVertSpeed) * Scale;
    x *= (s_HorizSpeedFactor * distance + s_MinHorizSpeed) * Scale;
    return ZeroVector3(Right2D.x * x + way.x * unit * y, 0.0f, Right2D.z * x + way.z * unit * y);
}

int PushCamera(const ZeroVector3 &Pos, const ZeroVector3 &CamPos, const ZeroVector3 &Front2D,
        const ZeroVector3 &Right2D,
        float CamZoom, bool bPush, float dt) {
    ZeroVector3 way;
    if (!GetUnitXZ(Pos - CamPos, way))
        return 2;
    const float cosine = way.Dot(Front2D);
    const float side = way.Dot(Right2D) > 0.0f ? 1.0f : -1.0f;
    if (CamZoom > 2.0f)
        CamZoom *= 2.0f;
    const float beyond = 1.0f - (1.0f - s_CursorBoundary) * (1.0f / CamZoom) - cosine;
    if (bPush && beyond > 0.0f)
        g_CameraManager->_CameraMain.Follow(
                std::clamp(side * s_CursorFactor * beyond * CamZoom, -s_CursorMaxPush, s_CursorMaxPush), 0.0f, dt);
    if (1.0f - (1.0f - s_OffscreenBoundary) * (1.0f / CamZoom) - cosine > 0.0f)
        return side > 0.0f ? 1 : -1;
    return 0;
}

bool FindGround(const ZeroVector3 &Pos, float Up, float Down, ZeroVector3 &outPos, ZeroVector3 &outNormal) {
    CHavokUtils::CCastResult result(3);
    if (!CHavokUtils::CastRay(ZeroVector3(Pos.x, Pos.y + Up, Pos.z), ZeroVector3(Pos.x, Pos.y - Down, Pos.z), result,
                HK_LAYER_RAYCAST_STATICONLY, 0))
        return false;
    outPos = result._kPoint;
    outNormal = result._kNormal;
    return true;
}

bool IsLineFree(const ZeroVector3 &From, const ZeroVector3 &To) {
    return !CHavokUtils::IsBlocked(From, To, HK_LAYER_RAYCAST_STATICONLY);
}

bool Walk(ZeroVector3 &Pos, CAICell *&pCell, ZeroVector3 &Normal, const ZeroVector3 &EndPoint, float Radius, float Step,
        bool bHideWeakCells) {
    CAICellmap &map = CAICellmap::Get();
    ZeroVector3 way(EndPoint.x - Pos.x, 0.0f, EndPoint.z - Pos.z);
    if (way.x * way.x + way.z * way.z > 2500.0f)
        way = way.GetNormalizeXZ() * 50.0f;
    ZeroVector3 pos = Pos;
    CAICell *cell = pCell;
    for (;;) {
        const bool bLast = way.x * way.x + way.z * way.z < Step * Step;
        const ZeroVector3 step = bLast ? way : way.GetNormalizeXZ() * Step;
        way -= step;
        const ZeroVector3 next(pos.x + step.x, pos.y, pos.z + step.z);
        ZeroVector3 free;
        ZeroList<ZeroVector3> list;
        if (bHideWeakCells)
            map.HideWeakCells();
        if (!map.FreeCircleFromClosedEdges(next, Radius, free, cell, &list, true, CHUDCmd::Get()._pViewedCore, true))
            free = next;
        if (bHideWeakCells)
            map.UnHideWeakCells();
        if (!FindGround(free, 1.5f, 1.5f, pos, Normal))
            return false;
        if (bHideWeakCells)
            map.HideWeakCells();
        cell = map.GetCell(pos, nullptr, 2.0f);
        if (bHideWeakCells)
            map.UnHideWeakCells();
        if (!cell)
            return false;
        if (bLast)
            break;
    }
    Pos = pos;
    pCell = cell;
    return true;
}

void SubmitStreak(const CUIAnimMesh &Mesh, ZeroColor color, ZeroMaterial *pMaterial) {
    if (Mesh._Alpha < 1.0f / 256.0f)
        return;
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->SetMatrices(&Mesh._Mat, 1);
    color.a = static_cast<unsigned char>(color.a * Mesh._Alpha);
    ZeroRenderDescriptor desc;
    desc.format = 0x10;
    desc.primitive = ZERO_PRIMITIVE_LINELIST;
    desc.vertexCount = 18;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    const auto add = [&rec](const ZeroVector3 &pos, ZeroColor c) {
        rec.AddVertexPos(pos);
        rec.AddVertexColor(c);
    };
    ZeroVector3 last(0.25f, 1.3f, 0.0f);
    add(ZeroVector3(0.0f, 0.0f, 0.0f), color);
    add(last, color);
    unsigned char alpha = static_cast<unsigned char>(Mesh._Alpha * 255.0f);
    const unsigned char fade = alpha >> 3;
    for (int i = 1; i <= 8; i++) {
        const float angle = static_cast<float>(i) * (15.0f * 0.017453292f);
        const ZeroVector3 pos(Zero_cos(angle) * 0.25f, 1.3f, Zero_sin(angle) * 0.25f);
        add(last, ZeroColor(255, 255, 128, alpha));
        alpha -= fade;
        add(pos, ZeroColor(255, 255, 128, alpha));
        last = pos;
    }
    desc.Unlock();
    pVideo->Render(desc, pMaterial);
}

}  // namespace CursorUtil

}  // namespace fswth
