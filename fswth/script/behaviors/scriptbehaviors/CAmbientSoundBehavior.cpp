#include "fswth/script/behaviors/scriptbehaviors/CAmbientSoundBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/sound/CAmbientSound.h"

namespace fswth {

[[maybe_unused]] static CBehaviorFactoryT<CAmbientSoundBehavior> g_CAmbientSoundBehavior("[CAmbientSoundDescriptor]");

CAmbientSoundBehavior::CAmbientSoundBehavior() {
    _bDeactivate = true;
}

CAmbientSoundBehavior::~CAmbientSoundBehavior() {}

void CAmbientSoundBehavior::Pause(bool bPause) {
    if (CAmbientSound *pSound = CAmbientSound::FindSound(_crcSound))
        pSound->Pause(bPause);
}

void CAmbientSoundBehavior::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    Pause(!Activated);
    if (Activated)
        Finished();
}

void CAmbientSoundBehavior::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CBehavior::LoadSave(pStream, pass);
    if (pass == LSP_LOAD)
        Pause(!_bActivated);
}

void CAmbientSoundBehavior::ParseLine(const char *token, char *buf) {
    CBehavior::ParseLine(token, buf);
    if (!str::CompareNoCase(token, "Sound")) {
        _crcSound = GetCRC(buf);
        Pause(true);
    }
}

CScriptAction *CAmbientSoundBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

const char *CAmbientSoundBehavior::GetDebugName() const {
    return "CAmbientSoundBehavior";
}

}  // namespace fswth
