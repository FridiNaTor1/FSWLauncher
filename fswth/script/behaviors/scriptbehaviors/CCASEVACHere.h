#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CCASEVACHere : public CBehavior {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCASEVACHere();
    virtual ~CCASEVACHere();
    virtual void OnActivate(bool Activated) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool CallForMedic(CCore *pDownedSoldier);
    bool OnMedicSpawned();
    bool OnMedicDone();
    virtual void ParseLine(const char *token, char *buf) override;

    CRC _crcFaction;
    CRC _crcMedic;
    bool _bActive;
    CCore *_pPatient;
    CSpawnNode *_pNearestNode;
};

}  // namespace fswth
