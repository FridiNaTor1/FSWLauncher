#pragma once
#include "fswth/fwd.h"
#include "fswth/hud/hud_indicators/CHUDBusyIndicator.h"
#include "fswth/hud/hud_misc/CHUDRadioFlash.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/main/Messages.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

// The file's record has the matrix's alignment: two names follow it at its padded end
struct alignas(16) WLDSoldier {
    ZeroMatrix matrix;
    CRC name;
    CRC mesh;
    CRC head;
    CRC image;
    int fireteam;
    int team;
    int role;
    CRC script;
    CRC priWeapon;
    int priAmmo;
    CRC secWeapon;
    int secAmmo;
    int fragGrenades;
    int smokeGrenades;
    int maxGrenades;
    int spawnValue;
    CRC spawnPath;
    int spawnNode;
    int spawnPriority;
    int spawnDelay;
    bool active;
    bool spawnPathMandatory;
    bool noshadow;
};

class CHUDCmd {
public:
    enum : int {
        USER_TEAM_COUNT = 3,
    };
    enum TFlags : int {
        NO_FLAGS, FORM_ORIENT = 512, CURSOR_FROZEN = 1024, HIDE_DPAD_GUIDES = 2048, CINERACTIVE_MODE = 4096,
        CURSOR_LOCK_OUT = 16384,
    };

    void SetFlag(CHUDCmd::TFlags, bool);
    void ClearFlag(CHUDCmd::TFlags);
    void ToggleFlag(CHUDCmd::TFlags);
    bool IsFlag(CHUDCmd::TFlags f) const;
    static CHUDCmd &Get();
    ZeroID GetID();
    void EarlySetup();
    void InitHandlerSetup();
    void Cleanup();
    void Update(float dt);
    bool IsValid() const;
    CCore *GetViewedCore() const;
    void SetViewedCore(CCore *pCore, bool, bool bSlideTrans, bool bUpdateNetwork, bool bForce);
    CCore *GetSelectedCore() const;
    bool IsCurrTeamIncapacitated();
    CCore *GetGPSSoldier() const;
    CCore *GetCore(int Role, CAITeam *pTeam);
    CCore *GetCore(int Role);
    void SoldierSelectVO(CAISoldier *pAISoldier);
    void SetCineractiveMode(bool bCineractive);
    void CinemaTeamKillActions(CAITeam *pAITeam);
    bool RequestReportingMode();
    bool RequestObjectiveMode();
    bool RequestGPSMode();
    void SoldierEndGPS(ZeroObject *pSoldierObj);
    bool RequestReport();
    void AddThirdAssetMember(CAITeam *pAITeam, CAISoldier *pAISoldier);
    bool IsOKToOpenGrenadeCursor();
    bool IsBusyIndicatorShowing();
    bool GetStickyZoom();
    void SetStickyZoom(bool);
    CRC GetUIRoleKeyShort(CAISoldier *pAISoldier);
    CRC GetUIRoleKeyLong(CAISoldier *pAISoldier);
    CRC GetUITeamKeyShort(CAITeam *pAITeam, int index);
    CRC GetUITeamKeyLong(CAITeam *pAITeam, int index);
    float IsRequestingGPS();
    void ReportReady(bool bFlashOn);
    float GetReportDuration(int team);
    void SetReportDuration(float Duration);
    void ClearRadioLights();
    void PlayUIDenyVO(TVOMacroEventType eventType);
    void ToggleInGroup(CCore *pCore);
    void TogglePosseOrder(CCore *pCore);
    ZeroMsgHandlerResult HandleMsg(MTeamVOOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MBulletDetected &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MSoldierViewed &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MSoldierSelected &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MInteractOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MTeamReportOrder &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MFireIndirect &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MActionSetupFailed &Msg, const ZeroMsgInfo &Info);
    ZeroMsgHandlerResult HandleMsg(MAICASEVAC &Msg, const ZeroMsgInfo &Info);
    CHUDCmd(const CHUDCmd &) = default;
    CHUDCmd();
    ~CHUDCmd();
    float GetDistanceBetnTeamAndDead(CRC, ZeroVector3 &);
    void Heal(CAITeam *pTeam);
    CRC FindTeam(CAITeam *pAITeam, CAISoldier *pAISoldier);
    void CreateSoldierDescriptor(WLDSoldier &desc, CRC);
    void RemoveWeapon(CWeapon *pWeapon);
    void Wipe();
    CHUDCmd &operator=(const CHUDCmd &) = default;

    ZeroMsgHandler<CHUDCmd,MAICASEVAC> _AICASEVACHandler;
    ZeroMsgHandler<CHUDCmd,MActionSetupFailed> _ActionSetupFailedHandler;
    ZeroMsgHandler<CHUDCmd,MFireIndirect> _FireIndirectHandler;
    ZeroMsgHandler<CHUDCmd,MTeamReportOrder> _MTeamReportOrderHandler;
    ZeroMsgHandler<CHUDCmd,MInteractOrder> _MInteractOrderHandler;
    ZeroMsgHandler<CHUDCmd,MSoldierSelected> _MSoldierSelectedHandler;
    ZeroMsgHandler<CHUDCmd,MSoldierViewed> _MSoldierViewedHandler;
    ZeroMsgHandler<CHUDCmd,MBulletDetected> _MBulletDetectedHandler;
    ZeroMsgHandler<CHUDCmd,MTeamVOOrder> _MTeamVOOrderHandler;
    CHUDBusyIndicator _BusyIndicator;
    ZeroID _ID;
    int _Flags;
    CCore *_pViewedCore;
    CCore *_pGPSCore;
    CHUDRadioFlash _RadioFlash[3];
    bool _bInitialized;
    float _ReportingCooldown;
    float _ObjectiveCooldown;
    bool _bStickyZoom;
};

extern local_players::PerPlayer<float> s_HACKBlockGPSTimer;

}  // namespace fswth
