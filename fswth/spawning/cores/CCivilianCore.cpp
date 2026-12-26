#include "fswth/spawning/cores/CCivilianCore.h"

#include <cstdio>
#include <cstring>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CCivilian.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CMedicScript.h"
#include "fswth/script/behaviors/CCivBehavior.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static WLDCivilian Describe(const CCivilianCore &core) {
    WLDCivilian desc{};
    desc.matrix = core._mSpawnMatrix;
    desc.name = core._cCoreName;
    desc.mesh = core._cMesh;
    desc.head = core._cHead;
    desc.team = core._iSide;
    desc.script = core._cScript;
    desc.active = true;
    desc.female = core._bFemale;
    return desc;
}

CCivilianCore::CCivilianCore() {
    ClearData();
}

CCivilianCore::~CCivilianCore() {}

void CCivilianCore::ClearData() {
    CCore::ClearData();
    _cMesh = CRC();
    _cHead = CRC();
    _iSide = 0xffff;
    _cScript = CRC();
    _szDisplayName[0] = 0;
    _szVoiceName[0] = 0;
    _eType = CT_CIVILIAN;
    _pBehavior = nullptr;
    _CASEVACID = -1;
    _bCASEVACPosition = false;
    _bFemale = false;
}

void CCivilianCore::InitializeData(WLDCivilian *pWLDCivilian) {
    _mSpawnMatrix = pWLDCivilian->matrix;
    _cCoreName = pWLDCivilian->name;
    _iSpawnValue = pWLDCivilian->spawnValue;
    _iSpawnDestinationNode = pWLDCivilian->spawnNode;
    _cSpawnNodePathName = pWLDCivilian->spawnPath;
    _bSpawnNodeMandatory = pWLDCivilian->spawnPathMandatory;
    _iSpawnPriority = pWLDCivilian->spawnPriority;
    _fSpawnDelay = (float)pWLDCivilian->spawnDelay;
    _cMesh = pWLDCivilian->mesh;
    _cHead = pWLDCivilian->head;
    _iSide = (unsigned short)pWLDCivilian->team;
    _cScript = pWLDCivilian->script;
    _bFemale = pWLDCivilian->female;
    if (pWLDCivilian->active && _iSpawnValue < 1)
        _bStartsActive = true;
    // The two names follow the record
    const char *const pDisplayName = reinterpret_cast<const char *>(pWLDCivilian + 1);
    const char *const pVoiceName = pDisplayName + std::strlen(pDisplayName) + 1;
    std::snprintf(_szDisplayName, sizeof(_szDisplayName), "%.*s", static_cast<int>(sizeof(_szDisplayName) - 1), pDisplayName);
    std::snprintf(_szVoiceName, sizeof(_szVoiceName), "%.*s", static_cast<int>(sizeof(_szVoiceName) - 1), pVoiceName);
}

CAIActor *CCivilianCore::CreateEntity() {
    const WLDCivilian civ = Describe(*this);
    CCivilian *const pCivilian = new CCivilian;
    pCivilian->SetOwned(true);
    pCivilian->InitInstance(&civ, _szDisplayName, _szVoiceName);
    CAISoldier *const pAISoldier = new CAISoldier(_cCoreName, *pCivilian);
    pAISoldier->SetOwned(true);
    pAISoldier->_pCore = this;
    _pActor = pAISoldier;
    pAISoldier->Setup(CAISoldier::ROLE_NONE, _iSide);
    CAIManager::Get().AddSoldier(pAISoldier, CRC(CalcLowerCRC("_TEMP", _cCoreName.crc)), true, false, false, false);
    if (_cScript.NotEmpty())
        _pScript = CScript::CreateScript(_cScript, _cCoreName, pAISoldier, true);
    pCivilian->Activate();
    static_cast<CCivilianScript *>(_pScript)->SetCivBehavior(_pBehavior);
    if (_CASEVACID >= 0) {
        CMedicScript *const pMedic = static_cast<CMedicScript *>(_pScript);
        if (_bCASEVACPosition)
            pMedic->AssignCASEVAC(_CASEVACID, &_vCASEVACPosition, &_vCASEVACDirection);
        else
            pMedic->AssignCASEVAC(_CASEVACID, nullptr, nullptr);
    }
    return pCivilian->_pAISoldier;
}

void CCivilianCore::SetCivBehavior(CCivBehavior *pBehavior) {
    if (CCivilianScript *const pScript = static_cast<CCivilianScript *>(_pScript)) {
        pScript->SetCivBehavior(pBehavior);
        pBehavior = pScript->_StateData.u._pCivBehavior;
    }
    _pBehavior = pBehavior;
}

void CCivilianCore::RemoveCivBehavior(CCivBehavior *pBehavior) {
    if (CCivilianScript *const pScript = static_cast<CCivilianScript *>(_pScript)) {
        if (pScript->_StateData.u._pCivBehavior == pBehavior)
            pScript->SetCivBehavior(nullptr);
        if (pScript->_NextStateData.u._pCivBehavior == pBehavior) {
            pScript->_NextStateData._State = CCivilianScript::STATE_NONE;
            pScript->_NextStateData.u._pCivBehavior = nullptr;
        }
    }
    if (_pBehavior == pBehavior)
        _pBehavior = nullptr;
}

CCivBehavior *CCivilianCore::GetCivBehavior() {
    return _pBehavior;
}

void CCivilianCore::AssignCASEVAC(int ID, ZeroVector3 *vPosition, ZeroVector3 *vDirection) {
    _CASEVACID = ID;
    if (ID >= 0) {
        if (vPosition) {
            _bCASEVACPosition = true;
            _vCASEVACPosition = *vPosition;
        }
        if (vDirection)
            _vCASEVACDirection = *vDirection;
    }
    if (CMedicScript *const pMedic = static_cast<CMedicScript *>(_pScript)) {
        if (ID >= 0 && _bCASEVACPosition)
            pMedic->AssignCASEVAC(ID, &_vCASEVACPosition, &_vCASEVACDirection);
        else
            pMedic->AssignCASEVAC(ID, nullptr, nullptr);
    }
}

void CCivilianCore::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CHumanCore::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteBit(_pActor != nullptr);
        if (_pActor) {
            pStream->WriteI32(GetCivilian()->GetSaveID());
            pStream->WriteI32(_pActor->GetSaveID());
        }
        break;
    case LSP_TYPE_LOAD:
        if (pStream->ReadBit()) {
            const WLDCivilian civ = Describe(*this);
            const uint32_t MaxID = CLoadSave::GetMaxID();
            CLoadSave::SetMaxID(pStream->ReadI32() - 1);
            CCivilian *const pCivilian = new CCivilian;
            pCivilian->SetOwned(true);
            pCivilian->InitInstance(&civ, _szDisplayName, _szVoiceName);
            CLoadSave::SetMaxID(pStream->ReadI32() - 1);
            CAISoldier *const pAISoldier = new CAISoldier(_cCoreName, *pCivilian);
            pAISoldier->SetOwned(true);
            pAISoldier->_pCore = this;
            _pActor = pAISoldier;
            pAISoldier->Setup(CAISoldier::ROLE_NONE, _iSide);
            pCivilian->Activate();
            if (CLoadSave::GetMaxID() < MaxID)
                CLoadSave::SetMaxID(MaxID);
        }
        break;
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pBehavior);
        break;
    case LSP_LINK_LOAD:
        _pBehavior = static_cast<CCivBehavior *>(static_cast<CScript *>(CLoadSave::LoadPtr(pStream)));
        break;
    case LSP_SAVE:
        pStream->WriteI32(_CASEVACID);
        pStream->WriteBit(_bCASEVACPosition);
        if (_bCASEVACPosition) {
            pStream->WriteVector3(_vCASEVACPosition);
            pStream->WriteVector3(_vCASEVACDirection);
        }
        break;
    case LSP_LOAD:
        _CASEVACID = pStream->ReadI32();
        _bCASEVACPosition = pStream->ReadBit();
        if (_bCASEVACPosition) {
            _vCASEVACPosition = pStream->ReadVector3();
            _vCASEVACDirection = pStream->ReadVector3();
        }
        if (GetAISoldier()) {
            CScriptDescriptor kDesc{_cCoreName, _pActor, true};
            _pScript->InitInstance(&kDesc);
        }
        break;
    default:
        break;
    }
}

void CCivilianCore::UpdateData() {}

}  // namespace fswth
