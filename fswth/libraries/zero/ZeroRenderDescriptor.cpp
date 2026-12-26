#include "fswth/libraries/zero/ZeroRenderDescriptor.h"

#include <cstring>
#include <initializer_list>

#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroMatrix.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/libraries/zero/ZeroVideo.h"
#include "fswth/runtime/unported.h"
#include "fswth/sky/SkyFlat.h"

namespace fswth {

uint32_t ZERO_RENDERFLAG_CLIP = 1;

static void Put(unsigned char *p, std::initializer_list<float> values) {
    std::memcpy(p, values.begin(), values.size() * sizeof(float));
}

// Writes one element and goes on to the next vertex
static void Add(ZeroStridedArray &a, std::initializer_list<float> values) {
    Put(a.pBytes, values);
    a.pBytes += a.Stride;
}

static void AddShorts(ZeroStridedArray &a, std::initializer_list<short> values) {
    std::memcpy(a.pBytes, values.begin(), values.size() * sizeof(short));
    a.pBytes += a.Stride;
}

void CopyComponent(ZeroStridedArray &Dst, const ZeroStridedArray &Src, int nCount) {
    if (!Dst.pBytes || !Src.pBytes)
        return;
    unsigned char *dst = Dst.pBytes;
    const unsigned char *src = Src.pBytes;
    for (int i = 0; i < nCount; i++, dst += Dst.Stride, src += Src.Stride)
        std::memcpy(dst, src, Dst.Size);
}

bool ZeroRenderDescriptor::Lock(unsigned char Flags, ZeroVertexRecord &Rec) {
    if (!cookie)
        cookie = ZeroVideo::GetVideo()->CreateCookie();
    return cookie->Lock(*this, Flags, Rec);
}

void ZeroRenderDescriptor::Unlock() {
    cookie->Unlock(*this);
}

void ZeroRenderDescriptor::CopyData(ZeroVertexRecord &Dst, const ZeroVertexRecord &Src, const ZeroVertexInfo &Info) {
    CopyComponent(Dst.position, Src.position, Info.vertexCount);
    CopyComponent(Dst.normal, Src.normal, Info.vertexCount);
    CopyComponent(Dst.diffuse, Src.diffuse, Info.vertexCount);
    CopyComponent(Dst.specular, Src.specular, Info.vertexCount);
    CopyComponent(Dst.weights, Src.weights, Info.vertexCount);
    for (int i = 0; i < 8; i++)
        CopyComponent(Dst.uv[i], Src.uv[i], Info.vertexCount);
    for (int i = 0; i < 3; i++)
        CopyComponent(Dst.vec[i], Src.vec[i], Info.vertexCount);
    CopyComponent(Dst.triWeights, Src.triWeights, Info.vertexCount);
    if (Info.indexCount)
        std::memcpy(Dst.indexArray, Src.indexArray, static_cast<size_t>(Info.indexCount) * 2);
}

void ZeroRenderDescriptor::Resize(int nVertexCount, int nIndexCount) {
    cookie->Resize(*this, nVertexCount, nIndexCount);
}

void ZeroRenderDescriptor::RefData(const ZeroRenderDescriptor &Ref) {
    cookie->RefData(*this, Ref);
}

void ZeroRenderDescriptor::RefIndices(const ZeroRenderDescriptor &Ref) {
    if (!cookie)
        cookie = ZeroVideo::GetVideo()->CreateCookie();
    cookie->RefIndices(*this, Ref);
}

unsigned short *ZeroRenderDescriptor::CreateIndices(int nIndexCount) {
    if (!cookie)
        cookie = ZeroVideo::GetVideo()->CreateCookie();
    return cookie->CreateIndices(*this, nIndexCount);
}

ZeroColor *ZeroVertexRecord::GetColor1(int n) {
    return diffuse.pBytes ? reinterpret_cast<ZeroColor *>(diffuse.pBytes + diffuse.Stride * n) : nullptr;  // inlined
}

ZeroColor *ZeroVertexRecord::GetColor2(int n) {
    return specular.pBytes ? reinterpret_cast<ZeroColor *>(specular.pBytes + specular.Stride * n) : nullptr;  // inlined
}

void ZeroVertexRecord::GetColor1Compressed(int, ZeroColor &) {
    UNPORTED("ZeroVertexRecord::GetColor1Compressed");  // inlined
}

void ZeroVertexRecord::GetColor2Compressed(int, ZeroColor &) {
    UNPORTED("ZeroVertexRecord::GetColor2Compressed");  // inlined
}

bool ZeroVertexRecord::GetUV(int nStage, int n, ZeroUV &out) {
    if (!uv[nStage].pBytes)
        return false;
    float v[2];
    std::memcpy(v, uv[nStage].pBytes + uv[nStage].Stride * n, sizeof(v));
    out.Set(v[0], v[1]);  // inlined
    return true;
}

bool ZeroVertexRecord::GetUVCompressed(int nStage, int n, ZeroUV &out) {
    if (!uv[nStage].pBytes)
        return false;
    short v[2];
    std::memcpy(v, uv[nStage].pBytes + uv[nStage].Stride * n, sizeof(v));
    out.Set((v[0] + 0.5f) * 0.0004882887f, (v[1] + 0.5f) * 0.0004882887f);  // inlined
    return true;
}

void ZeroVertexRecord::SetPosition(int n, const ZeroVector3 &v) {
    Put(position.pBytes + position.Stride * n, {v.x, v.y, v.z});  // inlined
}

void ZeroVertexRecord::SetPosition(int n, const ZeroVector4 &v) {
    Put(position.pBytes + position.Stride * n, {v.x, v.y, v.z, v.w});  // inlined
}

void ZeroVertexRecord::SetColor(int n, const ZeroColor &color) {
    std::memcpy(diffuse.pBytes + diffuse.Stride * n, &color, 4);  // inlined
}

void ZeroVertexRecord::AddVertexPos(const float x, const float y, const float z, const float w) {
    Add(position, {x, y, z, w});  // inlined
}

void ZeroVertexRecord::AddVertexPos(const float x, const float y, const float z) {
    Add(position, {x, y, z});  // inlined
}

void ZeroVertexRecord::AddVertexPos(const ZeroVector3 &v) {
    Add(position, {v.x, v.y, v.z});  // inlined
}

void ZeroVertexRecord::AddVertexPosPreCompressed(short x, short y, short z) {
    AddShorts(position, {x, y, z});  // inlined
}

void ZeroVertexRecord::AddVertexNormal(const float x, const float y, const float z) {
    Add(normal, {x, y, z});  // inlined
}

void ZeroVertexRecord::AddVertexNormal(const ZeroVector3 &v) {
    Add(normal, {v.x, v.y, v.z});  // inlined
}

void ZeroVertexRecord::AddVertexNormalCompressed(const float, const float, const float) {
    UNPORTED("ZeroVertexRecord::AddVertexNormalCompressed");  // inlined
}

void ZeroVertexRecord::AddVertexVector(int nStage, const float x, const float y, const float z) {
    Add(vec[nStage], {x, y, z});  // inlined
}

void ZeroVertexRecord::AddVertexColor(unsigned char r, unsigned char g, unsigned char b, unsigned char a) {
    AddVertexColor(ZeroColor(r, g, b, a));  // inlined
}

void ZeroVertexRecord::AddVertexColor(ZeroColor color) {
    std::memcpy(diffuse.pBytes, &color, 4);  // inlined
    diffuse.pBytes += diffuse.Stride;
}

void ZeroVertexRecord::AddVertexSpecular(const unsigned int color) {
    std::memcpy(specular.pBytes, &color, 4);  // inlined
    specular.pBytes += specular.Stride;
}

void ZeroVertexRecord::AddVertexSpecularCompress(const unsigned int) {
    UNPORTED("ZeroVertexRecord::AddVertexSpecularCompress");  // inlined
}

void ZeroVertexRecord::AddVertexUV(int nStage, const float u, const float v, const float w) {
    Add(uv[nStage], {u, v, w});  // inlined
}

void ZeroVertexRecord::AddVertexUV(int nStage, const float u, const float v) {
    Add(uv[nStage], {u, v});  // inlined
}

void ZeroVertexRecord::AddVertexUV(const float u, const float v) {
    Add(uv[0], {u, v});  // inlined
}

void ZeroVertexRecord::AddVertexUVPreCompressed(int nStage, const short u, const short v, const short w) {
    AddShorts(uv[nStage], {u, v, w});  // inlined
}

void ZeroVertexRecord::AddVertexUVPreCompressed(int nStage, const short u, const short v) {
    AddShorts(uv[nStage], {u, v});  // inlined
}

void ZeroVertexRecord::AddVertexUVPreCompressed(const short u, const short v) {
    AddShorts(uv[0], {u, v});  // inlined
}

void ZeroVertexRecord::AddVertexUVCompressed(int nStage, const float u, const float v, const float w) {
    AddShorts(uv[nStage], {CompressUV(u), CompressUV(v), CompressUV(w)});  // inlined
}

void ZeroVertexRecord::Clear() {
    *this = ZeroVertexRecord();  // inlined
}

void ZeroRenderDescriptor::SetPlatformCookie(ZeroRenderCookie *pCookie) {
    cookie = pCookie;  // inlined
}

ZeroRenderCookie *ZeroRenderDescriptor::GetPlatformCookie() const {
    return cookie;  // inlined
}

ZeroStridedArray::ZeroStridedArray() : pFloats(nullptr), Stride(0), Size(0) {}  // inlined
ZeroVector3 ZeroVertexRecord::GetPosition(int n) {
    const unsigned char *p = position.pBytes + position.Stride * n;
    if (posScale < 0.0f) {
        float v[3];
        std::memcpy(v, p, sizeof(v));
        return ZeroVector3(v[0], v[1], v[2]);
    }
    short v[3];
    std::memcpy(v, p, sizeof(v));
    return ZeroVector3(v[0] * posScale, v[1] * posScale, v[2] * posScale);
}

bool ZeroVertexRecord::GetNormal(int n, ZeroVector3 &out) {
    if (!normal.pBytes)
        return false;
    float v[3];
    std::memcpy(v, normal.pBytes + normal.Stride * n, sizeof(v));
    out.Set(v[0], v[1], v[2]);
    return true;
}

bool ZeroVertexRecord::GetNormalCompressed(int n, ZeroVector3 &out) {
    if (!normal.pBytes)
        return false;
    const unsigned char *p = normal.pBytes + normal.Stride * n;
    out.Set((p[0] * 0.003921569f - 0.5f) * 2.0f, (p[1] * 0.003921569f - 0.5f) * 2.0f,
            (p[2] * 0.003921569f - 0.5f) * 2.0f);
    return true;
}

void ZeroVertexRecord::AddVertexUVCompressed(const float u, const float v) {
    AddShorts(uv[0], {CompressUV(u), CompressUV(v)});
}

void ZeroVertexRecord::AddVertexUVCompressed(int nStage, const float u, const float v) {
    AddShorts(uv[nStage], {CompressUV(u), CompressUV(v)});
}

ZeroRenderCookie::~ZeroRenderCookie() {}

ZeroRenderDescriptor::ZeroRenderDescriptor()
    : format(0), primitive(ZERO_PRIMITIVE_NULL), vertexCount(0), lightIndex(0), tag(0), indexCount(0),
      _Codec(0x50000), _Flags(0), _Pad{}, _Order(0), cookie(nullptr) {}

ZeroRenderDescriptor::~ZeroRenderDescriptor() {
    if (cookie)
        cookie->Release(*this);
}

ZeroUnknown *ZeroRenderDescriptor::CreateClone(bool bSim) {
    return AddRef();
}

}  // namespace fswth
