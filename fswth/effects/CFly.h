#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

// What the flies and the gnats have in common; written out twice in the original
namespace InsectSwarm {
ZeroVector3 StartDirection(float up);
void Turn(ZeroVector3 &d, float dt);
float NewSpeed(float speed, float dt);
bool InSight(const ZeroVector3 &position, float distance2);
void StopSound(CSoundSource *&source, CSoundController *&controller);
void UpdateSound(CSoundSource *&source, CSoundController *&controller, const ZeroVector3 &position,
        const ZeroVector3 &velocity);
struct Dot {
    ZeroVector3 position;
    float alpha;
    const void *owner;  // the insect
};
float DotSize(float depth, float distance2, float projection);  // in metres; projection: 1 / tan of half the view
void Draw(ZeroMaterial *&material, const char *name, const std::vector<Dot> &dots);
}  // namespace InsectSwarm

class CFlyTarget {
public:
    CFlyTarget(const ZeroMatrix &, const ZeroVector3 &, int, float, float);
    CFlyTarget(const ZeroVector3 &kPosition, int nMaxFlies, float fDelay, float fLifetime);

    ZeroMatrix _kMatrix;
    ZeroVector3 _kExtents;
    float _fTime;
    float _fDelay;
    float _fLifetime;
    int _nMaxFlies;
    int _nFlies;
};

class CFly : public CEffect {
public:
    static void CreateTarget(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, int nMaxFlies, float fDelay,
            float fLifetime);
    static void CreateTarget(const ZeroVector3 &kPosition, int nMaxFlies, float fDelay, float fLifetime);
    static void CreateFlies(int nMaxFlies);
    static void UpdateData(float dt);
    static void RenderAll(ZeroCamera *pCamera);
    static void Cleanup();
    CFly(const CFly &) = default;
    CFly(CFlyTarget *pTarget, const ZeroVector3 &kPos);
    virtual ~CFly();
    virtual bool Update(float dt) override;
    static void StopSound();
    static void UpdateSound(ZeroCamera *pCamera);
    virtual void Render(ZeroCamera *pCamera) override;
    CFly &operator=(const CFly &) = default;

    CFlyTarget *_pTarget;
    ZeroVector3 _kPos;
    ZeroVector3 _kDirection;
    float _fSpeed;
    float _fTime;
    static ZeroList<CFly *> _kFlies;
    static ZeroMaterial *_pMaterial;
    static ZeroList<CFlyTarget *> _kDelayedTargets;
    static ZeroList<CFlyTarget *> _kTargets;
    static CSoundSource *_pSoundSource;
    static CSoundController *_pSoundController;
};

}  // namespace fswth
