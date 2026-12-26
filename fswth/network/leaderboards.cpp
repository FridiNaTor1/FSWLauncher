#include "fswth/network/leaderboards.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string_view>
#include <thread>
#include <utility>

#include "engine/platform/sha256.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/loadsave/coop_save.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/network/CNetManager.h"
#include "fswth/network/CNetState.h"
#include "fswth/network/game_content.h"
#include "fswth/network/live_service.h"
#include "fswth/runtime/files.h"
#include "fswth/runtime/strings.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"
#include "network/account_store.h"
#include "network/socket.h"
#include "network/warriorspy.h"

namespace fswth::leaderboards {

namespace spy = fsw::warriorspy;
using spy::AccountStatus;
using spy::BoardReply;
using Clock = std::chrono::steady_clock;
using Key = std::array<uint8_t, 16>;

namespace {

// ---- Requests ----

// One request on a thread of its own. Whoever does not want the answer any more forgets it.
struct Job {
    std::mutex mutex;
    bool bDone = false;
    std::optional<BoardReply> reply;  // none: no server
};
using Work = std::function<BoardReply(const std::string &server, const spy::RunAccount &account)>;

std::shared_ptr<Job> Start(Work work) {
    auto job = std::make_shared<Job>();
    const auto account = spy::rememberedAccount();
    if (!account) {
        job->bDone = true;
        return job;
    }
    std::thread([job, account = *account, host = spy::host, work = std::move(work)] {
        std::optional<BoardReply> reply;
        try {
            reply = work(spy::addressText(spy::resolveAddress(host, 0)), account);
        } catch (const std::exception &error) {
            std::printf("WarriorSpy: leaderboards: %s\n", error.what());
        }
        std::lock_guard lock(job->mutex);
        job->reply = std::move(reply);
        job->bDone = true;
    }).detach();
    return job;
}

bool IsDone(const std::shared_ptr<Job> &job) {
    std::lock_guard lock(job->mutex);
    return job->bDone;
}

std::shared_ptr<Job> StartReading(const Query &query) {
    static constexpr const char *NAMES[] = {"rank", "bottom", "around", "friends", "player"};
    return Start([query, host = spy::host](const std::string &server, const spy::RunAccount &account) {
        return spy::boardRead(server, host, live_service::kTitle, account.requestName(), account.requestSecret(),
                query.board, NAMES[static_cast<int>(query.view)], query.at, query.count);
    });
}

// ---- State ----


struct RankOf {
    uint32_t rank = 0xffffffff;
    bool bWanted = true;
    Clock::time_point asked{};
};
constexpr auto kRankIsNew = std::chrono::seconds(60);

struct {
    Run run;
    bool bNamed = false;  // `run.id` is known: at the mission's start the turns don't belong to it yet
    std::string whyNot;

    std::vector<Waiting> waiting;
    std::u16string profile;  // whose they are
    bool bLoaded = false;
    std::vector<Waiting> gone;  // the server has them, or they are too old: another game's file may still name them
    std::shared_ptr<Job> handing;
    Waiting handed;
    Clock::time_point next{};
    unsigned failures = 0;
    // Boards and contents the server does not count at present; asked for again after another sign-in
    std::vector<std::pair<uint32_t, std::string>> notNow;
    Clock::time_point notNowSince{};
    bool bWasIn = false;

    std::shared_ptr<Job> reading;
    State state = State::None;
    int64_t players = 0;
    std::vector<BoardLine> lines;

    std::map<std::pair<int, uint32_t>, RankOf> ranks;
    std::shared_ptr<Job> ranking;
    std::pair<int, uint32_t> rankingWhom;
    Clock::time_point nextRank{};
} g;

// ---- Numbers ----

template <size_t N>
void Put(fsw::Sha256 &hash, const std::array<uint8_t, N> &bytes) {
    hash.update(bytes.data(), N);
}

void Put(fsw::Sha256 &hash, uint32_t value) {
    const uint8_t bytes[4] = {static_cast<uint8_t>(value >> 24), static_cast<uint8_t>(value >> 16),
            static_cast<uint8_t>(value >> 8), static_cast<uint8_t>(value)};
    hash.update(bytes, sizeof bytes);
}

Key KeyOf(fsw::Sha256 &hash) {
    uint8_t digest[32];
    hash.digest(digest);
    Key key;
    std::copy_n(digest, key.size(), key.begin());
    return key;
}

Key Derive(std::string_view what, const Key &from) {
    fsw::Sha256 hash;
    hash.update(what.data(), what.size());
    Put(hash, from);
    return KeyOf(hash);
}

// The same on every machine of the game, another one after each start. Only while the mission runs.
Key Session() {
    const CNetManager &manager = CNetManager::Get();
    fsw::Sha256 hash;
    std::array<uint8_t, sizeof(XNKID)> game;
    std::memcpy(game.data(), &manager._game._key._xnHostKeyID, game.size());
    Put(hash, game);
    Put(hash, manager._epoch);
    Put(hash, static_cast<uint32_t>(CSettings::Get()._currentLevel.crc));
    return KeyOf(hash);
}

const Key &RunId() {
    if (!g.bNamed) {
        g.run.id = Derive("run", Session());
        g.bNamed = true;
    }
    return g.run.id;
}

// ---- The profile's file ----

constexpr char kFile[] = "Leaderboards";
constexpr uint32_t kDaysNotCounted = 30;  // then such a result goes
constexpr uint32_t kFileBytes = 64 * 1024, kBegin = 0x4c425131;  // "LBQ1"

bool IsProfileKept(const CProfileManager &profiles) {
    return profiles._saveDefault || !const_cast<CProfileManager &>(profiles).IsProfileDefault();
}

// Two accounts can have played the same game.
bool IsSame(const Waiting &a, const Waiting &b) {
    return a.result.id == b.result.id && a.account == b.account && a.host == b.host;
}

bool Has(const std::vector<Waiting> &entries, const Waiting &entry) {
    return std::any_of(entries.begin(), entries.end(), [&](const Waiting &other) { return IsSame(other, entry); });
}

std::vector<Waiting> ReadFile(CProfileManager &profiles) {
    CBitStream stream(kFileBytes);
    return profiles.GetStream(&stream, kFile, profiles._currentProfile) ? Read(stream) : std::vector<Waiting>{};
}

void Save() {
    CProfileManager &profiles = CProfileManager::Get();
    if (!g.bLoaded || !IsProfileKept(profiles) || g.profile != profiles._currentProfile._name.GetString())
        return;
    const files::Behind behind;
    // A second game with the same profile may have written its results since.
    std::vector<Waiting> all = ReadFile(profiles);
    std::erase_if(all, [](const Waiting &entry) { return Has(g.waiting, entry) || Has(g.gone, entry); });
    all.insert(all.end(), g.waiting.begin(), g.waiting.end());
    if (all.size() > kMostWaiting)
        all.erase(all.begin(), all.end() - kMostWaiting);
    g.waiting = std::move(all);
    if (g.waiting.empty()) {
        profiles.DeleteProfileFile(kFile, profiles._currentProfile);
        return;
    }
    CBitStream stream(kFileBytes);
    Write(g.waiting, stream);
    if (!profiles.SaveStream(&stream, kFile, profiles._currentProfile))
        std::printf("leaderboards: the results that wait could not be written\n");
}

void Load() {
    CProfileManager &profiles = CProfileManager::Get();
    const std::u16string name = profiles._currentProfile._name.GetString();
    if (g.bLoaded && g.profile == name)
        return;
    g.bLoaded = true;
    g.profile = name;
    g.gone.clear();
    const files::Behind behind;
    g.waiting = ReadFile(profiles);
}

// ---- What the machine that plays has seen ----

std::vector<int64_t> Columns(CScoreManager &scores, CScoreTarget &target) {
    using Feats = CFeatTable::CFeatData;
    return {scores.GetFilteredOverallPerformance(&target), target.GetFeatCount(Feats::FC_A), target.GetFeatCount(Feats::FC_B),
            target.GetFeatCount(Feats::FC_C), target.GetFeatCount(Feats::FC_D), target.GetFeatCount(Feats::FC_Z)};
}

std::vector<int64_t> Counters(CScoreTarget &target) {
    std::vector<int64_t> counters;
    for (unsigned char feat = 0; feat < 32; feat++)
        counters.push_back(std::clamp(target.GetFeatCount(feat), 0, 999));
    return counters;
}

void PutNumbers(BoardResult &result, CScoreManager &scores, CScoreTarget &target) {
    result.columns = Columns(scores, target);
    result.counters = Counters(target);
}

int AccountOf(const CPlayer &player) {
    return static_cast<int>(player._playerID._xuid.qwUserID);
}

// Empty: `result` is what the game brought
std::string Make(BoardResult &result, int &account) {
    const CNetState &state = CNetState::Get();
    CScoreManager &scores = CScoreManager::Get();
    CCampaignManager &campaigns = CCampaignManager::Get();
    // Also while the server can't be reached: the account is the one that has played, its result waits.
    const live_service::SignInState &signIn = live_service::GetSignIn();
    account = signIn.account;
    if (!state.IsSessionRunning())
        return "not an online game";
    if (CReplayManager::Get().GetPlaybackStream())
        return "a replay";
    if (!account || signIn.state == live_service::SignIn::Out)
        return "nobody is signed in";
    if (scores._bGameAborted)
        return "the game was broken off";
    if (scores._bDebugUsed)
        return "the debug menu was used";
    const CPlayer *const pPlayer = CPlayerManager::Get().GetPlayer(CNetManager::Get()._game.GetLocalPlayer(0));
    if (!pPlayer || AccountOf(*pPlayer) != account)
        return "somebody else has signed in";
    if (pPlayer->_bIsSpectator)
        return "only watched";
    const CRC level = CSettings::Get()._currentLevel;
    if (!campaigns.CampaignExistsFromLevel(level))
        return "no such mission";
    const CCampaign &campaign = campaigns.GetCampaign(campaigns.GetCampaignFromLevel(level));
    if (campaign._DLPath || campaign._LevelCount < 1 || campaign._Levels->leaderboard < 0)
        return "a mission without a board";
    const uint32_t content = game_content::Of(level);
    if (!content)
        return "the mission's files can't be told";
    CScoreTarget *const pTarget = scores.FindPlayerScoreTarget(pPlayer->_playerID);
    if (!pTarget)
        return "no score";
    const bool bWon = pPlayer->_cFactionName == scores._cWinningFaction;
    const Key session = Session();
    if (campaigns.IsVSMultiplayer()) {
        result.id = Derive("game", session);
    } else {
        if (!g.run.bOnline)
            return "not played online from its start";
        result.id = bWon ? Derive("won", RunId()) : Derive("game", session);
    }
    result.board = static_cast<uint32_t>(campaign._Levels->leaderboard);
    result.seconds = ZeroTime::GetSimTime().GetTimeMs() / 1000;  // it goes on from a save's
    char text[9];
    std::snprintf(text, sizeof text, "%08x", content);
    result.content = text;
    result.session.assign(session.begin(), session.end());
    scores.UpdateFeatData();
    PutNumbers(result, scores, *pTarget);
    for (auto *pNode = CPlayerManager::Get()._PlayerList.first; pNode; pNode = pNode->next) {
        const CPlayer &other = *pNode->info;
        CScoreTarget *const pOther = scores.FindPlayerScoreTarget(other._playerID);
        if (!pOther || !AccountOf(other) || AccountOf(other) == account || other._bIsSpectator || !other._bInGame)
            continue;
        BoardResult his;
        his.board = result.board;
        his.session = result.session;
        PutNumbers(his, scores, *pOther);
        result.witness += spy::boardWitness(AccountOf(other), his);
    }
    return {};
}

// ---- Handing in ----

// Keeps the wait short while the player looks at the scores and long while there is no server
void Pause(std::chrono::seconds least) {
    g.next = Clock::now() + std::max(least, std::chrono::seconds(15 << std::min(g.failures, 6u)));
    g.failures++;
}

uint32_t UnixTime() {
    return static_cast<uint32_t>(std::time(nullptr));
}

void Forget(const Waiting &gone) {
    if (std::erase_if(g.waiting, [&](const Waiting &entry) { return IsSame(entry, gone); })) {
        g.gone.push_back(gone);
        Save();
    }
}

// The server may only have forgotten to list a new version's content: the result waits, and others of the same are not
// even offered. Not by the clock but at a sign-in, and not at each of a connection that breaks all the time.
void PutOff() {
    const BoardResult &result = g.handed.result;
    std::printf("WarriorSpy: leaderboards: board %u, content %s does not count at present\n", result.board, result.content.c_str());
    if (g.notNow.empty())
        g.notNowSince = Clock::now();
    g.notNow.emplace_back(result.board, result.content);
    const uint32_t now = UnixTime();
    if (now > g.handed.made && now - g.handed.made > kDaysNotCounted * 24 * 3600)
        Forget(g.handed);
}

bool IsPutOff(const BoardResult &result) {
    return std::find(g.notNow.begin(), g.notNow.end(), std::pair(result.board, result.content)) != g.notNow.end();
}

void Finish(const std::optional<BoardReply> &reply) {
    const auto status = reply ? reply->status : AccountStatus::BadRequest;
    if (!reply)
        return Pause({});
    if (status == AccountStatus::NotCounted) {
        g.failures = 0;
        return PutOff();
    }
    if (status != AccountStatus::Ok && status != AccountStatus::Implausible) {
        std::printf("WarriorSpy: leaderboards: %s, later again\n", status == AccountStatus::BadRequest ? "the server has none"
                : status == AccountStatus::Full ? "the server can't store anything now" : spy::accountMessage(status));
        return Pause(std::chrono::minutes(status == AccountStatus::Limited ? 10 : 30));
    }
    if (status == AccountStatus::Implausible)
        std::printf("WarriorSpy: leaderboards: the server does not take a result\n");
    else
        std::printf("WarriorSpy: leaderboards: %s, rank %lld of %lld\n", reply->counted ? "counted" : "had been counted",
                static_cast<long long>(reply->rank), static_cast<long long>(reply->players));
    g.failures = 0;
    g.next = {};
    Forget(g.handed);
    for (auto &[whom, rank] : g.ranks)
        rank.bWanted = true;
}

void UpdateHanding() {
    if (g.handing) {
        if (!IsDone(g.handing))
            return;
        const auto job = std::exchange(g.handing, nullptr);
        Finish(job->reply);
    }
    Load();
    const live_service::SignInState &signIn = live_service::GetSignIn();
    const bool bIn = signIn.state == live_service::SignIn::In;
    if (bIn && !std::exchange(g.bWasIn, bIn) && Clock::now() - g.notNowSince > std::chrono::hours(1))
        g.notNow.clear();
    g.bWasIn = bIn;
    if (!bIn || g.waiting.empty() || Clock::now() < g.next)
        return;
    const auto it = std::find_if(g.waiting.begin(), g.waiting.end(),
            [&](const Waiting &entry) { return entry.account == signIn.account && entry.host == spy::host && !IsPutOff(entry.result); });
    if (it == g.waiting.end())
        return;
    g.handed = *it;
    g.handing = Start([result = it->result, host = spy::host](const std::string &server, const spy::RunAccount &account) {
        return spy::boardResult(server, host, live_service::kTitle, account.requestName(), account.requestSecret(), result);
    });
}

void UpdateReading() {
    if (!g.reading || !IsDone(g.reading))
        return;
    const auto job = std::exchange(g.reading, nullptr);
    if (!job->reply) {
        g.state = State::NoServer;
    } else if (job->reply->status != AccountStatus::Ok) {
        const AccountStatus status = job->reply->status;
        g.state = status == AccountStatus::BadRequest || status == AccountStatus::Disabled ? State::NotThere : State::NoServer;
    } else {
        g.state = State::Done;
        g.players = job->reply->players;
        g.lines = std::move(job->reply->lines);
    }
}

void UpdateRanks() {
    if (g.ranking) {
        if (!IsDone(g.ranking))
            return;
        const auto job = std::exchange(g.ranking, nullptr);
        if (!job->reply || job->reply->status != AccountStatus::Ok) {
            g.ranks[g.rankingWhom].bWanted = true;
            g.nextRank = Clock::now() + std::chrono::seconds(30);
            return;
        }
        const auto &lines = job->reply->lines;
        const uint32_t rank = lines.empty() ? 0xffffffff : static_cast<uint32_t>(lines[0].rank);
        g.ranks[g.rankingWhom].rank = rank;
        g.nextRank = Clock::now() + std::chrono::milliseconds(500);
    }
    if (live_service::GetSignIn().state != live_service::SignIn::In || Clock::now() < g.nextRank)
        return;
    const auto it = std::find_if(g.ranks.begin(), g.ranks.end(), [](const auto &entry) { return entry.second.bWanted; });
    if (it == g.ranks.end())
        return;
    it->second.bWanted = false;
    it->second.asked = Clock::now();
    g.rankingWhom = it->first;
    g.ranking = StartReading({it->first.second, View::Player, it->first.first, 1});
}

}  // namespace

void Update() {
    UpdateReading();
    UpdateRanks();
    UpdateHanding();
}

void End() {
    g = {};
}

// ---- What counts ----

constexpr uint32_t kRunBegin = 0x52554e31;                  // "RUN1"
constexpr uint32_t kRunBits = (4 + sizeof(Key) + 4) * 8;  // the flags have room for more
constexpr uint32_t kSignatureBits = 0xb0;                    // behind it, as CSettings::Save leaves it

static uint32_t RunAt(const CBitStream &stream) {
    return stream.GetBitSize() - kSignatureBits - kRunBits;
}

bool ReadRun(CBitStream &save, Run &run) {
    const uint32_t at = save.TellBit();
    save.SeekBit(RunAt(save));
    const bool bThere = save.ReadI32() == kRunBegin;
    if (bThere) {
        for (uint8_t &byte : run.id)
            byte = save.ReadI8();
        run.bOnline = save.ReadI32() & 1;
    }
    save.SeekBit(at);
    return bThere;
}

bool WriteRun(CBitStream &save, const Run &run) {
    const uint32_t at = save.TellBit();
    if (at > RunAt(save))
        return false;
    save.SeekBit(RunAt(save));
    save.WriteI32(kRunBegin);
    for (const uint8_t byte : run.id)
        save.WriteI8(byte);
    save.WriteI32(run.bOnline);
    save.SeekBit(at);
    return true;
}

void BeginMission(CBitStream *pSave) {
    g.run = {};
    g.bNamed = false;
    if (!coop_save::IsActive() || CReplayManager::Get().GetPlaybackStream())
        return;
    const bool bOnline = CNetState::Get().IsSessionRunning();
    g.run.bOnline = bOnline;
    if (pSave) {
        g.bNamed = true;
        g.run.bOnline = ReadRun(*pSave, g.run) && g.run.bOnline && bOnline;
    }
}

bool WriteRun(CBitStream &save) {
    RunId();
    return WriteRun(save, g.run);
}

void HandIn() {
    Waiting entry;
    g.whyNot = Make(entry.result, entry.account);
    if (!g.whyNot.empty()) {
        std::printf("leaderboards: nothing handed in: %s\n", g.whyNot.c_str());
        return;
    }
    entry.host = spy::host;
    entry.made = UnixTime();
    Load();
    // The same victory from the same save again: the server would not count it either.
    if (Has(g.waiting, entry))
        return;
    g.waiting.push_back(std::move(entry));
    Save();
    g.next = {};
    g.failures = 0;
}

const std::string &WhyNot() {
    return g.whyNot;
}

const std::vector<Waiting> &GetWaiting() {
    return g.waiting;
}

// ---- The form in the profile ----

static void WriteText(CBitStream &stream, std::string_view text) {
    stream.WriteI8(static_cast<unsigned char>(std::min<size_t>(text.size(), 255)));
    for (const char c : text.substr(0, 255))
        stream.WriteI8(static_cast<unsigned char>(c));
}

static std::string ReadText(CBitStream &stream) {
    std::string text(stream.ReadI8(), '\0');
    for (char &c : text)
        c = static_cast<char>(stream.ReadI8());
    return text;
}

static void WriteNumbers(CBitStream &stream, const std::vector<int64_t> &numbers) {
    stream.WriteI8(static_cast<unsigned char>(numbers.size()));
    for (const int64_t number : numbers)
        stream.WriteI32(static_cast<uint32_t>(number));
}

static std::vector<int64_t> ReadNumbers(CBitStream &stream) {
    std::vector<int64_t> numbers(stream.ReadI8());
    for (int64_t &number : numbers)
        number = stream.ReadI32();
    return numbers;
}

void Write(const std::vector<Waiting> &waiting, CBitStream &stream) {
    stream.WriteI32(kBegin);
    stream.WriteI8(static_cast<unsigned char>(waiting.size()));
    for (const Waiting &entry : waiting) {
        const BoardResult &result = entry.result;
        stream.WriteI32(static_cast<uint32_t>(entry.account));
        WriteText(stream, entry.host);
        stream.WriteI32(entry.made);
        for (const uint8_t byte : result.id)
            stream.WriteI8(byte);
        stream.WriteI32(result.board);
        WriteNumbers(stream, result.columns);
        WriteNumbers(stream, result.counters);
        stream.WriteI32(static_cast<uint32_t>(result.seconds));
        WriteText(stream, result.content);
        WriteText(stream, result.session);
        WriteText(stream, result.witness);
    }
}

std::vector<Waiting> Read(CBitStream &stream) {
    std::vector<Waiting> waiting;
    if (stream.ReadI32() != kBegin)
        return waiting;
    for (int left = stream.ReadI8(); left > 0 && waiting.size() < kMostWaiting; left--) {
        Waiting &entry = waiting.emplace_back();
        BoardResult &result = entry.result;
        entry.account = static_cast<int>(stream.ReadI32());
        entry.host = ReadText(stream);
        entry.made = stream.ReadI32();
        for (uint8_t &byte : result.id)
            byte = stream.ReadI8();
        result.board = stream.ReadI32();
        result.columns = ReadNumbers(stream);
        result.counters = ReadNumbers(stream);
        result.seconds = stream.ReadI32();
        result.content = ReadText(stream);
        result.session = ReadText(stream);
        result.witness = ReadText(stream);
    }
    return waiting;
}

// ---- Reading ----

void Ask(const Query &query) {
    g.state = State::Working;
    g.players = 0;
    g.lines.clear();
    g.reading = StartReading(query);
}

State GetState() {
    return g.state;
}

int64_t GetPlayers() {
    return g.players;
}

const std::vector<BoardLine> &GetLines() {
    return g.lines;
}

uint32_t GetRank(int account, uint32_t board) {
    if (!account)
        return 0xffffffff;
    RankOf &rank = g.ranks[{account, board}];
    rank.bWanted |= rank.asked != Clock::time_point{} && Clock::now() - rank.asked > kRankIsNew;
    return rank.rank;
}

}  // namespace fswth::leaderboards
