#include "fswth/managers/CCinematicManager.h"

#include <algorithm>
#include <cstdio>
#include <type_traits>

#include "engine/once.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/actors/CAIVehicle.h"
#include "fswth/camera/CameraManager.h"
#include "fswth/cinematics/CIdleCinematic.h"
#include "fswth/cinematics/CIncidentalCinematic.h"
#include "fswth/cinematics/COngoingDialog.h"
#include "fswth/cinematics/eventcinematics/CKillCam.h"
#include "fswth/cinematics/eventcinematics/CVehicleEnterExitCinematic.h"
#include "fswth/effects/xbeffects/MotionBlur.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/hud/hudstate/HUDStateMachine.h"
#include "fswth/import/cinematic.h"
#include "fswth/libraries/graphic/graphicxb/XBVideo.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroCamera.h"
#include "fswth/libraries/zero/ZeroConsole.h"
#include "fswth/libraries/zero/ZeroDirectStream.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetCommands.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/objects/vehicles/CVehicle.h"
#include "fswth/renderer/DrawInterfaces.h"
#include "fswth/runtime/local_players.h"
#include "fswth/runtime/split_screen.h"
#include "fswth/runtime/trace.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/OS.h"

namespace fswth {

template <typename T>
static T *FindRule(T *table, int count, CRC name) {
    for (int i = 0; i < count; i++) {
        if (table[i].name == name)
            return &table[i];
    }
    return nullptr;
}

template <typename T>
static CCinematic *FindIn(const ZeroList<CCinematic *> &list, T CCinematic::*field, T value) {
    for (auto *node = list.GetFirst(); node; node = node->next) {
        if (node->info->*field == value)
            return node->info;
    }
    return nullptr;
}

// The second pass of a save: everything that points at other objects
static void LoadSavePtrs(CCinematicManager &manager, CBitStream *pStream, TLoadSavePass pass) {
    manager._KillCam->LoadSave(pStream, pass);
    for (auto *list : {&manager._NowPlayingCinematics, &manager._QueuedCinematics, &manager._LoadingCinematics}) {
        for (auto *node = list->GetFirst(); node; node = node->next) {
            if (node->info->GetIncidental())
                node->info->LoadSave(pStream, pass);
        }
    }
    for (auto *node = manager._OngoingDialogList.GetFirst(); node; node = node->next) {
        if (pass == LSP_SAVE)
            node->info->SavePtrs(pStream);
        else
            node->info->LoadPtrs(pStream);
    }
}

const ZeroColor CCinematicManager::s_DefaultMovieColor = ZeroColor(0xffb49650);

CCinematicManager::CCinematicManager()
    : _Cutscene(new CCutscene), _KillCam(nullptr), _SldRuleIdle(nullptr), _SldRuleIdleCount(0),
      _SldRuleTrigger(nullptr), _SldRuleTriggerCount(0), _CivRuleIdle(nullptr), _CivRuleIdleCount(0),
      _CivRuleTrigger(nullptr), _CivRuleTriggerCount(0), _OngoingDesc(nullptr), _bSetInvincible(false),
      _bCineractiveMode(false), _bCinematicDebug(true), _bEnableAnimations(true), _soldiersInCinematicSpace(0),
      _uniqueIDCounter(0), _zID(ZeroID::Create()), _Border(0.0f), _BorderDelta(0.0f), _Fade(0.0f), _FadeTime(0.0f),
      _BlackoutFrames(0), _bIsDarkened(false), _DarknessLevel(0), _fDarkenTime(0.0f), _CommonCIN(nullptr),
      _ChapterCIN(nullptr), _ChapterSoundData(nullptr), _CommonSoundData(nullptr) {
    ZeroMsgManagerImp::Get().RegisterGroup(&_MsgGroup, _MsgGroup.GetID());
}

CCinematicManager::~CCinematicManager() {
    delete _KillCam;
    delete _Cutscene;
    ZeroMsgManagerImp::Get().UnregisterGroup(_MsgGroup.GetID());
}

void CCinematicManager::ConsoleSetup() {
    ZeroConsole &console = ZeroConsole::Get();
    console.CreateVar("cinematic.animations", &_bEnableAnimations, "Enable Cinematic Animations");
    console.CreateVar("cinematic.debugtext", &_bCinematicDebug, "Toggle Cinematic debugging text");
    console.CreateCmd("cinematic.enablekillcam", ConsoleProcess, nullptr);
    console.CreateCmd("cinematic.disablekillcam", ConsoleProcess, nullptr);
    console.CreateCmd("cinematic.enableopforkillcam", ConsoleProcess, nullptr);
    console.CreateCmd("cinematic.disableopforkillcam", ConsoleProcess, nullptr);
}

void CCinematicManager::ConsoleProcess(CRC crc) {
    CKillCam &killCam = *Get()._KillCam;
    if (crc == CRC("cinematic.enablekillcam"))
        killCam._bDisabled = false;
    else if (crc == CRC("cinematic.disablekillcam"))
        killCam._bDisabled = true;
    else if (crc == CRC("cinematic.enableopforkillcam"))
        killCam._bOpforKillcam = true;
    else if (crc == CRC("cinematic.disableopforkillcam"))
        killCam._bOpforKillcam = false;
}

AnimationSet *CCinematicManager::FindCustomAnimSet(bool bCivilian, CRC cName) {
    CCinematicData *data = CCinematicData::Find(cName);
    if (!data)
        return nullptr;
    return bCivilian ? &data->_CivilianAnims : &data->_SoldierAnims;
}

RuleIdle *CCinematicManager::FindSldRuleIdle(CRC cName) {
    return FindRule(_SldRuleIdle, _SldRuleIdleCount, cName);
}

RuleTrigger *CCinematicManager::FindSldRuleTrigger(CRC cName) {
    return FindRule(_SldRuleTrigger, _SldRuleTriggerCount, cName);
}

RuleIdle *CCinematicManager::FindCivRuleIdle(CRC cName) {
    return FindRule(_CivRuleIdle, _CivRuleIdleCount, cName);
}

RuleTrigger *CCinematicManager::FindCivRuleTrigger(CRC cName) {
    return FindRule(_CivRuleTrigger, _CivRuleTriggerCount, cName);
}

const OngoingDescriptor *CCinematicManager::GetOngoing(CRC name) {
    if (!_OngoingDesc)
        return nullptr;
    const CinDescriptor *descriptor = FindRule(_ChapterTOC.GetData(), _ChapterTOC.GetCount(), name);
    if (!descriptor || descriptor->ongoing == -1)
        return nullptr;
    return reinterpret_cast<const OngoingDescriptor *>(_OngoingDesc + descriptor->ongoing);
}

std::vector<std::pair<CRC, int>> CCinematicManager::GetMouths() {
    std::vector<std::pair<CRC, int>> mouths;
    std::vector<uint8_t> block;
    for (const auto &[pStream, pTOC] : {std::pair(_ChapterCIN, &_ChapterTOC), std::pair(_CommonCIN, &_CommonTOC)}) {
        if (!pStream)
            continue;
        for (int i = 0; i < pTOC->GetCount(); i++) {
            const CinDescriptor &descriptor = pTOC->GetData()[i];
            import::CinematicFile::Entry entry;
            entry.record = {descriptor.name.crc, descriptor.offset, descriptor.size, descriptor.ongoing};
            block.resize(static_cast<size_t>(std::max(descriptor.size, 0)));
            import::Cinematic scene;
            if (!pStream->Read(block.data(), descriptor.offset, descriptor.size))
                continue;
            entry.block = block;
            if (!import::CinematicFile::open(entry, "", scene))
                continue;
            for (const import::VOText::Line &line : scene.voice.lines)
                if (!line.lip.empty())
                    mouths.push_back({CRC(static_cast<int>(line.key)), CountLipFrames(line.lip.data())});
        }
    }
    return mouths;
}

void CCinematicManager::CacheCinFiles(bool common) {
    // A CIN file: version, offset of its table; there the names (length and characters each, until a length of 0), the
    // descriptors, the rules for idles and triggers of the soldiers and of the civilians, the ongoing dialogs,
    // place and size of a sound bank, and the wave bank at the next sector.
    char path[400];
    if (common)
        std::snprintf(path, sizeof path, "%sCinematics\\common.CIN", g_DataPath);
    else if (CCampaignManager::_DLPath[0])
        std::snprintf(path, sizeof path, "%s\\%s.CIN", CCampaignManager::_DLPath, CCampaignManager::_pakName);
    else
        std::snprintf(path, sizeof path, "%sCinematics\\%s.CIN", g_DataPath, CCampaignManager::_pakName);
    ZeroArray<CinDescriptor> &toc = common ? _CommonTOC : _ChapterTOC;
    ZeroDirectStream *&cin = common ? _CommonCIN : _ChapterCIN;
    void *&soundData = common ? _CommonSoundData : _ChapterSoundData;
    toc.SetCount(0);
    if (cin)
        cin->Release();
    cin = nullptr;
    auto *stream = new ZeroDirectStream(path);
    unsigned int pos = 0;
    bool good = stream->IsValid();
    const auto read = [&](void *to, unsigned int size) {
        good = good && pos + size <= stream->GetSize() && stream->Read(to, pos, size);
        pos += size;
        return good;
    };
    const auto readInt = [&] {
        int value = 0;
        return read(&value, 4) && value >= 0 ? value : 0;
    };
    // The rules and the ongoing dialogs are the chapter's; the common file's are passed over
    const auto readTable = [&](auto *&table, int &count, int n) {
        using T = std::remove_reference_t<decltype(*table)>;
        if (common) {
            pos += n * sizeof(T);
            return;
        }
        delete[] table;
        table = new T[n]();
        count = n;
        read(table, n * sizeof(T));
    };
    const int version = readInt();
    pos = readInt();
    if (!good || version != 7) {
        std::fprintf(stderr, "%s: no cinematics\n", path);
        stream->Release();
        return;
    }
    while (const int length = readInt())
        pos += length;
    toc.SetCount(readInt());
    read(toc.GetData(), toc.GetCount() * sizeof(CinDescriptor));
    readTable(_SldRuleIdle, _SldRuleIdleCount, readInt());
    readTable(_SldRuleTrigger, _SldRuleTriggerCount, readInt());
    readTable(_CivRuleIdle, _CivRuleIdleCount, readInt());
    readTable(_CivRuleTrigger, _CivRuleTriggerCount, readInt());
    int ongoingSize = 0;
    readTable(_OngoingDesc, ongoingSize, readInt());
    const int soundPos = readInt(), soundSize = readInt();
    if (good && soundSize != 0) {
        CSoundEngine &engine = CSoundEngine::Get();
        engine.LoadWaveBank(path, 250, (pos + 0x7ff) & ~0x7ffu);
        if (soundData) {
            engine.FreeSoundBank(CRC(common ? "common" : "cinematic"));
            delete[] static_cast<char *>(soundData);
        }
        soundData = new char[soundSize];
        pos = soundPos;
        if (read(soundData, soundSize))
            engine.RegisterSoundBank(soundData, soundSize);
    }
    if (!good)
        std::fprintf(stderr, "%s: too short\n", path);
    cin = stream;
}

bool CCinematicManager::LoadCinematicData(CCinematic *pNewCine, bool bChapterSpecific) {
    CCinematicData *data = CCinematicData::Find(pNewCine->_Name);
    if (data) {
        data->AddRef();
    } else {
        const ZeroArray<CinDescriptor> &toc = bChapterSpecific ? _ChapterTOC : _CommonTOC;
        ZeroDirectStream *cin = bChapterSpecific ? _ChapterCIN : _CommonCIN;
        const CinDescriptor *descriptor = FindRule(toc.GetData(), toc.GetCount(), pNewCine->_Name);
        if (!descriptor || !cin)
            return false;
        data = new CCinematicData(pNewCine->_Name);
        data->StartLoading(*cin, *descriptor);
    }
    pNewCine->_pCinData = data;
    return true;
}

void CCinematicManager::CheckOrderForInterrupt(CAITeam *pTeam) {
    for (auto *node = _NowPlayingCinematics.GetFirst(); node; node = node->next) {
        CIncidentalCinematic *cinematic = node->info->GetIncidental();
        if (!cinematic || !cinematic->_pSetup->_bInterruptOnOrder)
            continue;
        ZeroList<CCore *> cores;
        cinematic->GetActorListCores(cores);
        for (auto *core = cores.GetFirst(); core; core = core->next) {
            CAIActor *actor = core->info->_pActor;
            CAITeam *team = actor ? actor->GetTeam() : nullptr;
            if (team && team->GetRoot() == pTeam)
                cinematic->Kill();
        }
    }
}

bool CCinematicManager::AreControlsLocked(CAITeam *pTeam) {
    return (pTeam && !pTeam->GetRoot()->_bAllowOrders) || _bCineractiveMode;
}

bool CCinematicManager::IsInAnyNowPlayingCinematics(CCore *pCore) {
    for (auto *node = _NowPlayingCinematics.GetFirst(); node; node = node->next) {
        CIncidentalCinematic *cinematic = node->info->GetIncidental();
        if (!cinematic)
            continue;
        ZeroList<CCore *> cores;
        if (cinematic->GetActorListCores(cores).Find(pCore))
            return true;
    }
    return false;
}

void CCinematicManager::RestrictOrders(ZeroList<CCore *> &ActorList, bool bRestrict) {
    for (auto *node = ActorList.GetFirst(); node; node = node->next) {
        CAISoldier *soldier = node->info->_pActor ? node->info->_pActor->GetSoldierPtr() : nullptr;
        CAITeam *team = node->info->_LastRootTeam.GetAITeam();
        if (soldier && soldier->GetTeam())
            team = soldier->GetTeam()->GetRoot();
        if (team)
            team->_bAllowOrders = !bRestrict;
    }
}

bool CCinematicManager::SetupIncidentalCinematic(CIncidentalCinematic *pNewCine) {
    if (!pNewCine->IsLoaded()) {
        if (!pNewCine->Load()) {
            delete pNewCine;
            return false;
        }
        if ((!pNewCine->_pSetup->_bPriority && pNewCine->AreActorsBusy())
                || (pNewCine->_pSetup->_bNoThreatTrigger && pNewCine->AreActorsThreatened())
                || !pNewCine->AreActorsIdle()) {
            _QueuedCinematics.Append(pNewCine);
            return true;
        }
    }
    pNewCine->KillWithPriority();
    _NowPlayingCinematics.Append(pNewCine);
    if (pNewCine->_pSetup->_bCinematicMode) {
        _KillCam->Kill();
        SetCineractiveMode(true);
    }
    if (pNewCine->_pSetup->_bRestrictOrders) {
        ZeroList<CCore *> cores;
        RestrictOrders(pNewCine->GetActorListCores(cores), true);
    }
    return true;
}

int CCinematicManager::StartIdleCinematic(CIncidentalCinematicSetup *pSetup, float fMinIdleDelay,
        float fMaxIdleDelay, CinemaIdleChooser idleChooser, int numReps) {
    return StartIdleOrIncidentalCinematic(new CIdleCinematic(pSetup, fMinIdleDelay, fMaxIdleDelay, idleChooser,
            numReps));
}

int CCinematicManager::StartIncidentalCinematic(CIncidentalCinematicSetup *pSetup) {
    return StartIdleOrIncidentalCinematic(new CIncidentalCinematic(pSetup));
}

int CCinematicManager::StartIdleOrIncidentalCinematic(CIncidentalCinematic *pNewCine) {
    const int uniqueID = pNewCine->_uniqueID;
    if (!LoadCinematicData(pNewCine, pNewCine->_pSetup->_bChapterSpecific)) {
        // The original goes on without data and crashes
        std::fprintf(stderr, "cinematic %08x: not in the %s file\n", pNewCine->_Name.crc,
                pNewCine->_pSetup->_bChapterSpecific ? "chapter's" : "common");
        delete pNewCine;
        return uniqueID;
    }
    if (!pNewCine->_pSetup->_bStartInstant) {
        _LoadingCinematics.Append(pNewCine);
        return uniqueID;
    }
    pNewCine->_pCinData->Finish();
    _QueuedCinematics.Append(pNewCine);
    if (pNewCine->_pSetup->_bCinematicMode) {
        _KillCam->Kill();
        SetCineractiveMode(true);
        UpdateBorders(0.01f);
    }
    return uniqueID;
}

void CCinematicManager::DeleteOngoingDialog(int dialogID) {
    for (auto *node = _OngoingDialogList.GetFirst(); node; node = node->next) {
        if (node->info->_ID == dialogID) {
            COngoingDialog *dialog = node->info;
            _OngoingDialogList.Remove(node);
            delete dialog;
            return;
        }
    }
}

bool CCinematicManager::HasOngoingDialog(int dialogID) {
    for (auto *node = _OngoingDialogList.GetFirst(); node; node = node->next) {
        if (node->info->_ID == dialogID)
            return true;
    }
    return false;
}

bool CCinematicManager::NetActivateCinematic(int uniqueID) {
    for (auto *node = _QueuedCinematics.GetFirst(); node; node = node->next) {
        if (node->info->_uniqueID == uniqueID) {
            node->info->_bNetMessageSent = false;
            SetupIncidentalCinematic(node->info->GetIncidental());
            _QueuedCinematics.Remove(node);
            return true;
        }
    }
    for (auto *dialogNode = _OngoingDialogList.GetFirst(); dialogNode; dialogNode = dialogNode->next) {
        COngoingDialog &dialog = *dialogNode->info;
        for (auto *node = dialog._Dialog.GetFirst(); node; node = node->next) {
            CDialogEvent *event = node->info;
            if (event->_uniqueID != uniqueID)
                continue;
            event->_bNetMessageSent = false;
            // The fire team says one thing at a time: all its dialogs hear of this one
            for (auto *other = _OngoingDialogList.GetFirst(); other; other = other->next) {
                if (other->info->_cFireTeam == dialog._cFireTeam) {
                    if (other->info->_PlayingCinematicID != -1)
                        return true;
                    other->info->_PlayingCinematicID = uniqueID;
                }
            }
            if (!event->_pCinData && !LoadCinematicData(event, true))
                return true;
            event->_pCinData->Finish();
            if (!event->IsLoaded())
                event->Load();
            SetupIncidentalCinematic(event);
            dialog._Dialog.Remove(node);
            return true;
        }
    }
    return false;
}

void CCinematicManager::QueueCinematic(CCinematic *pNewCine) {
    _LoadingCinematics.Append(pNewCine);
}

void CCinematicManager::KillCinematic(int uniqueID) {
    if (CCinematic *cinematic = FindPlayingOrQueuedCinematic(uniqueID, nullptr))
        cinematic->Kill();
}

void CCinematicManager::KillAllCinematics() {
    for (auto *node = _NowPlayingCinematics.GetFirst(); node; node = node->next)
        node->info->Kill();
    for (auto *node = _QueuedCinematics.GetFirst(); node; node = node->next)
        node->info->Kill();
}

void CCinematicManager::SetCineractiveMode(bool bMode) {
    if (!bMode && CScriptManager::Get()._bGameOver)
        return;
    if (bMode)
        EnableBorders(true, s_DefaultMovieColor, false, false);
    else
        DisableBorders(true);
    _bCineractiveMode = bMode;
    local_players::ForEach([&] { CHUDCmd::Get().SetCineractiveMode(bMode); });
}

bool CCinematicManager::Setup() {
    _bCineractiveMode = false;
    return true;
}

void CCinematicManager::Cleanup() {
    CCinematicData::FinishAll();
    if (_CommonCIN)
        _CommonCIN->Release();
    _CommonCIN = nullptr;
    if (_ChapterCIN)
        _ChapterCIN->Release();
    _ChapterCIN = nullptr;
    _CommonTOC.SetCount(0);
    _ChapterTOC.SetCount(0);
    CSoundEngine::Get().FreeSoundBank(CRC("common"));
    CSoundEngine::Get().FreeSoundBank(CRC("cinematic"));
    delete[] static_cast<char *>(_CommonSoundData);
    _CommonSoundData = nullptr;
    delete[] static_cast<char *>(_ChapterSoundData);
    _ChapterSoundData = nullptr;
    delete[] _SldRuleIdle;
    _SldRuleIdle = nullptr;
    delete[] _SldRuleTrigger;
    _SldRuleTrigger = nullptr;
    delete[] _CivRuleIdle;
    _CivRuleIdle = nullptr;
    delete[] _CivRuleTrigger;
    _CivRuleTrigger = nullptr;
    _SldRuleIdleCount = _SldRuleTriggerCount = _CivRuleIdleCount = _CivRuleTriggerCount = 0;
    delete[] _OngoingDesc;
    _OngoingDesc = nullptr;
    _KillCam->Cleanup();
    _NowPlayingCinematics.DeleteAll();
    _QueuedCinematics.DeleteAll();
    _LateKillCinematics.DeleteAll();
    _LoadingCinematics.DeleteAll();
    _DeadCinematics.DeleteAll();
    _OngoingDialogList.DeleteAll();
    _uniqueIDCounter = 0;
    _soldiersInCinematicSpace = 0;
    _BlackoutFrames = 0;
    _bIsDarkened = false;
    _DarknessLevel = 0;
    _Border = 0.0f;
    _BorderDelta = 0.0f;
    _Fade = 0.0f;
    _FadeTime = 0.0f;
    _fDarkenTime = 0.0f;
    COngoingDialog::SetMaxID(0);
}

bool CCinematicManager::AreAnyCinematicsPlaying() {
    return _NowPlayingCinematics.GetCount() > 0;
}

bool CCinematicManager::AreAnyCinematicsPlayingWithName(CRC cCinematic) {
    return FindPlayingOrQueuedCinematic(cCinematic,
            nullptr) == nullptr;  // the original's answer: true when there is none
}

bool CCinematicManager::IsDone(int uniqueID) {
    return FindPlayingOrQueuedCinematic(uniqueID, nullptr) == nullptr;
}

CCinematic *CCinematicManager::FindPlayingCinematic(int uniqueID) {
    return FindIn(_NowPlayingCinematics, &CCinematic::_uniqueID, uniqueID);
}

void CCinematicManager::RemoveCinematic(CCinematic *pRemove) {
    _NowPlayingCinematics.Remove(pRemove);
}

bool CCinematicManager::PlayingOrQueuedCinematicExists(CRC cCinematic) const {
    return FindIn(_NowPlayingCinematics, &CCinematic::_Name, cCinematic)
            || FindIn(_QueuedCinematics, &CCinematic::_Name, cCinematic)
            || FindIn(_LoadingCinematics, &CCinematic::_Name, cCinematic);
}

CCinematic *CCinematicManager::FindPlayingOrQueuedCinematic(CRC cCinematic, ZeroList<CCinematic *> **pListWeAreIn) {
    for (auto *list : {&_NowPlayingCinematics, &_QueuedCinematics, &_LoadingCinematics}) {
        if (CCinematic *cinematic = FindIn(*list, &CCinematic::_Name, cCinematic)) {
            if (pListWeAreIn)
                *pListWeAreIn = list;
            return cinematic;
        }
    }
    return nullptr;
}

CCinematic *CCinematicManager::FindPlayingOrQueuedCinematic(int uniqueID, ZeroList<CCinematic *> **pListWeAreIn) {
    for (auto *list : {&_NowPlayingCinematics, &_QueuedCinematics, &_LoadingCinematics}) {
        if (CCinematic *cinematic = FindIn(*list, &CCinematic::_uniqueID, uniqueID)) {
            if (pListWeAreIn)
                *pListWeAreIn = list;
            return cinematic;
        }
    }
    return nullptr;
}

bool CCinematicManager::WasCinematicKilled(int uniqueID) {
    for (auto *node = _DeadCinematics.GetFirst(); node; node = node->next) {
        if (node->info->_uniqueID == uniqueID)
            return node->info->_bWasKilled;
    }
    return false;
}

bool CCinematicManager::DidCinematicPlayAnything(int uniqueID) {
    for (auto *node = _DeadCinematics.GetFirst(); node; node = node->next) {
        if (node->info->_uniqueID == uniqueID)
            return node->info->_bPlayedAnything;
    }
    return false;
}

bool CCinematicManager::IsPaused(int uniqueID) {
    return false;
}

bool CCinematicManager::TriggerEvent(CRC cEvent) {
    bool found = false;
    for (auto *node = _NowPlayingCinematics.GetFirst(); node; node = node->next) {
        if (node->info->TriggerEvent(cEvent))
            found = true;
    }
    return found;
}

void CCinematicManager::DisableKillCam(bool bDisable) {
    _KillCam->_bDisabled = bDisable;
}

bool CCinematicManager::IsKillCamPlaying() {
    return _KillCam->_DeadGuys.GetCount() > 0;
}

bool CCinematicManager::IsKillCamPlayingOrAboutToPlay() {
    return _KillCam->_DeadGuys.GetCount() > 0 || _KillCam->_pPairsToAdd.GetCount() > 0;
}

void CCinematicManager::UpdateOngoing(float dt) {
    for (auto *node = _OngoingDialogList.GetFirst(); node;) {
        auto *next = node->next;
        COngoingDialog *dialog = node->info;
        dialog->Update(dt);
        if (dialog->_Dialog.GetCount() == 0) {
            _OngoingDialogList.Remove(node);
            delete dialog;
        }
        node = next;
    }
}

void CCinematicManager::UpdateLoading(float dt) {
    CCinematicData::TickAll();
    for (auto *node = _LoadingCinematics.GetFirst(); node;) {
        auto *next = node->next;
        CCinematic *cinematic = node->info;
        if (cinematic->_pCinData->_bDone) {
            (cinematic->GetIncidental() ? _QueuedCinematics : _NowPlayingCinematics).Append(cinematic);
            _LoadingCinematics.Remove(node);
        }
        node = next;
    }
}

void CCinematicManager::UpdateNowPlaying(float dt) {
    for (auto *node = _NowPlayingCinematics.GetFirst(); node;) {
        CCinematic *cinematic = node->info;
        cinematic->Update(dt);
        auto *next = node->next;  // cinematics that the update started play in this frame already
        if (cinematic->_bIsDone && !cinematic->_bParentWaiting) {
            _NowPlayingCinematics.Remove(node);
            CIncidentalCinematic *incidental = cinematic->GetIncidental();
            if (incidental && incidental->_pSetup->_LateKill > 0)
                _LateKillCinematics.Append(cinematic);
            else
                delete cinematic;
        }
        node = next;
    }
}

void CCinematicManager::UpdateQueued(float dt) {
    CCore *viewed = CHUDCmd::Get()._pViewedCore;
    CAISoldier *viewedSoldier = viewed ? viewed->GetAISoldier() : nullptr;
    CAITeam *viewedTeam = viewedSoldier && viewedSoldier->GetTeam() ? viewedSoldier->GetTeam()->GetRoot() : nullptr;
    ZeroList<CCinematic *>::Node *next;
    for (auto *node = _QueuedCinematics.GetFirst(); node; node = next) {
        next = node->next;
        CCinematic *queued = node->info;
        if (queued->_bIsDone || queued->_bKilled) {
            _QueuedCinematics.Remove(node);
            delete queued;
            continue;
        }
        CIncidentalCinematic *cinematic = queued->GetIncidental();
        if (!cinematic)
            continue;
        const CIncidentalCinematicSetup &setup = *cinematic->_pSetup;
        CAITeam *rootTeam = setup._pRoot ? setup._pRoot->_LastRootTeam.GetAITeam() : nullptr;
        if ((setup._bWaitForPlayerOnRoot && setup._pRoot != viewed)
                || (setup._bWaitForPlayerOnTeam && rootTeam != viewedTeam))
            continue;
        if (cinematic->IsLoaded() && (!cinematic->AreActorsIdle() || (!setup._bPriority && cinematic->AreActorsBusy())
                || (setup._bNoThreatTrigger && cinematic->AreActorsThreatened())))
            continue;
        if (setup._bWaitForPlayerOnRoot || setup._bWaitForPlayerOnTeam) {
            // Started by the player's own machine: the order goes through the network and comes back
            if (!CReplayManager::Get()._pPlaybackData && !cinematic->_bNetMessageSent) {
                CNetCommands::Get().SendCinematic(cinematic->_uniqueID);
                cinematic->_bNetMessageSent = true;
            }
            continue;
        }
        SetupIncidentalCinematic(cinematic);
        next = node->next;  // it may have come back to the end of the queue
        _QueuedCinematics.Remove(node);
    }
}

void CCinematicManager::UpdateLateKill(float dt) {
    ZeroList<CCinematic *>::Node *next;
    for (auto *node = _LateKillCinematics.GetFirst(); node; node = next) {
        next = node->next;
        CIncidentalCinematic *cinematic = node->info->GetIncidental();
        if (!cinematic)
            continue;
        if (cinematic->_pSetup->_LateKill > 0) {
            cinematic->_pSetup->_LateKill--;
        } else {
            _LateKillCinematics.Remove(node);
            delete cinematic;
        }
    }
}

void CCinematicManager::Update(float dt) {
    _KillCam->Update(dt);
    UpdateLateKill(dt);
    UpdateLoading(dt);
    UpdateNowPlaying(dt);
    UpdateQueued(dt);
    UpdateOngoing(dt);
    UpdateFade(dt);
    UpdateBorders(dt);
}

void CCinematicManager::EffectsUpdate(float dt) {
    UpdateFade(dt);
    UpdateBorders(dt);
}

static void ResetPlayerCamera() {
    const CameraID current = g_CameraManager->_CameraStack[g_CameraManager->_StackIndex];
    CameraMain &camera = g_CameraManager->_CameraMain;
    camera._pFollowObject = nullptr;
    camera._FollowFactor = 0.0f;
    camera.SetCinematicZoom(0.0f, 0.0f);
    camera.RestoreLookatOffsets();
    camera.SetVerticalOffset(0.0f, 1.0f);
    CCore *viewed = CHUDCmd::Get()._pViewedCore;
    CAIVehicle *vehicle = viewed && viewed->_pActor ? viewed->_pActor->GetVehiclePtr() : nullptr;
    if (CHuman *human = viewed ? viewed->GetHuman() : nullptr) {
        g_CameraManager->SwitchGameplayViewTo(human, 0.0f);
    } else if (vehicle && vehicle->GetVehicle()) {
        g_HUDStateMachine->SetDefaultVehicleState();
        g_CameraManager->SwitchViewToVehicle(vehicle->GetVehicle());
    }
    if (current == CAMERA_ID_MAIN)
        camera.SetWorldMatrix(g_CameraManager->_pCamera[CAMERA_ID_MAIN]->_WorldMat);
    g_CameraManager->_CameraStack[4] = CAMERA_ID_NONE;
    g_CameraManager->DetermineStackIndex();
}

void CCinematicManager::ResetCameraValues() {
    local_players::ForEach(ResetPlayerCamera);
}

void CCinematicManager::EnableMotionBlur(float FadeTime) {
    XBMotionBlur::Get().Start(FadeTime);
}

void CCinematicManager::DisableMotionBlur(float FadeTime) {
    XBMotionBlur::Get().Stop(FadeTime);
}

void CCinematicManager::EnableInterfaces(bool bInterface) {
    ShowInterfaces(bInterface);
}

void CCinematicManager::EnableSepia() {
    XBMovieEffect::Get().Start(1.0f, s_DefaultMovieColor);
}

void CCinematicManager::DisableSepia() {
    XBMovieEffect::Get().Stop(0.0f);
}

void CCinematicManager::EnableBorders(bool bAnimate, ZeroColor MovieColor, bool bBlur, bool bSepia) {
    if (bAnimate) {
        _BorderDelta = 1.0f;
        const bool tinted = CScriptManager::Get()._bGameOver || bSepia;
        XBMovieEffect::Get().Start(1.0f, tinted ? MovieColor : ZeroColor(0));
        return;
    }
    _Border = 1.0f;
    if (bBlur)
        ZeroVideo::GetVideo()->_EnableGfx[0] = true;
    else
        XBMovieEffect::Get().Start(0.0f, MovieColor);
}

void CCinematicManager::DisableBorders(bool bAnimate) {
    if (bAnimate) {
        _BorderDelta = -1.0f;
        XBMovieEffect::Get().Stop(1.0f);
    } else {
        _Border = 0.0f;
        XBMovieEffect::Get().Stop(0.0f);
    }
    if (ZeroVideo *video = ZeroVideo::GetVideo())
        video->_EnableGfx[0] = false;
}

void CCinematicManager::UpdateBorders(float fDelta) {
    static bool s_bLast = false;  // the original's log has every step
    if (_bCineractiveMode != s_bLast) {
        s_bLast = _bCineractiveMode;
        trace::Call("CCinematicManager::UpdateBorders", "this->_bCineractiveMode", static_cast<std::int64_t>(s_bLast));
    }
    static bool s_bFirstTime = true;
    const ZeroTime &time = ZeroTime::GetSimTime();
    if (time.GetScale() > 0.0f)
        fDelta /= time.GetScale();
    // The first borders of all, in a mission's first five seconds, are there at once.
    if (s_bFirstTime && _BorderDelta > 0.0f && time.GetTime() < 5.0f) {
        fDelta *= 1000.0f;
        s_bFirstTime = false;
    }
    _Border += fDelta * _BorderDelta;
    if (_Border > 1.0f) {
        _Border = 1.0f;
        _BorderDelta = 0.0f;
    } else if (_Border < 0.0f) {
        _Border = 0.0f;
        _BorderDelta = 0.0f;
    }
}

void CCinematicManager::RenderBorders(ZeroCamera *pCamera) {
    if (_Border == 0.0f)
        return;
    const ZeroColor color(static_cast<uint32_t>(static_cast<unsigned char>(_Border * 255.0f)) << 24);
    const float width = pCamera->viewport.width2 * 2.0f, height = pCamera->viewport.height2 * 2.0f;
    const float h = _Border * 50.0f;
    ZeroVideo::GetVideo()->EasyScreenPoly(pCamera, 0.0f, 0.0f, width, h, color);
    ZeroVideo::GetVideo()->EasyScreenPoly(pCamera, 0.0f, height - h, width, h, color);
    XBVideo &video = *XBVideo::GetVideo();
    video.LeaveBlack(static_cast<int>(GetBorderShare() * static_cast<float>(video.GetPictureHeight())));
}

// Of the port: how much of the picture's height lies wholly under each of the two. While they come and go one can see through them, and on
// a display that is taller than 4:3 they don't reach the edges
float CCinematicManager::GetBorderShare() const {
    return _Border == 1.0f && !split_screen::IsActive() && XBVideo::GetVideo()->GetTall() == 1.0f ? 50.0f / 480.0f : 0.0f;
}

// How many of a picture's lines lie under the borders at the top, and as many at the bottom, so far from their edges that nothing of them
// comes out from there again: what shines, shines farthest, 1/25 of the height
int CCinematicManager::CountCoveredLines(int nHeight) const {
    return static_cast<int>(std::max(GetBorderShare() - 0.04f, 0.0f) * static_cast<float>(nHeight));
}

void CCinematicManager::SetInCinematicSpace(CAISoldier *pSoldier, bool bInSpace) {
    if (pSoldier && pSoldier->_bInCinematicSpace != bInSpace) {
        pSoldier->_bInCinematicSpace = bInSpace;
        _soldiersInCinematicSpace += bInSpace ? 1 : -1;
    }
}

void CCinematicManager::BlackoutCut() {
    _Fade = 1.0f;
    _FadeTime = 0.0f;
    _BlackoutFrames = 3;
}

void CCinematicManager::FadeIn(float fTime) {
    _FadeTime = fTime <= 0.0f ? 0.0001f : 0.0f - fTime;  // without a time it fades out: the original's
}

void CCinematicManager::FadeOut(float fTime) {
    _FadeTime = fTime <= 0.0f ? 0.0001f : fTime;
}

void CCinematicManager::FadeSet(float fFade) {
    if (0.0f <= fFade && fFade <= 1.0f) {
        _Fade = fFade;
        _FadeTime = 0.0f;
    }
}

void CCinematicManager::UpdateFade(float fDelta) {
    if (_BlackoutFrames > 0) {
        if (--_BlackoutFrames == 0) {
            _Fade = 0.0f;
            _FadeTime = 0.0f;
        }
        return;
    }
    if (_bIsDarkened) {
        _fDarkenTime -= fDelta;
        if (_fDarkenTime <= 0.0f)
            _bIsDarkened = false;
    }
    if (_FadeTime != 0.0f)
        _Fade += fDelta / _FadeTime;
    if (_Fade > 1.0f) {
        _Fade = 1.0f;
        _FadeTime = 0.0f;
    } else if (_Fade < 0.0f) {
        _Fade = 0.0f;
        _FadeTime = 0.0f;
    }
}

void CCinematicManager::Render(ZeroCamera *pCamera) {
    RenderFade(pCamera);
    RenderBorders(pCamera);
}

void CCinematicManager::RenderFade(ZeroCamera *pCamera) {
    if (_Fade == 0.0f && !_bIsDarkened)
        return;
    const auto alpha = _bIsDarkened ? _DarknessLevel : static_cast<unsigned char>(_Fade * 255.0f);
    ZeroVideo::GetVideo()->EasyScreenPoly(pCamera, 0.0f, 0.0f, pCamera->viewport.width2 * 2.0f,
            pCamera->viewport.height2 * 2.0f, ZeroColor(static_cast<uint32_t>(alpha) << 24));
}

void CCinematicManager::DarkenScreen(unsigned char alpha, float fTime) {
    _bIsDarkened = true;
    _fDarkenTime = fTime;
    _DarknessLevel = alpha;
}

CCinematicManager &CCinematicManager::Get() {
    return fsw::Once([]() -> auto & {
        static CCinematicManager manager;
        // The kill camera's own constructor asks for the manager and takes an ID.
        static bool first = true;
        if (first) {
            first = false;
            manager._KillCam = new CKillCam;
            manager._uniqueIDCounter = 0;
        }
        return manager;
    });
}

TMovePosture CCinematicManager::GetSoldierMove(CRC cMove) {
    switch (cMove.crc) {
    case 0x39d9ee00: return MOVE_TELEPORT;
    case 0x6a06a51f: return MOVE_TELEPORT_DROP_BODY;
    case 0x74487fb1: return MOVE_RSH;
    case 0xef746c70: return MOVE_RSH_SIGHT;
    case 0x8b188da5: return MOVE_RUN;
    case 0x685f4cb7: case 0x4938d014: return static_cast<TMovePosture>(CIV_MOVE_COVER);
    default: return MOVE_WLK;  // 0xd267e1c8
    }
}

TIdlePosture CCinematicManager::GetSoldierIdle(CRC cIdle) {
    switch (cIdle.crc) {
    case 0xc83e64d7: return CIV_IDLE_KNL;
    case 0x4d6a61c9: return IDLE_KNL_MAP;
    case 0x2761cbeb: return IDLE_STD_SIGHT_OC;
    case 0x02d98767: return IDLE_STD_RADIO_LISTEN;
    case 0x1274ee2a: return IDLE_KNL_RADIO_LISTEN;
    case 0x3e0c7702: return IDLE_STD_ATTN;
    case 0x9939fdfc: return IDLE_RECOVER;
    case 0x7f3b8ed4: return IDLE_FIX_MID;
    case 0x8e0de400: return IDLE_STD_SIGHT_OC_R;
    case 0xa346c12a: return IDLE_KNL_SIGHT_OC_L;
    case 0xe6842065: return IDLE_STD;
    case 0xe317c4b8: return CIV_IDLE_STD_SORROW;
    case 0xcff3bf14: return IDLE_KNL_RADIO;
    case 0xd3d9ba50: return IDLE_KNL_SIGHT_OC_R;
    case 0xe4da1f7b: return IDLE_STD_RADIO;
    case 0xf605281c: return IDLE_KNL_SIGHT_OC;
    case 0xf59b892f: return IDLE_AID;
    case 0xfe929f7a: return IDLE_STD_SIGHT_OC_L;
    default: return IDLE_KNL;  // 0xe92827db; a civilian's CIV_IDLE_CWR
    }
}

CCinematic *CCinematicManager::RecreateByType(CBitStream *pStream, bool bFinishLoading) {
    const auto setup = [] {
        return new CIncidentalCinematicSetup(nullptr, CRC(), false, true, false, false, false, false, false, false,
                false,
                false, false, -1.0f, false, 0, false);
    };
    CCinematic *cinematic = nullptr;
    switch (pStream->ReadBits(8)) {
    case INCIDENTAL_LOADSAVE: cinematic = new CIncidentalCinematic(setup()); break;
    case IDLE_LOADSAVE:
        cinematic = new CIdleCinematic(setup(), 0.0f, 0.0f, IDLE_CHOOSE_RANDOM_NO_REPEATS, 0);
        break;
    case ENTEREXIT_LOADSAVE: cinematic = new CVehicleEnterExitCinematic; break;
    case ANIMSET_LOADSAVE: cinematic = new CEventAnimSet; break;
    case DIALOGEVENT_LOADSAVE: cinematic = new CDialogEvent(setup()); break;
    default: return nullptr;
    }
    cinematic->LoadSave(pStream, LSP_TYPE_LOAD);
    CIncidentalCinematic *incidental = cinematic->GetIncidental();
    LoadCinematicData(cinematic, incidental && incidental->_pSetup->_bChapterSpecific);
    if (bFinishLoading && cinematic->_pCinData)
        cinematic->_pCinData->Finish();
    return cinematic;
}

void CCinematicManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE: TypeSave(pStream); break;
    case LSP_TYPE_LOAD: TypeLoad(pStream); break;
    case LSP_SAVE: Save(pStream); break;
    case LSP_LOAD: Load(pStream); break;
    default: break;
    }
}

void CCinematicManager::TypeSave(CBitStream *pStream) {
    for (const auto *list : {&_NowPlayingCinematics, &_QueuedCinematics, &_LoadingCinematics}) {
        pStream->WriteBits(list->GetCount() & 0xff, 8);
        for (auto *node = list->GetFirst(); node; node = node->next) {
            pStream->WriteBits(node->info->_LoadSaveType, 8);
            node->info->LoadSave(pStream, LSP_TYPE_SAVE);
        }
    }
    pStream->WriteBits(_DeadCinematics.GetCount() & 0xffff, 16);
    for (auto *node = _DeadCinematics.GetFirst(); node; node = node->next) {
        pStream->WriteCRC(node->info->_cName);
        pStream->WriteBit(node->info->_bWasKilled);
        pStream->WriteBit(node->info->_bPlayedAnything);
        pStream->WriteBits(node->info->_uniqueID & 0xffff, 16);
    }
    pStream->WriteBits(_OngoingDialogList.GetCount() & 0xffff, 16);
    for (auto *node = _OngoingDialogList.GetFirst(); node; node = node->next) {
        pStream->WriteCRC(node->info->_cFireTeam);
        pStream->WriteF32(node->info->_fMinStateTime);
        pStream->WriteF32(node->info->_fMinDelay);
        node->info->TypeSave(pStream);
    }
    pStream->WriteBits(COngoingDialog::GetMaxID() & 0xffff, 16);
}

void CCinematicManager::TypeLoad(CBitStream *pStream) {
    for (auto *list : {&_NowPlayingCinematics, &_QueuedCinematics, &_LoadingCinematics}) {
        for (int count = pStream->ReadBits(8); count > 0; count--)
            list->Append(RecreateByType(pStream, list != &_LoadingCinematics));
    }
    for (int count = pStream->ReadBits(16); count > 0; count--) {
        auto *grave = new CCinematicGrave;
        grave->_cName = pStream->ReadCRC();
        grave->_bWasKilled = pStream->ReadBit();
        grave->_bPlayedAnything = pStream->ReadBit();
        grave->_uniqueID = pStream->ReadBits(16);
        _DeadCinematics.Append(grave);
    }
    for (int count = pStream->ReadBits(16); count > 0; count--) {
        const CRC fireTeam = pStream->ReadCRC();
        const float minStateTime = pStream->ReadF32();
        const float minDelay = pStream->ReadF32();
        auto *dialog = new COngoingDialog(fireTeam, minStateTime, minDelay);
        dialog->TypeLoad(pStream);
        _OngoingDialogList.Append(dialog);
    }
    COngoingDialog::SetMaxID(pStream->ReadBits(16));
}

void CCinematicManager::Save(CBitStream *pStream) {
    pStream->WriteBit(_bSetInvincible);
    pStream->WriteBit(_bCineractiveMode);
    pStream->WriteBit(_bCinematicDebug);
    pStream->WriteBit(_bEnableAnimations);
    pStream->WriteBits(_uniqueIDCounter & 0xffff, 16);
    pStream->WriteBits(_soldiersInCinematicSpace & 0xff, 8);
    pStream->WriteF32(_Border);
    pStream->WriteF32(_BorderDelta);
    pStream->WriteF32(_Fade);
    pStream->WriteF32(_FadeTime);
    pStream->WriteBit(_bIsDarkened);
    pStream->WriteBits(_DarknessLevel, 8);
    pStream->WriteF32(_fDarkenTime);
    pStream->WriteBit(_bCineractiveMode);
    LoadSavePtrs(*this, pStream, LSP_SAVE);
}

void CCinematicManager::Load(CBitStream *pStream) {
    CCinematicData::LoadSaveExpressions();
    _bSetInvincible = pStream->ReadBit();
    _bCineractiveMode = pStream->ReadBit();
    _bCinematicDebug = pStream->ReadBit();
    _bEnableAnimations = pStream->ReadBit();
    _uniqueIDCounter = pStream->ReadBits(16);
    _soldiersInCinematicSpace = pStream->ReadBits(8);
    _Border = pStream->ReadF32();
    _BorderDelta = pStream->ReadF32();
    _Fade = pStream->ReadF32();
    _FadeTime = pStream->ReadF32();
    _bIsDarkened = pStream->ReadBit();
    _DarknessLevel = static_cast<unsigned char>(pStream->ReadBits(8));
    _fDarkenTime = pStream->ReadF32();
    _bCineractiveMode = pStream->ReadBit();
    if (_bCineractiveMode)
        local_players::ForEach([] { CHUDCmd::Get().SetCineractiveMode(true); });
    LoadSavePtrs(*this, pStream, LSP_LOAD);
}

int CCinematicManager::GetUniqueID() {
    return _uniqueIDCounter++;  // inlined
}

bool CCinematicManager::IsCineractiveMode() {
    return _bCineractiveMode;  // inlined
}

void CCinematicManager::Continue(int uniqueID) {}

void CCinematicManager::Pause(int uniqueID) {}

void CCinematicManager::SetCinematicDebug(bool value) {
    _bCinematicDebug = value;  // inlined
}

void CCinematicManager::EnableAnimations(bool value) {
    _bEnableAnimations = value;  // inlined
}

bool CCinematicManager::AreAnimationsEnabled() {
    return _bEnableAnimations;  // inlined
}

float CCinematicManager::GetFadeTime() {
    return _FadeTime;  // inlined
}

bool CCinematicManager::AreBordersDrawing() {
    return _Border != 0.0f;  // inlined
}

bool CCinematicManager::AreBordersFullOpen() {
    return _Border == 1.0f;  // inlined
}

ZeroID CCinematicManager::GetID() {
    return _zID;  // inlined
}

ZeroMsgGroup &CCinematicManager::GetMsgGroup() {
    return _MsgGroup;  // inlined
}

void CCinematicManager::ShowCinematicText() {
    UNPORTED("CCinematicManager::ShowCinematicText");  // inlined
}

int CCinematicManager::NumSoldiersInCinematicSpace() {
    return _soldiersInCinematicSpace;  // inlined
}

void CCinematicManager::AddOngoingDialog(COngoingDialog *pDialog) {
    _OngoingDialogList.Append(pDialog);  // inlined
}

void CCinematicManager::AddGrave(CCinematicGrave *pGrave) {
    _DeadCinematics.Append(pGrave);  // inlined
}

bool CCutscene::UsesCamera() {
    return true;
}

bool CCinematicManager::IsFading() {
    return _FadeTime != 0.0f;
}

CIncidentalCinematicSetup::CIncidentalCinematicSetup(CCore *pRoot, CRC cinematicCRC, bool bCinematicMode,
        bool bChapterSpecific, bool bWaitForPlayerOnTeam, bool bWaitForPlayerOnRoot, bool bForceCameraToRoot,
        bool bRestrictOrders, bool bInterruptOnOrder, bool bPriority, bool bLowPriority, bool bInterruptVO,
        bool bNoThreatTrigger, float fWaitForIdle, bool bAllowBoredom, char LateKill, bool bStartInstant)
    : _pRoot(pRoot), _cinematicCRC(cinematicCRC), _fWaitForIdle(fWaitForIdle), _LateKill(LateKill),
      _bCinematicMode(bCinematicMode), _bChapterSpecific(bChapterSpecific), _bWaitForPlayerOnTeam(bWaitForPlayerOnTeam),
      _bWaitForPlayerOnRoot(bWaitForPlayerOnRoot), _bForceCameraToRoot(bForceCameraToRoot),
      _bRestrictOrders(bRestrictOrders), _bInterruptOnOrder(bInterruptOnOrder), _bPriority(bPriority),
      _bLowPriority(bLowPriority), _bInterruptVO(bInterruptVO), _bNoThreatTrigger(bNoThreatTrigger),
      _bAllowBoredom(bAllowBoredom), _bStartInstant(bStartInstant) {}

}  // namespace fswth
