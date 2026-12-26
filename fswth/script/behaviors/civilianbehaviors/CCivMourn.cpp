#include "fswth/script/behaviors/civilianbehaviors/CCivMourn.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CLocators.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/triggers/CDownTrigger.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCivMourn> g_CCivMourn("[CCivMournDescriptor]");
[[maybe_unused]] static CRC crcOnStart = RegisterScriptAction<CCivMourn>(&CCivMourn::OnStart,
        CRC("CCivMourn::OnStart"));
[[maybe_unused]] static CRC crcHostile("Hostile");
[[maybe_unused]] static CRC crcUnfriendly("Unfriendly");
[[maybe_unused]] static CRC crcNeutral("Neutral");
[[maybe_unused]] static CRC crcFriendly("Friendly");
[[maybe_unused]] static CRC crcEnamored("Enamored");
[[maybe_unused]] static CRC s_cNone("<None>");

void CCivMourn::ParseLine(const char *sToken, char *buf) {
    CCivBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Location", sToken))
        _crcLocation = GetCRC(buf);
    else if (!str::CompareNoCase("Target", sToken))
        _crcTarget = GetCRC(buf);
    else if (!str::CompareNoCase("fEndTime", sToken))
        _fEndTime = GetFloat(buf);
    else if (!str::CompareNoCase("ChangeEmotion", sToken))
        _bChangeEmotion = GetInt(buf) != 0;
    else if (!str::CompareNoCase("Emotion", sToken))
        _cEmotion = GetCRC(buf);
}

static CCivilianScript::TEmotionState GetEmotion(CRC cEmotion) {
    if (cEmotion == crcHostile)
        return CCivilianScript::ESTATE_HOSTILE;
    if (cEmotion == crcUnfriendly)
        return CCivilianScript::ESTATE_UNFRIENDLY;
    if (cEmotion == crcFriendly)
        return CCivilianScript::ESTATE_FRIENDLY;
    if (cEmotion == crcEnamored)
        return CCivilianScript::ESTATE_ENAMORED;
    return CCivilianScript::ESTATE_NEUTRAL;
}

void CCivMourn::OnActivate(bool bActivated) {
    CCivBehavior::OnActivate(bActivated);
    if (_crcTarget == s_cNone)
        OnStart();
    else
        CreateScriptAction(this, crcOnStart, CDownTrigger::CreateTrigger(_crcTarget), 0.0f);
}

bool CCivMourn::OnStart() {
    Start();
    CLocator *pLocator = CScriptManager::Get().GetLocator(_crcLocation);
    const CCivilianScript::TEmotionState estate = GetEmotion(_cEmotion);
    if (!pLocator)
        return false;
    const ZeroVector3 vLocPos = pLocator->_position;
    for (int i = 0; i < _EntityCount; i++) {
        CCivilianScript *pScript = GetCivilianScript(i);
        if (!pScript || !pScript->IsActive() || pScript->_StateData.u._pCivBehavior != this)
            continue;
        if (_bChangeEmotion)
            pScript->SetEmotionState(estate);
        pScript->SetCivBehavior(nullptr);
        pScript->SetSorrow(vLocPos, _fEndTime);
    }
    return false;
}

CScriptAction *CCivMourn::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
