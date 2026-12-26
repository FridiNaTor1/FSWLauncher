#include "fswth/hud/hud_indicators/HUDRadialMenu.h"

#include <algorithm>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/camera/CameraDebugVehicle.h"
#include "fswth/hud/HUD.h"
#include "fswth/hud/designators/CHUDDesignatorManager.h"
#include "fswth/hud/dpadguide/CHUDDPad.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_indicators/HUDRadialPrototypeManager.h"
#include "fswth/hud/hud_util/CHUDTexGroups.h"
#include "fswth/hud/hud_util/HUDIconManager.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/input/InputCallbackManager.h"
#include "fswth/input/InputSysDefs.h"
#include "fswth/input/InputSysManager.h"
#include "fswth/input/InputSysMapDescription.h"
#include "fswth/input/InputSysMapManager.h"
#include "fswth/input/InputSysMouse.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector2.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UICompass.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/ui/menusystem/CMenuSystem.h"
#include "fswth/utility/SmoothCD.h"

namespace fswth {

float RADIAL_FADE_OUT_TIME = 0.65f;
local_players::PerPlayer<HUDRadialMenu> g_HUDRadialMenu;

// Four arrows around the middle, each with a picture and a text per state (THUDRadialImage)
bool HUDRadialMenu::Setup() {
    if (_bInitialized)
        return false;
    static const ZeroPoint<float> DIRS[DIR_NUM_DIRS] = {{0.0f, -1.0f}, {0.0f, 1.0f}, {-1.0f, 0.0f}, {1.0f, 0.0f}};
    static const int JUSTIFY[DIR_NUM_DIRS] = {0x1042, 0x1012, 0x1024, 0x1021};
    // One arrow turned four ways
    static ZeroPoint<float> s_uvs[DIR_NUM_DIRS][4] = {
        {{1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f}},
        {{0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}},
        {{1.0f, 1.0f}, {0.0f, 1.0f}, {0.0f, 0.0f}, {1.0f, 0.0f}},
        {{0.0f, 0.0f}, {1.0f, 0.0f}, {1.0f, 1.0f}, {0.0f, 1.0f}},
    };
    const ZeroColor colors[HUD_RI_NUM_IMAGES] = {
        ZeroColor(0xe2, 0x8a, 0x0c, 0xff), ZeroColor(0x60, 0x60, 0x60, 0x60), ZeroColor(0xc8, 0xc8, 0xc8, 0xc8),
        ZeroColor(0x0c, 0x8a, 0xe2, 0xff),
    };
    const ZeroVideo *pVideo = ZeroVideo::GetVideo();
    const ZeroPoint<float> center(static_cast<float>(pVideo->_Width) * 0.5f,
            static_cast<float>(pVideo->_Height) * 0.5f);
    for (int i = 0; i < HUD_RI_NUM_IMAGES; i++) {
        HUDStandardIcon &icon = _CenterImages[i];
        icon.SetDisplayType(i == HUD_RI_SELECTED ? HUD_DPAD_ICON_DIR_CENTER : HUD_RADIAL_CENTER);
        icon.SetManagedIcon(false);
        icon.SetScreenPos(center);
        icon.SetScreenDims(ZeroPoint<float>(24.0f, 24.0f));
        icon._Icon._Color = colors[i];
        icon.SetVisible(true);
        icon.SetRenderOrder(63);
    }
    const CRC font("MyriadWebBold14");
    _CenterText.SetManagedIcon(false);
    _CenterText.SetScreenPos(center);
    _CenterText._Icon._Color = ZeroColor(0xff, 0xff, 0xff, 0xff);
    _CenterText.SetVisible(true);
    _CenterText.SetUseTextLabel(true);
    _CenterText.SetTextLabel("Exit", font);
    _CenterText.SetRenderOrder(64);
    for (int dir = 0; dir < DIR_NUM_DIRS; dir++) {
        for (int i = 0; i < HUD_RI_NUM_IMAGES; i++) {
            HUDStandardIcon &icon = _Images[dir][i];
            icon.SetDisplayType(i == HUD_RI_SELECTED ? HUD_RADIAL_ARROW_ACTIVE : HUD_RADIAL_ARROW);
            icon.SetManagedIcon(false);
            icon.SetScreenPos(ZeroPoint<float>(center.x + DIRS[dir].x * 12.0f, center.y + DIRS[dir].y * 12.0f));
            icon.SetScreenDims(ZeroPoint<float>(32.0f, 32.0f));
            icon._Icon._Color = colors[i];
            icon.SetVisible(true);
            icon.SetUVs(s_uvs[dir], false);
            icon.SetJustifyFlags(JUSTIFY[dir]);
            icon.SetRenderOrder(i == HUD_RI_SELECTED ? 64 : 63);

            HUDStandardIcon &text = _Text[dir][i];
            text.SetManagedIcon(false);
            text.SetScreenPos(ZeroPoint<float>(center.x + DIRS[dir].x * 44.0f, center.y + DIRS[dir].y * 44.0f));
            text._Icon._Color = colors[i];
            text.SetVisible(true);
            text.SetUseTextLabel(true);
            text.SetJustifyFlags(JUSTIFY[dir]);
            text.SetRenderOrder(64);
        }
    }
    Reset();
    _bEnabled = false;
    _bReEnabled = false;
    for (DirInfo &info : _aDirInfo)
        info._text.Set("");
    g_InputSysManager->SetupCapture(_InputCapture, CRC("RADIAL_MENU"), InputDigitalEventCallback, InputTickCallback,
            InputAnalogEventCallback);
    _bInitialized = true;
    _fadeOutAlpha = 0.0f;
    _fadeOutVel = 0.0f;
    _desiredDirCount = 0;
    _eDesiredDir = DIR_CENTER;
    return true;
}

void HUDRadialMenu::Cleanup() {
    for (int dir = 0; dir < DIR_NUM_DIRS; dir++) {
        for (int i = 0; i < HUD_RI_NUM_IMAGES; i++) {
            _Images[dir][i].Cleanup();
            _Text[dir][i].Cleanup();
        }
    }
    for (HUDStandardIcon &icon : _CenterImages)
        icon.Cleanup();
    _CenterText.Cleanup();
    Clear();
}

void HUDRadialMenu::Update(float dt) {
    _bDirChange = false;
    _bReEnabled = false;
    if (!_bVisible && _fadeOutAlpha > 0.01f)
        _fadeOutAlpha = SmoothCD(_fadeOutAlpha, 0.0f, _fadeOutVel, RADIAL_FADE_OUT_TIME, dt);
    if (!_bEnabled)
        return;
    if (_desiredDirCount > 0 && --_desiredDirCount == 0) {
        SetCurrentDir(_eDesiredDir);
        _eDesiredDir = DIR_CENTER;
    }
    _fTimeSinceSelect += dt;
    if (_bVisible)
        _fTimeDisplayed += dt;
    _TimeSinceEnabled += dt;
    if (!_bVisible && _TimeSinceEnabled >= 0.5f && !_Prototype->_bOpenLocked)
        SetVisible(true);

    bool bClose = _Prototype && _Prototype->_pEnterCB && !_Prototype->_pEnterCB(_Prototype);
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    CAIActor *pActor = pViewed ? pViewed->_pActor : nullptr;
    if (!bClose && pActor) {
        CAISoldier *pSoldier = pActor->GetSoldierPtr();
        CAITeam *pTeam = pSoldier ? pSoldier->GetTeam() : nullptr;
        bClose = pTeam && CCinematicManager::Get().AreControlsLocked(pTeam);
        if (!bClose)
            if (CAITeam *pActorTeam = pActor->GetTeam())
                bClose = !pActorTeam->_bAllowOrders || g_HUD->GetNonRootTeam()->IsBusyAtomic(true);
    }
    if (bClose) {
        SetEnable(false);
        g_HUDStateMachine->SetDefaultState();
        return;
    }
    for (int dir = 0; dir < DIR_NUM_DIRS; dir++) {
        DirInfo &info = _aDirInfo[dir];
        if (!info._bEnabled)
            info._fUpSize -= dt * 10.0f;
        info._fUpSize += info._bCurrent ? dt * 200.0f : -(dt * 10.0f);
        info._fUpSize = std::clamp(info._fUpSize, 0.0f, 1.0f);
    }
}

void HUDRadialMenu::Render(ZeroCamera *pCam) {
    if (!pCam || (!_bVisible && _fadeOutAlpha <= 0.01f))
        return;
    const float select = _fTimeSinceSelect * 4.0f;
    for (int dir = 0; dir < DIR_NUM_DIRS; dir++) {
        const DirInfo &info = _aDirInfo[dir];
        int image;
        if (info._bCurrent)
            image = HUD_RI_SELECTED;
        else if (info._bEnabled)
            image = HUD_RI_DESELECTED;
        else if (info._text.GetLength() > 0)
            image = HUD_RI_DISABLED;
        else
            continue;
        float alpha = 1.0f;
        if (_bVisible) {
            if (_fTimeSinceSelect < 0.25f) {
                alpha -= info._bCurrent ? select * select * select : select;
                if (alpha <= 0.01f)
                    continue;
            } else if (!_bEnabled) {
                continue;
            }
        } else {
            alpha = info._bCurrent ? _fadeOutAlpha : _fadeOutAlpha * _fadeOutAlpha * _fadeOutAlpha;
            if (alpha <= 0.01f)
                continue;
        }
        for (HUDStandardIcon *pIcon : {&_Images[dir][HUD_RI_DESELECTED], &_Images[dir][image], &_Text[dir][image]}) {
            pIcon->SetAlpha(alpha);
            pIcon->Submit();
        }
    }
}

void HUDRadialMenu::SetDirText(HUDRadialMenu::Direction eDir, const wchar *pszText) {
    _aDirInfo[eDir]._text.Set("");
    if (pszText)
        _aDirInfo[eDir]._text.Set(pszText);
    // The middle has a text of its own
    if (eDir >= DIR_NUM_DIRS)
        return;
    for (HUDStandardIcon &text : _Text[eDir])
        text.SetTextLabel(pszText, CRC("MyriadWebBold14"));
}

void HUDRadialMenu::SetDirEnable(HUDRadialMenu::Direction eDir, bool bEnabled) {
    _aDirInfo[eDir]._bEnabled = bEnabled;
}

void HUDRadialMenu::SetEnable(bool bEnabled) {
    if (bEnabled == _bEnabled && !_bReEnabled)
        return;
    if (bEnabled && _Prototype->_bOpenLocked && (_Prototype->_bDefaultLocked || !_bMonitorButton))
        return;
    const bool bReEnabled = _bReEnabled;
    _bReEnabled = false;
    _bEnabled = bEnabled;
    if (bEnabled) {
        _bInputFrameLock = true;
        Reset();
        Enter();
        _TimeSinceEnabled = 0.0f;
        if (!_bReEnabled)
            g_InputSysManager->_PrimaryCaptureQueue.SetFocus(&_InputCapture);
        _InputCapture.SetWaitForClearFlags(true);
        _fadeOutAlpha = 0.0f;
        _fadeOutVel = 0.0f;
    } else {
        g_InputSysManager->_PrimaryCaptureQueue.ReleaseFocus(&_InputCapture);
        g_HUDIconManager->_bEnable = true;
        CHUDDesignatorManager::Get()._bZoom = false;
        CHUDDPad::Get()._hide = false;
        CUICompass::Get()._bEnable = true;
        if (_bVisible) {
            _fadeOutAlpha = 1.0f;
            _fadeOutVel = 0.0f;
        }
        SetVisible(false);
        Exit();
    }
    _bReEnabled = bReEnabled;
}

void HUDRadialMenu::SetVisible(bool bVisible) {
    if (_bVisible == bVisible)
        return;
    _bVisible = bVisible;
    _fTimeDisplayed = 0.0f;
}

void HUDRadialMenu::Reset() {
    for (int dir = 0; dir < DIR_NUM_DIRS; dir++) {
        DirInfo &info = _aDirInfo[dir];
        info._bCurrent = false;
        info._fUpSize = 0.0f;
        info._bEnabled = false;
        info._pActionList = nullptr;
        SetDirText(static_cast<Direction>(dir), u"");
    }
    DirInfo &center = _aDirInfo[DIR_CENTER];
    center._bCurrent = true;
    center._bEnabled = true;
    center._fUpSize = 0.0f;
    center._pActionList = nullptr;
    center._text.Set("Exit");
    _bStickHasBeenInCenter = false;
    _bStickCenterWait = true;
    _eCurrentDir = DIR_CENTER;
    _DefaultDir = DIR_CENTER;
    _eDesiredDir = DIR_CENTER;
    _desiredDirCount = 0;
    _fTimeDisplayed = 0.0f;
    _fTimeSinceSelect = 100000.0f;
    _TimeSinceEnabled = 0.0f;
    for (auto &texts : _Text) {
        for (HUDStandardIcon &text : texts) {
            text._Icon._pTexGroup = CHUDTexGroups::Get().GetTexGroup(DISPLAY_TYPE_NONE);
            text.SetShadow(false);
        }
    }
}

void HUDRadialMenu::SetDesiredDir(HUDRadialMenu::Direction eDir) {
    if (_eDesiredDir == eDir)
        return;
    _eDesiredDir = eDir;
    _desiredDirCount = 2;
}

void HUDRadialMenu::SetCurrentDir(HUDRadialMenu::Direction eDir) {
    _eCurrentDir = eDir;
    for (DirInfo &info : _aDirInfo)
        info._bCurrent = false;
    if (eDir >= 0 && eDir < DIR_NUM_DIRS_INCL_CENTER)
        _aDirInfo[eDir]._bCurrent = true;
}

// The button that opened the menu selects when it is let go
static const int SELECT_LOGICAL_ID = 0x31;

void HUDRadialMenu::SetButtonID(InputMap *pMap, int PhysicalID, int DeviceID) {
    if (InputMapDigitalItem *pItem = InputSysMapManager::FindDigitalItem(_InputCapture._pInputMap, SELECT_LOGICAL_ID)) {
        pItem->_DeviceIndex = static_cast<unsigned char>(DeviceID);
        pItem->_PhysicalID = static_cast<unsigned short>(PhysicalID);
    }
    _bInputFrameLock = true;
}

bool HUDRadialMenu::IsDirEnabled(HUDRadialMenu::Direction eDir) {
    return _aDirInfo[eDir]._bEnabled;
}

void HUDRadialMenu::UserSelectDir(HUDRadialMenu::Direction Dir) {
    if (Dir != _eCurrentDir && !_Prototype->_bOpenLocked) {
        const bool bSelectAtOnce = _bMonitorButton && _SelectionMode == 1;
        if (bSelectAtOnce && Dir == DIR_CENTER)
            return;
        if (Dir != DIR_CENTER)
            SetVisible(true);
        if (_aDirInfo[Dir]._bEnabled && !_bDirChange) {
            const Direction previous = _eCurrentDir;
            SetDesiredDir(Dir);
            if (bSelectAtOnce)
                g_HUDRadialMenu->ExecuteRadialActionList(CRC("Select"), 0, 0, 0);
            if (previous != _eCurrentDir)
                UIPlaySound(UI_SELECT_SOUND);
        }
    }
    _bDirChange = true;
}

void HUDRadialMenu::RequestDefaultDir(HUDRadialMenu::Direction Dir) {
    _DefaultDir = Dir;
}

void HUDRadialMenu::Clear() {
    _eCurrentDir = DIR_CENTER;
    _DefaultDir = DIR_CENTER;
    _bEnabled = false;
    _bMonitorButton = true;
    _bInitialized = false;
    _bStickHasBeenInCenter = false;
    _bVisible = false;
    _TimeSinceEnabled = 0.0f;
    _fTimeDisplayed = 0.0f;
    _SelectionMode = 0;
    _bDirChange = false;
}

void HUDRadialMenu::ExecuteRadialActionList(CRC selectionType, int PhysicalID, int DeviceID, int LogicalID) {
    const bool bAlt1 = selectionType == CRC("Alt1"), bAlt2 = selectionType == CRC("Alt2");
    if ((_bVisible || !_Prototype->_bDefaultLocked) && (!(bAlt1 || bAlt2) || !_Prototype->_bAltLocked)) {
        const Direction dir = _bVisible ? _eCurrentDir : _DefaultDir;
        _eCurrentDir = dir;
        _aDirInfo[DIR_CENTER]._bCurrent = false;
        _aDirInfo[dir]._bCurrent = true;
        if (dir == DIR_CENTER) {
            Cancel();
            return;
        }
        // An action may open the next menu and with it change the lists
        RadialAction (RadialPrototype::*pSelectList)[8] = bAlt1 ? &RadialPrototype::_SelectAlt1ActionList :
                bAlt2 ? &RadialPrototype::_SelectAlt2ActionList : &RadialPrototype::_SelectActionList;
        for (int i = 0; i < 8; i++) {
            const RadialAction &action = (_Prototype->*pSelectList)[i];
            if (auto pAction = GetInputCallback(action._action))
                pAction(PhysicalID, DeviceID, LogicalID, action._param, false, 0.0f);
        }
        for (int i = 0; i < 8; i++) {
            const RadialAction *pActionList = _aDirInfo[dir]._pActionList;
            if (auto pAction = pActionList ? GetInputCallback(pActionList[i]._action) : nullptr)
                pAction(PhysicalID, DeviceID, LogicalID, pActionList[i]._param, false, 0.0f);
        }
        if (_bReEnabled)
            return;
    }
    SetEnable(false);
}

void HUDRadialMenu::Enter() {
    _Prototype = g_HUDRadialMenu->_Prototype;
    if (_Prototype && _Prototype->_pEnterCB && !_Prototype->_pEnterCB(_Prototype)) {
        SetEnable(false);
        return;
    }
    const bool bToggle = _Prototype->_Mode == RADIAL_MODE_TOGGLE;
    g_HUDRadialMenu->_bMonitorButton = !bToggle;
    g_HUDRadialMenu->SetVisible(bToggle);
    _eCurrentDir = _DefaultDir;
    _aDirInfo[_DefaultDir]._bCurrent = true;
    CSoundEngine::Get().Play(UI_SELECT_SOUND);
}

void HUDRadialMenu::Exit() {
    if (_Prototype && _Prototype->_pExitCB)
        _Prototype->_pExitCB(_Prototype);
}

void HUDRadialMenu::Cancel() {
    if (_Prototype->_pCancelCB)
        _Prototype->_pCancelCB(_Prototype);
}

void HUDRadialMenu::Toggle() {
    RadialPrototype *pPrototype = HUDRadialPrototypeManager::Get().GetPrototype(_Prototype->_ToggleRadial);
    if (!pPrototype)
        return;
    _Prototype = pPrototype;
    Reset();
    Enter();
}

void HUDRadialMenu::InputDigitalEventCallback(InputEventDigital &Event) {
    const InputLogicalDigital &item = Event._pCapture->_LogicalDigital[Event._DigitalID];
    if (Event._Type & item._Event) {
        bool (*pTest)() = InputCallbackManager::Get().GetTestActionCB(item._Action);
        if (pTest && pTest() && g_LogicalDigitalIDMap[Event._DigitalID]._fn)
            Event._bChanged = g_LogicalDigitalIDMap[Event._DigitalID]._fn(Event._PhysicalID, Event._DeviceID,
                    Event._DigitalID, item._Param, false, 0.0f);
    }
    if (!(Event._Type & INPUT_EVENT_DIGITAL_DOWN))
        return;
    if (Event._DigitalID == 0x54)
        CMenuSystem::Get()._MenuRequest = CMenuSystem::REQUEST_PAUSE_MENU;
    else if (Event._DigitalID == 0x55 && g_HUD->_SpectatorMode == HUD_SPECTATOR_MODE_NONE)
        CHUDCmd::Get().RequestReportingMode();
}

void HUDRadialMenu::InputAnalogEventCallback(InputEventAnalog &Event) {
    const InputLogicalAnalog &item = Event._pCapture->_LogicalAnalog[Event._AnalogID];
    const float value = static_cast<float>(item._Value) * mission_mouse::AxisScale(Event._DeviceID);
    bool (*pTest)() = InputCallbackManager::Get().GetTestActionCB(item._Action);
    if (pTest && pTest() && g_LogicalAnalogIDMap[Event._AnalogID]._fn)
        g_LogicalAnalogIDMap[Event._AnalogID]._fn(Event._PhysicalID, Event._DeviceID, Event._AnalogID, item._Param,
                true, value);
}

void HUDRadialMenu::InputTickCallback(unsigned int dtMS) {
    mission_mouse::UpdateRadial();
    if (g_HUDRadialMenu->_bInputFrameLock || !g_HUDRadialMenu->_bMonitorButton ||
            g_InputSysManager->_LogicalDigital[SELECT_LOGICAL_ID]._bWaitForClear) {
        g_HUDRadialMenu->_bInputFrameLock = false;
        return;
    }
    g_HUDRadialMenu->ExecuteRadialActionList(CRC("Select"), 0, 0, 0);
}

void HUDRadialMenu::DeselectDir(HUDRadialMenu::Direction eDir) {
    if (_eCurrentDir != eDir)
        return;
    _aDirInfo[eDir]._bCurrent = false;
    _eCurrentDir = DIR_CENTER;
}

bool HUDRadialMenu::IsValid() const {
    return _bInitialized;  // inlined
}

void HUDRadialMenu::SetDirChoice(HUDRadialMenu::Direction, unsigned int) {
    UNPORTED("HUDRadialMenu::SetDirChoice");  // inlined
}

void HUDRadialMenu::SetDirActionList(HUDRadialMenu::Direction eDir, RadialAction *pActionList) {
    _aDirInfo[eDir]._pActionList = pActionList;  // inlined
}

void HUDRadialMenu::SetDefaultDir(HUDRadialMenu::Direction value) {
    _DefaultDir = value;  // inlined
}

void HUDRadialMenu::SetReEnable(bool value) {
    _bReEnabled = value;  // inlined
}

bool HUDRadialMenu::GetEnable() const {
    return _bEnabled;  // inlined
}

bool HUDRadialMenu::GetVisible() const {
    return _bVisible;  // inlined
}

void HUDRadialMenu::SetButtonMonitor(bool value) {
    _bMonitorButton = value;  // inlined
}

bool HUDRadialMenu::GetButtonMonitor() {
    return _bMonitorButton;  // inlined
}

bool HUDRadialMenu::IsButtonMonitor() const {
    return _bMonitorButton;  // inlined
}

bool HUDRadialMenu::SetSelectionMode(int) {
    UNPORTED_RETURN("HUDRadialMenu::SetSelectionMode", bool);  // inlined
}

int HUDRadialMenu::GetSelectionMode() const {
    return _SelectionMode;  // inlined
}

void HUDRadialMenu::SetPrototype(RadialPrototype *value) {
    _Prototype = value;  // inlined
}

RadialPrototype *HUDRadialMenu::GetPrototype() {
    return _Prototype;  // inlined
}

void HUDRadialMenu::RenderPart(ZeroCamera *, int, HUDRadialMenu::THUDRadialImage, const ZeroVector2 &,
        const ZeroVector2, float) {
    UNPORTED("HUDRadialMenu::RenderPart");  // inlined
}

void HUDRadialMenu::RenderChoice(ZeroCamera *, HUDRadialMenu::Direction, HUDRadialMenu::THUDRadialImage,
        const ZeroVector2 &, const ZeroVector2, float) {
    UNPORTED("HUDRadialMenu::RenderChoice");  // inlined
}

InputEventAnalog::InputEventAnalog(int physicalID, int deviceID, unsigned short analogID, InputCapture *capture) :
    _PhysicalID(physicalID), _DeviceID(deviceID), _AnalogID(analogID), _pCapture(capture) {}

InputEventAnalog::InputEventAnalog() : InputEventAnalog(0, 0, 0, nullptr) {}

HUDRadialMenu::HUDRadialMenu()
    : _aDirInfo(), _fTimeSinceSelect(0.0f), _desiredDirCount(0), _eDesiredDir(DIR_CENTER), _bReEnabled(false),
      _bStickCenterWait(false), _bInputFrameLock(false), _fadeOutAlpha(0.0f), _fadeOutVel(0.0f), _Prototype(nullptr) {
    Clear();
}

HUDRadialMenu::~HUDRadialMenu() = default;

void HUDRadialMenu::SetDirOpts(HUDRadialMenu::Direction Dir, const wchar *Text, RadialAction *pActionList,
        bool bEnabled) {
    SetDirText(Dir, Text);
    _aDirInfo[Dir]._pActionList = pActionList;
    _aDirInfo[Dir]._bEnabled = bEnabled;
}

}  // namespace fswth
