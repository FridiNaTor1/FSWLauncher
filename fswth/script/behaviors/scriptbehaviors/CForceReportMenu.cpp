#include "fswth/script/behaviors/scriptbehaviors/CForceReportMenu.h"

#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CForceReportMenu> g_CForceReportMenu("[CForceReportMenuDescriptor]");

CForceReportMenu::CForceReportMenu() {
    // Unset in the original
    _bOpen = false;
}

void CForceReportMenu::OnActivate(bool) {
    local_players::ForEach([&] {
        if (!CGroupManager::Get().GroupDefContainsCore(CHUDCmd::Get()._pViewedCore, _cGroup))
            return;
        const bool bReporting = CNetState::Get()._Flow->_State == NETSTATE_REPORTING;
        if (_bOpen && !bReporting)
            CHUDCmd::Get().RequestReportingMode();
        else if (!_bOpen && bReporting)
            CReportingManager::_View->_bReportingDone = true;
    });
}

void CForceReportMenu::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Group", sToken))
        _cGroup = GetCRC(buf);
    else if (!str::CompareNoCase("Open", sToken))
        _bOpen = GetInt(buf) == 1;
}

CScriptAction *CForceReportMenu::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
