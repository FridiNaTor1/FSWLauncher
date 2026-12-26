#include "fswth/libraries/zero/ZeroMathTypes.h"

#include <chrono>
#include <cmath>

#include "fswth/libraries/zero/ZeroVector3.h"

namespace fswth {

float a_mod(float x, float Period) {
    return std::remainder(x, Period);
}

// The original sets the control word of the x87 unit with these. All calculations are SSE ones here.

unsigned int ZeroSetFloatExceptionsMask(unsigned int mask) {
    return mask;
}

void ZeroSetCtrlWord(unsigned int) {
}

int ZeroGetCtrlWord() {
    return 0;
}

int ZeroSetPrecision(unsigned int) {
    return 0;
}

int ZeroSetRounding(unsigned int) {
    return 0;
}

int64_t ZeroCpuTimeStamp() {
    return std::chrono::steady_clock::now().time_since_epoch().count();
}

// Moves both ends of a stick so that it has its length again
void SatisfyStickConstraint(ZeroVector3 &a, ZeroVector3 &b, float fWantedLength) {
    const ZeroVector3 d = b - a;
    const float sq = d.x * d.x + d.y * d.y + d.z * d.z;
    const float inv = Zero_invsqrt(sq);
    const ZeroVector3 move = d * inv * ((fWantedLength - sq * inv) * -0.5f);
    a += move;
    b -= move;
}

void GetMinMax(ZeroVector3 &Min, ZeroVector3 &Max, const float *VertexArray, int StrideInBytes, int VertexCount) {
    Min = Max = ZeroVector3(VertexArray);
    const float *p = VertexArray;
    for (int i = 1; i < VertexCount; i++) {
        p += StrideInBytes >> 2;
        for (int k = 0; k < 3; k++) {
            if (p[k] < Min[k])
                Min[k] = p[k];
            if (p[k] > Max[k])
                Max[k] = p[k];
        }
    }
}

// From p0 to p1 the short way round
float CircularInterpolation(float p0, float p1, float period, float t) {
    const float w = 3.1415927f / period;
    const float c0 = Zero_cos(w * p0), s0 = Zero_sin(w * p0);
    float c1 = Zero_cos(w * p1), s1 = Zero_sin(w * p1);
    float dot = s1 * s0 + c1 * c0;
    if (dot < 0.0f) {
        c1 = -c1;
        s1 = -s1;
        dot = -dot;
    }
    float a = 1.0f - t, b = t;
    if (1.0f - dot >= 0.0001f) {
        const float angle = Zero_acos(dot), inv = 1.0f / Zero_sin(angle);
        a = Zero_sin((1.0f - t) * angle) * inv;
        b = Zero_sin(angle * t) * inv;
    }
    return Zero_atan2(b * s1 + a * s0, b * c1 + a * c0) / w;
}

void CalcNormal(ZeroVector3 &outNormal, const ZeroVector3 &a, const ZeroVector3 &b, const ZeroVector3 &c) {
    outNormal = (a - c).Cross(b - a);
    outNormal.NormalizeFastest();
}

}  // namespace fswth
