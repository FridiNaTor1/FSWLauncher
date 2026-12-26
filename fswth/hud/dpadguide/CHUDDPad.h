#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/hud_util/CHUDTrianglePanel.h"
#include "fswth/hud/hud_util/HUDStandardIcon.h"
#include "fswth/hud/hud_util/HudMeterIcon.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector2.h"

namespace fswth {

enum THUDDPadGuideState : int {
    HUD_DPAD_STATE_ROLES, HUD_DPAD_STATE_INDIVIDUALS, HUD_DPAD_STATE_COUNT,
};

struct HUD_VERTEX {
    ZeroVector2 _pos;
    ZeroVector2 _uv;
    ZeroColor _col;
};

class CHUDDPad {
public:
    enum TPanelLocators : int {
        eDPadLocator_N, eDPadLocator_E, eDPadLocator_S, eDPadLocator_W, eDPadPanelLocatorCount,
    };

    static CHUDDPad &Get();
    void Submit(ZeroCamera *pCam);
    void SetState(THUDDPadGuideState);
    void SetSelectedSoldier(CAISoldier::TRole role);
    CHUDDPad::TPanelLocators GetRoleLocator(CAISoldier::TRole role);
    CAISoldier::TRole GetLocatorRole(CHUDDPad::TPanelLocators locator);
    void SetTeamPanel(CHUDDPad::TPanelLocators);
    void SetSelectedIndividual(CHUDDPad::TPanelLocators dir);
    void SetSelectedIndividual(CCore *pCore, bool bAddOnFail);
    CCore *GetSelectedIndividual() const;
    CHUDDPad::TPanelLocators GetIndividual(CCore *individual) const;
    CCore *GetIndividual(CHUDDPad::TPanelLocators) const;
    void AddIndividual(CCore *pCore);
    void RemoveIndividual(CCore *pCore);
    int GetAmmoCount();
    int GetProjectileCount(CWeapon *pWeapon);
    CWeapon *GetWeapon();
    void Update(float dt, CRC);
    void Hide(bool);
    void Initialise();
    void Cleanup();
    void SetRadioActive(bool bActive, bool bPulse);
    void SetAirStrikeActive(bool bActive, bool bPulse);
    void SetSelectLocked(bool);
    bool GetSelectLocked();
    void ToggleInGroup(CCore *pCore);
    void TogglePosseOrder(CCore *pCore);
    bool IsIndividualInGroup(CCore *pCore);
    bool GetIndividualPosseHold(CCore *pCore);
    void SetIndividualPosseHold(CCore *pCore, bool bHold);
    void GetGroupList(ZeroList<CCore *> &cores);
    void SetExplosionDamageTimer(float);
    CHUDDPad();
    ~CHUDDPad();
    void UpdateTeam(CRC);
    void UpdateState(float dt);
    void UpdateInventory(float dt);
    void UpdateInfoBar(float dt);
    void UpdateIconProperties(float dt);
    void UpdateIconPulse(float dt);
    void UpdateCEMeter(float dt);
    ZeroColor GetPulseColor(const ZeroColor &start, const ZeroColor &pulse, float fTime);
    void HideIcons();
    void BuildCEMeter();

    float _Alpha;
    bool _bLastSplit;
    THUDDPadGuideState _state;
    CRC _Team;
    CRC _LastTeam;
    CHUDDPad::TPanelLocators _panelTeam;
    CHUDDPad::TPanelLocators _panelIndividual;
    CHUDDPad::TPanelLocators _lastPanel;
    bool _bSelectLocked;
    CRC _weaponIconCRC;
    struct {
        CCore *_pCore;
        TIconDisplayType _Icon;
        bool _bUsed;
        int _Alpha;
        bool _bInGroup;
        bool _bPosseHold;
    } _Individuals[4];
    float _ammoLeft;
    bool _hide;
    float _fTeamFadeTime;
    float _fTouchShift;  // of the weapon and the name, where the larger buttons of a touch screen need their place
    bool _bRadioActive;
    float _fRadioPulseTime;
    wchar _airStrikeCount[8];
    bool _bAirStrikeActive;
    float _fAirStrikePulseTime;
    HUDStandardIcon _iconBuddyTeam1Button;
    HUDStandardIcon _iconBuddyTeam2Button;
    HUDStandardIcon _iconPosseAction;
    struct {
        HUDStandardIcon _Back;
        HUDStandardIcon _Center;
        HUDStandardIcon _Name;
        HUDStandardIcon _Link;
    } _iconDirNWSE[4];
    HUDStandardIcon _iconRadio;
    HUDStandardIcon _iconAirStrike;
    HUDStandardIcon _iconAirStrikeNum;
    HUDStandardIcon _iconC4;
    HUDStandardIcon _iconInfoCapLeft;
    HUDStandardIcon _iconInfoCapRight;
    HUDStandardIcon _iconInfoCenter;
    HUDMeterIcon _iconWeapon;
    HUDStandardIcon _iconWeaponText;
    HUDStandardIcon _iconTeamText;
    HUDStandardIcon _iconAmmoText;
    HUDStandardIcon _iconActionButton;
    HUDStandardIcon _LeftBracket;
    HUDStandardIcon _RightBracket;
    HUDStandardIcon _Background;
    float _prevCE;
    float _fCE;
    float _fCEvel;
    float _fCEPulse;
    float _fCECount;
    float _fCECountVel;
    float _fExplosionDamageTimer;
    CHUDTrianglePanel _DangerFrame;
    int _DangerFrameAlpha;
    float _fPictureTime = 0.0f;  // time not yet counted in _nPictures
    int _nPictures = 0;          // of the original's 30 a second, since the last update: its fades take a step with each
    float _fUnderFireCounter;
};

extern bool g_bHACKTrainingFillAmmo;

}  // namespace fswth
