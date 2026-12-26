#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

class CHumanCore : public CCore {
public:
    CHumanCore(const CHumanCore &) = default;
    CHumanCore();
    virtual ~CHumanCore();
    virtual void ClearData() override;
    virtual void DestroyEntity() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void AttachToGroup(CGroup *pGroup) override;
    virtual void DetachFromGroup() override;
    virtual unsigned short GetSide() override;
    virtual void SetSide(unsigned short side) override;
    virtual const char *GetDisplayName() override;
    virtual const char *GetVoiceName();
    CHumanCore &operator=(const CHumanCore &) = default;

    CRC _cMesh;
    CRC _cHead;
    unsigned short _iSide;
    CRC _cScript;
    char _szDisplayName[60];
    char _szVoiceName[60];
    static const int MAX_NAME_SIZE;
};

}  // namespace fswth
