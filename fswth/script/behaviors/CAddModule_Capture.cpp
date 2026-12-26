#include "fswth/script/behaviors/CAddModule_Capture.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAddModule_Capture> g_CAddModule_Capture("[CAddModule_CaptureDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CAddModule_Capture>(&CAddModule_Capture::OnStart,
        CRC("CAddModule_Capture::OnStart"));

CAddModule_Capture::CAddModule_Capture() {
    _iStartObjects = 1;
    _iWinObjects = 1;
    _cScorePath = CRC();
    _cPickupCin = CRC();
    _cTrigPickup = CRC();
    _cTrigDrop = CRC();
    _cTrigCap = CRC();
    _cCarriedMsg = CRC();
    _cCollectedMsg = CRC();
    _cCapturedMsg = CRC();
    _cDroppedMsg = CRC();
    _cCaptureCountMsg = CRC();
    _cScoreObjectiveMsg = CRC();
    _cDroppedObjectiveMsg = CRC();
    _bCaptureOnCollection = false;
    _bDespawnOnCapture = false;
    _bNoDrop = false;
    _bShowScoreObjective = false;
    _bShowDroppedObjective = false;
}

bool CAddModule_Capture::Setup() {
    return true;
}

void CAddModule_Capture::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CAddModule_Capture::OnStart() {
    CScriptManager::Get()._pMPGameManager->AddCaptureModule(_iStartObjects, _iWinObjects, _flagStandsList, _cScorePath,
            _cPickupCin, _cTrigPickup, _cTrigDrop, _cTrigCap, _bCaptureOnCollection, _bDespawnOnCapture, _bNoDrop,
            _cCarriedMsg, _cCollectedMsg, _cCapturedMsg, _cDroppedMsg, _cCaptureCountMsg, _bShowDroppedObjective,
            _bShowScoreObjective, _cDroppedObjectiveMsg, _cScoreObjectiveMsg);
    return false;
}

void CAddModule_Capture::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ObjectsAtStart", sToken))
        _iStartObjects = GetInt(buf);
    else if (!str::CompareNoCase("ObjectsToWin", sToken))
        _iWinObjects = GetInt(buf);
    else if (!str::CompareNoCase("ScorePositions", sToken))
        _cScorePath = GetCRC(buf);
    else if (!str::CompareNoCase("PickupCinematic", sToken))
        _cPickupCin = GetCRC(buf);
    else if (!str::CompareNoCase("ObjectPickedUp", sToken))
        _cTrigPickup = GetCRC(buf);
    else if (!str::CompareNoCase("ObjectCaptured", sToken))
        _cTrigCap = GetCRC(buf);
    else if (!str::CompareNoCase("ObjectDropped", sToken))
        _cTrigDrop = GetCRC(buf);
    else if (!str::CompareNoCase("GenericString", sToken))
        _flagStandsList.Append(GetCRC(buf));
    else if (!str::CompareNoCase("CarriedMsg", sToken))
        _cCarriedMsg = GetCRC(buf);
    else if (!str::CompareNoCase("CapturedMsg", sToken))
        _cCapturedMsg = GetCRC(buf);
    else if (!str::CompareNoCase("DroppedMsg", sToken))
        _cDroppedMsg = GetCRC(buf);
    else if (!str::CompareNoCase("CollectedMsg", sToken))
        _cCollectedMsg = GetCRC(buf);
    else if (!str::CompareNoCase("CaptureCount", sToken))
        _cCaptureCountMsg = GetCRC(buf);
    else if (!str::CompareNoCase("CaptureOnCollection", sToken))
        _bCaptureOnCollection = GetInt(buf) == 1;
    else if (!str::CompareNoCase("DespawnOnCapture", sToken))
        _bDespawnOnCapture = GetInt(buf) == 1;
    else if (!str::CompareNoCase("NoDrop", sToken))
        _bNoDrop = GetInt(buf) == 1;
    else if (!str::CompareNoCase("ShowScoreObjective", sToken))
        _bShowScoreObjective = GetInt(buf) == 1;
    else if (!str::CompareNoCase("ScoreObjectiveMsg", sToken))
        _cScoreObjectiveMsg = GetCRC(buf);
    else if (!str::CompareNoCase("showDroppedObjective", sToken))
        _bShowDroppedObjective = GetInt(buf) == 1;
    else if (!str::CompareNoCase("DroppedObjectiveMsg", sToken))
        _cDroppedObjectiveMsg = GetCRC(buf);
}

CScriptAction *CAddModule_Capture::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAddModule_Capture::GetDebugName() const {
    return "CAddModule_Capture";
}

}  // namespace fswth
