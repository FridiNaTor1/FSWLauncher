#include "fswth/script/behaviors/scriptbehaviors/CActivatePhysics.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/physics/CHavokUtils.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivatePhysics> g_CActivatePhysics("[CActivatePhysicsDescriptor]");
[[maybe_unused]] static CRC crcOnPhysics = RegisterScriptAction<CActivatePhysics>(&CActivatePhysics::OnPhysics,
        CRC("CActivatePhysics::OnPhysics"));

CActivatePhysics::CActivatePhysics() {
    _crcPropName = CRC();
    _fForce = 0.0f;
}

void CActivatePhysics::OnActivate(bool Activated) {
    Setup();
    _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnPhysics, _tActivate, 0.0f);
}

bool CActivatePhysics::Setup() {
    return true;
}

bool CActivatePhysics::ActivatePhysicsObject(CRC crcName) {
    ZeroObject *pObject = CPropManager::Get().FindProp(crcName);
    if (!pObject)
        pObject = CPropManager::Get().FindStaticProp(_crcPropName);
    if (!pObject)
        return false;
    CHavokUtils::ActivateScript(pObject);
    return true;
}

bool CActivatePhysics::OnPhysics() {
    ActivatePhysicsObject(_crcPropName);
    return false;
}

void CActivatePhysics::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("PropName", sToken))
        _crcPropName = GetCRC(buf);
    else if (!str::CompareNoCase("Force", sToken))
        _fForce = GetFloat(buf);
}

CScriptAction *CActivatePhysics::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
