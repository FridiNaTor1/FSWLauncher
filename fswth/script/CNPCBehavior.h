#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CBehavior.h"

namespace fswth {

class CNPCBehavior : public CBehavior {
public:
    CNPCBehavior(CNPCBehavior &) = default;
    CNPCBehavior();
    void CopyTriggerData(const ZeroList<CRC> &sourceTriggerList, const ZeroList<char> &sourceBoolList,
            ZeroList<CRC> &destTriggerList, ZeroList<char> &destBoolList);
    virtual void Kill();
    static CNPCBehavior *CreateBehavior(char *, char *, char *);
    void SetCore(CCore *pCore);
    CCore *GetCore();
    virtual void ParseLine(const char *sToken, char *buf) override;
    bool OnRecreate();
    bool Activate();
    bool ChangeBehavior(ScriptID);
    virtual void Reset() override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual bool Setup() override;
    virtual void OnPreActivate(bool bActivated) override;
    virtual void OnActivate(bool bActivated) override;
    CNPCBehavior &operator=(const CNPCBehavior &) = default;

    CCore *_pCore;
    CRC _crcReactivateTrigger;
    bool _bReactivate;
    bool _bInvincible;
    bool _bInited;
    CRC _cUnitName;
};

}  // namespace fswth
