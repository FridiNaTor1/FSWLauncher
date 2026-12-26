#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAISquad : public CAIActor {
public:
    CAISquad(const CAISquad &) = default;
    CAISquad(CRC);
    CAISquad(const char *sLabel);
    virtual ~CAISquad();
    virtual void Update(float dt) override;
    virtual void Render(ZeroCamera *pCamera) override;
    virtual bool Threat(CAIThreat &ioThreat) override;
    virtual bool IsHostileTo(CAIActor &Actor) override;
    virtual void BeginFrame() override;
    virtual void EndFrame() override;
    virtual float CalculateFirepower() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual CAISquad *GetSquadPtr() override;
    void AddTeam(CAITeamHandle);
    ZeroList<CAITeamHandle> &GetTeams();
    void SetLeader(CAISoldier &);
    CAISoldier *GetLeader();
    CAISoldier *GetTeamLeader(CRC);
    ZeroList<CAITeamHandle> &GetEmptyTeams();
    int GetCoreList(CCore **lplpOutList, int bufSize);
    void GetCoreList(ZeroList<CCore *> &coreList);
    void ReserveCover(ZeroVector3 &);
    void ResetCover();
    ZeroList<ZeroVector3> &GetCoverList();
    void GetDestinationList(ZeroList<ZeroVector3> &outList);
    void AddDestination(CAISoldier *pSoldier, ZeroVector3);
    void AddDestinations(CAITeam *pTeam, CAIFormation &formation);
    bool GetDestination(CAISoldier *pSoldier, ZeroVector3 &outDest);
    void RemoveDestination(CAISoldier *pSoldier);
    bool DestinationTaken(CAISoldier *pSoldier, const ZeroVector3 &dest, float fSearchRadius);
    bool LocationTaken(CAISoldier *pSoldier, const ZeroVector3 &loc);
    CAISquad &operator=(const CAISquad &) = default;

    ZeroList<CAITeamHandle> _Teams;
    ZeroList<CAITeamHandle> _EmptyTeams;
    CAISoldier *_pLeader;
    ZeroList<ZeroVector3> _CoverList;
    ZeroTree<ZeroVector3,CAISoldier *> _DestMap;
};

}  // namespace fswth
