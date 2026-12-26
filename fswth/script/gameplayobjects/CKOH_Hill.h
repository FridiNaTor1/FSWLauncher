#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CKOH_FactionControlData {
public:
    CKOH_FactionControlData(const CKOH_FactionControlData &) = default;
    CKOH_FactionControlData();
    void ClearData();
    CKOH_FactionControlData &operator=(const CKOH_FactionControlData &) = default;

    CRC _cFactionName;
    float _fControlTime;
    int _iSoldiersPresent;
};

class CKOH_HillData {
public:
    enum TControlCondition : int {
        CC_EXCLUDE, CC_OUTNUMBER, CC_NOTHREATS,
    };

    CKOH_HillData(const CKOH_HillData &) = default;
    CKOH_HillData();
    void ClearData();
    CKOH_HillData &operator=(const CKOH_HillData &) = default;

    CRC _cHillArea;
    CRC _cHillCenter;
    float _fHillRadius;
    CRC _cFactionControlMessage;
    CRC _cGlobalControlMessage;
    CRC _cCapturedTrigger;
    CRC _cControlGroup;
    CKOH_HillData::TControlCondition _controlCondition;
};

class CKOH_Hill : public CPhysicalObject {
public:
    typedef ZeroList<CKOH_FactionControlData> CFactionControlDataList;

    virtual ~CKOH_Hill();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Update(float fElapsedTime) override;
    virtual void ClearData() override;
    CRC GetControllingFaction();
    void SetData(const CKOH_HillData &data);
    CKOH_Hill(const CKOH_Hill &) = default;
    CKOH_Hill(int iID);
    CKOH_Hill();
    bool CoreInControlGroup(CCore *pCore);
    bool PositionInControlArea(const ZeroVector3 &vPos);
    CKOH_FactionControlData *GetFactionControlData(CRC);
    CKOH_Hill &operator=(const CKOH_Hill &) = default;

    ZeroList<CKOH_FactionControlData> _factionControlDataList;
    CKOH_HillData _data;
    CBoxTrigger *_pHillArea;
    CLocator *_pLocator;
    CGroupDefinition *_pControlGroupDef;
    CRC _cControllingFaction;
};

}  // namespace fswth
