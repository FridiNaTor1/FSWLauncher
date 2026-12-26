#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroUnknown.h"

namespace fswth {

enum ZeroPrimitiveType : int {
    ZERO_PRIMITIVE_NULL, ZERO_PRIMITIVE_POINTLIST, ZERO_PRIMITIVE_LINELIST, ZERO_PRIMITIVE_LINESTRIP,
    ZERO_PRIMITIVE_TRIANGLELIST, ZERO_PRIMITIVE_TRIANGLESTRIP, ZERO_PRIMITIVE_TRIANGLEFAN, ZERO_PRIMITIVE_QUADLIST,
};

struct ZeroVertexInfo {
    uint32_t format;
    ZeroPrimitiveType primitive;
    int vertexCount;
    int indexCount;
    unsigned short codec;
};

struct ZeroStridedArray {
    ZeroStridedArray();

    union {
        float *pFloats;
        ZeroColor *pColors;
        uint32_t *pDwords;
        unsigned char *pBytes;
        short *pShorts;
    };
    uint32_t Stride;
    uint32_t Size;
};

// What is known of how a descriptor is drawn (XBKnownDraws). A copy has its own
class ZeroKnownDraws {
public:
    ZeroKnownDraws() = default;
    ZeroKnownDraws(const ZeroKnownDraws &) {}
    ZeroKnownDraws &operator=(const ZeroKnownDraws &) { return Clear(), *this; }
    ~ZeroKnownDraws() { Clear(); }
    void Clear() {
        if (_pFirst)
            Free();
    }

    XBKnownPiece *_pFirst = nullptr;
    uint32_t _nVersion = 0;            // KnownMark::Version of these
    uint16_t _nSince = 0, _nLast = 0;  // the pictures in which it was unknown: without a gap since, and the last one
    uint8_t _nWasted = 0;              // so often what was kept was never used

private:
    void Free();
};

class ZeroRenderDescriptor : public ZeroUnknown {
public:
    ZeroRenderDescriptor(const ZeroRenderDescriptor &) = default;
    ZeroRenderDescriptor();
    virtual ~ZeroRenderDescriptor();
    virtual ZeroUnknown *CreateClone(bool bSim);
    void SetPlatformCookie(ZeroRenderCookie *);
    ZeroRenderCookie *GetPlatformCookie() const;
    static void CopyData(ZeroVertexRecord &Dst, const ZeroVertexRecord &Src, const ZeroVertexInfo &Info);
    bool Lock(unsigned char Flags, ZeroVertexRecord &Rec);
    void Unlock();
    void RefData(const ZeroRenderDescriptor &Ref);
    void RefIndices(const ZeroRenderDescriptor &Ref);
    void Resize(int nVertexCount, int nIndexCount);
    unsigned short *CreateIndices(int nIndexCount);
    ZeroRenderDescriptor &operator=(const ZeroRenderDescriptor &) = default;

    uint32_t format;
    ZeroPrimitiveType primitive;
    unsigned int vertexCount : 17;
    unsigned int lightIndex : 14;
    unsigned int tag : 1;
    int indexCount;
    uint32_t _Codec;
    unsigned char _Flags;
    unsigned char _Pad[3];
    uint32_t _Order;  // place of a piece of the merged static things, from 1; 0: is none
    ZeroRenderCookie *cookie;
    ZeroKnownDraws _Known;
};

// A texture coordinate: the vertex shaders multiply by 16 / 32767
inline short CompressUV(float v) { return static_cast<short>(static_cast<int>(v * 2047.9688f - 0.5f)); }

struct ZeroVertexRecord {
    ZeroVector3 GetPosition(int n);
    bool GetNormal(int n, ZeroVector3 &out);
    bool GetNormalCompressed(int n, ZeroVector3 &out);
    ZeroColor *GetColor1(int);
    ZeroColor *GetColor2(int);
    void GetColor1Compressed(int, ZeroColor &);
    void GetColor2Compressed(int, ZeroColor &);
    bool GetUV(int, int, ZeroUV &);
    bool GetUVCompressed(int, int, ZeroUV &);
    void SetPosition(int, const ZeroVector3 &);
    void SetPosition(int, const ZeroVector4 &);
    void SetColor(int, const ZeroColor &);
    void AddVertexPos(const float, const float, const float, const float);
    void AddVertexPos(const float, const float, const float);
    void AddVertexPos(const ZeroVector3 &);
    void AddVertexPosPreCompressed(short, short, short);
    void AddVertexNormal(const float, const float, const float);
    void AddVertexNormal(const ZeroVector3 &);
    void AddVertexNormalCompressed(const float, const float, const float);
    void AddVertexVector(int, const float, const float, const float);
    void AddVertexColor(unsigned char, unsigned char, unsigned char, unsigned char);
    void AddVertexColor(ZeroColor);
    void AddVertexSpecular(const unsigned int);
    void AddVertexSpecularCompress(const unsigned int);
    void AddVertexUV(int, const float, const float, const float);
    void AddVertexUV(int, const float, const float);
    void AddVertexUV(const float, const float);
    void AddVertexUVPreCompressed(int, const short, const short, const short);
    void AddVertexUVPreCompressed(int, const short, const short);
    void AddVertexUVPreCompressed(const short, const short);
    void AddVertexUVCompressed(int, const float, const float, const float);
    void AddVertexUVCompressed(int nStage, const float u, const float v);
    void AddVertexUVCompressed(const float u, const float v);
    void Clear();

    ZeroStridedArray position;
    ZeroStridedArray normal;
    ZeroStridedArray weights;
    ZeroStridedArray triWeights;
    ZeroStridedArray diffuse;
    ZeroStridedArray specular;
    ZeroStridedArray uv[8];
    ZeroStridedArray vec[3];
    float posScale;
    void *data;
    unsigned short *indexArray;
};

class ZeroRenderCookie {
public:
    virtual void Release(ZeroRenderDescriptor &) = 0;
    virtual bool Lock(ZeroRenderDescriptor &, unsigned char, ZeroVertexRecord &) = 0;
    virtual void Unlock(ZeroRenderDescriptor &) = 0;
    virtual void RefData(ZeroRenderDescriptor &, const ZeroRenderDescriptor &) = 0;
    virtual void RefIndices(ZeroRenderDescriptor &, const ZeroRenderDescriptor &) = 0;
    virtual void Resize(ZeroRenderDescriptor &, int, int) = 0;
    virtual unsigned short *CreateIndices(ZeroRenderDescriptor &, int) = 0;
    virtual ~ZeroRenderCookie();
};

extern uint32_t ZERO_RENDERFLAG_CLIP;

}  // namespace fswth
