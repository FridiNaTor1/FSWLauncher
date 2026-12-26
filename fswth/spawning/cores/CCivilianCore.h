#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/spawning/cores/CHumanCore.h"

namespace fswth {

class CCivilianCore : public CHumanCore {
public:
    CCivilianCore(const CCivilianCore &) = default;
    CCivilianCore();
    virtual ~CCivilianCore();
    virtual void ClearData() override;
    void InitializeData(WLDCivilian *pWLDCivilian);
    virtual void UpdateData() override;
    virtual CAIActor *CreateEntity() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void SetCivBehavior(CCivBehavior *pBehavior);
    void RemoveCivBehavior(CCivBehavior *pBehavior);
    CCivBehavior *GetCivBehavior();
    void AssignCASEVAC(int ID, ZeroVector3 *vPosition, ZeroVector3 *vDirection);
    CCivilianCore &operator=(const CCivilianCore &) = default;

    CCivBehavior *_pBehavior;
    ZeroVector3 _vCASEVACPosition;
    ZeroVector3 _vCASEVACDirection;
    int _CASEVACID;
    bool _bCASEVACPosition;
    bool _bFemale;
};

}  // namespace fswth
