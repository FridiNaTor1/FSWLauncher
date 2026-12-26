#include "fswth/cinematics/eventcinematics/CKillCam.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/camera/CameraDefs.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/camera/CameraTune.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/objects/havok/CRagdoll.h"
#include "fswth/objects/props/CWeapon.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/physics/CHavokBody.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

#include <cmath>

namespace fswth {

namespace {

constexpr float kKillCamTime = 3.5f;
constexpr float kLateAddTime = 0.1f;
constexpr float kSlowMotion = 0.1f;
// The camera turns to the attacker when this much is left
constexpr float kAttackerTime = 2.0f;

void SavePairs(CBitStream *pStream, const ZeroList<CHumanPair *> &pairs) {
    pStream->WriteBits(pairs.GetCount() & 0xff, 8);
    for (auto *node = pairs.GetFirst(); node; node = node->next) {
        CLoadSave::SavePtr(pStream, node->info->_pDeadGuy);
        CLoadSave::SavePtr(pStream, node->info->_pAttacker);
    }
}

void LoadPairs(CBitStream *pStream, ZeroList<CHumanPair *> &pairs) {
    for (uint32_t count = pStream->ReadBits(8); count > 0; count--) {
        auto *pair = new CHumanPair;
        pair->_pDeadGuy = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        pair->_pAttacker = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        pairs.Append(pair);
    }
}

}  // namespace

CKillCam::CKillCam()
    : _LastCoreView(GetIdentityMatrix()), _pBestPairRightNow(nullptr), _fTimeLeft(0.0f), _fLateAddTimer(0.0f),
      _fPreviousTimeScale(1.0f), _bDisabled(false), _bOpforKillcam(false) {
    _bIsDone = false;
    _Name = CRC("EVENT_CKillCam");
}

CKillCam::~CKillCam() {
    Cleanup();
}

void CKillCam::Cleanup() {
    _DeadGuys.DeleteAll();
    _pPairsToAdd.DeleteAll();
    _pBestPairRightNow = nullptr;
    _bDisabled = false;
}

void CKillCam::LateAddPair() {
    CHumanPair *oldBest = _pBestPairRightNow;
    while (auto *node = _pPairsToAdd.GetFirst()) {
        CHumanPair *pair = node->info;
        _DeadGuys.Append(pair);
        _pPairsToAdd.Remove(node);
        if (!_pBestPairRightNow) {
            CCinematicManager::Get().SetCineractiveMode(true);
        } else if (GetVelocity(_pBestPairRightNow->_pDeadGuy) > GetVelocity(pair->_pDeadGuy)) {
            continue;
        }
        _pBestPairRightNow = pair;
        _fTimeLeft = kKillCamTime;
    }
    if (oldBest != _pBestPairRightNow)
        AttachCamera();
    _fPreviousTimeScale = ZeroTime::GetSimTime().GetScale();
    ZeroTime::GetSimTime().SetScale(kSlowMotion);
}

void CKillCam::AddPair(CCore *pDeadGuy, CCore *pAttacker) {
    for (auto *node = _pPairsToAdd.GetFirst(); node; node = node->next) {
        if (node->info->_pDeadGuy == pDeadGuy && node->info->_pAttacker == pAttacker)
            return;
    }
    _pPairsToAdd.Append(new CHumanPair(pDeadGuy, pAttacker));
    _fLateAddTimer = kLateAddTime;
}

void CKillCam::AttachCamera() {
    if (!_pBestPairRightNow || !_pBestPairRightNow->_pDeadGuy)
        return;
    CHuman *deadHuman = _pBestPairRightNow->_pDeadGuy->GetHuman();
    if (!deadHuman)
        return;
    CameraMain &camera = g_CameraManager->_CameraMain;
    camera.SetVerticalOffset(1.0f, 0.1f);
    camera.SetLookatOffsets(-1.0f, 0.0f);
    g_CameraManager->SwitchGameplayViewTo(deadHuman, g_CameraTune._KillCamSlideRadius);
    if (CCore *attacker = _pBestPairRightNow->_pAttacker) {
        if (CHuman *human = attacker->GetHuman())
            camera.SetFollowObject(human, 1.0f, false);
        else if (CVehicle *vehicle = attacker->GetVehicle())
            camera.SetFollowObject(vehicle, 1.0f, false);
    }
}

float CKillCam::GetVelocity(CCore *pHuman) {
    const CHuman *human = pHuman->GetHuman();
    if (!human || !human->_bUseRagdoll || !human->_pRagdoll || !human->_pRagdoll->_pTorso)
        return 0.0f;
    const ZeroVector3 v = human->_pRagdoll->_pTorso->getLinearVelocity().zero3();
    return std::sqrt(v.z * v.z + v.y * v.y + v.x * v.x);
}

bool CKillCam::IsPlaying() {
    return _DeadGuys.GetCount() > 0;
}

bool CKillCam::IsPlayingOrAboutToPlay() {
    return _DeadGuys.GetCount() > 0 || _pPairsToAdd.GetCount() > 0;
}

void CKillCam::Update(float dt) {
    // The camera's time runs on while the simulation is slowed down
    if (ZeroTime::GetSimTime().GetScale() > 0.0f)
        dt /= ZeroTime::GetSimTime().GetScale();
    if (CNetState::Get().IsSession())
        return;
    if (_bDisabled) {
        if (_DeadGuys.GetCount() > 0)
            Kill();
        return;
    }
    if (_fLateAddTimer > 0.0f)
        _fLateAddTimer -= dt;
    else if (_pPairsToAdd.GetCount() > 0)
        LateAddPair();
    if (_DeadGuys.GetCount() < 1)
        return;
    if (_fTimeLeft <= 0.0f) {
        Kill();
        return;
    }
    CHuman *deadHuman = _pBestPairRightNow->_pDeadGuy->GetHuman();
    CHuman *attacker = _pBestPairRightNow->_pAttacker ? _pBestPairRightNow->_pAttacker->GetHuman() : nullptr;
    bool bSniper = attacker && attacker->_pCurrentWeapon && attacker->_pCurrentWeapon->_pParams->bSniper;
    if (!bSniper && deadHuman && deadHuman->_pAISoldier &&
            deadHuman->_pAISoldier->_CauseOfDeath == DAMAGE_ST_PRECISION)
        bSniper = CNetState::Get().IsSession();

    CameraMain &camera = g_CameraManager->_CameraMain;
    const float fOldTimeLeft = _fTimeLeft;
    _fTimeLeft -= dt;
    if (_fTimeLeft < kAttackerTime && fOldTimeLeft > kAttackerTime && attacker) {
        _LastCoreView = camera._WorldMat;
        camera.SetVerticalOffset(0.0f, 0.0f);
        camera.RestoreLookatOffsets();
        if (bSniper) {
            camera.SetReferenceObject(attacker, true);
            camera.CutToFacing(attacker->_WorldMtx.front___, CAMERA_SOLDIER_PAN_CORRECTION);
            camera.SetFollowObject(deadHuman, 50.0f, true);
        }
    }
    if (_fTimeLeft < 0.0f && fOldTimeLeft > 0.0f) {
        if (!bSniper)
            _LastCoreView = camera._WorldMat;
        camera.SetCinematicZoom(4.0f, 0.3f);
    }
}

void CKillCam::Kill() {
    _pPairsToAdd.DeleteAll();
    if (_DeadGuys.GetCount() < 1)
        return;
    CCinematicManager::Get().SetCineractiveMode(false);
    _DeadGuys.DeleteAll();
    _pBestPairRightNow = nullptr;
    ZeroTime::GetSimTime().SetScale(_fPreviousTimeScale);

    CCore *viewed = CHUDCmd::Get()._pViewedCore;
    const bool bBackToViewed = viewed && (viewed->GetHuman() || viewed->GetVehicle());
    CCinematicManager::Get().ResetCameraValues();
    if (!bBackToViewed) {
        g_CameraManager->_CameraStack[3] = CAMERA_ID_DEATH;
        g_CameraManager->DetermineStackIndex();
        g_CameraManager->_CameraDeath.Begin(nullptr, _LastCoreView);
    }
}

void CKillCam::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCinematic::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteF32(_fTimeLeft);
        pStream->WriteF32(_fLateAddTimer);
        pStream->WriteBit(_bDisabled);
        pStream->WriteBit(_bOpforKillcam);
        pStream->WriteMatrix(_LastCoreView);
        SavePairs(pStream, _DeadGuys);
        SavePairs(pStream, _pPairsToAdd);
        pStream->WriteBit(_pBestPairRightNow != nullptr);
        if (_pBestPairRightNow)
            CLoadSave::SavePtr(pStream, _pBestPairRightNow->_pDeadGuy);
    } else if (pass == LSP_LOAD) {
        _fTimeLeft = pStream->ReadF32();
        _fLateAddTimer = pStream->ReadF32();
        _bDisabled = pStream->ReadBit();
        _bOpforKillcam = pStream->ReadBit();
        _LastCoreView = pStream->ReadMatrix();
        LoadPairs(pStream, _DeadGuys);
        LoadPairs(pStream, _pPairsToAdd);
        if (pStream->ReadBit()) {
            const auto *deadGuy = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
            for (auto *node = _DeadGuys.GetFirst(); node; node = node->next) {
                if (node->info->_pDeadGuy == deadGuy)
                    _pBestPairRightNow = node->info;
            }
        }
    }
}

void CKillCam::Play() {}

void CKillCam::Disable(bool bDisable) {
    _bDisabled = bDisable;
}

void CKillCam::EnableOpfor(bool bEnable) {
    _bOpforKillcam = bEnable;
}

bool CKillCam::IsOpforKillCamEnabled() {
    return _bOpforKillcam;
}

bool CKillCam::UsesCamera() {
    return true;
}

CCore *CKillCam::GetDeadGuy() {
    return _pBestPairRightNow ? _pBestPairRightNow->_pDeadGuy : nullptr;
}

CCore *CKillCam::GetKiller() {
    return _pBestPairRightNow ? _pBestPairRightNow->_pAttacker : nullptr;
}

float CKillCam::GetVelocity() {
    return _pBestPairRightNow ? GetVelocity(_pBestPairRightNow->_pDeadGuy) : 0.0f;
}

CHumanPair::CHumanPair(CCore *pDeadGuy, CCore *pAttacker) : _pDeadGuy(pDeadGuy), _pAttacker(pAttacker) {}

CHumanPair::CHumanPair() : _pDeadGuy(nullptr), _pAttacker(nullptr) {}

}  // namespace fswth
