#include "fswth/ai/CAIOrator.h"

#include <cfloat>
#include <cstdio>
#include <cstring>

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAISquad.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hud_misc/HUDSubtitle.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"

namespace fswth {

static const float VOSTATEINFLUENCESQ = 400.0f;
static const float ORATOR_MAXPRIORITY = 10.0f;

CAIOration::CAIOration(const char *pszAudioName, TTriggerAnim eGesticulation, CAITeamHandle kHoldTeam,
        const ZeroVector3 &kPoint, float fPriority, bool bSync, bool bThroughRadio, bool bBuildCue, ZeroVector3 *pLookAt)
    : _szAudioName(), _eGesticulation(eGesticulation), _HoldTeam(kHoldTeam), _kPointAt(kPoint), _fPriority(fPriority),
      _LookAt(0.0f, 0.0f, 0.0f), _Flags(0) {
    if (pszAudioName)
        std::snprintf(_szAudioName, sizeof _szAudioName, "%s", pszAudioName);
    _bSynchronous = bSync;
    _bThroughRadio = bThroughRadio;
    _bBuildCue = bBuildCue;
    if (pLookAt) {
        _bLookAt = 1;
        _LookAt = *pLookAt;
    }
}

CAIOrator::~CAIOrator() {
    Die();
}

void CAIOrator::Setup(CAISoldier *pParent) {
    _pParent = pParent;
    _pController = nullptr;
    _TimeLeft = 0.0f;
    _CurPriority = ORATOR_MAXPRIORITY;
    _Flags = 0;
    _LastCue = CRC();
    _bLastNative = false;
    _Delay = 0;
    _VOState = TVO_IDLE;
    _TimeInVOState = 0.0f;
}

bool CAIOrator::CanTalk() {
    return true;
}

// The side of one of the players at this machine, or the one that they watch.
static bool IsPlayersSide(CRC faction) {
    return split_screen::Any([&] {
        CPlayerManager &players = CPlayerManager::Get();
        return faction == players.GetLocalPlayer()->_cFactionName || faction == *players._spectatorFactionCRC;
    });
}

// Heard over the radio: a team of the player's side that a player leads and that is not the one in view.
bool CAIOrator::IsThroughRadio() {
    CCore *const pCore = _pParent->_pCore;
    if (!IsPlayersSide(pCore->_cFaction))
        return false;
    CAITeam *pTeam = _pParent->GetTeam();
    if (!pTeam)
        return false;
    if (!pTeam->GetRoot()->_bSplit || !pTeam->GetRoot()->_bBuddiesMoved)
        pTeam = pTeam->GetRoot();
    if (!pCore->_pControllingPlayer)
        return false;
    if (CFactionManager::Get().GetFaction(pCore->_cFaction)->_bUseSquadInterface && !pTeam->IsAlpha() && !pTeam->IsBravo()
            && !pTeam->IsCharlie() && !pTeam->IsDelta())
        return false;
    // With several players in none of the windows
    bool bViewsOther = false;
    const bool bInView = split_screen::Any([&] {
        CCore *const pViewed = CHUDCmd::Get()._pViewedCore;
        CAITeam *pViewedTeam = pViewed ? pViewed->_pActor->GetTeam() : nullptr;
        if (!pViewedTeam)
            return false;
        if (!pViewedTeam->GetRoot()->IsFullySplit())
            pViewedTeam = pViewedTeam->GetRoot();
        bViewsOther = bViewsOther || pViewedTeam != pTeam;
        return pViewedTeam == pTeam;
    });
    return bViewsOther && !bInView;
}

void CAIOrator::AddOration(const char *pAudioName, bool bCompleteCue, TTriggerAnim Gesticulation,
        CAITeamHandle kHoldTeam, float priority, bool bSynchronous, bool bThroughRadio, ZeroVector3 *pLookAt) {
    _OratList.InsertSorted(CAIOration(_pParent->_bMute ? nullptr : pAudioName, Gesticulation, kHoldTeam,
            ZeroVector3(0.0f, 0.0f, 0.0f), priority, bSynchronous, bThroughRadio, !bCompleteCue, pLookAt));
    Update(0.0f);
}

void CAIOrator::Die() {
    if (_pController) {
        _pController->Stop(true);
        _pController->Release();
        _pController = nullptr;
    }
}

void CAIOrator::AddOration(const char *pAudioName, bool bCompleteCue, const ZeroVector3 &point, bool bEyesOn,
        CAITeamHandle kHoldTeam, float priority, bool bSynchronous, bool bThroughRadio) {
    CAIOration oration(_pParent->_bMute ? nullptr : pAudioName, TRIGGER_NONE, kHoldTeam, point, priority, bSynchronous,
            bThroughRadio, !bCompleteCue, nullptr);
    oration._bPoint = 1;
    oration._bEyesOn = bEyesOn;
    _OratList.InsertSorted(oration);
    Update(0.0f);
}

bool CAIOrator::Busy(float comparePriority) {
    if (_CurPriority > comparePriority)
        return false;
    if (_CurPriority == comparePriority)
        return _bSynchronous;
    if (_pParent->IsDead() || _pParent->IsKOd())
        return false;
    return _TimeLeft > 0.0f || _pParent->_Gesticulator.Busy(false);
}

void CAIOrator::BuildCueName(CAISoldier *pAISoldier, const char *pszKey, char *pszCue) {
    std::snprintf(pszCue, 0x80, "vo_%s_%s", pAISoldier->_pSoldier->_Voice.GetString(), pszKey);
    for (char *c = pszCue; *c; c++)
        *c = str::Lower(*c);
}

void CAIOrator::Flush(float comparePriority) {
    if (comparePriority <= _CurPriority) {
        _OratList.RemoveAll();
        _CurPriority = ORATOR_MAXPRIORITY;
        _bSynchronous = 0;
    }
}

// The soldiers of the squad's teams whose leader is within 20 m, except those that are out
template <class F>
static void ForNearSoldiers(CAISoldier *pParent, F &&f) {
    CAISquad *const pSquad = pParent->GetSquad();
    if (!pSquad)
        return;
    for (auto it = pSquad->_Teams.GetHead(); it; it++) {
        CAITeam *const pTeam = (*it).GetAITeam();
        CAISoldier *const pLeader = pTeam && pTeam->_pLeaderAI ? pTeam->_pLeaderAI->GetAISoldier() : nullptr;
        if (!pLeader)
            continue;
        const ZeroVector3 own = pParent->GetFeetPos(), other = pLeader->GetFeetPos();
        const float x = other.x - own.x, y = other.y - own.y, z = other.z - own.z;
        if (!(x * x + y * y + z * z < VOSTATEINFLUENCESQ))
            continue;
        for (auto member = pTeam->_Soldiers.GetHead(); member; member++) {
            CAISoldier *const pSoldier = (*member)->GetAISoldier();
            if (pSoldier && !pSoldier->IsOut() && !f(*pSoldier))
                return;
        }
    }
}

// Whether one of them sees a threat or is on the move
static bool IsSquadAlert(CAISoldier *pParent) {
    bool bAlert = false;
    ForNearSoldiers(pParent, [&](CAISoldier &soldier) {
        const bool bThreat = soldier._ThreatTracker.ChooseThreat() != nullptr;
        if (soldier.IsBusy() || (soldier.GetTeam() && soldier.GetTeam()->IsBusy())) {
            const CHuman::CAnim *const pAnim = soldier._pSoldier->_pAnim;
            const CHuman::TAnimMode mode = pAnim ? pAnim->_Mode : CHuman::MODE_IDLE;
            bAlert = mode == CHuman::MODE_MOVE || mode == CHuman::MODE_START || mode == CHuman::MODE_STOP
                    || mode == CHuman::MODE_ADJUST || soldier._bMoving;
        }
        bAlert = bAlert || bThreat;
        return !bAlert;
    });
    return bAlert;
}

// The subtitle comes two updates after its voice. Of civilians only near ones have one, of soldiers only those of the
// player's side.
static void ShowSubtitle(CAIOrator &orator) {
    VO_TABLE table;
    int variation;
    const VOLine *const pLine = GetSubtitleLine(orator._LastCue, table, variation);
    if (!pLine)
        return;
    CAISoldier *const pParent = orator._pParent;
    CHuman *const pHuman = pParent->_pSoldier;
    if (!pHuman->GetCivilian()) {
        if (!IsPlayersSide(pParent->_pCore->_cFaction))
            return;
    } else if (pParent->_pCore->GetHumanScript()->GetMedicScript()) {
        const local_players::Scope nearest(split_screen::GetNearest(pParent->GetFeetPos()));
        const ZeroVector3 camera = ZeroVideo::GetVideo()->_pCamera->_WorldMtx.posit___;
        if (Magnitude(pParent->GetFeetPos() - camera) >= 18.0f)
            return;
    }
    HUDSubtitle(CRC(CalcLowerCRC(pHuman->_DisplayName.GetString(), CalcLowerCRC("charnames.subtitles."))), pLine,
            orator._TimeLeft, orator._bLastNative ? CFactionManager::Get().GetFaction(pParent) : nullptr);
}

// The list has the lines of all releases, but the PS2's discs lack most of the second versions, and it says the first then.
bool CAIOrator::HasNative(CRC line, CRC cue) {
    VO_TABLE table;
    int variation;
    return GetSubtitleLine(line, table, variation) && !speech_lengths::IsLacking(cue, line, 0);
}

// Starts an oration's voice. A line may have a second version in the speaker's own language (".native"), which the
// other side hears, and one without swearing (".c").
static void Speak(CAIOrator &orator, const CAIOration &oration) {
    CAISoldier *const pParent = orator._pParent;
    char cue[0x80];
    if (oration._bBuildCue)
        CAIOrator::BuildCueName(pParent, oration._szAudioName, cue);
    else
        std::snprintf(cue, sizeof cue, "%s", oration._szAudioName);
    VO_TABLE table;
    int variation;
    const VOLine *pLine = GetSubtitleLine(CRC(cue), table, variation);
    if (!pLine)
        return;
    unsigned int crcCue = CalcLowerCRC(cue);
    unsigned int crcFull = speech_lengths::GetCue(cue, table).crc;
    // As this machine has it: it may lack this way to say it
    unsigned int crcOwn = crcFull;
    if (variation > 0) {
        const CRC line(static_cast<int>(crcCue));
        variation = speech_lengths::Wording(CRC(static_cast<int>(crcFull)), line, variation);
        char number[16];
        std::snprintf(number, sizeof number, ".%d", GetOwnWording(line, variation));
        crcOwn = CalcLowerCRC(number, crcFull);
        std::snprintf(number, sizeof number, ".%d", variation);
        crcCue = CalcLowerCRC(number, crcCue);
        crcFull = CalcLowerCRC(number, crcFull);
    }
    const VOLine *const pSaid = FindSubtitleLine(CRC(static_cast<int>(crcCue)));
    if (pSaid)
        pLine = pSaid;
    orator._LastCue.crc = crcCue;
    orator._bLastNative = false;
    unsigned int crcNative = CalcLowerCRC(".native", crcCue), crcFullNative = CalcLowerCRC(".native", crcFull),
                 crcOwnNative = CalcLowerCRC(".native", crcOwn);
    if (!CAIOrator::HasNative(CRC(static_cast<int>(crcNative)), CRC(static_cast<int>(crcFullNative)))) {
        crcNative = crcCue;
        crcFullNative = crcFull;
        crcOwnNative = crcOwn;
    }
    CSoundEngine &engine = CSoundEngine::Get();
    if (!speech_lengths::Exists(CRC(static_cast<int>(crcFull))) || !speech_lengths::Exists(CRC(static_cast<int>(crcFullNative))))
        return;

    CSoundController *const pOldController = orator._pController;
    orator._pController = nullptr;
    CSoundSource *pSource = pParent->_pSoldier->GetSoundSource();
    if (oration._bThroughRadio && orator.IsThroughRadio()
            && Zero_sqrt(engine.GetListenerDistanceSq(pSource->GetWorldMatrixSlow().posit___)) > 25.0f)
        pSource = CAIVOManager::Get().GetRadioSource();

    CSoundController *pController = pSource->PrepareControlled(CRC(static_cast<int>(crcOwn)));
    CSoundController *pNative = pController;
    // How long it takes is the same on all machines; this one may have no sound for the line, or only for one of its versions.
    float length = speech_lengths::Of(CRC(static_cast<int>(crcFull)), pController), nativeLength = length;
    if (crcFullNative == crcFull) {
        if (pController)
            pController->AddRef();
    } else {
        pNative = pSource->PrepareControlled(CRC(static_cast<int>(crcOwnNative)));
        nativeLength = speech_lengths::Of(CRC(static_cast<int>(crcFullNative)), pNative);
        if (length < 0.0f)
            length = nativeLength;
        if (!pController && pNative) {
            pNative->AddRef();
            pController = pNative;
        } else if (pController && !pNative) {
            pController->AddRef();
            pNative = pController;
        }
    }
    // Also where this machine has no sound for it, or is on another side than the host
    if (nativeLength >= 0.0f) {
        const bool bOwnSide = CPlayerManager::Get()._PlayerList.GetFirst()->info->_cFactionName == pParent->_pCore->_cFaction;
        pParent->_pSoldier->_AnimHead->StartTalking(CRC(static_cast<int>(bOwnSide ? crcCue : crcNative)),
                oration._bThroughRadio ? -CAIVOManager::Get().GetRadioOffset() : 0.0f);
    }
    if (nativeLength < 0.0f || !pController || !pNative) {
        if (pController)
            pController->Release();
        if (pNative)
            pNative->Release();
        orator._TimeLeft = nativeLength < 0.0f ? 1.0f : std::max(length, nativeLength);
        if (nativeLength >= 0.0f && oration._bThroughRadio)
            orator._TimeLeft += CAIVOManager::Get().GetRadioLength();
        orator._Delay = 2;
    } else {
        orator._TimeLeft = std::max(length, nativeLength);
        orator._Delay = 2;
        if (CPlayerManager::Get().GetLocalPlayer()->_cFactionName == pParent->_pCore->_cFaction || crcNative == crcCue) {
            if (pLine->GetTagCount() > 0 && !g_UIAudioSettings.GetProfanity()) {
                const CRC clean(static_cast<int>(CalcLowerCRC(".c", crcOwn)));
                if (engine.CheckCueExistance(clean)) {
                    pController->Stop(true);
                    pController->Release();
                    pController = pSource->PrepareControlled(clean);
                }
            }
            orator._pController = pController;
        } else {
            orator._LastCue.crc = crcNative;
            orator._bLastNative = true;
            orator._pController = pNative;
        }
        orator._pController->AddRef();
        float headDelay = 0.0f;
        if (!oration._bThroughRadio) {
            orator._pController->Play();
        } else {
            CAIVOManager &manager = CAIVOManager::Get();
            manager.PlayRadioSound(pSource, orator._pController);
            orator._TimeLeft += manager.GetRadioLength();
            headDelay = -manager.GetRadioOffset();
        }
        pParent->_pSoldier->PlayHeadAnim(orator._LastCue, headDelay);
        for (CSoundController *pPrepared : {pController, pNative}) {
            if (pPrepared != orator._pController)
                pPrepared->Stop(true);
        }
        pController->Release();
        pNative->Release();
    }
    if (pOldController) {
        pOldController->Stop(true);
        pOldController->Release();
    }
}

void CAIOrator::Update(float dt) {
    if (_pController && !_pController->_pCue) {
        _pController->Release();
        _pController = nullptr;
    }
    if (_TimeLeft > 0.0f) {
        _TimeLeft -= dt;
        if (_TimeLeft <= 0.0f) {
            _TimeLeft = 0.0f;
            if (!_pParent->_bInCinematicSpace)
                _pParent->_Scanner._pTrackObject = nullptr;
        }
    }
    _TimeInVOState += dt;
    if (_Delay > 0 && --_Delay == 0)
        ShowSubtitle(*this);
    if (!Busy(FLT_MAX)) {
        _CurPriority = ORATOR_MAXPRIORITY;
        _bSynchronous = 0;
    }
    if (_VOState != TVO_IDLE && _pParent->GetSquad() && !IsSquadAlert(_pParent)) {
        _VOState = TVO_IDLE;
        _TimeInVOState = 0.0f;
    }

    if (!_OratList.GetFirst())
        return;
    CAIOration oration = _OratList.GetFirst()->info;
    if (CCinematicManager::Get()._KillCam->_DeadGuys.GetCount() > 0)
        return;
    if (_pParent->GetTeam() && _pParent->GetTeam()->IsTalking(oration._fPriority))
        return;
    if (oration._szAudioName[0])
        Speak(*this, oration);
    if (oration._bLookAt && !CCinematicManager::Get()._bCineractiveMode)
        _pParent->_Scanner.TrackPoint(oration._LookAt);
    if (oration._bPoint && g_AIUseHandSignals)
        _pParent->_Gesticulator.PointToPoint(oration._kPointAt, oration._HoldTeam);
    else if (!oration._bEyesOn && oration._eGesticulation != TRIGGER_NONE)
        _pParent->_Gesticulator.AddAnimation(oration._eGesticulation, oration._HoldTeam);
    _CurPriority = oration._fPriority;
    _bSynchronous = oration._bSynchronous;
    _OratList.RemoveFirst();
}

bool CAIOrator::HandsignalInQueue() {
    for (auto it = _OratList.GetHead(); it; it++)
        if ((*it)._bPoint || (*it)._bEyesOn || (*it)._eGesticulation != TRIGGER_NONE)
            return true;
    return false;
}

void CAIOrator::Moved() {
    if (_VOState == TVO_IDLE) {
        _VOState = TVO_ACTIVE;
        _TimeInVOState = 0.0f;
    }
}

void CAIOrator::Attacked() {
    if (_VOState < TVO_IDLE || _VOState > TVO_COMBAT)
        return;
    _VOState = TVO_COMBAT;
    _TimeInVOState = 0.0f;
    ForNearSoldiers(_pParent, [](CAISoldier &soldier) {
        soldier._Orator._VOState = TVO_COMBAT;
        soldier._Orator._TimeInVOState = 0.0f;
        return true;
    });
}

void CAIOration::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_LINK_SAVE:
        _HoldTeam.Save(pStream);
        break;
    case LSP_LINK_LOAD:
        _HoldTeam.Load(pStream);
        break;
    case LSP_SAVE:
        pStream->WriteString(_szAudioName);
        pStream->WriteBits(_eGesticulation, 32);
        pStream->WriteVector3(_kPointAt);
        pStream->WriteF32(_fPriority);
        pStream->WriteVector3(_LookAt);
        pStream->WriteBits(_Flags, 32);
        break;
    case LSP_LOAD:
        pStream->ReadString(_szAudioName, sizeof _szAudioName);
        _eGesticulation = static_cast<TTriggerAnim>(pStream->ReadBits(32));
        _kPointAt = pStream->ReadVector3();
        _fPriority = pStream->ReadF32();
        _LookAt = pStream->ReadVector3();
        _Flags = pStream->ReadBits(32);
        break;
    default:
        break;
    }
}

void CAIOrator::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    switch (pass) {
    case LSP_LINK_SAVE:
        CLoadSave::SavePtr(pStream, _pParent);
        break;
    case LSP_LINK_LOAD:
        _pParent = static_cast<CAISoldier *>(CLoadSave::LoadPtr(pStream));
        break;
    case LSP_SAVE:
        pStream->WriteF32(_TimeLeft);
        pStream->WriteBits(_Delay, 32);
        pStream->WriteCRC(_LastCue);
        pStream->WriteF32(_CurPriority);
        pStream->WriteF32(_TimeInVOState);
        pStream->WriteBits(_VOState, 32);
        pStream->WriteBits(_Flags, 32);
        break;
    case LSP_LOAD:
        _TimeLeft = pStream->ReadF32();
        _Delay = static_cast<int>(pStream->ReadBits(32));
        _LastCue = pStream->ReadCRC();
        _CurPriority = pStream->ReadF32();
        _TimeInVOState = pStream->ReadF32();
        _VOState = static_cast<TVOState>(pStream->ReadBits(32));
        _Flags = pStream->ReadBits(32);
        break;
    default:
        break;
    }
    LoadSave_List(_OratList, pStream, pass, pass != LSP_LINK_SAVE && pass != LSP_LINK_LOAD);
}

uint32_t CAIOration::HashState() {
    CAITeam *const pTeam = _HoldTeam.GetAITeam();
    return _Flags ^ _eGesticulation ^ (pTeam ? pTeam->_Label.crc : 0) ^ FloatBits(_kPointAt.z + _kPointAt.y + _kPointAt.x)
            ^ FloatBits(_fPriority);
}

uint32_t CAIOrator::HashState() {
    uint32_t hash = _pParent->_Label.crc;
    for (auto it = _OratList.GetHead(); it; it++)
        hash ^= (*it).HashState();
    return _Flags ^ _Delay ^ hash ^ FloatBits(_TimeLeft) ^ FloatBits(_CurPriority);
}

void CAIOrator::Render(ZeroCamera *pCamera) {}

void CAIOrator::SetVOState(CAIOrator::TVOState value) {
    _VOState = value;  // inlined
}

float CAIOrator::GetVOStateTime() const {
    return _TimeInVOState;  // inlined
}

CAIOrator::TVOState CAIOrator::GetVOState() const {
    return _VOState;  // inlined
}

CAIOration::CAIOration()
    : _szAudioName(), _eGesticulation(TRIGGER_NONE), _kPointAt(0.0f, 0.0f, 0.0f), _fPriority(0.0f),
      _LookAt(0.0f, 0.0f, 0.0f), _Flags(0) {}  // inlined

bool CAIOration::operator>(const CAIOration &other) const {
    return _fPriority > other._fPriority;  // inlined
}

}  // namespace fswth
