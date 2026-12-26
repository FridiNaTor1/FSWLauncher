#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CActivateObjective : public CScript, public CObjectiveManager::CObjective {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CActivateObjective();
    virtual void ParseLine(const char *sToken, char *buf) override;
    virtual void Setup();
    virtual void OnActivate(bool bActivated) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool OnActivateObjective();
    bool OnDeactivateObjective();
    virtual CRC GetObjectiveID() override;
    virtual ZeroVector3 GetObjectivePos() override;
    virtual bool IsObjectiveActive() override;
    virtual void SetObjectiveActive(bool bActive) override;
    virtual CRC GetObjectiveDescription() override;
    virtual CRC GetObjectiveShortDescription() override;
    virtual CRC GetObjectiveGroup() override;
    virtual bool IsObjectiveSecondary() override;
    virtual bool CanSee(CCore *pCore) override;

    bool _bUseTriggerList;
    ZeroList<CRC> _lActivateTriggerList;
    ZeroList<char> _lActivateBooleanList;
    CRC _crcObjective;
    CRC _crcDescription;
    CRC _crcShortDescription;
    CRC _crcStateTrigger;
    bool _bDisableAllPrevious;
    CRC _crcGroupOwner;
    ZeroList<CRC> _DisableObjectiveList;
    CTrigger _tActivateTrigger;
    bool _bObjectiveAdded;
    bool _bObjectiveActivated;
    bool _bSecondary;
    bool _bUpdate;
    CCore *_pCore;
    CLocator *_pLocator;
};

}  // namespace fswth
