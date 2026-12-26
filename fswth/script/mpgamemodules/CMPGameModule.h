#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CMPGameModule {
public:
    enum TModuleType : int {
        EXPLOSIVES, CAPTURE, KOH, UNKNOWN,
    };

    CMPGameModule(const CMPGameModule &) = default;
    CMPGameModule(CMultiplayerGameManager *pManager);
    CMPGameModule();
    virtual ~CMPGameModule();
    virtual void Reset() = 0;
    virtual void Update(float) = 0;
    virtual void Render(ZeroCamera *) = 0;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CCore *GetClosestSoldierCore(const ZeroVector3 &vPos, float fMaxDistance);
    CMPGameModule::TModuleType GetModuleType();
    CMPGameModule &operator=(const CMPGameModule &) = default;

    CMultiplayerGameManager *_pManager;
    CMPGameModule::TModuleType _moduleType;
    static ZeroColor red;
    static ZeroColor lightRed;
    static ZeroColor green;
    static ZeroColor lightGreen;
    static ZeroColor blue;
    static ZeroColor lightBlue;
    static ZeroColor black;
    static ZeroColor white;
    static ZeroColor grey;
    static ZeroColor yellow;
    static ZeroColor orange;
    static ZeroColor purple;
    static ZeroColor none;
};

}  // namespace fswth
