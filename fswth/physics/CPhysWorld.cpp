#include "fswth/physics/CPhysWorld.h"

#include <algorithm>
#include <vector>

#include "fswth/effects/CDecalManager.h"
#include "fswth/effects/particles/CParticleManager.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/physics/character/CCharPhys.h"
#include "fswth/physics/dynamics/CMassPart.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"

namespace fswth {

CPhysicalWorld::CPhysicalWorld() {
    _MGList.count = 0;
    _MGList.last = nullptr;
    _MGList.first = nullptr;
    _CCList.count = 0;
    _CCList.last = nullptr;
    _CCList.first = nullptr;
}

static bool CmpLODHuman(const LODHuman &l1, const LODHuman &l2) {
    return l1.dist < l2.dist;
}

void CPhysicalWorld::Evolve(float t) {
    // The people near the camera get the finer meshes; in a cinematic the four nearest
    const auto Distance = [&](const CHuman *pHuman) {
        const local_players::Scope nearest(split_screen::GetNearest(pHuman->_pCtHead->GetWorldPositionFast()));
        const ZeroCamera *pCamera = ZeroVideo::GetVideo()->GetCamera();
        const float fZoom = pCamera->viewport.zoomFactor;
        const float fScale = 1.0f / (fZoom * fZoom) * (1.0f / (fZoom * fZoom));
        return (pCamera->GetWorldPositionFast() - pHuman->_pCtHead->GetWorldPositionFast()).GetLengthSq() * fScale;
    };
    if (CCinematicManager::Get().IsCineractiveMode()) {
        std::vector<LODHuman> humans;
        for (ZeroList<CPhysicalCharacter *>::Node *n = _CCList.GetFirst(); n; n = n->GetNext()) {
            CHuman *pHuman = n->info->_pOwner;
            if (pHuman->IsHidden() || pHuman->IsGPUCulled())
                pHuman->_CurLOD = 2;
            else
                humans.push_back({Distance(pHuman), pHuman});
        }
        std::stable_sort(humans.begin(), humans.end(), CmpLODHuman);
        for (size_t i = 0; i < humans.size(); i++)
            humans[i].human->_CurLOD = i < 4 ? 0 : i < 8 ? 1 : 2;
    } else {
        for (ZeroList<CPhysicalCharacter *>::Node *n = _CCList.GetFirst(); n; n = n->GetNext()) {
            CHuman *pHuman = n->info->_pOwner;
            const float fDistance = Distance(pHuman);
            const float fNear = pHuman->_CurLOD > 0 ? 9.0f : 12.25f, fMiddle = pHuman->_CurLOD > 1 ? 36.0f : 42.899998f;
            pHuman->_CurLOD = fDistance < fNear ? 0 : fDistance < fMiddle ? 1 : 2;
        }
    }
    for (ZeroList<CPhysicalCharacter *>::Node *n = _CCList.GetFirst(); n; n = n->GetNext())
        n->info->Evolve(t);
    g_bForceUpdateCharacters = false;
    for (ZeroList<CMassParticleGroup *>::Node *n = _MGList.GetFirst(); n; n = n->GetNext())
        n->info->Evolve(t);
    CProjectileManager::Get().Update(t);
    CDecalManager::Get().Update(t);
    CParticleManager::Get().Update(t);
}

bool CPhysicalWorld::AddCharacter(CPhysicalCharacter *pChar) {
    if (!pChar)
        return false;
    _CCList.Append(pChar);
    return true;
}

bool CPhysicalWorld::RemoveCharacter(CPhysicalCharacter *pChar) {
    if (!pChar)
        return false;
    _CCList.Remove(pChar);
    return true;
}

bool CPhysicalWorld::AddParticleGroup(CMassParticleGroup *pPartGroup) {
    if (!pPartGroup)
        return false;
    _MGList.Append(pPartGroup);
    return true;
}

bool CPhysicalWorld::RemoveParticleGroup(CMassParticleGroup *pPartGroup) {
    if (!pPartGroup)
        return false;
    _MGList.Remove(pPartGroup);
    return true;
}

CPhysicalWorld::~CPhysicalWorld() {}

void CPhysicalWorld::DebugRenderParticles(ZeroCamera *pCamera) {
    for (ZeroList<CMassParticleGroup *>::Node *n = _MGList.GetFirst(); n; n = n->GetNext())
        n->info->DebugRender(pCamera);
}

}  // namespace fswth
