#include "fswth/effects/CBulletStreak.h"

#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroLine.h"

namespace fswth {

CBulletStreak::CBulletStreak(ZeroVector3 start, ZeroVector3 end)
    : _start(start), _end(end), _renderStart(start), _renderEnd(start), _life(0.14f), _currentLife(0.14f),
      _alphaStart(150), _alphaEnd(50) {}

// A line whose head flies to the target while its tail does three fifths of the way
void CBulletStreak::Render(ZeroCamera *pCam) {
    const ZeroVector3 way = _end - _start;
    const float done = 1.0f - _currentLife / _life;
    _renderEnd = _start + way * done;
    _renderStart = _start + way * 0.6f * done;
    const unsigned char headAlpha = static_cast<unsigned char>(static_cast<int>(static_cast<float>(_alphaEnd) * done));
    const float left = (_renderEnd - _end).GetLength() / way.GetLength();
    if (left < 0.1f) {
        _alphaStart = static_cast<unsigned char>(static_cast<int>(static_cast<float>(_alphaStart) * 10.0f * left));
        _alphaEnd = static_cast<unsigned char>(static_cast<int>(10.0f * left * static_cast<float>(_alphaEnd)));
    }
    WorldCLine(pCam, ZeroColor(255, 255, 0, _alphaStart), ZeroColor(255, 255, 255, headAlpha), _renderStart,
            _renderEnd);
}

bool CBulletStreak::Update(float t) {
    _currentLife -= t;
    return _currentLife > 0.0f;
}

CBulletStreak::~CBulletStreak() {}

}  // namespace fswth
