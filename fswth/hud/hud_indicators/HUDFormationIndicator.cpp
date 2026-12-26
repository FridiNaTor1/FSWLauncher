#include "fswth/hud/hud_indicators/HUDFormationIndicator.h"

#include "fswth/ai/cellmap/CAICellEdge.h"
#include "fswth/hud/hud_indicators/HUDContextSensitiveDisplay.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hud_util/HUDMatrix2D.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/ui/UIConfig.h"

namespace fswth {

[[maybe_unused]] static const float OBJECT_ORIENTATION_CORRECTION = -1.5707964f;

// Three men and the team leader
void HUDFormationIndicator::Setup() {
    for (int i = 0; i < 4; i++) {
        HUDIcon &icon = _RoleIcon[i];
        icon.SetTexGroup(CHUDTexGroups::Get().GetTexGroup(static_cast<TIconDisplayType>(i == 3 ? 0x4d : 0x4e)));
        icon._RenderOrder = 3;
        g_HUDIconManager->Add(&icon);
    }
}

void HUDFormationIndicator::Cleanup() {
    Clear();
}

void HUDFormationIndicator::Update(float dt) {
    HUDLinearUpdate(_Alpha, _bVisible && _bShowFormation ? 1.0f : 0.0f, 4.0f, dt);
    for (int i = 0; i < 4; i++) {
        _RoleIcon[i]._Color = i == 3 ? s_HUDFormationTLColor : s_HUDFormationPeonColor;
        _RoleIcon[i]._Color.a = static_cast<uint8_t>(_RoleIcon[i]._Color.a * _Alpha);
    }
    if (_bVisible && !_bShowFormation)
        UpdateObjectIcon();
}

// The men from above, around the piece of cover they would take; those outside of it are pulled in.
void HUDFormationIndicator::SetLiveMarkers(const ZeroVector3 *Positions, int ArrayLen, const int *Roles) {
    if (ArrayLen > 0 && _bVisible && _bShowFormation) {
        const ZeroPoint<float> scale = GetAspectScale();
        ZeroVector2 center(0.0f, 0.0f);
        for (int i = 0; i < ArrayLen; i++) {
            center.x += Positions[i].x;
            center.y += Positions[i].z;
        }
        center.x *= 1.0f / static_cast<float>(ArrayLen);
        center.y *= 1.0f / static_cast<float>(ArrayLen);
        if (_pCellEdge)
            center = ProjectOntoEdge(center, _pCellEdge);
        const ZeroVideo *pVideo = ZeroVideo::GetVideo();
        const ZeroVector3 camFront(pVideo->_pCamera->_WorldMtx.front___);
        HUDMatrix2D matrix;
        float frontAngle;
        Calc2DWorldToScreenMat(center, ZeroVector2(camFront.x, camFront.z), matrix, frontAngle);

        const ZeroPoint<float> middle(static_cast<float>(pVideo->_Width) * HUDUtil::AtRight(s_HUDCSDPos).x * (1.0f / 640.0f),
                static_cast<float>(pVideo->_Height) * s_HUDCSDPos.y * (1.0f / 480.0f));
        for (HUDIcon &icon : _RoleIcon)
            icon._bVisible = 0;
        float farthest = 0.0f;
        for (int i = 0; i < ArrayLen; i++) {
            const int role = i == ArrayLen - 1 ? 3 : Roles[i] - 1;
            if (role < 0 || role > 3)
                continue;
            const float(&m)[3][2] = matrix._Array;
            HUDIcon &icon = _RoleIcon[role];
            icon._bVisible = 1;
            icon._Pos.x = m[0][0] * Positions[i].x + m[1][0] * Positions[i].z + m[2][0];
            icon._Pos.y = m[0][1] * Positions[i].x + m[1][1] * Positions[i].z + m[2][1];
            const float x = icon._Pos.x - middle.x, y = icon._Pos.y - middle.y;
            farthest = std::max(farthest, Zero_sqrt(x * x + y * y));
            icon._Dims.x = scale.x * s_HUDFormationIconSize;
            icon._Dims.y = scale.y * s_HUDFormationIconSize;
        }
        const float radius =
                scale.x * s_HUDFormationObjectSize * 0.5f - scale.x * s_HUDFormationIconSize * 0.5f + 6.0f;
        if (radius < farthest) {
            const float shrink = radius / farthest;
            for (HUDIcon &icon : _RoleIcon) {
                if (!icon._bVisible)
                    continue;
                icon._Pos.x = (icon._Pos.x - middle.x) * shrink + middle.x;
                icon._Pos.y = (icon._Pos.y - middle.y) * shrink + middle.y;
                icon._Dims.x *= shrink;
                icon._Dims.y *= shrink;
            }
        }
        if (_pObjectIcon) {
            const bool bFlip = _pCellEdge && _CSDType == HUD_CSD_TYPE_CORNER && !_bHighVertex;
            _pObjectIcon->_UVs[0].x = bFlip ? 1.0f : 0.0f;
            _pObjectIcon->_UVs[1].x = bFlip ? 0.0f : 1.0f;
        }
        UpdateObjectIcon();
    }
}

ZeroVector2 HUDFormationIndicator::ProjectOntoEdge(const ZeroVector2 &WorldPos, CAICellEdge *pCellEdge) {
    const float x = pCellEdge->_v2.x - pCellEdge->_v1.x, z = pCellEdge->_v2.z - pCellEdge->_v1.z;
    const float length = Zero_sqrt(x * x + z * z), scale = length == 0.0f ? 0.0f : 1.0f / length;
    const float along =
            (WorldPos.y - pCellEdge->_v1.z) * z * scale + (WorldPos.x - pCellEdge->_v1.x) * x * scale;
    return ZeroVector2(x * scale * along + pCellEdge->_v1.x, z * scale * along + pCellEdge->_v1.z);
}

void HUDFormationIndicator::Calc2DWorldToScreenMat(const ZeroVector2 &WorldPos, const ZeroVector2 &WorldFront,
        HUDMatrix2D &outWorldToScreen, float &outFrontAngle) {
    outWorldToScreen.SetTranslate(ZeroVector2(-WorldPos.x, -WorldPos.y));
    outFrontAngle = Zero_atan2(WorldFront.y, WorldFront.x);
    static const float ROTATION_CORRECTION = -1.5707964f;
    outWorldToScreen.Rotate(ROTATION_CORRECTION - outFrontAngle);
    const float scale = s_HUDFormationPelsPerMeter * GetAspectScale().x;
    for (float (&row)[2] : outWorldToScreen._Array) {
        row[0] *= scale;
        row[1] *= scale;
    }
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    outWorldToScreen._Array[2][0] += static_cast<float>(pVideo->_Width) * HUDUtil::AtRight(s_HUDCSDPos).x * (1.0f / 640.0f);
    outWorldToScreen._Array[2][1] += static_cast<float>(pVideo->_Height) * s_HUDCSDPos.y * (1.0f / 480.0f);
}

void HUDFormationIndicator::UpdateObjectIcon() {
    if (!_bVisible || !_pCellEdge || !_pObjectIcon)
        return;
    const ZeroVector3 camFront(ZeroVideo::GetVideo()->_pCamera->_WorldMtx.front___);
    const float edgeAngle =
            Zero_atan2(_pCellEdge->_v2.z - _pCellEdge->_v1.z, _pCellEdge->_v2.x - _pCellEdge->_v1.x);
    _pObjectIcon->_Orientation = edgeAngle - Zero_atan2(camFront.z, camFront.x) + OBJECT_ORIENTATION_CORRECTION;
    _pObjectIcon->_HUDJustifyFlags = _CSDType == HUD_CSD_TYPE_WINDOW ? 0x22 : 0x42;
    HUDChangeRes(HUDUtil::AtRight(s_HUDCSDPos), _pObjectIcon->_Pos, 640.0f, 480.0f);
}

void HUDFormationIndicator::Clear() {
    _pObjectIcon = nullptr;
    _pCellEdge = nullptr;
    _CSDType = HUD_CSD_TYPE_NONE;
    _Alpha = 0.0f;
    _bVisible = false;
    _bHighVertex = false;
    _bShowFormation = false;
}

HUDFormationIndicator::HUDFormationIndicator() {
    Clear();
}

}  // namespace fswth
