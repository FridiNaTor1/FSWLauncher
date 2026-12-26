#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/objects/havok/CPhysicalVehicleStreamController.h"

namespace fswth {

class CPhysicalVehicleStreamRecorder : public CPhysicalVehicleStreamController {
public:
    CPhysicalVehicleStreamRecorder(const CPhysicalVehicleStreamRecorder &) = default;
    CPhysicalVehicleStreamRecorder(CPhysicalVehicle *pPhysicalVehicle, ZeroObject *pZeroObject);
    virtual ~CPhysicalVehicleStreamRecorder();
    virtual void Update(float fDeltaTime) override;
    virtual void Reset() override;
    void WriteFrame(const CPhysicalVehicleInput &input, const ZeroVector3 &pos, const ZeroQuaternion &rot,
            const CRC &kSound, bool bForce);
    void UpdateStream(float fDeltaTime);
    void SaveToDisk(const char *pszFilename);
    static const char *InsertSoundCue(const char *pFilename, CRC, int);
    CPhysicalVehicleStreamRecorder &operator=(const CPhysicalVehicleStreamRecorder &) = default;

    ZeroMatrix _originalMatrix;
    CBitStream *_pStream;
    ZeroObject *_pZeroObject;
    bool _bOwnStream;
};

}  // namespace fswth
