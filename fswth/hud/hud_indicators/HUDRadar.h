#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_util/HUDArray.h"
#include "fswth/hud/hud_util/HUDStandardIcon.h"
#include "fswth/libraries/zero/ZeroArea.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

enum RadarButtonType : int {
    RadarButtonInvalid, RadarButtonTeamIcon, RadarButtonVehicleIcon, RadarButtonSpawnPoint,
};
enum HUDRadarMode : int {
    HUD_RADAR_MODE_TEAM_SWITCH, HUD_RADAR_MODE_SPAWN_POINTS, HUD_RADAR_MODE_SPAWN_SELECT_UNIT,
};

class CSpawnMapNode {
public:
    CSpawnNode *_pSpawnNode;
    ZeroList<CSpawnEncounter *> _encounterList;
};

class HUDRadar {
public:
    struct CSpawnPoint;
    struct RadarButton;
    struct CSpawnPoint {
        ZeroVector3 _Pos;
        CSpawnMapNode *_pSpawnMapNode;
        int _Index;
    };
    struct RadarButton {
        RadarButton();

        ZeroPoint<float> _min;
        ZeroPoint<float> _max;
        RadarButtonType _type;
        CAITeamHandle _team;
        CCore *_pCore;
        int _spawnPointIndex;
    };

    HUDRadar(const HUDRadar &) = default;
    HUDRadar();
    ~HUDRadar();
    void Setup();
    void Cleanup();
    void Update(float dt);
    void SetSpawnBlock(bool bBlock);
    void SetEnable(bool bEnabled);
    bool GetEnable() const;
    bool GetVisible() const;
    void SetMode(HUDRadarMode Mode);
    HUDRadarMode GetMode() const;
    CAITeam *GetSelectedTeam() const;
    CCore *GetSelectedVehicleCore() const;
    HUDRadar::CSpawnPoint *GetSelectedSpawnPoint();
    void SelectTeamNearScreenCenter();
    bool ClickSelection();
    bool ChangeSelection(const ZeroVector3 &Dir);
    void SetInput(float x, float y);
    void SetZoom(bool);
    void SelectSpawnCharacter(int dir);
    int GetSelectedSpawnCharacter();
    bool SpawnSelectedCharacter();
    void SetDefaultLocked(bool);
    void SetOpenLocked(bool);
    bool GetDefaultLocked();
    bool GetOpenLocked();
    bool CanSelectSpawn();
    bool CanSpawnCharacter();
    CSpawnMapData &GetSpawnMapData();
    bool SquadsRemaining();
    bool IsCorePlayerControllable(CCore *pCore);
    void HandleAxes();
    unsigned int DetermineMaxSpawnPoints();
    void SelectInitialSpawnPoint();
    void UpdateCachedValues();
    void UpdateUnitIcons(float dt);
    void UpdateSpawnIcons(float dt);
    void UpdateEnemyIcons(float dt);
    void UpdateRadius(float dt);
    bool IsVisible(const ZeroVector3 &WorldPos);
    ZeroPoint<float> CalcScreenPos(const ZeroVector3 &WorldPos);
    void Clear();
    void SelectTeamTest(CRC);
    void SelectCore(CCore *pCore);
    HUDStandardIcon *AddBlip();
    RadarButton *AddButton(const HUDStandardIcon &icon, float right, RadarButtonType type);
    void SubmitUnit(CCore *pCore);
    void SetupIconList();
    HUDRadar &operator=(const HUDRadar &) = default;

    CCore *_pCurrentVehicleCore;
    CAITeamHandle _pSelectedTeam;
    CCore *_pSelectedVehicleCore;
    int _selectedSpawnIndex;
    bool _bEnabled;
    bool _bVisible;
    HUDRadarMode _Mode;
    bool _bPrevStickCentered;
    float _Alpha;
    float _FlashAlpha;
    bool _bFlashOn;
    float _TimeSinceEnabled;
    float _Radius;
    float _inputX;
    float _inputY;
    bool _bBlockSpawn;
    float _fBlockSpawnTimer;
    ZeroVector3 _WorldCenter;
    ZeroVector3 _Front2D;
    ZeroVector3 _Right2D;
    ZeroPoint<float> _Scale;
    HUDArray<HUDRadar::CSpawnPoint> _SpawnPointArray;
    bool _bZoom;
    HUDStandardIcon _Backdrop;
    HUDArray<HUDStandardIcon> _Blip;
    CSpawnMapData _spawnMapData;
    ZeroList<CSpawnMapCharacter> _spawnCharacterList;
    int _curCharacterSel;
    float _SmoothCDMoveVel;
    float _selectCharacterTimer;
    ZeroVector3 _selectionMoveVel;
    bool _bDefaultLocked;
    bool _bOpenLocked;
    HUDRadar::RadarButton _buttonList[32];
    int _buttonCount;
};

extern local_players::PerPlayer<HUDRadar> g_HUDRadar;

}  // namespace fswth
