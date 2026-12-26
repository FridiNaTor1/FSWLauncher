#pragma once
// How a medic carries a man away; the two actions of medics share it.
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/path/CAIPathfinder.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/cinematics/CEventAnimSetPtr.h"
#include "fswth/cinematics/CIdleCinematic.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/objects/soldiers/CHuman.h"

namespace fswth::medic {

constexpr float STEP = 0.7903474f;  // a round of the carrying animation, in metres

inline void Say(const CAISoldier *pMedic, TVOMacroEventType kType) {
    MVOMacroEvent vo;
    vo._Type = kType;
    vo._pSoldier = pMedic->_pCore;
    SendMsg(vo, CAIVOManager::Get().GetID(), CAIManager::Get().GetID());
}

// Alpha and Bravo get a new man for the one they leave; in an online game Charlie and Delta too.
inline bool IsReplaceable(CRC crcGroup) {
    CFactionManager &factions = CFactionManager::Get();
    return factions.GetUSAlpha() == crcGroup || factions.GetUSBravo() == crcGroup ||
           (CCampaignManager::_pCampaignManager->GetCampaign(CSettings::_pSettings->_currentCampaign)._bMultiplayer &&
                   (factions.GetUSCharlie() == crcGroup || factions.GetUSDelta() == crcGroup));
}

// What the new man says when he has come
inline void StartCinema(CCore *pCore, CRC crcCinema) {
    CCinematicManager::Get().StartIdleCinematic(new CIncidentalCinematicSetup(pCore, crcCinema, false, true, false, false,
            false, false, false, false, false, false, false, -1.0f, false, 0, false), 0.0f, 0.0f,
            IDLE_CHOOSE_RANDOM_WITH_REPEATS, 1);
}

// Beside the man who lies there, looking at him
inline void AidPosition(CAISoldier *pPatient, ZeroVector3 &outA, ZeroVector3 &outDir) {
    const ZeroMatrix &m = pPatient->_pSoldier->GetWorldMatrixSlow();
    const ZeroVector3 zero((m.up___.x + m.front___.x) * 0.0f, (m.front___.y + m.up___.y) * 0.0f,
            (m.up___.z + m.front___.z) * 0.0f);
    const ZeroVector3 right(m.right___.x * 1.1f, m.right___.y * 1.1f, m.right___.z * 1.1f);
    outA = zero - right + ZeroVector3(m.posit___);
    outDir = zero + right;
}

// The way there, without its first point
inline bool FindWay(const ZeroVector3 &kFrom, const ZeroVector3 &kTo, CCore *pCore, bool bAllowThresholdCross,
        ZeroList<ZeroVector3> &outWay) {
    CAIPath Path;
    ZeroVector3 src = kFrom, dst = kTo;
    if (CAIPathfinder::Get().Pathfind(&src, &dst, &Path, pCore, true, bAllowThresholdCross, nullptr, nullptr, nullptr, 0.0f,
                GRAPH_PEOPLE, true, nullptr) == CAIAStar<unsigned short>::SEARCH_FAILURE)
        return false;
    outWay.RemoveAll();
    Path.GetPointPath(outWay);
    outWay.Remove(outWay.first);
    return true;
}

inline float Length(const ZeroList<ZeroVector3> &kWay, ZeroVector3 vLast) {
    float dist = 0.0f;
    for (auto *pNode = kWay.first; pNode; pNode = pNode->next) {
        const float x = pNode->info.x - vLast.x, z = pNode->info.z - vLast.z;
        dist = Zero_sqrt(x * x + z * z) + dist;
        vLast = pNode->info;
    }
    return dist;
}

inline float Dot(const ZeroVector3 &a, const ZeroVector3 &b) {
    return a.y * b.y + a.z * b.z + b.x * a.x;
}

// He takes him up, turns if the way leads behind him, and carries him along the whole way. outDuration: until he walks
inline void QueueCarry(CAISoldier *pMedic, CAISoldier *pPatient, const CEventAnimSetPtr &kEventAnimSet,
        const ZeroVector3 &kDir, float dist, float &outDuration) {
    const TIdlePosture kAny = IDLE_NONE;
    CHuman *const pCarrier = pMedic->_pSoldier, *const pBody = pPatient->_pSoldier;
    AnimationSet *const pMedicAnim = kEventAnimSet->GetCustomAnimSet(pCarrier);
    AnimationSet *const pPatientAnim = kEventAnimSet->GetCustomAnimSet(pBody);
    pCarrier->QueueCustomAnim(CRC("civ_medicCarry_pickup"), pMedicAnim, IDLE_STD, kAny, true, false, &outDuration);
    pBody->ClearQueue();
    pBody->QueueCustomAnim(CRC("sld1_medicCarry_pickup"), pPatientAnim, kAny, kAny, false, false, nullptr);
    const ZeroVector3 dir = (pMedic->GetFeetPos() - pPatient->GetFeetPos()).GetNormalizeXZ();
    float dur = 0.0f;
    if (Dot(kDir, dir) < 0.2f) {
        const bool bLeft = dir.z * kDir.x + dir.x * (0.0f - kDir.z) + dir.y * 0.0f > 0.0f;
        pCarrier->QueueCustomAnim(bLeft ? CRC("civ_medicCarry_turn_LF") : CRC("civ_medicCarry_turn_RT"), pMedicAnim, kAny,
                kAny, false, false, &dur);
        pBody->QueueCustomAnim(bLeft ? CRC("sld1_medicCarry_turn_LF") : CRC("sld1_medicCarry_turn_RT"), pPatientAnim, kAny,
                kAny, false, false, nullptr);
        outDuration += dur;
    }
    for (float posi = STEP; dist > posi; posi += STEP) {
        pCarrier->QueueCustomAnim(CRC("civ_medicCarry"), pMedicAnim, kAny, kAny, false, false, nullptr);
        pBody->QueueCustomAnim(CRC("sld1_medicCarry_DownStairs"), CRC("sld1_medicCarry_UpStairs"), 0.0f, pPatientAnim, kAny,
                kAny, false, false, nullptr);
    }
    pCarrier->QueueCustomAnim(CRC("civ_medicCarry"), pMedicAnim, kAny, IDLE_STD, false, true, &dur);
    pBody->QueueCustomAnim(CRC("sld1_medicCarry"), pPatientAnim, kAny, IDLE_STD, false, true, nullptr);
}

// A step backwards with the man before him. IfStuck() may look for another way; false: nothing more this time
template <class F>
bool Carry(CAISoldier *pMedic, CAISoldier *pPatient, ZeroList<ZeroVector3> &ioWay, ZeroVector3 &ioDestPos,
        ZeroVector3 &ioDestDir, float &ioTime, float dt, const F &IfStuck) {
    // It takes four seconds to turn into the next piece of the way.
    ioTime = dt * 0.25f + ioTime;
    if (ioTime > 1.0f)
        ioTime = 1.0f;
    const ZeroVector3 pos = pMedic->GetFeetPos();
    ZeroVector3 facing;
    pMedic->GetCurrFacing(&facing);
    facing = ZeroVector3(0.0f - facing.x, 0.0f - facing.y, 0.0f - facing.z);
    ZeroVector3 dir = (ioDestPos - pos).GetNormalizeXZ();
    if (Dot(ioDestDir, dir) < 0.2f) {
        ioWay.Remove(ioDestPos);
        if (ioWay.GetCount() > 0) {
            ioDestPos = ioWay.first->info;
            ioDestDir = (ioDestPos - pos).GetNormalizeXZ();
            ioTime = 0.0f;
        }
    }
    if (!IfStuck())
        return false;
    const float t = 1.0f - ioTime;
    dir = ZeroVector3(ioTime * dir.x + t * facing.x, dir.y * ioTime + facing.y * t, dir.z * ioTime + facing.z * t)
                  .GetNormalizeXZ();
    const ZeroVector3 back(0.0f - dir.x, 0.0f - dir.y, 0.0f - dir.z);
    pMedic->_pSoldier->SetInitialOrientation(back);
    pPatient->_pSoldier->SetInitialPosition(pos - dir * 0.25f);
    pPatient->_pSoldier->SetInitialOrientation(back);
    return true;
}

}  // namespace fswth::medic
