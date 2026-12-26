#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CCubbyHole : public CPhysicalObject {
public:
    virtual ~CCubbyHole();
    virtual CRC GetDescriptionKey() override;
    virtual void Update(float fElapsedTime) override;
    virtual void ClearData() override;
    virtual void UseObject(CCore *pUser) override;
    virtual bool CanUseObject(CCore *pUser) override;
    virtual void SetPosition(const ZeroVector3 &vPosition) override;
    void SetData(CRC, CRC, CRC, CRC, bool, bool, bool, ZeroList<CRC> &, int, float, int, int);
    CCubbyHole(const CCubbyHole &) = default;
    CCubbyHole(int iID);
    CCubbyHole();
    bool CoreInCaptureGroup(CCore *pCore);
    bool FactionInAttritionList(CRC);
    CCubbyHole &operator=(const CCubbyHole &) = default;

    CSpawnNode *_pSpawnNode;
    CBoxTrigger *_pCaptureArea;
    CBoxTrigger *_pDeactivationArea;
    CRC _cOwnerFaction;
    CGroupDefinition *_pCaptureGroupDef;
    float _fUpdateCounter;
    bool _bIsDespawnPoint;
    ZeroList<CRC> _hostileAttritionFactions;
    int _iAttritionAmount;
    float _fAttritionInterval;
    int _iReservesOnCapture;
    int _iAttritionOnLoss;
};

}  // namespace fswth
