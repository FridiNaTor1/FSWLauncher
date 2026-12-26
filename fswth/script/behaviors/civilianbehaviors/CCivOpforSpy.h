#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptTrigger.h"

namespace fswth {

class CCivOpforSpy : public CScript {
public:
    virtual CScriptAction *CreateLocalScriptAction(CRC, CExpression *, float) override;
    CCivOpforSpy();
    virtual void Setup();
    virtual void OnActivate(bool Activated) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool OnSeeEnemy();
    bool OnArrived();
    virtual void ParseLine(const char *token, char *buf) override;

    bool _bUseTriggerList;
    ZeroList<CRC> _lTriggerList;
    ZeroList<char> _lBooleanList;
    CRC _crcUnit[4];
    CRC _crcLocation;
    EntityID _Spy;
};

}  // namespace fswth
