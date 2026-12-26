#include "fswth/script/behaviors/civilianbehaviors/CCivEmotion.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CCivilianScript.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CCivEmotion> g_CCivEmotion("[CCivEmotionDescriptor]");
[[maybe_unused]] static CRC crcHostile("Hostile");
[[maybe_unused]] static CRC crcUnfriendly("Unfriendly");
[[maybe_unused]] static CRC crcNeutral("Neutral");
[[maybe_unused]] static CRC crcFriendly("Friendly");
[[maybe_unused]] static CRC crcEnamored("Enamored");

void CCivEmotion::OnActivate(bool bActivated) {
    CCivBehavior::OnActivate(bActivated);
    CCivilianScript::TEmotionState estate = CCivilianScript::ESTATE_NEUTRAL;
    if (_cEmotion == crcHostile)
        estate = CCivilianScript::ESTATE_HOSTILE;
    else if (_cEmotion == crcUnfriendly)
        estate = CCivilianScript::ESTATE_UNFRIENDLY;
    else if (_cEmotion == crcNeutral)
        estate = CCivilianScript::ESTATE_NEUTRAL;
    else if (_cEmotion == crcFriendly)
        estate = CCivilianScript::ESTATE_FRIENDLY;
    else if (_cEmotion == crcEnamored)
        estate = CCivilianScript::ESTATE_ENAMORED;
    for (int i = 0; i < _EntityCount; i++) {
        if (CCivilianScript *pScript = GetCivilianScript(i))
            pScript->SetEmotionState(estate);
    }
}

void CCivEmotion::ParseLine(const char *sToken, char *buf) {
    CCivBehavior::ParseLine(sToken, buf);
    if (!str::CompareNoCase("Emotion", sToken))
        _cEmotion = GetCRC(buf);
}

CScriptAction *CCivEmotion::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
