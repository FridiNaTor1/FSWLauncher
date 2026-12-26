#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroDynamicArray.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/objects/havok/CPhysicalVehicleStreamController.h"

namespace fswth {

enum TVehicleStreamVersion : int {
    VEHICLE_STREAM_VERSION_1, VEHICLE_STREAM_VERSION_2, VEHICLE_STREAM_VERSION_3, VEHICLE_STREAM_VERSION_4,
};

class CPhysicalVehicleStreamPlayer : public CPhysicalVehicleStreamController {
public:
    CPhysicalVehicleStreamPlayer(const CPhysicalVehicleStreamPlayer &) = default;
    CPhysicalVehicleStreamPlayer(CPhysicalVehicle *pPhysicalVehicle, const char *sStreamName,
            CBitStream *pFileStream, bool bEngineSound);
    virtual ~CPhysicalVehicleStreamPlayer();
    virtual void Update(float fDeltaTime) override;
    bool ReadFrame(float &fSteer, ZeroVector3 &pos, ZeroQuaternion &rot, CRC &kSound);
    bool StreamHasMoreData();
    void UpdateStream(float fDeltaTime);
    virtual int GetAvoidancePoints(ZeroVector3 *paPoints, int maxPoints) override;
    TVehicleStreamVersion GetVersion() const;
    virtual void DebugRender(ZeroCamera *pCamera) override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    virtual void SaveControllerInitData(CBitStream *pStream) override;
    void SetStreamName(char *);
    char *GetStreamName();
    CPhysicalVehicleStreamPlayer &operator=(const CPhysicalVehicleStreamPlayer &) = default;

    CBitStream *_pStream;
    TVehicleStreamVersion _eStreamVersion;
    bool _bOwnStream;
    ZeroVector3 _vStreamPos;
    ZeroVector3 _vStreamLinVel;
    ZeroVector3 _vStreamAngVel;
    ZeroVector3 _vMyLinImpulse;
    ZeroVector3 _vMyAngImpulse;
    unsigned int _FutureMarkerCount;
    ZeroDynArray<ZeroVector3,16> _FuturePositionNodeList;
    char _szStreamName[256];
};

}  // namespace fswth
