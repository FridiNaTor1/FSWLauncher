#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CFaction {
public:
    enum TReserveSpawning : int {
        RS_FIRST, RS_LAST, RS_NEVER,
    };

    CFaction(const CFaction &) = default;
    CFaction();
    int GetReserveCount();
    void SetReserveCount(int iNewCount);
    void ChangeReserveCount(int iDelta);
    void SetAttritionAmount(int iAmount);
    void SetAttritionDelay(float fDelay);
    void UpdateAttrition(float fElapsedTime);
    bool ReservesAvailableForSpawning();
    CFaction &operator=(const CFaction &) = default;

    CRC _cDisplayName;
    CRC _crcFactionName;
    ZeroList<CRC> _slotNames;
    bool _bUseSquadInterface;
    bool _bMoveHotDefault;
    CRC _alphaGroup;
    CRC _bravoGroup;
    CRC _charlieGroup;
    CRC _deltaGroup;
    CRC _crcNativeKey;
    CRC _cEliminatedTrig;
    CRC _cVictoryTrig;
    int _Color;
    CFaction::TReserveSpawning _reserveSpawning;
    bool _bReserveOnKill;
    int _iReserves;
    int _iAttritionAmount;
    float _fAttritionDelay;
    float _fAttritionCounter;
};

class CSlot {
public:
    CSlot(const CSlot &) = default;
    CSlot();
    int GetTicketCount();
    void SetTicketCount(int iNewCount);
    void ChangeTicketCount(int iDelta);
    CSlot &operator=(const CSlot &) = default;

    CRC _crcSlotName;
    ZeroList<CRC> _GroupNames;
    CRC _cNoSpawnsTrig;
    CRC _cNoTicketsTrig;
    bool _bRequired;
    bool _bConvertFromSpawnEncounters;
    bool _bAvailable;
    bool _bNoSpawns;
    bool _bNoActiveCharacters;
    int _iSpawnTickets;
};

class CFactionManager {
public:
    static CFactionManager &Get();
    void Cleanup();
    void SetSinglePlayerFactionCRC(CRC);
    CRC GetSinglePlayerFactionCRC();
    void AddSlot(CRC, int, CRC *, bool, CRC, CRC, int);
    void AddSlot(CRC, ZeroList<CRC> &, bool, bool, CRC, CRC, int);
    void ConvertSlots();
    void AddFaction(CRC, int, CRC *, bool, int, CRC, CRC, CRC, CRC, CRC, CRC, CRC, CRC);
    void AddFaction(CRC, ZeroList<CRC> &, bool, int, CRC, CRC, CRC, CRC, CRC, CRC, CRC, CRC);
    CRC GetFactionCRC(CAIActor *pActor);
    CFaction *GetFaction(CAIActor *pActor);
    CFaction *GetFaction(CRC);
    CFaction *GetFaction(CAITeam *pTeam);
    CFaction *GetFaction(CSlot *pSlot);
    CFaction *GetSinglePlayerFaction();
    CFaction *GetLocalPlayerFaction();
    CRC GetLocalPlayerFactionCRC();
    CFaction *GetViewedFaction();
    CRC GetLocalAlpha();
    CRC GetLocalBravo();
    CRC GetLocalCharlie();
    CRC GetLocalDelta();
    CRC GetUSAlpha();
    CRC GetUSBravo();
    CRC GetUSCharlie();
    CRC GetUSDelta();
    CSlot *GetSlot(CCore *pCore);
    CSlot *GetSlot(CRC);
    void PutSoldiersInFactions();
    void CreateDefaults();
    void CreateInitialGroups();
    const ZeroList<CSlot *> &GetSlotList();
    const ZeroList<CFaction *> &GetFactionList();
    void Update(float fElapsedTime);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CFactionManager(const CFactionManager &) = default;
    CFactionManager();
    CFactionManager &operator=(const CFactionManager &) = default;

    CRC _crcSinglePlayerFaction;
    ZeroList<CSlot *> _slotList;
    ZeroList<CFaction *> _factionList;
    float _fUpdateCounter;
};

}  // namespace fswth
