#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CGroupBlackboard.h"
#include "fswth/script/CGroupBrain.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CStrategicData.h"

namespace fswth {

class CGroupManager {
public:
    CGroupManager(const CGroupManager &) = default;
    CGroupManager();
    virtual ~CGroupManager();
    static CGroupManager &Get();
    void Initialize();
    void Update(float fElapsedTime);
    void ClearData();
    void Shutdown();
    void GiveOrder(CRC, const CGroupOrder &);
    CGroup *GetGroup(CRC);
    void ConvertGroupDefinitions();
    void DebugRender(ZeroCamera *);
    bool GroupDefinitionExists(CRC);
    CGroupDefinition *CreateGroupDefinition(CRC);
    CGroupDefinition *GetGroupDefinition(CRC);
    bool GroupAtMissionArea(CRC);
    CGroup *CreateGroup(CRC, ZeroList<CCore *> &);
    CGroup *CreateGroup(CRC);
    bool GroupDefContainsCore(CCore *pCore, CRC);
    CAITeam *FindTeamByGroup(CGroup *pGroup);
    CAITeam *FindTeamByGroup(CRC);
    CStrategicData &GetStrategicData();
    const ZeroList<CGroupDefinition *> &GetGroupDefinitionList();
    const ZeroList<CGroup *> &GetGroupList();
    void PostPublicMessage(CGroupMessage &newMsg);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CGroup *FormProximityGroup(const ZeroVector3 &vPosition, CRC);
    CRC GetProximityGroupName();
    CGroupManager &operator=(const CGroupManager &) = default;

    int _iProxGroupCounter;
    ZeroList<CGroup *> _groupList;
    ZeroList<CGroupDefinition *> _groupDefList;
    CStrategicData _strategicData;
    bool _bDebugDisplay;
    bool _bStrategicDisplay;
};

class CGroupDefinition {
public:
    CGroupDefinition(const CGroupDefinition &) = default;
    CGroupDefinition();
    void ConvertToCores();
    void AddCharacterCRC(CRC);
    bool IsFireTeam();
    CRC GetName();
    const ZeroList<CCore *> &GetCoreList();
    bool ContainsCore(CCore *pCore);
    void SetFireTeam(bool);
    void SetName(CRC);
    void AddCore(CCore *pCore);
    void RemoveCore(CCore *pCore);
    void RemoveAll();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CGroupDefinition &operator=(const CGroupDefinition &) = default;

    bool _bChanged;
    bool _bFireteam;
    CRC _crcGroupName;
    ZeroList<CCore *> _coreList;
    ZeroList<CRC> _CRCList;
};

class CGroup final {
public:
    CGroup(const CGroup &) = default;
    CGroup();
    CGroup(CRC, bool);
    void UpdateStrategicBrain(float fElapsedTime);
    void DebugRender(ZeroCamera *);
    bool MemberExists(CCore *pCore);
    void GiveOrder(const CGroupOrder &order);
    bool AtMissionArea();
    CRC GetNameCRC();
    CAITeam *GetTeam();
    CRC GetGroupName();
    bool IsCentralized();
    int GetGroupSize();
    int GetUnitCountAtLocation(const ZeroVector3 &vPosition);
    int UnitsCloserToPosition(CCore *pUnit, const ZeroVector3 &vPosition);
    int UnitsFurtherFromPosition(CCore *pUnit, const ZeroVector3 &vPosition);
    int UnitsAttackingAlpha();
    int UnitsAttackingBeta();
    int UnitsMoving();
    ZeroVector3 GetAveragePosition();
    CAIActor *GetGroupTarget(CCore *pUnit);
    bool CheckAllThreatsCE(float fMinCE, float fMaxCE);
    bool PositionTaken(CCore *pUnit, const ZeroVector3 &vPosition, float fSearchRadius);
    bool OfficerPresent();
    void AddMember(CRC);
    void RemoveMemeber(CRC);
    const ZeroList<CCore *> &GetMemberList();
    CGroupBrain &GetBrain();
    CGroupBlackboard &GetBlackboard();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CGroup &operator=(const CGroup &) = default;

    float _fBrainUpdateCounter;
    CGroupBrain _Brain;
    CGroupBlackboard _Blackboard;
    ZeroList<CCore *> _memberList;
    CGroupOrder _currentOrder;
    CRC _crcGroupName;
    bool _bFireteam;
};

}  // namespace fswth
