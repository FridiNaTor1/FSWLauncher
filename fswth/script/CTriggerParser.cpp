#include "fswth/script/CTriggerParser.h"

#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroLine.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/script/triggers/CBulletSoundTrigger.h"
#include "fswth/script/triggers/CCELevelTrigger.h"
#include "fswth/script/triggers/CCoverTrigger.h"
#include "fswth/script/triggers/CDetectedTrigger.h"
#include "fswth/script/triggers/CDownTrigger.h"
#include "fswth/script/triggers/CEngagedTrigger.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/script/triggers/CExpressionTrigger.h"
#include "fswth/script/triggers/CGrenadeDetectTrigger.h"
#include "fswth/script/triggers/CInRoleTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CPinnedTrigger.h"
#include "fswth/script/triggers/CProximityTrigger.h"
#include "fswth/script/triggers/CSeeTrigger.h"
#include "fswth/script/triggers/CSpawnNodeDestroyedTrigger.h"
#include "fswth/script/triggers/CSpawningDoneTrigger.h"
#include "fswth/script/triggers/CThreatTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/CSpawnManager.h"

namespace fswth {

namespace {

CCore *FindCore(CRC name) {
    return CSpawnManager::Get().GetCore(name);
}

CGroupDefinition *FindGroup(CRC name) {
    return CGroupManager::Get().GetGroupDefinition(name);
}

// A trigger that watches a soldier or a group
template <typename T>
CTrigger CreateFor(CRC observer) {
    if (CCore *core = FindCore(observer))
        return T::CreateTrigger(core);
    if (CGroupDefinition *group = FindGroup(observer))
        return T::CreateTrigger(group);
    return CTrigger();
}

CExplosion::TYPE ExplosionType(CRC name) {
    static constexpr struct {
        uint32_t name;
        CExplosion::TYPE type;
    } TYPES[] = {
            {0x61a2117b, CExplosion::TYPE_T72SHELL},     {0x09ef6e7f, CExplosion::TYPE_BRADLEYSHELL},
            {0x42fdc55d, CExplosion::TYPE_MORTAR},       {0x6374e0f7, CExplosion::TYPE_M203GRENADE},
            {0x73ed3e51, CExplosion::TYPE_M67GRENADE},   {0x92734d56, CExplosion::TYPE_RPGGRENADE_GROUND},
    };
    for (const auto &t : TYPES)
        if (t.name == name.GetCRC())
            return t.type;
    return CExplosion::NUM_TYPES;
}

}  // namespace

CRC CTriggerParser::GetNameCRC() const {
    return _cName;
}

void CTriggerParser::Parse(WLDTrigger *desc) {
    _cName = desc->name;
    _cObserver = desc->observer;
    CScriptManager::Get().AttachTriggerParser(this);
}

void CTriggerParser::Render(ZeroCamera *pCamera) {}

void CTriggerParser::SetTrigger(CExpression *pTrigger) {
    CExpression *pOld = _pTrigger;
    _pTrigger = pTrigger;
    CScriptManager::Get().LookForUnused();
    if (pTrigger)
        pTrigger->AddPassiveRef();
    if (pOld)
        pOld->RemPassiveRef();
}

void CBoxTriggerParser::SetExtents(ZeroVector3 &extents) {
    _Extents.x = extents.x;
    _Extents.y = extents.y;
    _Extents.z = extents.z;
}

void CBoxTriggerParser::SetMatrix(ZeroMatrix &matrix) {
    _Matrix = matrix;
}

void CBoxTriggerParser::Parse(WLDBoxTrigger *desc) {
    _cName = desc->name;
    _cObserver = desc->observer;
    _Matrix = desc->matrix;
    _Extents = ZeroVector3(desc->scaleX, 0.0f, desc->scaleZ);
    _bIsFlag = 0;
    _bSticky = desc->sticky;
    _cTargetType = desc->targetType;
    _bBothTeams = false;
    _bAlphaOrBravo = false;
    _cTargetName = desc->target;
    CScriptManager::Get().AttachTriggerParser(this);
}

CTrigger CBoxTriggerParser::Create() {
    return CBoxTrigger::CreateTrigger(_cName);
}

bool CBoxTriggerParser::CircleInside(const ZeroVector3 &pos, float radius) {
    const float dx = pos.x - _Matrix.posit___.x;
    const float dz = pos.z - _Matrix.posit___.z;
    if (std::fabs(dx * _Matrix.front___.x + dz * _Matrix.front___.z) > radius + _Extents.x ||
            std::fabs(dx * _Matrix.right___.x + dz * _Matrix.right___.z) > radius + _Extents.z)
        return false;
    // The box's reach along the line to the circle
    const float len = Zero_sqrt(dx * dx + dz * dz);
    const float inv = 1.0f / len;
    const float nz = inv * dz;
    const float nx = inv * dx;
    const auto along = [nx, nz](const ZeroVector3 &axis) {
        const float f = axis.z * nz + axis.x * nx + axis.y * 0.0f;
        return f > 0.0f ? f : 0.0f - f;
    };
    const float right = along(_Matrix.right___);
    const float up = along(_Matrix.up___);
    const float front = along(_Matrix.front___);
    return !(len > _Extents.y * up + _Extents.z * right + _Extents.x * front + radius);
}

bool CBoxTriggerParser::PointInside(const ZeroVector3 &point) {
    const float dx = point.x - _Matrix.posit___.x;
    const float dz = point.z - _Matrix.posit___.z;
    return std::fabs(dx * _Matrix.front___.x + dz * _Matrix.front___.z) <= _Extents.x &&
           std::fabs(dx * _Matrix.right___.x + dz * _Matrix.right___.z) <= _Extents.z;
}

void CBoxTriggerParser::Render(ZeroCamera *pCam) {
    const ZeroVector3 &pos = _Matrix.posit___;
    const ZeroVector3 front = _Matrix.front___ * _Extents.x;
    const ZeroVector3 right = _Matrix.right___ * _Extents.z;
    const ZeroVector3 p[4] = {pos + front - right, pos + front + right, pos - front + right, pos - front - right};
    const ZeroColor red(0xffff0000);
    for (int i = 0; i < 4; i++)
        WorldCLine(pCam, red, red, p[i], p[(i + 1) % 4]);
}

void CProxTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _fProx = desc->distance;
    _bIsFlag = 0;
    _cTargetName = desc->target.GetCRC();
}

CTrigger CProxTriggerParser::Create() {
    return CProximityTrigger::CreateTrigger(CRC(static_cast<int>(_cTargetName)), _fProx, _cObserver);
}

void CDownTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
}

CTrigger CDownTriggerParser::Create() {
    if (CCore *core = FindCore(_cObserver))
        return CDownTrigger::CreateTrigger(core);
    if (CGroupDefinition *group = FindGroup(_cObserver))
        return CDownTrigger::CreateTrigger(group);
    return CDownTrigger::CreateTrigger(_cObserver);
}

void CSeeTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _bIsFlag = false;
    _cTargetName = desc->target.GetCRC();
}

CTrigger CSeeTriggerParser::Create() {
    if (_bIsFlag)
        return CSeeTrigger::CreateTrigger(FindCore(_cObserver), _lFlags, -1.0f);
    const CRC targetName(static_cast<int>(_cTargetName));
    CCore *target = FindCore(targetName);
    CCore *observer = FindCore(_cObserver);
    if (target) {
        if (observer)
            return CSeeTrigger::CreateTrigger(observer, target, -1.0f, true);
        return CSeeTrigger::CreateTrigger(FindGroup(_cObserver), target, -1.0f, true);
    }
    CGroupDefinition *targetGroup = FindGroup(targetName);
    if (observer)
        return CSeeTrigger::CreateTrigger(observer, targetGroup, -1.0f, true);
    return CSeeTrigger::CreateTrigger(FindGroup(_cObserver), targetGroup, -1.0f, true);
}

CTrigger CTimerTriggerParser::Create() {
    return CTimerTrigger::CreateTrigger(_fTimeDelay, _iRepeat != 0, true, false);
}

void CTimerTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _fTimeDelay = desc->time;
    _iRepeat = desc->repeat;
}

CTrigger CDetectedTriggerParser::Create() {
    return CDetectedTrigger::CreateTrigger(FindCore(_cObserver));
}

void CDetectedTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
}

CTrigger CThreatTriggerParser::Create() {
    return CreateFor<CThreatTrigger>(_cObserver);
}

void CThreatTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
}

CTrigger CEngagedTriggerParser::Create() {
    return CreateFor<CEngagedTrigger>(_cObserver);
}

void CEngagedTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
}

CTrigger CPinnedTriggerParser::Create() {
    return CreateFor<CPinnedTrigger>(_cObserver);
}

void CPinnedTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
}

CTrigger CCoverTriggerParser::Create() {
    return CCoverTrigger::CreateTrigger(FindCore(_cObserver), _fCoverLevel);
}

void CCoverTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _fCoverLevel = desc->mincover;
}

CTrigger CManualTriggerParser::Create() {
    return CManualTrigger::CreateTrigger(_iIsInitiallySet, true, _cName);
}

void CManualTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _iIsInitiallySet = desc->istrue;
}

void CGrenadeTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _fRadius = desc->distance;
}

CTrigger CGrenadeTriggerParser::Create() {
    if (CLocator *locator = CScriptManager::Get().GetLocator(_cObserver))
        return CGrenadeDetectTrigger::CreateTrigger(locator, _fRadius);
    if (CCore *core = FindCore(_cObserver))
        return CGrenadeDetectTrigger::CreateTrigger(core, 3, _fRadius, false);
    return CTrigger(nullptr);
}

void CExplosionTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _fRadius = desc->distance;
    _ExplosionType = desc->target;
}

CTrigger CExplosionTriggerParser::Create() {
    const CExplosion::TYPE type = ExplosionType(_ExplosionType);
    if (CLocator *locator = CScriptManager::Get().GetLocator(_cObserver))
        return CExplosionTrigger::CreateTrigger(locator->_position, _fRadius, type);
    if (CCore *core = FindCore(_cObserver))
        return CExplosionTrigger::CreateTrigger(core, _fRadius, type, static_cast<CCore *>(nullptr));
    return CTrigger(nullptr);
}

CTrigger CCELevelTriggerParser::Create() {
    return CCELevelTrigger::CreateTrigger(_fMin, _fMax, _cObserver, _cTarget);
}

void CCELevelTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _fMax = desc->CEMax;
    _fMin = desc->CEMin;
    _cTarget = desc->target;
}

CTrigger CSpawnNodeDestroyedTriggerParser::Create() {
    return CSpawnNodeDestroyedTrigger::CreateTrigger(CTriggerParser::_cObserver);
}

void CSpawnNodeDestroyedTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
}

CTrigger CSpawningDoneTriggerParser::Create() {
    return CSpawningDoneTrigger::CreateTrigger(_cObserver);
}

void CSpawningDoneTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _cObserver = desc->observer;
}

CTrigger CInRoleTriggerParser::Create() {
    return CInRoleTrigger::CreateTrigger(_cSoldier, _cRole);
}

void CInRoleTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _cSoldier = desc->observer;
    _cRole = desc->target;
}

CTrigger CExpressionTriggerParser::Create() {
    return CExpressionTrigger::CreateTrigger(_Expression._Data, _bSticky, _bEasy, _bHard, _bCheat);
}

void CExpressionTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    // The names of the expression follow the record, up to a zero
    const CRC *names = reinterpret_cast<const CRC *>(desc + 1);
    int count = 0;
    while (names[count++].GetCRC()) {}
    _Expression.SetCount(count);
    for (int i = 0; i < count; i++)
        _Expression[i] = names[i];
    _bSticky = desc->sticky;
    _bEasy = desc->easy;
    _bHard = desc->hard;
    _bCheat = desc->cheat;
}

CTrigger CBulletSoundTriggerParser::Create() {
    CGroupDefinition *group = nullptr;
    CCore *core = FindCore(_cObserver);
    if (!core)
        group = FindGroup(_cObserver);
    if (_cTarget == CRC("ANY")) {
        if (core)
            return CBulletSoundTrigger::CreateTrigger(core, _fDist, static_cast<CCore *>(nullptr));
        return CBulletSoundTrigger::CreateTrigger(group, _fDist, static_cast<CCore *>(nullptr));
    }
    CCore *target = FindCore(_cTarget);
    CGroupDefinition *targetGroup = target ? nullptr : FindGroup(_cTarget);
    if (core && target)
        return CBulletSoundTrigger::CreateTrigger(core, _fDist, target);
    if (core && targetGroup)
        return CBulletSoundTrigger::CreateTrigger(core, _fDist, targetGroup);
    if (group && target)
        return CBulletSoundTrigger::CreateTrigger(group, _fDist, target);
    return CBulletSoundTrigger::CreateTrigger(group, _fDist, targetGroup);
}

void CBulletSoundTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _cTarget = desc->target;
    _fDist = desc->distance;
}

CTrigger CExplosionTargetTriggerParser::Create() {
    CGroupDefinition *group = nullptr;
    CCore *core = FindCore(_cObserver);
    if (!core)
        group = FindGroup(_cObserver);
    CCore *target = FindCore(_cTarget);
    CGroupDefinition *targetGroup = target ? nullptr : FindGroup(_cTarget);
    if (core && target)
        return CExplosionTrigger::CreateTrigger(core, _fDist, CExplosion::NUM_TYPES, target);
    if (core && targetGroup)
        return CExplosionTrigger::CreateTrigger(core, _fDist, CExplosion::NUM_TYPES, targetGroup);
    if (group && target)
        return CExplosionTrigger::CreateTrigger(group, _fDist, CExplosion::NUM_TYPES, target);
    return CExplosionTrigger::CreateTrigger(group, _fDist, CExplosion::NUM_TYPES, targetGroup);
}

void CExplosionTargetTriggerParser::Parse(WLDTrigger *desc) {
    CTriggerParser::Parse(desc);
    _cTarget = desc->target;
    _fDist = desc->distance;
}

bool CManualTriggerParser::IsSticky() {
    return true;
}

const ZeroVector3 &CBoxTriggerParser::GetExtents() const {
    return _Extents;  // inlined
}

const ZeroMatrix &CBoxTriggerParser::GetMatrix() const {
    return _Matrix;  // inlined
}

CExpression *CTriggerParser::GetTrigger() {
    return _pTrigger;  // inlined
}

bool CTriggerParser::IsSticky() {
    return false;
}

CTriggerParser::CTriggerParser() : _pTrigger(nullptr) {}

CTriggerParser::~CTriggerParser() {}

bool CBoxTriggerParser::IsSticky() {
    return _bSticky;
}

bool CExpressionTriggerParser::IsSticky() {
    return _bSticky;
}

}  // namespace fswth
