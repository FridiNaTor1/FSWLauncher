#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CShellCase : public ZeroObject {
public:
    static int GetActiveShellCasings();
    CShellCase(const CShellCase &) = default;
    CShellCase(const ZeroVector3 &kPos, const ZeroVector3 &kFacing, const ZeroVector3 &kDirection, float fSpeed);
    virtual ~CShellCase();
    bool Evolve(float dt);
    bool Update(float dt, bool bFade);
    void Render(ZeroCamera *pCamera, ZeroObject *pObject);
    void OnImpulse();
    void NewRotations(float fSpeed);
    CShellCase &operator=(const CShellCase &) = default;

    ZeroVector3 _kPosition;
    ZeroVector3 _kVelocity;
    ZeroVector3 _kImpulse;
    unsigned char _bFirstImpulse : 1;
    unsigned char _bRest : 1;
    unsigned char _iRestTime;
    float _fTime;
    float _afRotations[3];
    static int _nShellCasings;
    static int _nSoundRestrict;
};

}  // namespace fswth
