#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIFormationManager.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/CAITeamHandle.h"

namespace fswth {

class CAIFormation {
public:
    enum TReformAlgorithm : int {
        REFORM_FARNEAR, REFORM_NEARNEAR, REFORM_ORDNEAR, REFORM_ROLE,
    };

    CAIFormation();
    void Setup(CAITeamHandle, CAIFormationManager::TFormationType, const ZeroVector3 &, const ZeroVector3 &, bool,
            bool);
    bool MakeRegrouping(float MinDistance);
    void Assign(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos, ZeroList<CCore *> &soldierList,
            CAISoldier *pSkipSoldier, unsigned short *pOutArray, CAIFormation::TReformAlgorithm reformAlgorithm);
    CAIFormationCache *SetupAndFitToPoint(CAITeamHandle, ZeroVector3 *, const ZeroVector3 &, CAICellmap::TPosCode *,
            CAICellEdge *, bool);
    void SetupFromTeam(CAITeamHandle);
    bool FitToEdge(CAICellEdge *pEdge, const ZeroVector3 &leaderPos, const ZeroVector3 &externalDir,
            const ZeroVector3 &internalDir, float fitmentDist, unsigned short startIndex, unsigned short endIndex,
            bool bHaveLeader, bool bUseInternalDir, bool bAllowLocalFitment);
    void FitToLanding(CAICellEdge *pStairEdge, const ZeroVector3 &Target);
    void FitToRoom(ZeroVector3 &Target);
    CAIFormationCache *FitToTerrain(ZeroVector3 &FinalDir, const ZeroVector3 &Target);
    void FitToCornerFire(CAICellEdge *pCoverEdge, ZeroVector3 &Target, ZeroVector3 &ExternalDir,
            ZeroVector3 &InternalDir, float FitmentDist, bool bUseInternalDir, bool bAllowLocalFitment);
    CAIFormationCache *FitToCorner(CAICellEdge *pCoverEdge, ZeroVector3 &Target, ZeroVector3 &ExternalDir,
            ZeroVector3 &InternalDir, float FitmentDist, bool bUseInternalDir, bool bAllowLocalFitment);
    CAIFormationCache *FitToWindow(CAICellEdge *pCoverEdge, const ZeroVector3 &Target,
            const ZeroVector3 &ExternalDir, const ZeroVector3 &InternalDir, float FitmentDist, bool bUseInternalDir);
    CAIFormationCache *FitToBody(const ZeroVector3 &FinalDir, const ZeroVector3 &Target,
            ZeroList<ZeroVector3> *pTakenList);
    CAIFormationCache *FitToStretcher(ZeroVector3 &Target, ZeroVector3 &TravelDir, unsigned short carryPosA,
            unsigned short carryPosB);
    bool FitToCoverZone(CAICellEdge *pEdge, CCoverZone *pZone, ZeroVector3 &Target, ZeroVector3 &ExternalDir,
            ZeroVector3 &InternalDir, bool bUseInternalDir, bool bAllowLocalFitment);
    bool DeviateOffset(unsigned short inOffset, ZeroVector3 &formationTarget);
    void SwapPositions(unsigned short a, unsigned short b);
    void Refit(CAITeamHandle);
    static bool PositionTaken(ZeroList<ZeroVector3> &kVectors, const ZeroVector3 &vCheck, float fEpsilon);
    ZeroVector3 &GetOrigin();
    void SetOrigin(const ZeroVector3 &);
    void GetOffset(ZeroVector3 &, unsigned short);
    ZeroVector3 GetPos(unsigned short) const;
    void GetFacing(ZeroVector3 &, unsigned short);
    void SetOffset(const ZeroVector3 &, unsigned short);
    void SetFacing(const ZeroVector3 &, unsigned short);
    void SetTeam(CAITeamHandle);
    void GetLinearArray(ZeroVector3 &origin, ZeroVector3 *outArray, int *outRoles, int &outCount);
    void Exclude(unsigned short);
    void Include(unsigned short);
    bool IsIncluded(unsigned short);
    void ExcludeForTeamSize(int kSize);
    void IncludeAll();
    void ExcludeAll();
    ZeroVector3 GetCentroid() const;
    CAIFormationManager::TFormationType GetType();
    bool CornerFireFailed() const;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    bool OffsetOverlaps(ZeroVector3 &offset, int startIndex, int endIndex, bool bCheckLeader, float *pOverlapAllowed);
    unsigned short GetRearFormationPos();
    bool PointReachable(const ZeroVector3 &Point, const ZeroVector3 &Target, unsigned short curIndex,
            bool bOverlapCheck, ZeroList<ZeroVector3> *pTakenList, float *pAllowedEdgeDist);
    void FindRoomCorners(ZeroVector3 *, int *, ZeroVector3 *, CAICell *, CAICellEdge *);
    bool CalculateFacingAtEdge(ZeroVector3 &outFacing, const ZeroVector3 &inOffset, const ZeroVector3 &externalDir,
            const ZeroVector3 &internalDir, const ZeroVector3 &leaderPos, CAICellEdge *pEdge,
            unsigned short formationPos, bool bUseInternalDir);
    float CalculateLocalFitment(CAICellEdge *pEdge, ZeroVector3);
    bool ValidEdgeFitting(CAICellEdge *pEdge, ZeroVector3 &pos, bool hiV, ZeroList<CAICellEdge *> &ignoreList,
            ZeroVector3 &lastValidPos, CAICellEdge **ppOutJumpEdge, bool &outSqueeze);
    void Assign_FarNear(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos, ZeroVector3 *posArray,
            unsigned short soldierCount, unsigned short *pOutArray);
    void Assign_NearNear(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos, ZeroVector3 *posArray,
            unsigned short soldierCount, unsigned short *pOutArray);
    void Assign_OrdNear(const ZeroVector3 &targetPos, const ZeroVector3 &sourcePos, ZeroVector3 *posArray,
            unsigned short soldierCount, unsigned short *pOutArray);
    void Assign_Role(ZeroList<CCore *> &soldierList, unsigned short *pOutArray);

    CAIFormationManager::TFormationType _StandardType;
    ZeroVector3 _Offsets[5];
    ZeroVector3 _Facings[5];
    bool _Assigned[5];
    bool _Included[5];
    CAITeamHandle _TeamHandle;
    ZeroVector3 _Origin;
    union {
        struct {
            unsigned int _bFlipped : 1;
            unsigned int _bVirtual : 1;
            unsigned int _bCornerFireFail : 1;
        };
        unsigned int _Flags;
    };
};

class CAIFormationCache {
public:
    CAIFormationCache();
    ~CAIFormationCache() = default;
    const CAIFormation &GetLastResult();
    ZeroVector3 GetCachedCursor();
    bool IsCacheHit(const ZeroVector3 &target, const ZeroVector3 &dir, CAITeamHandle,
            CAIFormationManager::TFormationType);
    void SetCache(CAIFormation *pResult, const ZeroVector3 &target, const ZeroVector3 &dir, CAITeamHandle);
    void Reset();
    static uint32_t HashState();  // all five, for tests

    CAIFormation _LastResult;
    ZeroVector3 _LastTarget;
    ZeroVector3 _LastDir;
    ZeroVector3 _LastLeaderPos;
    CAITeamHandle _LastTeam;
    ZeroVector3 _CursorPos;
    unsigned int _bValid : 1;
};

extern CAIFormationCache cacheFitToPoint;
extern CAIFormationCache cacheFitToCorner;
extern CAIFormationCache cacheFitToWindow;
extern CAIFormationCache cacheFitToTerrain;
extern CAIFormationCache cacheFitToBody;

}  // namespace fswth
