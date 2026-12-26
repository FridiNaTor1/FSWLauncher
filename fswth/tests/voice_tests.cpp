// What makes the soldiers talk: buckets, subscribers, orations, subtitles, reports. --data: the tables of the levels of
// FSW_TEST_TH_INSTALL; --dump LEVEL OUT.txt: a level's tables as tools/th/voice.py writes the original's; --play IN.txt:
// what voice.py --play recorded, done by the port's buckets; --sounds [OUT [HOST]]: every line there is has its sound.
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <map>
#include <new>
#include <sstream>
#include <string>
#include <vector>

#include "fswth/ai/CAIGesticulator.h"
#include "fswth/ai/CAIOrator.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOReportmanager.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/LoadSaveList.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CSubtitleManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/tokens.h"
#include "fswth/runtime/sound_output.h"
#include "fswth/sound/CInteractiveMusic.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundEngineXACT.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/spawning/cores/CSoldierCore.h"
#include "fswth/spawning/cores/CVehicleCore.h"
#include "import/campaign.h"
#include "import/sound.h"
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

// The macro events the manager passes on to its group
class Listener {
public:
    Listener() : _zID(ZeroID::Create()) {
        _MVOMacroEvent.Init(*this);
        CAIVOManager::Get().GetMsgGroup().Attach(_zID, false);
    }
    ~Listener() { CAIVOManager::Get().GetMsgGroup().Detach(_zID); }
    ZeroMsgHandlerResult HandleMsg(MVOMacroEvent &Msg) {
        heard.push_back(Msg);
        return PROCESSED_MSGRES;
    }
    ZeroID GetID() { return _zID; }

    ZeroID _zID;
    ZeroMsgHandler<Listener, MVOMacroEvent> _MVOMacroEvent;
    std::vector<MVOMacroEvent> heard;
};

static void InitMessages() {
    static std::vector<unsigned char> memory;
    ZeroMsgManagerImp &manager = ZeroMsgManagerImp::Get();
    const ZeroMsgManager::CInitData init = {0, 0x1000, 100, 1000, 0x600};
    memory.resize(manager.QueryMemSize(init));
    CHECK(manager.Init(init, memory.data(), static_cast<unsigned int>(memory.size())));
}

static void TestTokens() {
    char text[] = ",a,,b:2;c:3";
    Tokens tokens(text);
    CHECK(!std::strcmp(tokens.Next(","), "a"));
    CHECK(!std::strcmp(tokens.Next(",:"), "b"));
    CHECK(!std::strcmp(tokens.Next(";"), "2"));
    CHECK(!std::strcmp(tokens.Next(":"), "c"));
    CHECK(!std::strcmp(tokens.Next(";"), "3"));
    CHECK(!tokens.Next(";") && !tokens.Next(","));
}

static void TestBuckets() {
    CAIVOManager &manager = CAIVOManager::Get();
    ZeroMsgManagerImp &messages = ZeroMsgManagerImp::Get();
    manager.Cleanup();
    manager.SetEnabled(true);
    Listener listener;
    messages.UpdateHandlers();

    // Two hits of 2 fill a bucket of 3; it empties by 1 a second and is deaf for 2 seconds after it spoke.
    char name[] = "test", chained[] = "chained";
    CAIVOBucket bucket(name, 3.0f, 1.0f, 2.0f, 4.0f, 100.0f,
            static_cast<CAIVOBucket::TFlags>(CAIVOBucket::FLAG_THROUGHRADIO | CAIVOBucket::FLAG_FLUSH));
    bucket.AddEvent(VOMICROEVENT_BULLETDETECTED, 2.0f);
    CAIVOSubscriber subscriber(nullptr, CAIVOSubscriber::WILDCARD_NONE, 1.0f, 0.0f, VOHANDSIGNAL_NONE, nullptr,
            CAIVOSubscriber::FLAG_NONE, static_cast<TVOMacroEventType>(CRC(chained).crc), 0.5f);
    CHECK(subscriber._CueName[0] == '\0');
    bucket.AddSubscriber(subscriber);
    manager._Buckets.Append(bucket);
    CAIVOBucket &used = *manager.FindBucketByName(name);
    CHECK(&used == manager.FindBucketByCRC(CRC(name)) && !manager.FindBucketByName(chained));
    CHECK(used._Subscribers.GetCount() == 1 && used._MicroEvents.GetCount() == 1 && used.GetID() == ZeroID(0));

    ZeroVector3 point(1.0f, 2.0f, 3.0f);
    manager.MicroEvent<ZeroVector3 &>(VOMICROEVENT_USMISS, point);
    CHECK(used.GetLevel() == 0.0f);
    manager.MicroEvent<ZeroVector3 &>(VOMICROEVENT_BULLETDETECTED, point);
    CHECK(used.GetLevel() == 2.0f);
    manager.Update(0.5f);
    CHECK(used.GetLevel() == 1.5f);
    manager.MicroEvent<ZeroVector3 &>(VOMICROEVENT_BULLETDETECTED, point);
    CHECK(used.GetLevel() == 0.0f && listener.heard.empty());
    messages.Update(33);
    CHECK(listener.heard.size() == 1 && used._DelayTime == 2.0f);
    if (!listener.heard.empty()) {
        const MVOMacroEvent &event = listener.heard[0];
        CHECK(static_cast<unsigned int>(event._Type) == CRC(name).crc && event._Priority == 4.0f && event._bThroughRadio && event._bFlush);
        CHECK(event._Point.x == 1.0f && event._Point.z == 3.0f);
    }
    // The chain follows after the subscriber's own delay.
    manager.Update(0.25f);
    messages.Update(66);
    CHECK(listener.heard.size() == 1);
    manager.Update(0.25f);
    messages.Update(99);
    CHECK(listener.heard.size() == 2 && static_cast<unsigned int>(listener.heard[1]._Type) == CRC(chained).crc);
    manager.MicroEvent<ZeroVector3 &>(VOMICROEVENT_BULLETDETECTED, point);
    CHECK(used.GetLevel() == 0.0f);
    manager.Update(1.5f);
    CHECK(used._DelayTime == 0.0f);

    // A probability of 0 never speaks, but the event is passed on.
    used._Probability = 0.0f;
    CRandomManager::Get()._aiRand._seed = 1;
    MVOMacroEvent event;
    event._Type = static_cast<TVOMacroEventType>(CRC(name).crc);
    SendMsg(event, manager.GetID(), ZeroID(0));
    messages.Update(132);
    manager.Update(1.0f);
    messages.Update(165);
    CHECK(listener.heard.size() == 3 && CRandomManager::Get()._aiRand._seed == 1 * 0x19660d + 0x3c6ef35f);

    // Nobody listens: a full bucket stays full, and a manager that is off hears nothing.
    char deaf[] = "deaf";
    CAIVOBucket silent(deaf, 1.0f, 0.0f, 0.0f, 1.0f, 100.0f, CAIVOBucket::FLAG_NONE);
    silent.AddEvent(VOMICROEVENT_USMISS, 5.0f);
    manager._Buckets.Append(silent);
    manager.MicroEvent<ZeroVector3 &>(VOMICROEVENT_USMISS, point);
    CHECK(manager.FindBucketByName(deaf)->GetLevel() == 1.0f);
    manager.SetEnabled(false);
    manager.FindBucketByName(deaf)->SetLevel(0.0f);
    manager.MicroEvent<ZeroVector3 &>(VOMICROEVENT_USMISS, point);
    CHECK(manager.FindBucketByName(deaf)->GetLevel() == 0.0f);
    manager.Cleanup();
    CHECK(manager._Buckets.GetCount() == 0);
}

static void TestWildcards() {
    CHECK(CAIVOSubscriber::WildcardFromString("AlphaTeamLeader") == CAIVOSubscriber::WILDCARD_ALPHATEAMLEADER);
    CHECK(CAIVOSubscriber::WildcardFromString(nullptr) == CAIVOSubscriber::WILDCARD_NONE);
    CHECK(CAIVOSubscriber::IsBuddyTeamWildcard(CAIVOSubscriber::WILDCARD_BRAVOBUDDYTEAM12ND));
    CHECK(!CAIVOSubscriber::IsBuddyTeamWildcard(CAIVOSubscriber::WILDCARD_STARBUDDYTEAMLEADER));
    CHECK(!CAIVOSubscriber::IsBuddyTeamWildcard(CAIVOSubscriber::WILDCARD_ROOTBUDDY));
    // A vehicle's or a civilian's core has no role: what lies behind it in memory is not looked at
    alignas(CSoldierCore) static unsigned char space[sizeof(CSoldierCore) + sizeof(CVehicleCore) + sizeof(CCivilianCore)];
    std::memset(space, CAISoldier::ROLE_RIFLEMAN, sizeof space);
    CHECK(CAIVOSubscriber::GetCoreRole(new (space) CVehicleCore) == 0);
    std::memset(space, CAISoldier::ROLE_RIFLEMAN, sizeof space);
    CHECK(CAIVOSubscriber::GetCoreRole(new (space) CCivilianCore) == 0);
    CSoldierCore soldier;
    soldier._iRole = CAISoldier::ROLE_GRENADIER;
    CHECK(CAIVOSubscriber::GetCoreRole(&soldier) == CAISoldier::ROLE_GRENADIER && CAIVOSubscriber::GetCoreRole(nullptr) == 0);
}

static void TestOrations() {
    ZeroVector3 look(4.0f, 5.0f, 6.0f);
    CAIOration a("one", TRIGGER_NONE, CAITeamHandle(), ZeroVector3(1.0f, 2.0f, 3.0f), 2.0f, true, false, true, &look);
    CHECK(a._Flags == (4u | 0x10u | 0x20u) && a._LookAt.y == 5.0f);
    CAIOration b(nullptr, TRIGGER_HOLD, CAITeamHandle(), ZeroVector3(0.0f, 0.0f, 0.0f), 1.0f, false, true, false, nullptr);
    CHECK(b._Flags == 8u && !b._szAudioName[0]);
    ZeroList<CAIOration> list;
    list.InsertSorted(a);
    list.InsertSorted(b);
    list.InsertSorted(a);
    CHECK(list.GetFirst()->info._fPriority == 1.0f && list.GetLast()->info._fPriority == 2.0f);

    CBitStream stream(1024);
    a.LoadSave(&stream, LSP_SAVE);
    CAIOration c;
    CBitStream saved(stream._pBuffer, 1024, false);
    c.LoadSave(&saved, LSP_LOAD);
    CHECK(!std::strcmp(c._szAudioName, "one") && c._Flags == a._Flags && c._kPointAt.z == 3.0f && c.HashState() == a.HashState());
    CHECK(a.HashState() == (a._Flags ^ 0xffffffffu ^ FloatBits(6.0f) ^ FloatBits(2.0f)));
}

static void TestSubtitles() {
    CSubtitleManager &manager = CSubtitleManager::Get();
    CHECK(manager.Setup() && !CSubtitleManager::IsOn());
    char text[] = "text";
    for (int i = 0; i < 12; i++)
        manager.CreateSubtitle(text, nullptr, 5.0f + static_cast<float>(i), nullptr, false);
    CHECK(manager._Subtitles.GetFirst()->info._TimeLeft == 16.0f);
    manager.Update(1.0f);
    CHECK(manager._Subtitles.GetCount() == 12 && manager._Subtitles.GetLast()->info._bDie);
    manager.Update(1.0f);
    CHECK(manager._Subtitles.GetCount() == 11 && manager._Subtitles.GetLast()->info._TimeLeft == 4.0f);
    manager.Update(5.0f);
    CHECK(manager._Subtitles.GetCount() == 9);
    manager.Cleanup();
    CHECK(manager._Subtitles.GetCount() == 0);
}

// ---- The game's tables ----------------------------------------------------------------------------------------------

// The list has the lines of all releases, a PS2's disc not all their sounds: "Medic!" as said under fire, for one.
static void TestMissingSounds() {
    const unsigned int cue = speech_lengths::GetCue("sgt.medic", VO_TABLE_MAIN).crc;
    const auto lacks = [](const char *line, VO_TABLE table, int variation) {
        return speech_lengths::IsLacking(speech_lengths::GetCue(line, table), CRC(line), variation);
    };
    std::string table;
    for (const unsigned int value : {cue, 700u})
        for (int i = 0; i < 4; i++)
            table += static_cast<char>(value >> 8 * i);
    CHECK(speech_lengths::Use(table));
    CHECK(!lacks("sgt.medic.u", VO_TABLE_MAIN, 0));  // an Xbox's: its list has lines without a sound, too
    CHECK(speech_lengths::Use(std::string("\0\0\0\0\1\0\0\0", 8) + table));
    CHECK(!lacks("sgt.medic", VO_TABLE_MAIN, 0));
    CHECK(lacks("sgt.medic", VO_TABLE_LEVEL, 0));
    CHECK(lacks("sgt.medic", VO_TABLE_MAIN, 1));
    CHECK(lacks("sgt.medic.u", VO_TABLE_MAIN, 0));
    CHECK(lacks("sgt.medic.native", VO_TABLE_MAIN, 0));
    speech_lengths::Forget();
}

// A scene goes on when the speaker's mouth stands still. That takes as long as the host's, also for a line that this machine
// doesn't have, and stops with the man's animations.
static void TestTalking() {
    const CRC line("no such line"), other("nor this one");
    CRC mouth(line);
    mouth.Append(".mouth");
    std::string table;
    for (const unsigned int value : {mouth.crc, 30u})
        for (int i = 0; i < 4; i++)
            table += static_cast<char>(value >> 8 * i);
    CHECK(speech_lengths::Use(table));
    CHECK(speech_lengths::Mouth(line) == 30 && speech_lengths::Mouth(other) == -1);
    CAnimHead head;
    const auto time = [&](float start) {
        head.StartTalking(line, start);
        int steps = 0;
        for (; head.IsTalking() && steps < 1000; steps++)
            head.UpdateTalking(1.0f / 30.0f);
        return static_cast<float>(steps) / 30.0f;
    };
    const float length = time(0.0f), later = time(-0.5f);
    CHECK(length > 2.0f && length < 2.2f);  // 15 pictures a second
    CHECK(later > length + 0.45f && later < length + 0.55f);  // over the radio
    CHECK(!head.HasAnimation());  // there is nothing to show
    head.StartTalking(other, 0.0f);
    CHECK(!head.IsTalking());
    head.StartTalking(line, 0.0f);
    head.StopAnimation();
    CHECK(!head.IsTalking());
    speech_lengths::Forget();
}

static std::string Bits(float value) {
    char text[16];
    std::snprintf(text, sizeof text, "%08x", FloatBits(value));
    return text;
}

static std::string Hex(unsigned int value, const char *format = "%08x") {
    char text[16];
    std::snprintf(text, sizeof text, format, value);
    return text;
}

static std::vector<std::string> Tables() {
    std::vector<std::string> lines;
    CAIVOManager &manager = CAIVOManager::Get();
    for (auto b = manager._Buckets.GetHead(); b; b++) {
        CAIVOBucket &bucket = *b;
        lines.push_back("bucket " + Hex(bucket._Name.crc) + " " + Bits(bucket._Size) + " " + Bits(bucket._Decay) + " " + Bits(bucket._Delay)
                + " " + Bits(bucket._Priority) + " " + Bits(bucket._Probability) + " " + Hex(bucket._Flags, "%x"));
        for (auto e = bucket._MicroEvents.GetHead(); e; e++)
            lines.push_back("event " + Hex((*e)._Type) + " " + Bits((*e)._Weight));
        for (auto w = bucket._Subscribers.GetHead(); w; w++) {
            CAIVOSubscriber &who = *w;
            std::string line = "who " + Hex(who._Wildcard) + " " + Bits(who._Priority) + " " + Bits(who._Probability) + " " + Hex(who._HandSignal)
                    + " " + Hex(who._Flags, "%x") + " " + Hex(who._ChainEvent) + " " + Bits(who._PreDelay) + " '" + who._CueName + "'";
            for (auto c = who._Soldiers.GetHead(); c; c++)
                line += " " + Hex((*c)->_cCoreName.crc);
            lines.push_back(line);
        }
    }
    return lines;
}

static bool Prepare() {
    const char *pszRoot = std::getenv("FSW_TEST_TH_INSTALL");
    if (!pszRoot || !*pszRoot) {
        std::cout << "SKIPPED: FSW_TEST_TH_INSTALL is not set\n";
        return false;
    }
    files::SetDataFolder(pszRoot);
    CSoundEngineXACT::Get();
    return true;
}

static bool LoadTables(const std::string &level) {
    CAIVOManager::Get().Cleanup();
    return LoadLevel(("D:\\chapters\\" + level).c_str()) && CAIVOManager::Get().Setup();
}

static int TestData() {
    if (!Prepare())
        return 77;
    size_t levels = 0, buckets = 0, lines = 0, reports = 0;
    for (const auto &path : test::InstalledLevels(files::DataFolder())) {
        const std::string name = path.filename().string();
        const bool bRead = LoadTables(name);
        levels++;
        buckets += static_cast<size_t>(CAIVOManager::Get()._Buckets.GetCount());
        lines += Tables().size();
        if (!bRead)
            std::cerr << name << ": no voice tables\n";
        CHECK(bRead);
        CAIVOReportManager &manager = CAIVOReportManager::Get();
        manager._reports.RemoveAll();
        if (manager.Setup())
            reports += static_cast<size_t>(manager._reports.GetCount());
    }
    std::cout << levels << " levels, " << buckets << " buckets, " << lines << " lines, " << reports << " reports\n";
    CHECK(levels && buckets);
    return failures != 0;
}

// Every line of a level that can be chosen, with the banks its chapter has: on a copy of the PS2's something is said for each of
// which it has any version, and only there the plain one is ever taken instead. `pszOut`: a folder for the level's table
// of lengths and what was chosen; `pszHost`: such a folder of another copy, whose table counts then.
static int TestLevelSounds(const std::string &level, const std::string &chapter, const char *pszOut, const char *pszHost) {
    const char *pszRoot = std::getenv("FSW_TEST_TH_INSTALL");
    if (!pszRoot || !*pszRoot)
        return 77;
    files::SetDataFolder(pszRoot);
    frame::Options options;
    options.hidden = true;
    options.step = 33;
    sound_output::Options sound;
    sound.device = false;
    CHECK(frame::Init(options));
    sound_output::Init(sound);
    CSoundEngineXACT::Get();
    CSoundEngine &engine = CSoundEngine::Get();
    std::snprintf(CCampaignManager::_pakName, sizeof CCampaignManager::_pakName, "%s", level.c_str());
    CHECK(LoadTables(level + ".pak"));
    const bool bPs2 = engine.LoadPs2Sounds(("FSW2ACH" + chapter).c_str());
    if (!bPs2) {
        CHECK(engine.RegisterWaveBank("UI-Mem", nullptr, 0) && engine.RegisterWaveBank("Ingame-Mem", nullptr, 0));
        CHECK(engine.LoadWaveBank("SpeechCommon-HD", 250, 0) && engine.LoadWaveBank(("SpeechChapter" + chapter + "-HD").c_str(), 250, 0));
    }
    const std::vector<uint8_t> data = test::ReadInstalledFile(files::DataFolder() / ("chapters/" + level + ".pak"));
    fswth::import::WldPak pak;
    std::vector<fswth::import::PakSoundBank> banks;
    CHECK(pak.load(data) && fswth::import::ReadPakSoundBanks(pak, banks));
    for (const auto &bank : banks)
        if (!bank.data.empty())
            CHECK(engine.RegisterSoundBank(const_cast<uint8_t *>(bank.data.data()), static_cast<int>(bank.data.size())));
    const auto *texts = pak.findFile("English.vo");
    CHECK(texts && LoadLipData(reinterpret_cast<const char *>(&pak.sys()[pak.voTable()]), texts->data.data(), static_cast<int>(texts->data.size())));
    // and the scenes with theirs
    CCinematicManager::Get().Cleanup();
    CCinematicManager::Get().CacheCinFiles(false);
    const std::string own = speech_lengths::Own();
    std::string table = own;
    if (pszHost) {
        std::ifstream file(std::filesystem::path(pszHost) / (level + ".lengths"), std::ios::binary);
        table.assign(std::istreambuf_iterator<char>(file), {});
        CHECK(!table.empty());
    }
    CHECK(speech_lengths::Use(table));

    // The cue is the bank's name and the line's, which nobody knows here: only their numbers. This is what a bank's name
    // adds to a line of so many letters.
    std::vector<unsigned int> prefixes;
    for (const VO_TABLE kind : {VO_TABLE_MAIN, VO_TABLE_LEVEL, VO_TABLE_COMMON}) {
        unsigned int crc = speech_lengths::GetCue("", kind).crc;
        for (int i = 0; i < 80; i++) {
            crc = crc << 8 ^ zeroCRCTable.table32[crc >> 24];
            prefixes.push_back(crc);
        }
    }
    const auto append = [](CRC crc, const char *text) {
        crc.Append(text);
        return crc;
    };
    const auto way = [&](CRC crc, int n) { return n > 0 ? append(crc, ("." + std::to_string(n)).c_str()) : crc; };
    std::vector<std::pair<CRC, int>> lines;  // with the number of ways to say it
    for (auto *node = GetVOTables().first; node; node = node->next) {
        for (const VOLine &line : node->info->_Lines)
            lines.push_back({line.key, 0});
        for (const VOVariation &variation : node->info->_Variations)
            lines.push_back({variation.key, variation.of.count});
    }
    const auto ways = [&](CRC line) {
        const auto it = std::ranges::find_if(lines, [&](const auto &one) { return one.first == line && one.second > 0; });
        return it != lines.end() ? it->second : FindSubtitleLine(line) ? 0 : -1;
    };
    int said = 0, plainForNative = 0, plainForStressed = 0, silent = 0;
    unsigned int chosen = 0;
    const auto choose = [&](CRC cue) {
        silent += !speech_lengths::Exists(cue);
        chosen = chosen * 31 + cue.crc;
        said++;
    };
    const uint32_t random = CRandomManager::Get().HashState();
    std::string wrong;
    for (const auto &[line, count] : lines) {
        for (const unsigned int prefix : prefixes) {
            const CRC cue(static_cast<int>(line.crc ^ prefix));
            if (!speech_lengths::Exists(way(cue, count > 0 ? speech_lengths::Wording(cue, line, 1) : 0)))
                continue;
            for (int n = count > 0 ? 1 : 0; n <= count; n++) {
                const int taken = n > 0 ? speech_lengths::Wording(cue, line, n) : 0;
                const CRC full = way(cue, taken), native = append(way(line, taken), ".native");
                choose(full);
                if (FindSubtitleLine(native)) {
                    const CRC fullNative = append(full, ".native");
                    const bool bNative = CAIOrator::HasNative(native, fullNative);
                    plainForNative += !bNative;
                    choose(bNative ? fullNative : full);
                }
            }
            const CRC stressed = append(line, ".u"), fullStressed = append(cue, ".u");
            if (const int others = ways(stressed); others >= 0) {
                for (int n = others > 0 ? 1 : 0; n <= others; n++) {
                    const bool bStressed = !speech_lengths::IsLacking(fullStressed, stressed, n);
                    plainForStressed += !bStressed;
                    choose(bStressed ? way(fullStressed, n > 0 ? speech_lengths::Wording(fullStressed, stressed, n) : 0)
                                     : way(cue, count > 0 ? speech_lengths::Wording(cue, line, 1) : 0));
                }
            }
        }
    }
    CHECK(said > 1000 || level == "MO_MPmonastery");
    const bool bLacking = table.starts_with(std::string(4, '\0'));  // the table that counts is a PS2's
    CHECK(bLacking == (pszHost ? bLacking : bPs2));
    CHECK(bLacking ? silent == 0 : plainForNative == 0 && plainForStressed == 0);
    CHECK(random == CRandomManager::Get().HashState());
    std::printf("%s, chapter %s: %d choices %08x, %d without a sound; the plain one for the native %d times, for the stressed %d\n",
            level.c_str(), chapter.c_str(), said, chosen, silent, plainForNative, plainForStressed);
    if (pszOut)
        std::ofstream(std::filesystem::path(pszOut) / (level + ".lengths"), std::ios::binary) << own;
    std::fflush(stdout);
    std::_Exit(failures != 0);
}

static int TestSounds(const char *pszSelf, const char *pszOut, const char *pszHost) {
    if (!Prepare())
        return 77;
    // Which chapter's speech a level has is in the campaigns.
    std::map<std::string, int> chapters;
    for (const std::string &name : import::ReadCampaignList(test::ReadInstalledFile(files::DataFolder() / "campaigns" / "campaigns.ini"))) {
        const std::vector<uint8_t> data = test::ReadInstalledFile(files::DataFolder() / "campaigns" / name);
        import::CampaignFile campaign;
        CHECK(campaign.read(data));
        for (const import::CamLevel &level : campaign.levels) {
            const std::string file(import::FixedString(level.file));
            chapters.emplace(file.substr(0, file.find('.')), level.flags & CamLevel::FLAG_CHAPTERVO ? level.vochapter : 1);
        }
    }
    CHECK(chapters.size() == std::size(test::kLevels));
    for (const auto &[level, chapter] : chapters) {
        const std::string command = "\"" + std::string(pszSelf) + "\" --sounds-of " + level + " " + std::to_string(chapter) + " \""
                + (pszOut ? pszOut : "") + "\" \"" + (pszHost ? pszHost : "") + "\"";
        CHECK(std::system(command.c_str()) == 0);
    }
    return failures != 0;
}

static int Dump(const char *pszLevel, const char *pszOut) {
    if (!Prepare())
        return 77;
    CHECK(LoadTables(pszLevel));
    std::ofstream file(pszOut);
    for (const std::string &line : Tables())
        file << line << "\n";
    CHECK(file.good());
    return failures != 0;
}

// The first chapter's music on the engine's variable 0
static bool PrepareMusic() {
    if (!Prepare())
        return false;
    frame::Options options;
    options.hidden = true;
    options.step = 33;
    sound_output::Options sound;
    sound.device = false;
    CHECK(frame::Init(options));
    sound_output::Init(sound);
    CHECK(LoadLevel("D:\\chapters\\OT_oldtownridealong.pak"));
    const std::vector<uint8_t> data = test::ReadInstalledFile(files::DataFolder() / "chapters/OT_oldtownridealong.pak");
    fswth::import::WldPak pak;
    std::vector<fswth::import::PakSoundBank> banks;
    CHECK(pak.load(data) && fswth::import::ReadPakSoundBanks(pak, banks));
    CSoundEngine &engine = CSoundEngine::Get();
    for (const auto &bank : banks)
        if (!bank.data.empty())
            CHECK(engine.RegisterSoundBank(const_cast<uint8_t *>(bank.data.data()), static_cast<int>(bank.data.size())));
    CHECK(engine.LoadWaveBank("Music-DVD", 1000, 0));
    CHECK(CInteractiveMusic::Get().Init("Music::mu_OT"));
    return true;
}

static float Float(const std::string &bits) {
    return std::bit_cast<float>(static_cast<uint32_t>(std::stoul(bits, nullptr, 16)));
}

// The buckets as recorded get the recorded events and times; at every "state" their levels and delays must be the
// original's, bit by bit.
static int Play(const char *pszIn) {
    std::ifstream file(pszIn);
    CHECK(file.good());
    InitMessages();
    CAIVOManager &manager = CAIVOManager::Get();
    manager.SetEnabled(true);
    CAIVOBucket *pBucket = nullptr;
    const bool bMusic = std::getenv("FSW_TEST_TH_INSTALL") && PrepareMusic();
    int steps = 0, loudest = 0;
    size_t updates = 0, micro = 0, macro = 0, states = 0, full = 0, wantedFull = 0, wrong = 0;
    std::string line, before;
    bool bFirst = true;
    while (std::getline(file, line)) {
        std::istringstream in(line);
        std::vector<std::string> w;
        for (std::string word; in >> word;)
            w.push_back(word);
        const auto number = [&](size_t i) { return static_cast<int>(std::stoul(w[i], nullptr, 16)); };
        const auto find = [&] { return manager.FindBucketByCRC(CRC(number(1))); };
        if (w[0] == "bucket") {
            CAIVOBucket bucket(const_cast<char *>(""), Float(w[2]), Float(w[3]), Float(w[4]), Float(w[5]), Float(w[6]),
                    static_cast<CAIVOBucket::TFlags>(number(7)));
            bucket._Name = CRC(number(1));
            manager._Buckets.Append(bucket);
            pBucket = &manager._Buckets.GetLast()->info;
        } else if (w[0] == "event") {
            pBucket->_MicroEvents.Append({static_cast<TVOMicroEventType>(number(1)), Float(w[2])});
        } else if (w[0] == "who") {
            CAIVOSubscriber who(nullptr, CAIVOSubscriber::WILDCARD_NONE);
            pBucket->AddSubscriber(who);
        } else if (w[0] == "state") {
            CAIVOBucket &bucket = *find();
            if (before != "state")
                bFirst = states == 0;
            if (bFirst) {
                bucket._Level = Float(w[2]);
                bucket._DelayTime = Float(w[3]);
            } else if (Bits(bucket._Level) != w[2] || Bits(bucket._DelayTime) != w[3]) {
                if (wrong++ < 5)
                    std::cerr << "after " << updates << " updates bucket " << w[1] << " has " << Bits(bucket._Level) << " " << Bits(bucket._DelayTime)
                              << ", the original " << w[2] << " " << w[3] << "\n";
            }
            states++;
        } else if (w[0] == "update") {
            manager.Update(Float(w[1]));
            updates++;
        } else if (w[0] == "micro") {
            CAIVOBucket &bucket = *find();
            const float level = bucket._Level;
            bucket.ProcessMicroEvent(static_cast<TVOMicroEventType>(number(2)));
            full += bucket._Level < level;
            micro++;
        } else if (w[0] == "activate") {
            wantedFull++;
        } else if (w[0] == "music" && bMusic) {
            CInteractiveMusic &music = CInteractiveMusic::Get();
            if (!music._bPlaying) {
                CHECK(music.Play(CRC(), false) && music._bPlaying);
                music._lIntensity = std::stoi(w[2]);
                music._bIdle = false;  // it began long ago
            }
            frame::Begin();
            CSoundEngine::Get().Update(Float(w[1]));
            music.Update(Float(w[1]));
        } else if (w[0] == "intensity" && bMusic) {
            steps++;
            if (CInteractiveMusic::Get().GetIntesity() != std::stoi(w[1]) && wrong++ < 5)
                std::cerr << "after " << updates << " updates the music is at " << CInteractiveMusic::Get().GetIntesity() << ", the original's at "
                          << w[1] << "\n";
            loudest = std::max(loudest, std::stoi(w[1]));
        } else if (w[0] == "macro") {
            MVOMacroEvent event;
            event._Type = static_cast<TVOMacroEventType>(number(1));
            find()->ProcessMacroEvent(event);
            macro++;
        }
        before = w[0];
    }
    std::cout << updates << " updates, " << micro << " small events, " << macro << " large ones, " << states << " states, " << wrong
              << " differ; " << steps << " steps of music up to " << loudest << "; full " << full << " times, in the original " << wantedFull << "\n";
    CHECK(updates && states && !wrong);
    return failures != 0;
}

int main(int argc, char **argv) {
    if (argc > 1 && !std::strcmp(argv[1], "--data"))
        return TestData();
    if (argc > 3 && !std::strcmp(argv[1], "--dump"))
        return Dump(argv[2], argv[3]);
    if (argc > 2 && !std::strcmp(argv[1], "--play"))
        return Play(argv[2]);
    const auto folder = [&](int i) { return argc > i && *argv[i] ? argv[i] : nullptr; };
    if (argc > 1 && !std::strcmp(argv[1], "--sounds"))
        return TestSounds(argv[0], folder(2), folder(3));
    if (argc > 3 && !std::strcmp(argv[1], "--sounds-of"))
        return TestLevelSounds(argv[2], argv[3], folder(4), folder(5));
    InitMessages();
    TestTokens();
    TestBuckets();
    TestWildcards();
    TestOrations();
    TestSubtitles();
    TestMissingSounds();
    TestTalking();
    if (!failures)
        std::cout << "ok\n";
    return failures != 0;
}
