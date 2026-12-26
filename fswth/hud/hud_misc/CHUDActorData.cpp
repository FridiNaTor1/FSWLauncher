#include "fswth/hud/hud_misc/CHUDActorData.h"

#include "fswth/ai/CAIActor.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/hud/hud_command/CHUDCmd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/runtime/unported.h"
#include "fswth/spawning/cores/CCore.h"

namespace fswth {

void CHUDActorData::Setup() {
    Clear();
}

void CHUDActorData::SetUnderFireLevel(CHUDActorData::TUnderFireLevel value) {
    _UnderFireLevel = value;  // inlined
}

CHUDActorData::TUnderFireLevel CHUDActorData::GetUnderFireLevel() const {
    return _UnderFireLevel;  // inlined
}

bool CHUDActorData::IsDead() const {
    return _bDead;  // inlined
}

float CHUDActorData::GetDeadCDTimer() const {
    return _DeadCDTimer;  // inlined
}

void CHUDActorData::SetKnown(int team, bool bKnown) {
    _TeamInfo[team]._bKnown = bKnown;
}

void CHUDActorData::ClearKnown(int team) {
    _TeamInfo[team]._bKnown = false;
}

void CHUDActorData::ClearKnownAllTeams() {
    for (CTeamInfo &info : _TeamInfo)
        info._bKnown = false;
}

bool CHUDActorData::IsKnown(int team) const {
    return _TeamInfo[team]._bKnown;
}

void CHUDActorData::SetLastKnownPos(int team, const ZeroVector3 &pos) {
    _TeamInfo[team]._LastKnownPos = pos;
}

const ZeroVector3 &CHUDActorData::GetLastKnownPos(int team) const {
    return _TeamInfo[team]._LastKnownPos;
}

void CHUDActorData::SetTimeSinceLastVisible(int team, float time) {
    _TeamInfo[team]._TimeSinceLastVisible = time;
}

float CHUDActorData::GetTimeSinceLastVisible(int team) const {
    return _TeamInfo[team]._TimeSinceLastVisible;
}

void CHUDActorData::SetCoverage(int team, TCoverage coverage) {
    _TeamInfo[team]._Coverage = coverage;
}

TCoverage CHUDActorData::GetCoverage(int team) const {
    return _TeamInfo[team]._Coverage;
}

void CHUDActorData::GetGPSInfo(bool &, bool &, ZeroVector3 &, float &) const {
    UNPORTED("CHUDActorData::GetGPSInfo");  // inlined
}

THUDActorType CHUDActorData::GetType() const {
    return _Type;  // inlined
}

void CHUDActorData::SetNext(CHUDActorData *value) {
    _pNext = value;  // inlined
}

void CHUDActorData::SetPrev(CHUDActorData *value) {
    _pPrev = value;  // inlined
}

CHUDActorData *CHUDActorData::GetNext() {
    return _pNext;  // inlined
}

CHUDActorData *CHUDActorData::GetPrev() {
    return _pPrev;  // inlined
}

CHUDActorData *CHUDActorData::GetPrevHostile() {
    UNPORTED_RETURN("CHUDActorData::GetPrevHostile", CHUDActorData *);  // inlined
}

CHUDActorData *CHUDActorData::GetPrevFriendly() {
    UNPORTED_RETURN("CHUDActorData::GetPrevFriendly", CHUDActorData *);  // inlined
}

CHUDActorData::CTeamInfo::CTeamInfo() : _bKnown(false), _TimeSinceLastVisible(0.0f), _Coverage{} {}

CHUDActorData::CTeamInfo::~CTeamInfo() {}

CHUDActorReconInfo::~CHUDActorReconInfo() {}

CHUDActorData::CHUDActorData() : _pNext(nullptr), _pPrev(nullptr) {
    Clear();
}

CHUDActorData::~CHUDActorData() {
    Clear();
}

void CHUDActorData::Clear() {
    _UnderFireLevel = UNDER_FIRE_LEVEL_NONE;
    _bDead = false;
    _DeadCDTimer = 0.0f;
    _HUDIcons.Clear();
    for (CTeamInfo &info : _TeamInfo) {
        info = CTeamInfo();
        info._TimeSinceLastVisible = 1000000.0f;
    }
    _pCore = nullptr;
    _Type = HUD_ENEMY_TYPE_UNKNOWN;
}

// 1 = nobody of the local faction's, then a fire team and its two buddy teams for alpha, bravo, charlie and delta
int CHUDActorData::GetIndexFromCRC(CRC crcTeam) {
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(crcTeam, false);
    int iBuddyTeam = 0;
    if (pTeam) {
        if (pTeam->GetRoot() != pTeam && pTeam->_pLeaderAI)
            if (CAISoldier *pLeader = pTeam->_pLeaderAI->GetAISoldier())
                iBuddyTeam = pLeader->GetBuddyTeamIndex() + 1;
        if (CAITeam *pRoot = pTeam->GetRoot())
            crcTeam = pRoot->_Label;
    }
    if (const CFaction *pFaction = CFactionManager::Get().GetLocalPlayerFaction()) {
        const CRC groups[] = {pFaction->_alphaGroup, pFaction->_bravoGroup, pFaction->_charlieGroup, pFaction->_deltaGroup};
        for (int i = 0; i < 4; i++)
            if (groups[i] == crcTeam)
                return 2 + i * 3 + iBuddyTeam;
    }
    return 1;
}

CAIActor *CHUDActorData::GetAIActor() const {
    return _pCore ? _pCore->_pActor : nullptr;
}

CHUDActorReconInfo::CHUDActorReconInfo() {
    _ReconPos.x = 0.0f;
    _ReconPos.y = 0.0f;
    _ReconPos.z = 0.0f;
    _pCore = nullptr;
}

int CHUDActorData::GetBestKnownTeam() const {
    int best = 1;
    float time = _TeamInfo[1]._TimeSinceLastVisible;
    for (int i = 2; i < ARRAY_SIZE; i++) {
        if (time > _TeamInfo[i]._TimeSinceLastVisible || time < 0.0f) {
            time = _TeamInfo[i]._TimeSinceLastVisible;
            best = i;
        }
    }
    return best;
}

CHUDActorData *CHUDActorData::GetNextHostile() {
    const CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!pViewed || !pViewed->_pActor)
        return nullptr;
    const int side = const_cast<CCore *>(pViewed)->GetSide();
    for (CHUDActorData *pData = _pNext; pData; pData = pData->_pNext)
        if (CAIActor *pActor = pData->GetAIActor(); pActor && pActor->IsHostileTo(side))
            return pData;
    return nullptr;
}

// The original looks for a hostile one from there on when the next one is hostile. Nothing calls it.
CHUDActorData *CHUDActorData::GetNextFriendly() {
    CCore *pViewed = CHUDCmd::Get()._pViewedCore;
    if (!pViewed || !pViewed->_pActor || !_pNext)
        return nullptr;
    CAIActor *pActor = _pNext->GetAIActor();
    return pActor && !pActor->IsHostileTo(static_cast<int>(pViewed->GetSide())) ? _pNext : _pNext->GetNextHostile();
}

}  // namespace fswth
