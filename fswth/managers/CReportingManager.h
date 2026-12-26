#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroOBB.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

enum ButtonCinematicState : int {
    NOT_PLAYED_YET, SENT_MESSAGE, CINEMATIC_PLAYED,
};

class CommandData {
public:
    CommandData(const CommandData &) = default;
    CommandData();
    void ClearData();
    void Execute(CRC);
    bool IsDesyncedCommand();
    void GetSyncData(CRC &cTargetSoldier);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CommandData &operator=(const CommandData &) = default;

    bool _bGiveOrder;
    CRC _cGroupName;
    int _iMoveType;
    int _iOrderType;
    bool _bUseOrderArea;
    ZeroOBB _orderArea;
    CRC _cPathName;
    bool _bSetTurret;
    CRC _cVehicleName;
    float _fRotation;
};

class CReportButtonData {
public:
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    ~CReportButtonData();

    CRC _cTrigger;
    int _uniqueID = {};
    CRC _cText;
    ZeroWideStrT<64> _sText;
    bool _bRemoveWhenSet = {};
    ZeroList<CRC> *_pGroupList = {};
    CRC _cFaction;
    bool _bVisible[local_players::kMax] = {};
    bool _bUsingBox = {};
    CRC _cAddedCinematic;
    ButtonCinematicState _tAddedCinematicState = {};
    ZeroVector3 _vWaypoint;
    CRC _cBoxTrigger;
    bool _bHasSteppedInBox[local_players::kMax] = {};
    bool _bMustStayInBox = {};
    bool _bAllowAllFireTeams = {};
    ZeroList<CAITeamHandle> _AllowedTeamList;
    CommandData _CommandData;
};

// What a local player sees and chooses
struct ReportingView {
    bool _bReportingMode = false, _bSeenRequest = false, _bSeen = false;
    int _visibleReports = 0, _selectedIndex = -1;
    bool _bReportingDone = false, _bQueuedMessage = false;
    int _QueuedIndex = -1;
    CRC _QueuedCRC;
};

class CReportingManager {
public:
    static CReportingManager &Get();
    static void Create();
    CReportingManager();
    void Update();
    void Cleanup();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void UIInit();
    static bool ButtonVisible(unsigned int dt, CUIControl *pControl);
    static unsigned int GetVisibleButtonCount();
    static bool MapVisible(unsigned int dt, CUIControl *pControl);
    static void ButtonUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
    static int UpdateVisibility();
    bool IsVisible();
    void RequestToBeSeen(bool bSeenRequest, bool bImmediate);
    bool WantToBeSeen();
    void AddReport(CRC, CRC, bool, ZeroList<CRC> *, CommandData *, CRC, ZeroVector3 *);
    void AddReport(CRC, CRC, bool, CRC, CRC, ZeroVector3 *);
    void AddReportInBox(CRC, CRC, bool, ZeroList<CRC> *, CRC, bool, bool, CommandData *, CRC, ZeroVector3 *);
    void DeleteReport(CRC);
    bool AreThereAnyButtons();
    bool AreThereAnyReportButtons();
    void NetActivateReport(int id, CRC);
    void NetActivateReportCinematic(int id, CRC);
    bool IsReportingDone();
    void SetReportingDone(bool bFlag);
    void GetWaypointLists(ZeroList<ZeroVector3> &selectedPoints, ZeroList<ZeroVector3> &unselectedPoints);
    void SetReportingMode(bool);
    bool GetReportingMode();
    bool HasQueuedMessage();
    void GetQueuedMessage(int &, CRC &);
    CRC GetCurrentReportCRC();
    static void RefreshStrings();
    static bool IsTriggerSet(CReportButtonData *pButton);
    static bool IsInBox(CReportButtonData *pButton, CTrigger *pTrig);
    static bool SyncedVisibilityCheck(CReportButtonData *pButton, bool &bVisible, bool &bDeleted);
    static bool UnSyncedVisibilityCheck(CReportButtonData *pButton, bool &bVisible, CTrigger *pTrig);
    static int GetUniqueID();
    static void MoveLeft();
    static void MoveFrom(int index);
    static void MoveRight();
    static void AddTriggerRef(CRC);
    static void RemTriggerRef(CRC);
    static void QueueReportNetMessage(int, CRC);

    static CReportingManager *s_pReportingManager;
    static int _uniqueIDs;
    static ZeroList<CReportButtonData *> _ButtonData;
    using View = ReportingView;
    inline static local_players::PerPlayer<View> _View;
};

extern bool gHackReplayDebugGlobal;

}  // namespace fswth
