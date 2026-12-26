#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CCapturableSpawnNode : public CPhysicalObject {
public:
    virtual ~CCapturableSpawnNode();
    virtual CRC GetDescriptionKey() override;
    virtual void ClearData() override;
    virtual void UseObject(CCore *pUser) override;
    virtual bool CanUseObject(CCore *pUser) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    void SetData(CRC, CRC, CRC, CRC);
    CCapturableSpawnNode(const CCapturableSpawnNode &) = default;
    CCapturableSpawnNode(int iID);
    CCapturableSpawnNode();
    bool CoreInCaptureGroup(CCore *pCore);
    bool CoreCanCaptureNode(CCore *pUser);
    CCapturableSpawnNode &operator=(const CCapturableSpawnNode &) = default;

    CRC _cNodeCapturedTrig;
    CRC _cDescKey;
    CSpawnNode *_pSpawnNode;
    CBoxTrigger *_pCaptureArea;
    CGroupDefinition *_pCaptureGroupDef;
};

}  // namespace fswth
