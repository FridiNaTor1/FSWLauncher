#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/script/gameplayobjects/CPhysicalObject.h"

namespace fswth {

class CScoreZone : public CPhysicalObject {
public:
    virtual ~CScoreZone();
    virtual void Update(float fElapsedTime) override;
    virtual void ClearData() override;
    void SetScoreTrigger(CRC);
    void SetShowObjective(bool);
    void SetObjectiveMsg(CRC);
    void SetDespawnOnCapture(bool);
    CScoreZone(const CScoreZone &) = default;
    CScoreZone(int iID);
    CScoreZone();
    CScoreZone &operator=(const CScoreZone &) = default;

    float _fZoneRadius;
    CRC _cScoreTrigger;
    CScoreZoneObjective *_pZoneObjective;
    CRC _cScoreObjectiveMsg;
    bool _bShowScoreObjective;
    bool _bDespawnOnCapture;
};

}  // namespace fswth
