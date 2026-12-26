#include "fswth/libraries/graphic/graphicxb/WorldTriangles.h"

#include <algorithm>

#include "fswth/libraries/graphic/graphicxb/XBDrawState.h"
#include "fswth/libraries/graphic/graphicxb/XBIndexBuffer.h"
#include "fswth/libraries/graphic/graphicxb/XBRenderCooky.h"
#include "fswth/libraries/graphic/graphicxb/XBVertexBuffer.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroRenderDescriptor.h"
#include "fswth/libraries/zero/ZeroVector4.h"
#include "fswth/libraries/zero/ZeroVideo.h"

namespace fswth {

bool WorldTriangles::Read(const ZeroRenderDescriptor &Desc, const ZeroMatrix &World) {
    places.clear();
    corners.clear();
    const auto *cookie = static_cast<const XBRenderCookie *>(Desc.cookie);
    if (!cookie || (Desc.primitive != ZERO_PRIMITIVE_TRIANGLELIST && Desc.primitive != ZERO_PRIMITIVE_TRIANGLESTRIP))
        return false;
    uint32_t stream = 0;
    while (stream < cookie->_nStreams && cookie->_ZeroFmt[stream] & (ZERO_FORMAT_NO_POSITION | ZERO_FORMAT_POSITION4 | ZERO_FORMAT_SKIN))
        stream++;
    if (stream >= cookie->_nStreams || cookie->_pVB[stream]->IsDynamic() || Desc.vertexCount > 0x10000)
        return false;
    ZeroVector4 rows[3];
    ZeroVideo::ToRows(World, rows);
    if (cookie->_pPlace) {
        ZeroVector4 relative[3];
        XBDrawState::MakeRelative(*cookie->_pPlace, rows, relative);
        std::ranges::copy(relative, rows);
    }
    ZeroVertexRecord record{};
    int uvs = 0, vectors = 0;
    XBRenderCookie::SetupRecord(record, static_cast<unsigned char *>(const_cast<void *>(cookie->_pVB[stream]->GetData())),
            cookie->_ZeroFmt[stream], static_cast<int>(cookie->_Stride[stream]), static_cast<int>(Desc._Codec), uvs, vectors,
            cookie->_UVMap[stream]);
    places.reserve(Desc.vertexCount);
    for (int n = 0; n < static_cast<int>(Desc.vertexCount); n++) {
        const ZeroVector3 v = record.GetPosition(n);
        const auto at = [&](const ZeroVector4 &row) { return row.x * v.x + row.y * v.y + row.z * v.z + row.w; };
        places.emplace_back(at(rows[0]), at(rows[1]), at(rows[2]));
    }
    const auto *indices = cookie->_pIB && Desc.indexCount ? static_cast<const uint16_t *>(cookie->_pIB->GetData()) : nullptr;
    const uint32_t count = indices ? static_cast<uint32_t>(Desc.indexCount) : Desc.vertexCount;
    const auto number = [&](uint32_t i) { return indices ? indices[i] : static_cast<uint16_t>(i); };
    const bool strip = Desc.primitive == ZERO_PRIMITIVE_TRIANGLESTRIP;
    for (uint32_t i = 0; i + 2 < count; i += strip ? 1 : 3) {
        // (every second one of a strip runs the other way round)
        const uint32_t odd = strip ? i & 1 : 0;
        const uint16_t a = number(i), b = number(i + 1 + odd), c = number(i + 2 - odd);
        if (a == b || b == c || c == a || std::max({a, b, c}) >= places.size())
            continue;
        corners.insert(corners.end(), {a, b, c});
    }
    return !corners.empty();
}

}  // namespace fswth
