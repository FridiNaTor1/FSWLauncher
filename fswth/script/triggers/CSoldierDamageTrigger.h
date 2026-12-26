#pragma once
#include "fswth/fwd.h"
#include "fswth/main/Messages.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CSoldierDamageTrigger : public CMsgExpression {
public:
    CSoldierDamageTrigger(const CSoldierDamageTrigger &) = default;
    CSoldierDamageTrigger(unsigned int fireTeam);
    CSoldierDamageTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(unsigned int fireTeam);
    virtual void HandleMessage(MAISoldierInjured &msg) override;
    virtual void ClearMessage(MActionsKilled *msg) override;
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CSoldierDamageTrigger &operator=(const CSoldierDamageTrigger &) = default;

    bool _bGotMessage;
    MAISoldierInjured _RecvMessage;
    unsigned int _fireTeam;
    static const CRC _crcTrigger;
};

}  // namespace fswth
