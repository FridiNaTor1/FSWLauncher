#include "fswth/sound/CSoundEngineXACT.h"

#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <vector>

#include "engine/platform/fs_util.h"
#include "fswth/import/ps2sound.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/prepared/level.h"
#include "fswth/prepared/sounds.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/xact.h"
#include "fswth/sound/CSoundBankXACT.h"
#include "fswth/sound/CSoundCueXACT.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundMap.h"
#include "fswth/sound/CSoundSourceXACT.h"
#include "fswth/sound/CSoundVoiceXACT.h"
#include "fswth/sound/CWaveBankXACT.h"
#include "fswth/utility/OS.h"

namespace fswth {

static const CSoundEnvironment s_akListenerEnvironments[26] = {
    {"Default", {-1000, -100, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f, 5000.0f}},
    {"Default2", {-10000, 0, 0.0f, 1.0f, 0.5f, -10000, 0.02f, -10000, 0.04f, 100.0f, 100.0f, 5000.0f}},
    {"Generic", {-1000, -100, 0.0f, 1.49f, 0.83f, -2602, 0.007f, 200, 0.011f, 100.0f, 100.0f, 5000.0f}},
    {"PaddedCell", {-1000, -6000, 0.0f, 0.17f, 0.1f, -1204, 0.001f, 207, 0.002f, 100.0f, 100.0f, 5000.0f}},
    {"Room", {-1000, -454, 0.0f, 0.4f, 0.83f, -1646, 0.002f, 53, 0.003f, 100.0f, 100.0f, 5000.0f}},
    {"BathRoom", {-1000, -1200, 0.0f, 1.49f, 0.54f, -370, 0.007f, 1030, 0.011f, 100.0f, 60.0f, 5000.0f}},
    {"LivingRoom", {-1000, -6000, 0.0f, 0.5f, 0.1f, -1376, 0.003f, -1104, 0.004f, 100.0f, 100.0f, 5000.0f}},
    {"StoneRoom", {-1000, -300, 0.0f, 2.31f, 0.64f, -711, 0.012f, 83, 0.017f, 100.0f, 100.0f, 5000.0f}},
    {"Auditorium", {-1000, -476, 0.0f, 4.32f, 0.59f, -789, 0.02f, -289, 0.03f, 100.0f, 100.0f, 5000.0f}},
    {"ConcertHall", {-1000, -500, 0.0f, 3.92f, 0.7f, -1230, 0.02f, -2, 0.029f, 100.0f, 100.0f, 5000.0f}},
    {"Cave", {-1000, 0, 0.0f, 2.91f, 1.3f, -602, 0.015f, -302, 0.022f, 100.0f, 100.0f, 5000.0f}},
    {"Arena", {-1000, -698, 0.0f, 7.24f, 0.33f, -1166, 0.02f, 16, 0.03f, 100.0f, 100.0f, 5000.0f}},
    {"Hangar", {-1000, -1000, 0.0f, 10.05f, 0.23f, -602, 0.02f, 198, 0.03f, 100.0f, 100.0f, 5000.0f}},
    {"CarpetedHallway", {-1000, -4000, 0.0f, 0.3f, 0.1f, -1831, 0.002f, -1630, 0.03f, 100.0f, 100.0f, 5000.0f}},
    {"Hallway", {-1000, -300, 0.0f, 1.49f, 0.59f, -1219, 0.007f, 441, 0.011f, 100.0f, 100.0f, 5000.0f}},
    {"StoneCorridor", {-1000, -237, 0.0f, 2.7f, 0.79f, -1214, 0.013f, 395, 0.02f, 100.0f, 100.0f, 5000.0f}},
    {"Alley", {-1000, -270, 0.0f, 1.49f, 0.86f, -1204, 0.007f, -4, 0.011f, 100.0f, 100.0f, 5000.0f}},
    {"Forest", {-1000, -3300, 0.0f, 1.49f, 0.54f, -2560, 0.162f, -613, 0.088f, 79.0f, 100.0f, 5000.0f}},
    {"City", {-1000, -800, 0.0f, 1.49f, 0.67f, -2273, 0.007f, -2217, 0.011f, 50.0f, 100.0f, 5000.0f}},
    {"Mountains", {-1000, -2500, 0.0f, 1.49f, 0.21f, -2780, 0.3f, -2014, 0.1f, 27.0f, 100.0f, 5000.0f}},
    {"Quarry", {-1000, -1000, 0.0f, 1.49f, 0.83f, -10000, 0.061f, 500, 0.025f, 100.0f, 100.0f, 5000.0f}},
    {"Plain", {-1000, -2000, 0.0f, 1.49f, 0.5f, -2466, 0.179f, -2514, 0.1f, 21.0f, 100.0f, 5000.0f}},
    {"Parkinglot", {-1000, 0, 0.0f, 1.65f, 1.5f, -1363, 0.008f, -1153, 0.012f, 100.0f, 100.0f, 5000.0f}},
    {"Sewerpipe", {-1000, -1000, 0.0f, 2.81f, 0.14f, 429, 0.014f, 648, 0.021f, 80.0f, 60.0f, 5000.0f}},
    {"Underwater", {-1000, -4000, 0.0f, 1.49f, 0.1f, -449, 0.007f, 1700, 0.011f, 100.0f, 100.0f, 5000.0f}},
    {"Preset NoReverb", {-10000, -10000, 0.0f, 1.0f, 1.0f, -10000, 0.0f, -10000, 0.0f, 0.0f, 0.0f, 5000.0f}},
};

CSoundEngine *CSoundEngineCreate() {
    return &CSoundEngineXACT::Get();
}

CSoundEngineXACT &CSoundEngineXACT::Get() {
    if (!CSoundEngine::_pInstance)
        CSoundEngine::_pInstance = new CSoundEngineXACT;
    return *static_cast<CSoundEngineXACT *>(CSoundEngine::_pInstance);
}

CSoundEngineXACT::CSoundEngineXACT() : _pDirectSound8(nullptr), _pXACTEngine(nullptr), _pEffectImageDesc(nullptr) {
    _nEnvironments = 26;
    _kI3DL2Listener = _kI3DL2ListenerSource = _kI3DL2ListenerTarget = s_akListenerEnvironments[_iEnvironment]._kI3DL2Reverb;
}

CSoundEngineXACT::~CSoundEngineXACT() {
    CSoundEngineXACT::Shutdown();
}

bool CSoundEngineXACT::Setup() {
    if (!SetupXACT())
        return false;
    AllocateVoices();
    AllocateSources();
    if (!CSoundEngine::Setup())
        return false;
    Update(0.0f);
    return true;
}

void CSoundEngineXACT::Shutdown() {
    ReleaseVoices();
    CSoundEngine::Shutdown();
    ReleaseSources();
    ShutdownXACT();
}

bool CSoundEngineXACT::SetEnvironment(int iEnvironment, bool bImmediate) {
    if (!CSoundEngine::SetEnvironment(iEnvironment, bImmediate))
        return false;
    _kI3DL2ListenerSource = _kI3DL2Listener;
    _kI3DL2ListenerTarget = s_akListenerEnvironments[_iEnvironment]._kI3DL2Reverb;
    return true;
}

bool CSoundEngineXACT::SetVariable(int lIndex, int lValue) {
    if (!_pXACTEngine || !CSoundEngine::SetVariable(lIndex, lValue))
        return false;
    const auto lock = _pXACTEngine->Lock();
    _pXACTEngine->SetVariable(static_cast<uint32_t>(lIndex), static_cast<uint16_t>(_alInteractiveVariables[lIndex]));
    return true;
}

bool CSoundEngineXACT::Pause(CSoundEngine::CATEGORY eCategory) {
    if (!CSoundEngine::Pause(eCategory))
        return false;
    if (_pXACTEngine) {
        const auto lock = _pXACTEngine->Lock();
        _pXACTEngine->GlobalPause(static_cast<uint32_t>(eCategory), true);
    }
    return true;
}

bool CSoundEngineXACT::Resume(CSoundEngine::CATEGORY eCategory) {
    if (!CSoundEngine::Resume(eCategory))
        return false;
    if (_pXACTEngine) {
        const auto lock = _pXACTEngine->Lock();
        _pXACTEngine->GlobalPause(static_cast<uint32_t>(eCategory), false);
    }
    return true;
}

bool CSoundEngineXACT::SetCategoryVolume(CSoundEngine::CATEGORY eCategory, float fVolume, float fTime) {
    if (!CSoundEngine::SetCategoryVolume(eCategory, fVolume, fTime))
        return false;
    const CCategoryVolume &volume = _akCategoryVolumes[eCategory == CATEGORY_ALL ? CATEGORY_MAX : eCategory];
    if (volume._fDeltaVolume == 0.0f)
        SetCategoryVolume(eCategory, CalcLogVolume(volume._fTargetVolume));
    return true;
}

bool CSoundEngineXACT::Update(float fDelta) {
    if (!_bInitialized)
        return true;
    UpdateListener(fDelta);
    UpdateCategories(fDelta, false);
    UpdateControllers(fDelta);
    UpdateSources(fDelta);
    UpdateCues(fDelta);
    if (_pXACTEngine) {
        const auto lock = _pXACTEngine->Lock();
        _pXACTEngine->DoWork();
    }
    UpdateNotifications(fDelta);
    sound_output::Frame();
    return true;
}

template <typename T>
static bool RemoveEntry(CSoundList<T *> &list, const T *pEntry) {
    for (auto *pNode = list.GetFirst(); pNode; pNode = pNode->next) {
        if (pNode->info == pEntry) {
            list.Remove(pNode);
            return true;
        }
    }
    return false;
}

// Sounds that have ended by themselves
void CSoundEngineXACT::UpdateNotifications(float fDelta) {
    if (!_pXACTEngine)
        return;
    for (XactNotification kNotification; _pXACTEngine->HasNotification();) {
        {
            const auto lock = _pXACTEngine->Lock();
            if (!_pXACTEngine->GetNotification(kNotification))
                return;
        }
        CSoundCueXACT *pCue = FindCue(kNotification.pSoundCue);
        if (!pCue || kNotification.eType != XACT_NOTIFICATION_STOP)
            continue;
        RemoveEntry<CSoundCue>(_kSoundCues, pCue);
        pCue->Stop(true);
        pCue->Release();
    }
}

static int Blend(int lFrom, int lTo, float fPart) {
    return static_cast<int>(static_cast<float>(lTo - lFrom) * fPart) + lFrom;
}

static float Blend(float fFrom, float fTo, float fPart) {
    return (fTo - fFrom) * fPart + fFrom;
}

// The room's echo changes within a second.
void CSoundEngineXACT::UpdateListener(float fDelta) {
    if (_bReverbUpdate) {
        _bReverbTransition = true;
        _fReverbTransition = 1.0f;
        _bReverbUpdate = false;
    }
    if (_bReverbTransition) {
        _fReverbTransition += fDelta;
        if (_fReverbTransition < 1.0f) {
            const _DSI3DL2LISTENER &a = _kI3DL2ListenerSource, &b = _kI3DL2ListenerTarget;
            const float t = _fReverbTransition;
            _kI3DL2Listener = {Blend(a.lRoom, b.lRoom, t), Blend(a.lRoomHF, b.lRoomHF, t),
                    Blend(a.flRoomRolloffFactor, b.flRoomRolloffFactor, t), Blend(a.flDecayTime, b.flDecayTime, t),
                    Blend(a.flDecayHFRatio, b.flDecayHFRatio, t), Blend(a.lReflections, b.lReflections, t),
                    Blend(a.flReflectionsDelay, b.flReflectionsDelay, t), Blend(a.lReverb, b.lReverb, t),
                    Blend(a.flReverbDelay, b.flReverbDelay, t), Blend(a.flDiffusion, b.flDiffusion, t),
                    Blend(a.flDensity, b.flDensity, t), Blend(a.flHFReference, b.flHFReference, t)};
        } else {
            _kI3DL2Listener = _kI3DL2ListenerTarget;
            _bReverbTransition = false;
            _fReverbTransition = 0.0f;
        }
        if (_pXACTEngine)
            _pXACTEngine->Post([p = _pXACTEngine, k = _kI3DL2Listener] { p->SetI3DL2Listener(k); });
    }
    if (_pXACTEngine) {
        const ZeroMatrix &m = _kListeners[0]._kMatrix;
        const ZeroVector3 front = m.front___, up = m.up___, at = m.posit___, v = _kListeners[0]._kVelocity;
        _pXACTEngine->Post([p = _pXACTEngine, front, up] {
            const float afFront[3] = {front.z, front.y, front.x}, afTop[3] = {up.z, up.y, up.x};
            p->SetListenerOrientation(afFront, afTop);
        });
        _pXACTEngine->Post([p = _pXACTEngine, at, v] {
            p->SetListenerPosition(at.z, at.y, at.x);
            p->SetListenerVelocity(v.z, v.y, v.x);
        });
    }
    CSoundEngine::UpdateListener(fDelta);
}

void CSoundEngineXACT::UpdateControllers(float fDelta) {
    CSoundEngine::UpdateControllers(fDelta);
}

void CSoundEngineXACT::UpdateCues(float fDelta) {
    for (auto it = _kSoundCues.GetHead(); it;) {
        CSoundCue *pCue = *it;
        ++it;
        if (pCue->IsDone() && RemoveEntry(_kSoundCues, pCue))
            pCue->Release();
    }
}

CSoundCueXACT *CSoundEngineXACT::FindCue(IXACTSoundCue *pXACTCue) const {
    for (auto *pNode = _kSoundCues.GetFirst(); pNode; pNode = pNode->next) {
        auto *pCue = static_cast<CSoundCueXACT *>(pNode->info);
        if (pCue->_pXACTSoundCue == pXACTCue)
            return pCue;
    }
    return nullptr;
}

// 1: no stream is left.
float CSoundEngineXACT::GetStreamLoad() const {
    if (!_pXACTEngine)
        return 0.0f;
    return static_cast<float>(_pXACTEngine->StreamsInUse()) * 0.03125f;
}

// 1: no memory is left, 0: a megabyte or more is free.
float CSoundEngineXACT::GetMemoryLoad() const {
    return 0.0f;
}

bool CSoundEngineXACT::AddWaveBank(CWaveBankXACT *pBank) {
    if (!pBank->_pXACTWaveBank) {
        pBank->Release();
        return false;
    }
    _kWaveBanks.Append(pBank);
    return true;
}

// Without data: a file of the loaded level.
bool CSoundEngineXACT::RegisterWaveBank(const char *pszName, void *pData, int lDataSize) {
    if (!_pXACTEngine)
        return false;
    if (!pData || !lDataSize) {
        char szFilename[260];
        std::snprintf(szFilename, sizeof szFilename, "%s.xwb", pszName);
        if (IsHarddiskFile(szFilename) || IsDVDFile(szFilename))
            return false;
        const ZeroFile kFile(szFilename, "rb");  // the data stays the level's
        if (!kFile)
            return false;
        pData = kFile.GetBuffer();
        lDataSize = kFile.Size();
    }
    return pData && lDataSize && AddWaveBank(new CWaveBankXACT(pszName, pData, static_cast<unsigned int>(lDataSize), false));
}

// "-hd" and "-dvd" banks and ones with a path are read while they play. (The console copied the "-hd" ones to its hard
// disk first.)
bool CSoundEngineXACT::LoadWaveBank(const char *pszName, int lBufferSizeInMiliseconds, uint32_t lFileOffset) {
    if (!_pXACTEngine)
        return false;
    const bool bPath = std::strchr(pszName, '\\') || std::strchr(pszName, '/');
    char szFilename[260];
    if (bPath)
        std::snprintf(szFilename, sizeof szFilename, "%s", pszName);
    else
        std::snprintf(szFilename, sizeof szFilename, "%sAudio\\%s.xwb", g_DataPath, pszName);
    if (bPath || IsHarddiskFile(szFilename) || IsDVDFile(szFilename)) {
        std::FILE *pFile = files::Open(szFilename);
        if (!pFile)
            return false;
        auto *pBank = new CWaveBankXACT(pszName, nullptr, 0, false);
        pBank->SetupStream(pFile, static_cast<int>(lFileOffset), lBufferSizeInMiliseconds);
        return AddWaveBank(pBank);
    }
    std::vector<unsigned char> kData;
    if (!files::Read(szFilename, kData) || kData.empty())
        return false;
    auto *pData = new unsigned char[kData.size()];
    std::memcpy(pData, kData.data(), kData.size());
    return AddWaveBank(new CWaveBankXACT(pszName, pData, static_cast<unsigned int>(kData.size()), true));
}

bool CSoundEngineXACT::LoadSoundBank(const char *pszName) {
    char szFilename[260];
    std::snprintf(szFilename, sizeof szFilename, "D:\\Audio\\%s.xsb", pszName);
    std::vector<unsigned char> kData;
    if (!_pXACTEngine || !files::Read(szFilename, kData) || kData.size() < sizeof(CXACTSoundbankHeader))
        return false;
    auto *pData = new unsigned char[kData.size()];
    std::memcpy(pData, kData.data(), kData.size());
    return AddSoundBank(new CSoundBankXACT(CRC(pszName), pData, static_cast<unsigned int>(kData.size()), true));
}

bool CSoundEngineXACT::AddSoundBank(CSoundBankXACT *pBank) {
    if (!pBank->_pXACTSoundBank) {
        pBank->Release();
        return false;
    }
    pBank->GenerateCueTable();
    _kSoundBanks.Append(pBank);
    return true;
}

bool CSoundEngineXACT::RegisterSoundBank(void *pData, int lDataSize) {
    if (!_pXACTEngine || lDataSize < static_cast<int>(sizeof(CXACTSoundbankHeader)) || std::memcmp(pData, "SDBK", 4))
        return false;
    const char *pszName = static_cast<CXACTSoundbankHeader *>(pData)->_szName;
    return AddSoundBank(new CSoundBankXACT(CRC(pszName), pData, static_cast<unsigned int>(lDataSize), false));
}

std::vector<XactWave> WavesOf(const std::vector<import::Ps2Wave> &kFrom) {
    std::vector<XactWave> kTo;
    for (const import::Ps2Wave &w : kFrom) {
        XactWave k;
        k.dwFormat = XactWave::SPU | (w.interleave ? 2u : 1u) << 2 | w.rate << 5;
        k.dwOffset = w.offset;
        k.dwSize = w.size;
        k.dwInterleave = w.interleave;
        kTo.push_back(k);
    }
    return kTo;
}

bool CSoundEngineXACT::LoadPs2Sounds(const char *pszName) {
    char szList[64], szArchive[64];
    std::snprintf(szList, sizeof szList, "Audio\\%s.mma", pszName);
    std::snprintf(szArchive, sizeof szArchive, "Bolt\\%s.BLT", pszName);
    std::error_code kError;
    const std::filesystem::path kArchive = files::Resolve(szArchive);
    const uint64_t uArchive = std::filesystem::file_size(kArchive, kError);
    if (!_pXACTEngine || kError)
        return false;
    import::Ps2Sounds kSounds;
    std::string strError;
    std::vector<unsigned char> kList;
    const bool bList = files::Read(szList, kList);
    bool bRead = false;
    if (std::ifstream kReady(files::DataFolder() / prepared::fileName(szList), std::ios::binary); kReady && g_bUsePrepared) {
        const fsw::prepared::Source kSource = prepared::identifySounds(kList, uArchive);
        bRead = prepared::readSounds(kReady, bList ? &kSource : nullptr, uArchive, kSounds);
    }
    if (!bRead && !bList)
        return false;
    if (MMI::BOLTLib *pArchive = nullptr; !bRead && MMI::OpenBOLTLib(&pArchive, MMI::DefaultBOLTProcs(), fsw::pathToUtf8(kArchive))) {
        bRead = import::ReadPs2Sounds(kList, pArchive, kSounds, &strError);
        MMI::CloseBOLTLib(&pArchive);
    }
    std::FILE *pFile = bRead ? files::Open(szArchive) : nullptr;
    if (!pFile) {
        std::fprintf(stderr, "%s: %s\n", szList, strError.c_str());
        return false;
    }
    {
        const auto lock = _pXACTEngine->Lock();
        for (const bool bStream : {false, true}) {
            const char *pszBank = bStream ? import::Ps2Sounds::STREAM : import::Ps2Sounds::MEMORY;
            AddWaveBank(new CWaveBankXACT(pszBank, _pXACTEngine->RegisterWaves(pszBank,
                    WavesOf(bStream ? kSounds.streamWaves : kSounds.memoryWaves), bStream ? std::vector<uint8_t>() : std::move(kSounds.memory),
                    bStream ? pFile : nullptr)));
        }
    }
    for (const std::vector<uint8_t> *pBank : {&kSounds.speech, &kSounds.sounds}) {
        auto *pData = new unsigned char[pBank->size()];
        std::memcpy(pData, pBank->data(), pBank->size());
        AddSoundBank(new CSoundBankXACT(CRC(pBank == &kSounds.speech ? "speech" : "ps2"), pData, static_cast<unsigned int>(pBank->size()), true));
    }
    return true;
}

void CSoundEngineXACT::AllocateVoices() {
    if (_bSoundDisabled)
        return;
    static constexpr struct { SOUNDSOURCETYPE eType; int nVoices; } VOICES[] = {
        {SOUNDSOURCETYPE_MULTICHANNEL, 1}, {SOUNDSOURCETYPE_2D, 4}, {SOUNDSOURCETYPE_3D, 32}};
    for (const auto &kKind : VOICES) {
        for (int i = 0; i < kKind.nVoices; i++) {
            auto *pVoice = new CSoundVoiceXACT(kKind.eType);
            if (!pVoice->Setup()) {
                pVoice->Release();
                break;
            }
            _kSoundVoices.Append(pVoice);
        }
    }
}

void CSoundEngineXACT::AllocateSources() {
    _kPassiveSoundSources.Append(new CSoundSourceXACT(SOUNDSOURCETYPE_MULTICHANNEL));
    for (int i = 0; i < 4; i++)
        _kPassiveSoundSources.Append(new CSoundSourceXACT(SOUNDSOURCETYPE_2D));
    for (int i = 0; i < 64; i++)
        _kPassiveSoundSources.Append(new CSoundSourceXACT(SOUNDSOURCETYPE_3D));
}

void CSoundEngineXACT::SetCategoryVolume(CSoundEngine::CATEGORY eCategory, int lVolume) {
    if (!_pXACTEngine)
        return;
    const auto lock = _pXACTEngine->Lock();
    _pXACTEngine->SetCategoryVolume(static_cast<uint32_t>(eCategory), lVolume);
}

// For when all are in use: it takes everything and plays nothing.
CSoundSource *CSoundEngineXACT::CreateEmptySource() {
    return new CSoundSourceXACT(SOUNDSOURCETYPE_NONE);
}

bool CSoundEngineXACT::IsHarddiskFile(const char *pszFilename) const {
    char szName[260];
    int i = 0;
    for (; pszFilename[i] && i < 259; i++)
        szName[i] = str::Lower(pszFilename[i]);
    szName[i] = 0;
    return !(szName[0] == 't' && szName[1] == ':') && std::strstr(szName, "-hd.");
}

bool CSoundEngineXACT::IsDVDFile(const char *pszFilename) const {
    char szName[260];
    int i = 0;
    for (; pszFilename[i] && i < 259; i++)
        szName[i] = str::Lower(pszFilename[i]);
    szName[i] = 0;
    return (szName[0] == 't' && szName[1] == ':') || std::strstr(szName, "-dvd.");
}

bool CSoundEngineXACT::IsMemFile(const char *pszFilename) const {
    char szName[260];
    int i = 0;
    for (; pszFilename[i] && i < 259; i++)
        szName[i] = str::Lower(pszFilename[i]);
    szName[i] = 0;
    return std::strstr(szName, "-mem.");
}

bool CSoundEngineXACT::SetupXACT() {
    if (!_pXACTEngine) {
        IXACTEngine::Parameters kParameters;
        kParameters.dwLookahead = 0;
        kParameters.dwMax2DVoices = 188;
        kParameters.dwMax3DVoices = 32;
        kParameters.dwMaxStreams = 32;
        kParameters.dwMaxNotifications = 256;
        _pXACTEngine = new IXACTEngine(kParameters);
        sound_output::Attach(_pXACTEngine);
    }
    _eSpeakerSetup = SPEAKER_STEREO;  // the console's own setting
    return true;
}

void CSoundEngineXACT::ShutdownXACT() {
    if (_pXACTEngine) {
        sound_output::Attach(nullptr);
        delete _pXACTEngine;
        _pXACTEngine = nullptr;
    }
    _eSpeakerSetup = SPEAKER_NONE;
}

// The sound chip and its effects are the mixer's own (runtime/xact_voice.h).
bool CSoundEngineXACT::SetupDirectSound() {
    return true;
}

// The original releases its DirectSound here; runtime/sound_output has the device.
void CSoundEngineXACT::ShutdownDirectSound() {}

IDirectSound *CSoundEngineXACT::GetDirectSound() const {
    return _pDirectSound8;
}

IXACTEngine *CSoundEngineXACT::GetXACTEngine() const {
    return _pXACTEngine;  // inlined
}

_DSEFFECTIMAGELOC &CSoundEngineXACT::GetEffectImageLoc() {
    return _kEffectImageLoc;  // inlined
}

_DSEFFECTIMAGEDESC *CSoundEngineXACT::GetEffectImageDesc() {
    return _pEffectImageDesc;  // inlined
}

const char *CSoundEngineXACT::GetEnvironmentName() const {
    return s_akListenerEnvironments[_iEnvironment]._pszName;
}

}  // namespace fswth
