#include "fswth/ai/vo/CAIVOSubscriber.h"

#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAIBuddyTeam.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/vo/CAIVOManager.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMessages.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/sound/speech_lengths.h"
#include "fswth/spawning/cores/CSoldierCore.h"

namespace fswth {

static void CopyCue(char *pOut, const char *pCue) {
    str::Copy(pOut, pCue, 0x80);
}

CAIVOSubscriber::CAIVOSubscriber(ZeroList<CCore *> *pSoldiers, CAIVOSubscriber::TWildcard wildcard, float priority,
        float probability, TVOHandSignal handSignal, char *cueName, CAIVOSubscriber::TFlags flags,
        TVOMacroEventType chainEvent, float preDelay)
    : _Wildcard(wildcard), _Priority(priority), _Probability(probability), _HandSignal(handSignal), _CueName(),
      _Flags(flags), _ChainEvent(chainEvent), _PreDelay(preDelay), _PreDelayLeft(0.0f) {
    if (pSoldiers)
        _Soldiers = *pSoldiers;
    if (cueName && str::CompareNoCase(cueName, "none"))
        CopyCue(_CueName, cueName);
}

CAIVOSubscriber::CAIVOSubscriber(const CAIVOSubscriber &original)
    : _Wildcard(original._Wildcard), _Soldiers(original._Soldiers), _Priority(original._Priority),
      _Probability(original._Probability), _HandSignal(original._HandSignal), _CueName(), _Flags(original._Flags),
      _ChainEvent(original._ChainEvent), _PreDelay(original._PreDelay), _PreDelayLeft(original._PreDelayLeft),
      _PreDelayMessage(original._PreDelayMessage) {
    CopyCue(_CueName, original._CueName);
}

// The original takes every core for a soldier's: a vehicle's or a civilian's is shorter, and it reads what lies behind it
int CAIVOSubscriber::GetCoreRole(const CCore *pCore) {
    return pCore && pCore->_eType == CCore::CT_SOLDIER ? static_cast<const CSoldierCore *>(pCore)->_iRole : 0;
}

// Who a wildcard means: by the roles in the team of the message, in the other buddy team, or in the faction's alpha,
// bravo, charlie and delta groups. The names with a star mean the same as those without one.
void CAIVOSubscriber::BuildWildcardSoldierList(MVOMacroEvent &Msg, CAIVOSubscriber::TWildcard wildcard,
        ZeroList<CCore *> &outList, bool bUseStartingRole) {
    using Role = CAISoldier::TRole;
    CAITeam *const pTeam = Msg._TeamHandle.GetAITeam();
    CAISoldier *const pSoldier = Msg._pSoldier ? Msg._pSoldier->GetAISoldier() : nullptr;
    const int role = pSoldier ? pSoldier->GetStartingRole() : GetCoreRole(Msg._pSoldier);

    CFaction *pFaction = nullptr;
    if (pTeam && pTeam->_pLeaderAI && pTeam->_pLeaderAI->GetAISoldier())
        pFaction = CFactionManager::Get().GetFaction(pTeam);

    auto group = [&](CRC CFaction::*pGroup) -> CAITeam * {
        return pFaction ? CAIManager::Get().GetTeamByCRC(pFaction->*pGroup, false) : nullptr;
    };
    auto add = [&](CAISoldier *pFound) {
        if (pFound)
            outList.Prepend(pFound->_pCore);
    };
    auto addRole = [&](CAITeam *pFrom, Role wanted) {
        if (!pFrom)
            return;
        if (bUseStartingRole)
            add(pFrom->FindSoldierByStartingRole(wanted, true));
        else
            add(wanted == CAISoldier::ROLE_TEAMLEADER ? pFrom->GetLeader() : pFrom->FindSoldierByRole(wanted, true));
    };
    auto addAll = [&](CAITeam *pFrom) {
        if (!pFrom)
            return;
        for (auto it = pFrom->_Soldiers.GetHead(); it; it++)
            outList.Prepend(*it);
    };
    // Buddy teams go by the roles at the start: team leader and automatic rifleman are the first one, grenadier and
    // rifleman the second.
    auto addStarting = [&](CAITeam *pFrom, Role wanted) {
        if (pFrom)
            add(pFrom->GetRoot()->FindSoldierByStartingRole(wanted, true));
    };
    auto addBuddy = [&](bool bOther, Role first, Role second) {
        if (!pTeam)
            return;
        const bool bInFirst = pTeam->IsBuddyTeam()
                ? pTeam->GetRoot()->_pBuddyTeams[0] == pTeam
                : role != CAISoldier::ROLE_RIFLEMAN && role != CAISoldier::ROLE_GRENADIER;
        addStarting(pTeam, bInFirst != bOther ? first : second);
    };

    switch (wildcard) {
    case WILDCARD_TEAMLEADER:
    case WILDCARD_STARTEAMLEADER:
        addRole(pTeam, CAISoldier::ROLE_TEAMLEADER);
        break;
    case WILDCARD_AUTORIFLEMAN:
    case WILDCARD_STARAUTORIFLEMAN:
        addRole(pTeam, CAISoldier::ROLE_AUTORIFLEMAN);
        break;
    case WILDCARD_GRENADIER:
    case WILDCARD_STARGRENADIER:
        addRole(pTeam, CAISoldier::ROLE_GRENADIER);
        break;
    case WILDCARD_RIFLEMAN:
    case WILDCARD_STARRIFLEMAN:
        addRole(pTeam, CAISoldier::ROLE_RIFLEMAN);
        break;
    case WILDCARD_ALPHATEAMLEADER:
    case WILDCARD_STARALPHATEAMLEADER:
        addRole(group(&CFaction::_alphaGroup), CAISoldier::ROLE_TEAMLEADER);
        break;
    case WILDCARD_ALPHATEAMAUTORIFLEMAN:
    case WILDCARD_STARALPHATEAMAUTORIFLEMAN:
        addRole(group(&CFaction::_alphaGroup), CAISoldier::ROLE_AUTORIFLEMAN);
        break;
    case WILDCARD_ALPHATEAMGRENADIER:
    case WILDCARD_STARALPHATEAMGRENADIER:
        addRole(group(&CFaction::_alphaGroup), CAISoldier::ROLE_GRENADIER);
        break;
    case WILDCARD_ALPHATEAMRIFLEMAN:
    case WILDCARD_STARALPHATEAMRIFLEMAN:
        addRole(group(&CFaction::_alphaGroup), CAISoldier::ROLE_RIFLEMAN);
        break;
    case WILDCARD_BRAVOTEAMLEADER:
    case WILDCARD_STARBRAVOTEAMLEADER:
        addRole(group(&CFaction::_bravoGroup), CAISoldier::ROLE_TEAMLEADER);
        break;
    case WILDCARD_BRAVOTEAMAUTORIFLEMAN:
    case WILDCARD_STARBRAVOTEAMAUTORIFLEMAN:
        addRole(group(&CFaction::_bravoGroup), CAISoldier::ROLE_AUTORIFLEMAN);
        break;
    case WILDCARD_BRAVOTEAMGRENADIER:
    case WILDCARD_STARBRAVOTEAMGRENADIER:
        addRole(group(&CFaction::_bravoGroup), CAISoldier::ROLE_GRENADIER);
        break;
    case WILDCARD_BRAVOTEAMRIFLEMAN:
    case WILDCARD_STARBRAVOTEAMRIFLEMAN:
        addRole(group(&CFaction::_bravoGroup), CAISoldier::ROLE_RIFLEMAN);
        break;
    case WILDCARD_CHARLIETEAMLEADER:
        addRole(group(&CFaction::_charlieGroup), CAISoldier::ROLE_TEAMLEADER);
        break;
    case WILDCARD_DELTATEAMLEADER:
        addRole(group(&CFaction::_deltaGroup), CAISoldier::ROLE_TEAMLEADER);
        break;
    case WILDCARD_BUDDYTEAMLEADER:
    case WILDCARD_STARBUDDYTEAMLEADER:
        addBuddy(false, CAISoldier::ROLE_TEAMLEADER, CAISoldier::ROLE_GRENADIER);
        break;
    case WILDCARD_BUDDYTEAM2ND:
    case WILDCARD_STARBUDDYTEAM2ND:
        addBuddy(false, CAISoldier::ROLE_AUTORIFLEMAN, CAISoldier::ROLE_RIFLEMAN);
        break;
    case WILDCARD_OTHERBUDDYTEAMLEADER:
    case WILDCARD_STAROTHERBUDDYTEAMLEADER:
        addBuddy(true, CAISoldier::ROLE_TEAMLEADER, CAISoldier::ROLE_GRENADIER);
        break;
    case WILDCARD_OTHERBUDDYTEAM2ND:
    case WILDCARD_STAROTHERBUDDYTEAM2ND:
        addBuddy(true, CAISoldier::ROLE_AUTORIFLEMAN, CAISoldier::ROLE_RIFLEMAN);
        break;
    case WILDCARD_ROOTBUDDY:
    case WILDCARD_STARROOTBUDDY: {
        static constexpr Role buddies[5] = {CAISoldier::ROLE_NONE, CAISoldier::ROLE_GRENADIER, CAISoldier::ROLE_RIFLEMAN,
                CAISoldier::ROLE_TEAMLEADER, CAISoldier::ROLE_AUTORIFLEMAN};
        if (role >= 1 && role <= 4)
            addStarting(pTeam, buddies[role]);
        break;
    }
    case WILDCARD_ALPHABUDDYTEAM0LEADER:
    case WILDCARD_STARALPHABUDDYTEAM0LEADER:
        addStarting(group(&CFaction::_alphaGroup), CAISoldier::ROLE_TEAMLEADER);
        break;
    case WILDCARD_ALPHABUDDYTEAM02ND:
    case WILDCARD_STARALPHABUDDYTEAM02ND:
        addStarting(group(&CFaction::_alphaGroup), CAISoldier::ROLE_AUTORIFLEMAN);
        break;
    case WILDCARD_ALPHABUDDYTEAM1LEADER:
    case WILDCARD_STARALPHABUDDYTEAM1LEADER:
        addStarting(group(&CFaction::_alphaGroup), CAISoldier::ROLE_GRENADIER);
        break;
    case WILDCARD_ALPHABUDDYTEAM12ND:
    case WILDCARD_STARALPHABUDDYTEAM12ND:
        addStarting(group(&CFaction::_alphaGroup), CAISoldier::ROLE_RIFLEMAN);
        break;
    case WILDCARD_BRAVOBUDDYTEAM0LEADER:
    case WILDCARD_STARBRAVOBUDDYTEAM0LEADER:
        addStarting(group(&CFaction::_bravoGroup), CAISoldier::ROLE_TEAMLEADER);
        break;
    case WILDCARD_BRAVOBUDDYTEAM02ND:
    case WILDCARD_STARBRAVOBUDDYTEAM02ND:
        addStarting(group(&CFaction::_bravoGroup), CAISoldier::ROLE_AUTORIFLEMAN);
        break;
    case WILDCARD_BRAVOBUDDYTEAM1LEADER:
    case WILDCARD_STARBRAVOBUDDYTEAM1LEADER:
        addStarting(group(&CFaction::_bravoGroup), CAISoldier::ROLE_GRENADIER);
        break;
    case WILDCARD_BRAVOBUDDYTEAM12ND:
    case WILDCARD_STARBRAVOBUDDYTEAM12ND:
        addStarting(group(&CFaction::_bravoGroup), CAISoldier::ROLE_RIFLEMAN);
        break;
    case WILDCARD_SOLDIER:
        if (pSoldier)
            outList.Prepend(Msg._pSoldier);
        break;
    case WILDCARD_ALLTEAM:
        addAll(pTeam);
        break;
    case WILDCARD_ALPHATEAM:
    case WILDCARD_STARALPHATEAM:
        addAll(pFaction ? group(&CFaction::_alphaGroup) : pTeam);
        break;
    case WILDCARD_BRAVOTEAM:
    case WILDCARD_STARBRAVOTEAM:
        addAll(pFaction ? group(&CFaction::_bravoGroup) : pTeam);
        break;
    default:
        break;
    }
}

// The line as shouted (".u") for soldiers under fire, if the voice has it.
void CAIVOSubscriber::ChooseStressedCue(char *pInCueName, CAISoldier *pSoldier, CAISoldier *pOtherSoldier,
        char *pOutCueName) {
    CopyCue(pOutCueName, pInCueName);
    if (pOtherSoldier && !str::CompareNoCase(pOutCueName, "*SoldierName"))
        CopyCue(pOutCueName, pOtherSoldier->_pSoldier->_DisplayName);

    VO_TABLE table;
    int variation;
    char cue[0x80];
    CAIOrator::BuildCueName(pSoldier, pOutCueName, cue);
    const bool bFound = GetSubtitleLine(CRC(cue), table, variation) != nullptr;

    CAITeam *const pTeam = pSoldier->GetTeam();
    const bool bStressed = (pTeam && pTeam->IsUnderFireDeep()) || pSoldier->_RulesHelper._bUnderFire
            || (pTeam && pTeam->_RulesHelper._bUnderFire);
    if (!bStressed && bFound)
        return;

    char stressed[0x80];
    CopyCue(stressed, pOutCueName);
    str::Append(stressed, ".u", static_cast<int>(sizeof stressed));
    CAIOrator::BuildCueName(pSoldier, stressed, cue);
    if (GetSubtitleLine(CRC(cue), table, variation) && !speech_lengths::IsLacking(speech_lengths::GetCue(cue, table), CRC(cue), variation))
        CopyCue(pOutCueName, stressed);
}

void CAIVOSubscriber::Update(float dt) {
    if (_PreDelayLeft > 0.0f) {
        _PreDelayLeft -= dt;
        if (_PreDelayLeft <= 0.0f)
            Activate(_PreDelayMessage, false);
    }
}

void CAIVOSubscriber::Activate(MVOMacroEvent &Msg, bool bCheckPreDelay) {
    CAITeam *const pTeam = Msg._TeamHandle.GetAITeam();
    if (!(CRandomManager::Get()._aiRand.GetRandFloat() * 100.0f <= Msg._Probability + _Probability))
        return;
    if (bCheckPreDelay && _PreDelay > 0.0f) {
        _PreDelayLeft = _PreDelay;
        _PreDelayMessage = Msg;
        return;
    }

    ZeroList<CCore *> soldiers;
    BuildWildcardSoldierList(Msg, _Wildcard, soldiers, false);
    for (auto it = _Soldiers.GetHead(); it; it++)
        soldiers.Append(*it);

    CAISoldier *pLastSpeaker = nullptr;
    for (auto it = soldiers.GetHead(); it; it++) {
        CAISoldier *const pSpeaker = (*it)->GetAISoldier();
        if (!pSpeaker || !pSpeaker->_bAllowBaseVO)
            continue;
        CAISoldier *const pSoldier = Msg._pSoldier ? Msg._pSoldier->GetAISoldier() : nullptr;
        if (pSoldier && _Flags & FLAG_RELATIONSHIP) {
            const CAIVORelationship *const pRelationship = CAIVOManager::Get().FindRelationship(pSpeaker, pSoldier);
            if (!pRelationship || pRelationship->_Time > pSoldier->_TeamTime)
                continue;
        }
        if (_Flags & FLAG_MINTEAM && pTeam) {
            int count = pTeam->_Soldiers.GetCount();
            for (CAIBuddyTeam *pBuddyTeam : pTeam->_pBuddyTeams)
                if (pBuddyTeam)
                    count += pBuddyTeam->GetSoldierCount(false);
            if (count < 2)
                continue;
        }
        if (!_CueName[0] && _HandSignal == VOHANDSIGNAL_NONE)
            continue;

        char cue[0x80];
        ChooseStressedCue(_CueName, pSpeaker, Msg._pOther ? Msg._pOther->GetAISoldier() : nullptr, cue);
        CAIOrator &orator = pSpeaker->_Orator;
        if (Msg._bFlush)
            orator.Flush(Msg._Priority);
        pLastSpeaker = pSpeaker;
        const float priority = _Priority + Msg._Priority;
        const bool bSynchronous = (_Flags & FLAG_SYNC) != 0;
        if (_HandSignal == VOHANDSIGNAL_POINT) {
            orator.AddOration(cue, false, Msg._Point, false, CAITeamHandle(), priority, bSynchronous, Msg._bThroughRadio);
            continue;
        }
        if (_HandSignal == VOHANDSIGNAL_HOLD) {
            float duration;
            pSpeaker->_pSoldier->TriggerAnimation(static_cast<TTriggerAnim>(0x2c), duration);
        }
        orator.AddOration(cue, false, TRIGGER_NONE, CAITeamHandle(), priority, bSynchronous, Msg._bThroughRadio,
                _HandSignal == VOHANDSIGNAL_LOOK ? &Msg._Point : nullptr);
    }

    if (_ChainEvent != VOMACROEVENT_NONE) {
        MVOMacroEvent chained = Msg;
        chained._Type = _ChainEvent;
        if (pLastSpeaker)
            chained._Point = pLastSpeaker->GetEyePos(false, false);
        SendMsg(chained, CAIVOManager::Get().GetID(), CAIVOManager::Get().GetID());
    }
}

bool CAIVOSubscriber::IsBuddyTeamWildcard(CAIVOSubscriber::TWildcard wildcard) {
    switch (wildcard) {
    case WILDCARD_BUDDYTEAMLEADER:
    case WILDCARD_BUDDYTEAM2ND:
    case WILDCARD_OTHERBUDDYTEAMLEADER:
    case WILDCARD_OTHERBUDDYTEAM2ND:
    case WILDCARD_ALPHABUDDYTEAM0LEADER:
    case WILDCARD_ALPHABUDDYTEAM02ND:
    case WILDCARD_ALPHABUDDYTEAM1LEADER:
    case WILDCARD_ALPHABUDDYTEAM12ND:
    case WILDCARD_BRAVOBUDDYTEAM0LEADER:
    case WILDCARD_BRAVOBUDDYTEAM02ND:
    case WILDCARD_BRAVOBUDDYTEAM1LEADER:
    case WILDCARD_BRAVOBUDDYTEAM12ND:
        return true;
    default:
        return false;
    }
}

CAIVOSubscriber::TWildcard CAIVOSubscriber::WildcardFromString(const char *str) {
    return str ? static_cast<TWildcard>(CRC(str).crc) : WILDCARD_NONE;
}

MVOMacroEvent::MVOMacroEvent() {
    _Point.x = 0.0f;
    _Point.y = 0.0f;
    _Point.z = 0.0f;
    _TeamHandle._hID._iID = 0;
    _pSoldier = nullptr;
    _pOther = nullptr;
    _bThroughRadio = 0;
    _bFlush = 0;
}

ZeroList<CCore *> &CAIVOSubscriber::GetSoldiers() {
    return _Soldiers;  // inlined
}

bool CAIVOSubscriber::IsSynchronous() {
    return (_Flags & FLAG_SYNC) != 0;  // inlined
}

}  // namespace fswth
