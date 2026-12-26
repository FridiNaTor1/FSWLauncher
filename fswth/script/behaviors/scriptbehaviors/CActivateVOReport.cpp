#include "fswth/script/behaviors/scriptbehaviors/CActivateVOReport.h"

#include "fswth/ai/vo/CAIVOReportmanager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateVOReport> g_CActivateVOReport("[CActivateVOReportDescriptor]");
CRC crcOnSetVOReport = RegisterScriptAction<CActivateVOReport>(&CActivateVOReport::OnSetVOReport,
        CRC("CActivateVOReport::OnSetVOReport"));

CActivateVOReport::CActivateVOReport() {
    _bUseTriggerList = false;
    _reportCRC = CRC();
    _reminderCRC = CRC();
}

void CActivateVOReport::OnActivate(bool Activated) {
    if (_bUseTriggerList)
        _tActivateTrigger = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    else
        _tActivateTrigger = CManualTrigger::CreateTrigger(true, true, CRC());
    CreateScriptAction(this, crcOnSetVOReport, _tActivateTrigger, 0.0f);
}

bool CActivateVOReport::OnSetVOReport() {
    CAIVOReportManager::Get()._pSingleReport = nullptr;
    CAIVOReportManager::Get()._pActiveReport = nullptr;
    local_players::ForEach([] {
        for (CHUDRadioFlash &flash : CHUDCmd::Get()._RadioFlash) {
            flash._DurationCDTimer = 0.0f;
            flash._bOn = false;
        }
    });
    if (_reportCRC.GetCRC())
        CAIVOReportManager::Get().SetReport(_reportCRC, true);
    if (_reminderCRC.GetCRC())
        CAIVOReportManager::Get().SetReport(_reminderCRC, true);
    return false;
}

void CActivateVOReport::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("reportCRC", sToken))
        _reportCRC = GetCRC(buf);
    else if (!str::CompareNoCase("reminderCRC", sToken))
        _reminderCRC = GetCRC(buf);
    else if (!str::CompareNoCase("UseTriggerList", sToken))
        _bUseTriggerList = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
}

CScriptAction *CActivateVOReport::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
