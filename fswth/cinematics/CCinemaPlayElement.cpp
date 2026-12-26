#include "fswth/cinematics/CCinemaPlayElement.h"

#include <algorithm>
#include <cfloat>
#include <cstdio>
#include <cstring>

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAIOrator.h"
#include "fswth/ai/CAIResourceManager.h"
#include "fswth/ai/CAIScanner.h"
#include "fswth/ai/actions/CAIBuddyTeamDragAction.h"
#include "fswth/ai/actions/CAIBuddyTeamMoveAction.h"
#include "fswth/ai/actions/CAICivilianSelfPreservationAction.h"
#include "fswth/ai/actions/CAISoldierEndFireAction.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierLDMAction.h"
#include "fswth/ai/actions/CAISoldierPathAction.h"
#include "fswth/ai/actions/CAISoldierSelfPreservationAction.h"
#include "fswth/ai/actions/CAISoldierTakeCoverAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/cinematics/CCinemaElement.h"
#include "fswth/cinematics/CIdleCinematic.h"
#include "fswth/cinematics/CIncidentalCinematic.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/cinematics/eventcinematics/CVehicleEnterExitCinematic.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/gps/CHUDGPSManager.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/trace.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/props/CProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/soldiers/CSoldier.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CHumanCore.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// What a LOOK_AT element does
enum : unsigned int {
    LOOK_TRACK = 0x50f9a7a6, LOOK_POINT = 0x2e369ae7, LOOK_FACE = 0x31deee7a, LOOK_STOP = 0x605fda6f,
};

// The core's soldier while he can act
static CAISoldier *ActiveSoldier(CCore *core) {
    CAISoldier *soldier = core ? core->GetAISoldier() : nullptr;
    return soldier && !soldier->IsOut() ? soldier : nullptr;
}

static CAITeamHandle TeamHandle(CAITeam *team) {
    return team ? team->FindHandle() : CAITeamHandle();
}

static CAnimProp *FindAnimPropByName(CRC name) {
    for (auto *node = CPropManager::Get()._kAnimProps.Minimum(); node; node = node->Next()) {
        if (node->info->id == name) {
            node->info->Ask();
            return node->info;
        }
    }
    return nullptr;
}

// A cue's name has a '*' where the speaker's voice belongs
static void InsertVoice(ZeroStrT<64> &cue, const char *voice) {
    ZeroStrT<64> start, end;
    cue.GetToken(start, '*');
    cue.GetAfterToken(end, '*');
    start.Append(voice).Append(end.GetString());
    cue.Set(start.GetString());
}

static void LockSelfPreservation(CAITeamHandle &team, CCore *core, bool lock) {
    if (team)
        team.GetAITeam()->SetSelfPreservationLockoutDeep(lock);
    else if (CAISoldier *soldier = core ? core->GetAISoldier() : nullptr)
        soldier->_bSelfPreservationLockout = lock;
}

CCinemaPlayElement::CCinemaPlayElement(CCinemaElementSetup *pSetup, CIncidentalCinematic *pIncidental)
    : CCinemaElement(pSetup), _pCore(nullptr), _pTrigger(nullptr), _pChildCinematicList(nullptr), _fPlayTime(0.0f),
      _bSkippedAnim(false), _bStarted(false), _bDone(false), _bFailed(false), _bLateStart(false),
      _pIncidental(pIncidental) {}

CCinemaPlayElement::~CCinemaPlayElement() {
    if (_pChildCinematicList) {
        for (auto *node = _pChildCinematicList->GetFirst(); node; node = node->next)
            node->info->_bParentWaiting = false;
        delete _pChildCinematicList;  // the original leaks the list itself
    }
    if (_pTrigger && _pSetup->_DataType == WAIT_FOR_TRIGGER) {
        _pTrigger->RemActiveRef();
        _pTrigger->RemPassiveRef();
    }
}

void CCinemaPlayElement::Reset() {
    _bStarted = false;
    _bLateStart = false;
    _bFailed = false;
    _bDone = false;
    for (auto *node = _ChildrenList.GetFirst(); node; node = node->next)
        static_cast<CCinemaPlayElement *>(node->info)->Reset();
}

void CCinemaPlayElement::Finish() {
    if (!_bStarted || !_pCore)
        return;
    CAISoldier *soldier = _pCore->GetAISoldier();
    if (!soldier || DoesntControlAnyone() || _pIncidental->_pSetup->_LateKill != 0)
        return;
    if (--soldier->_bActingInCinematic < 0)
        soldier->_bActingInCinematic = 0;
}

bool CCinemaPlayElement::IsLipSynching() {
    const TCinDataType type = _pSetup->_DataType;
    if (type != DIALOG && type != RADIO && type != ANIMDIALOG)
        return false;
    CHuman *human = _pCore ? _pCore->GetHuman() : nullptr;
    return human && human->_AnimHead->IsTalking();
}

bool CCinemaPlayElement::DoesntControlAnyone() {
    switch (_pSetup->_DataType) {
    case DIALOG: case SET_TRIGGER: case SHAKE_CAMERA: case SOUND_UNATTACHED: case SOUND_ATTACHED: case WAIT_FOR_TRIGGER:
    case ADD_ACTOR: case END_CINEMA_MODE: case ANIMATE_CAMERA: case FADE: case HIGH_LOD: case INVULNERABLE:
    case PHYSICAL:
    case DISABLEKILLCAM:
        return true;
    case LOOK_AT: {
        const unsigned int action = _pSetup->_Action._cParam.crc;
        return action == LOOK_TRACK || action == LOOK_POINT || action == LOOK_STOP;
    }
    default:
        return false;
    }
}

bool CCinemaPlayElement::IsMove() {
    switch (_pSetup->_DataType) {
    case ENTER_EXIT_VEHICLE: case TEAM_ENTER_EXIT: case FORMATION_MOVE: case MOVE_TO_POINT: case MOVE_TO_LOCATOR:
        return true;
    case LOOK_AT:
        return _pSetup->_Action._cParam.crc == LOOK_FACE;
    default:
        return false;
    }
}

bool CCinemaPlayElement::IsAnimation() {
    switch (_pSetup->_DataType) {
    case ANIMATION: case ENTER_EXIT_VEHICLE: case TEAM_ENTER_EXIT: case ANIMDIALOG: case ANIMATE_FROM_LOCATOR:
        return true;
    case LOOK_AT:
        return _pSetup->_Action._cParam.crc == LOOK_FACE;
    default:
        return false;
    }
}

bool CCinemaPlayElement::GetTrueFalse(CRC cBool) {
    return cBool == CRC("true");
}

bool CCinemaPlayElement::ParseEnterExit(CRC cEnterExit, TMovePosture &tMove) {
    switch (cEnterExit.crc) {
    case 0x454c8d6d: tMove = MOVE_RUN; return true;
    case 0x43550970: tMove = MOVE_WLK; return true;
    case 0x59b0254c: tMove = MOVE_RSH; return true;
    case 0x37ec8c25: return false;
    default: return true;
    }
}

void CCinemaPlayElement::FindZeroObject(CCinemaCRCParam crcParam, ZeroObject **ppZeroObject) {
    CCore *core = _pIncidental->FindCore(crcParam, false);
    ZeroObject *object = core ? core->GetHuman() : nullptr;
    if (!object)
        object = CPropManager::Get().FindVehicle(crcParam._cParam);
    if (!object)
        object = CPropManager::Get().FindProp(crcParam._cParam);
    if (!object)
        object = CPropManager::Get().FindAnimProp(crcParam._cParam);
    if (!object)
        object = CSceneManager::Get().FindByCRC(crcParam._cParam, nullptr);
    if (crcParam._cChildObject.crc != 0 && object)
        object = object->Find(crcParam._cChildObject);
    *ppZeroObject = object;
}

TIdlePosture CCinemaPlayElement::PickRadioPosture() {
    CHuman *human = _pCore ? _pCore->GetHuman() : nullptr;
    if (!human)
        return IDLE_KNL_RADIO;
    switch (human->_IdleReq) {
    case IDLE_STD: case IDLE_STD_SIGHT: case IDLE_STD_SIGHT_SHIFT_L: case IDLE_STD_SIGHT_SHIFT_R:
    case IDLE_STD_SIGHT_OC:
    case IDLE_STD_SIGHT_OC_L: case IDLE_STD_SIGHT_OC_R: case IDLE_STD_SIGHT_PIN: case IDLE_STD_SIGHT_PIN_L:
    case IDLE_STD_SIGHT_PIN_R: case IDLE_KNL_CARRY: case IDLE_STD_CARRY: case IDLE_STD_TAGGED: case IDLE_GNR:
    case IDLE_GNR_HUMVEE: case IDLE_GNR_HUMVEE_OC: case IDLE_GNR_HUMVEE_ROT_L: case IDLE_GNR_HUMVEE_ROT_R:
    case IDLE_STD_RADIO: case IDLE_STD_RADIO_LISTEN: case IDLE_STD_ATTN: case IDLE_WND:
        return IDLE_STD_RADIO;
    default:
        return IDLE_KNL_RADIO;
    }
}

void CCinemaPlayElement::PlaySound(bool bAttached) {
    CSoundEngine &engine = CSoundEngine::Get();
    CSoundSource *source;
    if (bAttached) {
        source = engine.FindPassiveSource(SOUNDSOURCETYPE_3D);
        if (source) {
            engine.ActivateSource(source, SOUNDSOURCEPRIORITY_MEDIUM);
            source->AddRef();
        } else {
            source = engine.CreateEmptySource();
        }
        ZeroObject *object;
        FindZeroObject(_pSetup->_Actor, &object);
        if (object) {
            source->Attach(object);
        } else if (const CLocator *locator = CScriptManager::Get().GetLocator(_pSetup->_Actor._cParam)) {
            source->ChangeLocal().posit___ = ZeroVector4(locator->_position, 1.0f);
        }
    } else {
        source = engine.Get2DSource(SOUNDSOURCEPRIORITY_MEDIUM);
    }
    CSoundController *controller = source->PlayControlled(_pSetup->_Action._cParam);
    source->Release();
    if (controller)
        controller->Release();
}

bool CCinemaPlayElement::GetPositionAndFacingFromObject(CCinemaCRCParam crcParam, ZeroVector3 &kPosition,
        ZeroVector3 &kFacing,
        bool *bIsSoldier, ZeroObject **pReturnObj) {
    if (bIsSoldier)
        *bIsSoldier = false;
    if (const CLocator *locator = CScriptManager::Get().GetLocator(crcParam._cParam)) {
        kFacing = locator->_direction;
        kPosition = locator->_position;
        return true;
    }
    CCore *core = _pIncidental->FindCore(crcParam, false);
    if (!core) {
        ZeroObject *object = nullptr;
        FindZeroObject(crcParam, &object);
        if (!object)
            return false;
        kPosition = ZeroVector3(object->_LocalMtx.posit___);
        kFacing = ZeroVector3(object->_LocalMtx.front___);
        if (pReturnObj)
            *pReturnObj = object;
        return true;
    }
    if (bIsSoldier)
        *bIsSoldier = true;
    CHuman *human = core->GetHuman();
    if (human) {
        kFacing = ZeroVector3(human->_LocalMtx.front___);
        CAISoldier *soldier = core->GetAISoldier();
        CAISoldierPathAction *path = soldier->GetPathActionPtr();
        if (soldier->_bMoving && path)
            kPosition = path->_Path._Path.GetLast()->info._Point;
        else
            kPosition = soldier->GetFeetPos();
    }
    if (pReturnObj)
        *pReturnObj = human;
    return true;
}

void CCinemaPlayElement::KillActions(CCore *pCore) {
    CAISoldier *soldier = pCore->GetAISoldier();
    if (!soldier)
        return;
    CAITeam *team = soldier->GetTeam();
    if (team && team->IsBusyAtomic(true))
        return;
    soldier->KillActions(ShouldRespectAtomic(soldier), nullptr, true, false, AER_ABORTED);
}

void CCinemaPlayElement::KillActions(CAITeam *pTeam) {
    if (!pTeam || pTeam->CAIActor::IsBusyAtomic(true))
        return;
    for (auto *node = pTeam->_Soldiers.GetFirst(); node; node = node->next)
        KillActions(node->info);
    pTeam->KillActions(true, nullptr, true, false, AER_ABORTED);
}

bool CCinemaPlayElement::ShouldRespectAtomic(CAISoldier *pSoldier) {
    if (!pSoldier->IsBusyAtomic(true))
        return true;
    CAIAction *const kActions[] = {pSoldier->GetSelfPreservationPtr(), pSoldier->GetEndFirePtr(),
            pSoldier->GetTakeCoverPtr(), pSoldier->GetCivilianSelfPreservationPtr()};
    for (CAIAction *action : kActions) {
        if (action && action->IsAtomic())
            return false;
    }
    return true;
}

bool CCinemaPlayElement::ShouldRespectAtomic(CAITeam *pTeam) {
    for (auto *node = pTeam->_Soldiers.GetFirst(); node; node = node->next) {
        CAISoldier *soldier = node->info->GetAISoldier();
        if (soldier && !ShouldRespectAtomic(soldier))
            return false;
    }
    return true;
}

bool CCinemaPlayElement::MoveAndPath(CCore *pCore, CCinemaCRCParam Location, TMovePosture ePosture,
        TIdlePosture eFinalPosture) {
    ZeroVector3 position, facing;
    bool isSoldier;
    const bool found = GetPositionAndFacingFromObject(Location, position, facing, &isSoldier, nullptr);
    CAISoldier *soldier = pCore ? pCore->GetAISoldier() : nullptr;
    if (!found || !soldier)
        return false;
    if (isSoldier) {
        const ZeroVector3 point = soldier->FindTarget(position, 1.5f, false, nullptr);
        facing = position - point;
        facing.y = 0.0f;
        position = point;
    }
    return MoveAndPath(pCore, position, facing, ePosture, eFinalPosture);
}

bool CCinemaPlayElement::MoveAndPath(CCore *pCore, ZeroObject *pLocation, TMovePosture ePosture,
        TIdlePosture eFinalPosture) {
    if (!pLocation)
        return false;
    ZeroVector3 position(pLocation->GetWorldMatrixSlow().posit___);
    ZeroVector3 facing(pLocation->GetWorldMatrixSlow().right___);
    facing.NormalizeXZ();
    facing.y = 0.0f;
    return MoveAndPath(pCore, position, facing, ePosture, eFinalPosture);
}

bool CCinemaPlayElement::MoveAndPath(CCore *pCore, ZeroVector3 &kPosition, ZeroVector3 &kFacing,
        TMovePosture ePosture, TIdlePosture eFinalPosture) {
    CAISoldier *mover = pCore ? pCore->GetAISoldier() : nullptr;
    if (!mover)
        return false;
    CSoldier *soldier = _pCore->GetSoldier();
    if (soldier && !_pCore->GetAISoldier()->IsVehicleGunner() && soldier->_IdleReq == IDLE_GNR) {
        soldier->UnmountGun();
        soldier->MoveWeapon(CHuman::LOCATION_HANDS);
    }
    _pCore->GetAISoldier()->KillActions(false, nullptr, false, false, AER_ABORTED);
    if (ePosture != MOVE_TELEPORT && ePosture != MOVE_TELEPORT_DROP_BODY) {
        CAISoldierPathActionSetup setup(*mover, kPosition, kFacing, ePosture, eFinalPosture, false, nullptr, nullptr,
                false, false, false, false, false, false, nullptr, 0.0f);
        CAIActionHandle action = CAIResourceManager::Get().AllocAction((CAISoldierPathAction *)nullptr, &setup);
        mover->QueueAction(action, AQT_DEFAULT, nullptr, false);
        return true;
    }
    if (pCore->GetSoldier())
        CHUDGPSManager::Get().ReleaseGPS(pCore->GetSoldier());
    mover->KillActions(false, nullptr, false, false, AER_ABORTED);
    CHuman *human = pCore->GetHuman();
    if (!soldier || !soldier->_pCarriedBody || ePosture == MOVE_TELEPORT_DROP_BODY) {
        if (soldier && soldier->_pCarriedBody)
            soldier->SetCarriedBody(nullptr);
        human->SetIdlePosture(eFinalPosture);
        human->ResetIdle();
    }
    human->SetInitialPosition(kPosition);
    human->SetInitialOrientation(kFacing);
    CSceneManager::Get().ForceBoundVisible(human);
    return true;
}

bool CCinemaPlayElement::LookAtTarget(CCore *pCore, CCinemaCRCParam Location) {
    if (!pCore || !pCore->_pActor)
        return false;
    ZeroObject *object = nullptr;
    ZeroVector3 position, direction;
    const unsigned int action = _pSetup->_Action._cParam.crc;
    if (action != LOOK_STOP) {
        ZeroVector3 facing;
        if (!GetPositionAndFacingFromObject(Location, position, facing, nullptr, &object))
            return false;
        direction = position - pCore->_pActor->GetFeetPos();
    }
    switch (action) {
    case LOOK_TRACK:
    case LOOK_POINT: {
        CAIScanner &scanner = pCore->GetAISoldier()->_Scanner;
        if (object)
            scanner._pTrackObject = object;
        else
            scanner.TrackPoint(position);
        _fPlayTime = 3.0f;
        break;
    }
    case LOOK_FACE:
        pCore->GetAISoldier()->SetStopFacing(direction);
        break;
    case LOOK_STOP:
        pCore->GetAISoldier()->_Scanner._pTrackObject = nullptr;
        break;
    }
    return true;
}

CCore *CCinemaPlayElement::GetReportCore() {
    const CRC core = _pSetup->_Actor._cChildObject;
    return core.crc != 0 ? CSpawnManager::Get().GetCore(core) : nullptr;
}

void CCinemaPlayElement::PlayReport(ZeroStrT<64> &sCue) {
    CCore *core = GetReportCore();
    CRC table("Charnames.Subtitles.Report");
    if (core) {
        table = CRC(static_cast<int>(CalcLowerCRC(core->GetDisplayName(), CalcLowerCRC("charnames.subtitles."))));
        if (std::strstr(sCue.GetString(), "*"))
            InsertVoice(sCue, static_cast<CHumanCore *>(core)->GetVoiceName());
    }
    VO_TABLE voTable;
    int variation;
    const VOLine *line = GetSubtitleLine(CRC(sCue.GetString()), voTable, variation);
    if (!line)
        return;
    unsigned int crcFull = speech_lengths::GetCue(sCue.GetString(), voTable).crc;
    unsigned int crcOwn = crcFull;  // as this machine has it: it may lack this way to say it
    if (variation > 0) {
        const CRC key(sCue.GetString());
        variation = speech_lengths::Wording(CRC(static_cast<int>(crcFull)), key, variation);
        char sub[16];
        std::snprintf(sub, sizeof sub, ".%d", GetOwnWording(key, variation));
        crcOwn = CalcLowerCRC(sub, crcFull);
        std::snprintf(sub, sizeof sub, ".%d", variation);
        crcFull = CalcLowerCRC(sub, crcFull);
        if (const VOLine *said = FindSubtitleLine(CRC(static_cast<int>(CalcLowerCRC(sub, key.crc)))))
            line = said;
        sCue.Append(sub);
    }
    const bool friendly =
            _pIncidental->_pSetup->_pRoot->_cFaction == CPlayerManager::Get().GetLocalPlayer()->_cFactionName;
    CSoundEngine &engine = CSoundEngine::Get();
    CSoundSource *source = engine.Get2DSource(SOUNDSOURCEPRIORITY_MEDIUM);
    CSoundController *controller = source->PrepareControlled(CRC(static_cast<int>(crcOwn)));
    const float length = speech_lengths::Of(CRC(static_cast<int>(crcFull)), controller);
    if (length >= 0.0f)
        _fPlayTime = length;
    if (!controller) {
        if (friendly)
            g_HUDSubtitleManager.AddSubtitle(table, line, length >= 0.0f ? length : 1.0f, nullptr);
    } else {
        if (friendly) {
            g_HUDSubtitleManager.AddSubtitle(table, line, _fPlayTime, nullptr);
            const CRC clean(static_cast<int>(CalcLowerCRC(".c", crcOwn)));
            if (line->GetTagCount() > 0 && !g_UIAudioSettings.GetProfanity() && engine.CheckCueExistance(clean)) {
                controller->Stop(true);
                controller->Release();
                controller = source->PrepareControlled(clean);
            }
            if (controller)
                controller->Play();
        } else {
            controller->Stop(true);
        }
        if (controller)
            controller->Release();
    }
    source->Release();
}

bool CCinemaPlayElement::Talk() {
    ZeroStrT<64> cue(_pSetup->_sCue);
    if (_pSetup->_Actor._cParam == CRC("REPORT")) {
        PlayReport(cue);
        return true;
    }
    if (std::strstr(cue.GetString(), "*")) {
        CHuman *human = _pCore ? _pCore->GetHuman() : nullptr;
        if (!human || human->_DmgState >= 2)
            return false;
        InsertVoice(cue, human->_Voice.GetString());
    }
    CAISoldier *soldier = ActiveSoldier(_pCore);
    if (!soldier)
        return false;
    soldier->_Orator.AddOration(cue.GetString(), true, TRIGGER_NONE, CAITeamHandle(), 1.0f, false,
            _pSetup->_DataType == RADIO, nullptr);
    return true;
}

bool CCinemaPlayElement::Start() {
    trace::Call("CCinemaPlayElement::Start", "this->_pSetup->_cName", _pSetup->_cName);
    bool result = true;
    if (!_bLateStart) {
        for (auto *node = _ChildrenList.GetFirst(); node; node = node->next) {
            if (node->info->GetParentType() == NEW_BRANCH_START)
                _pIncidental->AddUpdatingElement(static_cast<CCinemaPlayElement *>(node->info), false);
        }
    }
    _bLateStart = false;
    const CCinemaElementSetup &setup = *_pSetup;
    CCinematicManager &manager = CCinematicManager::Get();
    const CRC action = setup._Action._cParam;
    // Nobody to act: the element is over at once, and its movers keep their own will
    const auto noActor = [this] {
        _bDone = true;
        _bFailed = true;
        return true;
    };
    // The actor does something else that must end first: started again with the next update
    const auto isBusy = [this](CAISoldier *soldier) {
        CHuman *human = _pCore->GetHuman();
        return soldier->IsBusy() || (human->_pAnim->_Mode != CHuman::MODE_IDLE && !human->IsCustomIdle()
                && !human->IsCinematicIdle());
    };
    const auto exitIdle = [this] {
        CHuman *human = _pCore->GetHuman();
        human->ExitCinIdle(_pIncidental->GetCustomAnimSet(human));
    };
    const float blend = setup._ExtraParam1._fNum == 0.0f ? 1.0f : setup._ExtraParam1._fNum * 0.01f;
    switch (setup._DataType) {
    case ANIMATION: {
        if (!manager._bEnableAnimations)
            break;
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        CAISoldier *soldier = ActiveSoldier(_pCore);
        if (!soldier) {
            _bDone = true;
            _bFailed = true;
            break;
        }
        const bool immediate = setup._ExtraParam2._cParam == CRC("immediate");
        if (!immediate && isBusy(soldier)) {
            KillActions(_pCore);
            _bLateStart = true;
            break;
        }
        CHuman *human = _pCore->GetHuman();
        result = human->QueueCinAnimation(action, _pIncidental->GetCustomAnimSet(human), nullptr, blend, immediate);
        break;
    }
    case DIALOG:
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        if (!Talk())
            _bFailed = true;
        break;
    case ENTER_EXIT_VEHICLE: {
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        CAISoldier *soldier = ActiveSoldier(_pCore);
        if (!soldier)
            return noActor();
        KillActions(_pCore);
        TMovePosture move = MOVE_WLK;  // not set in the original when the word is "exit"
        ParseEnterExit(action, move);
        _pChildCinematicList = new ZeroList<CCinematic *>;
        CCinematic *cinematic = CVehicleEnterExitCinematic::CreateAndPlay(soldier, setup._ExtraParam1._cParam,
                setup._ExtraParam1._cChildObject, move, CRC("<None>"), CRC(), false);
        _pChildCinematicList->Append(cinematic);
        if (cinematic)
            cinematic->_bParentWaiting = true;
        break;
    }
    case TEAM_ENTER_EXIT: {
        _teamHandle = TeamHandle(_pIncidental->FindTeam(setup._Actor._cParam, false));
        CAITeam *team = _teamHandle.GetAITeam();
        if (!team)
            return noActor();
        KillActions(team);
        TMovePosture move = MOVE_WLK;  // as above
        const bool enter = ParseEnterExit(action, move);
        _pChildCinematicList = CVehicleEnterExitCinematic::CreateAndPlay(team->_Label, setup._ExtraParam1._cParam,
                enter,
                move, CRC("<None>"), false, false);
        if (_pChildCinematicList) {
            for (auto *node = _pChildCinematicList->GetFirst(); node; node = node->next)
                node->info->_bParentWaiting = true;
        }
        break;
    }
    case FORMATION_MOVE: {
        CAITeam *team = _pIncidental->FindTeam(setup._Actor._cParam, false);
        if (!team)
            return noActor();
        _teamHandle = TeamHandle(team->GetRoot());
        team = _teamHandle.GetAITeam();
        KillActions(team);
        const CLocator *locator = CScriptManager::Get().GetLocator(setup._ExtraParam1._cParam);
        if (!locator || !team)
            break;
        for (auto *node = team->_Soldiers.GetFirst(); node; node = node->next) {
            CSoldier *soldier = node->info->GetSoldier();
            if (soldier && soldier->IsCinematicIdle())
                soldier->ExitCinIdle(_pIncidental->GetCustomAnimSet(soldier));
        }
        CScript::TeamMove(_teamHandle, locator->_position, false);
        break;
    }
    case MOVE_TO_POINT: {
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        CAISoldier *soldier = ActiveSoldier(_pCore);
        if (!soldier)
            return noActor();
        KillActions(_pCore);
        if (CAITeam *team = soldier->GetTeam()) {
            if (CAIBuddyTeamMoveAction *teamMove = team->GetBuddyTeamMovePtr())
                teamMove->End(AER_ABORTED);
        }
        const TMovePosture move = manager.GetSoldierMove(action);
        const TIdlePosture idle = manager.GetSoldierIdle(setup._ExtraParam2._cParam);
        if (_pCore->GetHuman()->IsCinematicIdle())
            exitIdle();
        MoveAndPath(_pCore, setup._ExtraParam1, move, idle);
        break;
    }
    case SET_TRIGGER:
        _pTrigger = CScriptManager::Get().CreateTrigger(setup._Actor._cParam).GetExpression();
        if (_pTrigger)
            _pTrigger->Set(GetTrueFalse(action));
        break;
    case SOUND_UNATTACHED:
        PlaySound(false);
        break;
    case SOUND_ATTACHED:
        PlaySound(true);
        break;
    case WAIT_FOR_TRIGGER:
        _pTrigger = CScriptManager::Get().CreateTrigger(setup._Actor._cParam).GetExpression();
        if (_pTrigger) {
            _pTrigger->AddActiveRef();
            _pTrigger->AddPassiveRef();
        }
        break;
    case RADIO: {
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        CAISoldier *soldier = ActiveSoldier(_pCore);
        if (soldier && manager._bEnableAnimations && !soldier->IsBusy() && !soldier->IsCarrying() && !isBusy(soldier)) {
            _bSkippedAnim = false;
            _cState = CRC("ENTER_IDLE");
            _pCore->GetHuman()->SetIdlePosture(PickRadioPosture());
            break;
        }
        _bSkippedAnim = true;
        if (!Talk())
            _bFailed = true;
        _cState = CRC("TALKING");
        break;
    }
    case ANIMDIALOG: {
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        CAISoldier *soldier = _pCore ? _pCore->GetAISoldier() : nullptr;
        if (!soldier || soldier->IsCarrying() || soldier->IsOut() || !manager._bEnableAnimations) {
            _bSkippedAnim = true;
        } else {
            if (isBusy(soldier)) {
                KillActions(_pCore);
                _bLateStart = true;
                break;
            }
            _bSkippedAnim = false;
            // Here the clip is the first extra parameter and its length the second; the action is the line
            const float length = setup._ExtraParam2._fNum == 0.0f ? 1.0f : setup._ExtraParam2._fNum * 0.01f;
            CHuman *human = _pCore->GetHuman();
            result = human->QueueCinAnimation(setup._ExtraParam1._cParam, _pIncidental->GetCustomAnimSet(human),
                    nullptr, length, false);
        }
        if (!Talk())
            _bFailed = true;
        break;
    }
    case LOOK_AT:
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        if (!ActiveSoldier(_pCore))
            return noActor();
        if (action.crc == LOOK_FACE) {
            KillActions(_pCore);
            if (_pCore->GetHuman()->IsCustomIdle() || _pCore->GetHuman()->IsCinematicIdle())
                exitIdle();
        }
        LookAtTarget(_pCore, setup._ExtraParam1);
        break;
    case MOVE_TO_LOCATOR: {
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        if (!ActiveSoldier(_pCore))
            return noActor();
        KillActions(_pCore);
        const TMovePosture move = manager.GetSoldierMove(action);
        if (_pCore->GetHuman()->IsCustomIdle() || _pCore->GetHuman()->IsCinematicIdle())
            exitIdle();
        ZeroObject *object = nullptr;
        FindZeroObject(setup._ExtraParam1, &object);
        ZeroObject *node = object ? object->Find(setup._ExtraParam2._cParam) : nullptr;
        if (node)
            MoveAndPath(_pCore, node, move, IDLE_STD);
        else
            _bDone = true;
        break;
    }
    case ANIMATE_FROM_LOCATOR: {
        if (!manager._bEnableAnimations)
            break;
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        CAISoldier *soldier = ActiveSoldier(_pCore);
        if (!soldier) {
            _bDone = true;
            _bFailed = true;
            break;
        }
        if (isBusy(soldier)) {
            KillActions(_pCore);
            _bLateStart = true;
            break;
        }
        ZeroObject *object = nullptr;
        FindZeroObject(setup._ExtraParam1, &object);
        ZeroObject *node = object ? object->Find(setup._ExtraParam2._cParam) : nullptr;
        if (!node) {
            _bFailed = true;
            return false;
        }
        const ZeroVector3 position(node->GetWorldMatrixSlow().posit___), direction(node->_WorldMtx.right___);
        CHuman *human = _pCore->GetHuman();
        human->SetInitialPosition(position);
        human->SetInitialOrientation(direction);
        human->_crcProp = object->id;
        result = human->QueueCinAnimation(action, _pIncidental->GetCustomAnimSet(human), nullptr, blend, false);
        break;
    }
    case END_CINEMA_MODE:
        manager.SetCineractiveMode(false);
        _bDone = true;
        break;
    case ANIMATE_CAMERA:
        _fPlayTime = 0.0f;
        if (setup._Actor._cParam.crc != 0) {
            if (CAnimProp *prop = FindAnimPropByName(setup._Actor._cParam))
                prop->StartAnimation(action, false, 0.0f, 1.0f);
            g_CameraManager->_CameraStack[4] = CAMERA_ID_ANIMATED;
            g_CameraManager->DetermineStackIndex();
            UpdateInternal(0.0f);
            _bDone = false;
        } else {
            CCore *viewed = CHUDCmd::Get()._pViewedCore;
            CameraMain &camera = g_CameraManager->_CameraMain;
            g_CameraManager->SwitchGameplayViewTo(viewed ? viewed->GetHuman() : nullptr, 0.0f);
            camera._pFollowObject = nullptr;
            camera._FollowFactor = 0.0f;
            camera.SetCinematicZoom(0.0f, 0.0f);
            camera.RestoreLookatOffsets();
            camera.SetVerticalOffset(0.0f, 1.0f);
            g_CameraManager->_CameraStack[4] = CAMERA_ID_NONE;
            g_CameraManager->DetermineStackIndex();
            _bDone = true;
        }
        break;
    case FADE:
        if (setup._Actor._cParam == CRC("true"))
            manager.FadeOut(setup._Action._fNum);
        else
            manager.FadeIn(setup._Action._fNum);
        break;
    case HIGH_LOD:
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        if (_pCore && _pCore->GetHuman())
            _pCore->GetHuman()->_bForceLOD = action == CRC("TRUE");
        break;
    case INVULNERABLE:
        _pCore = _pIncidental->FindCore(setup._Actor, false);
        if (_pCore && _pCore->GetHuman())
            _pCore->GetHuman()->_bIsInvincible = action == CRC("TRUE");
        break;
    case DISABLEKILLCAM:
        manager.DisableKillCam(setup._Actor._cParam == CRC("TRUE"));
        break;
    default:
        break;
    }
    if (IsMove())
        LockSelfPreservation(_teamHandle, _pCore, true);
    _bStarted = true;
    return result;
}

void CCinemaPlayElement::UpdateInternal(float dt) {
    if (_bDone)
        return;
    if (_bLateStart) {
        Start();
        return;
    }
    CAISoldier *const soldier = ActiveSoldier(_pCore);
    const auto isTalking = [this, soldier] {
        return soldier->_Orator.Busy(FLT_MAX) || _pCore->GetHuman()->_AnimHead->IsTalking();
    };
    const auto isAnimating = [this] {
        CHuman *human = _pCore->GetHuman();
        return human->_pAnim->_Mode != CHuman::MODE_IDLE && !human->IsCustomIdle() && !human->IsCinematicIdle();
    };
    const unsigned int action = _pSetup->_Action._cParam.crc;
    switch (_pSetup->_DataType) {
    case ANIMATION:
    case ANIMATE_FROM_LOCATOR:
        if (!CCinematicManager::Get()._bEnableAnimations) {
            _bDone = true;
            _bFailed = true;
        }
        if (soldier && isAnimating())
            return;
        break;
    case DIALOG:
        if (soldier) {
            if (isTalking())
                return;
        } else {
            _fPlayTime -= dt;
            if (0.0f <= _fPlayTime)
                return;
        }
        break;
    case ENTER_EXIT_VEHICLE:
    case TEAM_ENTER_EXIT:
        if (_pChildCinematicList) {
            for (auto *node = _pChildCinematicList->GetFirst(); node; node = node->next) {
                if (node->info && !node->info->_bIsDone)
                    return;
            }
        }
        break;
    case FORMATION_MOVE: {
        CAITeam *team = _teamHandle.GetAITeam();
        if (team && team->IsBusyDeep())
            return;
        break;
    }
    case MOVE_TO_POINT:
        if (soldier && soldier->GetPathActionPtr())
            return;
        break;
    case WAIT_FOR_TRIGGER:
        if (_pTrigger && !_pTrigger->Evaluate())
            return;
        break;
    case RADIO:
        if (!soldier)
            break;
        if (_cState == CRC("ENTER_IDLE")) {
            if (_pCore->GetHuman()->_pAnim->_Mode == CHuman::MODE_IDLE)
                _cState = CRC("START_TALKING");
            return;
        }
        if (_cState == CRC("START_TALKING")) {
            Talk();
            _cState = CRC("TALKING");
            return;
        }
        if (_cState != CRC("TALKING") || isTalking())
            return;
        if (CCinematicManager::Get()._bEnableAnimations && !_bSkippedAnim) {
            CHuman *human = _pCore->GetHuman();
            if (human->_IdleReq == IDLE_KNL_RADIO)
                human->SetIdlePosture(IDLE_KNL_RADIO_LISTEN);
            else if (human->_IdleReq == IDLE_STD_RADIO)
                human->SetIdlePosture(IDLE_STD_RADIO_LISTEN);
        }
        break;
    case ANIMDIALOG:
        if (soldier && (isTalking() || (!_bSkippedAnim && isAnimating())))
            return;
        break;
    case LOOK_AT:
        switch (action) {
        case LOOK_TRACK:
            _fPlayTime -= dt;
            if (0.0f <= _fPlayTime)
                return;
            break;
        case LOOK_FACE:
            if (soldier && _pCore->GetHuman() && _pCore->GetHuman()->_HasRequestedDir)
                return;
            break;
        case LOOK_POINT:
        case LOOK_STOP:
            break;
        default:
            return;
        }
        break;
    case MOVE_TO_LOCATOR:
        if (soldier && soldier->IsBusy())
            return;
        break;
    case ANIMATE_CAMERA: {
        CAnimProp *prop = FindAnimPropByName(_pSetup->_Actor._cParam);
        CAnimation *anim = prop ? prop->_pCurAnim : nullptr;
        if (!anim)
            break;
        _fPlayTime += dt;
        if (_fPlayTime < anim->_Duration) {
            const float time = _fPlayTime / anim->_Duration;
            g_AnimCache.UnpackAnim(anim);
            const CAnimTrack *track = anim->Get(0);
            ZeroMatrix matrix(track->GetRotation(time, nullptr), ZeroVector4(track->GetPosition(time, nullptr), 1.0f));
            ZeroObject *bone = prop->Find("camera_bone");
            if (bone && bone->GetParent())
                matrix *= bone->GetParent()->_WorldMtx;
            g_CameraManager->_CameraAnimated._WorldMat = YawMatrix(1.5707964f) * matrix;
            return;
        }
        if (_pSetup->_ExtraParam1._cParam == CRC("finish"))
            _pIncidental->Finish();
        break;
    }
    case FADE:
        if (CCinematicManager::Get().IsFading())
            return;
        break;
    case SET_TRIGGER: case SHAKE_CAMERA: case SOUND_UNATTACHED: case SOUND_ATTACHED: case SET_LOCATOR_OBJECT:
    case ADD_ACTOR: case END_CINEMA_MODE: case HIGH_LOD: case INVULNERABLE: case PHYSICAL: case DISABLEKILLCAM:
        break;
    default:
        return;
    }
    _bDone = true;
}

bool CCinemaPlayElement::CheckProximity() {
    const float proximity = _pSetup->_fProximity;
    CAISoldier *root = proximity > 0.0f ? _pIncidental->_pSetup->_pRoot->GetAISoldier() : nullptr;
    if (!root)
        return true;
    const ZeroVector3 rootFeet = root->GetFeetPos();
    _pCore = _pIncidental->FindCore(_pSetup->_Actor, false);
    _teamHandle = TeamHandle(_pIncidental->FindTeam(_pSetup->_Actor._cParam, false));
    float distSq = 0.0f;
    if (CAISoldier *soldier = _pCore ? _pCore->GetAISoldier() : nullptr) {
        distSq = rootFeet.DistanceSq(soldier->GetFeetPos());
    } else if (_teamHandle) {
        distSq = FLT_MAX;
        for (auto *node = _teamHandle.GetAITeam()->_Soldiers.GetFirst(); node; node = node->next) {
            if (CAISoldier *member = node->info->GetAISoldier())
                distSq = std::min(distSq, rootFeet.DistanceSq(member->GetFeetPos()));
        }
    }
    return distSq < proximity * proximity;
}

bool CCinemaPlayElement::CheckConditional() {
    return _pIncidental->_pCinData->EvaluateCondition(_pSetup->_Condition);
}

bool CCinemaPlayElement::Update(float dt) {
    if (_bDone)
        return false;
    if (_bStarted) {
        UpdateInternal(dt);
    } else {
        if (_pSetup->_ParentType == MULTI_PARENT) {
            for (auto *node = _ExtraParentList.GetFirst(); node; node = node->next) {
                const auto *parent = static_cast<CCinemaPlayElement *>(node->info._pElement);
                if (parent->_bFailed && node->info._bSkipOnFail) {
                    _bDone = true;
                    _bFailed = true;
                    return false;
                }
                if (!parent->_bDone)
                    return true;
            }
        }
        _pSetup->_fDelay -= dt;
        if (_pSetup->_fDelay <= 0.0f) {
            CCore *core = _pIncidental->FindCore(_pSetup->_Actor, false);
            CAISoldier *soldier = core ? core->GetAISoldier() : nullptr;
            if (soldier && !DoesntControlAnyone() && _pIncidental->_pSetup->_LateKill == 0) {
                if (soldier->_bActingInCinematic > 0)
                    return true;
                if (++soldier->_bActingInCinematic < 0)
                    soldier->_bActingInCinematic = 0;
            }
            Start();
        }
    }
    if (!_bDone)
        return true;
    CIdleCinematic *idle = _pIncidental->GetIdleCinematic();
    if (!_pIncidental->_bKilled || (idle && idle->HasBookendEnd())) {
        for (auto *node = _ChildrenList.GetFirst(); node; node = node->next) {
            if (node->info->GetParentType() != NEW_BRANCH_START)
                _pIncidental->AddUpdatingElement(static_cast<CCinemaPlayElement *>(node->info), false);
        }
    }
    if (IsMove())
        LockSelfPreservation(_teamHandle, _pCore, false);
    return false;
}

void CCinemaPlayElement::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CCinemaElement::LoadSave(pStream, pass);
    if (pass == LSP_SAVE) {
        pStream->WriteBit(_bStarted);
        pStream->WriteBit(_bDone);
        pStream->WriteBit(_bFailed);
        pStream->WriteBit(_bLateStart);
        CLoadSave::SavePtr(pStream, _pCore);
        CLoadSave::SavePtr(pStream, _pTrigger);
        _teamHandle.Save(pStream);
        pStream->WriteF32(_fPlayTime);
        pStream->WriteCRC(_cState);
        pStream->WriteBit(_bSkippedAnim);
        pStream->WriteBits(_pChildCinematicList ? _pChildCinematicList->GetCount() & 0xff : 0, 8);
        if (_pChildCinematicList) {
            for (auto *node = _pChildCinematicList->GetFirst(); node; node = node->next)
                pStream->WriteBits(node->info ? node->info->_uniqueID & 0xffff : 0, 16);
        }
    } else if (pass == LSP_LOAD) {
        _bStarted = pStream->ReadBit();
        _bDone = pStream->ReadBit();
        _bFailed = pStream->ReadBit();
        _bLateStart = pStream->ReadBit();
        _pCore = static_cast<CCore *>(CLoadSave::LoadPtr(pStream));
        _pTrigger = static_cast<CExpression *>(CLoadSave::LoadPtr(pStream));
        _teamHandle.Load(pStream);
        if (_pTrigger && _pSetup->_DataType == WAIT_FOR_TRIGGER) {
            _pTrigger->AddActiveRef();
            _pTrigger->AddPassiveRef();
        }
        _fPlayTime = pStream->ReadF32();
        _cState = pStream->ReadCRC();
        _bSkippedAnim = pStream->ReadBit();
        const unsigned int count = pStream->ReadBits(8);
        if (count != 0) {
            _pChildCinematicList = new ZeroList<CCinematic *>;
            for (unsigned int i = 0; i < count; i++)
                _pChildCinematicList->Append(CCinematicManager::Get().FindPlayingCinematic(pStream->ReadBits(16)));
        }
    }
}

bool CCinemaPlayElement::IsDone() {
    return _bDone;  // inlined
}

bool CCinemaPlayElement::IsFailed() {
    return _bFailed;  // inlined
}

bool CCinemaPlayElement::IsStarted() {
    return _bStarted;  // inlined
}

CAITeam *CCinemaPlayElement::GetTeam(CRC cTeam, bool bWildcard) {
    return _pIncidental->FindTeam(cTeam, bWildcard);  // inlined
}

void CCinemaPlayElement::SetFailed(bool value) {
    _bFailed = value;  // inlined
}

bool CCinemaPlayElement::SkipParentOnFail() {
    const auto *parent = static_cast<const CCinemaPlayElement *>(_pParent);  // inlined
    return parent && parent->_bFailed && _bSkipOnFail;
}

}  // namespace fswth
