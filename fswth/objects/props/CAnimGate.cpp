#include "fswth/objects/props/CAnimGate.h"

#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/cellmap/CAIDynamicCell.h"
#include "fswth/ai/cellmap/CAIDynamicCellEdge.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/hud/hud_misc/HUDFacade.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroAABB.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/objects/foliage/CAnimGrass.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CGateManager.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

[[maybe_unused]] static CObjectFactoryT<CAnimProp,WLDAnimProp,CAnimGate> g_CAnimGate("anim_gate");
unsigned int g_AnimGateCount;
const ZeroRttiInfo CAnimGate::rtti("CAnimGate");

// The soldier of a core as long as it can walk
static CAISoldier *ActiveSoldier(const CCore *pCore) {
    CAISoldier *soldier = pCore->_pActor ? pCore->_pActor->GetSoldierPtr() : nullptr;
    return soldier && !soldier->IsOut() ? soldier : nullptr;
}

static CRC kOpenGate("vehicles::tank_turretstart");
static CRC kCloseGate("vehicles::tank_turretstart");

CAnimGate::CAnimGate() : _GateState(eGATE_CLOSED), _pSoundController(nullptr) {
    g_AnimGateCount++;
}

CAnimGate::~CAnimGate() {
    if (g_AnimGateCount)
        g_AnimGateCount--;
    EndAudioLoop();
}

void CAnimGate::InitInstance(const WLDAnimProp *pDesc) {
    CAnimProp::InitInstance(pDesc);
    CGateManager::Get().RegisterGate(this);
}

bool CAnimGate::CheckVehiclesAgainstOurCell() {
    for (auto *node = CPropManager::Get()._kVehicles.Minimum(); node; node = node->Next()) {
        const CVehicle &vehicle = *node->info;
        if (!vehicle._pWeapons[0] || !vehicle._pDynamicCell)
            continue;
        const auto &edges = vehicle._pDynamicCell->_LocalEdgeArray;
        for (int i = 0; i < edges.GetCount(); i++) {
            ZeroVector3 from = vehicle._WorldMtx.TransformVector(edges[i]._v1);
            ZeroVector3 to = vehicle._WorldMtx.TransformVector(edges[i]._v2);
            if (_pDynamicCell->IntersectLine(&from, &to))
                return true;
        }
    }
    return false;
}

bool CAnimGate::Update(float fDelta) {
    for (auto *node = _PeopleTouched.first; node;) {
        auto *next = node->next;
        CAISoldier *soldier = node->info->_pActor ? node->info->_pActor->GetSoldierPtr() : nullptr;
        if (soldier && soldier->IsOut()) {
            _PeopleTouched.Remove(node);
        } else if (soldier) {
            const ZeroVector3 feet = soldier->GetFeetPos();
            if (!_pDynamicCell->ContainsPoint(&feet, true, nullptr, true)) {
                _PeopleCrossed.Append(node->info);
                _PeopleTouched.Remove(node);
            }
        }  // without a soldier the original never leaves the loop
        node = next;
    }
    switch (_GateState) {
    case eGATE_CLOSING:
        if (!_pSoundController)
            StartAudioLoop(kCloseGate);
        if (_fTime > _pCurAnim->_Duration) {
            _GateState = eGATE_CLOSED;
            _PeopleCrossed.RemoveAll();
            _PeopleTouched.RemoveAll();
            EndAudioLoop();
        }
        break;
    case eGATE_OPEN:
        if (ClearToClose()) {
            _PeopleCrossed.RemoveAll();
            _PeopleTouched.RemoveAll();
        }
        break;
    case eGATE_OPENING:
        if (!_pSoundController)
            StartAudioLoop(kOpenGate);
        if (_fTime > _pCurAnim->_Duration) {
            _pDynamicCell->SetActive(false);
            _GateState = eGATE_OPEN;
            HUDFacade::RestartFloodFill();
            EndAudioLoop();
        }
        break;
    case eGATE_WANTTOCLOSE:
        if (ClearToClose()) {
            _GateState = eGATE_CLOSING;
            _pDynamicCell->SetActive(true);
            _pCurAnim = &_Animations->_pAnimations[1];
            HUDFacade::RestartFloodFill();
            _fTime = 0.0f;
            _bLoop = 0;
            _fSpeed = 1.0f;
            return true;
        }
        break;
    case eGATE_CLOSED:
        break;
    }
    return CAnimProp::Update(fDelta);
}

bool CAnimGate::SetGateState(GateState state) {
    if (!_Animations || _Animations->_AnimCount < 2)
        return false;
    if (state == eGATE_OPEN && _GateState == eGATE_CLOSED) {
        _GateState = eGATE_OPENING;
        _pCurAnim = &_Animations->_pAnimations[0];
        _fTime = 0.0f;
        _bLoop = 0;
        _fSpeed = 1.0f;
        return true;
    }
    if (state == eGATE_CLOSED && _GateState == eGATE_OPEN) {
        _GateState = eGATE_WANTTOCLOSE;
        return true;
    }
    return false;
}

bool CAnimGate::ClearToClose() {
    // Everybody of a team that went through has to be through
    bool clear = true;
    ZeroList<CAITeamHandle> teams;
    for (auto *node = _PeopleCrossed.first; node; node = node->next)
        if (CAISoldier *soldier = ActiveSoldier(node->info)) {
            const CAITeamHandle team = soldier->GetTeamHandle();
            bool known = false;
            for (auto *other = teams.first; other && !known; other = other->next)
                known = other->info == team;
            if (!known)
                teams.Append(team);
        }
    for (auto *node = teams.first; node && clear; node = node->next) {
        CAITeam *team = CAIManager::Get()._teamHandleManager.FindAITeam(node->info);
        for (auto *member = team ? team->_Soldiers.first : nullptr; member; member = member->next)
            if (ActiveSoldier(member->info) && !HasCrossed(member->info)) {
                clear = false;
                break;
            }
    }
    return !CheckVehiclesAgainstOurCell() && clear;
}

void CAnimGate::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CAnimProp::LoadSave(pStream, pass);
    AnimLoadSave(pStream, pass);
    LoadSave_CoreList(_PeopleTouched, pStream, pass);
    LoadSave_CoreList(_PeopleCrossed, pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBits(static_cast<uint32_t>(_GateState), 32);
    } else if (pass == LSP_LOAD) {
        const uint32_t state = pStream->ReadBits(32);
        _GateState = static_cast<GateState>(state);
        if (_pDynamicCell && state <= eGATE_WANTTOCLOSE)
            _pDynamicCell->SetActive(_GateState != eGATE_OPEN && _GateState != eGATE_WANTTOCLOSE);
    }
}

void CAnimGate::StartAudioLoop(CRC kSound) {
    CSoundSource *source = CSoundEngine::Get().Get3DSource(SOUNDSOURCEPRIORITY_HIGH);
    if (!source)
        return;
    source->Attach(_pSceneRoot);
    _pSoundController = source->PlayControlled(kSound);
    source->Release();
}

void CAnimGate::EndAudioLoop() {
    if (_pSoundController) {
        _pSoundController->Stop(true);
        _pSoundController->Release();
        _pSoundController = nullptr;
    }
}

CRC CAnimGate::GetRttiTypeID() {
    return rtti.GetTypeID();  // inlined
}

void CAnimGate::CrossedGate(CCore *pCore) {
    if (!HasCrossed(pCore))
        _PeopleCrossed.Append(pCore);  // inlined
}

void CAnimGate::OpenGate() {
    SetGateState(eGATE_OPEN);  // inlined
}

void CAnimGate::CloseGate() {
    SetGateState(eGATE_CLOSED);  // inlined
}

bool CAnimGate::WaitingToClose() {
    return _GateState == eGATE_WANTTOCLOSE;  // inlined
}

bool CAnimGate::HasCrossed(CCore *pCore) {
    return _PeopleCrossed.Find(pCore) != nullptr;  // inlined
}

bool CAnimGate::IsAudioLooping() {
    return _pSoundController != nullptr;  // inlined
}

bool CAnimGate::IsTypeID(CRC idcrc) const {
    return rtti.IsTypeID(idcrc) || CAnimProp::IsTypeID(idcrc);
}

CRC CAnimGate::GetTypeID() const {
    return rtti.GetTypeID();
}

GateState CAnimGate::GetGateState() {
    return _GateState;
}

void CAnimGate::TouchedGate(CCore *pCore) {
    if (!_PeopleTouched.Find(pCore))
        _PeopleTouched.Append(pCore);
}

}  // namespace fswth
