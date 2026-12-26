#pragma once
#include "fswth/fwd.h"
#include "fswth/effects/CEffects.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CGnatPosition {
public:
    CGnatPosition(const ZeroMatrix &, const ZeroVector3 &, int, float);

    ZeroMatrix _kMatrix;
    ZeroVector3 _kExtents;
    float _fTime;
    float _fDelay;
    int _nMaxGnats;
    int _nGnats;
    ZeroVector3 _SpawnPos;
};

class CGnat : public CEffect {
public:
    static void CreateEmitter(const ZeroMatrix &kMatrix, const ZeroVector3 &kExtents, int nMaxGnats, float fDelay);
    static void CreateGnats(int nMaxGnats);
    static void UpdateData(float dt);
    static void RenderAll(ZeroCamera *pCamera);
    static void Cleanup();
    CGnat(const CGnat &) = default;
    CGnat(CGnatPosition *pEmitter, const ZeroVector3 &kPos);
    virtual ~CGnat();
    void FollowSoldiers();
    void Separate(CGnat **lplpGnats, int numGnats);
    void Separate(ZeroList<CGnat *> &kList);
    void Align(CGnat **lplpGnats, int numGnats);
    void Align(ZeroList<CGnat *> &kList);
    void Cohes(CGnat **lplpGnats, int numGnats);
    void Cohes(ZeroList<CGnat *> &kList);
    int GetLocalGnats(CGnat **lplpOutGnats, int buffSize);
    bool GetLocalGnats(ZeroList<CGnat *> &kList);
    virtual bool Update(float dt) override;
    static void StopSound();
    static void UpdateSound(ZeroCamera *pCamera);
    virtual void Render(ZeroCamera *pCamera) override;
    CGnat &operator=(const CGnat &) = default;

    CGnatPosition *_pEmitter;
    ZeroVector3 _kPos;
    ZeroVector3 _kDirection;
    float _fSpeed;
    float _fTime;
    float _fGround;
    static float _fLocalDistance;
    static ZeroList<CGnat *> _kGnats;
    static ZeroMaterial *_pMaterial;
    static float _fSeparateStrength;
    static float _fAlignStrength;
    static float _fCohesStrength;
    static ZeroList<CGnatPosition *> _kDelayedEmitters;
    static ZeroList<CGnatPosition *> _kEmitters;
    static CSoundSource *_pSoundSource;
    static CSoundController *_pSoundController;
};

}  // namespace fswth
