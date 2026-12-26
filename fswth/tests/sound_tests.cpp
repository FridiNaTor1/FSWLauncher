// The sound runtime: a small bank made here; --data: every cue of every sound bank of FSW_TEST_TH_INSTALL is played
// (rendered, never heard).
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <mutex>
#include <random>
#include <thread>
#include <utility>
#include <vector>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/runtime/xact.h"
#include "fswth/sound/CAmbientSound.h"
#include "fswth/sound/CInteractiveMusic.h"
#include "fswth/sound/CPositionedAmbientSound.h"
#include "fswth/sound/CSoundBankXACT.h"
#include "fswth/sound/CSoundController.h"
#include "fswth/sound/CSoundCue.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "fswth/sound/CSoundMap.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/sound/XADPCM.h"
#include "import/leveldata.h"
#include "import/ps2sound.h"
#include "import/sound.h"
#include "interface/crc.h"
#include "import/wld.h"
#include "fswth/tests/installed.h"

using namespace fswth;

static int failures = 0;
#define CHECK(x) \
    do { \
        if (!(x)) { \
            std::cerr << __FILE__ << ":" << __LINE__ << ": " #x "\n"; \
            failures++; \
        } \
    } while (0)

using Bytes = std::vector<uint8_t>;

static void Put(Bytes &k, size_t nAt, uint32_t dwValue, size_t nSize) {
    if (k.size() < nAt + nSize)
        k.resize(nAt + nSize);
    for (size_t i = 0; i < nSize; i++)
        k[nAt + i] = uint8_t(dwValue >> 8 * i);
}

static void PutName(Bytes &k, size_t nAt, const char *psz) {
    if (k.size() < nAt + 16)
        k.resize(nAt + 16);
    std::memcpy(&k[nAt], psz, std::strlen(psz));
}

// "test": wave 0 a tone of a second, wave 1 a tone of half a second; 48 kHz, 16 bits, mono
static Bytes MakeWaveBank() {
    Bytes k;
    const uint32_t adwSize[2] = {96000, 48000};
    PutName(k, 0, "WBND");
    Put(k, 4, 3, 4);
    const uint32_t adwRegions[8] = {40, 40, 80, 48, 128, 0, 128, adwSize[0] + adwSize[1]};
    for (size_t i = 0; i < 8; i++)
        Put(k, 8 + 4 * i, adwRegions[i], 4);
    Put(k, 40, 0, 4);
    Put(k, 44, 2, 4);
    PutName(k, 48, "test");
    Put(k, 64, 24, 4);
    Put(k, 68, 64, 4);
    Put(k, 72, 4, 4);
    Put(k, 76, 0, 4);
    for (uint32_t i = 0, dwAt = 0; i < 2; dwAt += adwSize[i++]) {
        const uint32_t adwEntry[6] = {0, 0x80000000u | 48000u << 5 | 1u << 2, dwAt, adwSize[i], 0, 0};
        for (size_t n = 0; n < 6; n++)
            Put(k, 80 + 24 * i + 4 * n, adwEntry[n], 4);
    }
    for (uint32_t i = 0; i < (adwSize[0] + adwSize[1]) / 2; i++)
        Put(k, 128 + 2 * i, uint32_t(int(10000.0 * std::sin(i * 0.05))), 2);
    return k;
}

struct Event { uint32_t dwType, dwTime; uint8_t bFlags; uint16_t wLoops; Bytes kData; };
struct Sound { std::vector<Event> kEvents; uint16_t wVolume; uint8_t bFlags = 0; };

// Interactive cue 0 over all sounds when bInteractive; otherwise a cue per sound.
static Bytes MakeSoundBank(const std::vector<Sound> &kSounds, bool bInteractive) {
    const uint32_t dwSounds = uint32_t(kSounds.size()), dwCues = bInteractive ? 1 : dwSounds;
    Bytes k;
    PutName(k, 0, "SDBK");
    Put(k, 4, 11, 2);
    size_t nAt = 56 + 20 * size_t(dwCues + dwSounds);
    Put(k, 8, uint32_t(nAt), 4);
    PutName(k, nAt, "test");
    nAt += 16;
    Put(k, 28, dwSounds, 2);
    Put(k, 30, dwCues, 2);
    Put(k, 32, 0, 2);
    Put(k, 34, 1, 2);
    PutName(k, 40, "bank");
    for (uint32_t i = 0; i < dwCues; i++) {
        const size_t nCue = 56 + 20 * size_t(i);
        Put(k, nCue, bInteractive ? 8 : 0, 2);
        Put(k, nCue + 2, bInteractive ? 0xffff : i, 2);
        Put(k, nCue + 8, 0xffffffff, 4);
        Put(k, nCue + 16, 0, 4);
    }
    for (uint32_t i = 0; i < dwSounds; i++) {
        const size_t nSound = 56 + 20 * size_t(dwCues + i);
        Put(k, nSound, uint32_t(nAt), 4);
        Put(k, nSound + 4, kSounds[i].wVolume, 2);
        k[nSound + 8] = 1;
        k[nSound + 9] = 0xff;
        k[nSound + 11] = kSounds[i].bFlags;
        const size_t nTrack = nAt;
        nAt += 4;
        Put(k, nTrack, uint32_t(kSounds[i].kEvents.size()) | uint32_t(nAt) << 8, 4);
        for (const Event &e : kSounds[i].kEvents) {
            Put(k, nAt, e.dwType | e.dwTime << 8, 4);
            Put(k, nAt + 4, uint32_t(e.kData.size()) | uint32_t(e.bFlags) << 8 | uint32_t(e.wLoops) << 16, 4);
            k.insert(k.end(), e.kData.begin(), e.kData.end());
            nAt += 8 + e.kData.size();
        }
    }
    if (bInteractive) {
        const size_t nTable = nAt;
        Put(k, 56 + 8, uint32_t(nTable), 4);
        Put(k, nTable, dwSounds | 3u << 13 | 0x1fffu << 17, 4);
        for (uint32_t i = 0; i < dwSounds; i++) {
            Put(k, nTable + 4 + 8 * size_t(i), i, 4);
            Put(k, nTable + 8 + 8 * size_t(i), 100 * i, 2);
            Put(k, nTable + 10 + 8 * size_t(i), 100 * i + 99, 2);
        }
        nAt = nTable + 4 + 8 * size_t(dwSounds);
        Put(k, 36, uint32_t(nAt), 4);
        Put(k, nAt, dwSounds * (dwSounds + 1), 4);
        for (uint32_t i = 0; i < dwSounds * (dwSounds + 1); i++) {
            const size_t nRow = nAt + 4 + 24 * size_t(i);
            Put(k, nRow, 0x10, 2);
            Put(k, nRow + 4, 200, 2);
            Put(k, nRow + 6, 100, 2);
            Put(k, nRow + 20, 0, 4);
        }
    }
    return k;
}

static Bytes Words(std::initializer_list<uint32_t> kValues) {
    Bytes k;
    for (uint32_t dw : kValues)
        Put(k, k.size(), dw, 4);
    return k;
}

struct Player {
    IXACTEngine kEngine{IXACTEngine::Parameters()};
    std::vector<int16_t> kOut;
    // One step of the game; the loudest sample
    int Step() {
        kOut.resize(2 * 1584);
        kEngine.DoWork();
        kEngine.Render(kOut.data(), 1584);
        int iPeak = 0;
        for (int16_t s : kOut)
            iPeak = std::max(iPeak, std::abs(int(s)));
        return iPeak;
    }
    bool Notified(XACT_NOTIFICATION eType, uint32_t *pdwData = nullptr) {
        bool bFound = false;
        XactNotification k;
        while (kEngine.GetNotification(k))
            if (k.eType == eType) {
                bFound = true;
                if (pdwData)
                    *pdwData = k.dwData;
            }
        return bFound;
    }
};

static void TestAdpcm() {
    short asIn[64], asOut[64];
    unsigned char abBlock[36];
    for (int i = 0; i < 64; i++)
        asIn[i] = short(8000.0 * std::sin(i * 0.1));
    int iStep = 0;
    XADPCMEncodeMonoBlock(abBlock, asIn, &iStep);
    CHECK(XADPCMDecodeMonoBlock(asOut, abBlock));
    unsigned char abBad[36];
    std::memcpy(abBad, abBlock, sizeof abBad);
    abBad[2] = 89;
    short asSilent[64];
    CHECK(XADPCMDecodeMonoBlock(asSilent, abBad) && std::count(asSilent, asSilent + 64, 0) == 64);
    int iWorst = 0;
    for (int i = 8; i < 64; i++)
        iWorst = std::max(iWorst, std::abs(asIn[i] - asOut[i]));
    CHECK(iWorst < 1500);
}

static void TestCues() {
    const Bytes kWaves = MakeWaveBank();
    Player p;
    CHECK(p.kEngine.RegisterWaveBank(kWaves.data(), kWaves.size()));
    const std::vector<Sound> kSounds = {
        {{{0, 0, 0, 0, Words({0})}}, 0},                                            // a wave
        {{{0, 100, 0, 1, Words({1})}, {14, 300, 0, 0, Words({7, 0})}}, 0},          // later, looped once, with a marker
        {{{0, 0, 0, 0xffff, Words({1})}, {5, 200, 0x20, 10, Words({0xe7000000u, 500u << 8 | 1})}}, 0},  // endless, fades
        {{{12, 0, 0, 2, {}}, {0, 0, 0, 0, Words({1})}}, 0},                         // three passes
        {{{0, 0, 0, 0xffff, Words({0})}}, 0}, {{{0, 0, 0, 0xffff, Words({0})}}, 0, 2},  // the second without headroom
    };
    const Bytes kBank = MakeSoundBank(kSounds, false);
    IXACTSoundBank *pBank = p.kEngine.CreateSoundBank(kBank.data(), kBank.size());
    CHECK(pBank);
    if (!pBank)
        return;
    IXACTSoundSource *pSource = p.kEngine.CreateSoundSource(false);
    auto Play = [&](uint32_t dwCue) {
        p.Notified(XACT_NOTIFICATION_STOP);  // empties the queue
        IXACTSoundCue *pCue = nullptr;
        CHECK(pBank->Prepare(dwCue, 0, &pCue));
        for (XACT_NOTIFICATION e : {XACT_NOTIFICATION_START, XACT_NOTIFICATION_STOP, XACT_NOTIFICATION_MARKER})
            pCue->RegisterNotification(e);
        CHECK(pBank->Play(pCue, pSource, XACT_FLAG_PLAY_PREPARED));
        return pCue;
    };
    IXACTSoundBank::CueProperties k;
    CHECK(pBank->GetSoundCueProperties(0, k) && k.dwLength == 1000);
    CHECK(pBank->GetSoundCueProperties(1, k) && k.dwLength == 1100 && k.dwLoopCount == 1);
    CHECK(pBank->GetSoundCueProperties(2, k) && k.dwLength == 0xffffffff);

    IXACTSoundCue *pCue = Play(0);
    CHECK(p.Step() > 4500);
    CHECK(p.Notified(XACT_NOTIFICATION_START));
    CHECK(pSource->IsPlaying());
    int iSteps = 1;
    while (!p.Notified(XACT_NOTIFICATION_STOP) && iSteps < 100)
        p.Step(), iSteps++;
    CHECK(iSteps >= 31 && iSteps <= 33);
    CHECK(!pSource->IsPlaying());
    pCue->Stop(XACT_FLAG_AUTORELEASE);
    CHECK(pBank->kCues.empty());

    pCue = Play(1);
    CHECK(p.Step() == 0);
    iSteps = 1;
    uint32_t dwMarker = 0;
    while (!p.Notified(XACT_NOTIFICATION_MARKER, &dwMarker) && iSteps < 100)
        p.Step(), iSteps++;
    CHECK(iSteps == 10 && dwMarker == 7);
    while (!p.Notified(XACT_NOTIFICATION_STOP) && iSteps < 100)
        p.Step(), iSteps++;
    CHECK(iSteps >= 34 && iSteps <= 36);
    pCue->Stop(XACT_FLAG_AUTORELEASE);

    // The looped wave fades to -64 dB, pauses and stops at once.
    pCue = Play(2);
    CHECK(p.Step() > 4500);
    for (iSteps = 0; iSteps < 30; iSteps++)
        p.Step();
    const int iQuiet = p.Step();
    CHECK(iQuiet > 0 && iQuiet < 20);
    p.kEngine.GlobalPause(XACT_CATEGORY_ALL, true);
    p.Step();
    CHECK(p.Step() == 0);
    p.kEngine.GlobalPause(XACT_CATEGORY_ALL, false);
    p.Step();
    CHECK(p.Step() > 0);
    pCue->Stop(XACT_FLAG_STOP_IMMEDIATE | XACT_FLAG_AUTORELEASE);
    CHECK(p.kEngine.kActiveSounds.empty() && pBank->kCues.empty());

    pCue = Play(3);
    for (iSteps = 0; iSteps < 100 && !p.Notified(XACT_NOTIFICATION_STOP); iSteps++)
        p.Step();
    CHECK(iSteps >= 46 && iSteps <= 51);  // a loop starts again with the next frame of the game
    pCue->Stop(XACT_FLAG_AUTORELEASE);
    CHECK(pBank->kCues.empty());

    // 6 dB for the others, unless the sound says no
    int aiLoud[2] = {};
    for (uint32_t i = 0; i < 2; i++) {
        pCue = Play(4 + i);
        p.Step();
        aiLoud[i] = p.Step();
        pCue->Stop(XACT_FLAG_STOP_IMMEDIATE | XACT_FLAG_AUTORELEASE);
    }
    CHECK(aiLoud[1] > 9500 && std::abs(aiLoud[0] - int(0.50119f * float(aiLoud[1]))) <= 2);
    pSource->Release();
}

static void TestInteractive() {
    const Bytes kWaves = MakeWaveBank();
    const Event kLoop = {0, 0, 0, 0xffff, Words({0})};
    const Bytes kBank = MakeSoundBank({{{kLoop}, 0}, {{kLoop}, 0}, {{kLoop}, 0}}, true);
    Player p;
    p.kEngine.RegisterWaveBank(kWaves.data(), kWaves.size());
    IXACTSoundBank *pBank = p.kEngine.CreateSoundBank(kBank.data(), kBank.size());
    std::vector<uint32_t> kPlayed;
    p.kEngine.pfnLog = [&](const char *, const IXACTSoundCue *, uint32_t dwSound) { kPlayed.push_back(dwSound); };
    IXACTSoundCue *pCue = nullptr;
    CHECK(pBank->Play(0, nullptr, 0, &pCue));
    pCue->RegisterNotification(XACT_NOTIFICATION_STOP);
    for (int i = 0; i < 10; i++)
        p.Step();
    CHECK(kPlayed == std::vector<uint32_t>{0});
    p.kEngine.SetVariable(0, 250);
    p.Step();
    p.Step();
    CHECK(p.kEngine.kActiveSounds.size() == 2);  // both while they fade
    for (int i = 0; i < 10; i++)
        p.Step();
    CHECK(p.kEngine.kActiveSounds.size() == 1);
    CHECK((kPlayed == std::vector<uint32_t>{0, 2}));
    p.kEngine.SetVariable(0, 210);
    p.Step();
    CHECK(kPlayed.size() == 2);
    CHECK(p.Step() > 4500);
    pCue->Stop(XACT_FLAG_AUTORELEASE);
    for (int i = 0; i < 10; i++)
        p.Step();
    CHECK(p.kEngine.kActiveSounds.empty() && pBank->kCues.empty());
    CHECK(p.Notified(XACT_NOTIFICATION_STOP));
}

// ---- The game's banks ---------------------------------------------------------------------------------------------

// Plays every cue of a bank to its end and counts what came of it.
struct CueTest {
    uint32_t dwBanks = 0, dwCues = 0, dwPlayed = 0, dwSilent = 0, dwEndless = 0, dwLong = 0, dwEmpty = 0;
    const char *pszOnly = std::getenv("FSW_TEST_CUE");

    void Play(Player &p, IXACTSoundBank *pBank, const std::string &strFile) {
        dwBanks++;
        // The levels' speech banks have the same 9000 lines or so, 134000 cues in all: every 16th, another one in
        // each level; FSW_TEST_ALL=1 plays all.
        const uint32_t dwStep = pBank->CueCount() > 1000 && !std::getenv("FSW_TEST_ALL") ? 16 : 1;
        for (uint32_t i = dwBanks % dwStep; i < pBank->CueCount(); i += dwStep) {
            dwCues++;
            IXACTSoundSource *pSource = p.kEngine.CreateSoundSource(i & 1);
            pSource->SetPosition(0.0f, 0.0f, 1.0f);
            IXACTSoundCue *pCue = nullptr;
            const std::string strCue = strFile + " " + pBank->strName + " " + std::to_string(i) + " " + pBank->CueName(i);
            if (pszOnly && !std::strstr(strCue.c_str(), pszOnly)) {
                pSource->Release();
                continue;
            }
            const size_t nCue = pBank->CueAt(i);
            if (!(pBank->U16(nCue) & 8) && pBank->U32(nCue + 8) == 0xffffffff && pBank->U16(nCue + 2) == 0xffff) {
                dwEmpty++;
                CHECK(!pBank->Prepare(i, 0, &pCue));
                pSource->Release();
                continue;
            }
            if (pBank->U16(nCue) & 8) {  // the middle of the first range
                const size_t nRange = pBank->U32(nCue + 8) + 8;
                p.kEngine.SetVariable(pBank->U32(nCue + 16) >> 27, uint16_t((pBank->U16(nRange) + pBank->U16(nRange + 2)) / 2));
            }
            int iPeak = 0;
            bool bStarted = false, bEnded = false, bEndless = false;
            IXACTSoundBank::CueProperties k;
            // Some lists have silent waves in them: try others.
            for (int iTry = 0; iTry < 12 && !iPeak; iTry++) {
                if (!pBank->Prepare(i, 0, &pCue)) {
                    std::cerr << "does not play: " << strCue << "\n";
                    failures++;
                    break;
                }
                for (XACT_NOTIFICATION e : {XACT_NOTIFICATION_START, XACT_NOTIFICATION_STOP})
                    pCue->RegisterNotification(e);
                const bool bLength = pBank->GetSoundCueProperties(i, k);
                CHECK(pBank->Play(pCue, pSource, XACT_FLAG_PLAY_PREPARED));
                bEndless = pCue->IsInteractive() || (bLength && k.dwLength == 0xffffffff);
                const uint32_t dwLimit = bEndless ? 5000 : 40000;
                bEnded = false;
                for (uint32_t dwMs = 0; dwMs < dwLimit && !bEnded; dwMs += 33) {
                    iPeak = std::max(iPeak, p.Step());
                    XactNotification n;
                    while (p.kEngine.GetNotification(n)) {
                        bStarted |= n.eType == XACT_NOTIFICATION_START;
                        bEnded |= n.eType == XACT_NOTIFICATION_STOP;
                    }
                }
                pCue->Stop(XACT_FLAG_STOP_IMMEDIATE | XACT_FLAG_AUTORELEASE);
                p.Step();
                XactNotification n;
                while (p.kEngine.GetNotification(n)) {}
                if (!p.kEngine.kActiveSounds.empty() || !pBank->kCues.empty() || p.kEngine.kMixer.VoiceCount() ||
                    pSource->dwRefCount != 1) {
                    std::cerr << "leaves something behind: " << strCue << "\n";
                    failures++;
                }
            }
            dwPlayed += bStarted;
            dwEndless += bEndless;
            if (!iPeak) {
                dwSilent++;
                std::cout << "silent: " << strCue << "\n";
            }
            if (!bStarted) {
                std::cerr << "does not start: " << strCue << "\n";
                failures++;
            }
            if (!bEndless && !bEnded && k.dwLength < 39000) {
                std::cerr << "ends at the wrong time: " << strCue << "\n";
                failures++;
            }
            dwLong += !bEndless && !bEnded;
            pSource->Release();
        }
    }
    bool Report() const {
        std::cout << dwBanks << " sound banks, " << dwCues << " cues: " << dwPlayed << " start, " << dwEmpty << " are empty, "
                  << dwEndless << " endless, " << dwSilent << " silent, " << dwLong << " longer than 40 s\n";
        CHECK(dwBanks && dwCues);
        return failures != 0;
    }
};

// A PS2 copy's lists, each with everything of a chapter
static int TestPs2Data(const std::string &strRoot) {
    CueTest kCues;
    for (const std::string strList : {"FSW2ASHL", "FSW2ACH1", "FSW2ACH2", "FSW2ACH3", "FSW2ACH4"}) {
        const Bytes kList = import::ReadInstalled(strRoot, "audio/" + strList + ".mma");
        const std::string strArchive = strRoot + "/BOLT/" + strList + ".BLT";
        import::Ps2Sounds k;
        MMI::BOLTLib *pArchive = nullptr;
        const bool bRead = MMI::OpenBOLTLib(&pArchive, MMI::DefaultBOLTProcs(), strArchive) && import::ReadPs2Sounds(kList, pArchive, k);
        CHECK(bRead);
        if (pArchive)
            MMI::CloseBOLTLib(&pArchive);
        for (const Bytes *pData : {&k.speech, &k.sounds}) {
            Player p;
            p.kEngine.RegisterWaves(import::Ps2Sounds::MEMORY, WavesOf(k.memoryWaves), k.memory, nullptr);
            p.kEngine.RegisterWaves(import::Ps2Sounds::STREAM, WavesOf(k.streamWaves), {}, std::fopen(strArchive.c_str(), "rb"));
            IXACTSoundBank *pBank = pData->empty() ? nullptr : p.kEngine.CreateSoundBank(pData->data(), pData->size());
            CHECK(pBank || !bRead);
            if (pBank)
                kCues.Play(p, pBank, strList);
        }
    }
    return kCues.Report();
}

// Of a level's map: the first room of all that a place lies in, and the search as the original goes through the rooms and their walls
static void TestRooms(const Bytes &kFile, const std::string &strLevel) {
    const std::filesystem::path kFolder = std::filesystem::temp_directory_path() / ("th_rooms_" + std::to_string(std::random_device()()));
    std::filesystem::create_directories(kFolder / "x");
    std::ofstream(kFolder / "x/level.smp", std::ios::binary).write(reinterpret_cast<const char *>(kFile.data()), static_cast<std::streamsize>(kFile.size()));
    files::SetDataFolder(kFolder);
    CSoundMap &kMap = CSoundMap::Get();
    CHECK(kMap.Load("D:\\x\\level.smp"));
    std::filesystem::remove_all(kFolder);
    std::mt19937 kRandom(1);
    const auto Between = [&](float a, float b) { return a + (b - a) * static_cast<float>(kRandom() >> 8) / 16777216.0f; };
    const auto RoomOf = [&](const ZeroVector3 &kPlace) -> CSoundRoom * {
        for (int i = 0; i < kMap._nRooms; i++)
            if (kMap._pRooms[i].IsPointInside(kPlace))
                return kMap._pRooms + i;
        return nullptr;
    };
    ZeroVector3 kMin(1e9f, 0.0f, 1e9f), kMax(-1e9f, 0.0f, -1e9f);
    std::vector<ZeroVector3> kPlaces;
    for (int i = 0; i < kMap._nRooms; i++)
        for (int j = 0; j < kMap._pRooms[i]._nWalls; j++)
            for (const ZeroVector3 &k : kMap._pRooms[i]._pWalls[j]._kNodes) {
                kMin = ZeroVector3(std::min(kMin.x, k.x), 0.0f, std::min(kMin.z, k.z));
                kMax = ZeroVector3(std::max(kMax.x, k.x), 0.0f, std::max(kMax.z, k.z));
                // On a corner and right beside it
                kPlaces.push_back(k);
                kPlaces.emplace_back(k.x + Between(-0.001f, 0.001f), 1.0f, k.z + Between(-0.001f, 0.001f));
                kPlaces.emplace_back(k.x + Between(-1.0f, 1.0f), 1.0f, k.z + Between(-1.0f, 1.0f));
            }
    for (int i = 0; i < 20000; i++)
        kPlaces.emplace_back(Between(kMin.x - 20.0f, kMax.x + 20.0f), Between(-3.0f, 9.0f), Between(kMin.z - 20.0f, kMax.z + 20.0f));
    kPlaces.emplace_back(std::nanf(""), 0.0f, 0.0f);
    kPlaces.emplace_back(0.0f, std::nanf(""), 0.0f);
    kPlaces.emplace_back(1e30f, 0.0f, -1e30f);
    size_t nIn = 0;
    for (const ZeroVector3 &k : kPlaces) {
        const CSoundRoom *pRoom = RoomOf(k);
        nIn += pRoom != nullptr;
        CHECK(kMap.FindRoomByPosition(k) == pRoom);
    }
    int nSearched = 0, nFound = 0;
    const auto Search = [&](int lFrom, const ZeroVector3 &kStart, int lTo, const ZeroVector3 &kEnd) {
        constexpr char OPEN = 1, CLOSED = 2;
        std::vector<CSoundSearchData> kData(static_cast<size_t>(kMap._nRooms));
        std::vector<short> kOpen{static_cast<short>(lFrom)};
        const auto Of = [&](int i) -> CSoundSearchData & { return kData[static_cast<size_t>(i)]; };
        Of(lFrom) = {OPEN, -1, 0.0f};
        bool bFound = false;
        while (!kOpen.empty()) {
            const short lRoom = kOpen.back();
            kOpen.pop_back();
            Of(lRoom)._eFlags &= ~OPEN;
            if ((bFound = lRoom == lTo))
                break;
            const CSoundRoom &kRoom = kMap._pRooms[lRoom];
            const ZeroVector3 kPlace = lRoom == lFrom ? ZeroVector3(kStart.x, 0.0f, kStart.z) : kRoom._center;
            for (int i = 0; i < kRoom._nWalls; i++) {
                const CSoundRoom *pNext = kRoom._pWalls[i]._pLinkedRoom;
                if (!pNext)
                    continue;
                const auto lNext = static_cast<short>(pNext - kMap._pRooms);
                const ZeroVector3 kStep = kPlace - (lNext == lTo ? kEnd : pNext->_center);
                const float fCost = kStep.z * kStep.z + kStep.y * kStep.y + kStep.x * kStep.x + Of(lRoom)._fCost;
                CSoundSearchData &kNext = Of(lNext);
                if (kNext._eFlags && kNext._fCost < fCost)
                    continue;
                kNext._iParentRoom = lRoom;
                kNext._fCost = fCost;
                kNext._eFlags &= ~CLOSED;
                if (kNext._eFlags & OPEN)
                    continue;
                kOpen.insert(std::find_if(kOpen.begin(), kOpen.end(), [&](short l) { return Of(l)._fCost < fCost; }), lNext);
                kNext._eFlags |= OPEN;
            }
            Of(lRoom)._eFlags |= CLOSED;
        }
        ZeroList<CSoundPathNode> kPath;
        CHECK(kMap.FindPath(kMap._pRooms + lFrom, kStart, kMap._pRooms + lTo, kEnd, kPath) == bFound);
        for (int i = 0; i < kMap._nRooms; i++) {
            const CSoundSearchData &a = Of(i), &b = kMap._pRoomData[i];
            CHECK(a._eFlags == b._eFlags && a._iParentRoom == b._iParentRoom && a._fCost == b._fCost);
        }
        nSearched++;
        nFound += bFound;
    };
    for (int i = 0; i < 4000 && kMap._nRooms; i++) {
        const int lFrom = static_cast<int>(kRandom() % static_cast<unsigned>(kMap._nRooms));
        const int lTo = i % 7 ? static_cast<int>(kRandom() % static_cast<unsigned>(kMap._nRooms)) : lFrom;
        const auto Near = [&](int i) {
            const ZeroVector3 &k = kMap._pRooms[i]._center;
            return ZeroVector3(k.x + Between(-4.0f, 4.0f), Between(-1.0f, 5.0f), k.z + Between(-4.0f, 4.0f));
        };
        Search(lFrom, Near(lFrom), lTo, Near(lTo));
    }
    std::cout << strLevel << ": " << kMap._nRooms << " rooms, " << kPlaces.size() << " places, " << nIn << " of them in a room; " << nSearched << " searches, " << nFound << " found a way\n";
    kMap.Cleanup();
}

static int TestData() {
    const char *pszRoot = std::getenv("FSW_TEST_TH_INSTALL");
    if (!pszRoot || !*pszRoot) {
        std::cout << "SKIPPED: FSW_TEST_TH_INSTALL is not set\n";
        return 77;
    }
    if (import::Ps2Disc().open(pszRoot))
        return TestPs2Data(pszRoot);
    namespace fs = std::filesystem;
    std::vector<fs::path> kFiles, kStreams;
    for (const auto &k : fs::recursive_directory_iterator(pszRoot))
        if (k.is_regular_file()) {
            const std::string strType = k.path().extension().string();
            if (strType == ".xwb")
                kStreams.push_back(k.path());
            else if (strType == ".pak" || strType == ".cin" || strType == ".cam")
                kFiles.push_back(k.path());
        }
    std::sort(kFiles.begin(), kFiles.end());
    std::sort(kStreams.begin(), kStreams.end());

    // The banks of a file with the file's own waves; the levels bring the short waves of the shell's banks.
    using fswth::import::WldPak;
    CueTest kCues;
    std::map<std::string, bool> kSeen;
    Bytes kLevelWaves, kShellWaves;
    for (const fs::path &kPath : kFiles) {
        const bool bShell = kPath.filename() == "shell.pak";
        if (kPath.extension() != ".pak" || (!bShell && !kLevelWaves.empty()))
            continue;
        std::ifstream kFile(kPath, std::ios::binary);
        const Bytes kData((std::istreambuf_iterator<char>(kFile)), std::istreambuf_iterator<char>());
        WldPak kPak;
        if (kPak.load(kData))
            for (const auto &k : kPak.memFiles())
                if (k.crc == ::CalcLowerCRC(bShell ? "shell-mem.xwb" : "ingame-mem.xwb"))
                    (bShell ? kShellWaves : kLevelWaves).assign(k.data.begin(), k.data.end());
    }
    CHECK(!kLevelWaves.empty() && !kShellWaves.empty());
    for (const fs::path &kPath : kFiles) {
        std::ifstream kFile(kPath, std::ios::binary);
        const Bytes kFileData((std::istreambuf_iterator<char>(kFile)), std::istreambuf_iterator<char>());
        WldPak kPak;
        const bool bPak = kPath.extension() == ".pak";
        CHECK(!bPak || kPak.load(kFileData));
        if (const auto *pMap = bPak ? kPak.findFile("level.smp") : nullptr)
            TestRooms(Bytes(pMap->data.begin(), pMap->data.end()), kPath.stem().string());
        // {wave banks, sound bank}
        std::vector<std::pair<std::vector<fsw::import::xbox::Bytes>, fsw::import::xbox::Bytes>> kPairs;
        if (bPak) {
            std::vector<fsw::import::xbox::Bytes> kWaves{kLevelWaves, kShellWaves};
            for (const auto &k : kPak.memFiles())
                if (k.data.size() > 8 && !std::memcmp(k.data.data(), "WBND", 4) && k.crc != ::CalcLowerCRC("ingame-mem.xwb") &&
                    k.crc != ::CalcLowerCRC("shell-mem.xwb"))
                    kWaves.push_back(k.data);
            std::vector<fswth::import::PakSoundBank> kBanks;
            CHECK(fswth::import::ReadPakSoundBanks(kPak, kBanks));
            for (const auto &k : kBanks)
                if (!k.data.empty())
                    kPairs.push_back({kWaves, k.data});
        } else {
            const uint8_t abWave[8] = {'W', 'B', 'N', 'D', 3, 0, 0, 0}, abSound[6] = {'S', 'D', 'B', 'K', 11, 0};
            for (auto it = kFileData.begin(); (it = std::search(it, kFileData.end(), abSound, abSound + 6)) != kFileData.end(); ++it) {
                std::vector<fsw::import::xbox::Bytes> kWaves;
                const auto itWave = std::find_end(kFileData.begin(), it, abWave, abWave + 8);
                if (itWave != it)
                    kWaves.push_back({&*itWave, size_t(kFileData.end() - itWave)});
                kPairs.push_back({kWaves, {&*it, size_t(kFileData.end() - it)}});
            }
        }
        for (const auto &[kWaves, kBankData] : kPairs) {
            Player p;
            for (const auto &k : kWaves)
                CHECK(p.kEngine.RegisterWaveBank(k.data(), k.size()));
            if (bPak)
                for (const fs::path &kStream : kStreams)
                    CHECK(p.kEngine.RegisterWaveBank(std::fopen(kStream.string().c_str(), "rb"), 0, true));
            IXACTSoundBank *pBank = p.kEngine.CreateSoundBank(kBankData.data(), kBankData.size());
            CHECK(pBank);
            if (!pBank)
                continue;
            const std::string strKey = pBank->strName + "/" + std::to_string(pBank->CueCount()) + "/" +
                (bPak ? std::string() : kPath.filename().string() + std::to_string(kCues.dwBanks));
            if (kSeen[strKey])
                continue;
            kSeen[strKey] = true;
            kCues.Play(p, pBank, kPath.filename().string());
        }
    }
    return kCues.Report();
}

// The game's own classes over a level's banks, without a device: the frame's time is rendered at every update.
static int TestEngine() {
    const char *pszRoot = std::getenv("FSW_TEST_TH_INSTALL");
    if (!pszRoot || !*pszRoot) {
        std::cout << "SKIPPED: FSW_TEST_TH_INSTALL is not set\n";
        return 77;
    }
    using fswth::import::WldPak;
    files::SetDataFolder(pszRoot);
    sound_output::Options kOptions;
    kOptions.device = false;
    if (const char *psz = std::getenv("FSW_TEST_SOUND_LOG"))
        kOptions.log = psz;
    if (const char *psz = std::getenv("FSW_TEST_WAV"))
        kOptions.wav = psz;
    frame::Options kFrame;
    kFrame.hidden = true;
    kFrame.step = 33;
    CHECK(frame::Init(kFrame));
    sound_output::Init(kOptions);

    CSoundEngineXACT::Get();
    CHECK(LoadLevel("D:\\chapters\\OT_oldtownridealong.pak"));
    const Bytes kData = fswth::test::ReadInstalledFile(std::filesystem::path(pszRoot) / "chapters/OT_oldtownridealong.pak");
    WldPak kPak;
    CHECK(kPak.load(kData));

    CSoundEngine &kEngine = CSoundEngine::Get();
    CHECK(kEngine.IsInitialized());
    // What InitializeMission loads for this chapter
    if (!kEngine.LoadPs2Sounds("FSW2ACH4")) {
        CHECK(kEngine.RegisterWaveBank("UI-Mem", nullptr, 0) && kEngine.RegisterWaveBank("Ingame-Mem", nullptr, 0));
        CHECK(kEngine.LoadWaveBank("Music-DVD", 1000, 0) && kEngine.LoadWaveBank("Ingame-HD", 250, 0));
        CHECK(kEngine.LoadWaveBank("SpeechCommon-HD", 250, 0) && kEngine.LoadWaveBank("SpeechChapter4-HD", 250, 0));
    }
    std::vector<fswth::import::PakSoundBank> kBanks;
    CHECK(fswth::import::ReadPakSoundBanks(kPak, kBanks));
    for (const auto &k : kBanks)
        if (!k.data.empty())
            CHECK(kEngine.RegisterSoundBank(const_cast<uint8_t *>(k.data.data()), static_cast<int>(k.data.size())));
    const auto Run = [&](int nFrames) {
        for (int i = 0; i < nFrames; i++) {
            frame::Begin();
            ZeroTime::GetSimTime().Update(33);
            CAmbientSound::UpdateAll(0.033f);
            kEngine.Update(0.033f);
        }
    };
    Run(1);

    // The map: as the reader sees it, and a way from the middle of a room into the next one
    if (const auto *pFile = kPak.findFile("level.smp")) {
        fswth::import::SoundMap kRead;
        CHECK(kRead.read(pFile->data));
        CSoundMap &kMap = CSoundMap::Get();
        CHECK(kMap.Load("level.smp") && kMap._nRooms == static_cast<int>(kRead.rooms.size()));
        int nPaths = 0, nInside = 0;
        for (int i = 0; i < kMap._nRooms; i++) {
            CSoundRoom &kRoom = kMap._pRooms[i];
            CHECK(kRoom.GetEnvironment() == kRead.rooms[static_cast<size_t>(i)].environment);
            nInside += kRoom.IsPointInside(kRoom.GetCenter()) && kMap.FindRoomByPosition(kRoom.GetCenter()) == &kRoom;
            for (int j = 0; j < kRoom._nWalls; j++) {
                CSoundRoom *pNext = kRoom._pWalls[j]._pLinkedRoom;
                if (!pNext)
                    continue;
                CHECK(pNext->GetWall(&kRoom) != nullptr);
                ZeroList<CSoundPathNode> kPath;
                nPaths += kMap.FindPath(kRoom.GetCenter(), pNext->GetCenter(), kPath) && kPath.GetCount() > 0;
            }
        }
        // From the end back each opening's corner is the one nearer to the corner taken just before, at first to the start
        int nLong = 0, nTurned = 0;
        const int nStep = 1 + kMap._nRooms / 40;
        for (int i = 0; i < kMap._nRooms; i += nStep)
            for (int j = 0; j < kMap._nRooms; j += nStep) {
                const ZeroVector3 kStart = kMap._pRooms[i].GetCenter();
                ZeroList<CSoundPathNode> kPath;
                if (i == j || !kMap.FindPath(kMap._pRooms + i, kStart, kMap._pRooms + j, kMap._pRooms[j].GetCenter(), kPath))
                    continue;
                nLong += kPath.GetCount() > 1;
                ZeroVector3 kFrom = kStart;
                for (const auto *pNode = kPath.GetLast(); pNode; pNode = pNode->GetPrev()) {
                    const CSoundPathNode &k = pNode->info;
                    const ZeroVector3 *pCorners = k._pPortal->_kNodes;
                    const auto Nearer = [&](const ZeroVector3 &kPlace) {
                        return (pCorners[1] - kPlace).GetLengthSq() <= (pCorners[0] - kPlace).GetLengthSq();
                    };
                    CHECK((k._kPosition - pCorners[Nearer(kFrom)]).GetLengthSq() == 0.0f);
                    nTurned += Nearer(kFrom) != Nearer(kStart);
                    kFrom = k._kPosition;
                }
            }
        std::cout << nLong << " ways through several openings, at " << nTurned << " corners the start alone would say the other\n";
        std::cout << kMap._nRooms << " rooms, " << nInside << " with their centre inside, " << nPaths << " ways\n";
        CHECK(nPaths > 0);
    }

    // Every cue of the level through a flat and a placed source; the controller lets go of the cue when it is over
    int nStarted = 0, nCues = 0, nFinished = 0, nMissing = 0;
    const int nOfEach = kEngine._kSoundBanks.GetCount() < 5 ? 250 : 40;  // the PS2 has two banks
    std::vector<CSoundController *> kPlaying;
    for (auto *pNode = kEngine._kSoundBanks.GetFirst(); pNode; pNode = pNode->next) {
        const CSoundBank *pBank = pNode->info;
        for (int i = 0; i < pBank->_nCues; i += std::max(1, pBank->_nCues / nOfEach)) {
            nCues++;
            const CRC crc = pBank->_pCues[i]._crcCue;
            CHECK(kEngine.CheckCueExistance(crc));
            CSoundController *pController = i & 1 ? kEngine.PlayControlled(crc)
                    : kEngine.GetTemp3DSource(ZeroVector3(1.0f, 0.0f, 2.0f), SOUNDSOURCEPRIORITY_HIGH)->PlayControlled(crc);
            if (!pController) {
                // The banks of music load by CInteractiveMusic::Init (and one cue is empty).
                IXACTSoundBank *pXACT = static_cast<const CSoundBankXACT *>(pBank)->_pXACTSoundBank;
                const std::string strName = pXACT->strName + "::" + pXACT->CueName(pBank->_pCues[i]._lIndex);
                if (strName.rfind("Music::", 0) && strName != "Effects::flies3_1") {
                    std::cerr << "not started: " << strName << "\n";
                    failures++;
                }
                nMissing++;
                continue;
            }
            nStarted++;
            Run(3);
            pController->Stop(true);
            Run(1);
            nFinished += !pController->_pCue;
            pController->Release();
        }
    }
    std::cout << nCues << " cues tried, " << nStarted << " started, " << nFinished << " over\n";
    CHECK(nStarted + nMissing == nCues && nStarted > 300 && nFinished == nStarted);

    // More sources than there are: a flat one in use is taken again, a placed one is not, and every source stays in the lists
    // once. Whoever had it before can still stop his sound and let go of it.
    {
        const auto Sources = [&] {
            std::vector<CSoundSource *> kAll;
            for (auto *pList : {&kEngine._kActiveSoundSources, &kEngine._kPassiveSoundSources})
                for (auto *pNode = pList->GetFirst(); pNode; pNode = pNode->next)
                    kAll.push_back(pNode->info);
            std::sort(kAll.begin(), kAll.end());
            return kAll;
        };
        const std::vector<CSoundSource *> kBefore = Sources();
        CHECK(std::adjacent_find(kBefore.begin(), kBefore.end()) == kBefore.end());
        const CRC crcCue = kEngine._kSoundBanks.GetFirst()->info->_pCues[0]._crcCue;
        for (const bool bFlat : {true, false}) {
            std::vector<CSoundSource *> kTaken;
            std::vector<CSoundController *> kPlayed;
            for (int i = 0; i < (bFlat ? 6 : 70); i++) {
                kTaken.push_back(bFlat ? kEngine.Get2DSource(SOUNDSOURCEPRIORITY_MEDIUM) : kEngine.Get3DSource(SOUNDSOURCEPRIORITY_MEDIUM));
                kPlayed.push_back(kTaken.back()->PlayControlled(crcCue));
                kEngine.GetTemp3DSource(ZeroVector3(static_cast<float>(i), 0.0f, 0.0f), SOUNDSOURCEPRIORITY_LOW);
            }
            std::vector<CSoundSource *> kOnce = kTaken;
            std::sort(kOnce.begin(), kOnce.end());
            CHECK((std::adjacent_find(kOnce.begin(), kOnce.end()) != kOnce.end()) == bFlat);
            CHECK(Sources() == kBefore);
            Run(2);
            for (size_t i = 0; i < kTaken.size(); i++) {
                if (kPlayed[i]) {
                    kPlayed[i]->Stop(true);
                    kPlayed[i]->Release();
                }
                kTaken[i]->SetVolume(0.5f);
                kTaken[i]->Release();
            }
            Run(60);
            CHECK(Sources() == kBefore);
        }
    }

    // Passing sounds share a source when they are near each other for the ears: a fifth of the way to them, a metre within five
    {
        const auto At = [&](float z) { return kEngine.GetTemp3DSource(ZeroVector3(0.0f, 0.0f, z), SOUNDSOURCEPRIORITY_LOW); };
        const CSoundSource *pFar = At(20.0f);
        CHECK(At(17.0f) == pFar && At(24.5f) == pFar);
        const CSoundSource *pMiddle = At(14.0f);
        CHECK(pMiddle != pFar && At(14.0f) == pMiddle);
        const CSoundSource *pNear = At(4.0f);
        CHECK(pNear != pMiddle && At(3.1f) == pNear && At(2.8f) != pNear);
        Run(2);
    }

    // A sound of its own accord, once; one that repeats; one that follows the distance
    CHECK(CAmbientSound::AddSound("UI::Click", true) != nullptr && CAmbientSound::AddSound("UI::Click", true) == nullptr);
    Run(1);
    CHECK(CAmbientSound::FindSound("UI::Click") == nullptr);
    CAmbientSound::Cleanup();
    kEngine.KillAllCues();
    Run(1);
    CHECK(kEngine._kSoundCues.GetCount() == 0);
    kEngine.Shutdown();
    sound_output::Shutdown();
    frame::Shutdown();
    if (!failures)
        std::cout << "ok\n";
    return failures != 0;
}

// A list of three cues and its archive: a loaded sound with a choice of two, a streamed spoken line, music in two channels
static void TestPs2() {
    namespace fs = std::filesystem;
    const auto Block = [](Bytes &k, uint8_t bSample) {  // no filter, all samples the same
        k.push_back(0);
        k.push_back(0);
        k.insert(k.end(), 14, bSample);
    };
    const auto Head = [](const char *pszKind, uint32_t dwSize, uint32_t dwInterleave) {
        Bytes k(0x30);
        std::memcpy(k.data(), pszKind, 4);
        Put(k, 8, dwInterleave, 4);
        for (int i = 0; i < 4; i++)
            k[size_t(0xc + i)] = uint8_t(dwSize >> (24 - 8 * i)), k[size_t(0x10 + i)] = uint8_t(12000u >> (24 - 8 * i));
        return k;
    };
    Bytes akMember[4];
    for (int i = 0; i < 2; i++) {
        akMember[i] = Head("VAGp", 16 * 101, 0);
        akMember[i].resize(0x40);
        for (int n = 0; n < 100; n++)
            Block(akMember[i], 0x44);
    }
    akMember[2] = Head("VAGm", 16 * 200, 0);
    akMember[2].resize(0x800);
    for (int n = 0; n < 200; n++)
        Block(akMember[2], n < 100 ? 0x22 : 0x77);  // the list says that only the half of it counts
    akMember[3] = Head("VAGi", 0x3000, 0x2000);
    akMember[3].resize(0x800);
    for (int n = 0; n < 4 * 0x200; n++)
        Block(akMember[3], n / 0x200 % 2 ? 0x11 : 0x33);
    Bytes kArchive(16 + 16 + 4 * 16);
    std::memcpy(kArchive.data(), "BOLT", 4);
    kArchive[4] = 7;
    Put(kArchive, 0xa, 1, 2);
    Put(kArchive, 16, 4u << 16, 4);
    Put(kArchive, 16 + 8, 32, 4);
    for (size_t i = 0; i < 4; i++) {
        kArchive.resize((kArchive.size() + 0x7ff) / 0x800 * 0x800);
        Put(kArchive, 32 + 16 * i, 8u | uint32_t(i < 2 ? MMI::BOLT_AudioSample : MMI::BOLT_AudioStream) << 24, 4);
        Put(kArchive, 32 + 16 * i + 4, uint32_t(akMember[i].size()), 4);
        Put(kArchive, 32 + 16 * i + 8, uint32_t(kArchive.size()), 4);
        kArchive.insert(kArchive.end(), akMember[i].begin(), akMember[i].end());
    }
    Put(kArchive, 0xc, uint32_t(kArchive.size()), 4);
    const fs::path kFolder = fs::temp_directory_path() / ("th_sound_tests." + std::to_string(std::rand()) + std::to_string(std::time(nullptr)));
    fs::create_directories(kFolder);
    const fs::path kPath = kFolder / "TEST.BLT";
    std::ofstream(kPath, std::ios::binary).write(reinterpret_cast<const char *>(kArchive.data()), std::streamsize(kArchive.size()));

    // {cue, 1 variant, attenuation, priority, near, far, roll-off, flags, sounds, members, loops and track, flags and length}
    const uint32_t dwHalf = 100 * 28 * 4096 / 12000;
    const std::vector<std::vector<uint32_t>> kRecords = {
        {11, 1, uint32_t(-800), 200, 20, 1000, 2048, 0x40c, 2, 50u << 24, 13u << 24 | 1, 0, 0, 8, 8},
        {22, 1, uint32_t(-500), 100, 0, 0, 0, 0x26, 1, 2, 0, 9 | dwHalf << 8},
        {33, 1, 0, 100, 0, 0, 0, 0x10, 1, 3, 0xff, 0x17 | 4096u << 8},
        {44, 1, 0, 100, 0, 0, 0, 0x2009, 1, 0, 0xff, 8 | 2},
            {::CalcLowerCRC("Music::mu_SR_act"), 1, 0, 100, 0, 0, 0, 0x10, 1, 0, 0xff, 8 | 2}};
    Bytes kList(12 + 8 * 5);
    std::memcpy(kList.data(), "MMA1", 4);
    Put(kList, 4, 5, 4);
    Put(kList, 8, 12 + 8 * 5, 4);
    for (size_t i = 0, nAt = 0; i < 5; nAt += 4 * kRecords[i++].size()) {
        Put(kList, 12 + 8 * i, kRecords[i][0], 4);
        Put(kList, 16 + 8 * i, uint32_t(nAt), 4);
        for (size_t n = 0; n < kRecords[i].size(); n++)
            Put(kList, 52 + nAt + 4 * n, kRecords[i][n], 4);
    }

    MMI::BOLTLib *pArchive = nullptr;
    CHECK(MMI::OpenBOLTLib(&pArchive, MMI::DefaultBOLTProcs(), kPath.string()));
    import::Ps2Sounds k;
    CHECK(pArchive && import::ReadPs2Sounds(kList, pArchive, k));
    CHECK(k.memoryWaves.size() == 2 && k.memory.size() == 2 * 1600 && k.streamWaves.size() == 2);
    if (k.streamWaves.size() != 2)
        return;
    CHECK(k.streamWaves[0].size == 1600 && k.streamWaves[0].rate == 12000 && k.streamWaves[1].interleave == 0x2000);
    for (size_t n = 0; n < kList.size(); n += 3) {  // cut off
        import::Ps2Sounds kBad;
        import::ReadPs2Sounds({kList.data(), n}, pArchive, kBad);
    }
    {
        Player p;
        p.kEngine.RegisterWaves(import::Ps2Sounds::MEMORY, WavesOf(k.memoryWaves), k.memory, nullptr);
        p.kEngine.RegisterWaves(import::Ps2Sounds::STREAM, WavesOf(k.streamWaves), {}, std::fopen(kPath.string().c_str(), "rb"));
        IXACTSoundBank *pSpeech = p.kEngine.CreateSoundBank(k.speech.data(), k.speech.size());
        IXACTSoundBank *pSounds = p.kEngine.CreateSoundBank(k.sounds.data(), k.sounds.size());
        CHECK(pSpeech && pSounds && pSpeech->CueCount() == 1 && pSounds->CueCount() == 4);
        IXACTSoundSource *pSource = p.kEngine.CreateSoundSource(false);
        const auto Loudest = [&](IXACTSoundBank *pBank, uint32_t dwCue, int nSteps) {
            IXACTSoundCue *pCue = nullptr;
            int iPeak = 0;
            CHECK(pBank->Play(dwCue, pSource, 0, &pCue));
            for (int i = 0; i < nSteps; i++)
                iPeak = std::max(iPeak, p.Step());
            return iPeak;
        };
        IXACTSoundBank::CueProperties kProperties;
        CHECK(pSpeech->GetSoundCueProperties(0, kProperties) && kProperties.dwLength == 233 && kProperties.dwCategory == 0);
        // 0x2000, not the 0x7000 behind its end; 8 dB less than 0x4000; the louder channel
        const int iSpeech = Loudest(pSpeech, 0, 20);
        CHECK(iSpeech > 0x1e00 && iSpeech < 0x2400 && !pSource->IsPlaying());
        const int iSound = Loudest(pSounds, 0, 20);
        CHECK(iSound > 0x1700 && iSound < 0x1d00 && !pSource->IsPlaying());
        const int iMusic = Loudest(pSounds, 1, 200);
        CHECK(iMusic > 0x2f00 && iMusic < 0x3500 && pSource->IsPlaying());
        CHECK(std::abs(int(p.kOut[1000]) - 0x3000) < 0x80 && std::abs(int(p.kOut[1001]) - 0x1000) < 0x80);
        pSource->StopCues();
        // One that goes away with the distance: 0x4000 at the place, a quarter as loud half way
        IXACTSoundCue *pCue = nullptr;
        CHECK(pSounds->Play(2, pSource, 0, &pCue) && pCue);
        for (const auto &[fDistance, iLoud] : {std::pair{0.0f, 0x4000}, {0.5f, 0x1000}, {1.0f, 0}}) {
            pCue->SetParameter("distance", fDistance);
            int iPeak = 0;
            for (int i = 0; i < 20; i++) {
                const int iLevel = p.Step();
                iPeak = i < 10 ? 0 : std::max(iPeak, iLevel);
            }
            CHECK(std::abs(iPeak - iLoud) < 0x300);
        }
        pSource->StopCues();
        // The music of a fight: nothing while it is quiet, then at once, then it fades
        const auto Later = [&](uint16_t wIntensity, int nSteps) {
            int iPeak = 0;
            p.kEngine.SetVariable(0, wIntensity);
            for (int i = 0; i < nSteps; i++)
                iPeak = p.Step();
            return iPeak;
        };
        CHECK(pSounds->Play(3, pSource, 0, &pCue) && pCue);
        CHECK(Later(2499, 10) == 0 && Later(2500, 5) > 0x3000);
        const int iFading = Later(2499, 20);
        CHECK(iFading > 0 && iFading < 0x3000 && Later(2499, 60) == 0 && Later(9000, 5) > 0x3000);
        pSource->StopCues();
        pSource->Release();
    }
    MMI::CloseBOLTLib(&pArchive);
    fs::remove_all(kFolder);
}

// A wave that is read while it plays sounds like the same wave from memory: each format, with loops, further passes and a
// start in the middle; read at once, and by the reader's thread
static void TestStreams() {
    struct Case {
        uint32_t dwCodec, dwChannels, dwRate, dwInterleave, dwSeconds;
        int iLoops, iPasses;
        double fStart;
    };
    static constexpr Case s_akCases[] = {{1, 2, 44100, 0, 7, 0, 0, 0.0}, {1, 1, 22050, 0, 1, 3, 0, 0.0}, {1, 2, 44100, 0, 4, 2, 0, 0.9},
            {1, 2, 44100, 0, 5, 0, 1, 0.0}, {2, 1, 12000, 0, 9, 0, 2, 0.3}, {2, 2, 24000, 0x2000, 6, 1, 0, 0.0},
            {2, 2, 44100, 0x4000, 4, 0, 1, 0.0}, {0, 1, 8000, 0, 11, 1, 0, 0.5}, {4, 2, 48000, 0, 3, 1, 1, 0.0}};
    Bytes kData(3);  // (they need not begin at an even place)
    std::vector<XactWave> kWaves;
    uint32_t dwSeed = 1;
    for (const Case &c : s_akCases) {
        XactWave k;
        k.dwFormat = (c.dwCodec & 3) | c.dwChannels << 2 | c.dwRate << 5 | (c.dwCodec == 4 ? 1u << 31 : 0);
        k.dwInterleave = c.dwInterleave;
        k.dwOffset = uint32_t(kData.size());
        k.dwSize = c.dwRate / k.BlockFrames() * k.BlockBytes() * c.dwSeconds;
        k.dwLoopStart = k.dwSize / 5 / k.BlockBytes() * k.BlockBytes();
        k.dwLoopSize = c.iLoops ? k.dwSize / 2 / k.BlockBytes() * k.BlockBytes() : 0;
        for (uint32_t i = 0; i < k.StoredBytes(); i++) {
            dwSeed = dwSeed * 0x19660d + 0x3c6ef35f;
            const bool bHead = k.IsAdpcm() ? i % k.BlockBytes() < 4 * c.dwChannels : k.IsSpu() && i % 16 < 2;
            kData.push_back(bHead ? uint8_t(k.IsSpu() && !(i % 16) ? 0x24 : 0) : uint8_t(dwSeed >> 24));
        }
        kData.push_back(0);
        kWaves.push_back(k);
    }
    const std::filesystem::path kPath = std::filesystem::temp_directory_path() / "fswth-sound-streams";
    std::ofstream(kPath, std::ios::binary).write(reinterpret_cast<const char *>(kData.data()), std::streamsize(kData.size()));
    for (const bool bThread : {false, true}) {
        IXACTEngine kEngine{IXACTEngine::Parameters{}};
        if (bThread)
            kEngine.ReadInBackground();
        IXACTWaveBank *pMemory = kEngine.RegisterWaves("memory", kWaves, kData, nullptr);
        IXACTWaveBank *pDisc = kEngine.RegisterWaves("disc", kWaves, {}, std::fopen(kPath.string().c_str(), "rb"));
        CHECK(!pMemory->IsStreamed() && pDisc->IsStreamed());
        for (size_t i = 0; i < std::size(s_akCases); i++) {
            const Case &c = s_akCases[i];
            const XactWave &kWave = kWaves[i];
            std::vector<int16_t> akOut[2];
            for (int n = 0; n < 2; n++) {
                XactMixer kMixer;
                XactVoice v;
                int iPasses = c.iPasses;
                v.kBins.Change([](XactBins &k) {
                    k.Add(XACT_BIN_FRONT_LEFT, 0, 0);
                    k.Add(XACT_BIN_FRONT_RIGHT, 0, 1);
                });
                v.lPitch = int(i) * 700 - 2000;
                v.pfnPassEnd = [&] { return iPasses-- > 0 && (v.RestartPass(c.iLoops), true); };
                v.SetWave(n ? pDisc : nullptr, int(i), kWave, kData.data() + kWave.dwOffset,
                          uint32_t(c.fStart * kWave.Frames(kWave.dwSize)), c.iLoops);
                CHECK(v.IsStreamed() == (n == 1));
                v.ReadAhead();
                v.Play();
                kMixer.Add(&v);
                for (int iFrame = 0; v.IsPlaying() && iFrame < 48000 * 60 / XactMixer::FRAME; iFrame++) {
                    if (iFrame % 50 == 0)
                        v.ReadAhead();
                    while (bThread && !kEngine.pReader->IsIdle())  // (this is much faster than a game)
                        std::this_thread::yield();
                    CHECK(v.IsReady());
                    int16_t as[2 * XactMixer::FRAME];
                    kMixer.RenderFrame(as);
                    akOut[n].insert(akOut[n].end(), as, as + std::size(as));
                }
                CHECK(!v.IsPlaying());
            }
            const auto nLoud = std::count_if(akOut[0].begin(), akOut[0].end(), [](int16_t s) { return std::abs(s) > 100; });
            CHECK(akOut[0].size() > 48000 && size_t(nLoud) > akOut[0].size() / 4);
            if (akOut[0] != akOut[1])
                std::cerr << "wave " << i << (bThread ? " by the thread" : "") << ": " << akOut[0].size() << " and " << akOut[1].size() << " samples, the first that differs "
                          << std::mismatch(akOut[0].begin(), akOut[0].end(), akOut[1].begin(), akOut[1].end()).first - akOut[0].begin() << "\n";
            CHECK(akOut[0] == akOut[1]);
        }
    }
    std::filesystem::remove(kPath);
}

// Waves for the tests below: noise of so many ms each, 22050 Hz, 16 bits, mono
static std::vector<XactWave> MakeNoise(std::initializer_list<uint32_t> kMs, Bytes &kData) {
    std::vector<XactWave> kWaves;
    uint32_t dwSeed = 7;
    for (const uint32_t dwMs : kMs) {
        XactWave k;
        k.dwFormat = 1u << 31 | 22050u << 5 | 1u << 2;
        k.dwOffset = uint32_t(kData.size());
        k.dwSize = 2 * (dwMs * 22050 / 1000);
        for (uint32_t i = 0; i < k.dwSize; i++) {
            dwSeed = dwSeed * 0x19660d + 0x3c6ef35f;
            kData.push_back(uint8_t(dwSeed >> 24));
        }
        kWaves.push_back(k);
    }
    return kWaves;
}

// Cue 0: for ever one of the first nWaves waves after the other, without a gap. dwMode: how the next one is chosen
static Bytes MakeWaveList(uint32_t nWaves, uint32_t dwMode) {
    Bytes k = MakeSoundBank({{{{12, 0, 0, 0xffff, {}}, {0, 0, 0x44, 0, Words({0})}}, 0}}, false);
    const size_t nTable = k.size();
    Put(k, nTable - 4, uint32_t(nTable), 4);
    Put(k, nTable, nWaves | dwMode << 13 | 0x1fffu << 17, 4);
    for (uint32_t i = 0; i < nWaves; i++) {
        Put(k, nTable + 4 + 8 * size_t(i), i, 4);
        Put(k, nTable + 8 + 8 * size_t(i), 10001 * i / nWaves, 2);
        Put(k, nTable + 10 + 8 * size_t(i), 10001 * (i + 1) / nWaves - 1, 2);
    }
    return k;
}

// A track that takes another wave for every pass: read by the thread, with a disc that is fast enough, it sounds as if
// the disc took no time
static void TestNextWaves() {
    Bytes kData;
    const std::vector<XactWave> kWaves = MakeNoise({26, 100, 700, 1300, 3500}, kData);
    const std::filesystem::path kPath = std::filesystem::temp_directory_path() / "fswth-sound-next";
    std::ofstream(kPath, std::ios::binary).write(reinterpret_cast<const char *>(kData.data()), std::streamsize(kData.size()));
    for (const uint32_t dwMode : {0u, 1u, 4u}) {
        const Bytes kBank = MakeWaveList(uint32_t(kWaves.size()), dwMode);
        std::vector<int16_t> akOut[2];
        for (const bool bThread : {false, true}) {
            IXACTEngine kEngine{IXACTEngine::Parameters{}};
            if (bThread)
                kEngine.ReadInBackground();
            kEngine.RegisterWaves("test", kWaves, {}, std::fopen(kPath.string().c_str(), "rb"));
            IXACTSoundBank *pBank = kEngine.CreateSoundBank(kBank.data(), kBank.size());
            IXACTSoundSource *pSource = kEngine.CreateSoundSource(false);
            IXACTSoundCue *pCue = nullptr;
            CHECK(pBank && pBank->Prepare(0, 0, &pCue) && pBank->Play(pCue, pSource, XACT_FLAG_PLAY_PREPARED));
            for (int i = 0; i < 900; i++) {
                kEngine.DoWork();
                while (bThread && !kEngine.pReader->IsIdle())
                    std::this_thread::yield();
                int16_t as[2 * 1584];
                kEngine.Render(as, 1584);
                akOut[bThread].insert(akOut[bThread].end(), as, as + std::size(as));
            }
            CHECK(!kEngine.kMixer.kWaits.dwLate && !kEngine.kMixer.kWaits.dwLeftOut);
            pCue->Stop(XACT_FLAG_STOP_IMMEDIATE | XACT_FLAG_AUTORELEASE);
            pSource->Release();
        }
        const auto nLoud = std::count_if(akOut[0].begin(), akOut[0].end(), [](int16_t n) { return std::abs(n) > 100; });
        CHECK(size_t(nLoud) > akOut[0].size() / 2 && akOut[0] == akOut[1]);
    }
    std::filesystem::remove(kPath);
}

#ifdef __GLIBC__
// A disc that stops answering in the middle of a read
struct SilentDisc {
    Bytes kData;
    size_t nAt = 0;
    std::mutex kMutex;
    std::condition_variable kChanged;
    bool bSilent = false, bReading = false, bClosed = false;
    void Set(bool b) {
        const std::lock_guard kLock(kMutex);
        bSilent = b;
        kChanged.notify_all();
    }
    template <typename F>
    bool Wait(const F &f) {
        std::unique_lock kLock(kMutex);
        return kChanged.wait_for(kLock, std::chrono::seconds(20), f);
    }
    std::FILE *Open() {
        cookie_io_functions_t k{};
        k.read = [](void *p, char *pTo, size_t nBytes) {
            SilentDisc &d = *static_cast<SilentDisc *>(p);
            std::unique_lock kLock(d.kMutex);
            d.bReading = true;
            d.kChanged.notify_all();
            d.kChanged.wait(kLock, [&d] { return !d.bSilent; });
            d.bReading = false;
            nBytes = std::min(nBytes, d.kData.size() - d.nAt);
            std::memcpy(pTo, d.kData.data() + d.nAt, nBytes);
            d.nAt += nBytes;
            return ssize_t(nBytes);
        };
        k.seek = [](void *p, off64_t *plAt, int) {
            SilentDisc &d = *static_cast<SilentDisc *>(p);
            d.nAt = std::min(size_t(*plAt), d.kData.size());
            return 0;
        };
        k.close = [](void *p) {
            SilentDisc &d = *static_cast<SilentDisc *>(p);
            const std::lock_guard kLock(d.kMutex);
            d.bClosed = true;
            d.kChanged.notify_all();
            return 0;
        };
        return fopencookie(this, "rb", k);
    }
};

// Game and mixer go on: what plays from memory is heard, what ends by itself is left out after a while, what goes on for
// ever goes on when the disc answers again, and the engine can be deleted while it doesn't
static void TestSilentDisc() {
    SilentDisc d, kNext;
    const std::vector<XactWave> kWaves = MakeNoise({4000, 1000}, d.kData);
    const Bytes kBank = MakeSoundBank({{{{0, 0, 0, 0, Words({0})}}, 0}, {{{0, 0, 0, 0xffff, Words({0})}}, 0},
            {{{12, 0, 0, 0xffff, {}}, {0, 0, 0, 0, Words({0})}}, 0}}, false);
    const Bytes kMemory(d.kData);
    XactVoice kOther;
    kOther.kBins.Change([](XactBins &k) { k.Add(XACT_BIN_FRONT_LEFT, 0, 0); });
    kOther.SetWave(nullptr, 1, kWaves[1], kMemory.data() + kWaves[1].dwOffset, 0, -1);
    auto kStart = std::chrono::steady_clock::now();
    {
        Player p;
        p.kEngine.ReadInBackground();
        p.kEngine.RegisterWaves("test", kWaves, {}, d.Open());
        std::FILE *pNext = kNext.Open();
        IXACTWaveBank *pLevelsWaves = p.kEngine.RegisterWaves("level", kWaves, {}, pNext);
        IXACTSoundBank *pBank = p.kEngine.CreateSoundBank(kBank.data(), kBank.size());
        IXACTSoundSource *pSource = p.kEngine.CreateSoundSource(false);
        std::vector<IXACTSoundCue *> kCues;
        const auto Play = [&](uint32_t dwCue) {
            IXACTSoundCue *pCue = nullptr;
            CHECK(pBank->Prepare(dwCue, 0, &pCue));
            pCue->RegisterNotification(XACT_NOTIFICATION_STOP);
            CHECK(pBank->Play(pCue, pSource, XACT_FLAG_PLAY_PREPARED));
            kCues.push_back(pCue);
        };
        const auto Steps = [&](int nSteps, bool bIdle) {
            int iPeak = 0;
            for (int i = 0; i < nSteps; i++) {
                while (bIdle && !p.kEngine.pReader->IsIdle())
                    std::this_thread::yield();
                iPeak = p.Step();
            }
            return iPeak;
        };
        for (uint32_t i = 0; i < 3; i++)
            Play(i);
        p.Step();
        CHECK(Steps(10, true) > 1000 && !p.kEngine.kMixer.kWaits.dwLate && p.kEngine.kActiveSounds.size() == 3);
        d.Set(true);
        Play(0);  // before the disc comes to it
        CHECK(Steps(90, false) == 0);  // (they had less than three seconds)
        CHECK(p.kEngine.kActiveSounds.size() == 4 && !p.kEngine.kMixer.kWaits.dwLeftOut);
        p.kEngine.kMixer.Add(&kOther);
        kOther.Play();
        CHECK(Steps(140, false) > 1000);
        CHECK(p.Notified(XACT_NOTIFICATION_STOP));
        CHECK(p.kEngine.kActiveSounds.size() == 2 && p.kEngine.kMixer.kWaits.dwLeftOut == 2);
        p.kEngine.kMixer.Remove(&kOther);
        CHECK(Steps(300, false) == 0 && p.kEngine.kActiveSounds.size() == 2);
        d.Set(false);
        CHECK(Steps(3, true) > 1000 && p.kEngine.kActiveSounds.size() == 2);
        // And once more, for good
        d.Set(true);
        CHECK(Steps(90, false) == 0 && d.Wait([&d] { return d.bReading; }));
        for (IXACTSoundCue *pCue : kCues)
            pCue->Stop(XACT_FLAG_STOP_IMMEDIATE | XACT_FLAG_AUTORELEASE);
        pSource->Release();
        // A level's banks go with it, but their files stay open: closing one could wait for the disc, too
        while (XactReader::Reading() < 1.1)
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
        pLevelsWaves->Release();
        CHECK(!kNext.bClosed && !std::fclose(pNext));
        kStart = std::chrono::steady_clock::now();
    }
    CHECK(std::chrono::steady_clock::now() - kStart < std::chrono::seconds(10) && !d.bClosed);
    // (the thread that was left behind has the file)
    d.Set(false);
    CHECK(d.Wait([&d] { return d.bClosed; }));
}
#endif

// The mixer on a thread of its own, as a sound device calls it, while the game plays, moves and stops sounds.
static void TestThreads() {
    const std::filesystem::path kPath = std::filesystem::temp_directory_path() / "fswth-sound-threads";
    const Bytes kWaves = MakeWaveBank();
    std::ofstream(kPath, std::ios::binary).write(reinterpret_cast<const char *>(kWaves.data()), std::streamsize(kWaves.size()));
    const Bytes kBank = MakeSoundBank({{{{0, 0, 0, 0, Words({1})}}, 0}, {{{0, 0, 0, 0xffff, Words({1})}}, 0}}, false);
    {
        IXACTEngine kEngine{IXACTEngine::Parameters{}};
        kEngine.ReadInBackground();
        CHECK(kEngine.RegisterWaveBank(std::fopen(kPath.string().c_str(), "rb"), 0, true));
        IXACTSoundBank *pBank = kEngine.CreateSoundBank(kBank.data(), kBank.size());
        IXACTSoundSource *apSources[8];
        IXACTSoundCue *apEndless[8] = {};
        for (IXACTSoundSource *&p : apSources)
            p = kEngine.CreateSoundSource(true);
        std::atomic<bool> bEnd = false;
        std::atomic<uint32_t> dwBuffers = 0;
        std::thread kMixer([&] {
            std::vector<int16_t> k(2 * 1024);
            for (; !bEnd; dwBuffers++)
                kEngine.Render(k.data(), 1024);
        });
        uint32_t dwDone = 0, dwStops = 0, dwPlayed = 0;
        for (uint32_t i = 0; i < 2000 || dwBuffers < 200; i++) {
            for (uint32_t n = 0; n < 8; n++) {
                IXACTSoundSource *p = apSources[n];
                kEngine.Post([p, i, n] { p->SetPosition(float(i % 7), 0.0f, float(n)); });
                if (!p->IsIdle() || (i + n) % 5)
                    continue;
                const auto lock = kEngine.Lock();
                IXACTSoundCue *pCue = nullptr;
                const bool bEndless = n & 1;
                CHECK(pBank->Prepare(bEndless, bEndless ? 0u : static_cast<uint32_t>(XACT_FLAG_AUTORELEASE), &pCue));
                pCue->RegisterNotification(XACT_NOTIFICATION_STOP);
                CHECK(pBank->Play(pCue, p, XACT_FLAG_PLAY_PREPARED) && !p->IsIdle());
                dwPlayed++;
                if (bEndless)
                    apEndless[n] = pCue;
            }
            if (IXACTSoundCue *pCue = std::exchange(apEndless[i % 8], nullptr)) {
                const auto lock = kEngine.Lock();
                pBank->Stop(1, XACT_FLAG_AUTORELEASE | XACT_FLAG_STOP_IMMEDIATE, pCue);
            }
            // What was ordered before the lock is done when it is had, in the order it was asked for.
            for (uint32_t k = 1; k <= 3; k++)
                kEngine.Post([&dwDone, dw = 3 * i + k] { dwDone = dwDone + 1 == dw ? dw : ~0u; });
            const auto lock = kEngine.Lock();
            CHECK(dwDone == 3 * i + 3);
            kEngine.DoWork();
            XactNotification k;
            while (kEngine.HasNotification() && kEngine.GetNotification(k))
                dwStops += k.eType == XACT_NOTIFICATION_STOP;
            CHECK(kEngine.StreamsInUse() == kEngine.kActiveSounds.size());
        }
        bEnd = true;
        kMixer.join();
        for (IXACTSoundCue *pCue : apEndless)
            if (pCue)
                pBank->Stop(1, XACT_FLAG_AUTORELEASE | XACT_FLAG_STOP_IMMEDIATE, pCue);
        kEngine.StopAllCues();
        kEngine.DoWork();
        for (IXACTSoundSource *p : apSources) {
            CHECK(p->IsIdle());
            p->Release();
        }
        CHECK(dwPlayed > 8 && dwStops > 0 && dwStops <= dwPlayed);
        CHECK(kEngine.kActiveSounds.empty() && pBank->kCues.empty() && !kEngine.StreamsInUse());
    }
    std::filesystem::remove(kPath);
}

int main(int argc, char **argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--engine"))
        return TestEngine();
    if (argc > 1 && !std::strcmp(argv[1], "--data"))
        return TestData();
    TestAdpcm();
    TestCues();
    TestInteractive();
    TestPs2();
    TestStreams();
    TestNextWaves();
#ifdef __GLIBC__
    TestSilentDisc();
#endif
    TestThreads();
    if (!failures)
        std::cout << "ok\n";
    return failures != 0;
}
