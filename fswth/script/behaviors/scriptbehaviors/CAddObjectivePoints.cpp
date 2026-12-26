#include "fswth/script/behaviors/scriptbehaviors/CAddObjectivePoints.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddObjectivePoints> g_CAddObjectivePoints("[CAddObjectivePointsDescriptor]");

CAddObjectivePoints::CAddObjectivePoints() {
    _bObjectiveAdded = false;
    _bObjectiveSet = false;
    // Unset in the original
    _points = 0;
    _bUseTriggerList = false;
}

void CAddObjectivePoints::OnPreActivate(bool bActivated) {
    CScoreManager::s_pMe->AddObjective(_cName, _points, _cFaction, false);
    _bObjectiveAdded = true;
    CBehavior::OnPreActivate(bActivated);
}

void CAddObjectivePoints::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated)
        Setup();
    CScoreManager::s_pMe->SetObjective(_cName, true);
    _bObjectiveSet = true;
}

void CAddObjectivePoints::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    // The base classes are not saved.
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bObjectiveAdded);
        if (_bObjectiveAdded)
            pStream->WriteBit(_bObjectiveSet);
    } else if (pass == LSP_LOAD) {
        _bObjectiveAdded = pStream->ReadBit();
        if (_bObjectiveAdded) {
            CScoreManager::s_pMe->AddObjective(_cName, _points, _cFaction, false);
            _bObjectiveSet = pStream->ReadBit();
            if (_bObjectiveSet)
                CScoreManager::s_pMe->SetObjective(_cName, true);
        }
    }
}

void CAddObjectivePoints::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ObjectiveName", sToken))
        _cName = GetCRC(buf);
    else if (!str::CompareNoCase("Faction", sToken))
        _cFaction = GetCRC(buf);
    else if (!str::CompareNoCase("Points", sToken))
        _points = GetInt(buf);
}

CScriptAction *CAddObjectivePoints::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
