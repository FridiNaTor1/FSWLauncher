#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CIssueCommandTrigger : public CTriggerExpression {
public:
    CIssueCommandTrigger(const CIssueCommandTrigger &) = default;
    CIssueCommandTrigger(CScriptManager::TUIActionID command, CRC, bool);
    CIssueCommandTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(CScriptManager::TUIActionID command, CRC, bool);
    virtual void Clear() override;
    virtual bool Update(float fDelta) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CIssueCommandTrigger &operator=(const CIssueCommandTrigger &) = default;

    CScriptManager::TUIActionID _Command;
    CRC _Team;
    bool _bAttempt;
    static const CRC _crcTrigger;
};

}  // namespace fswth
