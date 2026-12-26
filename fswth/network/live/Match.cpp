#include "fswth/network/live/Match.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "fswth/network/CLiveManager.h"
#include "fswth/network/wire.h"
#include "fswth/runtime/frame.h"
#include "fswth/runtime/strings.h"

namespace fswth {

const uint32_t CSession::NO_WAIT = 0;
const char *g_MatchURLs[3] = {"/xmatch/xmatchhost.srf", "/xmatch/xmatchclient.srf", "/xmatch/xmatchhostdelete.srf"};

// Xbox Live's matchmaking: the own game in its list and the two searches through it. The list is WarriorSpy's here
// (live_service.h), which has no attributes for its search to compare; the queries do that with what they got.

static constexpr HRESULT kUnexpected = static_cast<HRESULT>(0x8000ffff), kFail = static_cast<HRESULT>(0x80004005);
static constexpr HRESULT kCannotAccess = static_cast<HRESULT>(XONLINE_E_LOGON_CANNOT_ACCESS_SERVICE);
static constexpr uint64_t kAnyValue = 0x7fffffffffffffff;

CSession::CSession()
    : PublicFilled(0), PublicOpen(0), PrivateFilled(0), PrivateOpen(0), KeyExchangeKey(), SessionID(), m_bListening(0),
      m_hSessionTask(nullptr), m_State(STATE_IDLE), m_bKeyRegistered(0), m_bUpdate(0) {
    SetupAttributes();
}

CSession::~CSession() = default;

void CSession::Reset() {
    Close();
    m_State = STATE_IDLE;
    m_bListening = 0;
    m_bKeyRegistered = 0;
    SessionID = {};
    KeyExchangeKey = {};
    PublicFilled = PublicOpen = PrivateFilled = PrivateOpen = 0;
    SetupAttributes();
}

static live_service::Game Listing(CSession &session) {
    live_service::Game game;
    game.machine = wire::IsOpen() ? wire::MachineOf(wire::Self()) : 0;
    game.name = reinterpret_cast<const char16_t *>(session.GetGameName());
    game.level = static_cast<uint32_t>(session.GetLevelCRC());
    game.version = static_cast<uint32_t>(session.GetGameVersion());
    game.bVersus = session.GetGameType() != 0;
    game.bCustom = session.GetSettings() != 0;
    game.bSpectators = session.GetSpectatorSlots() != 0;
    game.bManualSlots = session.GetManualSlotSelection() != 0;
    game.bRecycle = session.GetAutoRecycleGames() != 0;
    game.bOpen = session.GetStatus() != 0;
    game.bPrivate = CLiveManager::Get()._bPrivate;
    game.filled = static_cast<int>(session.PublicFilled + session.PrivateFilled);
    game.places = game.filled + static_cast<int>(session.PublicOpen + session.PrivateOpen);
    return game;
}

HRESULT CSession::Create() {
    live_service::Host(Listing(*this));
    m_State = STATE_CREATING;
    return 0;
}

HRESULT CSession::Update() {
    if (m_State == STATE_CREATING) {
        m_bUpdate = 1;
        return 0;
    }
    if (!Exists())
        return kUnexpected;
    m_bUpdate = 0;
    live_service::Show(Listing(*this));
    return 0;
}

HRESULT CSession::Delete() {
    Close();
    m_State = STATE_IDLE;
    return 0;
}

HRESULT CSession::ProcessStateCreateSession() {
    const live_service::Result result = live_service::GetHostResult();
    if (result == live_service::Result::Working)
        return 0;
    if (result != live_service::Result::Done) {
        Close();
        m_State = STATE_IDLE;
        return kCannotAccess;
    }
    m_State = STATE_ACTIVE;
    if (m_bUpdate)
        Update();
    return 1;
}

HRESULT CSession::ProcessStateUpdateSession() {
    m_State = STATE_ACTIVE;
    return 1;
}

HRESULT CSession::ProcessStateDeleteSession() {
    m_State = STATE_IDLE;
    return 1;
}

// While a connection is not there the game stays; the list has it again with the next one.
HRESULT CSession::ProcessStateActiveSession() {
    return 0;
}

HRESULT CSession::Process() {
    switch (m_State) {
    case STATE_CREATING: return ProcessStateCreateSession();
    case STATE_UPDATING: return ProcessStateUpdateSession();
    case STATE_DELETING: return ProcessStateDeleteSession();
    case STATE_ACTIVE: return ProcessStateActiveSession();
    default: return 0;
    }
}

void CSession::Close() {
    if (m_State != STATE_IDLE)
        live_service::CloseGame();
    m_bUpdate = 0;
}

// The keys of sessions that ended stayed known to the console for 15 seconds, so that late probes got an answer. The way
// to a machine is the wire's here, and nobody probes; the queue stays empty.
void CSession::PurgeSessionQ(int fRemoveAll) {
    while (m_SessionQosQ.Head() && (fRemoveAll || frame::TimeMs() - m_SessionQosQ.Head()->dwStartTick >= 15000))
        PurgeSessionQHead();
}

void CSession::PurgeSessionQHead() {
    m_SessionQosQ.Dequeue();
}

void CSession::Listen(int bEnable, uint32_t) {
    m_bListening = bEnable;
}

CBlob CSession::GetQosResponse() {
    return m_QosResponse;
}

void CSession::SetQosResponse(CBlob Value) {
    m_QosResponse = Value;
}

void CSession::SetupAttributes() {
    static const uint32_t IDS[NUM_ATTRIBUTES] = {1, 2, 0x100006, 7, 8, 9, 10, 11, 12};
    for (int i = 0; i < NUM_ATTRIBUTES; i++) {
        m_Attributes[i] = {};
        m_Attributes[i].dwAttributeID = IDS[i];
    }
    m_strGameName[0] = 0;
}

static void SetAttribute(CSession &session, int index, uint64_t value) {
    session.m_Attributes[index].info.integer.qwValue = value;
    session.m_Attributes[index].fChanged = 1;
}

uint64_t CSession::GetLevelCRC() {
    return m_Attributes[LEVEL_CRC_INDEX].info.integer.qwValue;
}

void CSession::SetLevelCRC(uint64_t Value) {
    SetAttribute(*this, LEVEL_CRC_INDEX, Value);
}

uint64_t CSession::GetGameType() {
    return m_Attributes[GAME_TYPE_INDEX].info.integer.qwValue;
}

void CSession::SetGameType(uint64_t Value) {
    SetAttribute(*this, GAME_TYPE_INDEX, Value);
}

const unsigned short *CSession::GetGameName() {
    return m_strGameName;
}

void CSession::SetGameName(const unsigned short *Value) {
    str::Copy(reinterpret_cast<wchar *>(m_strGameName), reinterpret_cast<const wchar *>(Value), 33);
    m_Attributes[GAME_NAME_INDEX].fChanged = 1;
}

uint64_t CSession::GetSettings() {
    return m_Attributes[SETTINGS_INDEX].info.integer.qwValue;
}

void CSession::SetSettings(uint64_t Value) {
    SetAttribute(*this, SETTINGS_INDEX, Value);
}

uint64_t CSession::GetGameVersion() {
    return m_Attributes[GAME_VERSION_INDEX].info.integer.qwValue;
}

void CSession::SetGameVersion(uint64_t Value) {
    SetAttribute(*this, GAME_VERSION_INDEX, Value);
}

uint64_t CSession::GetSpectatorSlots() {
    return m_Attributes[SPECTATOR_SLOTS_INDEX].info.integer.qwValue;
}

void CSession::SetSpectatorSlots(uint64_t Value) {
    SetAttribute(*this, SPECTATOR_SLOTS_INDEX, Value);
}

uint64_t CSession::GetManualSlotSelection() {
    return m_Attributes[MANUAL_SLOT_SELECTION_INDEX].info.integer.qwValue;
}

void CSession::SetManualSlotSelection(uint64_t Value) {
    SetAttribute(*this, MANUAL_SLOT_SELECTION_INDEX, Value);
}

uint64_t CSession::GetAutoRecycleGames() {
    return m_Attributes[AUTO_RECYCLE_GAMES_INDEX].info.integer.qwValue;
}

void CSession::SetAutoRecycleGames(uint64_t Value) {
    SetAttribute(*this, AUTO_RECYCLE_GAMES_INDEX, Value);
}

uint64_t CSession::GetStatus() {
    return m_Attributes[STATUS_INDEX].info.integer.qwValue;
}

void CSession::SetStatus(uint64_t Value) {
    SetAttribute(*this, STATUS_INDEX, Value);
}

CSession::CSessionQosQ::CSessionQosQ() {
    m_pTail = nullptr;
    m_pHead = nullptr;
}

void CSession::CSessionQosQ::Add(XNKID &SessionID, uint32_t dwStartTick) {
    QosQEntry *const pEntry = new QosQEntry{SessionID, dwStartTick, nullptr};
    if (m_pTail)
        m_pTail->pNext = pEntry;
    m_pTail = pEntry;
    if (!m_pHead)
        m_pHead = pEntry;
}

void CSession::CSessionQosQ::Remove(XNKID &SessionID) {
    QosQEntry *pBefore = nullptr;
    for (QosQEntry *pEntry = m_pHead; pEntry; pBefore = pEntry, pEntry = pEntry->pNext) {
        if (std::memcmp(&pEntry->SessionID, &SessionID, sizeof SessionID) != 0)
            continue;
        (pBefore ? pBefore->pNext : m_pHead) = pEntry->pNext;
        if (m_pTail == pEntry)
            m_pTail = pBefore;
        delete pEntry;
        return;
    }
}

void CSession::CSessionQosQ::Dequeue() {
    QosQEntry *const pEntry = m_pHead;
    if (!pEntry)
        return;
    m_pHead = pEntry->pNext;
    if (!m_pHead)
        m_pTail = nullptr;
    delete pEntry;
}

int CSession::IsUpdating() const {
    return m_State == STATE_UPDATING;  // inlined
}

int CSession::IsDeleting() const {
    return m_State == STATE_DELETING;  // inlined
}

int CSession::IsCreating() const {
    return m_State == STATE_CREATING;  // inlined
}

int CSession::Exists() const {
    return m_State == STATE_ACTIVE || m_State == STATE_UPDATING;
}

int CSession::IsListening() const {
    return m_bListening;  // inlined
}

const CSession::QosQEntry *CSession::CSessionQosQ::Head() const {
    return m_pHead;  // inlined
}

const CSession::QosQEntry *CSession::CSessionQosQ::Tail() const {
    return m_pTail;  // inlined
}

// What both searches ask for; kAnyValue and -1 leave the choice open.
static bool Fits(uint64_t wanted, uint64_t value) {
    return wanted == kAnyValue || wanted == ~uint64_t(0) || wanted == value;
}

// A place in the results for a game of the list. Its two probes are the round trip that the server's list says, if any.
template <typename Result>
static void FillResult(Result &result, XNQOSINFO &probe, const live_service::Game &game) {
    result = {};
    result.LevelCRC = game.level;
    str::Copy(result.GameName, game.name.c_str(), 33);
    result.GameType = game.bVersus;
    result.Settings = game.bCustom;
    std::memcpy(&result.SessionID, &game.machine, sizeof game.machine);
    result.PublicFilled = static_cast<uint32_t>(game.filled);
    result.PublicOpen = static_cast<uint32_t>(game.places - game.filled);
    probe = {};
    probe.bFlags = 1;
    probe.cProbesXmit = probe.cProbesRecv = 2;
    probe.wRttMinInMsecs = probe.wRttMedInMsecs = static_cast<unsigned short>(game.pingMs);
    result.pQosInfo = &probe;
}

CQuickMatchQuery::CQuickMatchQuery()
    : m_rgpXnAddr(), m_rgpXnKid(), m_rgpXnKey(), m_pXnQos(nullptr), m_State(STATE_IDLE), m_hrQuery(1), m_hSearchTask(nullptr),
      _Wanted(), _Probes() {
}

CQuickMatchQuery::~CQuickMatchQuery() {
    Cancel();
}

void CQuickMatchQuery::Cancel() {
    if (m_State == STATE_IDLE)
        return;
    Results.Clear();
    m_State = STATE_IDLE;
    m_hrQuery = 1;
}

void CQuickMatchQuery::Clear() {
    Results.Clear();
}

HRESULT CQuickMatchQuery::Query(uint64_t LevelCRC, uint64_t Status, uint64_t GameVersion, uint64_t GameType) {
    _Wanted = {LevelCRC, kAnyValue, kAnyValue, kAnyValue, kAnyValue, GameVersion, GameType, Status};
    if (m_State == STATE_DONE)
        m_State = STATE_IDLE;
    if (m_State != STATE_IDLE)
        return kUnexpected;
    Results.Clear();
    live_service::Search();
    m_State = STATE_RUNNING;
    return 0;
}

// The original measured the ways to the games it had found; the list brings the times here.
HRESULT CQuickMatchQuery::Probe() {
    return m_State == STATE_DONE ? 0 : kUnexpected;
}

HRESULT CQuickMatchQuery::Process() {
    if (m_State == STATE_IDLE)
        return 0;
    if (m_State == STATE_DONE)
        return m_hrQuery;
    const live_service::Result result = live_service::GetSearchResult();
    if (result == live_service::Result::Working)
        return 0;
    m_State = STATE_DONE;
    m_hrQuery = result == live_service::Result::Done ? 1 : kFail;
    for (const live_service::Game &game : live_service::GetGames())
        if (Results.Size() < 8 && _Wanted.Fits(game)) {
            const uint32_t i = Results.Size();
            Results.SetSize(i + 1);
            FillResult(Results[i], _Probes[i], game);
        }
    return m_hrQuery;
}

int CQuickMatchQuery::Done() const {
    return m_State == STATE_DONE;  // inlined
}

int CQuickMatchQuery::Succeeded() const {
    return m_hrQuery >= 0;  // inlined
}

int CQuickMatchQuery::IsRunning() const {
    return m_State == STATE_RUNNING || m_State == STATE_PROBING_CONNECTIVITY;  // inlined
}

int CQuickMatchQuery::IsProbing() const {
    return m_State == STATE_PROBING_BANDWIDTH;  // inlined
}

CQuickMatchQueryResults::CQuickMatchQueryResults() : v(), m_dwSize(0) {
}

uint32_t CQuickMatchQueryResults::Size() {
    return m_dwSize;  // inlined
}

CQuickMatchResult &CQuickMatchQueryResults::operator[](uint32_t i) {
    return v[i];  // inlined
}

void CQuickMatchQueryResults::Clear() {
    m_dwSize = 0;  // inlined
}

void CQuickMatchQueryResults::Remove(uint32_t i) {
    if (i >= m_dwSize)
        return;
    std::copy(v + i + 1, v + m_dwSize, v + i);
    m_dwSize--;
}

void CQuickMatchQueryResults::SetSize(uint32_t dwSize) {
    m_dwSize = dwSize;  // inlined
}

COptiMatchQuery::COptiMatchQuery()
    : m_rgpXnAddr(), m_rgpXnKid(), m_rgpXnKey(), m_pXnQos(nullptr), m_State(STATE_IDLE), m_hrQuery(1), m_hSearchTask(nullptr),
      _Wanted(), _Probes(), _bRefreshing(false) {
}

COptiMatchQuery::~COptiMatchQuery() {
    Cancel();
}

void COptiMatchQuery::Cancel() {
    if (m_State == STATE_IDLE)
        return;
    Results.Clear();
    m_State = STATE_IDLE;
    m_hrQuery = 1;
}

void COptiMatchQuery::Clear() {
    Results.Clear();
}

HRESULT COptiMatchQuery::Query(uint64_t LevelCRC, uint64_t AutoRecycleGames, uint64_t ManualSlotSelection,
        uint64_t SpectatorSlots, uint64_t Settings, uint64_t GameVersion, uint64_t GameType, uint64_t Status) {
    _Wanted = {LevelCRC, AutoRecycleGames, ManualSlotSelection, SpectatorSlots, Settings, GameVersion, GameType, Status};
    if (m_State == STATE_DONE)
        m_State = STATE_IDLE;
    if (m_State != STATE_IDLE)
        return kUnexpected;
    Results.Clear();
    _bRefreshing = false;
    live_service::Search();
    m_State = STATE_RUNNING;
    return 0;
}

// The original measured the ways to the games it had found; the list brings the times here.
HRESULT COptiMatchQuery::Probe() {
    return m_State == STATE_DONE ? 0 : kUnexpected;
}

// Not in the original, whose list stayed as it was found: again, with the old list until the new one is there.
void COptiMatchQuery::Refresh() {
    if (m_State != STATE_DONE || _bRefreshing)
        return;
    live_service::Search();
    _bRefreshing = true;
}

HRESULT COptiMatchQuery::Process() {
    if (m_State == STATE_IDLE)
        return 0;
    if (m_State == STATE_DONE && !_bRefreshing)
        return m_hrQuery;
    const live_service::Result result = live_service::GetSearchResult();
    if (result == live_service::Result::Working)
        return m_State == STATE_DONE ? m_hrQuery : 0;
    m_State = STATE_DONE;
    m_hrQuery = result == live_service::Result::Done ? 1 : kFail;
    _bRefreshing = false;
    // Who was on the list keeps his place, so the line under the cursor stays the same game.
    std::vector<live_service::Game> games = live_service::GetGames();
    std::stable_sort(games.begin(), games.end(), [&](const live_service::Game &a, const live_service::Game &b) {
        const auto place = [&](const live_service::Game &game) {
            uint32_t i = 0;
            while (i < Results.Size() && std::memcmp(&Results[i].SessionID, &game.machine, sizeof game.machine) != 0)
                i++;
            return i;
        };
        return place(a) < place(b);
    });
    Results.Clear();
    for (const live_service::Game &game : games)
        if (Results.Size() < 16 && _Wanted.Fits(game)) {
            const uint32_t i = Results.Size();
            Results.SetSize(i + 1);
            FillResult(Results[i], _Probes[i], game);
        }
    return m_hrQuery;
}

int COptiMatchQuery::Done() const {
    return m_State == STATE_DONE;  // inlined
}

int COptiMatchQuery::Succeeded() const {
    return m_hrQuery >= 0;  // inlined
}

int COptiMatchQuery::IsRunning() const {
    return m_State == STATE_RUNNING || m_State == STATE_PROBING_CONNECTIVITY;  // inlined
}

int COptiMatchQuery::IsProbing() const {
    return m_State == STATE_PROBING_BANDWIDTH;  // inlined
}

COptiMatchQueryResults::COptiMatchQueryResults() : v(), m_dwSize(0) {
}

uint32_t COptiMatchQueryResults::Size() {
    return m_dwSize;  // inlined
}

COptiMatchResult &COptiMatchQueryResults::operator[](uint32_t i) {
    return v[i];  // inlined
}

void COptiMatchQueryResults::Clear() {
    m_dwSize = 0;  // inlined
}

void COptiMatchQueryResults::Remove(uint32_t i) {
    if (i >= m_dwSize)
        return;
    std::copy(v + i + 1, v + m_dwSize, v + i);
    m_dwSize--;
}

void COptiMatchQueryResults::SetSize(uint32_t dwSize) {
    m_dwSize = dwSize;  // inlined
}

bool CMatchAttributes::Fits(const live_service::Game &game) const {
    return game.machine && !game.bPrivate && ::fswth::Fits(LevelCRC, game.level)
            && ::fswth::Fits(AutoRecycleGames, game.bRecycle) && ::fswth::Fits(ManualSlotSelection, game.bManualSlots)
            && ::fswth::Fits(SpectatorSlots, game.bSpectators) && ::fswth::Fits(Settings, game.bCustom)
            && ::fswth::Fits(GameVersion, game.version) && ::fswth::Fits(GameType, game.bVersus)
            && ::fswth::Fits(Status, game.bOpen);
}

CBlob::CBlob(unsigned short wLength, void *const pvData) : m_wLength(wLength), m_pvData(pvData) {
}  // inlined

CBlob::CBlob() : m_wLength(0), m_pvData(nullptr) {
}  // inlined

int CBlob::operator==(const CBlob &other) const {
    return m_wLength == other.m_wLength && std::memcmp(m_pvData, other.m_pvData, m_wLength) == 0;  // inlined
}

int CBlob::IsNull() {
    return !m_pvData;  // inlined
}

void *const CBlob::GetData() const {
    return m_pvData;  // inlined
}

void CBlob::SetData(void *const pvData) {
    m_pvData = pvData;  // inlined
}

unsigned short CBlob::GetLength() const {
    return m_wLength;  // inlined
}

void CBlob::SetLength(unsigned short wLength) {
    m_wLength = wLength;  // inlined
}

}  // namespace fswth
