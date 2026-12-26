#pragma once
#include "fswth/fwd.h"
#include "fswth/script/gameplayobjects/CContainerObject.h"

namespace fswth {

class CSoldierStorage : public CContainerObject {
public:
    virtual ~CSoldierStorage();
    virtual CCore *GetParentCore() override;
    void SetParentCore(CCore *pParent);
    virtual void ClearData() override;
    virtual void Update(float fElapsedTime) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CSoldierStorage(const CSoldierStorage &) = default;
    CSoldierStorage(int iID);
    CSoldierStorage();
    CSoldierStorage &operator=(const CSoldierStorage &) = default;

    CCore *_pParentCore;
};

}  // namespace fswth
