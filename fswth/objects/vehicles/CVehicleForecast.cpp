#include "fswth/objects/vehicles/CVehicleForecast.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/objects/havok/CPhysicalVehicle.h"
#include "fswth/objects/havok/CPhysicalVehicleController.h"
#include "fswth/objects/havok/CPhysicalVehicleMoveToPoint.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/spawning/cores/CCore.h"
#include <algorithm>
#include <cmath>

namespace fswth {

bool CVehicleForecast::_sbDebugDisplayClearBoxes;

// inlined
CVehicleForecast::~CVehicleForecast() {
}

CVehicleForecast::CVehicleForecast(CVehicle *pVehicle) : _pVehicle(pVehicle), _fTimeSinceAvoidanceUpdate(0.0f) {
}

void CVehicleForecast::Init() {
    _fTimeSinceAvoidanceUpdate = 0.0f;
    _vSize = _pVehicle->_LocalMtx.size;
}

// The people in the way are told of the vehicle, four times a second: the places around the car and along its path.
// Without the original's drawing of the places and people
void CVehicleForecast::Update(float fDeltaTime) {
    CPhysicalVehicleController *pController = _pVehicle->_pPhysicalVehicle->_pController;
    if (!pController)
        return;
    if (CPhysicalVehicleMoveToPoint *pMove = pController->GetMoveToPointController(); pMove && pMove->_State == CPhysicalVehicleMoveToPoint::MTP_OFF)
        return;
    UpdateVehicleAvoidance(fDeltaTime);
}

// inlined
void CVehicleForecast::UpdateVehicleAvoidance(float fDeltaTime) {
    if (!_sbDebugDisplayClearBoxes) {
        _fTimeSinceAvoidanceUpdate += fDeltaTime;
        if (_fTimeSinceAvoidanceUpdate < 0.25f)
            return;
        _fTimeSinceAvoidanceUpdate = 0.0f;
    }
    if (CCinematicManager::Get()._bCineractiveMode)
        return;
    constexpr int kMax = 16;
    ZeroMatrix aMatrices[kMax];
    ZeroVector3 aExtents[kMax], aDirs[kMax], aPoints[kMax];
    int nAreas = CalcAreaToClearSoldiersFrom(aMatrices[0], aExtents[0], aDirs[0]) ? 1 : 0;
    const int nPoints = GetAvoidancePointsFromStream(aPoints, kMax);
    for (int i = 1; i < nPoints && nAreas < kMax; i++)
        if (CalcAreaToClearSoldiersFromFromPoints(
                    aMatrices[nAreas], aExtents[nAreas], aDirs[nAreas], aPoints[i - 1], aPoints[i]))
            nAreas++;
    for (int a = 0; a < nAreas; a++) {
        const ZeroMatrix &m = aMatrices[a];
        const ZeroVector3 &kExtents = aExtents[a];
        const ZeroVector3 kPosition(m.posit___.x, m.posit___.y, m.posit___.z);
        // As in the original by the extents times the axes: an area without extents has no axis
        const ZeroVector3 kFront = ZeroVector3(m.front___.x, m.front___.y, m.front___.z).GetScale(kExtents.x).GetNormalize();
        const ZeroVector3 kRight = ZeroVector3(m.right___.x, m.right___.y, m.right___.z).GetScale(kExtents.z).GetNormalize();
        CCore *apTargets[128];
        unsigned int nTargets = CAIManager::Get().GetHumanTargetList(apTargets, 128);
        nTargets += CAIManager::Get().GetVehicleTargetList(apTargets + nTargets, 128 - nTargets);
        for (unsigned int i = 0; i < nTargets; i++) {
            CAIActor *pActor = apTargets[i]->_pActor;
            const ZeroVector3 kOffset = pActor->GetFeetPos() - kPosition;
            if (!pActor->_bAfraidOfVehicles || std::fabs(kOffset.Dot(kFront)) >= kExtents.x + 0.5f ||
                    std::fabs(kOffset.Dot(kRight)) >= kExtents.z + 0.5f)
                continue;
            CCore *pCore = pActor->_pCore;
            if (pCore && (pCore->_eType == CCore::CT_SOLDIER || pCore->_eType == CCore::CT_CIVILIAN) && pCore->_pScript)
                static_cast<CHumanScript *>(pCore->_pScript)->VehicleForecast(_pVehicle, kExtents, m);
        }
    }
}

// Around a car that moves
bool CVehicleForecast::CalcAreaToClearSoldiersFrom(ZeroMatrix &areaMatrix, ZeroVector3 &areaExtents,
        ZeroVector3 &suggestedDir) {
    ZeroVector3 kVelocity = _pVehicle->_pPhysicalVehicle->GetLinearVelocityKMH();
    if (std::sqrt(kVelocity.x * kVelocity.x + kVelocity.z * kVelocity.z) <= 0.3f)
        return false;
    kVelocity.y = 0.0f;
    const ZeroVector3 kFront = kVelocity.GetNormalize(), kUp(0.0f, 1.0f, 0.0f);
    const ZeroVector3 kRight = kFront.Cross(kUp);
    areaMatrix.front___ = ZeroVector4(kFront.x, kFront.y, kFront.z, 1.0f);
    areaMatrix.up___ = ZeroVector4(kUp.x, kUp.y, kUp.z, 1.0f);
    areaMatrix.right___ = ZeroVector4(kRight.x, kRight.y, kRight.z, 1.0f);
    areaExtents = ZeroVector3(_vSize.x * 1.3f, 0.0f, _vSize.z * 1.3f);
    areaMatrix.posit___ = _pVehicle->_WorldMtx.posit___;
    suggestedDir = ZeroVector3(kRight.x, 0.0f, kRight.z).GetNormalize();
    return true;
}

// Along a piece of the path
bool CVehicleForecast::CalcAreaToClearSoldiersFromFromPoints(ZeroMatrix &areaMatrix, ZeroVector3 &areaExtents,
        ZeroVector3 &suggestedDir, const ZeroVector3 &p1, const ZeroVector3 &p2) {
    const ZeroVector3 kWay = p2 - p1;
    const float fLength = kWay.GetLength();
    if (fLength < 0.1f)
        return false;
    const ZeroVector3 kFront = kWay.GetScale(1.0f / fLength);
    areaMatrix.front___ = ZeroVector4(kFront.x, kFront.y, kFront.z, 0.0f);
    areaMatrix.right___ = ZeroVector4(0.0f - kFront.z, 0.0f, kFront.x, 0.0f);
    areaMatrix.up___ = ZeroVector4(0.0f, 1.0f, 0.0f, 0.0f);
    areaMatrix.posit___ = ZeroVector4(p1.x + kWay.x * 0.5f, p1.y + kWay.y * 0.5f, p1.z + kWay.z * 0.5f, 1.0f);
    areaExtents = ZeroVector3(fLength * 0.5f, 0.0f, _vSize.z + 0.75f);
    suggestedDir = ZeroVector3(areaMatrix.right___.x, 0.0f, areaMatrix.right___.z).GetNormalize();
    return true;
}

int CVehicleForecast::GetAvoidancePointsFromStream(ZeroVector3 *paPoints, int maxPoints) {
    CPhysicalVehicle *pPhysical = _pVehicle->_pPhysicalVehicle;
    return pPhysical && pPhysical->_pController ? pPhysical->_pController->GetAvoidancePoints(paPoints, maxPoints) : 0;
}

}  // namespace fswth
