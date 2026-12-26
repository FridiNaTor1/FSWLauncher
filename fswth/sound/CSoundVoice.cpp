#include "fswth/sound/CSoundVoice.h"

namespace fswth {

CSoundVoice::CSoundVoice(SOUNDSOURCETYPE eType) : _eMode(MODE3D_NORMAL), _eType(eType) {}

CSoundVoice::~CSoundVoice() = default;

SOUNDSOURCETYPE CSoundVoice::GetType() const {
    return _eType;
}

void CSoundVoice::DebugRender(ZeroCamera *pCamera, CUIFont *pFont) {}

}  // namespace fswth
