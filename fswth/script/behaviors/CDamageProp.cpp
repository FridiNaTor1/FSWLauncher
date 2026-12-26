#include "fswth/script/behaviors/CDamageProp.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CDamageProp> g_CDamageProp("[CDamagePropDescriptor]");

CDamageProp::CDamageProp() {
    // Unset in the original
    _lDamage = 0;
}

void CDamageProp::OnActivate(bool bActivated) {
    _bActivated = bActivated;
    if (bActivated) {
        Setup();
        OnStart();
    }
}

bool CDamageProp::OnStart() {
    CGameObject *pProp = CPropManager::Get().FindProp(_crcPropName);
    if (!pProp)
        pProp = CPropManager::Get().FindStaticProp(_crcPropName);
    if (!pProp)
        return false;
    ZeroVector3 vDamagePosition = pProp->_WorldMtx.posit___;
    vDamagePosition.y += 1.0f;
    pProp->ApplyDamage(DAMAGE_SCRIPT, _lDamage, vDamagePosition, DAMAGE_ST_UNKNOWN, nullptr);
    return false;
}

void CDamageProp::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Prop", sToken))
        _crcPropName = GetCRC(buf);
    else if (!str::CompareNoCase("Damage", sToken))
        _lDamage = GetInt(buf);
}

CScriptAction *CDamageProp::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CDamageProp::GetDebugName() const {
    return "CDamageProp";
}

}  // namespace fswth
