#include "fswth/script/triggers/CUnsafeGrenadeTrigger.h"

#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/network/player_view.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/TriggerHelpers.h"

namespace fswth {

const CRC CUnsafeGrenadeTrigger::_crcTrigger = CScriptManager::Get().AttachCreator(
        CUnsafeGrenadeTrigger::CreateInstance, "CUnsafeGrenadeTrigger");

CTrigger CUnsafeGrenadeTrigger::CreateTrigger() {
    return CTrigger(new CUnsafeGrenadeTrigger());
}

bool CUnsafeGrenadeTrigger::Update(float fDelta) {
    if (!player_view::Any([](const player_view::View &view) {
            return view.Has(player_view::GRENADE_CURSOR) || view.Has(player_view::TARGET_CURSOR);
        }))
        return false;
    CFactionManager &factions = CFactionManager::Get();
    const EntityID leaders[] = {CHumanScript::FindEntityIDByRole(CAISoldier::ROLE_TEAMLEADER, factions.GetUSAlpha()),
            CHumanScript::FindEntityIDByRole(CAISoldier::ROLE_TEAMLEADER, factions.GetUSBravo()),
            CHumanScript::FindEntityIDByRole(CAISoldier::ROLE_TEAMLEADER, factions.GetUSCharlie())};
    return player_view::Any([&](const player_view::View &view) {
        if (!view.Has(player_view::GRENADE_CURSOR) && !view.Has(player_view::TARGET_CURSOR))
            return false;
        const ZeroVector3 target = view.Has(player_view::GRENADE_CURSOR) ? view.grenadePos : view.aim;
        return std::any_of(std::begin(leaders), std::end(leaders), [&](const EntityID &leader) {
            return leader.IsValid() && DistanceSq2D(CHumanScript::GetPosition(leader), target) < 40.0f;
        });
    }, player_view::GRENADE | player_view::AIM);
}

CUnsafeGrenadeTrigger::CUnsafeGrenadeTrigger() : CTriggerExpression(true) {}  // inlined

void CUnsafeGrenadeTrigger::Clear() {}

CExpression *CUnsafeGrenadeTrigger::CreateInstance(CBitStream *pStream) {
    return new CUnsafeGrenadeTrigger();
}

CRC CUnsafeGrenadeTrigger::GetTypeID() const {
    return _crcTrigger;
}

}  // namespace fswth
