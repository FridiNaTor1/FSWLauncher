#include "fswth/cinematics/CIncidentalCinematic.h"

#include <cstdlib>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/cinematics/CCinemaElement.h"
#include "fswth/cinematics/CCinemaPlayElement.h"
#include "fswth/cinematics/CIdleCinematic.h"
#include "fswth/cinematics/COngoingDialog.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/trace.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/CCSVParser.h"

namespace fswth {

[[maybe_unused]] static CRC s__ftAlpha("ALPHA");
[[maybe_unused]] static CRC s__ftBravo("BRAVO");
[[maybe_unused]] static CRC s__ftCharlie("CHARLIE");

CIncidentalCinematic::CIncidentalCinematic(CIncidentalCinematicSetup *pSetup)
    : _pSetup(pSetup), _bFirstTry(false), _bSecondTry(false) {
    _Name = pSetup->_cinematicCRC;
    _LoadSaveType = INCIDENTAL_LOADSAVE;
}

CIncidentalCinematic::~CIncidentalCinematic() {
    delete _pSetup;
}

TCinDataType CIncidentalCinematic::GetDataType(CRC cType) {
    switch (cType.crc) {
    case 0xbab1e5a5: return ANIMATION;
    case 0xd12754bb: return DIALOG;
    case 0x25b661c7: return ENTER_EXIT_VEHICLE;
    case 0xf2bada95: return TEAM_ENTER_EXIT;
    case 0x54817d35: return FORMATION_MOVE;
    case 0x048ca298: return MOVE_TO_POINT;
    case 0x3bc54adb: return SET_TRIGGER;
    case 0x88a3cf4b: return SHAKE_CAMERA;
    case 0x9ae7a2d1: return SOUND_UNATTACHED;
    case 0xba168a33: return SOUND_ATTACHED;
    case 0xb876a384: return WAIT_FOR_TRIGGER;
    case 0xac1d6b65: return RADIO;
    case 0xd59451b2: return ANIMDIALOG;
    case 0x754cc01a: return LOOK_AT;
    case 0xebec1fce: return MOVE_TO_LOCATOR;
    case 0xafcd3f65: return SET_LOCATOR_OBJECT;
    case 0xb3a1571a: return ADD_ACTOR;
    case 0x28a8bdf8: return ANIMATE_FROM_LOCATOR;
    case 0x94e66450: return END_CINEMA_MODE;
    case 0x0011ff5c: return ONGOING_DIALOG;
    case 0xfd503837: return UNREQUIRED;
    case 0x315198ff: return ANIMATE_CAMERA;
    case 0x10a95b64: return FADE;
    case 0x9a49a1a4: return HIGH_LOD;
    case 0xc90c1fc7: return INVULNERABLE;
    case 0x1fdda155: return PHYSICAL;
    case 0xc414b06f: return DISABLEKILLCAM;
    default: return DIALOG;
    }
}

void CIncidentalCinematic::AddUpdatingElement(CCinemaPlayElement *pElem, bool bIgnoreConditional) {
    CIdleCinematic *idle = GetIdleCinematic();
    if (_bKilled && !(idle && idle->HasBookendEnd()))
        return;
    bool failed = !pElem->CheckProximity();
    if (!bIgnoreConditional && !pElem->CheckConditional())
        failed = true;
    if (failed || pElem->SkipParentOnFail()) {
        pElem->SetFailed(true);
        for (auto *node = pElem->GetChildren().GetFirst(); node; node = node->next)
            AddUpdatingElement(static_cast<CCinemaPlayElement *>(node->info), false);
    } else {
        _UpdatingElementList.Append(pElem);
    }
}

bool CIncidentalCinematic::TriggerEvent(CRC cEvent) {
    for (auto *node = _TimeLine.GetTimeLine().GetFirst(); node; node = node->next) {
        if (node->info->GetName() == cEvent) {
            AddUpdatingElement(static_cast<CCinemaPlayElement *>(node->info), true);
            return true;
        }
    }
    return false;
}

void CIncidentalCinematic::Kill() {
    trace::Call("CIncidentalCinematic::Kill", "this->_Name", _Name);
    _bKilled = true;
}

TIdlePosture CIncidentalCinematic::GetEndAnimation(CHuman *pHuman) {
    if (!pHuman)
        return CIV_IDLE_CWR;
    const TIdlePosture idle = pHuman->_IdleReq;
    if (pHuman->GetCivilian())
        return idle;
    switch (idle) {
    case IDLE_KNL_SIGHT_SHIFT_L: case IDLE_KNL_SIGHT_SHIFT_R: case IDLE_KNL_SIGHT_OC: case IDLE_KNL_SIGHT_OC_L:
    case IDLE_KNL_SIGHT_OC_R: case IDLE_KNL_SIGHT_PIN: case IDLE_RECOVER:
        return IDLE_KNL_SIGHT;
    case IDLE_STD_SIGHT_SHIFT_L: case IDLE_STD_SIGHT_SHIFT_R: case IDLE_STD_SIGHT_OC: case IDLE_STD_SIGHT_OC_L:
    case IDLE_STD_SIGHT_OC_R: case IDLE_STD_SIGHT_PIN: case IDLE_STD_SIGHT_PIN_L: case IDLE_STD_SIGHT_PIN_R:
        return IDLE_STD_SIGHT;
    case IDLE_KNL_PASS_L: case IDLE_KNL_PASS_R: case IDLE_KNL_RADIO: case IDLE_KNL_RADIO_LISTEN: case IDLE_FIX_MID:
    case IDLE_KNL_MORTAR: case IDLE_DRAG: case IDLE_WND:
        return IDLE_KNL;
    case IDLE_STD_PASS_L: case IDLE_STD_PASS_R: case IDLE_STD_TAGGED: case IDLE_AID: case IDLE_STD_RADIO:
    case IDLE_STD_RADIO_LISTEN: case IDLE_STD_ATTN:
        return IDLE_STD;
    case IDLE_GNR_HUMVEE_OC: case IDLE_GNR_HUMVEE_ROT_L: case IDLE_GNR_HUMVEE_ROT_R:
        return IDLE_GNR_HUMVEE;
    default:
        return idle;
    }
}

void CIncidentalCinematic::Finish() {
    trace::Call("CIncidentalCinematic::Finish", "this->_Name", _Name);
    if (!_pSetup->_LateKill) {
        bool waiting = false;
        ZeroList<CCore *> done, cores;
        for (auto *actor = _ActorList.GetFirst(); actor; actor = actor->next) {
            cores.RemoveAll();
            GetCoreOrTeam(actor->info, cores);
            for (auto *node = cores.GetFirst(); node; node = node->next) {
                CCore *core = node->info;
                if (done.Find(core))
                    continue;
                done.Append(core);
                CAISoldier *soldier = core->GetAISoldier();
                CHuman *human = soldier ? soldier->_pSoldier : nullptr;
                if (!human)
                    continue;
                const TIdlePosture idle = GetEndAnimation(human);
                if (idle != human->_IdleReq)
                    human->SetIdlePosture(idle);
                human->_bForceLOD = false;
                if (human->_DmgState >= 2)
                    continue;
                if (human->_pAnim && human->_pAnim->_Mode == CHuman::MODE_CIN_IDLE) {
                    human->QueueCinAnimation(CRC("IDLE_STD"), GetCustomAnimSet(human), nullptr, 1.0f, false);
                    waiting = true;
                } else if (human->IsPlayingTrigger()) {
                    waiting = true;
                } else if (human->_IdleReq >= IDLE_KNL_RADIO && human->_IdleReq <= IDLE_STD_RADIO_LISTEN) {
                    human->ExitRadioPosture();
                    waiting = true;
                } else {
                    if (!_pSetup->_bAllowBoredom && !soldier->_bInCinematicSpace) {
                        soldier->_bAllowBoredom = true;
                        soldier->_bAllowBaseVO = true;
                        soldier->_bAllowAtEaseChange = true;
                    }
                    if (!actor->info._bDialogOnly)
                        soldier->_bSelfPreservationLockout = actor->info._bSelfPreservationWasLockedOut;
                }
            }
        }
        // Everybody has to be back in a normal posture first: Update calls this again at the next step.
        if (waiting)
            return;
    }
    for (auto *node = _ActorsWithControllersChangedList.GetFirst(); node; node = node->next)
        if (CHumanScript *script = node->info->GetHumanScript())
            script->SetController(CEntityScript::CEntityScript::CONTROLLER_COMPUTER);
    _ActorsWithControllersChangedList.RemoveAll();
    if (_pSetup->_bCinematicMode)
        CCinematicManager::Get().SetCineractiveMode(false);
    if (_pSetup->_bRestrictOrders) {
        ZeroList<CCore *> actors;
        GetActorListCores(actors);
        if (!actors.GetCount())
            actors.Append(_pSetup->_pRoot);
        CCinematicManager::Get().RestrictOrders(actors, false);
    }
    _bIsDone = true;
}

void CIncidentalCinematic::KillWithPriority() {
    auto &manager = CCinematicManager::Get();
    for (const auto *queue : {&manager._NowPlayingCinematics, &manager._QueuedCinematics}) {
        for (auto *node = queue->GetFirst(); node; node = node->next) {
            CIncidentalCinematic *other = node->info->GetIncidental();
            if (!other || other == this || !(_pSetup->_bPriority || other->_pSetup->_bLowPriority))
                continue;
            ZeroList<CCore *> theirs, ours;
            other->GetActorListCores(theirs);
            GetActorListCores(ours);
            for (auto *core = theirs.GetFirst(); core; core = core->next)
                if (core->info->_pActor && ours.Find(core->info))
                    other->Kill();
        }
    }
}

ZeroList<CCore *> &CIncidentalCinematic::GetCoreOrTeam(CCinemaCRCParam cParam, ZeroList<CCore *> &outList) {
    if (CAITeam *team = FindTeam(cParam._cParam, true)) {
        for (auto *node = team->_Soldiers.GetFirst(); node; node = node->next) {
            CAISoldier *soldier = node->info->GetAISoldier();
            if (soldier && soldier->_pCore && !outList.Find(soldier->_pCore))
                outList.Append(soldier->_pCore);
        }
    } else if (CCore *core = FindCore(cParam, true)) {
        if (!outList.Find(core))
            outList.Append(core);
    }
    return outList;
}

ZeroList<CCore *> &CIncidentalCinematic::GetActorListCores(ZeroList<CCore *> &outList) {
    for (auto *node = _ActorList.GetFirst(); node; node = node->next)
        GetCoreOrTeam(node->info, outList);
    return outList;
}

bool CIncidentalCinematic::AreActorsIdle() {
    if (!(_pSetup->_fWaitForIdle >= 0.0f))
        return true;
    ZeroList<CCore *> cores;
    GetActorListCores(cores);
    for (auto *node = cores.GetFirst(); node; node = node->next) {
        const CAISoldier *soldier = node->info->GetAISoldier();
        if (soldier && soldier->_IdleTime < _pSetup->_fWaitForIdle)
            return false;
    }
    return true;
}

bool CIncidentalCinematic::AreActorsBusy() {
    for (auto *node = CCinematicManager::Get()._NowPlayingCinematics.GetFirst(); node; node = node->next) {
        CIncidentalCinematic *playing = node->info->GetIncidental();
        if (!playing || playing->_pSetup->_bLowPriority)
            continue;
        ZeroList<CCore *> theirs, ours;
        playing->GetActorListCores(theirs);
        GetActorListCores(ours);
        for (auto *core = theirs.GetFirst(); core; core = core->next)
            if (core->info->_pActor && ours.Find(core->info))
                return true;
    }
    return false;
}

bool CIncidentalCinematic::AreActorsThreatened() {
    // The original asks everybody in the mission, not only the actors.
    ZeroList<CCore *> humans;
    CAIManager::Get().GetHumanTargetList(humans);
    for (auto *node = humans.GetFirst(); node; node = node->next) {
        CAISoldier *soldier = node->info->GetAISoldier();
        if (soldier && soldier->_ThreatTracker.ChooseThreat())
            return true;
    }
    return false;
}

void CIncidentalCinematic::InterruptVO() {
    // Everybody again, as in AreActorsThreatened
    ZeroList<CCore *> humans;
    CAIManager::Get().GetHumanTargetList(humans);
    for (auto *node = humans.GetFirst(); node; node = node->next) {
        CAISoldier *soldier = node->info->GetAISoldier();
        if (soldier && soldier->_Orator._pController) {
            soldier->_Orator._pController->Stop(true);
            soldier->_Orator._pController->Release();
            soldier->_Orator._pController = nullptr;
        }
    }
}

CAITeam *CIncidentalCinematic::FindTeam(CRC cTeam, bool bSilent) {
    CFactionManager &factions = CFactionManager::Get();
    const CFaction *faction = factions.GetFaction(factions._crcSinglePlayerFaction);
    if (!faction)
        faction = factions.GetFaction(CRC("FirstFaction"));
    if (!faction)
        return nullptr;
    CGroup *group = nullptr;
    if (cTeam == s__ftAlpha)
        group = CGroupManager::Get().GetGroup(faction->_alphaGroup);
    else if (cTeam == s__ftBravo)
        group = CGroupManager::Get().GetGroup(faction->_bravoGroup);
    else if (cTeam == s__ftCharlie)
        group = CGroupManager::Get().GetGroup(faction->_charlieGroup);
    return group ? group->GetTeam() : nullptr;
}

CCore *CIncidentalCinematic::FindCore(CCinemaCRCParam Actor, bool bSilent) {
    if (!Actor._bIsWildcard)
        return CAIManager::Get().FindHumanTarget(Actor._cParam, 80);
    CCore *root = _pSetup->_pRoot;
    CAITeam *team = nullptr;
    const bool isRoot = Actor._cParam == CRC("Root");
    if (isRoot || CAIVOSubscriber::IsBuddyTeamWildcard(
            static_cast<CAIVOSubscriber::TWildcard>(Actor._cParam.crc)))
        if (CAISoldier *soldier = root->GetAISoldier())
            team = soldier->GetTeam();
    if (!team)
        team = root->GetLastRootTeam();
    if (isRoot)
        return root;
    MVOMacroEvent macro;
    macro._TeamHandle = CAIManager::Get()._teamHandleManager.FindAITeamHandle(team);
    macro._pSoldier = root;
    ZeroList<CCore *> soldiers;
    CAIVOSubscriber::BuildWildcardSoldierList(macro, static_cast<CAIVOSubscriber::TWildcard>(Actor._cParam.crc),
            soldiers, true);
    return soldiers.GetCount() && soldiers.GetFirst()->info->GetAISoldier() ? soldiers.GetFirst()->info : nullptr;
}

void CIncidentalCinematic::LoadActors() {
    const OngoingDescriptor *ongoing = CCinematicManager::Get().GetOngoing(_Name);
    if (!ongoing)
        return;
    if (CDialogEvent *event = GetDialogEvent())
        event->Setup(ongoing->state, ongoing->time, ongoing->delay);
    const auto *names = reinterpret_cast<const CRC *>(ongoing + 1);
    for (int i = 0; i < ongoing->required + ongoing->unrequired; i++) {
        // a role first, then a soldier's own name
        CCinemaCRCParam actor(names[i], CRC(), true, 0.0f);
        if (!FindCore(actor, true)) {
            actor._bIsWildcard = false;
            if (!FindCore(actor, true))
                continue;
        }
        _ActorList.Append(actor);
        if (i >= ongoing->required)
            if (CDialogEvent *event = GetDialogEvent())
                event->_UnrequiredActorList.Append(actor);
    }
}

bool CIncidentalCinematic::Load() {
    trace::Call("CIncidentalCinematic::Load", "this->_Name", _Name);
    _ActorList.RemoveAll();
    if (CDialogEvent *event = GetDialogEvent())
        event->_UnrequiredActorList.RemoveAll();
    const char *csv = _pCinData->GetCSV();
    auto *copy = new char[str::Len(csv) + 1];
    str::Copy(copy, csv, str::Len(csv) + 1);
    CCSVParser parser;
    parser.InitFromBuffer(copy);
    ZeroTree<CCinemaElement *, CRC> tree;
    for (int row = 0; !parser.IsEmptyRow(row); row++) {
        enum { NAME, TYPE, ACTOR, ACTION, PARAM1, PARAM2, ATTACH_START, ATTACH_END, DELAY, PROXIMITY = 10, CONDITION };
        const CRC name(parser.GetAt(row, NAME));
        ZeroStrT<64> actorName, action, param1, param2, start, end;
        actorName.Set(parser.GetAt(row, ACTOR));
        action.Set(parser.GetAt(row, ACTION));
        param1.Set(parser.GetAt(row, PARAM1));
        param2.Set(parser.GetAt(row, PARAM2));
        start.Set(parser.GetAt(row, ATTACH_START));
        end.Set(parser.GetAt(row, ATTACH_END));
        const int condition = std::atoi(parser.GetAt(row, CONDITION));
        float delay = 0.0f, proximity = 0.0f;
        parser.GetFloatAt(row, DELAY, delay);
        parser.GetFloatAt(row, PROXIMITY, proximity);
        TParentType parentType = ROOT_NODE;
        ZeroList<CCinemaParentCRC> parents;
        if (start.GetLength()) {
            CCinemaElement::ParseParentName(start, parents);
            parentType = NEW_BRANCH_START;
        } else if (end.GetLength()) {
            CCinemaElement::ParseParentName(end, parents);
            parentType = parents.GetCount() < 1 ? NEW_BRANCH_END : MULTI_PARENT;
        }
        const TCinDataType type = GetDataType(CRC(parser.GetAt(row, TYPE)));
        char *cue = nullptr;
        if (type == ANIMDIALOG || type == RADIO || type == DIALOG) {
            cue = new char[action.GetLength() + 1];
            str::Copy(cue, action.GetString(), action.GetLength() + 1);
        }
        CCinemaCRCParam actor = CCinemaElement::ParseParam(actorName);
        const CCinemaCRCParam actionParam = CCinemaElement::ParseParam(action);
        const CCinemaCRCParam extra1 = CCinemaElement::ParseParam(param1);
        const CCinemaCRCParam extra2 = CCinemaElement::ParseParam(param2);
        if (type == ONGOING_DIALOG) {
            if (CDialogEvent *event = GetDialogEvent())
                event->Setup(actor._cParam, actionParam._fNum, extra1._fNum);
            continue;
        }
        if (type == UNREQUIRED) {
            if (CDialogEvent *event = GetDialogEvent())
                event->_UnrequiredActorList.Append(actor);
            continue;
        }
        auto *setup = new CCinemaElementSetup(parentType, parents, name, type, delay, actor, actionParam, extra1,
                extra2,
                proximity, condition, cue);
        auto *element = new CCinemaPlayElement(setup, this);
        const bool root = !setup->_cParentNames.GetCount();
        const bool unknown = tree.Insert(element, name) != nullptr;
        if (root)
            _TimeLine.GetTimeLine().Append(element);
        if (element->DoesntControlAnyone() && !element->IsMove() && !element->IsAnimation()) {
            actor._bDialogOnly = true;
        } else {
            actor._bDialogOnly = false;
            _ActorList.Remove(actor);
        }
        if (!_ActorList.Find(actor))
            _ActorList.Append(actor);
        // A second element of the same name with a parent is never connected; the original loses its memory.
        if (!unknown && !root)
            delete element;
    }
    // Elements whose parent does not exist are never played. Seven dialogs name a line as its own parent; the original
    // does not play those either and loses their memory.
    ZeroList<CCinemaElement *> lost;
    for (auto *node = tree.Minimum(); node;) {
        auto *next = node->Next();
        CCinemaElement *element = node->info;
        if (!element->ConnectFromTree(tree)) {
            tree.Remove(node);
            lost.Append(element);
        } else if (element->GetParent() == element) {
            element->GetChildren().Remove(element);
            lost.Append(element);
        }
        node = next;
    }
    lost.DeleteAll();
    _bFirstTry = true;
    _bSecondTry = false;
    _bLoaded = true;
    return true;
}

bool CIncidentalCinematic::FirstUpdate() {
    _bFirstTry = false;
    for (auto *node = _TimeLine.GetTimeLine().GetFirst(); node; node = node->next) {
        CCinemaElement *element = node->info;
        // A condition that asks a trigger is only true one update after the trigger was made
        if (!_bSecondTry && !_pCinData->IsConditionConst(element->GetCondition())) {
            _bSecondTry = true;
            _UpdatingElementList.RemoveAll();
            return false;
        }
        AddUpdatingElement(static_cast<CCinemaPlayElement *>(element), false);
    }
    ZeroList<CCore *> done;
    for (auto *actor = _ActorList.GetFirst(); actor; actor = actor->next) {
        ZeroList<CCore *> cores;
        GetCoreOrTeam(actor->info, cores);
        for (auto *node = cores.GetFirst(); node; node = node->next) {
            CCore *core = node->info;
            if (done.Find(core))
                continue;
            done.Append(core);
            CAISoldier *soldier = core->GetAISoldier();
            if (soldier && !_pSetup->_bAllowBoredom) {
                soldier->_bAllowBoredom = false;
                soldier->_bAllowBaseVO = false;
                soldier->_bAllowAtEaseChange = false;
            }
            if (actor->info._bDialogOnly)
                continue;
            if (soldier) {
                actor->info._bSelfPreservationWasLockedOut = soldier->_bSelfPreservationLockout;
                soldier->_bSelfPreservationLockout = true;
            }
            CHumanScript *script = core->GetHumanScript();
            if (script && !core->IsSpawningOrDespawning()
                    && script->_eController == CEntityScript::CONTROLLER_COMPUTER) {
                script->SetController(CEntityScript::CONTROLLER_SCRIPT);
                _ActorsWithControllersChangedList.Append(core);
            }
        }
    }
    _bSecondTry = false;
    return true;
}

void CIncidentalCinematic::Update(float dt) {
    if ((_bFirstTry || _bSecondTry) && !FirstUpdate())
        return;
    CCinemaPlayElement *remove = nullptr;
    const auto removePending = [&] {
        if (remove) {
            RemoveUpdatingElement(remove);
            remove->Finish();
            remove = nullptr;
        }
    };
    for (auto *node = _UpdatingElementList.GetFirst(); node; node = node->next) {
        CCinemaPlayElement *element = node->info;
        removePending();
        CIdleCinematic *idle = GetIdleCinematic();
        const bool goesOn = !_bKilled || (idle && idle->HasBookendEnd())
                || ((element->IsAnimation() || element->IsLipSynching()) && element->IsStarted());
        if (goesOn && element->Update(dt))
            continue;
        remove = element;
        if (element->IsStarted() && !element->IsFailed())
            _bPlayedAnything = true;
    }
    removePending();
    if (_UpdatingElementList.GetCount() == 0) {
        if (_bKilled && _pSetup->_bInterruptVO)
            InterruptVO();
        Finish();
    }
}

void CIncidentalCinematic::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCinematic::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE: TypeSave(pStream); break;
    case LSP_TYPE_LOAD: TypeLoad(pStream); break;
    case LSP_SAVE: SavePtrs(pStream); break;
    case LSP_LOAD: LoadPtrs(pStream); break;
    default: break;
    }
}

void CIncidentalCinematic::SavePtrs(CBitStream *pStream) {
    CLoadSave::SavePtr(pStream, _pSetup->_pRoot);
    _TimeLine.LoadSaveElements(pStream, LSP_SAVE);
    pStream->WriteBits(_ActorsWithControllersChangedList.GetCount() & 0xff, 8);
    for (auto *node = _ActorsWithControllersChangedList.GetFirst(); node; node = node->next)
        CLoadSave::SavePtr(pStream, node->info);
    pStream->WriteBits(_UpdatingElementList.GetCount() & 0xff, 8);
    for (auto *node = _UpdatingElementList.GetFirst(); node; node = node->next)
        pStream->WriteCRC(node->info->GetName());
    pStream->WriteBit(_bFirstTry);
    pStream->WriteBit(_bSecondTry);
}

void CIncidentalCinematic::LoadPtrs(CBitStream *pStream) {
    _pSetup->_pRoot = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
    if (IsLoaded())
        Load();
    if (GetDialogEvent())
        LoadActors();
    _TimeLine.LoadSaveElements(pStream, LSP_LOAD);
    _ActorsWithControllersChangedList.RemoveAll();
    for (int count = pStream->ReadBits(8); count > 0; count--)
        _ActorsWithControllersChangedList.Append(static_cast<CCore *>(CLoadSave::LoadPtr(pStream)));
    _UpdatingElementList.RemoveAll();
    for (int count = pStream->ReadBits(8); count > 0; count--)
        _UpdatingElementList.Append(static_cast<CCinemaPlayElement *>(_TimeLine.FindElement(pStream->ReadCRC())));
    _bFirstTry = pStream->ReadBit();
    _bSecondTry = pStream->ReadBit();
}

void CIncidentalCinematic::TypeSave(CBitStream *pStream) {
    pStream->WriteCRC(_pSetup->_cinematicCRC);
    pStream->WriteBit(_pSetup->_bCinematicMode);
    pStream->WriteBit(_pSetup->_bChapterSpecific);
    pStream->WriteBit(_pSetup->_bWaitForPlayerOnTeam);
    pStream->WriteBit(_pSetup->_bWaitForPlayerOnRoot);
    pStream->WriteBit(_pSetup->_bForceCameraToRoot);
    pStream->WriteBit(_pSetup->_bRestrictOrders);
    pStream->WriteBit(_pSetup->_bInterruptOnOrder);
    pStream->WriteBit(_pSetup->_bPriority);
    pStream->WriteBit(_pSetup->_bLowPriority);
    pStream->WriteBit(_pSetup->_bInterruptVO);
    pStream->WriteBit(_pSetup->_bNoThreatTrigger);
    pStream->WriteBit(_pSetup->_bAllowBoredom);
    pStream->WriteF32(_pSetup->_fWaitForIdle);
}

void CIncidentalCinematic::TypeLoad(CBitStream *pStream) {
    _pSetup->_cinematicCRC = pStream->ReadCRC();
    _pSetup->_bCinematicMode = pStream->ReadBit();
    _pSetup->_bChapterSpecific = pStream->ReadBit();
    _pSetup->_bWaitForPlayerOnTeam = pStream->ReadBit();
    _pSetup->_bWaitForPlayerOnRoot = pStream->ReadBit();
    _pSetup->_bForceCameraToRoot = pStream->ReadBit();
    _pSetup->_bRestrictOrders = pStream->ReadBit();
    _pSetup->_bInterruptOnOrder = pStream->ReadBit();
    _pSetup->_bPriority = pStream->ReadBit();
    _pSetup->_bLowPriority = pStream->ReadBit();
    _pSetup->_bInterruptVO = pStream->ReadBit();
    _pSetup->_bNoThreatTrigger = pStream->ReadBit();
    _pSetup->_bAllowBoredom = pStream->ReadBit();
    _pSetup->_fWaitForIdle = pStream->ReadF32();
}

bool CIncidentalCinematic::UsesCamera() {
    return false;
}

CIncidentalCinematic *CIncidentalCinematic::GetIncidental() {
    return this;
}

void CIncidentalCinematic::RemoveUpdatingElement(CCinemaPlayElement *pElem) {
    _UpdatingElementList.Remove(pElem);  // inlined
}

ZeroList<CCinemaCRCParam> &CIncidentalCinematic::GetActorList() {
    return _ActorList;  // inlined
}

}  // namespace fswth
