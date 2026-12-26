#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/network/CNetPlayer.h"

namespace fswth {

class CScoreUILocalPlayerData {
public:
    CScoreUILocalPlayerData();
    void ClearData();
    void InitializeFeatList();

    int _iMedalA;
    int _iMedalB;
    int _iMedalC;
    int _iMedalD;
    int _iReprimands;
    int _iRibbons;
    wchar _playerName[kNameSize];
    CScoreTarget *_pScoreTarget;
};

class CScoreUIData {
public:
    CScoreUIData(const CScoreUIData &) = default;
    CScoreUIData();
    virtual ~CScoreUIData();
    void Initialize();
    void UpdateData();
    void ClearData();
    int GetFactionCount();
    CScoreUIFaction *GetFaction(int iIndex);
    CScoreUIData &operator=(const CScoreUIData &) = default;

    CScoreUILocalPlayerData _localPlayerData;
    ZeroList<CScoreUIFaction *> _factionList;
};

class CUIScoreManager {
public:
    static CUIScoreManager &Get();
    void Init();
    void CleanUp();
    CScoreUIData &GetData();
    int GetMedalCount();
    int GetNoOfFactions();
    int GetNoOfPlayers(int factionno);
    void SetScoreOverViewHeading();
    void SetFactionName(int index);
    wchar *GetPlayerName(int factionIndex, int playerIndex);
    wchar *GetPlayerPerformance(int factionIndex, int playerIndex);
    int *GetPlayerMedal(int factionIndex, int playerIndex, int medalCat);
    int *GetPlayerRibbon(int factionIndex, int playerIndex);
    int *GetPlayerReprimand(int factionIndex, int playerIndex);
    wchar *GetPlayerKills(int factionIndex, int playerIndex);
    wchar *GetPlayerCommand(int factionIndex, int playerIndex);
    wchar *GetPlayerCover(int factionIndex, int playerIndex);
    wchar *GetPlayerFire(int factionIndex, int playerIndex);
    wchar *GetPlayerTact(int factionIndex, int playerIndex);
    wchar *GetPlayerCollateral(int factionIndex, int playerIndex);
    CUIScoreManager(const CUIScoreManager &) = default;
    CUIScoreManager();
    ~CUIScoreManager();
    CUIScoreManager &operator=(const CUIScoreManager &) = default;

    int _medalCount;
    CScoreUIData _data;
};

class CScoreUIFaction {
public:
    CScoreUIFaction(const CScoreUIFaction &) = default;
    CScoreUIFaction();
    virtual ~CScoreUIFaction();
    void Initialize(CRC);
    void UpdateData();
    void ClearData();
    CScoreUIPlayer *GetPlayer(int iIndex);
    int GetPlayerCount();
    CRC GetFactionCRC();
    CRC GetFactionDisplayName();
    wchar *GetPerformance();
    wchar *GetKills();
    wchar *GetCommand();
    wchar *GetCover();
    wchar *GetFire();
    wchar *GetTact();
    wchar *GetCollateral();
    CScoreUIFaction &operator=(const CScoreUIFaction &) = default;

    ZeroList<CScoreUIPlayer *> _playerList;
    CRC _cFactionCRC;
    CRC _cFactionDisplayName;
    int _iPerformance;
    int _iKills;
    int _iCommand;
    int _iCover;
    int _iFire;
    int _iTact;
    int _iCollateral;
    wchar _szPerformance[20];
    wchar _szKills[20];
    wchar _szCommand[20];
    wchar _szCover[20];
    wchar _szFire[20];
    wchar _szTact[20];
    wchar _szCollateral[20];
};

class CScoreUIPlayer {
public:
    CScoreUIPlayer(const CScoreUIPlayer &) = default;
    CScoreUIPlayer();
    virtual ~CScoreUIPlayer();
    void Initialize(CPlayer *pPlayer);
    void UpdateData();
    void ClearData();
    wchar *GetPlayerName();
    const CNetUserID &GetPlayerID();
    wchar *GetPerformance();
    wchar *GetKills();
    wchar *GetCommand();
    wchar *GetCover();
    wchar *GetFire();
    wchar *GetTact();
    wchar *GetCollateral();
    int *GetMedalsA();
    int *GetMedalsB();
    int *GetMedalsC();
    int *GetMedalsD();
    int *GetReprimands();
    int *GetRibbons();
    CScoreUIPlayer &operator=(const CScoreUIPlayer &) = default;

    wchar _szPlayerName[kNameSize];
    CNetUserID _playerID;
    int _iPerformance;
    int _iKills;
    int _iCommand;
    int _iCover;
    int _iFire;
    int _iTact;
    int _iCollateral;
    int _iMedalsA;
    int _iMedalsB;
    int _iMedalsC;
    int _iMedalsD;
    int _iReprimands;
    int _iRibbons;
    wchar _szPerformance[20];
    wchar _szKills[20];
    wchar _szCommand[20];
    wchar _szCover[20];
    wchar _szFire[20];
    wchar _szTact[20];
    wchar _szCollateral[20];
};

extern CUIScoreManager g_ScoreManager;

}  // namespace fswth
