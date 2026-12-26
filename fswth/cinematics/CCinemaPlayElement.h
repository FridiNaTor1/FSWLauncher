#pragma once
#include "fswth/fwd.h"
#include "fswth/cinematics/CCinemaElement.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CCinemaPlayElement : public CCinemaElement {
public:
    CCinemaPlayElement(const CCinemaPlayElement &) = default;
    CCinemaPlayElement(CCinemaElementSetup *pSetup, CIncidentalCinematic *pIncidental);
    virtual ~CCinemaPlayElement();
    bool Update(float dt);
    bool IsDone();
    bool IsFailed();
    bool IsStarted();
    void Reset();
    void Finish();
    CAITeam *GetTeam(CRC, bool);
    bool CheckProximity();
    bool CheckConditional();
    bool IsAnimation();
    bool IsLipSynching();
    bool DoesntControlAnyone();
    bool IsMove();
    void SetFailed(bool);
    bool SkipParentOnFail();
    void UpdateInternal(float dt);
    bool Start();
    bool GetPositionAndFacingFromObject(CCinemaCRCParam, ZeroVector3 &, ZeroVector3 &, bool *, ZeroObject **);
    bool MoveAndPath(CCore *pCore, ZeroVector3 &kPosition, ZeroVector3 &kFacing, TMovePosture ePosture,
            TIdlePosture eFinalPosture);
    bool MoveAndPath(CCore *pCore, ZeroObject *pLocation, TMovePosture ePosture, TIdlePosture eFinalPosture);
    bool MoveAndPath(CCore *pCore, CCinemaCRCParam, TMovePosture, TIdlePosture);
    bool LookAtTarget(CCore *pCore, CCinemaCRCParam);
    bool GetTrueFalse(CRC);
    bool ParseEnterExit(CRC, TMovePosture &);
    void PlaySound(bool bAttached);
    bool Talk();
    void PlayReport(ZeroStrT<64> &sCue);
    CCore *GetReportCore();
    void FindZeroObject(CCinemaCRCParam, ZeroObject **);
    TIdlePosture PickRadioPosture();
    bool ShouldRespectAtomic(CAITeam *pTeam);
    bool ShouldRespectAtomic(CAISoldier *pSoldier);
    void KillActions(CAITeam *pTeam);
    void KillActions(CCore *pCore);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CCinemaPlayElement &operator=(const CCinemaPlayElement &) = default;

    CCore *_pCore;
    CAITeamHandle _teamHandle;
    CExpression *_pTrigger;
    ZeroList<CCinematic *> *_pChildCinematicList;
    float _fPlayTime;
    CRC _cState;
    bool _bSkippedAnim : 1;
    bool _bStarted : 1;
    bool _bDone : 1;
    bool _bFailed : 1;
    bool _bLateStart : 1;
    CIncidentalCinematic *_pIncidental;
};

}  // namespace fswth
