#include "fswth/script/behaviors/scriptbehaviors/CCallAirstrikes.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/objects/special_assets/CAirstrikeChopper.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCallAirstrike> g_CCallAirstrike("[CCallAirstrikeDescriptor]");

CCallAirstrike::CCallAirstrike() {}

void CCallAirstrike::OnActivate(bool) {
    CCore *pCaller = CSpawnManager::Get().GetCore(_cCaller);
    if (!pCaller) {
        CRC crcGroup;
        if (_cCaller == CRC("ALPHA"))
            crcGroup = CFactionManager::Get().GetUSAlpha();
        else if (_cCaller == CRC("BRAVO"))
            crcGroup = CFactionManager::Get().GetUSBravo();
        else if (_cCaller == CRC("CHARLIE"))
            crcGroup = CFactionManager::Get().GetUSCharlie();
        else
            pCaller = FindWildcard(_cCaller);
        if (crcGroup.GetCRC()) {
            CGroup *pGroup = CGroupManager::Get().GetGroup(crcGroup);
            if (!pGroup)
                return;
            if (pGroup->GetTeam() && pGroup->GetTeam()->GetRoot()->GetLeader())
                pCaller = pGroup->GetTeam()->GetRoot()->GetLeader()->_pCore;
            else if (pGroup->_memberList.GetFirst())
                pCaller = pGroup->_memberList.GetFirst()->info;
        }
    }
    if (!pCaller)
        return;
    const CLocator *pLocator = CScriptManager::Get().GetLocator(_cLocator);
    const CRC crcFaction = pCaller->_cFaction;
    if (!CAirstrikeChopper::Get().GetNumAirstrikes(crcFaction))
        CAirstrikeChopper::Get().AddAirstrikes(crcFaction, 1, false);
    CAirstrikeChopper::Get().StartAirstrike(pLocator->GetPosition(), pCaller);
}

void CCallAirstrike::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Caller", sToken))
        _cCaller = GetCRC(buf);
    else if (!str::CompareNoCase("Locator", sToken))
        _cLocator = GetCRC(buf);
}

CScriptAction *CCallAirstrike::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
