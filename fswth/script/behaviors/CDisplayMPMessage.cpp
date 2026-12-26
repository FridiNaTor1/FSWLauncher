#include "fswth/script/behaviors/CDisplayMPMessage.h"

#include "fswth/hud/hud_util/HUDTextTicker.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CDisplayMPMessage> g_CDisplayMPMessage("[CDisplayMPMessageDescriptor]");

CDisplayMPMessage::CDisplayMPMessage() {
    _cKey = CRC();
}

bool CDisplayMPMessage::Setup() {
    local_players::ForEach([&] { g_HUDMessageTicker->AddString(LocationGetString(_cKey)); });
    return false;
}

void CDisplayMPMessage::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Key", sToken))
        _cKey = GetCRC(buf);
}

CScriptAction *CDisplayMPMessage::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CDisplayMPMessage::GetDebugName() const {
    return "CDisplayMPMessage";
}

}  // namespace fswth
