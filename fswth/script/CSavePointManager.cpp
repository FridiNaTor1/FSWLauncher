#include "fswth/script/CSavePointManager.h"

#include <cmath>

#include "fswth/ai/CAIActor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroObject.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CEffectsManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/triggers/CBoxTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static const float SAVEPOINT_RADIUS = 15.0f;  // how far the ring opens around the box

static const CBoxTriggerParser *GetArea(const CSavePoint *pSavePoint) {
    return static_cast<const CBoxTriggerParser *>(pSavePoint->_pBox->_pScriptData);
}

static float GetBoxRadius(const CBoxTriggerParser *pArea) {
    const ZeroVector3 &extents = pArea->_Extents;
    return Zero_sqrt(extents.x * extents.x + extents.y * extents.y + extents.z * extents.z) * 0.707f;
}

static float Clamp01(float value) {
    return value < 0.0f ? 0.0f : value > 1.0f ? 1.0f : value;
}

bool CSavePoint::IsEnabled() {
    return _bEnabled;
}

void CSavePoint::Enable(bool bEnable) {
    if (bEnable && !_bEnabled)
        _effectTime = 0.0f;
    _bEnabled = bEnable;
}

CSavePoint::TState CSavePoint::GetState() {
    return _state;
}

void CSavePoint::SetState(CSavePoint::TState state) {
    _state = state;
    if (state == PROXIMITY)
        _proximityTime = 0.0f;
}

short CSavePoint::GetTime() {
    return _time;
}

void CSavePoint::SetTime(short time) {
    _time = time;
}

CSavePoint::CSavePoint(CRC cName, CRC cBoxTrigger, CBoxTrigger *pBox, bool bEnabled)
    : _cName(cName), _cBoxTrigger(cBoxTrigger), _pBox(pBox), _bEnabled(bEnabled), _time(-1), _state(NONE),
      _effectTime(0.0f), _proximityTime(0.0f) {
    _pBox->AddActiveRef();
    _pBox->AddPassiveRef();
}

CSavePoint::~CSavePoint() {
    _pBox->RemPassiveRef();
    _pBox->RemActiveRef();
}

CSavePointManager &CSavePointManager::Get() {
    static CSavePointManager g_SavePointManager;
    return g_SavePointManager;
}

void CSavePointManager::Initialize() {
    if (_bInitialized)
        return;
    _bInitialized = true;
    _SavePointsUsed = 0;
    _CurrentSavePoint = nullptr;
    _effectTime = 0.0f;
    _bDisabled = false;
}

void CSavePointManager::Shutdown() {
    if (!_bInitialized)
        return;
    _bInitialized = false;
    _savepoints.DeleteAll();
    if (_pMeshSavepoint)
        _pMeshSavepoint->Release();
    _pMeshSavepoint = nullptr;
}

void CSavePointManager::Update(float dt) {
    _SavepointMesh.Update(dt);
    _effectTime += dt;
    for (auto it = _savepoints.GetHead(); it; ++it) {
        CSavePoint *pSavePoint = *it;
        if (!pSavePoint->_bEnabled || !pSavePoint->_pBox->_bUpdated)
            continue;
        pSavePoint->_proximityTime += dt;
        pSavePoint->_pBox->Evaluate();  // the original looks up Charlie's faction for every man inside and drops it
        float &effectTime = pSavePoint->_effectTime;
        effectTime = effectTime > 1.0f ? std::fmin(std::fmax(effectTime - dt, 1.0f), 2.0f) : Clamp01(effectTime + dt);
    }
}

void CSavePointManager::Render() {
    if (CCinematicManager::Get()._Border > 0.0f) {
        _effectTime = 0.0f;
        return;
    }
    CFactionManager &factions = CFactionManager::Get();
    const CFaction *pOwn = factions.GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    if (!pOwn)
        pOwn = factions.GetFaction(CRC("FirstFaction"));
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    const CAIActor *pActor = pViewed ? pViewed->_pActor : nullptr;
    if (pOwn != (pActor ? factions.GetFaction(pActor->_pCore->_cFaction) : nullptr))
        return;
    const float fade = Clamp01(_effectTime);
    for (auto it = _savepoints.GetHead(); it; ++it) {
        const CSavePoint *pSavePoint = *it;
        if (!pSavePoint->_bEnabled || !pSavePoint->_pBox->_pScriptData)
            continue;
        const CBoxTriggerParser *pArea = GetArea(pSavePoint);
        const float alpha = Clamp01(pSavePoint->_effectTime) * fade;
        const float boxRadius = GetBoxRadius(pArea);
        const float open = pSavePoint->_effectTime > 1.0f ? pSavePoint->_effectTime - 1.0f : 1.0f - alpha;
        const float radius0 = (SAVEPOINT_RADIUS - boxRadius) * open + boxRadius;
        const float wave = Zero_cos(_effectTime * 4.0f);
        ZeroColor color0(0x00fff560), color1(0x00fffe60);
        color0.a = static_cast<unsigned char>((wave * 20.0f + 56.0f) * alpha);
        ZeroVector3 pos(pArea->_Matrix.posit___.x, pArea->_Matrix.posit___.y, pArea->_Matrix.posit___.z);
        CEffectsManager::Get().RenderCylinder(pos, color0, radius0, color1, (wave + 1.0f) * 0.07f + radius0,
                (wave * 0.08f + 0.4f) * alpha);
    }
}

bool CSavePointManager::AddSavePoint(CRC cBoxTrigger, CBoxTrigger *pBox, bool bEnabled, CRC cName) {
    if (_bDisabled)
        return true;
    if (GetSavePoint(cBoxTrigger))
        return false;
    DeactivateAllSavepoints();
    CSavePoint *savepoint = new CSavePoint(cName, cBoxTrigger, pBox, false);
    savepoint->Enable(bEnabled);
    _savepoints.Append(savepoint);
    return true;
}

void CSavePointManager::DeactivateAllSavepoints() {
    for (auto it = _savepoints.GetHead(); it; ++it)
        (*it)->_bEnabled = false;
}

void CSavePointManager::RemoveAllSavePoints() {
    _savepoints.DeleteAll();
}

CSavePoint *CSavePointManager::GetSavePoint(CRC cBoxTrigger) {
    for (auto it = _savepoints.GetHead(); it; ++it)
        if ((*it)->_cBoxTrigger == cBoxTrigger)
            return *it;
    return nullptr;
}

CSavePoint *CSavePointManager::GetSavePoint(const ZeroVector3 &pos, bool bExpanded) {
    for (auto it = _savepoints.GetHead(); it; ++it) {
        CSavePoint *pSavePoint = *it;
        if (pSavePoint->_pBox->PointInside(pos, nullptr))
            return pSavePoint;
        if (!bExpanded || !pSavePoint->_bEnabled || !pSavePoint->_pBox->_bUpdated || !pSavePoint->_pBox->Evaluate() ||
                !(pSavePoint->_effectTime > 1.0f))
            continue;
        const CBoxTriggerParser *pArea = GetArea(pSavePoint);
        const float radius = GetBoxRadius(pArea);
        const float x = pArea->_Matrix.posit___.x - pos.x, z = pArea->_Matrix.posit___.z - pos.z;
        if (Zero_sqrt(x * x + z * z) < (SAVEPOINT_RADIUS - radius) * (pSavePoint->_effectTime - 1.0f) + radius)
            return pSavePoint;
    }
    return nullptr;
}

int CSavePointManager::GetCurrentSavePointID() {
    return _SavePointsUsed;
}

void CSavePointManager::SetCurrentSavePointID(int id) {
    if (_SavePointsUsed == id)
        return;
    for (auto it = _savepoints.GetHead(); it; ++it)
        if ((*it)->_time >= id)
            (*it)->_time = -1;
    if (_CurrentSavePoint)
        _CurrentSavePoint->_time = static_cast<short>(id);
    _SavePointsUsed = id;
}

CRC CSavePointManager::GetCurrentSavePointName() {
    const CSavePoint *pSavePoint = GetCurrentSavePoint();
    return pSavePoint ? pSavePoint->_cName : CRC();
}

CRC CSavePointManager::GetSavePointName(int time) {
    for (auto it = _savepoints.GetHead(); it; ++it)
        if ((*it)->_time == static_cast<short>(time))
            return (*it)->_cName;
    return CRC();
}

void CSavePointManager::SavePointUsed() {
    _SavePointsUsed++;
    if (CSavePoint *pSavePoint = GetCurrentSavePoint())
        pSavePoint->_time = static_cast<short>(_SavePointsUsed);
}

void CSavePointManager::SavePointNotUsedAfterAll_Sorry() {
    _SavePointsUsed--;
    if (CSavePoint *pSavePoint = GetCurrentSavePoint())
        pSavePoint->_time = -1;
}

CSavePoint *CSavePointManager::GetCurrentSavePoint() {
    for (auto it = _savepoints.GetHead(); it; ++it)
        if ((*it)->_bEnabled && (*it)->_pBox->Evaluate())
            return *it;
    if (_CurrentSavePoint)
        return _CurrentSavePoint;
    for (auto it = _savepoints.GetHead(); it; ++it)
        if ((*it)->_time == _SavePointsUsed)
            return *it;
    return nullptr;
}

ZeroList<CSavePoint *>::Iterator CSavePointManager::GetFirst() {
    return _savepoints.GetHead();
}

void CSavePointManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_SAVE) {
        pStream->WriteI8(static_cast<unsigned char>(_SavePointsUsed));
        pStream->WriteI8(static_cast<unsigned char>(_savepoints.GetCount()));
        for (auto it = _savepoints.GetHead(); it; ++it) {
            const CSavePoint *savepoint = *it;
            pStream->WriteBit(savepoint->_bEnabled);
            pStream->WriteCRC(savepoint->_cName);
            pStream->WriteCRC(savepoint->_cBoxTrigger);
            CLoadSave::SavePtr(pStream, savepoint->_pBox);
            pStream->WriteI16(static_cast<unsigned short>(savepoint->_time));
        }
    } else if (pass == LSP_LOAD) {
        _savepoints.DeleteAll();
        _SavePointsUsed = pStream->ReadI8();
        for (int count = pStream->ReadI8(); count > 0; count--) {
            const bool bEnabled = pStream->ReadBit();
            const CRC cName = pStream->ReadCRC();
            const CRC cBoxTrigger = pStream->ReadCRC();
            CBoxTrigger *pBox = static_cast<CBoxTrigger *>(CLoadSave::LoadPtr(pStream));
            CSavePoint *savepoint = new CSavePoint(cName, cBoxTrigger, pBox, bEnabled);
            savepoint->_time = static_cast<short>(pStream->ReadI16());
            _savepoints.Append(savepoint);
        }
    }
}

void CSavePointManager::DisableSavePoints() {
    _savepoints.DeleteAll();
    _CurrentSavePoint = nullptr;
    _bDisabled = true;
}

CSavePointManager::CSavePointManager()
    : _bInitialized(false), _SavePointsUsed(0), _CurrentSavePoint(nullptr), _effectTime(0.0f), _bDisabled(false),
      _pMeshSavepoint(nullptr) {

}

CSavePointManager::~CSavePointManager() {
    Shutdown();
}

void CSavePointManager::Submit(ZeroCamera *pCam) {}

void CSavePointManager::SetCurrentSavePoint(CSavePoint *value) {
    _CurrentSavePoint = value;  // inlined
}

CBoxTrigger *CSavePoint::GetBoxTrigger() {
    return _pBox;  // inlined
}

float CSavePoint::GetProximityTime() {
    return _proximityTime;  // inlined
}

}  // namespace fswth
