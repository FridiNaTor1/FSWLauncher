#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CMultiplayerGameManager {
public:
    enum TMPMsgType : int {
        KILL, SNIPE, EXPLODE, TANKED, TANK_DEST,
    };

    CMultiplayerGameManager(const CMultiplayerGameManager &) = default;
    CMultiplayerGameManager();
    virtual ~CMultiplayerGameManager();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void Cleanup();
    void ResetGame();
    void Update(float fElapsedTime);
    void Render(ZeroCamera *pCamera);
    void ProcessMPSetupCommand(int32_t iMPCommand);
    void DisplayMessage(const char *pMsg);
    CGM_Explosives *AddExplosiveModule();
    CGM_KOH *AddKOHModule();
    void AddCaptureModule(int iObjectsAtStart, int iObjectsToWin, ZeroList<CRC> &startPositions, CRC, CRC, CRC, CRC,
            CRC, bool, bool, bool, CRC, CRC, CRC, CRC, CRC, bool, bool, CRC, CRC);
    CFlagObject *CreateFlagObject();
    CFlagStand *CreateFlagStand();
    CContainerObject *CreateContainerObject();
    CScoreZone *CreateScoreZone();
    CCapturableSpawnNode *CreateCapturableSpawnNode();
    CManualTriggerActivator *CreateManualTriggerActivator();
    CExplosiveObject *CreateExplosiveObject();
    CExplosiveTarget *CreateExplosiveTarget();
    CSoldierStorage *CreateSoldierStorage();
    CShadowSoldier *CreateShadowSoldier();
    CUseEmplacedWeapon *CreateUseEmplacedWeapon();
    CKOH_Hill *CreateKOH_Hill();
    CGameplayTimer *CreateGameplayTimer();
    CBaseObject *GetGameplayObject(int iID);
    CBaseObject *GetGameplayObject(CRC);
    ZeroList<CBaseObject *> &GetObjectList();
    bool CoreHasFlag(CCore *pCore);
    void DisplayPlayerKilledMsg(CCore *pKiller, CCore *pKilled);
    void DisplayPlayerSnipedMsg(CCore *pKiller, CCore *pKilled);
    void DisplayPlayerExplodedMsg(CCore *pKiller, CCore *pKilled);
    void DisplayPlayerTankedMsg(CCore *pKiller, CCore *pKilled);
    void DisplayTankDestroyedMsg(CCore *pKiller, CCore *pKilled);
    void DisplayPlayerJoinedFactionMsg(CPlayer *, CRC);
    void DisplayPlayerTakesSlotMsg(CPlayer *, CRC);
    void DisplayFlagMsg(CRC, CCore *);
    void DisplayHillMsg(CRC, CRC);
    void SetPakLoading(bool);
    void DisplayKillMsg(CCore *pKiller, CCore *pKilled, CMultiplayerGameManager::TMPMsgType msgType);
    CMultiplayerGameManager &operator=(const CMultiplayerGameManager &) = default;

    ZeroList<CMPGameModule *> _moduleList;
    ZeroList<CBaseObject *> _baseObjectList;
    char _szPublicMessage[128];
    float _fMessageDisplayCounter;
    bool _bRender;
    bool _bPakLoading;
};

}  // namespace fswth
