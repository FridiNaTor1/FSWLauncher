#include "fswth/script/CScriptManager.h"

#include <bit>
#include <cstdio>
#include <utility>
#include <vector>

#include "engine/once.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/hud/cursors/GrenadeCursor.h"
#include "fswth/hud/cursors/MovementCursor.h"
#include "fswth/hud/cursors/TargetCursor.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDCASEVAC.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CReportingManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/network/player_view.h"
#include "fswth/objects/CObjectiveManager.h"
#include "fswth/runtime/as_original.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CMultiplayerGameManager.h"
#include "fswth/script/CSavePointManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptCallback.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/CTriggerParser.h"
#include "fswth/script/behaviors/CCreateAITrigger.h"
#include "fswth/script/behaviors/scriptbehaviors/CActivateCinematic.h"
#include "fswth/script/behaviors/scriptbehaviors/CEnterExitBehavior.h"
#include "fswth/script/behaviors/scriptbehaviors/CSetCamera.h"
#include "fswth/script/triggers/CExplosionTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/script/triggers/CSpecialAssetTrigger.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/UIMisc.h"
#include "fswth/utility/CBitStream.h"
#include "platform/prefetch.h"

namespace fswth {

namespace {

// Tags of the saved parts
constexpr uint32_t SAVE_TAG = 0x534d4752;  // SMGR
constexpr uint32_t SAVE_EXPRESSIONS = 0x45585031;  // EXP1
constexpr uint32_t SAVE_ACTIONS = 0x41435453;  // ACTS

template <typename T>
void RemoveFrom(ZeroList<T> &list, T item) {
    for (auto *node = list.GetFirst(); node; node = node->next)
        if (node->info == item) {
            list.Remove(node);
            return;
        }
}

// The last one takes the place of the one that goes.
void RemoveFrom(ZeroDynArray<CExpression *, 128> &array, CExpression *p) {
    const short i = array.Find(p);
    if (i < 0)
        return;
    array[i] = array[array.GetCount() - 1];
    array.SetCount(array.GetCount() - 1);
}

template <typename M>
ZeroMsgHandlerResult Tell(ZeroList<CMsgExpression *> &list, M &msg, bool bWaitedForOnly = true) {
    for (auto *node = list.GetFirst(); node; node = node->next) {
        CMsgExpression *pExp = node->info;
        if ((!bWaitedForOnly || pExp->GetActiveRef() > 0) && pExp->IsEnabled())
            pExp->HandleMessage(msg);
    }
    return PROCESSED_MSGRES;
}

}  // namespace

ZeroList<CTriggerParser *> CScriptManager::_TriggerWatchList;

CScriptManager &CScriptManager::Get() {
    return fsw::Once([]() -> auto & {
        static CScriptManager me;
        return me;
    });
}

CScriptManager::CScriptManager() {
    _ID = ZeroID::Create();
    _bLockAbilityEnabled = false;
    _bMovementLockedFirst = true;
    _bGameOver = false;
    _bGameSuccess = false;
    _bWonGame = false;
    for (bool &lock : _bUILock)
        lock = false;
    _CatchButton = BUTTON_NONE;
    _CatchAnalog = BUTTON_NONE;
    _CatchButtonAttempt = BUTTON_NONE;
    _bCheatFlag = false;
    _IHateWaiting = 0;
    CSavePointManager::Get();
    CObjectiveManager::Get();
    CCASEVACManager::Get();
    _pMPGameManager = new CMultiplayerGameManager;
    _dwHumanCount = 0;
    _dwVehicleCount = 0;
    _pLastExpression = nullptr;
    _pLastAction = nullptr;
    _bDoRender = false;
    _bDoRenderPaths = false;
    _bDoRenderWaypoints = false;
    _bDoRenderScriptAI = false;
    _bDoRenderBehaviorData = false;
    _GrenadeDestination = ZeroVector3(0.0f, 0.0f, 0.0f);
    // The original's build does this before the message types have their numbers, so it never hears of any (notes/th/RE.md)
    if (!AsOriginal()) {
        _MSoldierDie.Init(*this);
        _MSoldierRevived.Init(*this);
        _MCinemeaticComplete.Init(*this);
        _MAIMoveActionDone.Init(*this);
        _MAIFireSectorSet.Init(*this);
        _MAIGrenadeThrown.Init(*this);
        _MAIActionsKilled.Init(*this);
        _MAICASEVAC.Init(*this);
        _MPickedUpMessage.Init(*this);
        _MAISoldierInjured.Init(*this);
        _MSetManualTrigger.Init(*this);
        _MCinematic.Init(*this);
    }
    _bNoExpressions = false;
}

CScriptManager::~CScriptManager() {
    delete _pMPGameManager;
    _pMPGameManager = nullptr;
}

void CScriptManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE: TypeSave(pStream); break;
    case LSP_TYPE_LOAD: TypeLoad(pStream); break;
    case LSP_SAVE: Save(pStream); break;
    case LSP_LOAD: Load(pStream); break;
    default: break;
    }
    CManualTrigger::LoadSaveTrueTrigger(pStream, pass);
    if (_pMPGameManager)
        _pMPGameManager->LoadSave(pStream, pass);
}

void CScriptManager::TypeLoad(CBitStream *pStream) {
    pStream->ReadI32();
    pStream->ReadI32();
    for (int count = pStream->ReadI16(); count > 0; count--) {
        const CRC type = pStream->ReadCRC();
        const uint32_t id = pStream->ReadI32();
        if (CLoadSave *pExp = CLoadSave::FindLS(id))
            pExp->LoadSave(pStream, LSP_TYPE_LOAD);
        else
            GetCreator(type)(pStream)->SetSaveID(id);
    }
    // The saved order first, then those made here that were switched off in the save. The original writes the saved ones over
    // the first of the list and leaves the rest and the count: a trigger stands there twice then, goes at twice the speed, and
    // when it is deleted the second entry leads to freed memory.
    ZeroDynArray<CExpression *, 128> kMade(_kTriggerExpressionsArray);
    _kTriggerExpressionsArray.SetCount(0);
    _bPlacesKnown = false;
    for (int count = pStream->ReadI16(); count > 0; count--)
        if (CLoadSave *pExp = CLoadSave::LoadPtr(pStream))
            _kTriggerExpressionsArray.Add(static_cast<CExpression *>(pExp));
    for (int i = 0; i < kMade.GetCount(); i++)
        if (_kTriggerExpressionsArray.Find(kMade[i]) < 0)
            _kTriggerExpressionsArray.Add(kMade[i]);
    for (auto *node = _ScriptTriggerList.GetFirst(); node; node = node->next)
        node->info->SetTrigger(static_cast<CExpression *>(CLoadSave::LoadPtr(pStream)));
}

void CScriptManager::TypeSave(CBitStream *pStream) {
    pStream->WriteI32(SAVE_TAG);
    pStream->WriteI32(SAVE_EXPRESSIONS);
    pStream->WriteI16(static_cast<unsigned short>(_kExpressionsArray.GetCount()));
    for (int i = 0; i < _kExpressionsArray.GetCount(); i++) {
        CExpression *pExp = _kExpressionsArray[i];
        pStream->WriteCRC(pExp->GetTypeID());
        pStream->WriteI32(pExp->GetSaveID());
        pExp->LoadSave(pStream, LSP_TYPE_SAVE);
    }
    pStream->WriteI16(static_cast<unsigned short>(_kTriggerExpressionsArray.GetCount()));
    for (int i = 0; i < _kTriggerExpressionsArray.GetCount(); i++)
        CLoadSave::SavePtr(pStream, _kTriggerExpressionsArray[i]);
    for (auto *node = _ScriptTriggerList.GetFirst(); node; node = node->next)
        CLoadSave::SavePtr(pStream, node->info->_pTrigger);
}

void CScriptManager::Load(CBitStream *pStream) {
    pStream->ReadI32();
    pStream->ReadI32();
    for (int count = pStream->ReadI16(); count > 0; count--) {
        const bool bNew = pStream->ReadBit();
        const bool bDelete = pStream->ReadBit();
        CScript *pScript = static_cast<CScript *>(CLoadSave::FindLS(pStream->ReadI32()));
        CScriptCallback *pCallback = GetCallback(pStream->ReadCRC());
        CExpression *pExp = static_cast<CExpression *>(CLoadSave::FindLS(pStream->ReadI32()));
        const float fDelay = pStream->ReadF32();
        const float fDelayTime = pStream->ReadF32();
        CLoadSave *pParam = CLoadSave::LoadPtr(pStream);
        if (!pScript || !pCallback || !pExp)
            continue;
        CScriptAction *pAction = pScript->CreateLocalScriptAction(pCallback->GetFuncCRC(), pExp, fDelay);
        pAction->SetNew(bNew);
        pAction->MarkDelete(bDelete);
        pAction->SetDelayTime(fDelayTime);
        pAction->SetParam(pParam);
    }
    _CatchButton = static_cast<TUIActionID>(pStream->ReadI8());
    _CatchAnalog = static_cast<TUIActionID>(pStream->ReadI8());
    for (bool &lock : _bUILock) {
        lock = pStream->ReadBit();
        _bLockAbilityEnabled |= lock;
    }
    for (int count = pStream->ReadI8(); count > 0; count--)
        if (CLoadSave *pSoldier = CLoadSave::LoadPtr(pStream))
            _DeadPeople.Append(static_cast<CAIActor *>(pSoldier)->_pCore);
    for (int i = 0; i < _kExpressionsArray.GetCount(); i++)
        if (_kExpressionsArray[i]->GetPassiveRef() == 1)
            RemoveExpression_Pending(_kExpressionsArray[i]);
}

void CScriptManager::Save(CBitStream *pStream) {
    pStream->WriteI32(SAVE_TAG);
    pStream->WriteI32(SAVE_ACTIONS);
    pStream->WriteI16(static_cast<unsigned short>(_kActions.GetCount()));
    for (auto *node = _kActions.GetFirst(); node; node = node->next) {
        const CScriptAction *pAction = node->info;
        pStream->WriteBit(pAction->_bNew);
        pStream->WriteBit(pAction->_bDelete);
        pStream->WriteI32(pAction->_pCallback->GetThisID());
        pStream->WriteCRC(pAction->_pCallback->GetFuncCRC());
        pStream->WriteI32(pAction->_kCondition._pExp->GetSaveID());
        pStream->WriteF32(pAction->_fDelay);
        pStream->WriteF32(pAction->_fDelayTime);
        CLoadSave::SavePtr(pStream, pAction->_pParam);
    }
    pStream->WriteI8(static_cast<unsigned char>(_CatchButton));
    pStream->WriteI8(static_cast<unsigned char>(_CatchAnalog));
    for (const bool lock : _bUILock)
        pStream->WriteBit(lock);
    pStream->WriteI8(static_cast<unsigned char>(_DeadPeople.GetCount()));
    for (auto *node = _DeadPeople.GetFirst(); node; node = node->next) {
        CAIActor *pActor = node->info->_pActor;
        CLoadSave::SavePtr(pStream, pActor ? pActor->GetSoldierPtr() : nullptr);
    }
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MAISoldierDied &Msg, const ZeroMsgInfo &) {
    _DeadPeople.Append(Msg._pSoldier);
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MAISoldierRevived &Msg, const ZeroMsgInfo &) {
    if (Msg._pCore && Msg._pCore->_pActor && Msg._pCore->_pActor->GetSoldierPtr())
        RemoveFrom(_DeadPeople, Msg._pCore);
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MCinematicComplete &, const ZeroMsgInfo &) {
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MAIMoveActionDone &Msg, const ZeroMsgInfo &) {
    return Tell(_kMsgExpressions, Msg);
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MAIFireSectorSet &Msg, const ZeroMsgInfo &) {
    return Tell(_kMsgExpressions, Msg);
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MAIGrenadeThrown &Msg, const ZeroMsgInfo &) {
    return Tell(_kMsgExpressions, Msg);
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MActionsKilled &Msg, const ZeroMsgInfo &) {
    for (auto *node = _kMsgExpressions.GetFirst(); node; node = node->next)
        if (node->info->GetActiveRef() > 0 && node->info->IsEnabled())
            node->info->ClearMessage(&Msg);
    return PROCESSED_MSGRES;
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MAICASEVAC &Msg, const ZeroMsgInfo &) {
    return Tell(_kMsgExpressions, Msg);
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MPickedUpMessage &Msg, const ZeroMsgInfo &) {
    return Tell(_kMsgExpressions, Msg);
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MAISoldierInjured &Msg, const ZeroMsgInfo &) {
    return Tell(_kMsgExpressions, Msg);
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MSetManualTrigger &Msg, const ZeroMsgInfo &) {
    return Tell(_kMsgExpressions, Msg, false);
}

void CScriptManager::ActivateReportVisible(MReportVisible &Msg) {
    CReportingManager::Get().NetActivateReportCinematic(Msg._index, Msg._cRoot);
}

void CScriptManager::ActivateReport(MReportActivate &Msg) {
    CReportingManager::Get().NetActivateReport(Msg._index, Msg._cTargetSoldier);
    MSoldierGPSOrder order;
    order._bBegin = false;
    order._pCore = CSpawnManager::Get().GetCore(Msg._cTargetSoldier);
    DispatchMsg(order, CAIManager::Get().GetID(), GetID());
}

ZeroMsgHandlerResult CScriptManager::HandleMsg(MCinematic &Msg, const ZeroMsgInfo &) {
    CCinematicManager::Get().NetActivateCinematic(Msg._uniqueID);
    return PROCESSED_MSGRES;
}

void CScriptManager::AttachScript(CScript *pScript) {
    _Scripts.Append(pScript);
    pScript->AddRef();
}

void CScriptManager::DetachScript(CScript *pScript) {
    RemoveFrom(_Scripts, pScript);
    pScript->Release();
}

void CScriptManager::AttachHandler(CScript *pScript) {
    _MsgGroup.Attach(pScript->_ID, false);
    pScript->AddRef();
}

void CScriptManager::DetachHandler(CScript *pScript) {
    _MsgGroup.Detach(pScript->_ID);
    pScript->Release();
}

void CScriptManager::CreateNewScript(CRC name, bool bActive) {
    CScript::CreateScript(name, name, nullptr, bActive);
}

ScriptID CScriptManager::DeleteScript(CScript *pScript) {
    const ScriptID id = pScript->_ID;
    DetachHandler(pScript);
    DetachScript(pScript);
    return id;
}

ScriptID CScriptManager::GetScriptIDForActor(const CAIActor *pActor) {
    if (pActor && pActor->_pCore && pActor->_pCore->_pScript)
        return pActor->_pCore->_pScript->_ID;
    return ScriptID();
}

void CScriptManager::Setup() {
    ScriptID::Setup();
    CAIManager::Get().GetMsgGroup().Attach(_ID, false);
    CScriptDescriptor desc;
    desc.name = CRC("Default");
    desc.actor = nullptr;
    desc.active = true;
    CDefaultScript::Get().InitInstance(&desc);
    _bDoRender = false;
    _bDoRenderPaths = false;
    _bDoRenderWaypoints = false;
    _bDoRenderScriptAI = false;
    _bDoRenderBehaviorData = false;
}

void CScriptManager::SetupPlatformSpecificTriggers() {
    CManualTrigger::SetManualTrigger(CRC("_XBOX_"), true, CRC());
}

void CScriptManager::Cleanup() {
    CManualTrigger::Cleanup();
    _bRowsKnown = false;
    _bPlacesKnown = false;
    _kActions.DeleteAll();
    DeleteAllScripts();
    ReleaseAllExpressions();
    _kMsgExpressions.RemoveAll();
    _LocatorList.DeleteAll();
    _PathList.DeleteAll();
    _ScriptTriggerList.DeleteAll();
    _Parsers.clear();
    ScriptID::Cleanup();
    CAIManager::Get().GetMsgGroup().Detach(_ID);
    if (_pMPGameManager)
        _pMPGameManager->Cleanup();
    _DeadPeople.RemoveAll();
    _kExpressionsArray.Reset();
    for (int i = 0; i < _kTriggerExpressionsArray.GetCount(); i++)
        _kTriggerExpressionsArray[i]->_nPlace = -1;  // (somebody still holds them)
    _kTriggerExpressionsArray.Reset();
    _kExpressions_PendingRemove.Reset();
    CCreateAITrigger::Cleanup();
    CSpecialAssetTrigger::_crcTeam = CRC();
    CSpecialAssetTrigger::_bIsCalled = false;
    CSetCamera::Cleanup();
    CActivateCinematic::s_MaxCID = 0x20000;
    CEnterExitBehavior::_MaxCID = 0x10000;
    _pLastExpression = nullptr;
    _pLastAction = nullptr;
    _IHateWaiting = 0;
    _bCheatFlag = false;
    _bGameOver = false;
    _bGameSuccess = false;
    _bWonGame = false;
    _TriggerWatchList.RemoveAll();
    _bNoExpressions = false;
}

void CScriptManager::ReleaseAllExpressions() {
    for (auto *node = _ScriptTriggerList.GetFirst(); node; node = node->next)
        node->info->SetTrigger(nullptr);
    // From the end, as an expression that goes leaves its place to the last one
    for (int i = _kExpressionsArray.GetCount() - 1; i >= 0; i--)
        if (i < _kExpressionsArray.GetCount())
            _kExpressionsArray[i]->RemPassiveRef();
}

void CScriptManager::DeleteAllScripts() {
    for (auto *node = _Scripts.GetFirst(); node;) {
        CScript *pScript = node->info;
        node = node->next;
        DetachHandler(pScript);
        DetachScript(pScript);
    }
}

// (Only those that wait for the old one have it somewhere)
void CScriptManager::RelinkActions(CExpression *pOld, CExpression *pNew) {
    std::vector<CScriptAction *> kWaiting = pOld->GetWaiting();
    std::sort(kWaiting.begin(), kWaiting.end());
    kWaiting.erase(std::unique(kWaiting.begin(), kWaiting.end()), kWaiting.end());
    for (CScriptAction *pAction : kWaiting)
        pAction->_kCondition._pExp->RemWaiting(pAction);
    if (_bRowsKnown) {
        std::sort(kWaiting.begin(), kWaiting.end(), [](const CScriptAction *a, const CScriptAction *b) { return a->_nRow < b->_nRow; });
        for (CScriptAction *pAction : kWaiting)
            pAction->Replace(pOld, pNew);
    } else {
        for (auto *node = _kActions.GetFirst(); node;) {
            CScriptAction *pAction = node->info;
            node = node->next;
            pAction->Replace(pOld, pNew);
        }
    }
    for (CScriptAction *pAction : kWaiting) {
        pAction->_kCondition._pExp->AddWaiting(pAction);
        ForgetResult(*pAction);
    }
}

void CScriptManager::Activate() {
    for (auto *node = _Scripts.GetFirst(); node;) {
        CScript *pScript = node->info;
        node = node->next;
        if (!pScript->IsActive())
            pScript->SetActive(pScript->_ActivateOnStartup);
    }
}

void CScriptManager::AttachTriggerExpression(CExpression *p) {
    p->_nPlace = static_cast<short>(_kTriggerExpressionsArray.GetCount());
    _kTriggerExpressionsArray.Add(p);
    if (!_bPlacesKnown)
        return;
    _Visits.resize((static_cast<size_t>(p->_nPlace) >> 5) + 1);
    NoteVisit(*p);
}

void CScriptManager::DetachTriggerExpression(CExpression *p) {
    const short nPlace = std::exchange(p->_nPlace, static_cast<short>(-1));
    if (!_bPlacesKnown) {
        RemoveFrom(_kTriggerExpressionsArray, p);
        return;
    }
    if (nPlace < 0)
        return;
    // The last one takes the place of the one that goes
    const int nLast = _kTriggerExpressionsArray.GetCount() - 1;
    CExpression *const pLast = _kTriggerExpressionsArray[nLast];
    _kTriggerExpressionsArray[nPlace] = pLast;
    _kTriggerExpressionsArray.SetCount(nLast);
    _Visits[static_cast<size_t>(nLast) >> 5] &= ~(1u << (nLast & 31));
    if (pLast == p)
        return;
    pLast->_nPlace = nPlace;
    NoteVisit(*pLast);
}

void CScriptManager::NoteVisit(const CExpression &Exp) {
    if (!_bPlacesKnown || Exp._nPlace < 0)
        return;
    const uint32_t bit = 1u << (Exp._nPlace & 31);
    uint32_t &word = _Visits[static_cast<size_t>(Exp._nPlace) >> 5];
    word = Exp.WantsVisit() ? word | bit : word & ~bit;
}

void CScriptManager::PlaceTriggers() {
    const int count = _kTriggerExpressionsArray.GetCount();
    for (int i = 0; i < count; i++)
        _kTriggerExpressionsArray[i]->_nPlace = -1;
    bool bOnce = true;
    for (int i = 0; i < count; i++) {
        bOnce &= _kTriggerExpressionsArray[i]->_nPlace < 0;
        _kTriggerExpressionsArray[i]->_nPlace = static_cast<short>(i);
    }
    if (!bOnce)
        return;  // (one stands there twice, from a save)
    _Visits.assign((static_cast<size_t>(count) + 31) >> 5, 0);
    _bPlacesKnown = true;
    for (int i = 0; i < count; i++)
        NoteVisit(*_kTriggerExpressionsArray[i]);
}

// From this place on; past the end when there is none
int CScriptManager::GetNextVisit(int nPlace) const {
    constexpr int NONE = 1 << 24;
    size_t i = static_cast<size_t>(nPlace) >> 5;
    if (i >= _Visits.size())
        return NONE;
    uint32_t word = _Visits[i] & (~0u << (nPlace & 31));
    while (!word) {
        if (++i >= _Visits.size())
            return NONE;
        word = _Visits[i];
    }
    return static_cast<int>(i << 5) + std::countr_zero(word);
}

void CScriptManager::AttachExpression(CExpression *p) {
    _kExpressionsArray.Add(p);
}

void CScriptManager::DetachExpression(CExpression *p) {
    RemoveFrom(_kExpressionsArray, p);
    // More than once when a save was loaded: that forgets who is in the list already
    for (short i; (i = _kExpressions_PendingRemove.Find(p)) >= 0;)
        _kExpressions_PendingRemove[i] = nullptr;
}

void CScriptManager::SetGameOver() {
    _bGameOver = true;
    CCinematicManager::Get().SetCineractiveMode(true);
}

void CScriptManager::Update(float dt) {
    player_view::CatchUp();
    _dwHumanCount = CAIManager::Get().GetHumanTargetList(_lplpHumans, std::ssize(_lplpHumans));
    _dwVehicleCount = CAIManager::Get().GetVehicleTargetList(_lplpVehicles, std::ssize(_lplpVehicles));
    // In mission 1 seven hundred of them are there, and a hundred and eighty have something to do. A trigger that goes leaves its
    // place to the last one, and those that come after the pass has begun wait for the next step
    if (!_bPlacesKnown)
        PlaceTriggers();
    const bool bAll = !_bPlacesKnown || s_bCheckConditions;
    s_nPass = ++s_nPasses;
    for (int i = 0, count = _kTriggerExpressionsArray.GetCount(); i < count; i++) {
        if (!bAll) {
            i = GetNextVisit(i);
            if (const int nNext = i < count ? GetNextVisit(GetNextVisit(i + 1) + 1) : count; nNext < _kTriggerExpressionsArray.GetCount())
                fsw::PrefetchAll(_kTriggerExpressionsArray[nNext]);
        }
        if (i >= count || i >= _kTriggerExpressionsArray.GetCount())
            break;
        CExpression *pExp = _kTriggerExpressionsArray[i];
        if (!pExp->GetActiveRef() || !pExp->IsEnabled())
            continue;
        const bool bLeftOut = s_bCheckConditions && _bPlacesKnown && GetNextVisit(i) != i;
        const uint32_t nBefore = bLeftOut ? pExp->HashState() : 0;
        pExp->Set(pExp->Update(dt));
        pExp->SetUpdated(true);
        if (bLeftOut)
            Checked(pExp->HashState() != nBefore);
    }
    s_nPass = 0;
    ProcessActions(dt);
    CExplosionTrigger::UpdateExplosions(dt);
    RemoveUnused();
    Update_PendingRemove();
    if (_pMPGameManager)
        _pMPGameManager->Update(dt);
}

// Triggers nobody uses any more
void CScriptManager::RemoveUnused() {
    const bool bLook = std::exchange(_bLookForUnused, false);
    if (!bLook && !s_bCheckConditions)
        return;
    for (size_t i = 0; i < _Parsers.size(); i++) {
        if (i + 8 < _Parsers.size()) {
            fsw::Prefetch(_Parsers[i + 8]);
            fsw::Prefetch(_Parsers[i + 4]->_pTrigger);
        }
        CTriggerParser *pParser = _Parsers[i];
        CExpression *pExp = pParser->_pTrigger;
        if (!pExp || pExp->GetPassiveRef() != 2 || pParser->IsSticky() || pExp->GetHighestActiveRef() >= 1)
            continue;
        s_nWrongConditions += !bLook;
        pParser->SetTrigger(nullptr);
    }
}

void CScriptManager::ListActions() {
    _ActionRows.clear();
    for (auto *node = _kActions.GetFirst(); node; node = node->next) {
        node->info->_nRow = static_cast<int>(_ActionRows.size());
        _ActionRows.push_back({node->info, node});
    }
    _bRowsKnown = true;
}

void CScriptManager::WakeAction(const CScriptAction &action) {
    if (_bRowsKnown && action._nRow >= 0)
        _ActionRows[static_cast<size_t>(action._nRow)].bRests = false;
}

void CScriptManager::ForgetResult(const CScriptAction &action) {
    if (_bRowsKnown && action._nRow >= 0)
        _ActionRows[static_cast<size_t>(action._nRow)].bKnown = false;
}

CScriptManager::ActionRow::TResult CScriptManager::GetResult(ActionRow &row) {
    CCondition &condition = row.pAction->_kCondition;
    const auto WorkOut = [&] {
        return !condition.IsEnabled() ? ActionRow::OFF : condition.Evaluate() ? ActionRow::YES : ActionRow::NO;
    };
    if (row.bKnown) {
        if (s_bCheckConditions) {
            const uint32_t nVersion = CExpression::GetVersion(), nHash = condition.HashState();
            s_nKnownConditions++;
            s_nWrongConditions += WorkOut() != row.eResult || condition.HashState() != nHash || CExpression::GetVersion() != nVersion;
        }
        return row.eResult;
    }
    row.bKnown = true;
    return row.eResult = WorkOut();
}

// Each action in the order of the list, as the original goes through it. What one does may make others, at the end of the list,
// or change the conditions of those that come after it
void CScriptManager::ProcessActions(float dt) {
    if (!_bRowsKnown)
        ListActions();
    const auto Rests = [](const ActionRow &row) { return row.bRests && row.bKnown; };
    ZeroList<CScriptAction *>::Node *next = nullptr;
    bool bGaps = false;
    for (size_t i = 0; i < _ActionRows.size() && _bRowsKnown; i++) {
        const size_t left = _ActionRows.size() - i;
        ActionRow *const row = &_ActionRows[i];
        if (left > 8 && !Rests(row[8]))
            fsw::Prefetch(row[8].pAction);
        if (left > 4 && !Rests(row[4]))
            row[4].pAction->FetchCallback();
        CScriptAction *const pAction = row->pAction;
        const bool bRested = Rests(*row);
        if (bRested) {
            if (!s_bCheckConditions)
                continue;
            s_nWrongConditions += !pAction->Rests();
        }
        auto *const node = row->pNode;
        // Who comes after the last one from here on has his turn in the next step
        const bool bLast = left == 1;
        next = bLast ? nullptr : row[1].pNode;
        bool bDelete = pAction->ShouldDelete();
        if (!bDelete) {
            // A new action waits for the next step
            if (pAction->IsNew()) {
                pAction->SetNew(false);
            } else {
                const ActionRow::TResult eResult = GetResult(*row);
                row->bRests = eResult != ActionRow::YES && pAction->Rests();
                if (bRested && !row->bRests)
                    s_nWrongConditions++;
                if (eResult != ActionRow::OFF && !row->bRests)
                    bDelete = !pAction->Process(eResult == ActionRow::YES, dt);
            }
        }
        if (bDelete) {
            _kActions.Remove(node);
            delete pAction;
            if (_bRowsKnown)
                _ActionRows[i].pNode = nullptr;
            bGaps = true;
        }
        if (bLast)
            break;
    }
    if (_bRowsKnown) {
        if (bGaps) {
            std::erase_if(_ActionRows, [](const ActionRow &row) { return !row.pNode; });
            for (size_t i = 0; i < _ActionRows.size(); i++)
                _ActionRows[i].pAction->_nRow = static_cast<int>(i);
        }
        return;
    }
    // One of them has made it another list: the rest one by one
    for (auto *node = next; node;) {
        auto *current = node;
        CScriptAction *pAction = node->info;
        node = node->next;
        bool bDelete = pAction->ShouldDelete();
        if (!bDelete) {
            if (pAction->IsNew())
                pAction->SetNew(false);
            else
                bDelete = !pAction->Process(dt);
        }
        if (bDelete) {
            _kActions.Remove(current);
            delete pAction;
        }
    }
}

bool CScriptManager::ReportConditions() {
    if (s_nKnownConditions)
        fprintf(stderr, "scripts: %u conditions were known, %u of them wrong\n", s_nKnownConditions, s_nWrongConditions);
    return !s_nWrongConditions;
}

void CScriptManager::Update_PendingRemove() {
    for (int i = 0; i < _kExpressions_PendingRemove.GetCount(); i++) {
        CExpression *pExp = _kExpressions_PendingRemove[i];
        if (!pExp)
            continue;
        if (pExp->GetPassiveRef() == 1 && pExp->GetHighestActiveRef() == 0)
            pExp->RemPassiveRef();
        else
            pExp->PendingRemove(false);
        _kExpressions_PendingRemove[i] = nullptr;
    }
    _kExpressions_PendingRemove.SetCount(0);
}

void CScriptManager::FlushActions() {
    _bRowsKnown = false;
    for (auto *node = _kActions.GetFirst(); node;) {
        auto *current = node;
        CScriptAction *pAction = node->info;
        node = node->next;
        if (!pAction->IsNew() && pAction->ShouldDelete()) {
            _kActions.Remove(current);
            delete pAction;
        }
    }
}

void CScriptManager::AttachTriggerParser(CTriggerParser *pDesc) {
    _ScriptTriggerList.Append(pDesc);
    _Parsers.push_back(pDesc);
    LookForUnused();
}

void CScriptManager::AddLocator(const ZeroMatrix &matrix, CRC name, CRC) {
    _LocatorList.Append(new CLocator(matrix.posit___, matrix.front___, name));
}

void CScriptManager::AddPath(CPath *pPath) {
    _PathList.Append(pPath);
}

CLocator *CScriptManager::GetLocator(CRC cName) {
    for (auto *node = _LocatorList.GetFirst(); node; node = node->next)
        if (node->info->_crcName == cName)
            return node->info;
    return nullptr;
}

CTriggerParser *CScriptManager::GetScriptTrigger(CRC cName) {
    for (auto *node = _ScriptTriggerList.GetFirst(); node; node = node->next)
        if (node->info->_cName == cName)
            return node->info;
    return nullptr;
}

CPath *CScriptManager::GetPath(CRC cName) {
    for (auto *node = _PathList.GetFirst(); node; node = node->next)
        if (node->info->_crcName == cName)
            return node->info;
    return nullptr;
}

CScript *CScriptManager::GetScript(CRC id) {
    if (!id.GetCRC())
        return nullptr;
    for (auto *node = _Scripts.GetFirst(); node; node = node->next)
        if (node->info->id == id)
            return node->info;
    return nullptr;
}

CCore **CScriptManager::GetHumanTargetList(unsigned int *lpdwCount) {
    *lpdwCount = _dwHumanCount;
    return _lplpHumans;
}

CCore **CScriptManager::GetVehicleTargetList(unsigned int *lpdwCount) {
    *lpdwCount = _dwVehicleCount;
    return _lplpVehicles;
}

CTrigger CScriptManager::CreateTrigger(CRC cName) {
    CTrigger tempTrigger;
    CTriggerParser *pParser = GetScriptTrigger(cName);
    if (!pParser)
        return tempTrigger;
    if (!pParser->_pTrigger) {
        tempTrigger = pParser->Create();
        pParser->SetTrigger(tempTrigger._pExp);
    }
    return CTrigger(pParser->_pTrigger);
}

bool CScriptManager::IHateWaiting() {
    return _IHateWaiting > 0 && _IHateWaiting-- > 0;
}

uint32_t CScriptManager::HashState() {
    const CExpression::HashPass pass;
    uint32_t hash = _kActions.GetCount();
    uint32_t counter = 0;
    for (auto *node = _kActions.GetFirst(); node; node = node->next)
        hash ^= node->info->HashState() ^ counter++;
    hash ^= static_cast<uint32_t>(_kExpressionsArray.GetCount());
    for (int i = 0; i < _kExpressionsArray.GetCount(); i++)
        hash ^= _kExpressionsArray[i]->GetTypeID().GetCRC() ^ _kExpressionsArray[i]->HashState() ^ counter++;
    return hash;
}

int CScriptManager::GetDigitalIndex(int buttonID, int hudEvent) {
    if (hudEvent != 1 && hudEvent != 2)
        return -1;
    const bool bHeld = hudEvent == 2;
    switch (buttonID) {
    case 1: return DPAD_UP;
    case 2: return DPAD_DOWN;
    case 3: return DPAD_LEFT;
    case 4: return DPAD_RIGHT;
    case 6: return CTargetCursor::Get()._bActive ? BUTTON_FAIL : BUTTON_BACK;
    case 7: return BUTTON_LEFTSTICK;
    case 8: return BUTTON_RIGHTSTICK;
    case 9: break;
    case 10: return bHeld ? BUTTON_TAKECOVER : BUTTON_CANCEL;
    case 11: return bHeld ? BUTTON_GRENADECURSOR : BUTTON_TARGET;
    case 12: return bHeld ? BUTTON_THIRDASSET : BUTTON_SWITCH;
    case 13: return BUTTON_GPS;
    case 14: return BUTTON_REPORT;
    default: return -1;
    }
    // The action button, by the cursor that is up
    if (CGrenadeCursor::Get()._bActive) {
        const CGrenadeCursor &cursor = CGrenadeCursor::Get();
        _GrenadeDestination = cursor._kLastTarget;
        if (cursor._GrenadeType == GRENADE_SMOKE)
            return BUTTON_GRENADE_SMOKE_TOSS;
        return cursor._GrenadeType == GRENADE_FRAG ? static_cast<int>(BUTTON_GRENADE_FRAG_TOSS) : -1;
    }
    if (CTargetCursor::Get()._bActive && CTargetCursor::Get()._TargetCursorType == HUD_TARGET_M4203) {
        CTargetCursor::Get().GetTargetPos(_GrenadeDestination);
        return BUTTON_M4203FIRE;
    }
    const CMovementCursor &movement = MovementCursor();
    const bool bMoving = movement._State != CMovementCursor::INACTIVE_ACTST;
    if (bMoving && movement._Mode == CMovementCursor::MODE_TARGET)
        return BUTTON_AIRSTRIKE;
    if (CTargetCursor::Get()._bActive)
        return bHeld ? BUTTON_SUPPRESS : BUTTON_FIRESECTOR;
    if (bMoving)
        return bHeld ? BUTTON_BOUND : BUTTON_MOVEORDER;
    return BUTTON_ACTION;
}

int CScriptManager::GetAnalogIndex(int id) {
    switch (id) {
    case 1: return CGrenadeCursor::Get()._bActive || CTargetCursor::Get()._bActive ? ANALOG_TARGETING : ANALOG_MOVEMENT;
    case 2: return ANALOG_CAMERA;
    case 3: return TRIGGER_PRIMARY;
    case 4: return TRIGGER_SECONDARY;
    default: return -1;
    }
}

bool CScriptManager::GetDigitalIsLocked(int id, int hudEvent) {
    if (!_bLockAbilityEnabled)
        return false;
    const int index = GetDigitalIndex(id, hudEvent);
    if (index == -1)
        return false;
    const bool bLocked = _bUILock[index];
    if (bLocked)
        CSoundEngine::_pInstance->InternalPlayControlled(CSoundEngine::_pInstance->_p2DSoundSource, UI_CANCEL_SOUND);
    player_view::Press(bLocked ? BUTTON_FAIL : index, bLocked ? index : BUTTON_NONE, BUTTON_NONE);
    return bLocked;
}

bool CScriptManager::GetAnalogIsLocked(int id, bool bStickPressed) {
    if (!_bLockAbilityEnabled)
        return false;
    const int index = GetAnalogIndex(id);
    if (index == -1)
        return false;
    if (!_bUILock[index] && bStickPressed &&
            (index == ANALOG_MOVEMENT || index == ANALOG_TARGETING || index == ANALOG_CAMERA))
        player_view::Press(BUTTON_NONE, BUTTON_NONE, index);
    return _bUILock[index];
}

void CScriptManager::LockInput(CScriptManager::TUIActionID id, bool bLock) {
    _bLockAbilityEnabled = true;
    _bUILock[id] = bLock;
    if (!bLock && id == ANALOG_MOVEMENT)
        local_players::ForEach([] { CHUDCmd::Get()._Flags &= ~0x4000u; });
}

bool CScriptManager::IsLocked(CScriptManager::TUIActionID id) {
    return _bUILock[id];
}

void CScriptManager::LockAll(bool bLock) {
    _bLockAbilityEnabled = bLock;
    for (bool &lock : _bUILock)
        lock = bLock;
}

bool CScriptManager::IsGameOver() {
    return _bGameOver;  // inlined
}

bool CScriptManager::IsGameSuccess() {
    return _bGameSuccess;  // inlined
}

void CScriptManager::SetGameSuccess() {
    _bGameSuccess = true;  // inlined
}

CLocator *CScriptManager::GetLocator(unsigned int name) {
    return GetLocator(CRC(static_cast<int>(name)));  // inlined
}

CTriggerParser *CScriptManager::GetScriptTrigger(unsigned int name) {
    return GetScriptTrigger(CRC(static_cast<int>(name)));  // inlined
}

CPath *CScriptManager::GetPath(unsigned int name) {
    return GetPath(CRC(static_cast<int>(name)));  // inlined
}

void CScriptManager::SetIHateWaiting(int value) {
    _IHateWaiting = value;  // inlined
}

bool CScriptManager::IHateWaitingPeek() {
    return _IHateWaiting > 0;  // inlined
}

void CScriptManager::Render(ZeroCamera *pCamera) {}

CScript *CScriptManager::GetScriptInstance(const char *, CAIActor *, ScriptID) {
    UNPORTED_RETURN("CScriptManager::GetScriptInstance", CScript *);  // inlined
}

CExpression *CScriptManager::GetLastExpression() const {
    return _pLastExpression;  // inlined
}

void CScriptManager::SetLastExpression(CExpression *value) {
    _pLastExpression = value;  // inlined
}

CScriptAction *CScriptManager::GetLastAction() const {
    return _pLastAction;  // inlined
}

void CScriptManager::SetLastAction(CScriptAction *value) {
    _pLastAction = value;  // inlined
}

CRC CScriptManager::AttachCreator(CExpression *(*pCreator)(CBitStream *), CRC crcExpression) {
    _kExpressionCreators.Insert(pCreator, crcExpression);
    return crcExpression;  // inlined
}

void CScriptManager::AttachCallback(CScriptCallback *pCallback, CRC crcCallback) {
    _kCallbacks.Insert(pCallback, crcCallback);  // inlined
}

void CScriptManager::AttachMsgExpression(CMsgExpression *p) {
    _kMsgExpressions.Append(p);  // inlined
}

void CScriptManager::AttachAction(CScriptAction *pAction) {
    _kActions.Append(pAction);  // inlined
    if (!_bRowsKnown)
        return;
    pAction->_nRow = static_cast<int>(_ActionRows.size());
    _ActionRows.push_back({pAction, _kActions.last});
}

ZeroList<CCore *> &CScriptManager::GetDeadPeopleList() {
    return _DeadPeople;  // inlined
}

bool CScriptManager::GetMovementIsValid(ZeroVector3 &, ZeroVector3 &, int) {
    UNPORTED_RETURN("CScriptManager::GetMovementIsValid", bool);  // inlined
}

CScriptManager::TUIActionID CScriptManager::GetLastButtonPressed() {
    return _CatchButton;  // inlined
}

void CScriptManager::ResetLastButtonPressed() {
    _CatchButton = BUTTON_NONE;  // inlined
}

CScriptManager::TUIActionID CScriptManager::GetLastAnalogPressed() {
    return _CatchAnalog;  // inlined
}

void CScriptManager::ResetLastAnalogPressed() {
    _CatchAnalog = BUTTON_NONE;  // inlined
}

void CScriptManager::SetCheatFlag(bool value) {
    _bCheatFlag = value;  // inlined
}

bool CScriptManager::GetCheatFlag() {
    return _bCheatFlag;  // inlined
}

CScriptManager::TUIActionID CScriptManager::GetLastButtonAttempted() {
    return _CatchButtonAttempt;  // inlined
}

void CScriptManager::ResetLastButtonAttempted() {
    _CatchButtonAttempt = BUTTON_NONE;  // inlined
}

bool CScriptManager::MovementLockedFirst() {
    return _bMovementLockedFirst;  // inlined
}

void CScriptManager::SetMovementLockedFirst(bool value) {
    _bMovementLockedFirst = value;  // inlined
}

bool CScriptManager::NoExpressions() {
    return _bNoExpressions;  // inlined
}

void CScriptManager::SetNoExpressions(bool value) {
    _bNoExpressions = value;  // inlined
}

ZeroID CScriptManager::GetID() const {
    return _ID;
}

CExpression *(*CScriptManager::GetCreator(CRC crcExpression))(CBitStream *) {
    auto *node = _kExpressionCreators.Find(crcExpression);
    return node ? node->info : nullptr;
}

CScriptCallback *CScriptManager::GetCallback(CRC crcCallback) {
    auto *node = _kCallbacks.Find(crcCallback);
    return node ? node->info : nullptr;
}

void CScriptManager::DetachMsgExpression(CMsgExpression *p) {
    RemoveFrom(_kMsgExpressions, p);
}

void CScriptManager::RemoveExpression_Pending(CExpression *lpExpression) {
    if (lpExpression->PendingRemove())
        return;
    lpExpression->PendingRemove(true);
    _kExpressions_PendingRemove.Add(lpExpression);
}

}  // namespace fswth
