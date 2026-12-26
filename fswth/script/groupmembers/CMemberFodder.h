#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupmembers/CMemberSoldier.h"

namespace fswth {

class CMemberFodder : public CMemberSoldier {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CMemberFodder();
    virtual CGroupOrder GetCurrentOrder() override;
    virtual float GetGutsFactor() override;
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual const char *GetDebugName() const override;

    static const int _LoadSaveType;
};

}  // namespace fswth
