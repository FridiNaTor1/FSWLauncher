#include "fswth/script/mpgamemodules/CMPGameModule.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

ZeroColor CMPGameModule::red = ZeroColor(0xffff0000);
ZeroColor CMPGameModule::lightRed = ZeroColor(0xffff6464);
ZeroColor CMPGameModule::green = ZeroColor(0xff00ff00);
ZeroColor CMPGameModule::lightGreen = ZeroColor(0xff64ff64);
ZeroColor CMPGameModule::blue = ZeroColor(0xff0000ff);
ZeroColor CMPGameModule::lightBlue = ZeroColor(0xff6464ff);
ZeroColor CMPGameModule::black = ZeroColor(0xff000000);
ZeroColor CMPGameModule::white = ZeroColor(0xffffffff);
ZeroColor CMPGameModule::grey = ZeroColor(0xff808080);
ZeroColor CMPGameModule::yellow = ZeroColor(0xffffff00);
ZeroColor CMPGameModule::orange = ZeroColor(0xffff8014);
ZeroColor CMPGameModule::purple = ZeroColor(0xffff32ff);
ZeroColor CMPGameModule::none = ZeroColor(0x00ffffff);

CMPGameModule::CMPGameModule(CMultiplayerGameManager *pManager) {
    _pManager = pManager;
    _moduleType = UNKNOWN;
}

CMPGameModule::CMPGameModule() {
    _pManager = nullptr;
    _moduleType = UNKNOWN;
}

CMPGameModule::~CMPGameModule() {}

CCore *CMPGameModule::GetClosestSoldierCore(const ZeroVector3 &vPos, float fMaxDistance) {
    CCore *pClosest = nullptr;
    for (auto *pNode = CSpawnManager::Get()._CoreList.GetFirst(); pNode; pNode = pNode->next) {
        CAISoldier *pSoldier = pNode->info->GetAISoldier();
        if (!pSoldier || pSoldier->IsOut())
            continue;
        if (!pSoldier->_pCore->_pScript ||
                pSoldier->_pCore->GetGroupMemberScript()->_eController != CEntityScript::CONTROLLER_HUMAN)
            continue;
        const ZeroVector3 pos = pSoldier->GetWorldPos();
        const float x = pos.x - vPos.x, z = pos.z - vPos.z;
        const float fDist = Zero_sqrt(x * x + z * z);
        if (fDist < fMaxDistance) {
            pClosest = pNode->info;
            fMaxDistance = fDist;
        }
    }
    return pClosest;
}

void CMPGameModule::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_LINK_LOAD)
        _pManager = CScriptManager::Get()._pMPGameManager;
}

CMPGameModule::TModuleType CMPGameModule::GetModuleType() {
    return _moduleType;  // inlined
}

}  // namespace fswth
