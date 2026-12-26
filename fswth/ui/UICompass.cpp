#include "fswth/ui/UICompass.h"

#include <algorithm>
#include <cmath>
#include <vector>

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/CHUDObjectiveBox.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/hud/hud_util/CHUDFrame.h"
#include "fswth/hud/hud_util/CHUDUtil.h"
#include "fswth/hud/hud_util/HUDConfig.h"
#include "fswth/libraries/menu/controls/CUIFont.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRulesManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIConfig.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

const char *CUICompass::_dirs[8] = {"S", "SE", "E", "NE", "N", "NW", "W", "SW"};
[[maybe_unused]] static const char *s_CompassIconFilenames[5] = {"", "Compass_Objective",
        "Compass_ObjectiveSecondary", "Compass_ObjectiveSecondary", "Compass_Casevac"};
[[maybe_unused]] static float iconwidth = 0.035f;
[[maybe_unused]] static int s_safewidth = 64;
[[maybe_unused]] static int s_safeheight = 40;
[[maybe_unused]] static ZeroColor s_ObjectiveColor = ZeroColor(0xc02020c0);
[[maybe_unused]] static int compassoffset = 80;

static float DownedSoldierAlpha() {
    return std::cos(static_cast<float>(ZeroTime::GetSimTime()._lCurrentTime % 1000) * 0.001f * 6.28f) + 0.5f;
}

CUICompass::CUICompass()
    : _compassSize(480.0f), _compassAngle(80.0f), _compassY0(64.0f), _compassColor(s_RINameColor),
      _sradtodeg(57.295776f), _numsegments(32), _dAngle(11.25f), _invCompassA(0.0125f), _vertOffset(50.0f),
      _maxyOffset(25.0f), _curveSteps(256.0f), _invCurveSteps(0.00390625f), _bEnable(true), _SideListIcons{},
      _bUseAltText(false), _altDistStr{}, _altObjStr{} {}

void CUICompass::Setup() {
    for (int i = eOBJECTIVE; i < eCount; i++) {
        _icons[i].Cleanup();
        _icons[i].Load(CRC(s_CompassIconFilenames[i]));
    }
    _bUseAltText = false;
    _altDistStr[0] = 0;
    _altObjStr[0] = 0;
}

void CUICompass::Cleanup() {
    for (int i = eOBJECTIVE; i < eCount; i++)
        _icons[i].Cleanup();
    _bUseAltText = false;
    _altDistStr[0] = 0;
    _altObjStr[0] = 0;
}

CUICompass::~CUICompass() {}

CUICompass &CUICompass::Get() {
    static local_players::PerPlayer<CUICompass> singleton;
    return *singleton;
}

// The text and distance of the objective nearest to the middle of the view; false if there is no compass. The original
// chooses while it draws, and scripts wait for the box: a step without a picture has to choose too, and it is the
// console's camera that counts, that of the step before.
bool CUICompass::ChooseObjective(ZeroCamera *pCam) {
    CCore *const pViewed = CHUDCmd::Get()._pViewedCore;
    if (!_bEnable || !pViewed) {
        HUDObjectiveBox->Hide();
        HUDObjectiveBox->_HideDist = true;
        _ObjectiveCRC = CRC();
        return false;
    }
    const ZeroVector3 front = pCam->_WorldMtx.front___, camera = pCam->_WorldMtx.posit___;
    if (!CUIFont::GetFont(CRC("console")) || (std::fabs(front.x) < 0.0001f && std::fabs(front.z) < 0.0001f))
        return false;
    if (CRulesManager::Get()._Difficulty == DIFFICULTY_IRON)
        return true;
    const ZeroMatrix &console = CSceneManager::Get().GetConsoleCamera();
    const ZeroVector3 consoleCamera = console.posit___, consoleFront = console.front___;
    float best = -1.0f, distance = 0.0f;
    CRC description;
    for (auto *pNode = CObjectiveManager::Get()._ObjectiveList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CObjectiveManager::CObjective *pObjective = pNode->info;
        if (!pObjective->IsObjectiveActive() || pObjective->IsObjectiveSecondary() || !pObjective->CanSee(pViewed))
            continue;
        const ZeroVector3 position = pObjective->GetObjectivePos(), toObjective = position - camera;
        if (std::fabs(toObjective.x) < 0.0001f && std::fabs(toObjective.z) < 0.0001f)
            continue;
        const ZeroVector3 a = (position - consoleCamera).GetNormalizeXZ(), b = consoleFront.GetNormalizeXZ();
        const float dot = a.z * b.z + a.x * b.x;
        if (dot > HUDConfig.Float(HUD_CFG_FLT_COMPASS_OBJECTIVE_DOT_PROD) && dot > best) {
            description = pObjective->GetObjectiveShortDescription();
            best = dot;
            if (pViewed->_pActor)
                distance = (position - pViewed->_pActor->GetWorldPos()).GetLength();
        }
    }
    if (distance > 0.0001f) {
        if (description != _ObjectiveCRC) {
            HUDObjectiveBox->ShowText(LocationGetString(description));
            _ObjectiveCRC = description;
        }
        ZeroWideStrT<32> text;
        text.Printf(u"%.1fm", static_cast<double>(distance));
        HUDObjectiveBox->_HideDist = false;
        HUDObjectiveBox->ShowDistance(text.GetString());
        return true;
    }
    if (_bUseAltText) {
        HUDObjectiveBox->_HideDist = !_altDistStr[0];
        if (_altDistStr[0])
            HUDObjectiveBox->ShowDistance(_altDistStr);
        if (_altObjStr[0])
            HUDObjectiveBox->ShowText(_altObjStr);
        else
            HUDObjectiveBox->Hide();
    } else {
        HUDObjectiveBox->Hide();
        HUDObjectiveBox->_HideDist = true;
    }
    _ObjectiveCRC = CRC();
    return true;
}

void CUICompass::Render(ZeroCamera *pCam) {
    if (!ChooseObjective(pCam))
        return;
    CUIFont *pFont = CUIFont::GetFont(CRC("console"));
    const float screenWidth = pCam->viewport.width2 * 2.0f;
    const ZeroVector3 front = pCam->_WorldMtx.front___;
    _compassSize = screenWidth - static_cast<float>(compassoffset);
    const ZeroVector3 &east = CHUDGPSManager::Get()._EastVec, &north = CHUDGPSManager::Get()._NorthVec;
    const float angle = std::atan2(east.x * front.x + east.y * front.y + east.z * front.z,
            -(north.x * front.x + north.y * front.y + north.z * front.z));
    for (auto &side : _SideListIcons) {
        for (CSideIcon &icon : side) {
            icon._btaken = false;
            icon._type = eNone;
        }
    }
    CUIIcon::SetHDTVCorrectAR(true);
    RenderMarks(pCam, angle * _sradtodeg, screenWidth, pFont);
    RenderObjective(pCam);
    if (CRulesManager::Get()._Difficulty != DIFFICULTY_IRON)
        RenderDownedSoldier(pCam, front);
    RenderSideLists(pCam);
    CUIIcon::SetHDTVCorrectAR(false);
}

// A mark every 11.25 degrees, longer at every second and fourth one; the fourth ones have a letter.
void CUICompass::RenderMarks(ZeroCamera *pCam, float startAngle, float screenWidth, CUIFont *pFont) {
    static const ZeroColor BLACK(0, 0, 0, 0xff);
    const float flash = GetHUDAlpha(HUD_FLASH_COMPASS);
    struct Mark {
        float x, y, length;
        unsigned char alpha;
    };
    std::vector<Mark> marks;
    for (int i = 0; i < _numsegments; i++) {
        float angle = startAngle - static_cast<float>(i) * _dAngle;
        if (angle < -180.0f)
            angle += 360.0f;
        if (angle > 180.0f)
            angle -= 360.0f;
        if (angle < _compassAngle * -0.5f || angle > _compassAngle * 0.5f)
            continue;
        const float fade = std::cos(angle * _invCompassA * 3.1415927f);
        const float x = screenWidth * 0.5f + _invCompassA * _compassSize * angle;
        const float y = fade * _maxyOffset + _compassY0;
        const float length = i & 3 ? i & 1 ? 5.0f : 8.0f : 11.0f;
        ZeroColor color = s_RINameColor, shadow = BLACK;
        color.a = static_cast<unsigned char>(static_cast<int>(static_cast<float>(color.a) * fade * flash));
        shadow.a = static_cast<unsigned char>(static_cast<int>(static_cast<float>(shadow.a) * fade * flash));
        marks.push_back({x, y, length, color.a});
        if (!(i & 3)) {
            const char *pName = _dirs[i / 4];
            pFont->Draw(pName, static_cast<int>(x - static_cast<float>(pFont->GetWidth(pName, true, -1) / 2)),
                    static_cast<int>(y + length), color, 2, shadow, -1);
        }
    }
    if (marks.empty())
        return;
    ZeroRenderDescriptor desc;
    desc.primitive = ZERO_PRIMITIVE_LINELIST;
    desc.format = 0x11;
    desc._Codec = 0x50000;
    desc.vertexCount = static_cast<uint32_t>(marks.size() * 2);
    desc.indexCount = 0;
    ZeroVertexRecord rec;
    desc.Lock(1, rec);
    for (const Mark &mark : marks) {
        ZeroColor color = s_RINameColor;
        color.a = mark.alpha;
        rec.AddVertexPos(mark.x, mark.y, 1.0f, 1.0f);
        rec.AddVertexColor(color);
        rec.AddVertexPos(mark.x, mark.y + mark.length, 1.0f, 1.0f);
        rec.AddVertexColor(color);
    }
    desc.Unlock();
    ZeroVideo *pVideo = ZeroVideo::GetVideo();
    pVideo->SetMatrices(&GetIdentityMatrix(), 1);
    pVideo->Render(desc, CHUDFrame::s_pLineZDisableMaterial);
}

void CUICompass::RenderCurve(ZeroCamera *pCam, float screenWidth) {
    const float step = _compassAngle * 0.5f * _invCurveSteps;
    float angle = 0.0f;
    ZeroPoint<float> last(screenWidth * 0.5f, _compassY0 + _maxyOffset);
    for (int i = 0; static_cast<float>(i) < _curveSteps; i++) {
        angle += step;
        const float fade = std::cos(angle * _invCompassA * 3.1415927f);
        const ZeroPoint<float> next(_invCompassA * _compassSize * angle + screenWidth * 0.5f,
                _maxyOffset * fade + _compassY0);
        ZeroColor color = _compassColor;
        color.a = static_cast<unsigned char>(static_cast<int>(static_cast<float>(color.a) * fade));
        GraphicLine(pCam, color, last, next, -1.0f);
        GraphicLine(pCam, color, ZeroPoint<float>(screenWidth - last.x, last.y),
                ZeroPoint<float>(screenWidth - next.x, next.y), -1.0f);
        last = next;
    }
}

// The marks of all objectives, where the picture's camera sees them. Secondary ones are left out before their own icon and
// brightness could be chosen, as in the original.
void CUICompass::RenderObjective(ZeroCamera *pCam) {
    const float alpha = GetHUDAlpha(HUD_FLASH_OBJECTIVE);
    const float width = pCam->viewport.width2 * 2.0f;
    CCore *const pViewed = CHUDCmd::Get()._pViewedCore;
    const ZeroVector3 camera = pCam->_WorldMtx.posit___;
    for (auto *pNode = CObjectiveManager::Get()._ObjectiveList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CObjectiveManager::CObjective *pObjective = pNode->info;
        if (!pObjective->IsObjectiveActive() || pObjective->IsObjectiveSecondary() || !pObjective->CanSee(pViewed))
            continue;
        ZeroVector3 toObjective = pObjective->GetObjectivePos() - camera;
        if (std::fabs(toObjective.x) < 0.0001f && std::fabs(toObjective.z) < 0.0001f)
            continue;
        ZeroPoint<float> point(_compassSize, 0.0f);
        if (MapOnCompass(pCam, toObjective, point))
            DrawIcon(pCam, point, eOBJECTIVE, alpha, &s_ObjectiveColor, 2);
        else
            AddtoSideLists(point.x < width * 0.5f ? eLeft : eRight, eOBJECTIVE);
    }
}

// The squad's men who are down, and the nearest CASEVAC as soon as one of them is carried.
void CUICompass::RenderDownedSoldier(ZeroCamera *pCam, const ZeroVector3 &dir) {
    const float width = pCam->viewport.width2 * 2.0f;
    const ZeroVector3 camera = pCam->_WorldMtx.posit___;
    CFactionManager &factions = CFactionManager::Get();
    CAITeam *const pTeam = g_HUD->GetTeam();
    CRC faction;
    if (pTeam)
        if (CFaction *const pFaction = factions.GetFaction(pTeam))
            faction = pFaction->_crcFactionName;
    bool bCarried = false;
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CCore *const pCore = pNode->info;
        if (pCore->_cFaction != faction || factions.GetLocalPlayerFactionCRC() != faction ||
                !CPlayerManager::Get().IsSquadControls())
            continue;
        CAISoldier *const pSoldier = pCore->GetAISoldier();
        if (!pSoldier || !pSoldier->IsOut())
            continue;
        if (pSoldier->_pSoldier->GetSoldier() && pSoldier->_pSoldier->GetSoldier()->_bBody) {
            bCarried = true;
            continue;
        }
        ZeroVector3 toSoldier = pSoldier->GetFeetPos() - camera;
        if (std::fabs(toSoldier.x) < 0.0001f && std::fabs(toSoldier.z) < 0.0001f)
            continue;
        ZeroPoint<float> point(_compassSize, 0.0f);
        if (MapOnCompass(pCam, toSoldier, point))
            DrawIcon(pCam, point, eDOWNEDSOLDIER, DownedSoldierAlpha(), &s_RINameColor, 2);
        else
            AddtoSideLists(point.x < width * 0.5f ? eLeft : eRight, eDOWNEDSOLDIER);
    }
    if (!bCarried || !pTeam)
        return;
    CCASEVAC *const pCASEVAC = CCASEVACManager::Get().FindNearest(pTeam, camera);
    if (!pCASEVAC)
        return;
    ZeroVector3 toCASEVAC = pCASEVAC->_Position - camera;
    if (std::fabs(toCASEVAC.x) < 0.0001f && std::fabs(toCASEVAC.z) < 0.0001f)
        return;
    ZeroPoint<float> point(_compassSize, 0.0f);
    if (MapOnCompass(pCam, toCASEVAC, point))
        DrawIcon(pCam, point, eNEARESTCASEVAC, 1.0f, &s_RINameColor, 2);
    else
        AddtoSideLists(point.x < width * 0.5f ? eLeft : eRight, eNEARESTCASEVAC);
}

// Outside to the left x becomes 0, to the right destnpt keeps the caller's.
bool CUICompass::MapOnCompass(ZeroCamera *pCam, ZeroVector3 &otherdir, ZeroPoint<float> &destnpt) {
    const ZeroVector3 front = pCam->_WorldMtx.front___;
    if (std::fabs(front.x) < 0.0001f && std::fabs(front.z) < 0.0001f && std::fabs(otherdir.x) < 0.0001f &&
            std::fabs(otherdir.z) < 0.0001f)
        return false;
    float angle = (std::atan2(front.x, front.z) - std::atan2(otherdir.x, otherdir.z)) * _sradtodeg;
    if (angle < -180.0f)
        angle += 360.0f;
    if (angle > 180.0f)
        angle -= 360.0f;
    if (angle < _compassAngle * -0.5f) {
        destnpt.x = 0.0f;
        return false;
    }
    if (angle > _compassAngle * 0.5f)
        return false;
    const float halfWidth = pCam->viewport.width2, halfHeight = pCam->viewport.height2;
    const int x = static_cast<int>(halfWidth + _invCompassA * _compassSize * angle);
    const int y = static_cast<int>(_maxyOffset * std::cos(angle * _invCompassA * 3.1415927f) + _compassY0);
    const int right = static_cast<int>(halfWidth * 2.0f - static_cast<float>(s_safewidth));
    const int bottom = static_cast<int>(halfHeight * 2.0f - static_cast<float>(s_safeheight));
    destnpt.x = static_cast<float>(x < s_safewidth ? s_safewidth : std::min(x, right));
    destnpt.y = static_cast<float>(y < s_safeheight ? s_safeheight : std::min(y, bottom));
    return true;
}

// The side icons are turned: an arrow to the left (0) or to the right (1).
void CUICompass::DrawIcon(ZeroCamera *pCam, ZeroPoint<float> &position, CUICompass::TTypes type, float alpha,
        ZeroColor *pColor, int dir) {
    if (type == eNone)
        return;
    CUIIcon &icon = _icons[type];
    icon.SetPos(position.x * (0.5f / pCam->viewport.width2), position.y * (0.5f / pCam->viewport.height2));
    icon.SetDimensions(iconwidth, iconwidth);
    ZeroColor color = pColor ? *pColor : ZeroColor(0x00ffffffu);
    color.a = static_cast<unsigned char>(std::clamp(static_cast<int>(alpha * 255.0f), 0, 0xff));
    icon.SetColor(color);
    if (dir == eLeft)
        icon.Submit(pCam, 0.0f, 1.0f, 1.0f, 0.0f, true);
    else if (dir == eRight)
        icon.Submit(pCam, 1.0f, 0.0f, 0.0f, 1.0f, true);
    else
        icon.Submit(pCam, 0.0f, 1.0f, 0.0f, 1.0f, false);
}

// In the order of the types, each once.
void CUICompass::AddtoSideLists(int side, CUICompass::TTypes type) {
    CSideIcon *pIcons = _SideListIcons[side];
    for (int i = eFirst; i < eNoItems; i++) {
        if (!pIcons[i]._btaken) {
            pIcons[i]._btaken = true;
            pIcons[i]._type = type;
            return;
        }
        if (pIcons[i]._type == type)
            return;
        if (type < pIcons[i]._type && i < eFourth) {
            pIcons[i + 1]._btaken = true;
            pIcons[i + 1]._type = pIcons[i]._type;
            pIcons[i]._type = type;
            return;
        }
    }
}

void CUICompass::RenderSideLists(ZeroCamera *pCam) {
    const float width = static_cast<float>(ZeroVideo::GetVideo()->_Width);
    const ZeroPoint<float> scale = GetAspectScale();
    const float horizontal = scale.x * 60.0f, vertical = scale.y * 84.0f;
    const float flash = GetHUDAlpha(HUD_FLASH_OBJECTIVE);
    const CHUDDesignatorManager &designators = CHUDDesignatorManager::Get();
    for (int side = eLeft; side < eNoLists; side++) {
        const int first = side == eLeft ? designators._LeftSideListCount : designators._RightSideListCount;
        for (int i = eFirst; i < eNoItems; i++) {
            const CSideIcon &icon = _SideListIcons[side][i];
            if (!icon._btaken)
                continue;
            ZeroColor *pColor = nullptr;
            float alpha = 1.0f;
            switch (icon._type) {
            case eOBJECTIVE:
                pColor = &s_ObjectiveColor;
                alpha = flash;
                break;
            case eSECONDARYOBJECTIVE:
                pColor = &s_ObjectiveColor;
                alpha = flash * 0.5f;
                break;
            case eDOWNEDSOLDIER:
                pColor = &s_RINameColor;
                alpha = DownedSoldierAlpha();
                break;
            case eNEARESTCASEVAC:
                pColor = &s_RINameColor;
                alpha = flash;
                break;
            default:
                break;
            }
            ZeroPoint<float> point(side == eLeft ? horizontal : width - horizontal - iconwidth * width,
                    static_cast<float>(first - 1 + i) * 20.0f + vertical);
            DrawIcon(pCam, point, icon._type, alpha, pColor, side);
        }
    }
}

void CUICompass::RenderEnemy(ZeroCamera *pCam, const ZeroVector3 &dir) {}

bool CUICompass::GetEnable() {
    return _bEnable;  // inlined
}

void CUICompass::SetEnable(bool value) {
    _bEnable = value;  // inlined
}

void CUICompass::SetUseAltText(bool value) {
    _bUseAltText = value;  // inlined
}

void CUICompass::SetAltDistanceText(wchar *pText) {
    str::Copy(_altDistStr, pText, 128);  // inlined
}

void CUICompass::SetAltObjectiveText(wchar *pText) {
    str::Copy(_altObjStr, pText, 128);  // inlined
}

}  // namespace fswth
