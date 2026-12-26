#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAIThreat {
public:
    CAIThreat(CCore *pActor = {}, CCore *pOwner = {}, ZeroVector3 *pPos = {});
    bool Update(float dt);
    static bool IsPossible(CCore &Owner, CCore &Actor);  // false: Evaluate() rates him 0, whatever else there is
    void Evaluate(bool bFirstTime, bool bEqualUnknowns);
    ZeroVector3 GetPos();
    ZeroVector3 GetLastKnownPos();
    float GetRadius();
    float GetRating();
    CAIActor *GetActor();
    CCore *GetCore();
    ZeroVector3 GetVector();
    bool IsKnown();
    bool IsGone();
    bool CalledOut();
    void CallOut();
    void Spot();
    bool IsCuriosity();
    bool IsVehicle();
    void SetPeeked(bool);
    bool IsPeeked();
    void SetShared(bool);
    bool IsShared();
    bool IsFiredOn();
    void SetFiredOn(bool);
    void SetT(float);
    void SetTSorting(bool);
    void SetS(float);
    float GetS();
    void ForceExpiration();
    unsigned int GetFlags();
    bool IsMoving();
    bool InFavouredArc();
    bool VisibleFromPos(const ZeroVector3 &pos, bool bActualPos);
    bool CanSeeUs();
    bool operator>(const CAIThreat &) const;
    bool operator==(const CAIThreat &rvalue) const;
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    uint32_t HashState();

    ZeroVector3 _Pos;
    ZeroVector3 _LastVisiblePos;
    ZeroVector3 _LastKnownPos;
    ZeroVector3 _OwnerEyeCache;
    ZeroVector3 _PosCache;
    bool _bVisibleFromPosCache;
    float _Radius;
    float _TimeLeft;
    float _CacheTimeLeft;
    CCore *_pOwner;
    CCore *_pActor;
    float _Rating;
    float _t;
    float _s;
    int _RefCount;
    union {
        struct {
            unsigned int _bTargetLost : 1;
            unsigned int _bLostAndGone : 1;
            unsigned int _bCalledOut : 1;
            unsigned int _bCuriosity : 1;
            unsigned int _bPeeked : 1;
            unsigned int _bShared : 1;
            unsigned int _bFiredOn : 1;
            unsigned int _bTSort : 1;
            unsigned int _bMoving : 1;
            unsigned int _bInFavouredArc : 1;
        };
        unsigned int _Flags;
    };
};

float floorf(float _X);

}  // namespace fswth
