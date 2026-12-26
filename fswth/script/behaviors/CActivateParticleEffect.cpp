#include "fswth/script/behaviors/CActivateParticleEffect.h"

#include "fswth/effects/particles/CParticleEffect.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateParticleEffect> g_CActivateParticleEffect("[CActivateParticleEffectDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CActivateParticleEffect>(&CActivateParticleEffect::OnStart, CRC("CActivateParticleEffect::OnStart"));

CActivateParticleEffect::CActivateParticleEffect() {
    _pParticleEffect = nullptr;
}

CActivateParticleEffect::~CActivateParticleEffect() {
    if (_pParticleEffect)
        _pParticleEffect->Release();
}

bool CActivateParticleEffect::Setup() {
    return true;
}

void CActivateParticleEffect::OnActivate(bool bActivated) {
    if (bActivated)
        OnStart();
}

bool CActivateParticleEffect::OnStart() {
    const CLocator *pLocator = CScriptManager::Get().GetLocator(_crcLocator);
    CProp *pParent = CPropManager::Get().FindProp(_crcProp);
    if (pLocator)
        _pParticleEffect = CParticleManager::Get().CreateEffect(_crcParticleType, pLocator->_position);
    if (pParent)
        _pParticleEffect = CParticleManager::Get().CreateEffect(_crcParticleType, pParent, ZeroVector3(0.0f, 0.0f, 0.0f));
    if (_pParticleEffect)
        _pParticleEffect->AddRef();
    return false;
}

void CActivateParticleEffect::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("ParticleType", sToken))
        _crcParticleType = GetCRC(buf);
    else if (!str::CompareNoCase("Locator", sToken))
        _crcLocator = GetCRC(buf);
    else if (!str::CompareNoCase("Prop", sToken))
        _crcProp = GetCRC(buf);
}

CScriptAction *CActivateParticleEffect::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CActivateParticleEffect::GetDebugName() const {
    return "CActivateParticleEffect";
}

}  // namespace fswth
