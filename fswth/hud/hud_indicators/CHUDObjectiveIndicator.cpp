#include "fswth/hud/hud_indicators/CHUDObjectiveIndicator.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDTeamData.h"
#include "fswth/hud/hud_util/UIMesh.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/runtime/local_players.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

static ZeroObject *s_pMeshObjective;
static CUIAnimMesh s_ObjectiveMesh;
static float s_fStep;  // of the picture that is drawn

CHUDObjectiveIndicator &CHUDObjectiveIndicator::Get() {
    static local_players::PerPlayer<CHUDObjectiveIndicator> singleton;
    return *singleton;
}

CHUDObjectiveIndicator::CHUDObjectiveIndicator() {}

CHUDObjectiveIndicator::~CHUDObjectiveIndicator() {}

void CHUDObjectiveIndicator::Initialise() {}

bool CHUDObjectiveIndicator::Setup() {
    s_pMeshObjective = LoadMesh(nullptr, CRC("UI_objective_icon"), false);
    s_ObjectiveMesh._RotationAxis = ZeroVector3(0.0f, 1.0f, 0.0f);
    s_ObjectiveMesh._RotationSpeed = 0.7f;
    return true;
}

void CHUDObjectiveIndicator::Cleanup() {
    if (s_pMeshObjective)
        s_pMeshObjective->Release();
    s_pMeshObjective = nullptr;
}

void CHUDObjectiveIndicator::Update(float dt) {
    if (local_players::Current())
        return;  // one sign for the pictures of all players
    s_fStep = dt;
    s_ObjectiveMesh.Update(dt);
}

static void Draw(ZeroCamera *pCam, const ZeroVector3 &pos, const ZeroColor &color) {
    s_ObjectiveMesh.SetPos(ZeroVector3(pos.x, pos.y + 1.6f, pos.z));
    s_ObjectiveMesh._pMesh = s_pMeshObjective;
    s_ObjectiveMesh._Color = ZeroColorValue(static_cast<float>(color.r) * 0.003921569f,
            static_cast<float>(color.g) * 0.003921569f, static_cast<float>(color.b) * 0.003921569f,
            static_cast<float>(color.a) * 0.003921569f);
    // The original turns it another hundredth of a second for each time it is drawn, at 30 pictures a second
    s_ObjectiveMesh.Update(local_players::Current() ? 0.0f : s_fStep * 0.3f);
    s_ObjectiveMesh.Submit(pCam);
}

void CHUDObjectiveIndicator::Render(ZeroCamera *pCam) {
    if (!pCam)
        return;
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (CAISoldier *pSoldier = pViewed && pViewed->_pActor ? pViewed->_pActor->GetSoldierPtr() : nullptr) {
        const CAITeam *pTeam = pSoldier->GetTeam();
        if (pTeam && pTeam->_pHUDTeamData && pTeam->_pHUDTeamData->_FallbackAvailable)
            Draw(pCam, pTeam->_pHUDTeamData->_FallbackPosition, ZeroColor(0xe2, 0x8a, 0x0c, 0xff));
    }
    // the original has a colour for secondary objectives (half transparent) but leaves these out
    for (const auto *pNode = CObjectiveManager::Get()._ObjectiveList.GetFirst(); pNode; pNode = pNode->GetNext()) {
        CObjectiveManager::CObjective *pObjective = pNode->info;
        if (pObjective->IsObjectiveActive() && pObjective->CanSee(pViewed) && !pObjective->IsObjectiveSecondary())
            Draw(pCam, pObjective->GetObjectivePos(), ZeroColor(0x00, 0x00, 0xff, 0xff));
    }
}

}  // namespace fswth
