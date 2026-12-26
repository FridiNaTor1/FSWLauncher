#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/threat/CAIThreat.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIThreatTracker {
public:
    void Setup(CAIActor *pOwner, CAIThreatPool *pPool);
    void Update(float dt, bool bForce, bool bPeeking);
    void Die();
    void AddThreat(CAIThreat &threat, bool bNew);
    void ThreatRemoved(CAIThreat &threat);
    ZeroList<CAIThreat> *GetThreatList();
    ZeroVector3 GetSumThreatVector();
    CAIThreat *FindThreatByActor(CAIActor *pActor);
    bool GiveThreat(CAIActor *pSoldier, CAIThreat &threat);
    void DeleteThreatByActor(CAIActor *pActor);
    int GetThreatMask();
    void SetThreatMask(int);
    int GetCuriousMask();
    void SetCuriousMask(int);
    void SetThreatLock(bool bLock, CCore *pCore);
    bool HaveThreatLock();
    CAIActor *GetThreatLock();
    void ResetPeeked();
    void RemovePeeked();
    CAIThreat *ChooseThreat();
    CAIThreat *ForceChooseThreat();
    CAIThreat *ChooseThreatFromPool();
    CAIThreat *ChooseThreatInArc(float dotArc, ZeroVector3 *pRefVector, ZeroVector3 *pSearchArea,
            bool bSymetricOnly, bool bTryHard);
    CAIThreat *ChooseThreatOnSide(CAICellEdge *pEdge, bool bLeftSide);
    CAIThreat *ChooseThreatWithPartner(CAISoldier *pPartner);
    CAIThreat *ChooseThreatInArcWithPartner(CAISoldier *pPartner, float dotArc, ZeroVector3 *pRefVector,
            ZeroVector3 *pSearchArea, bool bTryHard);
    CAIThreat *ChooseThreatInArcWithTeam(CAITeam *pTeam, float dotArc, ZeroVector3 *pRefVector,
            ZeroVector3 *pSearchArea);
    CAIThreat *ChooseThreatInArcFromPool(float dotArc, ZeroVector3 *pRefVector, ZeroVector3 *pSearchArea,
            bool bFallThrough);
    CAIThreat *ChooseThreatInArcWithSector(float dotArc, ZeroVector3 *pRefVector, ZeroVector3 *pSearchArea);
    CAIThreat *ChooseThreatNoPeeking();
    CAIThreat *ChooseThreatSymetricalNoPeeking();
    CAIThreat *ChooseThreatNoCover();
    CAIThreat *ChooseCuriosity();
    CAIThreat *ChooseThreatByAngle(const ZeroVector3 &forwardVec);
    CAIThreat *ChooseThreatByAngleWithPartner(CAISoldier *pPartner, const ZeroVector3 &forwardVec);
    CAIThreat *ChooseLDRThreat();
    bool ThreatsSuppressed();
    void SetLastShooter(CCore *);
    CAIActor *GetLastShooter();
    uint32_t GetResourceID();
    void SetPool(CAIThreatPool *);
    void SetEqualUnknowns(bool);
    bool HaveEqualUnknowns();
    void SetRateByAngle(bool, ZeroVector3 *);
    bool RateByAngle();
    ZeroVector3 GetRateByAngleRef();
    void SetFavouredArc(const ZeroVector3 &vDir, float fArc);
    void SetDefFavouredArc(const ZeroVector3 &vTarget, float fArc);
    ZeroVector3 GetDefFavouredArcTarget();
    ZeroVector3 GetDefFavouredConeDir();
    float GetDefFavouredConeArc();
    void ClearFavouredArc();
    bool HaveFavouredArc();
    ZeroVector3 GetFavouredArcDir();
    float GetFavouredArc();
    bool HaveMovingThreat();
    void SetTargetsHumans(bool);
    void SetTargetsVehicles(bool);
    bool HaveXRayThreats();
    void XRayThreats();
    void NoXRayThreats();
    void GlanceFromPos(ZeroVector3 &pos, ZeroVector3 &dir);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    bool HaveThreat(CAIThreat &threat);
    bool ShareThreat(CAIThreat &threat);
    CAIThreat *ChooseThreatInArcWithTeam_Recurse(CAITeam *pTeam, float dotArc, ZeroVector3 *pRefVector,
            ZeroVector3 *pSearchArea);
    uint32_t HashState();

    ZeroList<CAIThreat> _Threats;
    CAIActor *_pOwner;
    CAIThreatPool *_pPool;
    uint32_t _ResourceID;
    CCore *_pLastShooter;
    float _LastShooterTime;
    int _ThreatMask;
    int _CuriousMask;
    CCore *_pThreatLock;
    ZeroVector3 _RateByAngleRef;
    ZeroVector3 _FavouredConeDir;
    float _FavouredConeArc;
    ZeroVector3 _DefFavouredArcTarget;
    ZeroVector3 _DefFavouredConeDir;
    float _DefFavouredConeArc;
    union {
        struct {
            unsigned int _bXRayThreats : 1;
            unsigned int _bUseThreatLock : 1;
            unsigned int _bEqualUnknowns : 1;
            unsigned int _bRateByAngle : 1;
            unsigned int _bUseFavouredArc : 1;
            unsigned int _bHaveMovingThreat : 1;
            unsigned int _bTargetsHumans : 1;
            unsigned int _bTargetsVehicles : 1;
        };
        unsigned int _Flags;
    };
};

}  // namespace fswth
