#include "fswth/ai/actors/CAISquad.h"

#include "fswth/ai/CAIFormation.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/CAITuning.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/CSpawnManager.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

template <class F>
static void ForTeams(CAISquad *pSquad, F f) {
    for (auto *pNode = pSquad->_Teams.first; pNode; pNode = pNode->next)
        if (CAITeam *const pTeam = pNode->info.GetAITeam())
            f(pTeam);
}

CAISquad::CAISquad(const char *sLabel) : CAIActor(sLabel), _pLeader(nullptr) {

}

CAISquad::CAISquad(CRC Label) : CAIActor(Label), _pLeader(nullptr) {

}

CAISquad::~CAISquad() {

}

void CAISquad::AddTeam(CAITeamHandle Team) {
    _Teams.Append(Team);
    Team.GetAITeam()->SetSquad(this);
}

void CAISquad::BeginFrame() {
    CAIActor::BeginFrame();
    ForTeams(this, [](CAITeam *p) { p->BeginFrame(); });
}

void CAISquad::EndFrame() {
    CAIActor::EndFrame();
    ForTeams(this, [](CAITeam *p) { p->EndFrame(); });
}

void CAISquad::Update(float dt) {
    const CRC NULLTeam("NULLBuddyTeam");
    for (auto it = _Teams.GetHead(); it;) {
        CAITeam *const pTeam = (*it).GetAITeam();
        if (!pTeam || pTeam->_Label == NULLTeam) {
            it = _Teams.Remove(it);
            continue;
        }
        if (pTeam->GetRoot()->GetSoldierCount(true))
            pTeam->Update(dt);
        if (!pTeam->GetRoot()->GetSoldierCount(true)) {
            CAIManager::Get().DeleteTeam(pTeam);
            it = _Teams.Remove(it);
        } else {
            it++;
        }
    }
}

void CAISquad::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    if (pass == LSP_LINK_SAVE) {
        pStream->WriteBits(static_cast<uint32_t>(_Teams.GetCount()), 32);
        for (auto *pNode = _Teams.first; pNode; pNode = pNode->next)
            pNode->info.Save(pStream);
    } else if (pass == LSP_LINK_LOAD) {
        for (int i = static_cast<int>(pStream->ReadBits(32)); i > 0; i--) {
            CAITeamHandle handle;
            handle.Load(pStream);
            _Teams.Append(handle);
        }
    }
    CAIActor::LoadSave(pStream, pass);
}

void CAISquad::Render(ZeroCamera *pCamera) {
    CAIActor::Render(pCamera);
    ForTeams(this, [&](CAITeam *p) { p->Render(pCamera); });
}

float CAISquad::CalculateFirepower() {
    float fFirepower = 0.0f;
    ForTeams(this, [&](CAITeam *p) { fFirepower += p->CalculateFirepower(); });
    return fFirepower;
}

CAISoldier *CAISquad::GetTeamLeader(CRC team) {
    CAITeam *const pTeam = CAIManager::Get().GetTeamByCRC(team, true);
    return pTeam ? pTeam->GetLeader() : nullptr;
}

void CAISquad::GetCoreList(ZeroList<CCore *> &coreList) {
    ForTeams(this, [&](CAITeam *p) {
        if (p->GetRoot() == p)
            p->GetSoldiersDeep(coreList, true);
    });
}

int CAISquad::GetCoreList(CCore **lplpOutList, int bufSize) {
    int count = 0;
    ForTeams(this, [&](CAITeam *p) {
        if (p->GetRoot() == p)
            count += p->GetSoldiersDeep(lplpOutList, bufSize, count);
    });
    return count;
}

void CAISquad::RemoveDestination(CAISoldier *pSoldier) {
    _DestMap.Remove(pSoldier);
}

void CAISquad::AddDestination(CAISoldier *pSoldier, ZeroVector3 dest) {
    _DestMap.Replace(dest, pSoldier);
}

void CAISquad::AddDestinations(CAITeam *pTeam, CAIFormation &formation) {
    int roles[5];
    ZeroVector3 spots[5];
    int count = 0;
    formation.GetLinearArray(formation._Origin, spots, roles, count);
    for (int i = 0; i < count; i++)
        if (CAISoldier *const pSoldier = pTeam->FindSoldierByRole(static_cast<CAISoldier::TRole>(roles[i]), true))
            AddDestination(pSoldier, spots[i]);
}

void CAISquad::GetDestinationList(ZeroList<ZeroVector3> &outList) {
    // The original goes by the addresses of the soldiers, which differ from machine to machine here: by their IDs
    ZeroTree<ZeroVector3, unsigned int> byID;
    for (auto *pNode = _DestMap.Minimum(); pNode; pNode = pNode->Next())
        byID.Insert(pNode->info, pNode->key->_ID);
    for (auto *pNode = byID.Minimum(); pNode; pNode = pNode->Next())
        outList.Prepend(pNode->info);
}

bool CAISquad::LocationTaken(CAISoldier *pSoldier, const ZeroVector3 &loc) {
    for (auto *pNode = CSpawnManager::Get()._aiActorList.first; pNode; pNode = pNode->next) {
        CAISoldier *const pOther = pNode->info->GetSoldierPtr();
        if (!pOther || pOther->IsOut() || pOther->_bStompable)
            continue;
        if (pSoldier && pOther->GetTeam() && pOther->GetTeam() == pSoldier->GetTeam())
            continue;
        if (CAISoldier::CloseToPoint(loc, pOther->GetFeetPos(), CAITuning::Get().FORMATION_LINEFORMATIONSPACING))
            return true;
    }
    return false;
}

bool CAISquad::DestinationTaken(CAISoldier *pSoldier, const ZeroVector3 &dest, float fSearchRadius) {
    if (fSearchRadius == -1.0f)
        fSearchRadius = CAITuning::Get().FORMATION_LINEFORMATIONSPACING;
    for (auto *pNode = _DestMap.Minimum(); pNode; pNode = pNode->Next())
        if (pNode->key != pSoldier && CAISoldier::CloseToPoint(dest, pNode->info, fSearchRadius))
            return true;
    return false;
}

bool CAISquad::GetDestination(CAISoldier *pSoldier, ZeroVector3 &outDest) {
    auto *const pNode = _DestMap.Find(pSoldier);
    if (!pNode)
        return false;
    outDest = pNode->info;
    return true;
}

bool CAISquad::Threat(CAIThreat &ioThreat) {
    return false;
}

bool CAISquad::IsHostileTo(CAIActor &Actor) {
    return false;
}

CAISquad *CAISquad::GetSquadPtr() {
    return this;
}

ZeroList<CAITeamHandle> &CAISquad::GetTeams() {
    return _Teams;  // inlined
}

void CAISquad::SetLeader(CAISoldier &Leader) {
    _pLeader = &Leader;  // inlined
}

CAISoldier *CAISquad::GetLeader() {
    return _pLeader;  // inlined
}

ZeroList<CAITeamHandle> &CAISquad::GetEmptyTeams() {
    return _EmptyTeams;  // inlined
}

void CAISquad::ReserveCover(ZeroVector3 &v) {
    _CoverList.Append(v);  // inlined
}

void CAISquad::ResetCover() {
    _CoverList.RemoveAll();  // inlined
}

ZeroList<ZeroVector3> &CAISquad::GetCoverList() {
    return _CoverList;  // inlined
}

const char *CAISquad::GetDebugName() const {
    return "CAISquad";
}

}  // namespace fswth
