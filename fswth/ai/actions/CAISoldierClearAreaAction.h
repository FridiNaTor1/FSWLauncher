#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/CAIAction.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

class CAISoldierClearAreaActionSetup : public CAIActionSetup {
public:
    CAISoldierClearAreaActionSetup(const CAISoldierClearAreaActionSetup &) = default;
    CAISoldierClearAreaActionSetup(CAISoldier *pSoldier, const ZeroVector3 &areaExtents,
            const ZeroMatrix &areaMatrix, ZeroVector3 *pPreferredDir);
    CAISoldierClearAreaActionSetup();
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAISoldierClearAreaActionSetup &operator=(const CAISoldierClearAreaActionSetup &) = default;

    CAISoldierClearAreaAction *_pType{};
    ZeroMatrix _Matrix{};
    ZeroVector3 _Extents{};
    ZeroVector3 _PreferredDir{};
    bool _bUsePreferredDir{};
};

class CAISoldierClearAreaAction : public CAIAction {
public:
    virtual CRC GetTypeName() override;
    virtual const char *GetDebugName() const override;
    static CAIAction *CreateNewInstance();
    bool Init(CAISoldierClearAreaActionSetup *pSetup);
    virtual bool Process(float dt) override;
    ZeroVector3 &GetClearPos();
    virtual CAIAction *GetClearActionPtr() override;
    virtual TAIActionQueueType GetDefaultQueue() override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    bool ClearPosAvailable(ZeroVector3 &pos);
    bool PointIsClear(ZeroVector3 &point);
    bool FindClearPos(ZeroList<ZeroVector3> *pTakenList, ZeroVector3 &outP);

    CAISoldierClearAreaActionSetup _Data{};
    float _StartDelay{};
    ZeroVector3 _ClearPos{};
    static CRC _TypeName;
};

}  // namespace fswth
