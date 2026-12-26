#include "fswth/script/CSetupScript.h"

#include "fswth/managers/CScoreManager.h"

namespace fswth {

void CSetupScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_LOAD && IsActive())
        Setup();
}

void CSetupScript::OnActivate(bool Activated) {
    Setup();
}

const char *CSetupScript::GetDebugName() const {
    return "CSetupScript";
}

}  // namespace fswth
