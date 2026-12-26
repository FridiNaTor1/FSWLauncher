#include "fswth/script/CEntityScript.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

const float WAYPOINT_VERTICAL_DIST = 2.0f;

CEntityScript::CEntityScript() {
    InitData();
}

void CEntityScript::InitData() {
    _pActor = nullptr;
    _eController = CONTROLLER_HUMAN;
}

void CEntityScript::InitInstance(const CScriptDescriptor *pDesc) {
    CScript::InitInstance(pDesc);
    _MGetEntity.Init(*this);
    _pActor = pDesc->actor;
    CScriptManager::Get().AttachHandler(this);
}

EntityID CEntityScript::FindEntityIDByActor(const CAIActor *pActor) {
    EntityID id;
    if (pActor && pActor->_pCore && pActor->_pCore->_pScript)
        id = pActor->_pCore->_pScript->_ID;
    CEntityScript *pScript = FindEntityScriptByID(id);
    return pScript ? pScript->GetMe() : EntityID();
}

CEntityScript *CEntityScript::FindEntityScriptByID(EntityID ID) {
    MGetEntity m;
    DispatchMsg(m, ID, ID);
    return m.pObject;
}

ZeroVector3 CEntityScript::GetPosition(EntityID Who) {
    CEntityScript *pScript = FindEntityScriptByID(Who);
    return pScript ? pScript->GetPosition() : ZeroVector3();
}

ZeroVector3 CEntityScript::GetFacing(EntityID Who) {
    CEntityScript *pScript = FindEntityScriptByID(Who);
    return pScript ? pScript->GetFacing() : ZeroVector3();
}

CAIActor &CEntityScript::GetActor() {
    return *_pActor;
}

void CEntityScript::SetActor(CAIActor *pActor) {
    _pActor = pActor;
}

void CEntityScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    CScript::LoadSave(pStream, pass);
    if (pass == LSP_LINK_SAVE) {
        CLoadSave::SavePtr(pStream, _pActor);
        pStream->WriteI32(_eController);
    } else if (pass == LSP_LINK_LOAD) {
        _pActor = static_cast<CAIActor *>(CLoadSave::LoadPtr(pStream));
        _eController = static_cast<ControllerType>(pStream->ReadBits(32));
    }
}

CEntityScript::ControllerType CEntityScript::GetController() {
    return _eController;
}

bool CEntityScript::SetController(CEntityScript::ControllerType newType) {
    if (_eController == CONTROLLER_SCRIPT && newType == CONTROLLER_HUMAN)
        return false;
    if (!_pActor || !_pActor->_pCore || _pActor->_pCore->_coreState != CCore::CSTATE_ACTIVE)
        return false;
    if (_eController != newType) {
        _eController = newType;
        if (newType != CONTROLLER_HUMAN && newType != CONTROLLER_SCRIPT)
            UnpauseAI();
        else
            PauseAI();
    }
    return true;
}

EntityID CEntityScript::GetMe() {
    return _ID;  // inlined
}

EntityID CEntityScript::FindEntityIDByKey(unsigned int nKey) {
    return FindEntityIDByCRC(CRC(static_cast<int>(nKey)));  // inlined
}

bool CEntityScript::HasActor() const {
    return _pActor != nullptr;  // inlined
}

CCore *CEntityScript::GetCore() const {
    return _pActor ? _pActor->_pCore : nullptr;  // inlined
}

ZeroMsgHandlerResult CEntityScript::HandleMsg(MGetEntity &Msg, const ZeroMsgInfo &) {
    Msg.pObject = this;
    return PROCESSED_MSGRES;  // inlined
}

void CEntityScript::PauseAI() {}

void CEntityScript::UnpauseAI() {}

CEntityScript::~CEntityScript() {

}

const char *CEntityScript::GetDebugName() const {
    return "CEntityScript";
}

EntityID CEntityScript::FindEntityIDByCRC(CRC NameCRC) {
    EntityID id;
    if (auto *pNode = ScriptID::_NameIdTree.Find(NameCRC))
        id._n = pNode->info;
    return id;
}

}  // namespace fswth
