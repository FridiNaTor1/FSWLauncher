#include "fswth/cinematics/COngoingDialog.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

int COngoingDialog::_MaxID;

namespace {

// Everybody has to be within ten metres of the others (the original compares squared distances)
constexpr float kRangeSquared = 100.0f;

float FeetDistanceSquared(CAISoldier *a, CAISoldier *b) {
    const ZeroVector3 from = a->GetFeetPos(), to = b->GetFeetPos();
    return (from.x - to.x) * (from.x - to.x) + (from.y - to.y) * (from.y - to.y) + (from.z - to.z) * (from.z - to.z);
}

// The soldier who can still take part in a conversation
CAISoldier *Speaker(CCore *pCore) {
    CAISoldier *soldier = pCore->GetAISoldier();
    return soldier && !soldier->IsOut() ? soldier : nullptr;
}

CDialogEvent *Dialog(CCinematic *pCinematic) {
    return pCinematic ? pCinematic->GetDialogEvent() : nullptr;
}

bool IsPlayingOrQueued(int uniqueID) {
    return CCinematicManager::Get().FindPlayingOrQueuedCinematic(uniqueID, nullptr) != nullptr;
}

}  // namespace

CDialogEvent::CDialogEvent(CIncidentalCinematicSetup *pSetup)
    : CIncidentalCinematic(pSetup), _Delay(-1.0f), _State(CAIOrator::TVO_IDLE), _fStateTime(-1.0f) {
    _LoadSaveType = DIALOGEVENT_LOADSAVE;
    LoadActors();
}

bool CDialogEvent::InRange(bool bUseCamera) {
    ZeroList<CCore *> cores;
    GetActorListCores(cores);
    RemoveUnreqActors(cores);
    if (bUseCamera) {
        CCore *viewed = CHUDCmd::Get()._pViewedCore;
        CAISoldier *listener = viewed ? viewed->GetAISoldier() : nullptr;
        if (!listener)
            return false;
        for (auto *node = cores.GetFirst(); node; node = node->next) {
            CAISoldier *soldier = Speaker(node->info);
            if (!soldier)
                return false;
            if (node->info != viewed && FeetDistanceSquared(listener, soldier) > kRangeSquared)
                return false;
        }
        return true;
    }
    for (auto *node = cores.GetFirst(); node; node = node->next) {
        CAISoldier *soldier = Speaker(node->info);
        if (!soldier)
            return false;
        for (auto *other = cores.GetFirst(); other; other = other->next) {
            if (other->info == node->info)
                continue;
            CAISoldier *partner = Speaker(other->info);
            if (!partner || FeetDistanceSquared(soldier, partner) > kRangeSquared)
                return false;
        }
    }
    return true;
}

bool CDialogEvent::InState(float fMinStateTime) {
    ZeroList<CCore *> cores;
    GetActorListCores(cores);
    RemoveUnreqActors(cores);
    for (auto *node = cores.GetFirst(); node; node = node->next) {
        CAISoldier *soldier = Speaker(node->info);
        if (!soldier || soldier->_Orator._VOState != _State || soldier->_Orator._TimeInVOState < _fStateTime ||
                soldier->_Orator._TimeInVOState < fMinStateTime)
            return false;
    }
    return true;
}

// InRange(true) && InState(fMinStateTime) for the listener that is viewed. Both make a list of all who take part first; most
// events are asked again and again and fail with the first one, so this one looks up nobody further than that
bool CDialogEvent::CanBeSaid(CCore *pViewed, float fMinStateTime) {
    CAISoldier *listener = pViewed ? pViewed->GetAISoldier() : nullptr;
    if (!listener)
        return false;
    const auto Fails = [&](CCore *pCore) {
        CAISoldier *soldier = Speaker(pCore);
        if (soldier && soldier->_Orator._VOState == _State && !(soldier->_Orator._TimeInVOState < _fStateTime) &&
                !(soldier->_Orator._TimeInVOState < fMinStateTime) &&
                (pCore == pViewed || !(FeetDistanceSquared(listener, soldier) > kRangeSquared)))
            return false;
        for (auto *node = _UnrequiredActorList.GetFirst(); node; node = node->next)
            if (FindCore(node->info, false) == pCore)
                return false;
        return true;
    };
    for (auto *node = _ActorList.GetFirst(); node; node = node->next) {
        if (CAITeam *team = FindTeam(node->info._cParam, true)) {
            for (auto *member = team->_Soldiers.GetFirst(); member; member = member->next)
                if (CAISoldier *soldier = member->info->GetAISoldier(); soldier && soldier->_pCore && Fails(soldier->_pCore))
                    return false;
        } else if (CCore *core = FindCore(node->info, true); core && Fails(core)) {
            return false;
        }
    }
    return true;
}

ZeroList<CCore *> &CDialogEvent::RemoveUnreqActors(ZeroList<CCore *> &coreList) {
    for (auto *node = _UnrequiredActorList.GetFirst(); node; node = node->next) {
        CCore *actor = FindCore(node->info, false);
        while (auto *core = coreList.Find(actor))
            coreList.Remove(core);
    }
    return coreList;
}

void CDialogEvent::Setup(CRC cState, float fStateTime, float fDelay) {
    _fStateTime = fStateTime;
    _Delay = fDelay;
    if (cState == CRC(0x65e86346))
        _State = CAIOrator::TVO_ACTIVE;
    else if (cState == CRC(0x793360cc))
        _State = CAIOrator::TVO_IDLE;
    else if (cState == CRC(0x83d46032))
        _State = CAIOrator::TVO_COMBAT;
}

CDialogEvent *CDialogEvent::GetDialogEvent() {
    return this;
}

void CDialogEvent::AddUnrequired(CCinemaCRCParam &actor) {
    _UnrequiredActorList.Append(actor);
}

void CDialogEvent::ClearUnrequired() {
    _UnrequiredActorList.RemoveAll();
}

float CDialogEvent::GetDelay(float fMinDelay) {
    return fMinDelay < _Delay ? _Delay : fMinDelay;
}

COngoingDialog::COngoingDialog(CRC cFireTeam, float fMinStateTime, float fMinDelay)
    : _cFireTeam(cFireTeam), _fMinStateTime(fMinStateTime), _fMinDelay(fMinDelay), _fTimeSinceLastPlay(0.0f),
      _fBackupTime(0.0f), _ID(_MaxID++), _PlayingCinematicID(-1) {}

COngoingDialog::~COngoingDialog() {
    _Dialog.DeleteAll();
}

void COngoingDialog::Update(float dt) {
    if (_Dialog.GetCount() == 0 || CCinematicManager::Get()._soldiersInCinematicSpace >= 1)
        return;
    if (_PlayingCinematicID != -1 && IsPlayingOrQueued(_PlayingCinematicID)) {
        // The silence before it counts again if it turns out that nothing could be said
        if (_fBackupTime == 0.0f)
            _fBackupTime = _fTimeSinceLastPlay;
        _fBackupTime += dt;
        _fTimeSinceLastPlay = 0.0f;
        return;
    }
    if (_fBackupTime != 0.0f) {
        if (!CCinematicManager::Get().DidCinematicPlayAnything(_PlayingCinematicID))
            _fTimeSinceLastPlay = _fBackupTime;
        _fBackupTime = 0.0f;
        _PlayingCinematicID = -1;
    }
    _fTimeSinceLastPlay += dt;
    const float fRandDelay = CRandomManager::Get()._cameraRand.GetRandFloat() * 4.0f + 1.0f;
    // Nothing is said so soon, nor to anybody of the other team. (The original asks last, when it has looked up all speakers of all
    // dialogs)
    if (_fTimeSinceLastPlay <= _fMinDelay)
        return;
    CCore *viewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *listener = viewed ? viewed->GetAISoldier() : nullptr;
    if (!listener || !listener->GetTeam() || listener->GetTeam()->GetRoot()->_Label != _cFireTeam)
        return;

    CDialogEvent *event = nullptr;
    for (auto *node = _Dialog.GetFirst(); node && !event; node = node->next) {
        if (node->info->CanBeSaid(viewed, _fMinStateTime))
            event = node->info;
    }
    if (!event || !event->InRange(false))
        return;
    float fTime = _fTimeSinceLastPlay;
    if (!event->InRange(true))
        fTime -= fRandDelay;
    if (fTime <= event->GetDelay(_fMinDelay) || event->_bNetMessageSent || CReplayManager::Get()._pPlaybackData)
        return;
    CNetCommands::Get().SendCinematic(event->_uniqueID);
    event->_bNetMessageSent = true;
}

void COngoingDialog::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE: TypeSave(pStream); break;
    case LSP_TYPE_LOAD: TypeLoad(pStream); break;
    case LSP_SAVE: SavePtrs(pStream); break;
    case LSP_LOAD: LoadPtrs(pStream); break;
    default: break;
    }
}

void COngoingDialog::TypeSave(CBitStream *pStream) {
    pStream->WriteBits(_ID & 0xffff, 16);
    pStream->WriteF32(_fTimeSinceLastPlay);
    pStream->WriteF32(_fBackupTime);
    pStream->WriteBits(static_cast<uint32_t>(_PlayingCinematicID), 32);
    pStream->WriteBits(_Dialog.GetCount() & 0xffff, 16);
    for (auto *node = _Dialog.GetFirst(); node; node = node->next) {
        CDialogEvent *event = node->info;
        if (IsPlayingOrQueued(event->_uniqueID)) {
            pStream->WriteBit(true);
            pStream->WriteBits(event->_uniqueID & 0xffff, 16);
        } else {
            pStream->WriteBit(false);
            pStream->WriteBit(event->_pCinData && event->_pCinData->_bDone);
            pStream->WriteBits(event->_LoadSaveType & 0xff, 8);
            event->LoadSave(pStream, LSP_TYPE_SAVE);
        }
    }
}

void COngoingDialog::TypeLoad(CBitStream *pStream) {
    _ID = static_cast<int>(pStream->ReadBits(16));
    _fTimeSinceLastPlay = pStream->ReadF32();
    _fBackupTime = pStream->ReadF32();
    _PlayingCinematicID = static_cast<int>(pStream->ReadBits(32));
    for (uint32_t count = pStream->ReadBits(16); count > 0; count--) {
        CDialogEvent *event;
        if (pStream->ReadBit()) {
            const int uniqueID = static_cast<int>(pStream->ReadBits(16));
            event = Dialog(CCinematicManager::Get().FindPlayingOrQueuedCinematic(uniqueID, nullptr));
        } else {
            const bool bFinishLoading = pStream->ReadBit();
            event = Dialog(CCinematicManager::Get().RecreateByType(pStream, bFinishLoading));
        }
        if (event)
            _Dialog.Append(event);
    }
}

void COngoingDialog::SavePtrs(CBitStream *pStream) {
    for (auto *node = _Dialog.GetFirst(); node; node = node->next) {
        if (!IsPlayingOrQueued(node->info->_uniqueID))
            node->info->LoadSave(pStream, LSP_SAVE);
    }
}

void COngoingDialog::LoadPtrs(CBitStream *pStream) {
    for (auto *node = _Dialog.GetFirst(); node; node = node->next) {
        if (!IsPlayingOrQueued(node->info->_uniqueID))
            node->info->LoadSave(pStream, LSP_LOAD);
    }
}

void COngoingDialog::AddEvent(CDialogEvent *pEvent) {
    _Dialog.Append(pEvent);
}

bool COngoingDialog::IsEmpty() {
    return _Dialog.GetCount() == 0;
}

int COngoingDialog::GetID() {
    return _ID;
}

CRC COngoingDialog::GetFireTeam() {
    return _cFireTeam;
}

float COngoingDialog::GetMinStateTime() {
    return _fMinStateTime;
}

float COngoingDialog::GetMinDelay() {
    return _fMinDelay;
}

void COngoingDialog::SetPlayingCinematic(int uniqueID) {
    _PlayingCinematicID = uniqueID;
}

int COngoingDialog::GetPlayingCinematicID() {
    return _PlayingCinematicID;
}

void COngoingDialog::SetMaxID(int value) {
    _MaxID = value;
}

int COngoingDialog::GetMaxID() {
    return _MaxID;
}

}  // namespace fswth
