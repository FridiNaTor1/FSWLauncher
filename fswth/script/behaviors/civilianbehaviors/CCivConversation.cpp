#include "fswth/script/behaviors/civilianbehaviors/CCivConversation.h"

#include "fswth/ai/actions/CAISoldierFireAction.h"
#include "fswth/ai/actions/CAISoldierWallHugAction.h"
#include "fswth/ai/CAIActor.h"
#include "fswth/ai/actors/CAISoldier.h"
#include "fswth/cinematics/eventcinematics/CEventAnimSet.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"
#include "fswth/libraries/zero/ZeroTypes.h"
#include "fswth/managers/CRandomManager.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CGroupMemberScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CIdleTrigger.h"
#include "fswth/script/triggers/CTimerTrigger.h"
#include "fswth/spawning/cores/CCivilianCore.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

static AnimationSet *GetAnims(CHuman *pHuman, const CEventAnimSetPtr &animSet) {
    CEventAnimSet *pCinematic = animSet.Get();
    if (!pCinematic)
        return nullptr;
    return pHuman->GetSoldier() ? pCinematic->GetCustomSoldierAnimSet() : pCinematic->GetCustomCivAnimSet();
}

static CHuman *GetHuman(CHumanScript *pScript) {
    return static_cast<CAISoldier *>(pScript->_pActor)->_pSoldier;
}

char *s_sSpeechs[7] = {const_cast<char *>("civ_HCon_gen1"), const_cast<char *>("civ_HCon_nervous1"),
        const_cast<char *>("civ_HCon_strong1"), const_cast<char *>("civ_HCon_generalAgreement1"),
        const_cast<char *>("civ_HCon_Disagreement1"), const_cast<char *>("civ_HCon_strongDisagreement1"),
        const_cast<char *>("civ_HCon_distain1")};
char *s_sResponses[4] = {const_cast<char *>("civ_HCon_generalAgreement1"),
        const_cast<char *>("civ_HCon_Disagreement1"), const_cast<char *>("civ_HCon_strongDisagreement1"),
        const_cast<char *>("civ_HCon_distain1")};
[[maybe_unused]] static CBehaviorFactoryT<CCivConversation> g_CCivConversation("[CCivConversationDescriptor]");
[[maybe_unused]] static CRC crcOnSpeak = RegisterScriptAction<CCivConversation>(&CCivConversation::OnSpeak,
        CRC("CCivConversation::OnSpeak"));
[[maybe_unused]] static CRC crcOnRespond = RegisterScriptAction<CCivConversation>(&CCivConversation::OnRespond,
        CRC("CCivConversation::OnRespond"));

CCivConversation::CCivConversation() {
    _pPoint = nullptr;
    _State = 0;
    _Talker = 0;
}

bool CCivConversation::Setup() {
    CCivBehavior::Setup();
    _pPoint = CScriptManager::Get().GetLocator(_cPointName);
    return _pPoint != nullptr;
}

void CCivConversation::OnActivate(bool bActivated) {
    CCivBehavior::OnActivate(bActivated);
    Start();
    _EventAnimSet = CEventAnimSet::Create(CRC("EVENT_Conversation1"));
    _State = 1;
}

void CCivConversation::MoveToConversation(int i) {
    const float fAngle = PI2 / static_cast<float>(_EntityCount);
    const float fRadius = static_cast<float>(_EntityCount) / PI2 * 1.8f;
    CHumanScript *pScript = GetHumanScript(i);
    if (pScript && pScript->IsActive()) {
        CGroupMemberScript *pMember = pScript->GetGroupMemberScript();
        if (!pMember || !pMember->IsSpawning()) {
            const float a = static_cast<float>(i) * fAngle;
            const ZeroVector3 dir(-Zero_cos(a), 0.0f, -Zero_sin(a));
            const ZeroVector3 &point = _pPoint->_position;
            pScript->MoveAndPath(ZeroVector3(point.x - dir.x * fRadius, point.y, point.z - dir.z * fRadius), dir, -1.0f,
                    MOVE_WLK, IDLE_STD, false);
        }
    }
    CreateScriptAction(this, crcOnSpeak, CTimerTrigger::CreateTrigger(0.5f, false, true, false), 0.0f);
}

bool CCivConversation::OnSpeak() {
    for (int i = 0; i < _EntityCount; i++) {
        CHumanScript *pScript = GetHumanScript(i);
        if (!pScript || !pScript->IsActive())
            continue;
        CGroupMemberScript *pMember = pScript->GetGroupMemberScript();
        if (pMember && pMember->IsSpawning())
            continue;
        if (!pScript->_pActor || pScript->_pActor->IsBusy())
            continue;
        if (CCivilianScript *pCivilian = pScript->GetCivilianScript()) {
            const CCivilianScript::TState state = pCivilian->_StateData._State;
            if ((state != CCivilianScript::STATE_NONE && state != CCivilianScript::STATE_BEHAVIOR &&
                        state != CCivilianScript::STATE_IDLE_BEHAVIOR) ||
                    pCivilian->_StateData.u._pCivBehavior != this)
                continue;
        }
        CHuman *pHuman = GetHuman(pScript);
        const CHuman::CAnim *pAnim = pHuman->_pAnim;
        if (!pAnim)
            continue;
        if (pAnim->_Mode == CHuman::MODE_CUSTOM_IDLE || pAnim->_Mode == CHuman::MODE_CIN_IDLE) {
            AnimationSet *pAnims = GetAnims(pHuman, _EventAnimSet);
            const char *sSpeech = s_sSpeechs[CRandomManager::Get()._missionRand.GetRand(7)];
            pHuman->QueueCinAnimation(CRC(sSpeech), pAnims, nullptr, 1.0f, false);
            break;
        }
        if (pAnim->_Mode == CHuman::MODE_IDLE)
            pHuman->QueueCinAnimation(CRC("civ_HCon_idle"), GetAnims(pHuman, _EventAnimSet), nullptr, 1.0f, false);
    }
    // Nothing ever asks for an answer: OnRespond is never scheduled.
    KillScriptAction(this, crcOnSpeak, true);
    CreateScriptAction(this, crcOnSpeak, CTimerTrigger::CreateTrigger(0.8f, false, true, false), 0.0f);
    return false;
}

bool CCivConversation::OnRespond() {
    float fTime = 0.0f;
    for (int i = 0; i < _EntityCount; i++) {
        if (i == _Talker)
            continue;
        CHumanScript *pScript = GetHumanScript(i);
        const unsigned response = CRandomManager::Get()._missionRand.GetRand(4);
        if (!pScript)
            continue;
        CHuman *pHuman = GetHuman(pScript);
        float AnimTimeLeft = 0.0f;
        pHuman->QueueCinAnimation(CRC(s_sResponses[response]), GetAnims(pHuman, _EventAnimSet), &AnimTimeLeft, 1.0f,
                false);
        fTime = AnimTimeLeft + fTime;
    }
    fTime = fTime / static_cast<float>(_EntityCount - 1);
    _Talker = static_cast<unsigned char>(CRandomManager::Get()._missionRand.GetRand(_EntityCount));
    CTrigger tIdle = CIdleTrigger::CreateTrigger(GetEntity(_Talker), true);
    CTrigger tTimer = CTimerTrigger::CreateTrigger(fTime, false, true, false);
    CreateScriptAction(this, crcOnSpeak, tTimer && tIdle, 0.0f);
    return false;
}

void CCivConversation::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    switch (pass) {
    case LSP_LINK_SAVE:
        CEventAnimSet::Save(pStream, _EventAnimSet);
        break;
    case LSP_LINK_LOAD:
        CEventAnimSet::Load(pStream, _EventAnimSet);
        break;
    case LSP_SAVE:
        pStream->WriteI8(_State);
        pStream->WriteI8(_Talker);
        break;
    case LSP_LOAD:
        _State = pStream->ReadI8();
        _Talker = pStream->ReadI8();
        break;
    default:
        break;
    }
}

void CCivConversation::ParseLine(const char *sToken, char *buf) {
    CCivBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Location", sToken))
        _cPointName = GetCRC(buf);
}

void CCivConversation::AttachCivilian(CCore *pCore) {
    const int i = GetIndex(pCore->_cCoreName);
    if (i >= 0)
        MoveToConversation(i);
}

void CCivConversation::DetachCivilian(CCore *pCore) {
    KillAllScriptActions(this);
    CHumanScript *pScript = pCore->GetHumanScript();
    if (!pScript)
        return;
    CHuman *pHuman = GetHuman(pScript);
    pHuman->QueueCinAnimation(CRC("IDLE_STD"), GetAnims(pHuman, _EventAnimSet), nullptr, 1.0f, false);
}

CScriptAction *CCivConversation::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
