#pragma once
#include "fswth/fwd.h"
#include "fswth/script/groupmembers/CMemberSoldier.h"

namespace fswth {

class CMemberOfficer : public CMemberSoldier {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CMemberOfficer();
    virtual float GetGutsFactor() override;
    static CLoadSave *LoadSaveCreateInstance();
    virtual int GetLoadSaveTypeID() const override;
    virtual const char *GetDebugName() const override;

    static const int _LoadSaveType;
};

}  // namespace fswth
