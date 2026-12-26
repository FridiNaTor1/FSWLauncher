#pragma once

namespace fswth {

template <typename T>
class ZeroPoint {
public:
    ZeroPoint() : x(), y() {}
    ZeroPoint(T px, T py) : x(px), y(py) {}
    ZeroPoint &operator+=(const ZeroPoint &o) { return *this = *this + o; }
    ZeroPoint &operator-=(const ZeroPoint &o) { return *this = *this - o; }
    ZeroPoint &operator*=(const ZeroPoint &o) { return *this = *this * o; }
    ZeroPoint &operator*=(const T &s) { return *this = *this * s; }
    ZeroPoint &operator/=(const ZeroPoint &o) { return *this = *this / o; }
    ZeroPoint &operator/=(const T &s) { return *this = *this / s; }
    ZeroPoint operator+(const ZeroPoint &o) const { return ZeroPoint(x + o.x, y + o.y); }
    ZeroPoint operator-(const ZeroPoint &o) const { return ZeroPoint(x - o.x, y - o.y); }
    ZeroPoint operator*(const ZeroPoint &o) const { return ZeroPoint(x * o.x, y * o.y); }
    ZeroPoint operator*(const T &s) const { return ZeroPoint(x * s, y * s); }
    ZeroPoint operator/(const ZeroPoint &o) const { return ZeroPoint(x / o.x, y / o.y); }
    ZeroPoint operator/(const T &s) const { return ZeroPoint(x / s, y / s); }
    float Dot(const ZeroPoint &o) const { return static_cast<float>(x * o.x + y * o.y); }

    T x;
    union {
        T y;
        T z;
    };
};

template <typename T>
class ZeroArea {
public:
    ZeroArea() {}
    ZeroArea(T x0, T y0, T x1, T y1) : p0(x0, y0), p1(x1, y1) {}
    ZeroArea(ZeroPoint<T> a, ZeroPoint<T> b) : p0(a), p1(b) {}
    T Width() const { return p1.x - p0.x; }
    T Height() const { return p1.y - p0.y; }
    ZeroPoint<T> Dimensions() const { return p1 - p0; }
    ZeroArea operator+(const ZeroPoint<T> &o) const { return ZeroArea(p0 + o, p1 + o); }
    ZeroArea operator-(const ZeroPoint<T> &o) const { return ZeroArea(p0 - o, p1 - o); }
    ZeroArea operator*(const T &s) const { return ZeroArea(p0 * s, p1 * s); }
    ZeroArea operator/(const T &s) const { return ZeroArea(p0 / s, p1 / s); }
    const ZeroArea &operator+=(const ZeroPoint<T> &o) { return *this = *this + o; }
    const ZeroArea &operator-=(const ZeroPoint<T> &o) { return *this = *this - o; }
    const ZeroArea &operator*=(const T &s) { return *this = *this * s; }
    const ZeroArea &operator/=(const T &s) { return *this = *this / s; }
    bool In(const ZeroPoint<T> &p) const { return p.x >= p0.x && p.x < p1.x && p.y >= p0.y && p.y < p1.y; }

    ZeroPoint<T> p0;
    ZeroPoint<T> p1;
};

}  // namespace fswth
