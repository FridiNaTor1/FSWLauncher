#include "fswth/hud/hud_util/UIMeshTrails.h"

#include <algorithm>

#include "fswth/hud/hud_util/UIMesh.h"

namespace fswth {

[[maybe_unused]] static const float MIN_ALPHA = 0.003921569f;

void CUIMeshTrails::RecordTrail(const ZeroMatrix &Mat, float Alpha) {
    // One for each picture of the original, however many are drawn
    if (_SinceRecord < 0.0325f)
        return;
    _SinceRecord = 0.0f;
    if (TrailLimit <= 0)
        return;
    if (TrailCount < TrailLimit)
        TrailCount++;
    for (int i = std::min(TrailCount, TrailLimit - 1); i > 0; i--)
        _Trails[i] = _Trails[i - 1];
    _Trails[0]._Mat = Mat;
    _Trails[0]._Alpha = std::clamp(Alpha, 0.0f, 1.0f);
}

void CUIMeshTrails::Update(float dt) {
    _SinceRecord += dt;
    for (int i = TrailCount - 1; i >= 0; i--) {
        _Trails[i]._Alpha *= std::clamp(1.0f - DecayFactor * dt, 0.0f, 1.0f);
        if (i == TrailCount - 1 && _Trails[i]._Alpha < MIN_ALPHA)
            TrailCount = i;
    }
}

void CUIMeshTrails::Submit(ZeroCamera *pCam, CUIMesh &RenderMesh) {
    const ZeroMatrix mat = RenderMesh._Mat;
    const float alpha = RenderMesh._Alpha;
    for (int i = TrailCount - 1; i >= 0; i--)
        if (_Trails[i]._Alpha >= MIN_ALPHA) {
            RenderMesh._Mat = _Trails[i]._Mat;
            RenderMesh._Alpha = std::clamp(_Trails[i]._Alpha, 0.0f, 1.0f);
            RenderMesh.Submit(pCam);
        }
    RenderMesh._Mat = mat;
    RenderMesh._Alpha = std::clamp(alpha, 0.0f, 1.0f);
}

CUIMeshTrails::CUIMeshTrails() : DecayFactor(6.0f), TrailCount(0), TrailLimit(MAX_TRAILS), _SinceRecord(1.0f) {}

void CUIMeshTrails::RecordTrail(const CUIMesh &mesh) {
    RecordTrail(mesh._Mat, mesh._Alpha);
}

void CUIMeshTrails::ClearTrails() {
    _SinceRecord = 1.0f;
    TrailCount = 0;
}

void CUIMeshTrails::SetDecayFactor(float value) {
    DecayFactor = value;  // inlined
}

float CUIMeshTrails::GetDecayFactor() {
    return DecayFactor;  // inlined
}

void CUIMeshTrails::SetTrailLimit(int value) {
    TrailLimit = value;  // inlined
}

int CUIMeshTrails::GetTrailLimit() {
    return TrailLimit;  // inlined
}

CUIMeshTrails::CTrailItem::~CTrailItem() {}

CUIMeshTrails::~CUIMeshTrails() {}

CUIMeshTrails::CTrailItem::CTrailItem() : _Mat(GetIdentityMatrix()), _Alpha(1.0f) {}

}  // namespace fswth
