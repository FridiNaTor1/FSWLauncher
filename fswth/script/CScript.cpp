#include "fswth/script/CScript.h"

#include <cfloat>
#include <cstdlib>
#include <cstring>
#include <iterator>

#include "engine/platform/fatal.h"
#include "fswth/ai/CAIManager.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/ai/actors/CAITeam.h"
#include "fswth/ai/cellmap/CAICellmap.h"
#include "fswth/ai/vo/CAIVOSubscriber.h"
#include "fswth/effects/CExplosion.h"
#include "fswth/effects/xbeffects/MovieEffect.h"
#include "fswth/gameobject/GameObjectFactory.h"
#include "fswth/hud/hud_misc/ReplayDisplay.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroID.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroTree.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CLoadSave.h"
#include "fswth/main/Messages.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/managers/CFactionManager.h"
#include "fswth/managers/CProjectileManager.h"
#include "fswth/managers/CPropManager.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/managers/SceneManager.h"
#include "fswth/objects/props/CAnimProp.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/runtime/unported.h"
#include "fswth/script/CEntityScript.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CHumanScript.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/script/triggers/CManualTrigger.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundSource.h"
#include "fswth/spawning/CAITeamHandle.h"
#include "fswth/spawning/cores/CCore.h"
#include "fswth/ui/manager/CPlayerManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

namespace {

const CAIVOSubscriber::TWildcard s_Wildcards[] = {
        CAIVOSubscriber::WILDCARD_CHARLIETEAMLEADER,
        CAIVOSubscriber::WILDCARD_BRAVOTEAMLEADER,
        CAIVOSubscriber::WILDCARD_BRAVOBUDDYTEAM1LEADER,
        CAIVOSubscriber::WILDCARD_BRAVOTEAMRIFLEMAN,
        CAIVOSubscriber::WILDCARD_ALPHATEAMLEADER,
        CAIVOSubscriber::WILDCARD_ALPHABUDDYTEAM1LEADER,
        CAIVOSubscriber::WILDCARD_ALPHATEAMGRENADIER,
        CAIVOSubscriber::WILDCARD_DELTATEAMLEADER,
        CAIVOSubscriber::WILDCARD_ALPHATEAMRIFLEMAN,
        CAIVOSubscriber::WILDCARD_ALPHATEAMAUTORIFLEMAN,
        CAIVOSubscriber::WILDCARD_BRAVOTEAMAUTORIFLEMAN,
        CAIVOSubscriber::WILDCARD_BRAVOTEAMGRENADIER,
};

// The next line of a script file: each ends with a zero byte
char *NextLine(char *line) {
    return line + std::strlen(line) + 1;
}

}  // namespace

int ScriptID::_nArray = 1;
ZeroTree<int,CRC> ScriptID::_NameIdTree;
CBehaviorFactory *CBehaviorFactory::_List = nullptr;
ZeroID ScriptID::_Array[2000];

void ScriptID::Init(CRC NameCRC, ScriptID ID) {
    // The original writes past the table here; Setup starts the numbers again for each mission.
    if (ID._n < 0 && _nArray >= static_cast<int>(std::size(_Array)))
        fsw::fatal::quit("more scripts than the table holds since ScriptID::Setup");
    _n = ID._n < 0 ? _nArray++ : ID._n;
    _Array[_n] = ZeroID::Create();
    _NameIdTree.Insert(_n, NameCRC);
}

void ScriptID::Cleanup() {
    _NameIdTree.RemoveAll();
}

CScript *CScript::CreateScript(CRC crcType, CRC crcName, CAIActor *pActor, bool bActive) {
    if (!crcType.NotEmpty())
        return nullptr;
    CScriptDescriptor kDesc{crcName, pActor, bActive};
    return CBaseFactoryT<CScript,CScriptDescriptor>::CreateObject(crcType, &kDesc);
}

CScript::CScript() {
    InitData();
}

CScript::~CScript() {
    if (_ID.IsValid())
        CAIManager::Get()._MsgGroup.Detach(_ID);
}

void CScript::InitData() {
    _IsActive = false;
    _ActivateOnStartup = false;
}

void CScript::InitInstance(const CScriptDescriptor *pDesc) {
    InitBehavior(pDesc->name, pDesc->active);
}

void CScript::InitBehavior(CRC name, bool active) {
    id = name;
    _ActivateOnStartup = active;
    _ID.Init(name, ScriptID());
    _MGetScript.Init(*this);
    OnCreate();
    CAIManager::Get()._MsgGroup.Attach(_ID, false);
    CScriptManager::Get()._Scripts.Append(this);
    AddRef();
}

ScriptID CScript::FindScript(const CAIActor *pActor) {
    ScriptID ID;
    if (pActor && pActor->_pCore && pActor->_pCore->_pScript)
        ID = pActor->_pCore->_pScript->_ID;
    CScript *pScript = FindScript(ID);
    return pScript ? pScript->_ID : ScriptID();
}

void CScript::PlaySound(CRC crcName) {
    CSoundEngine::_pInstance->InternalPlay(CSoundEngine::_pInstance->_p2DSoundSource, crcName);
}

void CScript::PlaySound3D(CRC crcName, const ZeroVector3 &kPos) {
    CSoundSource *pSource = CSoundEngine::_pInstance->GetTemp3DSource(kPos, SOUNDSOURCEPRIORITY_MEDIUM);
    if (!crcName.NotEmpty())
        return;
    if (pSource->IsIdle())
        pSource->Update(0.0f);
    CSoundEngine::_pInstance->InternalPlay(pSource, crcName);
}

CSoundController *CScript::PlaySoundControlled(CRC crcName) {
    return CSoundEngine::_pInstance->InternalPlayControlled(CSoundEngine::_pInstance->_p2DSoundSource, crcName);
}

void CScript::PlayAnimation(const char *pszName) {
    if (CAnimProp *pProp = CPropManager::Get().FindAnimProp(CRC(pszName)))
        pProp->Activate(true);
}

void CScript::HideAnimation(const char *pszName) {
    if (CAnimProp *pProp = CPropManager::Get().FindAnimProp(CRC(pszName))) {
        pProp->Activate(false);
        pProp->SetHidden(true);
    }
}

void CScript::HideObject(const char *pszName) {
    if (ZeroObject *pObject = CSceneManager::Get().FindByCRC(CRC(pszName), nullptr))
        pObject->SetHidden(true);
}

int CScript::GetRandomInteger(int Min, int Max) {
    return static_cast<int>(CRandomManager::Get()._missionRand.GetRand() % static_cast<unsigned int>(Max - Min + 1)) + Min;
}

float CScript::GetRandomFloat(float Min, float Max) {
    return (Max - Min) * CRandomManager::Get()._missionRand.GetRandFloat() + Min;
}

void CScript::SetInitialPosition(ZeroVector3) {

}

void CScript::SetInitialOrientation(ZeroVector3) {

}

void CScript::SetInitialPosition(ScriptID Who, ZeroVector3 pos) {
    if (CScript *pScript = FindScript(Who))
        pScript->SetInitialPosition(pos);
}

void CScript::SetInitialOrientation(ScriptID Who, ZeroVector3 dir) {
    if (CScript *pScript = FindScript(Who))
        pScript->SetInitialOrientation(dir);
}

ZeroVector3 CScript::GetPosition(ScriptID Who) {
    // The original returns an uninitialised vector when there is no such script.
    CScript *pScript = FindScript(Who);
    return pScript ? pScript->GetPosition() : ZeroVector3();
}

void CScript::EndGame() {
    CCinematicManager::Get()._BorderDelta = -1.0f;
    if (XBMovieEffect::Get()._IsEnabled)
        XBMovieEffect::Get().Stop(1.0f);
    ZeroVideo::s_pVideo->_EnableGfx[0] = false;
    CReplayManager &replay = CReplayManager::Get();
    if (replay._pPlaybackData) {
        if (CReplayManager::Get().CanEnterLevel()) {
            if (!CCampaignManager::Get().IsVSMultiplayer())
                CPlayerManager::Get().ReassignCoopSlots();
        } else {
            CReplayDisplay &display = CReplayDisplay::Get();
            display._bWantQuitToShell = true;
            display._bHideDisplay = true;
            display._bUserQuit = false;
        }
    }
    replay._bStopOnFrame = true;
    if (CReplayManager::Get()._pRecordData)
        CReplayManager::Get()._bSaveOnFrame = true;
}

void CScript::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    if (!pStream)
        return;
    if (pass == LSP_SAVE)
        pStream->WriteBit(_IsActive);
    else if (pass == LSP_LOAD)
        _ActivateOnStartup = _IsActive = pStream->ReadBit();
}

void CScript::TeamTeleport(const ZeroVector3 &pos, const ZeroVector3 &dir) {
    const CFaction *pFaction = CFactionManager::Get().GetFaction(CPlayerManager::Get().GetLocalPlayer()->_cFactionName);
    if (!pFaction)
        pFaction = CFactionManager::Get().GetFaction(CRC("FirstFaction"));
    CRC groups[3];
    if (pFaction) {
        groups[0] = pFaction->_alphaGroup;
        groups[1] = pFaction->_bravoGroup;
        groups[2] = pFaction->_charlieGroup;
    }
    EntityID kIDs[12];
    int nCount = 0;
    for (CRC group : groups)
        for (CAISoldier::TRole role : {CAISoldier::ROLE_TEAMLEADER, CAISoldier::ROLE_GRENADIER,
                     CAISoldier::ROLE_RIFLEMAN, CAISoldier::ROLE_AUTORIFLEMAN}) {
            CAITeam *pTeam = group.NotEmpty() ? CAIManager::Get().GetTeamByCRC(group, false) : nullptr;
            kIDs[nCount++] =
                    CEntityScript::FindEntityIDByActor(pTeam ? pTeam->FindSoldierByRole(role, true) : nullptr);
        }
    for (EntityID ID : kIDs) {
        if (!ID.IsValid())
            continue;
        if (CEntityScript *pScript = CEntityScript::FindEntityScriptByID(ID))
            pScript->SetInitialPosition(pos);
        if (CEntityScript *pScript = CEntityScript::FindEntityScriptByID(ID))
            pScript->SetInitialOrientation(dir);
    }
}

void CScript::TeamMove(CRC crcTeam, ZeroVector3 kTarget, bool bBound) {
    CAITeam *pTeam = CAIManager::Get().GetTeamByCRC(crcTeam, false);
    TeamMove(CAIManager::Get()._teamHandleManager.FindAITeamHandle(pTeam), kTarget, bBound);
}

void CScript::TeamMove(CAITeamHandle kTeamHandle, ZeroVector3 kTarget, bool bBound) {
    CAIManager::ActionData kData;
    kData.Target = kTarget;
    kData.kBuddyTeam = -1;
    CAIManager::Get().SetupAction(kTeamHandle, &kData);
}

void CScript::CreateExplosion(const ZeroVector3 &kPos, float fRadius) {
    CExplosion::CreateExplosion(kPos, CExplosion::TYPE_M67GRENADE, CExplosion::FLAG_ALL, nullptr, ZeroVector3(), CRC(),
            CRC());
}

void CScript::CreateSmoke(const ZeroVector3 &kPos) {
    CProjectileManager::Get().CreateSmoke(kPos);
}

void CScript::OnRender(ZeroCamera *pCamera) {}

bool CScript::GetClosestSoldier(ZeroVector3 kPosition, EntityID &kOutID, ZeroVector3 &kOutPos) {
    float fBestDistance2 = FLT_MAX;
    ZeroList<CCore *> list;
    CAIManager::Get().GetUSSoldierList(list, true, true);
    CAISoldier *pBest = nullptr;
    for (auto *pNode = list.GetFirst(); pNode; pNode = pNode->next) {
        CAISoldier *pSoldier = pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pSoldier->_pSoldier->_DmgState == DMG_DEAD)
            continue;
        const float x = kPosition.x - pSoldier->_pSoldier->_CurPos.x;
        const float y = kPosition.y - pSoldier->_pSoldier->_CurPos.y;
        const float z = kPosition.z - pSoldier->_pSoldier->_CurPos.z;
        const float fDistance2 = x * x + y * y + z * z;
        if (fDistance2 <= fBestDistance2) {
            fBestDistance2 = fDistance2;
            pBest = pSoldier;
        }
    }
    if (!pBest)
        return false;
    kOutID = CHumanScript::FindEntityIDByCRC(pBest->_pSoldier->id);
    kOutPos = pBest->_pSoldier->_CurPos;
    return true;
}

bool CScript::IsWithinRadius(EntityID Who, ZeroVector3 Where, float Radius) {
    auto *pScript = static_cast<CHumanScript *>(CEntityScript::FindEntityScriptByID(Who));
    return pScript && pScript->IsWithinRadius(Where, Radius);
}

bool CScript::IsSquadWithinRadius(ZeroVector3 kTarget, float fRadius, bool bAll) {
    const float fRadius2 = fRadius * fRadius;
    ZeroList<CCore *> list;
    CAIManager::Get().GetUSSoldierList(list, true, true);
    for (auto *pNode = list.GetFirst(); pNode; pNode = pNode->next) {
        CAISoldier *pSoldier = pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pSoldier->_pSoldier->_DmgState == DMG_DEAD)
            continue;
        const ZeroVector3 posSoldier = pSoldier->_pSoldier->_CurPos;
        const float x = kTarget.x - posSoldier.x;
        const float y = kTarget.y - posSoldier.y;
        const float z = kTarget.z - posSoldier.z;
        const float fDistance2 = x * x + y * y + z * z;
        if (fRadius2 < fDistance2 && bAll)
            return false;
        if (fDistance2 < fRadius2)
            return true;
    }
    return false;
}

bool CScript::IsWildcard(CRC cWildcard) {
    for (int c : s_Wildcards)
        if (cWildcard == CRC(c))
            return true;
    return false;
}

CCore *CScript::FindWildcard(CRC cWildcard) {
    if (!IsWildcard(cWildcard))
        return nullptr;
    MVOMacroEvent macro;
    CGroup *pGroup = CGroupManager::Get().GetGroup(CFactionManager::Get().GetUSAlpha());
    macro._TeamHandle = CAIManager::Get()._teamHandleManager.FindAITeamHandle(pGroup ? pGroup->GetTeam() : nullptr);
    ZeroList<CCore *> soldiers;
    CAIVOSubscriber::BuildWildcardSoldierList(macro, static_cast<CAIVOSubscriber::TWildcard>(cWildcard.crc), soldiers,
            true);
    CCore *pCore = soldiers.GetCount() ? soldiers.GetFirst()->info : nullptr;
    soldiers.RemoveAll();
    return pCore;
}

bool CScript::FindClosestUS(ZeroVector3 kPosition, EntityID &OutID, float &OutDistance) {
    float minDist = FLT_MAX;
    ZeroList<CCore *> list;
    CAIManager::Get().GetUSSoldierList(list, true, true);
    CAISoldier *pBest = nullptr;
    for (auto *pNode = list.GetFirst(); pNode; pNode = pNode->next) {
        CAISoldier *pSoldier = pNode->info->_pActor ? pNode->info->_pActor->GetSoldierPtr() : nullptr;
        if (!pSoldier || pSoldier->IsDead())
            continue;
        const ZeroVector3 soldierPos = pSoldier->_pSoldier->_CurPos;
        const float x = soldierPos.x - kPosition.x;
        const float y = soldierPos.y - kPosition.y;
        const float z = soldierPos.z - kPosition.z;
        const float fDistance2 = x * x + y * y + z * z;
        if (!pBest || fDistance2 < minDist) {
            pBest = pSoldier;
            minDist = fDistance2;
        }
    }
    if (!pBest)
        return false;
    OutID = CEntityScript::FindEntityIDByActor(pBest);
    OutDistance = Zero_sqrt(minDist);
    return true;
}

void CScript::Reset() {
    SetActive(false);
    SetActive(true);
}

bool CScript::GetRandomPosition(const ZeroVector3 &kCenter, float fMinRadius, float fMaxRadius,
        ZeroVector3 &kOutPos) {
    for (int iAttempt = 0; iAttempt < 10; iAttempt++) {
        const float fAngle = CRandomManager::Get()._missionRand.GetRandFloat() * 6.2831855f;
        const float fRadius = CRandomManager::Get()._missionRand.GetRandFloat() * (fMaxRadius - fMinRadius) + fMinRadius;
        const ZeroVector3 kNewPos(Zero_sin(fAngle) * fRadius + kCenter.x, kCenter.y,
                Zero_cos(fAngle) * fRadius + kCenter.z);
        CAICell *pCell = CAICellmap::Get().GetCell(kNewPos, nullptr, 2.0f);
        if (!pCell)
            continue;
        ZeroList<ZeroVector3> kConstraints;
        if (CAICellmap::Get().FreeCircleFromClosedEdges(kNewPos, 0.5f, kOutPos, pCell, &kConstraints, true, nullptr,
                    false))
            return true;
    }
    return false;
}

ZeroObject *CScript::GetSoldierNode(EntityID id) {
    return static_cast<CAISoldier *>(CEntityScript::FindEntityScriptByID(id)->_pActor)->_pSoldier;
}

char *CScript::GetString(char *&buf) {
    SkipBlanks(buf);
    char *str = buf;
    if (*str == '"') {
        str++;
        char *pEnd = std::strchr(str, '"');
        if (pEnd) {
            *pEnd = 0;
            buf = pEnd + 1;
        } else {
            buf += std::strlen(buf);
        }
    } else {
        // Bytes over 127 end a word as well: char is signed in the original.
        while (static_cast<signed char>(*buf) > ' ')
            buf++;
        if (*buf)
            *buf++ = 0;
    }
    SkipBlanks(buf);
    return str;
}

int CScript::GetInt(char *&buf) {
    return static_cast<int>(std::strtol(GetString(buf), nullptr, 10));
}

float CScript::GetFloat(char *&buf) {
    return static_cast<float>(std::atof(GetString(buf)));
}

CRC CScript::GetCRC(char *&buf) {
    return CRC(GetString(buf));
}

void CScript::SkipBlanks(char *&buf) {
    while (*buf == ' ' || *buf == '\t')
        buf++;
}

void CScript::ParseTriggerItem(char *&buf, ZeroList<CRC> &triggerList, ZeroList<char> &boolList) {
    triggerList.Append(GetCRC(buf));
    boolList.Append(static_cast<char>(GetInt(buf)));
}

void CScript::ParseListItem(char *&buf, ZeroList<CRC> &triggerList) {
    triggerList.Append(GetCRC(buf));
}

void CScript::ParseString(char *buf) {
    const char *token = GetString(buf);
    GetString(buf);
    ParseLine(token, buf);
}

CTrigger CScript::SetupTriggerFromParsed(const ZeroList<CRC> &triggerList, const ZeroList<char> &boolList,
        bool *bHasTriggers) {
    // The flags of an item: 1 = not, 2 = and, 4 = or with what is before it
    auto *pTrigger = triggerList.GetFirst();
    auto *pFlags = boolList.GetFirst();
    if (bHasTriggers)
        *bHasTriggers = pTrigger && pFlags;
    if (!pTrigger || !pFlags)
        return CManualTrigger::CreateTrigger(true, true, CRC());
    CTrigger tChangeTrigger = CScriptManager::Get().CreateTrigger(pTrigger->info);
    CCondition currentCondition(tChangeTrigger);
    if (pFlags->info & 1)
        currentCondition = !currentCondition;
    pTrigger = pTrigger->next;
    pFlags = pFlags->next;
    while (pTrigger) {
        CTrigger kTrigger = CScriptManager::Get().CreateTrigger(pTrigger->info);
        CCondition nextCondition(kTrigger);
        if (pFlags->info & 1)
            nextCondition = !nextCondition;
        if (pFlags->info & 2)
            currentCondition = currentCondition && nextCondition;
        else if (pFlags->info & 4)
            currentCondition = currentCondition || nextCondition;
        pTrigger = pTrigger->next;
        pFlags = pFlags->next;
    }
    return CTrigger(currentCondition.GetExpression());
}

CBehaviorFactory::CBehaviorFactory(const char *name) : _FactoryID(name), _Next(_List) {
    _List = this;
}

CScript *CBehaviorFactory::CreateScript(char *buf, int len) {
    // "[Descriptor]", the name (third word), active or not (third word), then a line per value until "/end"
    char *line = buf;
    const CRC type(line);
    line = NextLine(line);
    char *buf2 = line;
    line = NextLine(line);
    CScript::GetString(buf2);
    CScript::GetString(buf2);
    const CRC name = CScript::GetCRC(buf2);
    buf2 = line;
    line = NextLine(line);
    CScript::GetString(buf2);
    CScript::GetString(buf2);
    const bool active = CScript::GetInt(buf2) != 0;
    CBehaviorFactory *pFactory = _List;
    while (pFactory && pFactory->_FactoryID != type)
        pFactory = pFactory->_Next;
    if (!pFactory)
        return nullptr;
    CScript *script = pFactory->CreateObject(name, active);
    while (line - buf < len && str::CompareNoCase(line, "/end") != 0) {
        // The words are cut in place, so the next line has to be found first.
        char *next = NextLine(line);
        buf2 = line;
        const char *token = CScript::GetString(buf2);
        CScript::GetString(buf2);
        script->ParseLine(token, buf2);
        line = next;
    }
    if (active)
        script->PostParse();
    return script;
}

CLoadSave::TSaveLoadError CScript::IsReadyToSave() {
    return eSuccess;
}

ScriptID CScript::GetID() {
    return _ID;  // inlined
}

ScriptID CScript::GetMe() {
    return _ID;  // inlined
}

unsigned int CScript::GetTime() {
    UNPORTED_RETURN("CScript::GetTime", unsigned int);  // inlined
}

bool CScript::IsNPCScript() {
    return false;
}

bool CScript::IsActive(ScriptID ID) {
    CScript *pScript = FindScript(ID);
    return pScript && pScript->IsActive();  // inlined
}

void CScript::SetActive(ScriptID ID, bool bActive) {
    if (CScript *pScript = FindScript(ID))
        pScript->SetActive(bActive);  // inlined
}

bool CScript::WantActivation() {
    return _ActivateOnStartup;  // inlined
}

ScriptID CScript::FindScript(const char *pszName) {
    auto *pID = ScriptID::_NameIdTree.Find(CRC(pszName));
    ScriptID ID;
    if (pID)
        ID._n = pID->info;
    return ID;  // inlined
}

CBehavior *CScript::GetBehavior() {
    return nullptr;
}

CNPCBehavior *CScript::GetNPCBehavior() {
    return nullptr;
}

CBehaviorVehicle *CScript::GetVehicleBehavior() {
    return nullptr;
}

void CScript::OnCreate() {}

void CScript::OnActivate(bool Activated) {}

ZeroMsgHandlerResult CScript::HandleMsg(MGetScript &Msg, const ZeroMsgInfo &) {
    Msg.pObject = this;
    return PROCESSED_MSGRES;  // inlined
}

void CScript::PostParse() {}

void CScript::ParseLine(const char *token, char *buf) {}

ScriptID::ScriptID() : _n(-1) {

}

ScriptID::operator ZeroID() const {
    return GetZeroID();  // inlined
}

ScriptID::operator bool() const {
    return IsValid();
}

bool ScriptID::IsValid() const {
    return _n >= 0 && GetZeroID() != ZeroID();
}

bool ScriptID::operator==(const ScriptID &o) const {
    return _n == o._n;  // inlined
}

void ScriptID::Setup() {
    _nArray = 1;  // inlined
}

ZeroID ScriptID::GetZeroID() const {
    return _Array[_n < 0 ? 0 : _n];
}

const char *CScript::GetDebugName() const {
    return "CScript";
}

ZeroVector3 CScript::GetPosition() {
    // Uninitialised in the original
    return ZeroVector3();
}

void CScript::OnPreActivate(bool Activated) {
    if (Activated)
        OnActivate(true);
}

CScript *CScript::FindScript(ScriptID ID) {
    MGetScript m;
    DispatchMsg(m, ID, ID);
    return m.pObject;
}

bool CScript::IsActive() {
    return _IsActive;
}

void CScript::SetActive(bool Activate) {
    if (_IsActive != Activate) {
        _IsActive = Activate;
        OnPreActivate(Activate);
    }
}

}  // namespace fswth
