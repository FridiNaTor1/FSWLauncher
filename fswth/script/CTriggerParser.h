#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroArray.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

struct WLDTrigger {
    CRC type;
    CRC name;
    CRC observer;
    CRC target;
    CRC objective;
    float stresslevel;
    float distance;
    float time;
    int repeat;
    float mincover;
    bool istrue;
    bool sticky;
    bool easy;
    bool hard;
    bool cheat;
    float CEMax;
    float CEMin;
};

class CTriggerParser {
public:
    virtual ~CTriggerParser();
    virtual CTrigger Create() = 0;
    CRC GetNameCRC() const;
    virtual void Render(ZeroCamera *pCamera);
    virtual void Parse(WLDTrigger *desc);
    CExpression *GetTrigger();
    void SetTrigger(CExpression *pTrigger);
    virtual bool IsSticky();
    CTriggerParser(const CTriggerParser &) = default;
    CTriggerParser();
    CTriggerParser &operator=(const CTriggerParser &) = default;

    CExpression *_pTrigger;
    CRC _cName;
    CRC _cObserver;
};

class CBoxTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    bool CircleInside(const ZeroVector3 &pos, float radius);
    bool PointInside(const ZeroVector3 &point);
    virtual void Render(ZeroCamera *pCam) override;
    void SetExtents(ZeroVector3 &extents);
    void SetMatrix(ZeroMatrix &matrix);
    const ZeroVector3 &GetExtents() const;
    const ZeroMatrix &GetMatrix() const;
    void Parse(WLDBoxTrigger *desc);
    virtual bool IsSticky() override;

    unsigned char _bIsFlag;
    CRC _cTargetName;
    CRC _cTargetType;
    ZeroMatrix _Matrix;
    ZeroVector3 _Extents;
    bool _bBothTeams;
    bool _bAlphaOrBravo;
    bool _bSticky;
};

class CProxTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    float _fProx;
    unsigned char _bIsFlag;
    union {
        unsigned int _cTargetName;
        unsigned int _lFlags;
    };
};

class CDownTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;
};

class CExpressionTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;
    virtual bool IsSticky() override;

    ZeroArray<CRC> _Expression;
    bool _bSticky;
    bool _bEasy;
    bool _bHard;
    bool _bCheat;
};

class CSeeTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    bool _bIsFlag;
    union {
        unsigned int _cTargetName;
        unsigned int _lFlags;
    };
};

class CTimerTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    float _fTimeDelay;
    int _iRepeat;
};

class CDetectedTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;
};

class CThreatTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;
};

class CEngagedTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;
};

class CPinnedTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;
};

class CCoverTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    float _fCoverLevel;
};

class CManualTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;
    virtual bool IsSticky() override;

    bool _iIsInitiallySet;
};

class CGrenadeTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    float _fRadius;
};

class CExplosionTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    float _fRadius;
    CRC _ExplosionType;
};

class CCELevelTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    CRC _cTarget;
    float _fMax;
    float _fMin;
};

class CSpawnNodeDestroyedTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    CRC _cPath;
};

class CSpawningDoneTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    CRC _cObserver;
};

class CInRoleTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    CRC _cSoldier;
    CRC _cRole;
};

class CBulletSoundTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    CRC _cTarget;
    float _fDist;
};

class CExplosionTargetTriggerParser : public CTriggerParser {
public:
    virtual CTrigger Create() override;
    virtual void Parse(WLDTrigger *desc) override;

    CRC _cTarget;
    float _fDist;
};

}  // namespace fswth
