#pragma once
#include "fswth/fwd.h"
#include "fswth/script/CScript.h"

namespace fswth {

class CSetupScript : public CScript {
public:
    virtual bool Setup() = 0;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void OnActivate(bool Activated) override;
};

}  // namespace fswth
