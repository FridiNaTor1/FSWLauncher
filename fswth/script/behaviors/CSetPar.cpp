#include "fswth/script/behaviors/CSetPar.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CSetPar> g_CSetPar("[CSetParDescriptor]");

CSetPar::CSetPar() {
    _parData._fKillPar = 10.0f;
    _parData._fKillMax = 34.0f;
    _parData._fCommandPar = 0.6f;
    _parData._fCommandMax = 1.0f;
    _parData._fPrecisionMax = 1.0f;
    _parData._cFaction = CRC();
    _parData._fKillMin = 0.0f;
    _parData._fCommandMin = 0.0f;
    _parData._fCoverMin = 0.0f;
    _parData._fCoverPar = 0.1f;
    _parData._fCoverMax = 0.15f;
    _parData._fPrecisionMin = 0.0f;
    _parData._fPrecisionPar = 0.8f;
    _parData._fGenevaMin = 0.0f;
    _parData._fGenevaPar = 20.0f;
    _parData._fGenevaMax = 20.0f;
    _parData._fAmmoMin = 0.0f;
    _parData._fAmmoPar = 0.1f;
    _parData._fAmmoMax = 0.15f;
}

bool CSetPar::Setup() {
    CScoreManager &scores = CScoreManager::Get();
    scores.RemoveParData(_parData._cFaction);
    // Fixed values: of what the script gives only the Geneva maximum counts.
    _parData._fCoverMax = 0.95f;
    _parData._fAmmoMax = 0.95f;
    _parData._fAmmoPar = 0.95f;
    _parData._fCoverPar = 0.95f;
    _parData._fCommandMax = 0.65f;
    _parData._fPrecisionMax = 1.0f;
    _parData._fKillMax = 0.015f;
    _parData._fCommandPar = 0.65f;
    _parData._fGenevaPar = _parData._fGenevaMax;
    _parData._fKillPar = 0.015f;
    _parData._fPrecisionPar = 1.0f;
    _parData._fAmmoMin = 0.0f;
    _parData._fCommandMin = 0.0f;
    _parData._fCoverMin = 0.0f;
    _parData._fGenevaMin = 0.0f;
    _parData._fKillMin = 0.0f;
    _parData._fPrecisionMin = 0.0f;
    scores._parDataList.Append(_parData);
    return false;
}

void CSetPar::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("KillPar", sToken))
        _parData._fKillPar = GetFloat(buf);
    else if (!str::CompareNoCase("CommandPar", sToken))
        _parData._fCommandPar = GetFloat(buf);
    else if (!str::CompareNoCase("CoverPar", sToken))
        _parData._fCoverPar = GetFloat(buf);
    else if (!str::CompareNoCase("AmmoPar", sToken))
        _parData._fAmmoPar = GetFloat(buf);
    else if (!str::CompareNoCase("GenevaPar", sToken))
        _parData._fGenevaPar = GetFloat(buf);
    else if (!str::CompareNoCase("PrecisionPar", sToken))
        _parData._fPrecisionPar = GetFloat(buf);
    else if (!str::CompareNoCase("KillMin", sToken))
        _parData._fKillMin = GetFloat(buf);
    else if (!str::CompareNoCase("CommandMin", sToken))
        _parData._fCommandMin = GetFloat(buf);
    else if (!str::CompareNoCase("CoverMin", sToken))
        _parData._fCoverMin = GetFloat(buf);
    else if (!str::CompareNoCase("AmmoMin", sToken))
        _parData._fAmmoMin = GetFloat(buf);
    else if (!str::CompareNoCase("GenevaMin", sToken))
        _parData._fGenevaMin = GetFloat(buf);
    else if (!str::CompareNoCase("PrecisionMin", sToken))
        _parData._fPrecisionMin = GetFloat(buf);
    else if (!str::CompareNoCase("KillMax", sToken))
        _parData._fKillMax = GetFloat(buf);
    else if (!str::CompareNoCase("CommandMax", sToken))
        _parData._fCommandMax = GetFloat(buf);
    else if (!str::CompareNoCase("CoverMax", sToken))
        _parData._fCoverMax = GetFloat(buf);
    else if (!str::CompareNoCase("AmmoMax", sToken))
        _parData._fAmmoMax = GetFloat(buf);
    else if (!str::CompareNoCase("GenevaMax", sToken))
        _parData._fGenevaMax = GetFloat(buf);
    else if (!str::CompareNoCase("PrecisionMax", sToken))
        _parData._fPrecisionMax = GetFloat(buf);
    else if (!str::CompareNoCase("Faction", sToken))
        _parData._cFaction = GetCRC(buf);
}

CScriptAction *CSetPar::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CSetPar::GetDebugName() const {
    return "CSetPar";
}

}  // namespace fswth
