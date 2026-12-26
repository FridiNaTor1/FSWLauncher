#include "fswth/script/behaviors/ai_behaviors/COrderDespawn.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CGroupOrder.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<COrderDespawn> g_COrderDespawn("[COrderDespawnDescriptor]");

COrderDespawn::COrderDespawn() {
    _order.ClearData();
    _order._bCustomOrder = true;
    _order._cIdle = CRC("Despawn");
    _order._eMovementSpeed = CGroupOrder::MOVEMENT_SPRINT;
    _groupName = CRC();
}

bool COrderDespawn::Setup() {
    _order._cOrderName = id;
    CGroupManager::Get().GiveOrder(_groupName, _order);
    return false;
}

void COrderDespawn::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteBits(_groupName.crc, 32);
        pStream->WriteBits(_order._crcPath.crc, 32);
        pStream->WriteBit(_order._eMovementSpeed != CGroupOrder::MOVEMENT_SPRINT);
    } else if (pass == LSP_LOAD) {
        _groupName = pStream->ReadBits(32);
        _order._crcPath = pStream->ReadBits(32);
        if (pStream->ReadBit())
            _order._eMovementSpeed = CGroupOrder::MOVEMENT_SLOWADVANCE;
    }
}

void COrderDespawn::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Walk", sToken)) {
        if (GetInt(buf) == 1)
            _order._eMovementSpeed = CGroupOrder::MOVEMENT_SLOWADVANCE;
    } else if (!str::CompareNoCase("Group", sToken)) {
        _groupName = GetCRC(buf);
    } else if (!str::CompareNoCase("DespawnPath", sToken)) {
        _order._cIdlePath = GetCRC(buf);
    }
}

CScriptAction *COrderDespawn::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *COrderDespawn::GetDebugName() const {
    return "COrderDespawn";
}

}  // namespace fswth
