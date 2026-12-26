#include "fswth/script/behaviors/scriptbehaviors/CHideProp.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CHideProp> g_CHideProp("[CHidePropDescriptor]");

CHideProp::CHideProp() {
    _bHide = false;
    _bDeactivate = true;
}

void CHideProp::OnActivate(bool Activated) {
    HideProp(Activated ? _bHide : !_bHide);
    if (Activated)
        Finished();
}

void CHideProp::HideProp(bool bHide) {
    if (CProp *pProp = CPropManager::Get().FindProp(_cProp))
        pProp->SetHidden(bHide);
    else if (CAnimProp *pAnimProp = CPropManager::Get().FindAnimProp(_cProp))
        pAnimProp->SetHidden(bHide);
    else if (CGameObject *pStaticProp = CPropManager::Get().FindStaticProp(_cProp))
        pStaticProp->SetHidden(bHide);
}

void CHideProp::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Prop", sToken))
        _cProp = GetCRC(buf);
    else if (!str::CompareNoCase("Hide", sToken))
        _bHide = GetInt(buf) == 1;
}

CScriptAction *CHideProp::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
