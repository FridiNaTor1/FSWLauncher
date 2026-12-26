#include "fswth/script/behaviors/scriptbehaviors/CActivateExplosion.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CActivateExplosion> g_CActivateExplosion("[CActivateExplosionDescriptor]");
[[maybe_unused]] static CRC crcOnExplode = RegisterScriptAction<CActivateExplosion>(&CActivateExplosion::OnExplode,
        CRC("CActivateExplosion::OnExplode"));
[[maybe_unused]] static CRC crcOnKill = RegisterScriptAction<CActivateExplosion>(&CActivateExplosion::OnKill,
        CRC("CActivateExplosion::OnKill"));

CActivateExplosion::CActivateExplosion() {
    _crcPosition = CRC();
    _crcStartPosition = CRC();
    _crcType = CRC();
    _crcKillTrigger = CRC();
    _bRandomize = false;
    _nNumExplosions = 0;
    _nCurrentExplosion = 0;
    _pTargetCore = nullptr;
    _pPosition = nullptr;
    _pStartPosition = nullptr;
    _pPositions = nullptr;
    _fTimeBetween = 0.0f;
    // Unset in the original
    _type = {};
}

bool CActivateExplosion::Setup() {
    _pPosition = CScriptManager::Get().GetLocator(_crcPosition);
    if (!_pPosition) {
        _pPositions = CScriptManager::Get().GetPath(_crcPosition);
        if (!_pPositions)
            _pTargetCore = CSpawnManager::Get().GetCore(_crcPosition);
    }
    _pStartPosition = CScriptManager::Get().GetLocator(_crcStartPosition);
    _nCurrentExplosion = 0;
    return true;
}

void CActivateExplosion::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    _nCurrentExplosion = 0;
    CreateScriptAction(this, crcOnKill, CScriptManager::Get().CreateTrigger(_crcKillTrigger), 0.0f);
    OnExplode();
}

bool CActivateExplosion::OnExplode() {
    ZeroVector3 vTarget(0.0f, 0.0f, 0.0f), vFrom(0.0f, 0.0f, 0.0f), vDir(0.0f, 0.0f, 0.0f);
    bool bTarget = true;
    if (_pPosition) {
        vTarget = _pPosition->GetPosition();
    } else if (_pTargetCore) {
        if (_pTargetCore->_pActor)
            vTarget = _pTargetCore->_pActor->GetFeetPos();
        else if (_pStartPosition)
            return false;
        else
            bTarget = false;
    } else if (_pPositions) {
        const int index = _bRandomize ?
                static_cast<int>(CRandomManager::Get().GetMissionRand().GetRand(_pPositions->GetNbLocators())) :
                _nCurrentExplosion;
        vTarget = _pPositions->GetLocator(index)->GetPosition();
    } else {
        bTarget = false;
    }
    if (_pStartPosition)
        vFrom = _pStartPosition->GetPosition();
    if (bTarget) {
        if (_pStartPosition) {
            vDir = ZeroVector3(vTarget.x - vFrom.x, vTarget.y - vFrom.y, vTarget.z - vFrom.z);
        } else {
            vFrom = vTarget;
            vDir = ZeroVector3(0.0f, -1.0f, 0.0f);
        }
    }

    _nCurrentExplosion++;
    if (_type == CExplosion::TYPE_RPGGRENADE) {
        const ZeroVector3 dir = Normalize(vDir);
        const ZeroVector3 vel(dir.x * 25.0f, dir.y * 25.0f, dir.z * 25.0f);
        CProjectileManager::Get().FireProjectile(nullptr, vFrom, vel, CProjectile::PR_RPGGRENADE,
                CRC("GB_wpn_RPG7_rocket_01"), vTarget);
    } else {
        CExplosion::CreateExplosion(vTarget, _type, CExplosion::FLAG_ALL, nullptr, vDir, CRC(), CRC());
    }
    if (_nCurrentExplosion < _nNumExplosions)
        CreateScriptAction(this, crcOnExplode, CManualTrigger::GetTrueTrigger(), _fTimeBetween);
    return false;
}

void CActivateExplosion::ConvertType() {
    switch (_crcType.GetCRC()) {
    case 0x13346d8f: _type = CExplosion::TYPE_M67GRENADE; break;
    case 0x34aa3671: _type = CExplosion::TYPE_M203GRENADE; break;
    case 0x6e8439db: _type = CExplosion::TYPE_HARMLESS_MORTAR; break;
    case 0x0879ebba: _type = CExplosion::TYPE_MORTAR; break;
    case 0xb9e462c8: _type = CExplosion::TYPE_RPGGRENADE; break;
    case 0xcfdffd94: _type = CExplosion::TYPE_INVISIBLE; break;
    case 0xedc58ae7: _type = CExplosion::TYPE_T72SHELL; break;
    }
}

void CActivateExplosion::ParseLine(const char *sToken, char *buf) {
    CBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Position", sToken)) {
        _crcPosition = GetCRC(buf);
    } else if (!str::CompareNoCase("Type", sToken)) {
        _crcType = GetCRC(buf);
        ConvertType();
    } else if (!str::CompareNoCase("StartPosition", sToken)) {
        _crcStartPosition = GetCRC(buf);
    } else if (!str::CompareNoCase("NumExplosions", sToken)) {
        _nNumExplosions = GetInt(buf);
    } else if (!str::CompareNoCase("TimeBetweenExplosions", sToken)) {
        _fTimeBetween = GetFloat(buf);
    } else if (!str::CompareNoCase("Randomize", sToken)) {
        _bRandomize = GetInt(buf) == 1;
    }
}

bool CActivateExplosion::OnKill() {
    KillAllScriptActions(this);
    return false;
}

CScriptAction *CActivateExplosion::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
