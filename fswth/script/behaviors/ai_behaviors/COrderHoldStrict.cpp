#include "fswth/script/behaviors/ai_behaviors/COrderHoldStrict.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<COrderHoldStrict> g_COrderHoldStrict("[COrderHoldStrictDescriptor]");

COrderHoldStrict::COrderHoldStrict() {
    _order._searchArea.size.x = 0.0f;
    _order._searchArea.size.y = 0.0f;
    _order._searchArea.size.z = 0.0f;
    _order.ClearData();
    _order._eOrderType = CGroupOrder::ORDER_STRICT_HOLD;
    _groupName = CRC();
}

bool COrderHoldStrict::Setup() {
    _order._cOrderName = id;
    CGroupManager::Get().GiveOrder(_groupName, _order);
    return false;
}

void COrderHoldStrict::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBits(_groupName.crc, 32);
        pStream->WriteBits(_order._crcPath.crc, 32);
    } else if (pass == LSP_LOAD) {
        _groupName = pStream->ReadBits(32);
        _order._crcPath = pStream->ReadBits(32);
    }
}

void COrderHoldStrict::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Group", sToken))
        _groupName = GetCRC(buf);
    else if (!str::CompareNoCase("Path", sToken))
        _order._crcPath = GetCRC(buf);
}

CScriptAction *COrderHoldStrict::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *COrderHoldStrict::GetDebugName() const {
    return "COrderHoldStrict";
}

}  // namespace fswth
