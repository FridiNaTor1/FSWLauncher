#include "fswth/sound/CSoundSourceXACT.h"

#include "fswth/sound/CSoundVoiceXACT.h"

namespace fswth {

CSoundSourceXACT::CSoundSourceXACT(SOUNDSOURCETYPE eType) : CSoundSource(eType) {}

CSoundSourceXACT::~CSoundSourceXACT() = default;

void CSoundSourceXACT::Reset(SOUNDSOURCEPRIORITY ePriority) {
    CSoundSource::Reset(ePriority);
}

bool CSoundSourceXACT::Update(float fDelta) {
    return CSoundSource::Update(fDelta);
}

bool CSoundSourceXACT::IsIdle() {
    return !_pSoundVoice || static_cast<CSoundVoiceXACT *>(_pSoundVoice)->IsIdle();
}

}  // namespace fswth
