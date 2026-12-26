#include "fswth/managers/CScoreManager.h"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <numeric>

#include "fswth/ai/CAIActor.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/dataregistry/CUIDataRegistry.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroFile.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/network/CNetPlayer.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/feats/CFeat.h"
#include "fswth/script/feats/CGameFinishedFeats.h"
#include "fswth/script/feats/CKillStreakFeat.h"
#include "fswth/script/feats/CMiscFeats.h"
#include "fswth/script/feats/CMultikillFeat.h"
#include "fswth/script/feats/CReprimands.h"
#include "fswth/script/feats/CTankKilledFeats.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/ui/manager/CUIScoreManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

CScoreManager *CScoreManager::s_pMe;
int CScoreTarget::_iObjectCounter;
int CScoreAction::_iObjectCounter;

constexpr int NUM_SCORES = 26, MAX_FACTIONS = 8, MAX_OBJECTIVES = 10;

CRC CFeatTable::CFeatData::GetMedalIcon() {
    switch (_featClass) {
    case FC_A:
        return CRC(0x327cd409);
    case FC_B:
        return CRC(0x3a17a125);
    case FC_C:
        return CRC(0xc0ec74f4);
    case FC_D:
        return CRC(0xa331d75);
    case FC_Z:
        return CRC(0xd04f8edf);
    }
    return CRC();
}

CScoreManager::CScoreManager()
    : _fGameEndTime(0.0f), _FactionScoreList(), _numFactions(0), _PlayerScoreArray(), _ObjectiveList(),
      _numObjectives(0), _fMissionTime(0.0f), _DisplayScoreArray(), _WeightArray(), LetterX(), Number1(1),
      _bWantDisplay(false), _bGameAborted(false), _bDebugUsed(false) {
    s_pMe = this;
    CreateNameArray();
    InitStrings();
}

void CScoreManager::SetWinningFaction(CRC cWinningFaction) {
    _cWinningFaction = cWinningFaction;
    _fGameEndTime = ZeroTime::GetSimTime()._fCurrentTime;
}

bool CScoreManager::LoadWeights(CFactionScore &) {
    ZeroFile file;
    file.OpenFile("score.ini", "rb");
    if (!file)
        return false;
    for (int i = 0; i < NUM_SCORES; i++) {
        ZeroStrT<64> name;
        name.Set(_NameArray[i]._buf);
        if (!file.ReadSectionToken("[SCORE]", name._buf, " = %d", &_WeightArray[i]))
            _WeightArray[i] = 0;
    }
    return true;
}

// The rows of the score page: a total per faction, a line, the points of the player's faction, the objectives
bool CScoreManager::ScoreVisible(unsigned int, CUIControl *pControl) {
    const int row = pControl->_pParent ? pControl->_pParent->GetIndexOfChild(pControl) : -1;
    constexpr int SCORES = 9, OBJECTIVES = 36;
    if (row < 0)
        return false;
    if (row < MAX_FACTIONS)
        return _FactionScoreList[row].cFaction != CRC(0x8f651465) && row < _numFactions;
    if (row >= OBJECTIVES && row < OBJECTIVES + MAX_OBJECTIVES)
        return _ObjectiveList[row - OBJECTIVES].bCompleted;
    if (row < SCORES || row >= SCORES + NUM_SCORES)
        return false;
    const CFaction *pFaction = CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    if (!pFaction)
        return false;
    const CFactionScore *pScore = nullptr;
    for (const CFactionScore &score : _FactionScoreList)
        if (score.cFaction == pFaction->_crcFactionName)
            pScore = &score;
    if (!pScore)
        return false;
    _DisplayScoreArray[row - SCORES] = pScore->ScoreArray[row - SCORES];
    return pScore->ScoreArray[row - SCORES] != 0;
}

void CScoreManager::AddFaction(CRC cFaction) {
    CFactionScore &score = _FactionScoreList[_numFactions];
    score.cFaction = cFaction;
    score.totalScore = 0;
    score.sFactionName.Set(LocationGetString(cFaction));
    LoadWeights(score);
    _numFactions++;
}

void CScoreManager::IncrementPlayer(int score_type, int increment) {
    _PlayerScoreArray[score_type] += increment;
}

static CRC FactionOf(const CAIActor *pActor) {
    return pActor ? pActor->_pCore->_cFaction : CRC();
}

void CScoreManager::Increment(int score_type, CAIActor *pFactionActor, int increment) {
    Increment(score_type, FactionOf(pFactionActor), increment);
}

void CScoreManager::Increment(int score_type, CRC cFaction, int increment) {
    for (CFactionScore &score : _FactionScoreList)
        if (score.cFaction == cFaction)
            score.ScoreArray[score_type] += increment;
}

void CScoreManager::SetPlayerScore(int score_type, int newVal) {
    _PlayerScoreArray[score_type] = newVal;
}

int CScoreManager::GetScore(int score_type, CRC cFaction) {
    for (const CFactionScore &score : _FactionScoreList)
        if (score.cFaction == cFaction)
            return score.ScoreArray[score_type];
    return -1;
}

void CScoreManager::SetScore(int score_type, CAIActor *pFactionActor, int newVal) {
    SetScore(score_type, FactionOf(pFactionActor), newVal);
}

void CScoreManager::SetScore(int score_type, CRC cFaction, int newVal) {
    for (CFactionScore &score : _FactionScoreList)
        if (score.cFaction == cFaction)
            score.ScoreArray[score_type] = newVal;
}

void CScoreManager::SetObjective(CRC cName, bool bCompleted) {
    for (int i = 0; i < _numObjectives; i++)
        if (_ObjectiveList[i].cName == cName) {
            _ObjectiveList[i].bCompleted = bCompleted;
            return;
        }
}

void CScoreManager::AddObjective(CRC cName, int points, CRC cFaction, bool bCompleted) {
    if (_numObjectives == MAX_OBJECTIVES)
        return;
    CObjective &objective = _ObjectiveList[_numObjectives++];
    objective.cName = cName;
    objective.points = points;
    objective.bCompleted = bCompleted;
    objective.cFaction = cFaction;
    objective.sName.Set(LocationGetString(cName));
}

void CScoreManager::TryNewMax(int score_type, CRC cFaction, int newMax) {
    for (CFactionScore &score : _FactionScoreList)
        if (score.cFaction == cFaction)
            score.ScoreArray[score_type] = std::max(score.ScoreArray[score_type], newMax);
}

void CScoreManager::ComputeTotals() {
    for (CFactionScore &score : _FactionScoreList) {
        score.totalScore = 0;
        for (int i = 0; i < NUM_SCORES; i++)
            score.totalScore += score.ScoreArray[i] * _WeightArray[i];
        for (int i = 0; i < _numObjectives; i++)
            if (_ObjectiveList[i].bCompleted && _ObjectiveList[i].cFaction == score.cFaction)
                score.totalScore += _ObjectiveList[i].points;
    }
}

void CScoreManager::Update(float dt) {
    const CScriptManager &script = CScriptManager::Get();
    if (!script._bGameOver && !script._bGameSuccess)
        _fMissionTime += dt;
    _PlayerScoreArray[1] = static_cast<int>(_fMissionTime);
    ComputeTotals();
}

// The names in score.ini
void CScoreManager::CreateNameArray() {
    static constexpr const char *NAMES[NUM_SCORES] = {"INJURED_ENEMY", "INCAPACITATED_ENEMY", "KILLED_ENEMY",
        "INJURED_FRIENDLY", "INCAPACITATED_FRIENDLY", "KILLED_FRIENDLY", "INJURED_CIVILIAN", "INCAPACITATED_CIVILIAN",
        "KILLED_CIVILIAN", "PRECISION_SHOTS", "PRECISION_KILLS", "MOST_KILLS_SINGLE_GRENADE", "FRAG_GRENADES_USED",
        "M203_GRENADES_USED", "SMOKE_GRENADES_USED", "RPGS_USED", "TANK_SHELLS_USED", "BULLETS_USED", "SOLDIERS_AIDED",
        "CASEVAC_AMMO_USED", "CASEVAC_MEDIC_USED", "REINFORCEMENTS_USED", "UNITS_SPAWNED", "RECEIVED_INJURY",
        "RECEIVED_INCAPACITATION", "RECEIVED_CASUALTY"};
    for (int i = 0; i < NUM_SCORES; i++)
        _NameArray[i].Set(NAMES[i]);
    _PlayerNameArray[1].Set("PLAYER_MISSION_TIME");
    _PlayerNameArray[0].Set("PLAYER_NUMBER_OF_MOVES");
}

void CScoreManager::InitStrings() {
    CUIDataRegistry &registry = CUIDataRegistry::Get();
    const auto key = [](const char *name, int i) {
        char text[32];
        std::snprintf(text, sizeof text, "%s%d", name, i + 1);
        return CRC(text);
    };
    str::Copy(LetterX, "x", 2);
    Number1 = 1;
    registry.UIRegisterUnicodeString("x", LetterX);
    registry.UIRegisterInt("Number1", &Number1);
    for (int i = 0; i < NUM_SCORES; i++) {
        registry.UIRegisterUnicodeString(key("ScoreText", i), _NameArray[i]._buf);
        registry.UIRegisterInt(key("Score", i), &_DisplayScoreArray[i]);
        registry.UIRegisterInt(key("ScoreWeight", i), &_WeightArray[i]);
    }
    for (int i = 0; i < MAX_OBJECTIVES; i++) {
        registry.UIRegisterUnicodeString(key("ObjectiveText", i), _ObjectiveList[i].sName._buf);
        registry.UIRegisterInt(key("Objective", i), &_ObjectiveList[i].points);
    }
    for (int i = 0; i < 2; i++) {
        registry.UIRegisterUnicodeString(key("PlayerText", i), _PlayerNameArray[i]._buf);
        registry.UIRegisterInt(key("Player", i), &_PlayerScoreArray[i]);
    }
    for (int i = 0; i < MAX_FACTIONS; i++) {
        registry.UIRegisterUnicodeString(key("TotalScoreText", i), _FactionScoreList[i].sFactionName._buf);
        registry.UIRegisterInt(key("TotalScore", i), &_FactionScoreList[i].totalScore);
    }
}

CScoreTarget::CScoreTarget() : _iID(_iObjectCounter++), _type(UNKNOWN_TARGET_TYPE), _featList() {}

CScoreTarget::CScoreTarget(CRC cFaction)
    : _iID(static_cast<int>(cFaction.crc + 10000)), _type(FACTION), _cFaction(cFaction), _featList() {}

void CScoreTarget::ClearFeatData() {
    std::fill(std::begin(_featList), std::end(_featList), static_cast<unsigned char>(0));
}

void CScoreTarget::RecordFeat(unsigned char iFeatIndex) {
    _featList[iFeatIndex]++;
}

int CScoreTarget::GetFeatCount(unsigned char iFeatIndex) {
    return _featList[iFeatIndex];
}

int CScoreTarget::GetTotalFeatCount() {
    return std::accumulate(std::begin(_featList), std::end(_featList), 0);
}

int CScoreTarget::GetFeatCount(CFeatTable::CFeatData::TFeatClass featClass) {
    int count = 0;
    for (unsigned char i = 0; i < 32; i++)
        if (CScoreManager::Get()._featTable.GetFeatData(i)._featClass == featClass)
            count += _featList[i];
    return count;
}

CRC CScoreTarget::GetFaction() const {
    return _cFaction;
}

CScoreTarget::TScoreTargetType CScoreTarget::GetType() const {
    return _type;
}

CST_Player::CST_Player() : _ammoUsage() {
    _type = PLAYER;
}

CST_Player::CST_Player(const CNetUserID &netUserID, CRC cFaction) : _netUserID(netUserID), _ammoUsage() {
    _type = PLAYER;
    _cFaction = cFaction;
}

void CST_Player::IncrementAmmoUsage(CScoreTarget::TAmmoType ammoType, int iAmmoUsed) {
    _ammoUsage[ammoType] += iAmmoUsed;
}

CScoreAction::CScoreAction() : CScoreAction(UNKNOWN_ACTION_TYPE, nullptr, nullptr) {}

CScoreAction::CScoreAction(CScoreAction::TScoreActionType actionType, CScoreTarget *pSource, CScoreTarget *pDest)
    : _iID(0), _type(actionType), _fTime(ZeroTime::GetSimTime()._fCurrentTime), _pSource(pSource),
      _pDestination(pDest) {}

void CScoreAction::GetDescriptionText(ZeroStrT<256> &kBufferOut) {
    kBufferOut.Printf("Unknown Score Action at time %.1f", static_cast<double>(_fTime));
}

void CScoreTarget::GetDescriptionText(ZeroStrT<256> &kBufferOut) {
    kBufferOut.Printf("Unknown Score Target.");
}

void CST_Player::GetDescriptionText(ZeroStrT<256> &kBufferOut) {
    const int kills = CScoreManager::Get().GetKills(this);
    const CPlayer *pPlayer = CPlayerManager::Get().GetPlayer(_netUserID);
    ZeroStrT<16> name;
    name.Set(pPlayer ? pPlayer->_playerName : u"UnknownPlayer");
    kBufferOut.Printf("%s...Kills: %d, BulletsUsed: %d", name.GetString(), kills, _ammoUsage[BULLET]);
}

CSA_Physical::CSA_Physical() : _vStartPos(0.0f, 0.0f, 0.0f), _vEndPos(0.0f, 0.0f, 0.0f) {}

CSA_Physical::CSA_Physical(CScoreAction::TScoreActionType actionType, CScoreTarget *pSource, CScoreTarget *pDest,
        ZeroVector3 vStartPos, ZeroVector3 vEndPos)
    : CScoreAction(actionType, pSource, pDest), _vStartPos(vStartPos), _vEndPos(vEndPos) {}

CSA_EntityDamaged::CSA_EntityDamaged()
    : _pSourceCore(nullptr), _pDestCore(nullptr), _eDamageScoreType(DAMAGE_ST_UNKNOWN) {}

CSA_EntityDamaged::CSA_EntityDamaged(CScoreAction::TScoreActionType actionType, CScoreTarget *pSource,
        CScoreTarget *pDest, ZeroVector3 vStartPos, ZeroVector3 vEndPos, CCore *pSourceCore, CCore *pDestCore,
        DAMAGE_SCORE_TYPE eDamageScoreType)
    : CSA_Physical(actionType, pSource, pDest, vStartPos, vEndPos), _pSourceCore(pSourceCore), _pDestCore(pDestCore),
      _eDamageScoreType(eDamageScoreType) {}

CCore::CoreType CSA_EntityDamaged::GetSourceType() {
    return _pSourceCore ? _pSourceCore->_eType : CCore::CT_UNKNOWN;
}

CCore::CoreType CSA_EntityDamaged::GetDestType() {
    return _pDestCore ? _pDestCore->_eType : CCore::CT_UNKNOWN;
}

void CSA_EntityDamaged::GetDescriptionText(ZeroStrT<256> &kBufferOut) {
    const auto name = [](CCore::CoreType type) {
        return type == CCore::CT_CIVILIAN ? "Civilian" : type == CCore::CT_SOLDIER ? "Soldier" :
                type == CCore::CT_VEHICLE ? "Vehicle" : "Unknown";
    };
    static constexpr const char *CAUSES[] = {"Bullet", "Precision", "Grenade", "RPG", "TankShell", "TankCrush",
        "AirStrike", "Unknown"};
    const ZeroVector3 at = GetStartPos();
    kBufferOut.Printf("%s killed %s by %s at (%.1f, %.1f) at time %.1f.", name(GetSourceType()), name(GetDestType()),
            CAUSES[GetDamageScoreType()], static_cast<double>(at.x), static_cast<double>(at.z),
            static_cast<double>(_fTime));
}

float CScoreAction::GetElapsedTime() {
    return ZeroTime::GetSimTime()._fCurrentTime - _fTime;
}

int CScoreTarget::GetID() const {
    return _iID;
}

bool CScoreTarget::operator==(const CScoreTarget &pOther) const {
    return _iID == pOther._iID;
}

bool CST_Player::operator==(const CNetUserID &otherNetUserID) const {
    return otherNetUserID._UniqueID == _netUserID._UniqueID;
}

bool CScoreTarget::IsEquivalentTo(const CScoreTarget *pTarget) const {
    return pTarget && pTarget->_cFaction == _cFaction;
}

bool CScoreTarget::IsEquivalentTo(CCore *pCore) const {
    return pCore && pCore->_cFaction == _cFaction;
}

bool CST_Player::IsEquivalentTo(const CScoreTarget *pTarget) const {
    return pTarget && pTarget->_type == PLAYER && pTarget->GetNetUserID()._UniqueID == _netUserID._UniqueID;
}

bool CST_Player::IsEquivalentTo(CCore *pCore) const {
    return pCore && pCore->_pControllingPlayer &&
            pCore->_pControllingPlayer->_playerID._UniqueID == _netUserID._UniqueID;
}

void CScoreManager::Cleanup() {
    _scoreActionList.DeleteAll();
    _scoreTargetList.DeleteAll();
    _fMissionTime = 0.0f;
    _numFactions = 0;
    _numObjectives = 0;
    for (CFactionScore &score : _FactionScoreList)
        std::fill(std::begin(score.ScoreArray), std::end(score.ScoreArray), 0);
    for (CObjective &objective : _ObjectiveList) {
        objective.points = 0;
        objective.displaypoints = 0;
        objective.bCompleted = false;
        objective.cName = CRC();
        objective.cFaction = CRC();
    }
    _fGameEndTime = 0.0f;
    _cWinningFaction = CRC();
    _bWantDisplay = false;
    _bGameAborted = false;
    _bDebugUsed = false;
    _parDataList.RemoveAll();
    CleanupFeats();
    g_ScoreManager._data.ClearData();
    std::fill(std::begin(_cRibbonTable), std::end(_cRibbonTable), CRC());
}

static ZeroVector3 FeetOf(const CCore *pCore) {
    return pCore && pCore->_pActor ? pCore->_pActor->GetFeetPos() : ZeroVector3(0.0f, 0.0f, 0.0f);
}

static void RecordDamage(CScoreManager &scores, CScoreAction::TScoreActionType type, CCore *pShooter, CCore *pHit,
        DAMAGE_SCORE_TYPE eDamageScoreType) {
    if (pShooter)
        pShooter->_coreStats._iNumberOfKills++;
    CScoreTarget *pSource = scores.FindScoreTarget(pShooter);
    CScoreTarget *pDest = scores.FindScoreTarget(pHit);
    if (pSource || pDest)
        scores._scoreActionList.Append(new CSA_EntityDamaged(type, pSource, pDest, FeetOf(pShooter), FeetOf(pHit),
                pShooter, pHit, eDamageScoreType));
}

void CScoreManager::RecordKill(CCore *pShooter, CCore *pKilled, DAMAGE_SCORE_TYPE eDamageScoreType) {
    RecordDamage(*this, CScoreAction::KILL, pShooter, pKilled, eDamageScoreType);
}

void CScoreManager::RecordIncapacitation(CCore *pShooter, CCore *pIncapacitated, DAMAGE_SCORE_TYPE eDamageScoreType) {
    RecordDamage(*this, CScoreAction::INCAPACITATION, pShooter, pIncapacitated, eDamageScoreType);
}

void CScoreManager::RecordAmmoUsed(CCore *pShooter, CScoreTarget::TAmmoType ammoType, int iAmmoUsed) {
    if (CScoreTarget *pTarget = FindScoreTarget(pShooter))
        pTarget->IncrementAmmoUsage(ammoType, iAmmoUsed);
}

void CScoreManager::RecordCASEVAC(CCore *pInjuredSoldier) {
    if (CScoreTarget *pTarget = FindScoreTarget(pInjuredSoldier))
        _scoreActionList.Append(new CSA_EntityDamaged(CScoreAction::CASEVAC, nullptr, pTarget,
                ZeroVector3(0.0f, 0.0f, 0.0f), FeetOf(pInjuredSoldier), nullptr, pInjuredSoldier, DAMAGE_ST_UNKNOWN));
}

void CScoreManager::RecordObjectCaptured(CCore *pCarrier) {
    if (CScoreTarget *pTarget = FindScoreTarget(pCarrier))
        _scoreActionList.Append(new CSA_Physical(CScoreAction::OBJECT_CAPTURED, pTarget, nullptr, FeetOf(pCarrier),
                FeetOf(pCarrier)));
}

template <typename F>
static int CountActions(ZeroList<CScoreAction *> &actions, F wanted) {
    int count = 0;
    for (auto it = actions.GetHead(); it.GetNode(); ++it)
        count += wanted(**it);
    return count;
}

static bool TakesOut(const CScoreAction &action) {
    return action._type == CScoreAction::KILL || action._type == CScoreAction::INCAPACITATION;
}

int CScoreManager::GetDeaths(const CScoreTarget *pScoreTarget) {
    return !pScoreTarget ? 0 : CountActions(_scoreActionList, [&](CScoreAction &action) {
        return TakesOut(action) && pScoreTarget->IsEquivalentTo(action._pDestination);
    });
}

int CScoreManager::GetKills(CRC cFaction) {
    if (!cFaction.crc)
        return 0;
    const CScoreTarget target(cFaction);
    return GetKills(&target);
}

int CScoreManager::GetKills(const CNetUserID &netUserID) {
    return GetKills(FindPlayerScoreTarget(netUserID));
}

int CScoreManager::GetKills(const CScoreTarget *pScoreTarget) {
    return !pScoreTarget ? 0 : CountActions(_scoreActionList, [&](CScoreAction &action) {
        return TakesOut(action) && pScoreTarget->IsEquivalentTo(action._pSource);
    });
}

int CScoreManager::GetFriendlyFireByScoreTarget(const CScoreTarget *pScoreTarget) {
    return !pScoreTarget ? 0 : CountActions(_scoreActionList, [&](CScoreAction &action) {
        return TakesOut(action) && pScoreTarget->IsEquivalentTo(action._pSource) && action.GetDestCore() &&
                action._pSource->_cFaction == action.GetDestCore()->_cFaction;
    });
}

int CScoreManager::GetCivilianKills(const CScoreTarget *pScoreTarget) {
    return !pScoreTarget ? 0 : CountActions(_scoreActionList, [&](CScoreAction &action) {
        return TakesOut(action) && pScoreTarget->IsEquivalentTo(action._pSource) && action.GetDestCore() &&
                action.GetDestType() == CCore::CT_CIVILIAN;
    });
}

int CScoreManager::GetCaptures(const CScoreTarget *pScoreTarget) {
    return !pScoreTarget ? 0 : CountActions(_scoreActionList, [&](CScoreAction &action) {
        return action._type == CScoreAction::OBJECT_CAPTURED && pScoreTarget->IsEquivalentTo(action._pSource);
    });
}

CScoreTarget *CScoreManager::FindPlayerScoreTarget(const CNetUserID &netUserID) {
    if (CScoreTarget *pTarget = FindScoreTarget(netUserID))
        return pTarget;
    ZeroList<CPlayer *> &players = CPlayerManager::Get()._PlayerList;
    for (auto it = players.GetHead(); it.GetNode(); ++it)
        if ((*it)->_playerID._UniqueID == netUserID._UniqueID) {
            CScoreTarget *pTarget = new CST_Player((*it)->_playerID, (*it)->_cFactionName);
            _scoreTargetList.Append(pTarget);
            return pTarget;
        }
    return nullptr;
}

template <typename T, typename F>
static T SumStats(F value) {
    T sum = 0;
    ZeroList<CCore *> &cores = CSpawnManager::Get()._CoreList;
    for (auto it = cores.GetHead(); it.GetNode(); ++it)
        sum += value(**it);
    return sum;
}

int CScoreManager::GetSpawns(const CScoreTarget *pTargetFaction) {
    return !pTargetFaction ? 0 : SumStats<int>([&](const CCore &core) {
        return core._cFaction == pTargetFaction->_cFaction ? core._coreStats._iTimesSpawned : 0;
    });
}

int CScoreManager::GetCASEVACs(CRC cFaction) {
    return SumStats<int>([&](const CCore &core) {
        return core._cFaction == cFaction ? core._coreStats._iTimesCASEVACed : 0;
    });
}

int CScoreManager::GetCASEVACs(const CScoreTarget *pTarget) {
    return !pTarget ? 0 : CountActions(_scoreActionList, [&](CScoreAction &action) {
        return action._type == CScoreAction::CASEVAC && pTarget->IsEquivalentTo(action._pDestination);
    });
}

// The rank on the score page
int CScoreManager::GetKillDeathRating(const CScoreTarget *pScoreTarget) {
    if (!pScoreTarget)
        return 0;
    const int rating = GetKills(pScoreTarget) - GetDeaths(pScoreTarget) - GetFriendlyFireByScoreTarget(pScoreTarget);
    static constexpr int LIMITS[] = {-7, -4, -2, -1};
    for (int i = 0; i < 4; i++)
        if (rating < LIMITS[i] || (i && rating == LIMITS[i]))
            return i;
    return rating == 0 ? 5 : rating < 2 ? 6 : rating < 3 ? 7 : rating < 5 ? 8 : rating > 7 ? 10 : 9;
}

CScoreTarget *CScoreManager::FindScoreTarget(CCore *pCore) {
    const CPlayer *pPlayer = pCore ? pCore->_pControllingPlayer : nullptr;
    if (!pPlayer)
        return nullptr;
    if (CScoreTarget *pTarget = FindScoreTarget(pPlayer->_playerID))
        return pTarget;
    CScoreTarget *pTarget = new CST_Player(pPlayer->_playerID, pPlayer->_cFactionName);
    _scoreTargetList.Append(pTarget);
    return pTarget;
}

CScoreTarget *CScoreManager::FindScoreTarget(const CNetUserID &userID) {
    for (auto it = _scoreTargetList.GetHead(); it.GetNode(); ++it)
        if (**it == userID)
            return *it;
    return nullptr;
}

// Those of the faction or the slot with the name
template <typename F>
static void ForCores(CRC cName, F call) {
    CFactionManager &factions = CFactionManager::Get();
    const bool faction = factions.GetFaction(cName) != nullptr;
    if (!faction && !factions.GetSlot(cName))
        return;
    ZeroList<CCore *> &cores = CSpawnManager::Get()._CoreList;
    for (auto it = cores.GetHead(); it.GetNode(); ++it) {
        const CSlot *pSlot = factions.GetSlot(*it);
        if ((faction && (*it)->_cFaction == cName) || (pSlot && pSlot->_crcSlotName == cName))
            call((*it)->_coreStats);
    }
}

template <typename T>
static T SumStat(CRC cName, T CCoreStats::*stat) {
    T sum = 0;
    ForCores(cName, [&](const CCoreStats &stats) { sum += stats.*stat; });
    return sum;
}

float CScoreManager::GetTimeAlive(CRC cName) {
    return SumStat(cName, &CCoreStats::_fTimeAlive);
}

float CScoreManager::GetTimeBusy(CRC cName) {
    return SumStat(cName, &CCoreStats::_fTimeBusy);
}

float CScoreManager::GetAverageTimeWithThreats(CRC cName) {
    int count = 0;
    ForCores(cName, [&](const CCoreStats &) { count++; });
    return count ? SumStat(cName, &CCoreStats::_fTimeWithActiveThreats) / static_cast<float>(count) : 0.0f;
}

float CScoreManager::GetAverageTimeToFirstContact(CRC cName) {
    int count = 0;
    float time = 0.0f;
    ForCores(cName, [&](const CCoreStats &stats) {
        count++;
        time = stats._fTimeUntilFirstContact;  // the original doesn't add them up either
    });
    return count ? time / static_cast<float>(count) : 0.0f;
}

int CScoreManager::GetSpawns(CRC cName) {
    return SumStat(cName, &CCoreStats::_iTimesSpawned);
}

int CScoreManager::GetCoreKills(CRC cName) {
    return SumStat(cName, &CCoreStats::_iNumberOfKills);
}

int CScoreManager::GetTotalPrecisionAttempts(CRC cName) {
    return SumStat(cName, &CCoreStats::_iPrecisionShotsAttempted);
}

int CScoreManager::GetTotalPrecisionHits(CRC cName) {
    return SumStat(cName, &CCoreStats::_iPrecisionShotsHit);
}

// Three minutes count as a whole level
float CScoreManager::GetPercentLevelComplete() {
    return std::clamp(_fGameEndTime * 0.0055555557f, 0.1f, 1.0f);
}

float CScoreManager::GetKillPerformance(const CScoreTarget *pTarget) {
    if (!pTarget)
        return 0.0f;
    const float kills = static_cast<float>(GetKills(pTarget));
    const float time = ZeroTime::GetSimTime()._fCurrentTime;
    return time > 0.0f ? GetPercentLevelComplete() * std::min(kills / time, 0.015f) : 0.0f;
}

template <typename T>
static float TargetStat(const CScoreTarget *pTarget, T CCoreStats::*stat) {
    return SumStats<float>([&](CCore &core) {
        return pTarget->IsEquivalentTo(&core) ? static_cast<float>(core._coreStats.*stat) : 0.0f;
    });
}

float CScoreManager::GetCommandPerformance(const CScoreTarget *pTarget) {
    if (!pTarget)
        return 0.0f;
    const float busy = TargetStat(pTarget, &CCoreStats::_fTimeBusy);
    const float alive = TargetStat(pTarget, &CCoreStats::_fTimeAlive);
    return alive != 0.0f ? busy / alive * GetPercentLevelComplete() : 0.0f;
}

float CScoreManager::GetCoverPerformance(const CScoreTarget *pTarget) {
    if (!pTarget)
        return 0.0f;
    const float engaged = TargetStat(pTarget, &CCoreStats::_fTimeEngaged);
    const float vulnerable = TargetStat(pTarget, &CCoreStats::_fTimeEngagedWhileVulnerable);
    return engaged != 0.0f ? (engaged - vulnerable) / engaged * GetPercentLevelComplete() : 0.0f;
}

float CScoreManager::GetPrecisionPerformance(const CScoreTarget *pTarget) {
    if (!pTarget)
        return 0.0f;
    const float attempts = TargetStat(pTarget, &CCoreStats::_iPrecisionShotsAttempted);
    const float hits = TargetStat(pTarget, &CCoreStats::_iPrecisionShotsHit);
    return attempts != 0.0f ? hits / attempts * std::clamp(attempts * 0.33333334f, 0.1f, 1.0f) : 0.0f;
}

float CScoreManager::GetGenevaPerformance(const CScoreTarget *pTarget) {
    return static_cast<float>(GetCivilianKills(pTarget));
}

float CScoreManager::GetAmmoPerformance(const CScoreTarget *pTarget) {
    if (!pTarget)
        return 0.0f;
    const float engaging = TargetStat(pTarget, &CCoreStats::_fTimeEngaging);
    const float vulnerable = TargetStat(pTarget, &CCoreStats::_fTimeEngagingVulnerableTarget);
    return engaging != 0.0f ? (engaging - vulnerable) / engaging * GetPercentLevelComplete() : 0.0f;
}

// Those who lose the level only get half of it
static int Filtered(CScoreManager &scores, const CScoreTarget *pTarget, float score, float CScoreManager::CParData::*par,
        float CScoreManager::CParData::*min, float CScoreManager::CParData::*max) {
    const CScoreManager::CParData *pPar = pTarget ? scores.GetParData(pTarget->_cFaction) : nullptr;
    if (!pPar)
        return 0;
    const int points = scores.FilterScoreThroughPar(score, pPar->*par, pPar->*min, pPar->*max);
    return pTarget->_cFaction == scores._cWinningFaction ? points : points / 2;
}

int CScoreManager::GetFilteredKillPerformance(const CScoreTarget *pTarget) {
    return Filtered(*this, pTarget, GetKillPerformance(pTarget), &CParData::_fKillPar, &CParData::_fKillMin,
            &CParData::_fKillMax);
}

int CScoreManager::GetFilteredCommandPerformance(const CScoreTarget *pTarget) {
    return Filtered(*this, pTarget, GetCommandPerformance(pTarget), &CParData::_fCommandPar, &CParData::_fCommandMin,
            &CParData::_fCommandMax);
}

int CScoreManager::GetFilteredCoverPerformance(const CScoreTarget *pTarget) {
    return Filtered(*this, pTarget, GetCoverPerformance(pTarget), &CParData::_fCoverPar, &CParData::_fCoverMin,
            &CParData::_fCoverMax);
}

int CScoreManager::GetFilteredPrecisionPerformance(const CScoreTarget *pTarget) {
    return Filtered(*this, pTarget, GetPrecisionPerformance(pTarget), &CParData::_fPrecisionPar,
            &CParData::_fPrecisionMin, &CParData::_fPrecisionMax);
}

int CScoreManager::GetFilteredGenevaPerformance(const CScoreTarget *pTarget) {
    const CParData *pPar = pTarget ? GetParData(pTarget->_cFaction) : nullptr;
    return pPar ? FilterScoreThroughPar(GetGenevaPerformance(pTarget), pPar->_fGenevaPar, pPar->_fGenevaMin,
            pPar->_fGenevaMax) : 0;
}

int CScoreManager::GetFilteredAmmoPerformance(const CScoreTarget *pTarget) {
    return Filtered(*this, pTarget, GetAmmoPerformance(pTarget), &CParData::_fAmmoPar, &CParData::_fAmmoMin,
            &CParData::_fAmmoMax);
}

int CScoreManager::GetFilteredOverallPerformance(const CScoreTarget *pTarget) {
    return (GetFilteredKillPerformance(pTarget) + GetFilteredCommandPerformance(pTarget) +
            GetFilteredCoverPerformance(pTarget) + GetFilteredPrecisionPerformance(pTarget) +
            GetFilteredAmmoPerformance(pTarget)) / 5;
}

void CScoreManager::SetWantDisplay(bool bWantDisplay) {
    _bWantDisplay = bWantDisplay;
}

void CScoreManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    uint32_t targets = 0;
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteBit(_bWantDisplay);
        pStream->WriteBit(_bGameAborted);
        pStream->WriteCRC(_cWinningFaction);
        for (const CRC &ribbon : _cRibbonTable)
            pStream->WriteCRC(ribbon);
        // _bDebugUsed is the count's highest bit: a game without it is saved as the original does
        pStream->WriteI32(static_cast<uint32_t>(_scoreTargetList.GetCount()) | (_bDebugUsed ? 0x80000000u : 0u));
        for (auto it = _scoreTargetList.GetHead(); it.GetNode(); ++it) {
            pStream->WriteI32((*it)->_type);
            (*it)->LoadSave(pStream, pass);
        }
        pStream->WriteI32(static_cast<uint32_t>(_scoreActionList.GetCount()));
        for (auto it = _scoreActionList.GetHead(); it.GetNode(); ++it) {
            pStream->WriteI32((*it)->_type);
            (*it)->LoadSave(pStream, pass);
        }
        break;
    case LSP_TYPE_LOAD:
        _bWantDisplay = pStream->ReadBit();
        _bGameAborted = pStream->ReadBit();
        _cWinningFaction = pStream->ReadCRC();
        for (CRC &ribbon : _cRibbonTable)
            ribbon = pStream->ReadCRC();
        targets = pStream->ReadI32();
        _bDebugUsed = targets >> 31;
        for (targets &= 0x7fffffff; targets > 0; targets--) {
            const uint32_t type = pStream->ReadI32();
            if (type > CScoreTarget::PLAYER)
                continue;
            CScoreTarget *pTarget = type == CScoreTarget::PLAYER ? new CST_Player() : new CScoreTarget();
            pTarget->LoadSave(pStream, pass);
            _scoreTargetList.Append(pTarget);
        }
        for (int left = static_cast<int>(pStream->ReadI32()); left > 0; left--) {
            CScoreAction *pAction;
            switch (pStream->ReadI32()) {
            case CScoreAction::KILL:
            case CScoreAction::INCAPACITATION:
            case CScoreAction::CASEVAC:
                pAction = new CSA_EntityDamaged();
                break;
            case CScoreAction::OBJECT_CAPTURED:
                pAction = new CSA_Physical();
                break;
            default:
                continue;
            }
            pAction->LoadSave(pStream, pass);
            _scoreActionList.Append(pAction);
        }
        break;
    case LSP_LINK_SAVE:
    case LSP_LINK_LOAD:
        for (auto it = _scoreTargetList.GetHead(); it.GetNode(); ++it)
            (*it)->LoadSave(pStream, pass);
        for (auto it = _scoreActionList.GetHead(); it.GetNode(); ++it)
            (*it)->LoadSave(pStream, pass);
        break;
    default:
        break;
    }
}

void CScoreTarget::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteI32(static_cast<uint32_t>(_iID));
        pStream->WriteI32(_type);
        pStream->WriteCRC(_cFaction);
        for (const unsigned char count : _featList)
            pStream->WriteI8(count);
    } else if (pass == LSP_TYPE_LOAD) {
        _iID = static_cast<int>(pStream->ReadI32());
        _type = static_cast<TScoreTargetType>(pStream->ReadI32());
        _cFaction = pStream->ReadCRC();
        for (unsigned char &count : _featList)
            count = pStream->ReadI8();
    }
}

void CST_Player::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScoreTarget::LoadSave(pStream, pass);
    // With several players it needs to be known whose it is; the original never saves such a game.
    const bool bSeveral = CPlayerManager::Get()._PlayerList.count > 1;
    if (pass == LSP_TYPE_SAVE) {
        for (const int used : _ammoUsage)
            pStream->WriteI32(static_cast<uint32_t>(used));
        if (bSeveral)
            pStream->WriteI32(_netUserID._UniqueID);
    } else if (pass == LSP_TYPE_LOAD) {
        for (int &used : _ammoUsage)
            used = static_cast<int>(pStream->ReadI32());
        if (bSeveral)
            _netUserID._UniqueID = pStream->ReadI32();
    }
}

void CScoreAction::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteI32(static_cast<uint32_t>(_iID));
        pStream->WriteI32(_type);
        pStream->WriteF32(_fTime);
        break;
    case LSP_TYPE_LOAD:
        _iID = static_cast<int>(pStream->ReadI32());
        _type = static_cast<TScoreActionType>(pStream->ReadI32());
        _fTime = pStream->ReadF32();
        break;
    case LSP_LINK_SAVE:
        pStream->WriteBit(_pSource != nullptr);
        pStream->WriteBit(_pDestination != nullptr);
        if (_pSource)
            pStream->WriteI32(static_cast<uint32_t>(_pSource->_iID));
        if (_pDestination)
            pStream->WriteI32(static_cast<uint32_t>(_pDestination->_iID));
        break;
    case LSP_LINK_LOAD: {
        const bool bSource = pStream->ReadBit(), bDestination = pStream->ReadBit();
        const int source = bSource ? static_cast<int>(pStream->ReadI32()) : -1;
        const int destination = bDestination ? static_cast<int>(pStream->ReadI32()) : -1;
        _pSource = CScoreManager::Get().FindScoreTarget(source);
        _pDestination = CScoreManager::Get().FindScoreTarget(destination);
        break;
    }
    default:
        break;
    }
}

void CSA_Physical::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CScoreAction::LoadSave(pStream, pass);
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteVector3(_vStartPos);
        pStream->WriteVector3(_vEndPos);
    } else if (pass == LSP_TYPE_LOAD) {
        _vStartPos = pStream->ReadVector3();
        _vEndPos = pStream->ReadVector3();
    }
}

void CSA_EntityDamaged::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CSA_Physical::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_TYPE_SAVE:
        pStream->WriteI32(_eDamageScoreType);
        break;
    case LSP_TYPE_LOAD:
        _eDamageScoreType = static_cast<DAMAGE_SCORE_TYPE>(pStream->ReadI32());
        break;
    case LSP_LINK_SAVE:
        pStream->WriteCRC(_pSourceCore ? _pSourceCore->_cCoreName : CRC());
        pStream->WriteCRC(_pDestCore ? _pDestCore->_cCoreName : CRC());
        break;
    case LSP_LINK_LOAD: {
        const CRC source = pStream->ReadCRC(), dest = pStream->ReadCRC();
        _pSourceCore = CSpawnManager::Get().GetCore(source);
        _pDestCore = CSpawnManager::Get().GetCore(dest);
        break;
    }
    default:
        break;
    }
}

CScoreTarget *CScoreManager::FindScoreTarget(int iID) {
    for (auto it = _scoreTargetList.GetHead(); it.GetNode(); ++it)
        if ((*it)->_iID == iID)
            return *it;
    return nullptr;
}

CScoreAction *CScoreManager::FindScoreAction(int iID) {
    for (auto it = _scoreActionList.GetHead(); it.GetNode(); ++it)
        if ((*it)->_iID == iID)
            return *it;
    return nullptr;
}

void CScoreManager::AddRibbon(CRC cDescKey, int iRibbonIndex) {
    if (!_cRibbonTable[iRibbonIndex].crc)
        _cRibbonTable[iRibbonIndex] = cDescKey;
}

int CScoreManager::GetRibbonCount() {
    return static_cast<int>(std::count_if(std::begin(_cRibbonTable), std::end(_cRibbonTable),
            [](CRC ribbon) { return ribbon.crc != 0; }));
}

CRC CScoreManager::GetRibbonDesc(int iIndex) {
    return _cRibbonTable[iIndex];
}

const wchar *CScoreManager::GetPlayerName(CCore *pCore) {
    if (!pCore)
        return nullptr;
    return pCore->_pControllingPlayer ? pCore->_pControllingPlayer->_playerName : LocationGetString("code.unknownPlayer");
}

const wchar *CScoreManager::GetFactionName(CRC cFaction) {
    const CFaction *pFaction = CFactionManager::Get().GetFaction(cFaction);
    if (pFaction && cFaction != CRC("Default"))
        return LocationGetString(pFaction->_cDisplayName);
    return LocationGetString("code.unknownFaction");
}

void CScoreManager::ClearFeatData() {
    for (auto it = _scoreTargetList.GetHead(); it.GetNode(); ++it)
        (*it)->ClearFeatData();
}

void CScoreManager::InitializeFeats() {
    const auto streak = [this](CFeat::TFeatType type, float min, float max) {
        CKillStreakFeat *pFeat = new CKillStreakFeat();
        pFeat->SetMaxDownTime(30.0f);
        pFeat->SetMinStreakTime(min);
        pFeat->SetMaxStreakTime(max);
        pFeat->SetFeatIndex(type);
        _featList.Append(pFeat);
    };
    const auto blast = [this](CFeat::TFeatType type, int min, int max) {
        CMultikillFeat *pFeat = new CMultikillFeat();
        pFeat->SetMinKills(min);
        pFeat->SetMaxKills(max);
        pFeat->SetFeatIndex(type);
        _featList.Append(pFeat);
    };
    const auto tank = [this](CFeat::TFeatType type, DAMAGE_SCORE_TYPE eDamageScoreType) {
        CTankKilledFeat *pFeat = new CTankKilledFeat(eDamageScoreType);
        pFeat->SetFeatIndex(type);
        _featList.Append(pFeat);
    };
    streak(CFeat::FEAT_KILLSTREAK_2, 120.0f, 240.0f);
    streak(CFeat::FEAT_KILLSTREAK_4, 240.0f, 360.0f);
    streak(CFeat::FEAT_KILLSTREAK_6, 360.0f, 600.0f);
    streak(CFeat::FEAT_KILLSTREAK_10, 600.0f, 100000.0f);
    blast(CFeat::FEAT_MULTIKILL_2, 2, 2);
    blast(CFeat::FEAT_MULTIKILL_3, 3, 3);
    blast(CFeat::FEAT_MULTIKILL_4, 4, 7);
    blast(CFeat::FEAT_MULTIKILL_8, 8, 10000);
    _featList.Append(new CTeamKiller());
    _featList.Append(new CCivKiller());
    _featList.Append(new CPwned());
    _featList.Append(new CLvlWonNoLossesAuthenticFeat());
    _featList.Append(new CLvlWonHalfCoresNeverFiredFeat());
    _featList.Append(new CPwnage());
    _featList.Append(new CLvlWonNoLoadsSgtMajor());
    _featList.Append(new CLvlWonOneCharacterLeftFeat());
    _featList.Append(new CNoCivsLostFeat());
    _featList.Append(new CSoldierCrushedFeat());
    tank(CFeat::FEAT_TANK_KILL_GRENADES, DAMAGE_ST_GRENADE);
    tank(CFeat::FEAT_TANK_KILL_RPG, DAMAGE_ST_RPG);
    tank(CFeat::FEAT_TANK_KILL_AIRSTRIKE, DAMAGE_ST_AIRSTRIKE);
    ZeroList<CPlayer *> &players = CPlayerManager::Get()._PlayerList;
    for (auto it = players.GetHead(); it.GetNode(); ++it)
        if (CScoreTarget *pTarget = FindPlayerScoreTarget((*it)->_playerID))
            for (auto feat = _featList.GetHead(); feat.GetNode(); ++feat)
                (*feat)->SearchForFeat(pTarget);
}

void CScoreManager::CleanupFeats() {
    _featList.DeleteAll();
}

CFeatTable::CFeatTable() {
    ClearData();
}

void CFeatTable::ClearData() {
    for (CFeatData &feat : _featDataList)
        feat.ClearData();
}

CFeatTable::CFeatData &CFeatTable::GetFeatData(unsigned char iFeatIndex) {
    static CFeatData UNKNOWN_FEAT;
    if (iFeatIndex < 32)
        return _featDataList[iFeatIndex];
    UNKNOWN_FEAT.ClearData();
    return UNKNOWN_FEAT;
}

// A medal per line: name, text, picture, class, the picture's red, green and blue
bool CFeatTable::Initialize() {
    ClearData();
    ZeroFile file;
    file.OpenFile("feats.csv", "rt");
    if (!file)
        return false;
    char line[1024];
    while (!file.Eof()) {
        line[0] = '\0';
        file.Gets(line, sizeof line);
        if (line[0] == '#')
            continue;
        char *rest = line;
        const auto next = [&rest](const char *ends) -> const char * {
            rest += std::strspn(rest, ends);
            if (!*rest)
                return nullptr;
            char *token = rest;
            rest += std::strcspn(rest, ends);
            if (*rest)
                *rest++ = '\0';
            return token;
        };
        const char *pName = next(" \n,");
        const unsigned char index = pName ? GetFeatIndex(pName) : static_cast<unsigned char>(CFeat::FEAT_UNKNOWN);
        if (index == CFeat::FEAT_UNKNOWN)
            continue;
        const auto crc = [&next] {
            const char *token = next(",");
            return token ? CRC(token) : CRC();
        };
        const auto channel = [&next] {
            const char *token = next(",");
            return static_cast<unsigned char>(token ? std::atoi(token) : 255);
        };
        CFeatData &feat = GetFeatData(index);
        feat._cDescKey = crc();
        feat._cIconName = crc();
        switch (crc().crc) {
        case 0x19939b6b:
            feat._featClass = CFeatData::FC_A;
            break;
        case 0x14d0bdb2:
            feat._featClass = CFeatData::FC_B;
            break;
        case 0x1011a005:
            feat._featClass = CFeatData::FC_C;
            break;
        case 0xe56f000:
            feat._featClass = CFeatData::FC_D;
            break;
        case 0x7ec98b7a:
            feat._featClass = CFeatData::FC_Z;
            break;
        }
        const unsigned char r = channel(), g = channel(), b = channel();
        feat._iconColor.Set(r, g, b, 255);
    }
    return true;
}

unsigned char CFeatTable::GetFeatIndex(const char *pName) {
    static constexpr const char *NAMES[CFeat::FEAT_UNKNOWN] = {"finish_authentic", "half_kills_with_precision",
        "level_won_authentic_no_losses", "tank_kill_grenades", "multikill_8", "killstreak_10",
        "half_characters_never_fire", "level_won_no_loads", "kill_tank_solo", "multiplayer_ownage", "finish_sgtmajor",
        "multikill_4", "killstreak_6", "casevac_all_wounded", "tank_kill_rpg", "finish_sgt",
        "level_won_single_survivor", "multikill_3", "killstreak_4", "no_civ_deaths", "level_won_no_special",
        "tank_kill_airstrike", "enemy_kill_crush", "level_won", "own_fsw1", "win_ldr", "multikill_2", "killstreak_2",
        "civ_overkill", "teamkill", "level_lost_no_kills"};
    unsigned char index = 0;
    while (index < CFeat::FEAT_UNKNOWN && str::CompareNoCase(pName, NAMES[index]))
        index++;
    return index;
}

void CScoreManager::AddParData(CScoreManager::CParData &par) {
    par._fKillMin = par._fCommandMin = par._fCoverMin = par._fPrecisionMin = par._fGenevaMin = par._fAmmoMin = 0.0f;
    par._fKillPar = par._fKillMax = 0.015f;
    par._fCommandPar = par._fCommandMax = 0.65f;
    par._fCoverPar = par._fCoverMax = 0.95f;
    par._fPrecisionPar = par._fPrecisionMax = 1.0f;
    par._fGenevaPar = par._fGenevaMax;
    par._fAmmoPar = par._fAmmoMax = 0.95f;
    _parDataList.Append(par);
}

void CScoreManager::RemoveParData(CRC cFaction) {
    for (auto it = _parDataList.GetHead(); it.GetNode();)
        if ((*it)._cFaction == cFaction)
            it = _parDataList.Remove(it);
        else
            ++it;
}

CScoreManager::CParData *CScoreManager::GetParData(CRC cFaction) {
    for (auto it = _parDataList.GetHead(); it.GetNode(); ++it)
        if ((*it)._cFaction == cFaction)
            return &*it;
    return nullptr;
}

int CScoreManager::FilterScoreThroughPar(float fScore, float fPar, float fMin, float fMax) {
    const float score = std::max(std::min(fScore - fMin, fMax - fMin), 0.0f);
    return fPar - fMin > 0.0f ? static_cast<int>(score / (fPar - fMin) * 100.0f) : 0;
}

void CScoreManager::UpdateFeatData() {
    ClearFeatData();
    InitializeFeats();
    CleanupFeats();
}

CLeaderboardFeats::CLeaderboardFeats() : _pLeaderboardDataArray(new uint64_t[8]()), _featList() {}

CLeaderboardFeats::CLeaderboardFeats(CScoreTarget *pTarget) : CLeaderboardFeats() {
    LoadFeatData(pTarget);
}

CLeaderboardFeats::~CLeaderboardFeats() {
    delete[] _pLeaderboardDataArray;
}

int CLeaderboardFeats::GetLeaderboardEntityCount() {
    return 8;
}

uint64_t *CLeaderboardFeats::GetLeaderboardData() {
    return _pLeaderboardDataArray;
}

void CLeaderboardFeats::LoadLeaderboardData(uint64_t *pDataArray, int iArraySize) {
    if (iArraySize > 8)
        return;
    for (int i = 0; i < iArraySize; i++)
        _pLeaderboardDataArray[i] = pDataArray[i];
    UpdateFeatData();
}

int CLeaderboardFeats::GetFeatCount(unsigned char iFeatIndex) {
    return _featList[iFeatIndex];
}

void CLeaderboardFeats::ChangeFeatCount(unsigned char iFeatIndex, int iDelta) {
    _featList[iFeatIndex] = std::clamp(_featList[iFeatIndex] + iDelta, 0, 999);
    UpdateLeaderboardData();
}

void CLeaderboardFeats::LoadFeatData(CScoreTarget *pTarget) {
    if (!pTarget)
        return;
    std::copy(std::begin(pTarget->_featList), std::end(pTarget->_featList), _featList);
    UpdateLeaderboardData();
}

// Four medals to a number, the first in the high bits
void CLeaderboardFeats::UpdateLeaderboardData() {
    for (int i = 0; i < 8; i++) {
        uint64_t data = 0;
        for (int j = 0; j < 4; j++) {
            int &count = _featList[i * 4 + j];
            count = std::clamp(count, 0, 999);
            data = data << 16 | static_cast<uint64_t>(count);
        }
        _pLeaderboardDataArray[i] = data;
    }
}

void CLeaderboardFeats::UpdateFeatData() {
    for (int i = 0; i < 32; i++)
        _featList[i] = static_cast<int>(_pLeaderboardDataArray[i / 4] >> (48 - i % 4 * 16) & 0xffff);
}

CScoreManager &CScoreManager::Get() {
    return *s_pMe;
}

bool CScoreManager::Create() {
    static CScoreManager me;
    return true;
}

ZeroList<CScoreAction *> &CScoreManager::GetScoreActionList() {
    return _scoreActionList;  // inlined
}

CRC CScoreManager::GetWinningFaction() {
    return _cWinningFaction;
}

CFeatTable &CScoreManager::GetFeatTable() {
    return _featTable;  // inlined
}

bool CScoreManager::WantDisplay() {
    return _bWantDisplay;
}

bool CScoreManager::GameAborted() {
    return _bGameAborted;
}

void CScoreManager::SetGameAborted(bool value) {
    _bGameAborted = value;  // inlined
}

CScoreManager::CParData::CParData()
    : _fKillMin(0.0f), _fKillPar(0.0f), _fKillMax(0.0f), _fCommandMin(0.0f), _fCommandPar(0.0f), _fCommandMax(0.0f),
      _fCoverMin(0.0f), _fCoverPar(0.0f), _fCoverMax(0.0f), _fPrecisionMin(0.0f), _fPrecisionPar(0.0f),
      _fPrecisionMax(0.0f), _fGenevaMin(0.0f), _fGenevaPar(0.0f), _fGenevaMax(0.0f), _fAmmoMin(0.0f), _fAmmoPar(0.0f),
      _fAmmoMax(0.0f) {}

CFeatTable::CFeatData::CFeatData() {
    ClearData();
}

void CFeatTable::CFeatData::ClearData() {
    _cDescKey = CRC();
    _cIconName = CRC();
    _featClass = FC_A;
    _iconColor.Set(255, 255, 255, 255);
}

bool CScoreTarget::operator==(const CNetUserID &otherNetUserID) const {
    return false;
}

void CScoreTarget::IncrementAmmoUsage(CScoreTarget::TAmmoType ammoType, int iAmmoUsed) {}

int CScoreAction::GetID() {
    return _iID;  // inlined
}

CScoreAction::TScoreActionType CScoreAction::GetType() {
    return _type;  // inlined
}

float CScoreAction::GetTime() {
    return _fTime;  // inlined
}

CScoreTarget *CScoreAction::GetSource() {
    return _pSource;  // inlined
}

CScoreTarget *CScoreAction::GetDestination() {
    return _pDestination;  // inlined
}

ZeroVector3 CScoreAction::GetStartPos() {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

ZeroVector3 CScoreAction::GetEndPos() {
    return ZeroVector3(0.0f, 0.0f, 0.0f);
}

CCore::CoreType CScoreAction::GetSourceType() {
    return static_cast<CCore::CoreType>(0);
}

CCore::CoreType CScoreAction::GetDestType() {
    return static_cast<CCore::CoreType>(0);
}

CCore *CScoreAction::GetSourceCore() {
    return nullptr;
}

CCore *CScoreAction::GetDestCore() {
    return nullptr;
}

int CScoreAction::GetAmmoType() {
    return 0;
}

int CScoreAction::GetAmmoUsed() {
    return 0;
}

DAMAGE_SCORE_TYPE CScoreAction::GetDamageScoreType() {
    return DAMAGE_ST_UNKNOWN;
}

CNetUserID CScoreTarget::GetNetUserID() const {
    return CNetUserID();
}

CNetUserID CST_Player::GetNetUserID() const {
    return _netUserID;
}

ZeroVector3 CSA_Physical::GetStartPos() {
    return _vStartPos;
}

ZeroVector3 CSA_Physical::GetEndPos() {
    return _vEndPos;
}

CCore *CSA_EntityDamaged::GetSourceCore() {
    return _pSourceCore;
}

CCore *CSA_EntityDamaged::GetDestCore() {
    return _pDestCore;
}

DAMAGE_SCORE_TYPE CSA_EntityDamaged::GetDamageScoreType() {
    return _eDamageScoreType;
}

}  // namespace fswth
