// Where the corners of a skin lie that hang on each of its bones. Wherever the bones go, no corner leaves the hull of the balls that
// its bones take with them: whether a man is in the picture can be said without turning a single corner (Sides)
#include <algorithm>
#include <cmath>

#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"
#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

void XBRenderCookie::MeasureBones(const ZeroRenderDescriptor &Owner) {
    _BoneBalls.clear();
    if (_nStreams != 1 || _pVB[0]->IsDynamic() || _pVB[0]->GetSize() < _Stride[0] * Owner.vertexCount)
        return;
    ZeroVertexRecord rec;
    int textures = 0, vectors = 0;
    SetupRecord(rec, static_cast<unsigned char *>(const_cast<void *>(_pVB[0]->GetData())), _ZeroFmt[0], static_cast<int>(_Stride[0]),
            static_cast<int>(Owner._Codec), textures, vectors, _UVMap[0]);
    if (!rec.position.pBytes || !rec.weights.pBytes || !rec.triWeights.pBytes)
        return;
    // Calls with each corner and each bone that has a part in it. A shadow volume's corners have the two others of their triangle
    // with them, which are corners themselves
    const auto forEach = [&](auto &&take) {
        for (int n = 0; n < static_cast<int>(Owner.vertexCount); n++) {
            const ZeroVector3 place = rec.GetPosition(n);
            const unsigned char *weights = rec.weights.pBytes + rec.weights.Stride * static_cast<uint32_t>(n);
            const unsigned char *bones = rec.triWeights.pBytes + rec.triWeights.Stride * static_cast<uint32_t>(n);
            const int weight[3] = {weights[0], weights[1], 255 - weights[0] - weights[1]};
            for (int i = 0; i < 3; i++)
                if (weight[i])
                    take(bones[i], place);
        }
    };
    struct Box {
        ZeroVector3 low{INFINITY, INFINITY, INFINITY}, high{-INFINITY, -INFINITY, -INFINITY};
    };
    std::vector<Box> boxes;
    forEach([&](size_t bone, const ZeroVector3 &v) {
        if (bone >= boxes.size())
            boxes.resize(bone + 1);
        Box &box = boxes[bone];
        box.low.Set(std::min(box.low.x, v.x), std::min(box.low.y, v.y), std::min(box.low.z, v.z));
        box.high.Set(std::max(box.high.x, v.x), std::max(box.high.y, v.y), std::max(box.high.z, v.z));
    });
    for (const Box &box : boxes) {
        const ZeroVector3 middle = (box.low + box.high) * 0.5f;
        _BoneBalls.push_back(box.low.x > box.high.x ? ZeroVector4(0.0f, 0.0f, 0.0f, -1.0f) : ZeroVector4(middle.x, middle.y, middle.z, 0.0f));
    }
    forEach([&](size_t bone, const ZeroVector3 &v) {
        ZeroVector4 &ball = _BoneBalls[bone];
        ball.w = std::max(ball.w, (v - ZeroVector3(ball.x, ball.y, ball.z)).GetLength());
    });
}

}  // namespace fswth
