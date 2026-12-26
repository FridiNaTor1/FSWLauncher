#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroOBB.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

enum TCoverType : int {
    COVER_EITHER, COVER_HIGH, COVER_LOW,
};
enum TSearchType : int {
    SEARCH_NEUTRAL, SEARCH_RETREAT, SEARCH_ADVANCE, SEARCH_FLANK, SEARCH_FORWARD, SEARCH_BACKWARD, SEARCH_CLOSEST,
};

class CAITakeCoverSearchShape {
public:
    enum TShape : int {
        SHAPE_CIRCLE, SHAPE_OBB,
    };

    CAITakeCoverSearchShape(const CAITakeCoverSearchShape &__that);
    CAITakeCoverSearchShape(const ZeroVector3 &kDir, float kWidth);
    CAITakeCoverSearchShape(const ZeroOBB &kOBB);
    CAITakeCoverSearchShape(float kRadius);
    CAITakeCoverSearchShape();
    bool CellmapIntersect(const ZeroVector3 &kCenter, ZeroList<CAICellEdge *> &outList);
    bool PointIn(const ZeroVector3 &kCenter, const ZeroVector3 &kPoint);
    ZeroVector3 GetDir();
    CAITakeCoverSearchShape::TShape GetType();
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CAITakeCoverSearchShape &operator=(const CAITakeCoverSearchShape &) = default;

    CAITakeCoverSearchShape::TShape _ShapeType{};
    float _kRadius{};
    ZeroOBB _kOBB{};
};

class CAISoldierTakeCoverActionSetup : public CAIActionSetup {
public:
    CAISoldierTakeCoverActionSetup(const CAISoldierTakeCoverActionSetup &) = default;
    CAISoldierTakeCoverActionSetup(CAISoldier *pSoldier, const CAITakeCoverSearchShape &kSearchShape,
            bool bFindCoverOnly, ZeroVector3 *pNearPos, ZeroList<ZeroVector3> *pTakenList, TCoverType DesiredType,
            bool bProneOnly, bool bStandIfPossible, bool bProneAllowed, ZeroVector3 *pFailurePos,
            ZeroVector3 *pFailureDir, bool bFallback, bool bFiringPosition, ZeroVector3 *pImaginaryThreat,
            TSearchType kSearchType, bool bStaySafeFromAllThreats, float kMinRadius, int iCustomSearchFlags);
    CAISoldierTakeCoverActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierTakeCoverActionSetup &operator=(const CAISoldierTakeCoverActionSetup &) = default;

    CAISoldierTakeCoverAction *_pType{};
    TCoverType _DesiredType{};
    ZeroVector3 _NearPos{};
    ZeroList<ZeroVector3> _TakenList{};
    ZeroVector3 _FailurePos{};
    ZeroVector3 _FailureDir{};
    ZeroVector3 _ImaginaryThreat{};
    TSearchType _SearchType{};
    CAITakeCoverSearchShape _SearchShape{};
    float _MinRadius{};
    int _iCustomSearchFlags{};
    union {
        struct {
            unsigned int _bFallback : 1;
            unsigned int _bFiringPosition : 1;
            unsigned int _bFindCoverOnly : 1;
            unsigned int _bProneOnly : 1;
            unsigned int _bStandIfPossible : 1;
            unsigned int _bProneAllowed : 1;
            unsigned int _bUseNearPos : 1;
            unsigned int _bUseFailurePos : 1;
            unsigned int _bUseFailureDir : 1;
            unsigned int _bUseImaginaryThreat : 1;
            unsigned int _bStaySafeFromAllThreats : 1;
        };
        unsigned int _Flags = 0;
    };
};

class CAISoldierTakeCoverAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierTakeCoverActionSetup *pSetup);
    virtual bool Process(float dt) override;
    ZeroVector3 &GetCoverPos();
    CAICellEdge *GetCoverEdge();
    bool FoundCover();
    bool CoverPosIsSafe(const ZeroVector3 &kPos);
    static float EvaluateCover(ZeroVector3 &soldierPos, CAICellEdge *pEdge, ZeroVector3 &threatP,
            TCoverType RequiredType, TSearchType SearchType, ZeroVector3 *pNearPos);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    bool FindCover(ZeroVector3 *pNearPos, ZeroList<ZeroVector3> *pTakenList, bool bForceThreatCheck,
            bool bFiringPosition, ZeroVector3 *pImaginaryThreat);
    bool AnyoneCloseTo(const ZeroVector3 &point, CAISoldier *pSkip, float distance);
    bool IsFiringPosition(ZeroVector3 &pos, ZeroVector3 &target, CAICellEdge *pEdge);
    bool CoverPosAvailable(ZeroVector3 &pos, ZeroList<ZeroVector3> *pTakenList);
    bool FindCoverPos(CAICellEdge *pEdge, CAIThreat *pThreat, ZeroList<ZeroVector3> *pTakenList,
            ZeroVector3 *pCenter, bool bFiringPosition, ZeroVector3 *pImaginaryThreat, ZeroVector3 &outP);

    ZeroVector3 _vFinalDir{};
    CAISoldierTakeCoverActionSetup _Data{};
    ZeroVector3 _CoverPos{};
    CAICellEdge *_pCoverEdge{};
    float _StartDelay{};
    union {
        struct {
            unsigned int _bNeedProne : 1;
            unsigned int _bGoneProne : 1;
            unsigned int _bNeedToMove : 1;
            unsigned int _bFoundCover : 1;
            unsigned int _bMoveStarted : 1;
            unsigned int _bHighCover : 1;
        };
        unsigned int _Flags = 0;
    };
    static CRC _TypeName;
};

}  // namespace fswth
