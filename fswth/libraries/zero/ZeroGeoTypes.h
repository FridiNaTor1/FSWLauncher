#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroMathTypes.h"

namespace fswth {

class ZeroColorValue {
public:
    ZeroColorValue(float r_, float g_, float b_, float a_) : r(r_), g(g_), b(b_), a(a_) {}
    inline ZeroColorValue(const ZeroColor &color);
    ZeroColorValue() : r(0.0f), g(0.0f), b(0.0f), a(0.0f) {}
    inline uint32_t GetARGB() const;
    void Set(float r_, float g_, float b_, float a_) { *this = ZeroColorValue(r_, g_, b_, a_); }
    ZeroColorValue operator-(const ZeroColorValue &o) const { return ZeroColorValue(r - o.r, g - o.g, b - o.b, a - o.a); }
    ZeroColorValue operator+(const ZeroColorValue &o) const { return ZeroColorValue(r + o.r, g + o.g, b + o.b, a + o.a); }
    bool operator==(const ZeroColorValue &o) const { return r == o.r && g == o.g && b == o.b && a == o.a; }
    bool operator!=(const ZeroColorValue &o) const { return !(*this == o); }
    ZeroColorValue operator*(float s) const { return ZeroColorValue(r * s, g * s, b * s, a * s); }
    void operator*=(float s) { *this = *this * s; }
    ZeroColorValue &operator+=(const ZeroColorValue &o) { return *this = *this + o; }
    void Clamp() {
        float *const channels[] = {&r, &g, &b, &a};
        for (float *c : channels)
            *c = *c < 0.0f ? 0.0f : *c > 1.0f ? 1.0f : *c;
    }
    void MulAdd(const ZeroColorValue &x, const ZeroColorValue &y) {
        *this += ZeroColorValue(x.r * y.r, x.g * y.g, x.b * y.b, x.a * y.a);
    }
    void Interpolate(const ZeroColorValue &to, const float t) { *this = *this * (1.0f - t) + to * t; }

    float r;
    float g;
    float b;
    float a;
};

// As the console's textures and vertices hold it
class ZeroColor {
public:
    constexpr ZeroColor(uint32_t argb)
        : b(static_cast<unsigned char>(argb)), g(static_cast<unsigned char>(argb >> 8)),
          r(static_cast<unsigned char>(argb >> 16)), a(static_cast<unsigned char>(argb >> 24)) {}
    constexpr ZeroColor(unsigned char r_, unsigned char g_, unsigned char b_, unsigned char a_)
        : b(b_), g(g_), r(r_), a(a_) {}
    ZeroColor(const ZeroColorValue &color)
        : b(Channel(color.b)), g(Channel(color.g)), r(Channel(color.r)), a(Channel(color.a)) {}
    constexpr ZeroColor() : b(0), g(0), r(0), a(0) {}
    constexpr operator unsigned int() const {
        return static_cast<uint32_t>(a) << 24 | static_cast<uint32_t>(r) << 16 | static_cast<uint32_t>(g) << 8 | b;
    }
    void Set(unsigned char r_, unsigned char g_, unsigned char b_, unsigned char a_) { *this = ZeroColor(r_, g_, b_, a_); }
    void Set(const ZeroColor &color) { *this = color; }
    void Get(ZeroColorValue &color) const { color = ZeroColorValue(*this); }

    unsigned char b;
    unsigned char g;
    unsigned char r;
    unsigned char a;
    static const ZeroColor WHITE;
    static const ZeroColor RED;
    static const ZeroColor GREEN;
    static const ZeroColor BLUE;
    static const ZeroColor YELLOW;
    static const ZeroColor CYAN;

private:
    static unsigned char Channel(float v) { return static_cast<unsigned char>(static_cast<int>(v * 255.0f)); }
};

inline ZeroColorValue::ZeroColorValue(const ZeroColor &color)
    : r(color.r / 255.0f), g(color.g / 255.0f), b(color.b / 255.0f), a(color.a / 255.0f) {}
inline uint32_t ZeroColorValue::GetARGB() const { return ZeroColor(*this); }

class ZeroRect {
public:
    ZeroRect(int left, int top, int right, int bottom) : x0(left), y0(top), x1(right), y1(bottom) {}
    ZeroRect() : x0(0), y0(0), x1(0), y1(0) {}
    // -1: nothing left, 0: all of it was inside, 1: cut
    int Clip(ZeroRect &Source);

    int x0;
    int y0;
    int x1;
    int y1;
};

}  // namespace fswth
