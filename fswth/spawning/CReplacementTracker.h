#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

class CReplacementAction {
public:
    CRC _cOriginalCore;
    CRC _cReplacementCore;
};

class CLevelReplacementData {
public:
    CLevelReplacementData(const CLevelReplacementData &) = default;
    CLevelReplacementData();
    void LoadData(CBitStream *pStream);
    void SaveData(CBitStream *pStream);
    void ClearData();
    CLevelReplacementData &operator=(const CLevelReplacementData &) = default;

    CRC _cLevelName;
    ZeroList<CReplacementAction> _replacementActions;
    ZeroList<CRC> _deadCoreList;
    unsigned char _triggerValues;
};

class CReplacementTracker {
public:
    CReplacementTracker(const CReplacementTracker &) = default;
    CReplacementTracker();
    virtual ~CReplacementTracker();
    void GetFinalDeadCoreList(ZeroList<CRC> &deadCoreList);
    void RecordReplacement(CCore *pOriginal, CCore *pReplacement);
    void Initialize();
    void RecordDeath(CCore *pCore);
    void ClearData();
    void RecordFailedReplacement(CCore *pCore);
    void SaveData();
    void LoadData();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void LoadDataIntoPacket(CReplacementNetworkPacket &packet);
    void LoadDataFromPacket(const CReplacementNetworkPacket &packet);
    void InitializeCores();
    void InitializeTriggers();
    void CreateTriggers();
    void RemoveFailedReplacementsFromDeadList();
    CReplacementTracker &operator=(const CReplacementTracker &) = default;

    CLevelReplacementData _levelData;
    ZeroList<CCore *> _failedReplacements;
    bool _bLevelFound;
    bool _bUnread = false;  // ours: when the mission began, the file couldn't be read, and _bLevelFound tells nothing
    CExpression *_savedTriggers[8];
};

class CReplacementNetworkPacket {
public:
    CReplacementNetworkPacket(const CReplacementNetworkPacket &) = default;
    CReplacementNetworkPacket();
    void ClearData();
    CReplacementNetworkPacket &operator=(const CReplacementNetworkPacket &) = default;

    CReplacementAction _pRepActionList[10];
    CRC _pDeadList[26];
    unsigned char _triggerValues;
    CRC _cLevelName;
};

}  // namespace fswth
