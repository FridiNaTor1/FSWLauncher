#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class COngoingDialogTrigger : public CTriggerExpression {
public:
    COngoingDialogTrigger(const COngoingDialogTrigger &) = default;
    COngoingDialogTrigger(int dialogID);
    COngoingDialogTrigger();
    static CExpression *CreateInstance(CBitStream *pStream);
    virtual CRC GetTypeID() const override;
    static CTrigger CreateTrigger(int dialogID);
    virtual bool Update(float fDelta) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void Clear() override;
    COngoingDialogTrigger &operator=(const COngoingDialogTrigger &) = default;

    int _dialogID;
    static const CRC _crcTrigger;
};

}  // namespace fswth
