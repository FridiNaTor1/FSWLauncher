#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

struct LODHuman {
    float dist;
    CHuman *human;
};

class CPhysicalWorld {
public:
    CPhysicalWorld(const CPhysicalWorld &) = default;
    CPhysicalWorld();
    void Evolve(float t);
    bool AddCharacter(CPhysicalCharacter *pChar);
    bool RemoveCharacter(CPhysicalCharacter *pChar);
    bool AddParticleGroup(CMassParticleGroup *pPartGroup);
    bool RemoveParticleGroup(CMassParticleGroup *pPartGroup);
    void DebugRenderParticles(ZeroCamera *pCamera);
    ~CPhysicalWorld();
    CPhysicalWorld &operator=(const CPhysicalWorld &) = default;

    ZeroList<CMassParticleGroup *> _MGList;
    ZeroList<CPhysicalCharacter *> _CCList;
};

}  // namespace fswth
