#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CRecruitment : public CBehavior {
public:
    struct Posse {
        CCore *_pRecruiter;
        ZeroList<CCore *> _Recruits;
        bool _bHold;
        ZeroVector3 _kHoldPos;
    };
    typedef ZeroList<CRecruitment::Posse *> PosseList;

    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CRecruitment();
    virtual ~CRecruitment();
    virtual bool Setup() override;
    virtual void OnActivate(bool Activated) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool OnRecruiterActive();
    virtual bool OnRecruiterInactive();
    virtual bool OnRecruit();
    virtual bool OnRecruitInactive();
    CRecruitment::Posse *FindPosse(CCore *pCore);
    static void SetHold(CCore *pRecruiter, ZeroVector3 *pPosition);
    static bool HasPosse(CCore *pRecruiter);
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _crcPosse;
    CRC _crcRecruiters;
    int _MaxSize;
    float _fRecruitRadius;
    float _fMinRadius;
    float _fMaxRadius;
    bool _bHumanShield;
    CRC _crcShieldCinema;
    CRC _crcRecruitCinema;
    CRC _crcRecruiterCinema;
    ZeroList<CRecruitment::Posse *> _PosseList;
    ZeroList<CCore *> _RecruitableList;
    static ZeroList<CRecruitment *> _RecruitmentList;
};

extern CRC crcOnRecruiterActive;
extern CRC crcOnRecruiterInactive;
extern CRC crcOnRecruit;
extern CRC crcOnRecruitInactive;

}  // namespace fswth
