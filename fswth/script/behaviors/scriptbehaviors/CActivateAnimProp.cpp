#include "fswth/script/behaviors/scriptbehaviors/CActivateAnimProp.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CAnimationTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateAnimProp> g_CActivateAnimProp("[CActivateAnimPropDescriptor]");
[[maybe_unused]] static CRC crcOnPropDone = RegisterScriptAction<CActivateAnimProp>(&CActivateAnimProp::OnPropDone,
        CRC("CActivateAnimProp::OnPropDone"));
[[maybe_unused]] static CRC crcOnActivateProp = RegisterScriptAction<CActivateAnimProp>(
        &CActivateAnimProp::OnActivateProp, CRC("CActivateAnimProp::OnActivateProp"));

CActivateAnimProp::CActivateAnimProp() {
    _crcDoneTrigger = CRC();
    _crcProp = CRC();
    _pProp = nullptr;
    _bHiddenFromStart = false;
    _bSpecifyAnim = false;
    _bLoop = false;
}

bool CActivateAnimProp::Setup() {
    _pProp = CPropManager::Get().FindAnimProp(_crcProp);
    _pProp->Activate(false);
    if (_bHiddenFromStart)
        _pProp->SetHidden(true);
    return true;
}

void CActivateAnimProp::OnActivate(bool bActivated) {
    Setup();
    _tActivate = SetupTriggerFromParsed(_lTriggerList, _lBooleanList, nullptr);
    CreateScriptAction(this, crcOnActivateProp, _tActivate, 0.0f);
}

bool CActivateAnimProp::OnActivateProp() {
    _pProp->SetHidden(false);
    if (_bSpecifyAnim)
        _pProp->StartAnimation(_cAnim, _bLoop, 0.0f, 1.0f);
    _pProp->Activate(true);
    CreateScriptAction(this, crcOnPropDone, CAnimationTrigger::CreateTrigger(_crcProp), 0.0f);
    return false;
}

bool CActivateAnimProp::OnPropDone() {
    CManualTrigger::SetManualTrigger(_crcProp, true, CRC());
    return false;
}

void CActivateAnimProp::ParseLine(const char *sToken, char *buf) {
    if (!str::CompareNoCase("Trigger", sToken))
        ParseTriggerItem(buf, _lTriggerList, _lBooleanList);
    else if (!str::CompareNoCase("Animprop", sToken))
        _crcProp = GetCRC(buf);
    else if (!str::CompareNoCase("HiddenFromStart", sToken))
        _bHiddenFromStart = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Loop", sToken))
        _bLoop = GetInt(buf) == 1;
    else if (!str::CompareNoCase("SpecifyAnimation", sToken))
        _bSpecifyAnim = GetInt(buf) == 1;
    else if (!str::CompareNoCase("Animation", sToken))
        _cAnim = GetCRC(buf);
}

CScriptAction *CActivateAnimProp::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
